#include "engine.h"
#include <QTimer>
#include <QSaveFile>
#include "server_settings.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <optional>
#include <iostream>

#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRegularExpression>

#include "backup.h"
#include "logos_module_context.h"
#include "locobrain_core/ollama.h"
#include "data_location.h"
#include "gateway.h"
#include "logos_gateway_transport.h"
#include "logos_storage_transport.h"
#include "mcp_server.h"
#include "locobrain_core/access.h"
#include "locobrain_core/crypt.h"
#include "locobrain_core/facts.h"
#include "locobrain_core/importer.h"
#include "locobrain_core/info.h"
#include "locobrain_core/map.h"
#include "locobrain_core/memory.h"
#include "locobrain_core/ollama.h"
#include "locobrain_core/store.h"
#include "locobrain_core/turns.h"

#ifndef LOCOBRAIN_VERSION
#define LOCOBRAIN_VERSION "dev"
#endif

namespace {

QString toJson(const QJsonObject& o) {
  return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString q(const std::string& s) { return QString::fromStdString(s); }
std::string s(const QString& q) { return q.toStdString(); }

QJsonObject projectJson(const locobrain_core::Project& p) {
  return QJsonObject{
      {QStringLiteral("id"), q(p.id)},
      {QStringLiteral("name"), q(p.name)},
      {QStringLiteral("instructions"), q(p.instructions)},
      {QStringLiteral("defaultModel"), p.default_model ? QJsonValue(q(*p.default_model)) : QJsonValue()},
      {QStringLiteral("privacyMode"), q(p.privacy_mode)},
      {QStringLiteral("createdAt"), static_cast<double>(p.created_at)},
      {QStringLiteral("updatedAt"), static_cast<double>(p.updated_at)},
      {QStringLiteral("chatCount"), p.conversation_count},
      {QStringLiteral("learning"), q(p.learning)},
  };
}

QJsonObject factJson(const locobrain_core::Fact& f) {
  return QJsonObject{
      {QStringLiteral("id"), q(f.id)},
      {QStringLiteral("text"), q(f.text)},
      {QStringLiteral("status"), q(f.status)},
      {QStringLiteral("origin"), q(f.origin)},
      {QStringLiteral("conversationId"), f.conversation_id ? QJsonValue(q(*f.conversation_id)) : QJsonValue()},
      {QStringLiteral("messageId"), f.message_id ? QJsonValue(q(*f.message_id)) : QJsonValue()},
      {QStringLiteral("author"), f.author ? QJsonValue(q(*f.author)) : QJsonValue()},
      {QStringLiteral("createdAt"), static_cast<double>(f.created_at)},
      {QStringLiteral("updatedAt"), static_cast<double>(f.updated_at)},
  };
}

QJsonValue nullable(const std::optional<std::string>& v) { return v ? QJsonValue(q(*v)) : QJsonValue(); }

QJsonObject conversationJson(const locobrain_core::Conversation& c) {
  return QJsonObject{
      {QStringLiteral("id"), q(c.id)},
      {QStringLiteral("projectId"), q(c.project_id)},
      {QStringLiteral("title"), q(c.title)},
      {QStringLiteral("preview"), q(c.preview)},
      {QStringLiteral("createdAt"), static_cast<double>(c.created_at)},
      {QStringLiteral("updatedAt"), static_cast<double>(c.updated_at)},
  };
}

QJsonArray citationsJson(const std::string& text) {
  if (text.empty()) return {};
  return QJsonDocument::fromJson(QByteArray::fromStdString(text)).array();
}

QJsonObject sourceJson(const locobrain_core::Source& src, bool withBody = false) {
  QJsonObject o{
      {QStringLiteral("id"), q(src.id)},
      {QStringLiteral("projectId"), q(src.project_id)},
      {QStringLiteral("kind"), q(src.kind)},
      {QStringLiteral("title"), q(src.title)},
      {QStringLiteral("path"), src.kind == "folder" ? q(src.path_or_ref) : QString()},
      {QStringLiteral("bytes"), static_cast<double>(src.bytes)},
      {QStringLiteral("status"), q(src.status)},
      {QStringLiteral("error"), src.error ? QJsonValue(q(*src.error)) : QJsonValue()},
      {QStringLiteral("files"), src.file_count},
      {QStringLiteral("passages"), src.passage_count},
      {QStringLiteral("createdAt"), static_cast<double>(src.created_at)},
      {QStringLiteral("updatedAt"), static_cast<double>(src.updated_at)},
  };
  if (withBody && src.kind == "note") o.insert(QStringLiteral("body"), q(src.body));
  return o;
}

QJsonObject hitJson(const locobrain_core::SearchHit& h, int maxText) {
  QString text = q(h.text);
  if (text.size() > maxText) text = text.left(maxText) + QStringLiteral("…");
  return QJsonObject{
      {QStringLiteral("label"), q(locobrain_core::passage_label(h))},
      {QStringLiteral("title"), q(h.root_title)},
      {QStringLiteral("kind"), q(h.kind)},
      {QStringLiteral("path"), q(h.path)},
      {QStringLiteral("heading"), q(h.heading)},
      {QStringLiteral("lineStart"), h.line_start},
      {QStringLiteral("lineEnd"), h.line_end},
      {QStringLiteral("text"), text},
      {QStringLiteral("sourceId"), q(h.source_id)},
      {QStringLiteral("rootId"), q(h.root_id)},
  };
}

QJsonObject messageJson(const locobrain_core::Message& m) {
  return QJsonObject{
      {QStringLiteral("id"), q(m.id)},
      {QStringLiteral("role"), q(m.role)},
      {QStringLiteral("content"), q(m.content)},
      {QStringLiteral("model"), nullable(m.model)},
      {QStringLiteral("status"), q(m.status)},
      {QStringLiteral("error"), nullable(m.error)},
      {QStringLiteral("createdAt"), static_cast<double>(m.created_at)},
      {QStringLiteral("citations"), citationsJson(m.citations)},
  };
}

QJsonObject turnJson(const locobrain_core::Turn& t) {
  return QJsonObject{
      {QStringLiteral("userMessage"), messageJson(t.user)},
      {QStringLiteral("assistantMessage"), messageJson(t.assistant)},
  };
}

QJsonArray promptJson(const locobrain_core::Turn& t) {
  QJsonArray prompt;
  for (const auto& m : t.prompt)
    prompt.append(QJsonObject{{QStringLiteral("role"), q(m.role)}, {QStringLiteral("content"), q(m.content)}});
  return prompt;
}

constexpr const char* kDefaultModelKey = "default_model";
constexpr const char* kThemeKey = "theme";

bool validTheme(const QString& t) {
  return t == QLatin1String("light") || t == QLatin1String("dark") || t == QLatin1String("system");
}

QString ok(QJsonObject o = {}) {
  o.insert(QStringLiteral("ok"), true);
  return toJson(o);
}

QString fail(const QString& error) {
  return toJson(QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), error}});
}

// Runs one store operation for a SLOT. StoreError messages are written for the
// user and returned as they are; database failures are logged and reported
// generically (their text can mention SQL, never user content).
template <typename F>
QString storeCall(bool storeOpen, F&& body) {
  if (!storeOpen) return fail(QStringLiteral("Storage isn't ready yet"));
  try {
    return body();
  } catch (const locobrain_core::StoreError& e) {
    return fail(QString::fromUtf8(e.what()));
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] database error: " << e.what() << std::endl;
    return fail(QStringLiteral("Something went wrong saving your data"));
  }
}

}  // namespace



Engine::Engine() {
  QObject::connect(&autoTimer_, &QTimer::timeout, this, [this] { queueAutoRefresh(QString()); });
  setAppVersion(QStringLiteral(LOCOBRAIN_VERSION));
  setStatus(QStringLiteral("Starting…"));
  std::cerr << "[locobrain] backend created, version " << LOCOBRAIN_VERSION << std::endl;
}

Engine::~Engine() {
  cancelSearch();
  stopImport();
  stopMcp();
  stopEmbedder();
  stopLearner();
  if (backup_) backup_->cancel();
  if (gateway_ && gateway_->busy()) gateway_->stop();   // saved as "stopped"
  gateway_.reset();
  transport_.reset();
  store_.reset();
  wipeKey();
  std::cerr << "[locobrain] backend stopped" << std::endl;
}

void Engine::openStore(const QString& dir) {
  if (!QDir().mkpath(dir)) {
    setStatus(QStringLiteral("Couldn't create the data folder"));
    std::cerr << "[locobrain] can't create data folder" << std::endl;
    return;
  }
  QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  // 0.4.0: the engine moved from the app's backend into the core module;
  // bring its database once (else, as since 1.7, a pre-1.7 one).
  const auto moved = data_location::migrateIfNeeded(dir, data_location::appBackendDirs(dir) + data_location::legacyDirs());
  if (moved.copied) std::cerr << "[locobrain] database copied from the app's old folder" << std::endl;
  else if (!moved.error.isEmpty()) std::cerr << "[locobrain] couldn't copy the old database: " << moved.error.toStdString() << std::endl;
  dir_ = dir;
  dataPath_ = QDir(dir).filePath(QStringLiteral("locobrain.sqlite3"));
  setDataPath(dataPath_);

  // 0.4.0: settings for running without a window (server.json, optional).
  const auto server = server_settings::load(dir);
  serverMode_ = server.present;
  if (!server.error.isEmpty()) std::cerr << "[locobrain] " << server.error.toStdString() << ": ignored" << std::endl;
  if (!server.ollama.isEmpty()) {
    locobrain_core::set_ollama_address(server.ollama.toStdString());
    std::cerr << "[locobrain] Ollama address from server.json: " << locobrain_core::ollama_address() << std::endl;
  }

  // 2.4: an encrypted file stays shut until the view sends the passphrase,
  // or (0.4.0) the owner's passphrase file opens it.
  const bool fileEncrypted = locobrain_core::inspect_db_file(dataPath_.toStdString()) == locobrain_core::DbFile::Encrypted;
  setEncrypted(fileEncrypted);
  setUnattended(false);
  if (fileEncrypted && dbKey_.empty() && !server.passphraseFile.isEmpty()) {
    QString why;
    const QString pass = server_settings::readPassphrase(server.passphraseFile, &why);
    if (pass.isEmpty()) {
      std::cerr << "[locobrain] not unlocking at start: " << why.toStdString() << std::endl;
    } else {
      dbKey_ = pass.toStdString();
      setUnattended(true);
      std::cerr << "[locobrain] unlocking with the passphrase file" << std::endl;
    }
  }
  if (fileEncrypted && dbKey_.empty()) {
    setLocked(true);
    setReady(false);
    setStatus(QStringLiteral("Locked"));
    std::cerr << "[locobrain] database is encrypted: waiting for the passphrase" << std::endl;
    return;
  }

  try {
    store_ = std::make_unique<locobrain_core::Store>(dataPath_.toStdString(), locobrain_core::Store::Clock{}, dbKey_);
    setLocked(false);
    const int recovered = store_->recover_interrupted();
    const int imports = locobrain_core::recover_imports(*store_);
    const auto projects = store_->list_projects().size();
    std::cerr << "[locobrain] database open: schema " << locobrain_core::schema_version() << ", " << projects
              << " project(s)";
    if (recovered) std::cerr << ", " << recovered << " interrupted answer(s) marked stopped";
    if (imports) std::cerr << ", " << imports << " interrupted import(s) marked to refresh";
    std::cerr << std::endl;
    refreshProjects();
    setDefaultModel(q(store_->get_setting(kDefaultModelKey).value_or("")));
    const QString theme = q(store_->get_setting(kThemeKey).value_or("light"));
    setTheme(validTheme(theme) ? theme : QStringLiteral("light"));
    backupAuto_ = store_->get_setting("backup_auto").value_or("0") == "1";
    backupShare_ = store_->get_setting("backup_share").value_or("0") == "1";
    ensureOwnerKey(false);
    setReady(true);
    setStatus(QStringLiteral("Ready"));
    publishBackup();
  } catch (const locobrain_core::DbLocked&) {
    store_.reset();
    wipeKey();
    setUnattended(false);
    setLocked(true);
    setReady(false);
    setStatus(QStringLiteral("Locked"));
    std::cerr << "[locobrain] passphrase not accepted" << std::endl;
  } catch (const std::exception& e) {
    store_.reset();
    setReady(false);
    setStatus(QStringLiteral("Couldn't open the database: ") + QString::fromUtf8(e.what()));
    std::cerr << "[locobrain] database error: " << e.what() << std::endl;
  }
}

