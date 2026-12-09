#include "backup.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace {

// A text result may arrive as plain text or as a JSON string ("...").
QString plain(const QString& v) {
  const QString t = v.trimmed();
  if (t.startsWith(QLatin1Char('"'))) {
    const auto doc = QJsonDocument::fromJson("[" + t.toUtf8() + "]");
    if (doc.isArray() && doc.array().size() == 1 && doc.array().at(0).isString()) return doc.array().at(0).toString();
  }
  return t;
}

QString friendly(const QString& error, const QString& fallback) {
  if (error.contains(QLatin1String("timeout"), Qt::CaseInsensitive)) return QStringLiteral("Logos Storage didn't answer.");
  return fallback;
}

}  // namespace

Backup::Backup(StorageTransport* transport, QObject* parent) : QObject(parent), transport_(transport) {
  watchdog_.setSingleShot(true);
  transport_->setEventHandler([this](const QString& n, const QJsonObject& p) { onEvent(n, p); });
}

void Backup::setFolder(const QString& dir) {
  folder_ = dir;
  history_ = QJsonArray();
  QFile f(QDir(dir).filePath(QStringLiteral("backups.json")));
  if (f.open(QIODevice::ReadOnly)) {
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if (doc.isObject()) history_ = doc.object().value(QStringLiteral("backups")).toArray();
  }
}

void Backup::save() const {
  if (folder_.isEmpty()) return;
  QSaveFile f(QDir(folder_).filePath(QStringLiteral("backups.json")));
  if (!f.open(QIODevice::WriteOnly)) return;
  f.write(QJsonDocument(QJsonObject{{QStringLiteral("backups"), history_}}).toJson(QJsonDocument::Compact));
  f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  f.commit();
}

QJsonObject Backup::status() const {
  QJsonObject o{{QStringLiteral("state"), state_},
                {QStringLiteral("busy"), busy()},
                {QStringLiteral("phase"), phase_},
                {QStringLiteral("bytes"), static_cast<double>(bytes_)},
                {QStringLiteral("total"), static_cast<double>(total_)},
                {QStringLiteral("error"), error_},
                {QStringLiteral("count"), history_.size()}};
  o.insert(QStringLiteral("last"), history_.isEmpty() ? QJsonValue(QJsonValue::Null) : history_.at(0));
  return o;
}

void Backup::check() {
  if (busy()) return;
  transport_->call(QStringLiteral("peerId"), {}, [this](bool ok, const QString& value, const QString& error) {
    if (busy()) return;
    if (ok && !plain(value).isEmpty()) {
      state_ = QStringLiteral("ready");
    } else {
      state_ = error.contains(QLatin1String("timeout"), Qt::CaseInsensitive) ? QStringLiteral("unavailable")
                                                                             : QStringLiteral("stopped");
    }
    emit statusChanged(status());
  });
}

void Backup::startWatchdog(int ms) {
  watchdog_.disconnect(this);
  const quint64 op = op_;
  connect(&watchdog_, &QTimer::timeout, this, [this, op] {
    if (op != op_) return;
    if (phase_ == QLatin1String("downloading")) finishDownload(false, QStringLiteral("The download took too long."));
    else if (phase_ == QLatin1String("publishing")) finishUpload(true, cid_, QString());   // the name is optional
    else if (phase_ == QLatin1String("uploading")) finishUpload(false, QString(), QStringLiteral("The upload took too long."));
  });
  watchdog_.start(ms);
}

void Backup::upload(const QString& file, qint64 bytes, UploadDone done, bool advertise) {
  if (busy()) { done(false, QString(), QStringLiteral("Another backup step is running.")); return; }
  if (state_ != QLatin1String("ready")) {
    done(false, QString(), QStringLiteral("Logos Storage isn't running."));
    return;
  }
  ++op_;
  phase_ = QStringLiteral("uploading");
  error_.clear(); bytes_ = 0; total_ = bytes; session_.clear(); cid_.clear(); early_.clear();
  uploadDone_ = std::move(done);
  emit statusChanged(status());
  const quint64 op = op_;
  startWatchdog(uploadTimeoutMs);
  transport_->call(QStringLiteral("uploadUrl"), {file, 65536, advertise},
                   [this, op](bool ok, const QString& value, const QString& error) {
                     if (op != op_) return;
                     if (!ok) { finishUpload(false, QString(), friendly(error, QStringLiteral("Storage couldn't start the upload."))); return; }
                     session_ = plain(value);
                     if (early_.contains(session_)) handleUploadDone(early_.take(session_));
                   });
}