void Engine::start(LogosModuleContext* ctx) {
  ctx_ = ctx;
  openStore(data_location::chooseDir(QString::fromStdString(ctx_->instancePersistencePath())));
  if (store_) {
    startEmbedder();
    startLearner();
    syncMcp();
  }
  autoTimer_.start(autoRefreshMs);
  auto* transport = new LogosGatewayTransport(ctx_, this);
  startGateway(transport);
  transport_.reset(transport);
  startBackup(new LogosStorageTransport(ctx_, this));
  // AI Gateway's events reach us on the host's thread; handle them on ours.
  // Subscribe once AI Gateway has answered: on a server without it, a waiting
  // subscription would warn in the log every few seconds forever.
  QObject::connect(gateway_.get(), &Gateway::statusChanged, this, [this](const QJsonObject&) {
    if (gatewaySubscribed_ || !gateway_) return;
    const QString st = gateway_->state();
    if (st == QLatin1String("checking") || st == QLatin1String("missing")) return;
    gatewaySubscribed_ = true;
    subscribeGatewayEvents(
        *ctx_,
        [this](const QString& watchId) {
          QMetaObject::invokeMethod(this, [this, watchId] { if (gateway_) gateway_->onJobUpdate(watchId); }, Qt::QueuedConnection);
        },
        [this] {
          QMetaObject::invokeMethod(this, [this] { if (gateway_) gateway_->onModelsChanged(); }, Qt::QueuedConnection);
        });
  });
  std::cerr << "[locobrain] started (" << locobrain_core::engine_name() << ")" << std::endl;
}

void Engine::startForTests(GatewayTransport* transport, const QString& dir, StorageTransport* storage) {
  openStore(dir);
  if (store_) {
    startEmbedder();
    startLearner();
    syncMcp();
  }
  autoTimer_.start(autoRefreshMs);
  startGateway(transport);
  startBackup(storage);
}

void Engine::startGateway(GatewayTransport* transport) {
  gateway_ = std::make_unique<Gateway>(transport);
  QObject::connect(gateway_.get(), &Gateway::statusChanged, this, [this](const QJsonObject& st) {
    setGatewayJson(toJson(st));
  });
  QObject::connect(gateway_.get(), &Gateway::answerProgress, this,
                   [this](const QString& id, const QString& text) { onAnswerProgress(id, text); });
  QObject::connect(gateway_.get(), &Gateway::answerEnded, this,
                   [this](const QString& id, const QString& st, const QString& text, const QString& model,
                          const QString& error) { onAnswerEnded(id, st, text, model, error); });
  gateway_->start();
}

void Engine::wipeKey() {
  // Best effort: overwrite the bytes before the string is released.
  volatile char* p = dbKey_.empty() ? nullptr : &dbKey_[0];
  for (size_t i = 0; p && i < dbKey_.size(); ++i) p[i] = 0;
  dbKey_.clear();
}

void Engine::closeStore() {
  cancelSearch();
  stopImport();
  stopMcp();
  stopEmbedder();
  stopLearner();
  autoQueue_.clear();
  store_.reset();
  setReady(false);
}

void Engine::reopenStore() {
  openStore(dir_);
  if (store_) {
    startEmbedder();
    startLearner();
    syncMcp();
  }
}

namespace {
constexpr int kMinPassphrase = 8;
constexpr int kMaxPassphrase = 256;
QString passphraseProblem(const QString& p) {
  if (p.size() < kMinPassphrase) return QStringLiteral("Use at least 8 characters.");
  if (p.size() > kMaxPassphrase) return QStringLiteral("That passphrase is too long.");
  return QString();
}
}  // namespace

QString Engine::unlock(QString passphrase) {
  if (!locked() || store_) return fail(QStringLiteral("LocoBrain isn't locked."));
  if (passphrase.isEmpty()) return fail(QStringLiteral("Type your passphrase."));
  dbKey_ = passphrase.toStdString();
  reopenStore();
  if (!store_) {
    wipeKey();
    return fail(locked() ? QStringLiteral("That passphrase doesn't work.")
                         : QStringLiteral("Couldn't open the database."));
  }
  if (backup_) backup_->check();
  return ok();
}

QString Engine::enableEncryption(QString passphrase) {
  if (!store_) return fail(QStringLiteral("Storage isn't ready yet"));
  if (encrypted()) return fail(QStringLiteral("Your data is already encrypted."));
  if (const auto bad = passphraseProblem(passphrase); !bad.isEmpty()) return fail(bad);
  if (answerBusy() || importRunning_)
    return fail(QStringLiteral("Wait for the running answer or import to finish, then try again."));
  if (backup_ && (backup_->busy() || !backupPhase_.isEmpty()))
    return fail(QStringLiteral("A backup is running. Wait for it to finish."));
  closeStore();
  QString error;
  try {
    locobrain_core::encrypt_database(dataPath_.toStdString(), passphrase.toStdString());
    dbKey_ = passphrase.toStdString();
    std::cerr << "[locobrain] database encrypted" << std::endl;
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] encryption failed: " << e.what() << std::endl;
    error = QStringLiteral("Couldn't encrypt your data. Nothing was changed.");
  }
  reopenStore();
  if (!error.isEmpty()) return fail(error);
  if (!store_) return fail(QStringLiteral("Your data was encrypted but couldn't be reopened. Restart LocoBrain."));
  publishBackup();
  return ok();
}

QString Engine::changePassphrase(QString current, QString next) {
  if (!store_) return fail(QStringLiteral("Storage isn't ready yet"));
  if (!encrypted()) return fail(QStringLiteral("Your data isn't encrypted yet."));
  if (current.toStdString() != dbKey_) return fail(QStringLiteral("The current passphrase is wrong."));
  if (const auto bad = passphraseProblem(next); !bad.isEmpty()) return fail(bad);
  if (answerBusy() || importRunning_)
    return fail(QStringLiteral("Wait for the running answer or import to finish, then try again."));
  if (backup_ && (backup_->busy() || !backupPhase_.isEmpty()))
    return fail(QStringLiteral("A backup is running. Wait for it to finish."));
  closeStore();
  QString error;
  try {
    locobrain_core::change_passphrase(dataPath_.toStdString(), dbKey_, next.toStdString());
    dbKey_ = next.toStdString();
    std::cerr << "[locobrain] passphrase changed" << std::endl;
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] change passphrase failed: " << e.what() << std::endl;
    error = QStringLiteral("Couldn't change the passphrase. The old one still works.");
  }
  reopenStore();
  if (!error.isEmpty()) return fail(error);
  if (!store_) return fail(QStringLiteral("Couldn't reopen your data. Restart LocoBrain."));
  return ok();
}

void Engine::ensureOwnerKey(bool replace) {
  if (!store_ || dir_.isEmpty()) return;
  const QString path = QDir(dir_).filePath(QStringLiteral("owner.key"));
  const QFileInfo fi(path);
  if (!replace && locobrain_core::has_owner_key(*store_) && fi.isFile() && !fi.isSymLink()) return;
  if (fi.isSymLink()) QFile::remove(path);   // never write through a link
  const std::string key = locobrain_core::create_owner_key(*store_);
  QSaveFile f(path);
  bool written = f.open(QIODevice::WriteOnly);
  if (written) {
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QByteArray::fromStdString(key) + '\n');
    written = f.commit();
  }
  if (written) QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  std::cerr << "[locobrain] " << (written ? "owner key written to owner.key in the data folder" : "couldn't write owner.key")
            << std::endl;
  publishAgents();
}

QString Engine::rotateOwnerKey() {
  return storeCall(store_ != nullptr, [&]() -> QString {
    ensureOwnerKey(true);
    return ok();
  });
}

QString Engine::windowClosed() {
  // With a passphrase file the owner chose to stay open without a window
  // (a server, or agents working while the app is closed).
  if (unattended() || !encrypted() || !store_) return ok();
  if (answerBusy()) stopAnswer();
  if (importRunning_) cancelImport();
  return lockNow();
}

QString Engine::lockNow() {
  if (!encrypted()) return fail(QStringLiteral("Turn on encryption first."));
  if (!store_) return ok();
  if (answerBusy()) return fail(QStringLiteral("Stop the running answer first."));
  if (backup_ && (backup_->busy() || !backupPhase_.isEmpty()))
    return fail(QStringLiteral("A backup is running. Wait for it to finish."));
  closeStore();
  wipeKey();
  setUnattended(false);
  setLocked(true);
  setStatus(QStringLiteral("Locked"));
  setProjectsJson(QStringLiteral("[]"));
  setStreamJson(QString());
  setImportJson(QString());
  setLearnJson(QString());
  std::cerr << "[locobrain] locked" << std::endl;
  publishBackup();
  return ok();
}

// ── Backup to Logos Storage (2.6) ─────────────────────────────────────────────

void Engine::startBackup(StorageTransport* transport) {
  if (!transport) return;
  storageTransport_.reset(transport);
  backup_ = std::make_unique<Backup>(transport, this);
  backup_->setFolder(dir_);
  QObject::connect(backup_.get(), &Backup::statusChanged, this, [this](const QJsonObject&) { publishBackup(); });
  QObject::connect(&backupTimer_, &QTimer::timeout, this, [this] { backupTick(true); });
  backupTimer_.start(backupEveryMs);
  backup_->check();
  publishBackup();
}

void Engine::publishBackup() {
  QJsonObject o = backup_ ? backup_->status()
                          : QJsonObject{{QStringLiteral("state"), QStringLiteral("unavailable")},
                                        {QStringLiteral("busy"), false}, {QStringLiteral("phase"), QString()},
                                        {QStringLiteral("count"), 0}, {QStringLiteral("last"), QJsonValue(QJsonValue::Null)}};
  if (!backupPhase_.isEmpty()) {
    o.insert(QStringLiteral("busy"), true);
    o.insert(QStringLiteral("phase"), backupPhase_);
  }
  o.insert(QStringLiteral("auto"), backupAuto_);
  o.insert(QStringLiteral("share"), backupShare_);
  o.insert(QStringLiteral("encrypted"), encrypted());
  o.insert(QStringLiteral("result"), backupResult_.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(backupResult_));
  setBackupJson(toJson(o));
}

void Engine::backupResult(const QString& kind, bool okay, const QString& message, bool automatic) {
  backupResult_ = QJsonObject{{QStringLiteral("kind"), kind}, {QStringLiteral("ok"), okay},
                              {QStringLiteral("message"), message}, {QStringLiteral("auto"), automatic},
                              {QStringLiteral("seq"), static_cast<double>(++backupSeq_)}};
  std::cerr << "[locobrain] " << s(kind) << (okay ? " done" : " failed") << (automatic ? " (automatic)" : "") << std::endl;
  publishBackup();
}

QString Engine::checkBackup() {
  if (!backup_) return fail(QStringLiteral("Backup isn't available here."));
  backup_->check();
  return ok();
}

void Engine::backupTick(bool) {
  if (!backup_ || backup_->busy() || !backupPhase_.isEmpty()) return;
  backup_->check();   // keeps "Storage is running" current
  if (!backupAuto_ || !store_ || !encrypted() || dbKey_.empty()) return;
  const QJsonObject st = backup_->status();
  if (st.value(QStringLiteral("state")).toString() != QLatin1String("ready")) return;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (st.value(QStringLiteral("last")).isObject()) {
    const qint64 lastAt = static_cast<qint64>(st.value(QStringLiteral("last")).toObject().value(QStringLiteral("at")).toDouble());
    if (now - lastAt < backupMinGapMs) return;
    // Only when something changed since.
    qint64 changed = QFileInfo(dataPath_).lastModified().toMSecsSinceEpoch();
    const QFileInfo wal(dataPath_ + QStringLiteral("-wal"));
    if (wal.exists()) changed = std::max<qint64>(changed, wal.lastModified().toMSecsSinceEpoch());
    if (changed <= lastAt) return;
  }
  runBackup(true);
}

QString Engine::backupNow() { return runBackup(false); }

QString Engine::runBackup(bool automatic) {
  if (!backup_) return fail(QStringLiteral("Backup isn't available here."));
  if (!store_) return fail(QStringLiteral("Storage isn't ready yet"));
  if (!encrypted() || dbKey_.empty())
    return fail(QStringLiteral("Turn on encryption first. A backup is the encrypted file."));
  if (backup_->busy() || !backupPhase_.isEmpty()) return fail(QStringLiteral("A backup step is already running."));
  if (backup_->status().value(QStringLiteral("state")).toString() != QLatin1String("ready"))
    return fail(QStringLiteral("Logos Storage isn't running. Start it, then check again."));

  const QString tmp = QDir(dir_).filePath(QStringLiteral("backup-tmp"));
  QDir().mkpath(tmp);
  QFile::setPermissions(tmp, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  const QString file = QDir(tmp).filePath(QStringLiteral("snapshot.db"));
  backupPhase_ = QStringLiteral("snapshot");
  publishBackup();
  try {
    locobrain_core::snapshot_encrypted(dataPath_.toStdString(), dbKey_, file.toStdString());
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] backup snapshot failed: " << e.what() << std::endl;
    backupPhase_.clear();
    backupResult(QStringLiteral("backup"), false, QStringLiteral("Couldn't copy your data."), automatic);
    return fail(QStringLiteral("Couldn't copy your data."));
  }
  backupPhase_.clear();
  const qint64 size = QFileInfo(file).size();
  backup_->upload(file, size, [this, file, automatic](bool okay, const QString&, const QString& error) {
    QFile::remove(file);
    backupResult(QStringLiteral("backup"), okay, okay ? QStringLiteral("Backed up to Logos Storage.") : error, automatic);
  }, backupShare_);
  return ok();
}

QString Engine::restoreBackup(QString passphrase) {
  if (!backup_) return fail(QStringLiteral("Backup isn't available here."));
  const QJsonArray hist = backup_->history();
  if (hist.isEmpty()) return fail(QStringLiteral("There is no backup to restore yet. To restore one from another device, use its backup ID."));
  return startRestore(hist.at(0).toObject().value(QStringLiteral("cid")).toString(), passphrase);
}

QString Engine::restoreBackupFrom(QString cid, QString passphrase) {
  cid = cid.trimmed();
  static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9]{20,120}$"));
  if (!shape.match(cid).hasMatch()) return fail(QStringLiteral("That doesn't look like a backup ID. Copy it from the Backup card on the other device."));
  return startRestore(cid, passphrase);
}

QString Engine::setBackupShare(bool on) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->set_setting("backup_share", on ? "1" : "0");
    backupShare_ = on;
    publishBackup();
    return ok();
  });
}

QString Engine::startRestore(const QString& cid, const QString& passphrase) {
  if (!backup_) return fail(QStringLiteral("Backup isn't available here."));
  if (!store_) return fail(QStringLiteral("Storage isn't ready yet"));
  if (passphrase.isEmpty()) return fail(QStringLiteral("Type the passphrase the backup was made with."));
  if (answerBusy() || importRunning_)
    return fail(QStringLiteral("Wait for the running answer or import to finish, then try again."));
  if (backup_->busy() || !backupPhase_.isEmpty()) return fail(QStringLiteral("A backup step is already running."));
  if (backup_->status().value(QStringLiteral("state")).toString() != QLatin1String("ready"))
    return fail(QStringLiteral("Logos Storage isn't running. Start it, then check again."));

  const QString tmp = QDir(dir_).filePath(QStringLiteral("backup-tmp"));
  QDir().mkpath(tmp);
  QFile::setPermissions(tmp, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  const QString file = QDir(tmp).filePath(QStringLiteral("restore.db"));
  QFile::remove(file);
  const std::string pass = passphrase.toStdString();
  backup_->download(cid, file, [this, file, pass](bool okay, const QString& error) {
    if (!okay) {
      QFile::remove(file);
      backupResult(QStringLiteral("restore"), false, error, false);
      return;
    }
    finishRestore(file, pass);
  });
  return ok();
}

void Engine::finishRestore(const QString& file, const std::string& pass) {
  auto fail_restore = [this, &file](const QString& message) {
    QFile::remove(file);
    backupPhase_.clear();
    backupResult(QStringLiteral("restore"), false, message, false);
  };
  backupPhase_ = QStringLiteral("restoring");
  publishBackup();
  const auto chk = locobrain_core::check_database(file.toStdString(), pass);
  if (!chk.ok) {
    fail_restore(chk.problem == "locked"  ? QStringLiteral("That passphrase doesn't open this backup.")
                 : chk.problem == "newer" ? QStringLiteral("This backup is from a newer LocoBrain. Update LocoBrain first.")
                                          : QStringLiteral("The backup is damaged."));
    return;
  }
  if (!store_ || answerBusy() || importRunning_) {
    fail_restore(QStringLiteral("Finish the running answer or import, then try again."));
    return;
  }
  const std::string oldKey = dbKey_;
  closeStore();
  const QString before = dataPath_ + QStringLiteral(".before-restore");
  if (QFile::exists(before)) locobrain_core::wipe_file(before.toStdString());
  const bool hadOld = QFile::exists(dataPath_);
  if (hadOld && !QFile::rename(dataPath_, before)) {
    reopenStore();
    fail_restore(QStringLiteral("Couldn't move your current data aside. Nothing was changed."));
    return;
  }
  QFile::remove(dataPath_ + QStringLiteral("-wal"));
  QFile::remove(dataPath_ + QStringLiteral("-shm"));
  if (!QFile::rename(file, dataPath_)) {
    if (hadOld) QFile::rename(before, dataPath_);
    reopenStore();
    fail_restore(QStringLiteral("Couldn't put the backup in place. Nothing was changed."));
    return;
  }
  dbKey_ = pass;
  reopenStore();
  if (!store_) {
    // Put the previous data back.
    QFile::remove(dataPath_);
    QFile::remove(dataPath_ + QStringLiteral("-wal"));
    QFile::remove(dataPath_ + QStringLiteral("-shm"));
    if (hadOld) QFile::rename(before, dataPath_);
    dbKey_ = oldKey;
    reopenStore();
    backupPhase_.clear();
    backupResult(QStringLiteral("restore"), false,
                 QStringLiteral("Couldn't open the restored data. Your previous data is back."), false);
    return;
  }
  setStreamJson(QString());
  setImportJson(QString());
  setLearnJson(QString());
  backupPhase_.clear();
  backupResult(QStringLiteral("restore"), true,
               QStringLiteral("Restored. Your previous data is kept as locobrain.sqlite3.before-restore."), false);
  if (backup_) backup_->check();
}

QString Engine::setBackupAuto(bool on) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->set_setting("backup_auto", on ? "1" : "0");
    backupAuto_ = on;
    publishBackup();
    return ok();
  });
}

void Engine::aboutToUnload() {
  if (importRunning_) std::cerr << "[locobrain] closing: cancelling the import" << std::endl;
  stopImport();
  stopMcp();
  stopEmbedder();
  stopLearner();
  cancelSearch();
  if (backup_) backup_->cancel();
  if (gateway_ && gateway_->busy()) {
    std::cerr << "[locobrain] closing: stopping the answer being written" << std::endl;
    gateway_->stop();
  }
}

QString Engine::hello() {
  return toJson(QJsonObject{
      {QStringLiteral("ok"), true},
      {QStringLiteral("version"), appVersion()},
      {QStringLiteral("ready"), ready()},
      {QStringLiteral("status"), status()},
      {QStringLiteral("schema"), locobrain_core::schema_version()},
      {QStringLiteral("dataPath"), dataPath()},
      {QStringLiteral("encrypted"), encrypted()},
      {QStringLiteral("locked"), locked()},
  });
}

void Engine::refreshProjects() {
  QJsonArray arr;
  if (store_) {
    for (const auto& p : store_->list_projects()) {
      auto o = projectJson(p);
      o.insert(QStringLiteral("sourceCount"), static_cast<int>(locobrain_core::list_sources(*store_, p.id).size()));
      o.insert(QStringLiteral("passageCount"), static_cast<double>(locobrain_core::passage_count(*store_, p.id)));
      const auto fc = locobrain_core::fact_counts(*store_, p.id);
      o.insert(QStringLiteral("factCount"), fc.active);
      o.insert(QStringLiteral("candidateCount"), fc.candidates);
      arr.append(o);
    }
  }
  setProjectsJson(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
}

QString Engine::createProject(QString name) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto p = store_->create_project(s(name));
    refreshProjects();
    std::cerr << "[locobrain] project created " << p.id << std::endl;
    return ok({{QStringLiteral("project"), projectJson(p)}});
  });
}