void Backup::onEvent(const QString& name, const QJsonObject& p) {
  const QString session = p.value(QStringLiteral("sessionId")).toString();
  if (name == QLatin1String("storageUploadProgress") && phase_ == QLatin1String("uploading") && session == session_) {
    if (p.value(QStringLiteral("success")).toBool(true)) {
      bytes_ = static_cast<qint64>(p.value(QStringLiteral("bytes")).toDouble());
      if (p.contains(QStringLiteral("total"))) total_ = static_cast<qint64>(p.value(QStringLiteral("total")).toDouble());
      emit statusChanged(status());
    }
  } else if (name == QLatin1String("storageUploadDone") && phase_ == QLatin1String("uploading")) {
    if (session_.isEmpty()) early_.insert(session, p);
    else if (session == session_) handleUploadDone(p);
  } else if (name == QLatin1String("storageNamePublishDone") && phase_ == QLatin1String("publishing")) {
    if (p.value(QStringLiteral("cid")).toString() == cid_) finishUpload(true, cid_, QString());
  } else if (name == QLatin1String("storageDownloadProgress") && phase_ == QLatin1String("downloading") && session == cid_) {
    bytes_ = static_cast<qint64>(p.value(QStringLiteral("bytes")).toDouble());
    if (p.contains(QStringLiteral("total"))) total_ = static_cast<qint64>(p.value(QStringLiteral("total")).toDouble());
    emit statusChanged(status());
  } else if (name == QLatin1String("storageDownloadDone") && phase_ == QLatin1String("downloading") && session == cid_) {
    if (p.value(QStringLiteral("success")).toBool()) finishDownload(true, QString());
    else finishDownload(false, QStringLiteral("Storage couldn't download the backup."));
  }
}

void Backup::handleUploadDone(const QJsonObject& p) {
  if (!p.value(QStringLiteral("success")).toBool() || p.value(QStringLiteral("cid")).toString().isEmpty()) {
    finishUpload(false, QString(), QStringLiteral("Storage couldn't store the backup."));
    return;
  }
  cid_ = p.value(QStringLiteral("cid")).toString();
  publish();
}

void Backup::publish() {
  phase_ = QStringLiteral("publishing");
  emit statusChanged(status());
  const quint64 op = op_;
  startWatchdog(publishTimeoutMs);
  transport_->call(QStringLiteral("namePublish"), {QString::fromLatin1(kLabel), cid_},
                   [this, op](bool ok, const QString&, const QString&) {
                     if (op != op_) return;
                     if (!ok) finishUpload(true, cid_, QString());   // stored; only the name failed
                   });
}

void Backup::record(const QString& cid, qint64 bytes) {
  QJsonArray next;
  next.append(QJsonObject{{QStringLiteral("cid"), cid},
                          {QStringLiteral("at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch())},
                          {QStringLiteral("bytes"), static_cast<double>(bytes)}});
  for (const auto& v : history_)
    if (v.toObject().value(QStringLiteral("cid")).toString() != cid) next.append(v);
  history_ = next;
  prune();
  save();
}

void Backup::prune() {
  while (history_.size() > kKeep) {
    const QString old = history_.at(history_.size() - 1).toObject().value(QStringLiteral("cid")).toString();
    history_.removeAt(history_.size() - 1);
    transport_->call(QStringLiteral("remove"), {old}, [](bool, const QString&, const QString&) {});
  }
}

void Backup::finishUpload(bool ok, const QString& cid, const QString& error) {
  if (phase_.isEmpty()) return;
  ++op_;
  watchdog_.stop();
  const qint64 size = total_;
  phase_.clear();
  error_ = ok ? QString() : error;
  if (ok) record(cid, size);
  auto done = std::move(uploadDone_);
  uploadDone_ = nullptr;
  emit statusChanged(status());
  if (done) done(ok, cid, error);
}

void Backup::download(const QString& cid, const QString& file, DownloadDone done) {
  if (busy()) { done(false, QStringLiteral("Another backup step is running.")); return; }
  if (state_ != QLatin1String("ready")) { done(false, QStringLiteral("Logos Storage isn't running.")); return; }
  ++op_;
  phase_ = QStringLiteral("downloading");
  error_.clear(); bytes_ = 0; total_ = 0; cid_ = cid;
  downloadDone_ = std::move(done);
  emit statusChanged(status());
  const quint64 op = op_;
  startWatchdog(downloadTimeoutMs);
  // local=false: fetch from the network if it isn't here; advertise=false: don't announce it.
  transport_->call(QStringLiteral("downloadToUrl"), {cid, file, false, 65536, false, false},
                   [this, op](bool ok, const QString&, const QString& error) {
                     if (op != op_) return;
                     if (!ok) finishDownload(false, friendly(error, QStringLiteral("Storage couldn't start the download.")));
                   });
}

void Backup::finishDownload(bool ok, const QString& error) {
  if (phase_.isEmpty()) return;
  ++op_;
  watchdog_.stop();
  phase_.clear();
  error_ = ok ? QString() : error;
  auto done = std::move(downloadDone_);
  downloadDone_ = nullptr;
  emit statusChanged(status());
  if (done) done(ok, error);
}

void Backup::cancel() {
  if (phase_.isEmpty()) return;
  if (phase_ == QLatin1String("downloading")) finishDownload(false, QStringLiteral("Cancelled."));
  else finishUpload(false, QString(), QStringLiteral("Cancelled."));
}