QString Engine::renameProject(QString id, QString name) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->rename_project(s(id), s(name));
    refreshProjects();
    return ok({{QStringLiteral("project"), projectJson(*store_->get_project(s(id)))}});
  });
}

QString Engine::setProjectInstructions(QString id, QString instructions) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->set_project_instructions(s(id), s(instructions));
    refreshProjects();
    return ok({{QStringLiteral("project"), projectJson(*store_->get_project(s(id)))}});
  });
}

QString Engine::setProjectModel(QString id, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    std::optional<std::string> m;
    if (!model.trimmed().isEmpty()) m = s(model.trimmed());
    store_->set_project_model(s(id), m);
    refreshProjects();
    return ok({{QStringLiteral("project"), projectJson(*store_->get_project(s(id)))}});
  });
}

QString Engine::deleteProject(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (importBusyFor(id, QString()))
      throw locobrain_core::StoreError("A folder is being imported into this project. Cancel it first.");
    if (answerBusy()) {
      const auto c = store_->get_conversation(s(streamConversationId_));
      if (c && c->project_id == s(id)) {
        cancelSearch();
        if (gateway_ && gateway_->busy()) gateway_->stop();
      }
    }
    store_->delete_project(s(id));
    refreshProjects();
    syncMcp();
    std::cerr << "[locobrain] project deleted " << s(id) << std::endl;
    return ok();
  });
}

QString Engine::listConversations(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    QJsonArray arr;
    for (const auto& c : store_->list_conversations(s(projectId))) arr.append(conversationJson(c));
    return ok({{QStringLiteral("conversations"), arr}});
  });
}

// ── Chats (1.4) ──────────────────────────────────────────────────────────────

QString Engine::createConversation(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    const auto c = store_->create_conversation(s(projectId));
    refreshProjects();  // chat counts
    std::cerr << "[locobrain] chat created " << c.id << std::endl;
    return ok({{QStringLiteral("conversation"), conversationJson(c)}});
  });
}

QString Engine::renameConversation(QString id, QString title) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->rename_conversation(s(id), s(title));
    return ok({{QStringLiteral("conversation"), conversationJson(*store_->get_conversation(s(id)))}});
  });
}

QString Engine::deleteConversation(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (answerBusy() && streamConversationId_ == id) {
      cancelSearch();
      if (gateway_ && gateway_->busy()) gateway_->stop();
    }
    store_->delete_conversation(s(id));
    refreshProjects();
    std::cerr << "[locobrain] chat deleted " << s(id) << std::endl;
    return ok();
  });
}

QString Engine::listMessages(QString conversationId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto c = store_->get_conversation(s(conversationId));
    if (!c) throw locobrain_core::StoreError("chat not found");
    QJsonArray arr;
    for (const auto& m : store_->list_messages(c->id)) arr.append(messageJson(m));
    return ok({{QStringLiteral("conversation"), conversationJson(*c)}, {QStringLiteral("messages"), arr}});
  });
}

QString Engine::startTurn(QString conversationId, QString text, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (answerBusy()) throw locobrain_core::StoreError("Wait for the current answer to finish");
    // What to search memory by (a follow-up borrows the question before it).
    const std::string queryText = locobrain_core::memory_query(*store_, s(conversationId), s(text));
    auto t = locobrain_core::begin_turn(*store_, s(conversationId), s(text), s(model));
    refreshProjects();  // activity order
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(s(conversationId))));
    launchTurn(std::move(t), model, queryText, false);
    return ok(o);
  });
}

QString Engine::retryTurn(QString assistantMessageId, QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (answerBusy()) throw locobrain_core::StoreError("Wait for the current answer to finish");
    auto t = locobrain_core::begin_retry(*store_, s(assistantMessageId), s(model));
    refreshProjects();
    auto o = turnJson(t);
    o.insert(QStringLiteral("conversation"), conversationJson(*store_->get_conversation(t.assistant.conversation_id)));
    const std::string queryText = t.user.content;
    launchTurn(std::move(t), model, queryText, true);
    return ok(o);
  });
}

QString Engine::stopAnswer() {
  if (pendingTurn_) cancelSearch();
  else if (gateway_ && gateway_->busy()) gateway_->stop();
  return ok();
}

bool Engine::answerBusy() const { return pendingTurn_.has_value() || (gateway_ && gateway_->busy()); }

void Engine::launchTurn(locobrain_core::Turn t, const QString& model, const std::string& queryText,
                                  bool retry) {
  streamMessageId_ = q(t.assistant.id);
  streamConversationId_ = q(t.assistant.conversation_id);
  streamModel_ = model;
  streamCitations_ = QJsonArray();
  streamStage_.clear();
  const std::string embedModel = embeddingModel();
  const auto conv = store_->get_conversation(t.assistant.conversation_id);
  const bool meaning = conv && !embedModel.empty() && locobrain_core::worth_meaning_search(queryText) &&
                       locobrain_core::has_embeddings(*store_, conv->project_id, embedModel);
  if (!meaning) {
    finishTurn(std::move(t), model, std::nullopt, retry);
    return;
  }
  // Searching: embed the question off this thread. Ollama may first have to
  // load the embedding model again (it can unload it to make room for the
  // chat model), which takes a few seconds.
  if (queryThread_.joinable()) queryThread_.join();
  queryCancel_ = false;
  const std::string id = t.assistant.id;
  pendingTurn_ = std::move(t);
  pendingModel_ = model;
  pendingRetry_ = retry;
  streamStage_ = QStringLiteral("searching");
  publishStream(QStringLiteral("streaming"), QString(), model, QString());
  queryThread_ = std::thread([this, embedModel, queryText, id] {
    std::string error;
    const auto v = locobrain_core::Ollama().embed(embedModel, {locobrain_core::query_input(embedModel, queryText)},
                                                  &error, 30000, &queryCancel_);
    std::optional<locobrain_core::QueryVector> qv;
    if (v) qv = locobrain_core::QueryVector{embedModel, (*v)[0], locobrain_core::similarity_floor(embedModel)};
    else if (!queryCancel_) std::cerr << "[locobrain] question not embedded (" << error << "): keyword search only" << std::endl;
    QMetaObject::invokeMethod(
        this,
        [this, qv, id] {
          if (!pendingTurn_ || pendingTurn_->assistant.id != id) return;  // stopped meanwhile
          auto t = std::move(*pendingTurn_);
          pendingTurn_.reset();
          finishTurn(std::move(t), pendingModel_, qv, pendingRetry_);
        },
        Qt::QueuedConnection);
  });
}

void Engine::finishTurn(locobrain_core::Turn t, const QString& model,
                                  const std::optional<locobrain_core::QueryVector>& query, bool retry) {
  streamStage_.clear();
  try {
    locobrain_core::prepare_turn(*store_, t, 3000, query ? &*query : nullptr);
  } catch (const std::exception& e) {
    // The chat may have been deleted meanwhile.
    std::cerr << "[locobrain] turn not started: " << e.what() << std::endl;
    onAnswerEnded(q(t.assistant.id), QStringLiteral("error"), QString(), model,
                  QStringLiteral("Couldn't prepare the answer"));
    return;
  }
  streamCitations_ = citationsJson(t.assistant.citations);
  std::cerr << "[locobrain] turn " << (retry ? "retried" : "started") << " in chat " << t.assistant.conversation_id
            << ": " << t.prompt.size() << " message(s) to the model, " << t.passages << " memory passage(s)"
            << (query ? " (keywords + meaning)" : "") << std::endl;
  beginAnswer(q(t.assistant.id), q(t.assistant.conversation_id), model, promptJson(t));
}

void Engine::cancelSearch() {
  queryCancel_ = true;
  if (queryThread_.joinable()) queryThread_.join();
  if (!pendingTurn_) return;
  const QString id = q(pendingTurn_->assistant.id);
  const QString model = pendingModel_;
  pendingTurn_.reset();
  streamStage_.clear();
  onAnswerEnded(id, QStringLiteral("cancelled"), QString(), model, QString());
}

QString Engine::checkGateway() {
  if (gateway_) gateway_->check(true);
  return ok();
}

// ── Answers ──────────────────────────────────────────────────────────────────

void Engine::beginAnswer(const QString& messageId, const QString& conversationId, const QString& model,
                                   const QJsonArray& prompt) {
  streamMessageId_ = messageId;
  streamConversationId_ = conversationId;
  streamModel_ = model;
  lastSaveAt_ = QDateTime::currentMSecsSinceEpoch();
  publishStream(QStringLiteral("streaming"), QString(), model, QString());
  if (!gateway_ || !gateway_->startAnswer(messageId, model, prompt))
    onAnswerEnded(messageId, QStringLiteral("error"), QString(), model,
                  QStringLiteral("Another answer is still being written"));
}

void Engine::publishStream(const QString& status, const QString& text, const QString& model,
                                     const QString& error) {
  setStreamJson(toJson(QJsonObject{
      {QStringLiteral("messageId"), streamMessageId_},
      {QStringLiteral("conversationId"), streamConversationId_},
      {QStringLiteral("content"), text},
      {QStringLiteral("model"), model},
      {QStringLiteral("status"), status},
      {QStringLiteral("error"), error},
      {QStringLiteral("stage"), streamStage_},
      {QStringLiteral("citations"), streamCitations_},
  }));
}

void Engine::onAnswerProgress(const QString& messageId, const QString& text) {
  if (messageId != streamMessageId_) return;
  publishStream(QStringLiteral("streaming"), text, streamModel_, QString());
  // Saved every 1.5 s while it streams: a crash loses at most that.
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (store_ && now - lastSaveAt_ > 1500) {
    lastSaveAt_ = now;
    try {
      store_->update_message(s(messageId), s(text), "streaming");
    } catch (const std::exception& e) {
      std::cerr << "[locobrain] couldn't save an answer in progress: " << e.what() << std::endl;
    }
  }
}

void Engine::onAnswerEnded(const QString& messageId, const QString& state, const QString& text,
                                     const QString& model, const QString& error) {
  const QString status = state == QLatin1String("done")        ? QStringLiteral("complete")
                         : state == QLatin1String("cancelled") ? QStringLiteral("stopped")
                                                               : QStringLiteral("error");
  const QString err = status == QLatin1String("error") ? (error.isEmpty() ? QStringLiteral("The model couldn't answer") : error)
                                                       : QString();
  if (store_) {
    try {
      std::optional<std::string> e;
      if (!err.isEmpty()) e = s(err);
      std::optional<std::string> mod;
      if (!model.trimmed().isEmpty()) mod = s(model.trimmed());
      store_->update_message(s(messageId), s(text), s(status), e, mod);
      refreshProjects();
    } catch (const std::exception& ex) {
      // The chat may have been deleted while it was being answered.
      std::cerr << "[locobrain] couldn't save the answer: " << ex.what() << std::endl;
    }
  }
  std::cerr << "[locobrain] answer " << s(messageId) << " " << s(status) << ", " << text.size() << " chars" << std::endl;
  if (messageId == streamMessageId_) publishStream(status, text, model, err);
  if (status == QLatin1String("complete")) queueLearning(messageId);
}

QString Engine::chooseDefaultModel(QString model) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const QString m = model.trimmed();
    if (m.size() > 200) throw locobrain_core::StoreError("Model name is too long");
    store_->set_setting(kDefaultModelKey, s(m));
    setDefaultModel(m);
    std::cerr << "[locobrain] default model " << (m.isEmpty() ? std::string("cleared") : "set") << std::endl;
    return ok({{QStringLiteral("defaultModel"), m}});
  });
}

QString Engine::chooseTheme(QString theme) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!validTheme(theme)) throw locobrain_core::StoreError("Unknown theme");
    store_->set_setting(kThemeKey, s(theme));
    setTheme(theme);
    std::cerr << "[locobrain] theme " << s(theme) << std::endl;
    return ok({{QStringLiteral("theme"), theme}});
  });
}

// ── Memory (2.1) ─────────────────────────────────────────────────────────────

bool Engine::importBusyFor(const QString& projectId, const QString& sourceId) const {
  if (!importRunning_) return false;
  if (!projectId.isEmpty() && projectId == importProjectId_) return true;
  return !sourceId.isEmpty() && sourceId == importSourceId_;
}

QString Engine::listSources(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    QJsonArray arr;
    for (const auto& src : locobrain_core::list_sources(*store_, s(projectId))) arr.append(sourceJson(src));
    return ok({{QStringLiteral("sources"), arr}});
  });
}

QString Engine::getSource(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::get_source(*store_, s(id));
    if (!src) throw locobrain_core::StoreError("source not found");
    return ok({{QStringLiteral("source"), sourceJson(*src, true)}});
  });
}

QString Engine::addNote(QString projectId, QString title, QString body) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::add_note(*store_, s(projectId), s(title), s(body));
    refreshProjects();
    std::cerr << "[locobrain] note added " << src.id << ": " << src.passage_count << " passage(s)" << std::endl;
    wakeEmbedder();
    return ok({{QStringLiteral("source"), sourceJson(src, true)}});
  });
}

QString Engine::updateNote(QString id, QString title, QString body) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::update_note(*store_, s(id), s(title), s(body));
    refreshProjects();
    wakeEmbedder();
    return ok({{QStringLiteral("source"), sourceJson(*locobrain_core::get_source(*store_, s(id)), true)}});
  });
}

QString Engine::deleteSource(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::get_source(*store_, s(id));
    if (!src) throw locobrain_core::StoreError("source not found");
    if (importBusyFor(src->kind == "folder" ? q(src->project_id) : QString(), id))
      throw locobrain_core::StoreError("This folder is being imported. Cancel the import first.");
    locobrain_core::delete_source(*store_, s(id));
    refreshProjects();
    std::cerr << "[locobrain] source deleted " << s(id) << std::endl;
    return ok();
  });
}

QString Engine::importFolder(QString projectId, QString path) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto project = store_->get_project(s(projectId));
    if (!project) throw locobrain_core::StoreError("project not found");
    // Quick checks here so the dialog can say what's wrong; the import
    // repeats them (and more) on its thread.
    QString p = path.trimmed();
    if (p.startsWith(QLatin1String("file://"))) p = p.mid(7);
    if (p == QLatin1String("~") || p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
    if (p.isEmpty()) throw locobrain_core::StoreError("Choose a folder to import");
    const QFileInfo fi(p);
    if (!fi.isAbsolute()) throw locobrain_core::StoreError("Use the folder's full path");
    if (!fi.exists()) throw locobrain_core::StoreError("Folder not found");
    if (!fi.isDir()) throw locobrain_core::StoreError("That's a file, not a folder");
    if (importRunning_ && importAuto_) stopImport();  // a quiet refresh gives way
    return startImport(projectId, p, QString());
  });
}

QString Engine::refreshSource(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::get_source(*store_, s(id));
    if (!src || src->kind != "folder") throw locobrain_core::StoreError("Only imported folders can be refreshed");
    if (importRunning_ && importAuto_) stopImport();
    return startImport(q(src->project_id), q(src->path_or_ref), id);
  });
}

QString Engine::cancelImport() {
  if (importRunning_) importCancel_ = true;
  return ok();
}

void Engine::waitForImport() {
  if (importThread_.joinable()) importThread_.join();
}

void Engine::stopImport() {
  importCancel_ = true;
  if (importThread_.joinable()) importThread_.join();
  if (importRunning_ && importAuto_) {
    // A quiet refresh stopped for a manual import: forget it entirely.
    ++importSeq_;
    importRunning_ = false;
    importAuto_ = false;
    importSourceId_.clear();
  }
}

void Engine::publishImport(const QJsonObject& o) { setImportJson(toJson(o)); }

QString Engine::startImport(const QString& projectId, const QString& path, const QString& refreshId,
                                      bool automatic) {
  if (importRunning_) throw locobrain_core::StoreError("An import is already running. Wait for it or cancel it.");
  if (importThread_.joinable()) importThread_.join();  // the last one, already finished
  if (dataPath_.isEmpty() || !store_) throw locobrain_core::StoreError("Storage isn't ready yet");

  importCancel_ = false;
  importRunning_ = true;
  importAuto_ = automatic;
  const quint64 seq = ++importSeq_;
  importProjectId_ = projectId;
  importSourceId_ = refreshId;
  const QString title = QFileInfo(path).fileName();
  QJsonObject base{
      {QStringLiteral("projectId"), projectId},
      {QStringLiteral("sourceId"), refreshId},
      {QStringLiteral("title"), title},
      {QStringLiteral("state"), QStringLiteral("scanning")},
      {QStringLiteral("filesTotal"), 0},
      {QStringLiteral("filesDone"), 0},
      {QStringLiteral("error"), QString()},
      {QStringLiteral("auto"), automatic},
  };
  publishImport(base);
  if (!automatic)
    std::cerr << "[locobrain] import started in project " << s(projectId) << (refreshId.isEmpty() ? "" : " (refresh)")
              << std::endl;

  const std::string db = s(dataPath_), project = s(projectId), folder = s(path), refresh = s(refreshId);
  const std::string key = dbKey_;
  importThread_ = std::thread([this, db, key, project, folder, refresh, base, automatic, seq]() {
    QJsonObject result = base;
    try {
      locobrain_core::Store worker(db, {}, key);  // this thread's own connection
      auto progress = [this, base, seq](const locobrain_core::ImportProgress& pr) {
        QJsonObject o = base;
        o.insert(QStringLiteral("state"), q(pr.stage));
        o.insert(QStringLiteral("filesTotal"), static_cast<double>(pr.files_total));
        o.insert(QStringLiteral("filesDone"), static_cast<double>(pr.files_done));
        QMetaObject::invokeMethod(this, [this, o, seq] { if (importRunning_ && seq == importSeq_) publishImport(o); }, Qt::QueuedConnection);
      };
      const auto report = refresh.empty()
                              ? locobrain_core::import_folder(worker, project, folder, {}, progress, &importCancel_)
                              : locobrain_core::refresh_folder(worker, refresh, {}, progress, &importCancel_);
      result.insert(QStringLiteral("sourceId"), q(report.source_id));
      result.insert(QStringLiteral("state"), report.cancelled ? QStringLiteral("cancelled") : QStringLiteral("done"));
      result.insert(QStringLiteral("added"), static_cast<double>(report.added));
      result.insert(QStringLiteral("updated"), static_cast<double>(report.updated));
      result.insert(QStringLiteral("unchanged"), static_cast<double>(report.unchanged));
      result.insert(QStringLiteral("removed"), static_cast<double>(report.removed));
      result.insert(QStringLiteral("skipped"),
                    static_cast<double>(report.skipped_not_text + report.skipped_too_large +
                                        report.skipped_over_limit + report.skipped_unreadable));
      result.insert(QStringLiteral("passages"), static_cast<double>(report.passages));
      result.insert(QStringLiteral("truncated"), report.truncated);
      const size_t files = report.added + report.updated + report.unchanged;
      result.insert(QStringLiteral("filesTotal"), static_cast<double>(files));
      result.insert(QStringLiteral("filesDone"), static_cast<double>(files));
      const bool changed = report.added + report.updated + report.removed > 0;
      if (!automatic || changed)
      std::cerr << "[locobrain] " << (automatic ? "auto-refresh " : "import ") << (report.cancelled ? "cancelled" : "done") << " (" << report.source_id
                << "): " << report.added << " added, " << report.updated << " updated, " << report.unchanged
                << " unchanged, " << report.removed << " removed, "
                << (report.skipped_not_text + report.skipped_too_large + report.skipped_over_limit +
                    report.skipped_unreadable)
                << " skipped, " << report.passages << " passage(s)" << std::endl;
    } catch (const locobrain_core::StoreError& e) {
      result.insert(QStringLiteral("state"), QStringLiteral("error"));
      result.insert(QStringLiteral("error"), QString::fromUtf8(e.what()));
      std::cerr << "[locobrain] import refused" << std::endl;  // the reason may name the folder
    } catch (const std::exception& e) {
      result.insert(QStringLiteral("state"), QStringLiteral("error"));
      result.insert(QStringLiteral("error"), QStringLiteral("The import failed"));
      std::cerr << "[locobrain] import failed: " << e.what() << std::endl;
    }
    QMetaObject::invokeMethod(
        this,
        [this, result, seq] {
          if (seq != importSeq_) return;  // replaced by a newer import meanwhile
          importRunning_ = false;
          importAuto_ = false;
          importSourceId_.clear();
          publishImport(result);
          refreshProjects();
          wakeEmbedder();
          if (!autoQueue_.isEmpty()) QTimer::singleShot(0, this, [this] { runAutoRefresh(); });
        },
        Qt::QueuedConnection);
  });
  return ok({{QStringLiteral("sourceId"), refreshId}});
}

QString Engine::browseFolder(QString path) {
  QString p = path.trimmed();
  if (p.startsWith(QLatin1String("file://"))) p = p.mid(7);
  if (p.isEmpty() || p == QLatin1String("~")) p = QDir::homePath();
  else if (p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
  const QFileInfo fi(p);
  if (!fi.isAbsolute() || !fi.exists() || !fi.isDir()) return fail(QStringLiteral("Folder not found"));
  const QString canonical = fi.canonicalFilePath();
  QDir dir(canonical);
  // Hidden folders and symlinks are left out (the import skips them too).
  const auto entries = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                                         QDir::Name | QDir::IgnoreCase);
  QJsonArray folders;
  constexpr int kMax = 1000;
  for (const auto& e : entries) {
    if (folders.size() >= kMax) break;
    folders.append(QJsonObject{{QStringLiteral("name"), e.fileName()}, {QStringLiteral("path"), e.absoluteFilePath()}});
  }
  QString parent;
  QDir up(canonical);
  if (up.cdUp() && up.absolutePath() != canonical) parent = up.absolutePath();
  return ok({
      {QStringLiteral("path"), canonical},
      {QStringLiteral("parent"), parent},
      {QStringLiteral("home"), QDir::homePath()},
      {QStringLiteral("folders"), folders},
      {QStringLiteral("truncated"), entries.size() > kMax},
  });
}

QString Engine::searchMemory(QString projectId, QString query) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    const auto qv = queryVector(s(projectId), s(query), 15000);
    const auto hits = locobrain_core::search_hybrid(*store_, s(projectId), s(query), qv ? &*qv : nullptr, 12);
    QJsonArray arr;
    for (const auto& h : hits) arr.append(hitJson(h, 600));
    return ok({{QStringLiteral("results"), arr}});
  });
}

// ── Meaning search (2.2) ─────────────────────────────────────────────────────

void Engine::publishEmbed(const QJsonObject& o) { setEmbedJson(toJson(o)); }

std::string Engine::embeddingModel() {
  std::lock_guard<std::mutex> lock(embedMx_);
  return embedModel_;
}

void Engine::startEmbedder() {
  if (dataPath_.isEmpty() || !store_ || embedThread_.joinable()) return;
  embedStop_ = false;
  publishEmbed({{QStringLiteral("state"), QStringLiteral("checking")},
                {QStringLiteral("model"), QString()},
                {QStringLiteral("address"), q(locobrain_core::ollama_address())}});
  const std::string db = s(dataPath_);
  const std::string key = dbKey_;
  embedThread_ = std::thread([this, db, key] { embedLoop(db, key); });
}

void Engine::stopEmbedder() {
  {
    std::lock_guard<std::mutex> lock(embedMx_);
    embedStop_ = true;
    embedWake_ = true;
  }
  embedCv_.notify_all();
  if (embedThread_.joinable()) embedThread_.join();
}

void Engine::wakeEmbedder() {
  {
    std::lock_guard<std::mutex> lock(embedMx_);
    embedWake_ = true;
  }
  embedCv_.notify_all();
}

QString Engine::checkEmbeddings() {
  wakeEmbedder();
  return ok();
}

void Engine::embedLoop(const std::string& dbPath, const std::string& key) {
  using namespace std::chrono_literals;
  const locobrain_core::Ollama ollama;
  const QString address = q(ollama.address());
  std::unique_ptr<locobrain_core::Store> store;
  try {
    store = std::make_unique<locobrain_core::Store>(dbPath, locobrain_core::Store::Clock{}, key);  // this thread's own connection
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] meaning search off: " << e.what() << std::endl;
    return;
  }
  std::string lastState;
  auto publish = [&](const QString& state, const std::string& model, const locobrain_core::EmbeddingProgress& p,
                     const std::string& error) {
    QJsonObject o{
        {QStringLiteral("state"), state},
        {QStringLiteral("model"), q(model)},
        {QStringLiteral("done"), static_cast<double>(p.done)},
        {QStringLiteral("total"), static_cast<double>(p.total)},
        {QStringLiteral("address"), address},
        {QStringLiteral("error"), q(error)},
    };
    QMetaObject::invokeMethod(this, [this, o] { publishEmbed(o); }, Qt::QueuedConnection);
    // Logs: state changes only, counts and model names, never text.
    const std::string key = s(state) + "|" + model + "|" + error;
    if (key != lastState) {
      lastState = key;
      if (state == QLatin1String("offline"))
        std::cerr << "[locobrain] meaning search off: Ollama not reachable at " << ollama.address() << " (" << error << ")" << std::endl;
      else if (state == QLatin1String("noModel"))
        std::cerr << "[locobrain] meaning search off: no embedding model in Ollama" << std::endl;
      else if (state == QLatin1String("indexing"))
        std::cerr << "[locobrain] meaning search: indexing with " << model << ", " << p.done << " of " << p.total << " passage(s) done" << std::endl;
      else if (state == QLatin1String("ready"))
        std::cerr << "[locobrain] meaning search on: " << model << ", " << p.done << " passage(s)" << std::endl;
      else if (state == QLatin1String("error"))
        std::cerr << "[locobrain] meaning search: embedding failed (" << error << ")" << std::endl;
    }
  };
  auto setModel = [&](const std::string& m) {
    std::lock_guard<std::mutex> lock(embedMx_);
    embedModel_ = m;
  };
  // Waits until woken (new passages, Check again) or the time passes.
  auto rest = [&](std::chrono::seconds d) {
    std::unique_lock<std::mutex> lock(embedMx_);
    embedCv_.wait_for(lock, d, [&] { return embedWake_ || embedStop_.load(); });
    embedWake_ = false;
  };

  while (!embedStop_) {
    std::string error;
    const auto installed = ollama.models(&error, 3000, &embedStop_);
    if (embedStop_) break;
    if (!installed) {
      setModel("");
      publish(QStringLiteral("offline"), "", {}, error);
      rest(30s);
      continue;
    }
    const auto model = locobrain_core::pick_embedding_model(*installed);
    if (!model) {
      setModel("");
      publish(QStringLiteral("noModel"), "", {}, "");
      rest(30s);
      continue;
    }
    setModel(*model);
    bool failed = false;
    try {
      while (!embedStop_) {
        const auto batch = locobrain_core::passages_to_embed(*store, *model, 16);
        const auto progress = locobrain_core::embedding_progress(*store, *model);
        if (batch.empty()) {
          // Remembered facts (2.3) get vectors too, after the passages.
          const auto facts = locobrain_core::facts_to_embed(*store, *model, 16);
          if (!facts.empty()) {
            std::vector<std::string> in;
            for (const auto& f : facts) in.push_back(locobrain_core::passage_input(*model, "", f.text));
            const auto fv = ollama.embed(*model, in, &error, 120000, &embedStop_);
            if (embedStop_) break;
            if (fv) {
              locobrain_core::Transaction tx(store->db());
              for (size_t k = 0; k < facts.size(); ++k)
                locobrain_core::store_fact_embedding(*store, facts[k].id, *model, (*fv)[k]);
              tx.commit();
              continue;
            }
          }
          publish(QStringLiteral("ready"), *model, progress, "");
          break;
        }
        publish(QStringLiteral("indexing"), *model, progress, "");
        std::vector<std::string> inputs;
        for (const auto& p : batch) inputs.push_back(locobrain_core::passage_input(*model, p.heading, p.text));
        const auto vectors = ollama.embed(*model, inputs, &error, 120000, &embedStop_);
        if (embedStop_) break;
        if (!vectors) {
          publish(QStringLiteral("error"), *model, progress, error);
          failed = true;
          break;
        }
        locobrain_core::Transaction tx(store->db());
        for (size_t k = 0; k < batch.size(); ++k)
          locobrain_core::store_embedding(*store, batch[k].id, *model, (*vectors)[k]);
        tx.commit();
      }
    } catch (const std::exception& e) {
      publish(QStringLiteral("error"), *model, {}, "couldn't save embeddings");
      std::cerr << "[locobrain] meaning search: database error: " << e.what() << std::endl;
      failed = true;
    }
    if (embedStop_) break;
    rest(failed ? 30s : 120s);
  }
}

std::optional<locobrain_core::QueryVector> Engine::queryVector(const std::string& projectId,
                                                                          const std::string& text, int timeoutMs) {
  const std::string model = embeddingModel();
  if (model.empty() || !store_ || !locobrain_core::worth_meaning_search(text)) return std::nullopt;
  if (!locobrain_core::has_embeddings(*store_, projectId, model)) return std::nullopt;
  std::string error;
  // On this thread (the memory search box): on failure, keywords only.
  const auto v = locobrain_core::Ollama().embed(model, {locobrain_core::query_input(model, text)}, &error, timeoutMs);
  if (!v) {
    std::cerr << "[locobrain] question not embedded (" << error << "): keyword search only" << std::endl;
    return std::nullopt;
  }
  return locobrain_core::QueryVector{model, std::move((*v)[0]), locobrain_core::similarity_floor(model)};
}

// ── Automatic refresh (2.3) ──────────────────────────────────────────────────

QString Engine::projectOpened(QString projectId) {
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (now - openedAt_.value(projectId, 0) >= openRecheckMs) {
    openedAt_.insert(projectId, now);
    queueAutoRefresh(projectId);
  }
  return ok();
}

void Engine::queueAutoRefresh(const QString& projectId) {
  if (!store_) return;
  try {
    std::vector<locobrain_core::Project> projects;
    if (projectId.isEmpty()) projects = store_->list_projects();
    else if (auto p = store_->get_project(s(projectId))) projects.push_back(*p);
    for (const auto& p : projects)
      for (const auto& src : locobrain_core::list_sources(*store_, p.id))
        if (src.kind == "folder" && !autoQueue_.contains(q(src.id))) autoQueue_.append(q(src.id));
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] auto-refresh: " << e.what() << std::endl;
  }
  runAutoRefresh();
}

void Engine::runAutoRefresh() {
  // One at a time, and never over the user's own import.
  while (!importRunning_ && !autoQueue_.isEmpty() && store_) {
    const QString id = autoQueue_.takeFirst();
    const auto src = locobrain_core::get_source(*store_, s(id));
    if (!src || src->kind != "folder") continue;
    if (!QFileInfo(q(src->path_or_ref)).isDir()) continue;  // gone or unplugged: the card says so on a manual refresh
    try {
      startImport(q(src->project_id), q(src->path_or_ref), id, true);
    } catch (const std::exception&) {
    }
    return;
  }
}

// ── Remembered facts (2.3) ───────────────────────────────────────────────────

QString Engine::listFacts(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    QJsonArray arr;
    for (const auto& f : locobrain_core::list_facts(*store_, s(projectId))) arr.append(factJson(f));
    return ok({{QStringLiteral("facts"), arr}});
  });
}

QString Engine::addFact(QString projectId, QString text) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto f = locobrain_core::add_fact(*store_, s(projectId), s(text), "active", "manual");
    if (!f) throw locobrain_core::StoreError("LocoBrain already knows that");
    refreshProjects();
    wakeEmbedder();
    std::cerr << "[locobrain] fact remembered " << f->id << std::endl;
    return ok({{QStringLiteral("fact"), factJson(*f)}});
  });
}

QString Engine::updateFact(QString id, QString text) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::update_fact(*store_, s(id), s(text));
    wakeEmbedder();
    return ok({{QStringLiteral("fact"), factJson(*locobrain_core::get_fact(*store_, s(id)))}});
  });
}

QString Engine::setFactStatus(QString id, QString status) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (status != QLatin1String("active") && status != QLatin1String("rejected"))
      throw locobrain_core::StoreError("A fact can be accepted or rejected");
    locobrain_core::set_fact_status(*store_, s(id), s(status));
    refreshProjects();
    std::cerr << "[locobrain] fact " << s(id) << " " << (status == QLatin1String("active") ? "accepted" : "rejected") << std::endl;
    return ok();
  });
}

QString Engine::deleteFact(QString id) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::delete_fact(*store_, s(id));
    refreshProjects();
    return ok();
  });
}

QString Engine::setProjectLearning(QString projectId, QString mode) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->set_project_learning(s(projectId), s(mode));
    refreshProjects();
    std::cerr << "[locobrain] learning " << s(mode) << " in project " << s(projectId) << std::endl;
    return ok();
  });
}

void Engine::startLearner() {
  if (dataPath_.isEmpty() || !store_ || learnThread_.joinable()) return;
  learnStop_ = false;
  const std::string db = s(dataPath_);
  const std::string key = dbKey_;
  learnThread_ = std::thread([this, db, key] { learnLoop(db, key); });
}

void Engine::stopLearner() {
  {
    std::lock_guard<std::mutex> lock(learnMx_);
    learnStop_ = true;
    learnQueue_.clear();
  }
  learnCv_.notify_all();
  if (learnThread_.joinable()) learnThread_.join();
}

void Engine::queueLearning(const QString& answerId) {
  if (!store_) return;
  try {
    const auto answer = store_->get_message(s(answerId));
    if (!answer) return;
    const auto conv = store_->get_conversation(answer->conversation_id);
    if (!conv) return;
    const auto project = store_->get_project(conv->project_id);
    if (!project || project->learning == "off") return;
    {
      std::lock_guard<std::mutex> lock(learnMx_);
      if (learnQueue_.size() >= 20) return;  // never let it pile up
      learnQueue_.push_back({conv->project_id, conv->id, answer->id});
    }
    learnCv_.notify_all();
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] learning not queued: " << e.what() << std::endl;
  }
}

void Engine::waitForLearning(int timeoutMs) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (std::chrono::steady_clock::now() < deadline) {
    {
      std::lock_guard<std::mutex> lock(learnMx_);
      if (learnQueue_.empty() && !learnBusy_) return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
}

void Engine::learnLoop(const std::string& dbPath, const std::string& key) {
  std::unique_ptr<locobrain_core::Store> store;
  try {
    store = std::make_unique<locobrain_core::Store>(dbPath, locobrain_core::Store::Clock{}, key);
  } catch (const std::exception& e) {
    std::cerr << "[locobrain] learning off: " << e.what() << std::endl;
    return;
  }
  while (true) {
    LearnJob job;
    {
      std::unique_lock<std::mutex> lock(learnMx_);
      learnCv_.wait(lock, [&] { return learnStop_.load() || !learnQueue_.empty(); });
      if (learnStop_) return;
      job = learnQueue_.front();
      learnQueue_.erase(learnQueue_.begin());
      learnBusy_ = true;
    }
    try {
      learnOne(*store, job);
    } catch (const std::exception& e) {
      std::cerr << "[locobrain] learning failed: " << e.what() << std::endl;
    }
    std::lock_guard<std::mutex> lock(learnMx_);
    learnBusy_ = false;
  }
}

void Engine::learnOne(locobrain_core::Store& store, const LearnJob& job) {
  const auto answer = store.get_message(job.answerId);
  const auto project = store.get_project(job.projectId);
  if (!answer || !project || answer->status != "complete" || project->learning == "off") return;
  // The question this answers.
  std::string question;
  const auto history = store.list_messages(job.conversationId, 200);
  for (size_t i = 0; i < history.size(); ++i)
    if (history[i].id == answer->id) {
      for (size_t j = i; j-- > 0;)
        if (history[j].role == "user") {
          question = history[j].content;
          break;
        }
      break;
    }
  // "hi", "thanks": nothing to learn.
  if (locobrain_core::query_terms(question).size() < 3) return;

  auto publish = [this, job](const QString& state, int added, int remembered, const std::string& error) {
    QJsonObject o{
        {QStringLiteral("projectId"), q(job.projectId)},
        {QStringLiteral("conversationId"), q(job.conversationId)},
        {QStringLiteral("messageId"), q(job.answerId)},
        {QStringLiteral("state"), state},
        {QStringLiteral("added"), added},
        {QStringLiteral("remembered"), remembered},
        {QStringLiteral("error"), q(error)},
    };
    QMetaObject::invokeMethod(
        this,
        [this, o] {
          QJsonObject out = o;
          out.insert(QStringLiteral("seq"), static_cast<double>(++learnSeq_));
          setLearnJson(toJson(out));
          if (o.value(QStringLiteral("state")) == QLatin1String("done")) {
            refreshProjects();
            wakeEmbedder();
          }
        },
        Qt::QueuedConnection);
  };

  // The passages the answer was given back its facts.
  std::vector<std::string> sources;
  for (const auto& v : citationsJson(answer->citations)) {
    const auto c = v.toObject();
    if (c.value(QStringLiteral("kind")).toString() == QLatin1String("fact")) continue;
    sources.push_back(s(c.value(QStringLiteral("label")).toString() + QStringLiteral("\n") +
                        c.value(QStringLiteral("text")).toString()));
  }
  std::vector<std::string> known;
  for (const auto& f : locobrain_core::list_facts(store, job.projectId)) known.push_back(f.text);

  const locobrain_core::Ollama ollama;
  std::string error;
  const auto installed = ollama.models(&error, 3000, &learnStop_);
  if (!installed) {
    std::cerr << "[locobrain] learning skipped: Ollama not reachable (" << error << ")" << std::endl;
    return;
  }
  const auto model = locobrain_core::pick_chat_model(*installed, answer->model.value_or(""));
  if (!model) {
    std::cerr << "[locobrain] learning skipped: no chat model in Ollama" << std::endl;
    return;
  }
  publish(QStringLiteral("learning"), 0, 0, "");
  const auto reply = ollama.chat(*model, locobrain_core::learning_prompt(project->name, known, question, answer->content, sources),
                                 &error, 180000, &learnStop_);
  if (learnStop_) return;
  if (!reply) {
    std::cerr << "[locobrain] learning failed (" << error << ")" << std::endl;
    publish(QStringLiteral("error"), 0, 0, error);
    return;
  }
  const auto proposed = locobrain_core::parse_learned(*reply);
  const auto vetted = locobrain_core::vet_learned(proposed, question, sources);
  int added = 0, remembered = 0;
  for (const auto& f : vetted) {
    const bool now = project->learning == "auto" && f.origin == "user";
    try {
      if (locobrain_core::add_fact(store, job.projectId, f.text, now ? "active" : "candidate", f.origin,
                                   job.conversationId, job.answerId))
        (now ? remembered : added) += 1;
    } catch (const locobrain_core::StoreError&) {
    }
  }
  std::cerr << "[locobrain] learned from answer " << job.answerId << " with " << *model << ": " << proposed.size()
            << " proposed, " << vetted.size() << " kept, " << added << " to review, " << remembered << " remembered"
            << std::endl;
  publish(QStringLiteral("done"), added, remembered, "");
}

// ── Memory map (2.3) ─────────────────────────────────────────────────────────

QString Engine::memoryMap(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    QElapsedTimer timer;
    timer.start();
    const auto m = locobrain_core::build_memory_map(*store_, s(projectId), embeddingModel());
    QJsonArray topics, docs, links, facts;
    for (const auto& t : m.topics) {
      QJsonArray terms;
      for (const auto& w : t.terms) terms.append(q(w));
      topics.append(QJsonObject{{QStringLiteral("label"), q(t.label)}, {QStringLiteral("terms"), terms},
                                {QStringLiteral("x"), t.x}, {QStringLiteral("y"), t.y}, {QStringLiteral("r"), t.r},
                                {QStringLiteral("docs"), t.docs}, {QStringLiteral("passages"), t.passages}});
    }
    for (const auto& d : m.docs)
      docs.append(QJsonObject{{QStringLiteral("id"), q(d.id)}, {QStringLiteral("kind"), q(d.kind)},
                              {QStringLiteral("label"), q(d.label)}, {QStringLiteral("path"), q(d.path)},
                              {QStringLiteral("rootTitle"), q(d.root_title)}, {QStringLiteral("rootId"), q(d.root_id)}, {QStringLiteral("topic"), d.topic},
                              {QStringLiteral("passages"), d.passages}, {QStringLiteral("x"), d.x},
                              {QStringLiteral("y"), d.y}, {QStringLiteral("r"), d.r}});
    for (const auto& l : m.links)
      links.append(QJsonObject{{QStringLiteral("a"), l.a}, {QStringLiteral("b"), l.b},
                               {QStringLiteral("weight"), l.weight}, {QStringLiteral("topics"), l.topics}});
    for (const auto& f : m.facts)
      facts.append(QJsonObject{{QStringLiteral("id"), q(f.id)}, {QStringLiteral("text"), q(f.text)},
                               {QStringLiteral("topic"), f.topic}, {QStringLiteral("x"), f.x}, {QStringLiteral("y"), f.y}});
    std::cerr << "[locobrain] memory map: " << m.mode << ", " << m.topics.size() << " topic(s), " << m.docs.size()
              << " document(s), " << m.links.size() << " link(s) in " << timer.elapsed() << " ms" << std::endl;
    return ok({{QStringLiteral("mode"), q(m.mode)}, {QStringLiteral("width"), m.width},
               {QStringLiteral("height"), m.height}, {QStringLiteral("topics"), topics},
               {QStringLiteral("docs"), docs}, {QStringLiteral("links"), links}, {QStringLiteral("facts"), facts},
               {QStringLiteral("hiddenDocs"), m.hidden_docs}});
  });
}

QString Engine::sourcePassages(QString sourceId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    const auto src = locobrain_core::get_source(*store_, s(sourceId));
    if (!src || (src->kind != "note" && src->kind != "file")) throw locobrain_core::StoreError("source not found");
    std::string rootTitle = src->title;
    if (src->parent_id)
      if (auto parent = locobrain_core::get_source(*store_, *src->parent_id)) rootTitle = parent->title;
    auto st = store_->db().prepare(
        "SELECT heading, line_start, line_end, text FROM chunks WHERE source_id = ?1 ORDER BY position LIMIT 40");
    st.bind(1, s(sourceId));
    QJsonArray arr;
    while (st.step()) {
      locobrain_core::SearchHit h;
      h.source_id = src->id;
      h.root_id = src->parent_id.value_or(src->id);
      h.root_title = rootTitle;
      h.kind = src->kind;
      h.path = src->kind == "file" ? src->path_or_ref : src->title;
      h.heading = st.text(0);
      h.line_start = static_cast<int>(st.integer(1));
      h.line_end = static_cast<int>(st.integer(2));
      h.text = st.text(3);
      arr.append(hitJson(h, 100000));
    }
    return ok({{QStringLiteral("source"), sourceJson(*src)}, {QStringLiteral("passages"), arr}});
  });
}

// ── Agents (3.1) and the access log (3.2) ────────────────────────────────────

namespace {

QString shellQuote(const QString& v) {
  static const QString safe = QStringLiteral("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@%+=:,./-");
  bool plain = !v.isEmpty();
  for (QChar c : v) if (!safe.contains(c)) { plain = false; break; }
  if (plain) return v;
  QString t = v;
  t.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
  return QLatin1Char('\'') + t + QLatin1Char('\'');
}

QString slug(const QString& name) {
  QString out;
  for (QChar c : name.toLower()) out += c.isLetterOrNumber() && c.unicode() < 128 ? c : QLatin1Char('-');
  while (out.contains(QStringLiteral("--"))) out.replace(QStringLiteral("--"), QStringLiteral("-"));
  out = out.mid(out.startsWith(QLatin1Char('-')) ? 1 : 0);
  if (out.endsWith(QLatin1Char('-'))) out.chop(1);
  return out.isEmpty() ? QStringLiteral("project") : out.left(30);
}

QJsonObject connectionJson(const locobrain_core::Connection& c, qint64 now) {
  const bool active = !c.revoked_at && !(c.expires_at && *c.expires_at <= now);
  return QJsonObject{
      {QStringLiteral("id"), q(c.id)},
      {QStringLiteral("label"), q(c.label)},
      {QStringLiteral("access"), q(c.access)},
      {QStringLiteral("expiresAt"), c.expires_at ? QJsonValue(static_cast<double>(*c.expires_at)) : QJsonValue()},
      {QStringLiteral("createdAt"), static_cast<double>(c.created_at)},
      {QStringLiteral("lastUsedAt"), c.last_used_at ? QJsonValue(static_cast<double>(*c.last_used_at)) : QJsonValue()},
      {QStringLiteral("revokedAt"), c.revoked_at ? QJsonValue(static_cast<double>(*c.revoked_at)) : QJsonValue()},
      {QStringLiteral("active"), active},
  };
}

}  // namespace

void Engine::publishAgents() {
  const bool on = mcp_ && mcp_->running();
  const QString helper = McpServer::helperPath(dataPath_.isEmpty() ? QString() : QFileInfo(dataPath_).absolutePath());
  setAgentJson(toJson({{QStringLiteral("state"), on ? QStringLiteral("listening") : QStringLiteral("off")},
                       {QStringLiteral("socket"), on ? mcp_->socketPath() : McpServer::defaultSocketPath()},
                       {QStringLiteral("helper"), helper},
                       {QStringLiteral("helperFound"), QFileInfo(helper).isFile()},
                       {QStringLiteral("ownerKey"), dir_.isEmpty() ? QString() : QDir(dir_).filePath(QStringLiteral("owner.key"))},
                       {QStringLiteral("seq"), static_cast<double>(agentSeq_)}}));
}

void Engine::stopMcp() {
  if (mcp_) mcp_->stop();
  if (agentJson().isEmpty() == false) publishAgents();
}

void Engine::syncMcp() {
  bool any = false;
  if (store_ && !dataPath_.isEmpty())
    for (const auto& p : store_->list_projects())
      if (p.privacy_mode == "connectable") { any = true; break; }
  if (!any && !serverMode_) {
    if (mcp_ && mcp_->running()) mcp_->stop();
    publishAgents();
    return;
  }
  if (!mcp_) {
    mcp_ = std::make_unique<McpServer>();
    QObject::connect(mcp_.get(), &McpServer::activity, this, [this] {
      ++agentSeq_;
      publishAgents();
      // The owner may have made projects or changed access through the door:
      // show it, and open or close the door to match (after this reply is out).
      QTimer::singleShot(0, this, [this] {
        if (!store_) return;
        refreshProjects();
        syncMcp();
      });
    });
  }
  if (!mcp_->running()) {
    const QString err = mcp_->start(McpServer::defaultSocketPath(), dataPath_.toStdString(), dbKey_,
                                    [this] { return embeddingModel(); });
    if (!err.isEmpty()) std::cerr << "[locobrain] agent door not opened: " << err.toStdString() << std::endl;
    else std::cerr << "[locobrain] agent door open (owner-only socket)" << std::endl;
  }
  publishAgents();
}

QString Engine::setProjectPrivacy(QString projectId, QString mode) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    store_->set_project_privacy(s(projectId), s(mode));
    refreshProjects();
    syncMcp();
    std::cerr << "[locobrain] project " << s(projectId) << " is now " << s(mode) << std::endl;
    return ok({{QStringLiteral("project"), projectJson(*store_->get_project(s(projectId)))}});
  });
}

QString Engine::createConnection(QString projectId, QString label, QString access, int days) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    std::optional<int64_t> expires;
    if (days > 0) expires = store_->now() + static_cast<int64_t>(std::min(days, 3650)) * 86400000LL;
    const auto made = locobrain_core::create_connection(*store_, s(projectId), s(label), s(access), expires);
    syncMcp();
    const auto project = store_->get_project(s(projectId));
    const QString helper = McpServer::helperPath(dataPath_.isEmpty() ? QString() : QFileInfo(dataPath_).absolutePath());
    const QString sock = mcp_ && mcp_->running() ? mcp_->socketPath() : McpServer::defaultSocketPath();
    const QString token = q(made.token);
    const QString name = q(project->name);
    // The token goes in the agent's environment, never on a command line: a
    // command line is readable by every local user (ps) for as long as it runs.
    const QString args = QStringLiteral("--socket %1 --project %2").arg(shellQuote(sock), shellQuote(name));
    QJsonObject cfg{{QStringLiteral("command"), helper},
                    {QStringLiteral("args"), QJsonArray{QStringLiteral("--socket"), sock, QStringLiteral("--project"), name}},
                    {QStringLiteral("env"), QJsonObject{{QStringLiteral("LOCOBRAIN_TOKEN"), token}}}};
    const QString config = QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("mcpServers"),
        QJsonObject{{QStringLiteral("locobrain-") + slug(name), cfg}}}}).toJson(QJsonDocument::Indented));
    const QString claude = QStringLiteral("claude mcp add locobrain-%1 -e LOCOBRAIN_TOKEN=%2 -- %3 %4")
                               .arg(slug(name), token, shellQuote(helper), args);
    // The same with the token hidden, for the screen; Copy uses the real one.
    const QString masked = QString(claude).replace(token, token.left(8) + QStringLiteral("••••••••"));
    std::cerr << "[locobrain] agent connection made for project " << s(projectId) << " (" << s(access) << ")" << std::endl;
    return ok({{QStringLiteral("token"), token},
               {QStringLiteral("connection"), connectionJson(made.connection, store_->now())},
               {QStringLiteral("commands"),
                QJsonObject{{QStringLiteral("claude"), claude},
                            {QStringLiteral("shown"), masked},
                            {QStringLiteral("config"), config},
                            {QStringLiteral("helper"), helper},
                            {QStringLiteral("socket"), sock}}}});
  });
}

QString Engine::listConnections(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    QJsonArray arr;
    const qint64 now = store_->now();
    auto grantJson = [&](const locobrain_core::Grant& g) {
      const auto p = store_->get_project(g.project_id);
      const bool active = !g.revoked_at && !(g.expires_at && *g.expires_at <= now) && p && p->privacy_mode == "connectable";
      return QJsonObject{{QStringLiteral("projectId"), q(g.project_id)},
                         {QStringLiteral("projectName"), p ? q(p->name) : QString()},
                         {QStringLiteral("connectionId"), q(g.connection_id)},
                         {QStringLiteral("expiresAt"), g.expires_at ? QJsonValue(static_cast<double>(*g.expires_at)) : QJsonValue()},
                         {QStringLiteral("revokedAt"), g.revoked_at ? QJsonValue(static_cast<double>(*g.revoked_at)) : QJsonValue()},
                         {QStringLiteral("active"), active}};
    };
    for (const auto& c : locobrain_core::list_connections(*store_, s(projectId))) {
      QJsonObject o = connectionJson(c, now);
      QJsonArray grants;
      for (const auto& g : locobrain_core::list_grants(*store_, c.id)) if (!g.revoked_at) grants.append(grantJson(g));
      o.insert(QStringLiteral("grants"), grants);
      arr.append(o);
    }
    // Other projects' connections that may read this one.
    QJsonArray readers;
    for (const auto& g : locobrain_core::grants_on_project(*store_, s(projectId))) {
      if (g.revoked_at) continue;
      const auto c = locobrain_core::get_connection(*store_, g.connection_id);
      if (!c || c->revoked_at) continue;
      const auto from = store_->get_project(c->project_id);
      QJsonObject o = grantJson(g);
      o.insert(QStringLiteral("label"), q(c->label));
      o.insert(QStringLiteral("fromProject"), from ? q(from->name) : QString());
      readers.append(o);
    }
    return ok({{QStringLiteral("connections"), arr}, {QStringLiteral("readers"), readers}});
  });
}

QString Engine::revokeConnection(QString connectionId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::revoke_connection(*store_, s(connectionId));
    std::cerr << "[locobrain] agent connection revoked" << std::endl;
    return ok();
  });
}

QString Engine::grantRead(QString connectionId, QString projectId, int days) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    std::optional<int64_t> expires;
    if (days > 0) expires = store_->now() + static_cast<int64_t>(std::min(days, 3650)) * 86400000LL;
    locobrain_core::grant_read(*store_, s(connectionId), s(projectId), expires);
    const auto c = locobrain_core::get_connection(*store_, s(connectionId));
    const auto from = c ? store_->get_project(c->project_id) : std::nullopt;
    locobrain_core::log_access(*store_, s(projectId), std::nullopt, "you", "grant_read",
                               (c ? c->label : std::string()) + " (from " + (from ? from->name : std::string()) + ")", "ok");
    std::cerr << "[locobrain] read grant added" << std::endl;
    return ok();
  });
}

QString Engine::revokeGrant(QString connectionId, QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::revoke_grant(*store_, s(connectionId), s(projectId));
    std::cerr << "[locobrain] read grant revoked" << std::endl;
    return ok();
  });
}

QString Engine::removeConnection(QString connectionId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::delete_connection(*store_, s(connectionId));
    return ok();
  });
}

QString Engine::listAccess(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    if (!store_->get_project(s(projectId))) throw locobrain_core::StoreError("project not found");
    QJsonArray arr;
    for (const auto& e : locobrain_core::list_access(*store_, s(projectId), 200))
      arr.append(QJsonObject{{QStringLiteral("id"), static_cast<double>(e.id)},
                             {QStringLiteral("connectionId"), nullable(e.connection_id)},
                             {QStringLiteral("label"), q(e.label)},
                             {QStringLiteral("action"), q(e.action)},
                             {QStringLiteral("detail"), q(e.detail)},
                             {QStringLiteral("outcome"), q(e.outcome)},
                             {QStringLiteral("at"), static_cast<double>(e.at)}});
    return ok({{QStringLiteral("entries"), arr}});
  });
}

QString Engine::clearAccessLog(QString projectId) {
  return storeCall(store_ != nullptr, [&]() -> QString {
    locobrain_core::clear_access_log(*store_, s(projectId));
    return ok();
  });
}
