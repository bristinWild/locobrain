#include "gateway.h"

#include <algorithm>

#include <QDateTime>
#include <QJsonDocument>
#include <QPointer>

namespace {

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString describe(bool ok, const QString& value, const QString& error) {
  if (!ok) return QStringLiteral("call failed: ") + (error.isEmpty() ? QStringLiteral("no answer") : error);
  if (value.isEmpty()) return QStringLiteral("no answer");
  return value.size() > 160 ? value.left(160) + QStringLiteral("…") : value;
}

}  // namespace

Gateway::Gateway(GatewayTransport* transport, QObject* parent) : QObject(parent), transport_(transport) {
  watchdog_.setSingleShot(true);
  connect(&watchdog_, &QTimer::timeout, this, [this] {
    if (!checkInFlight_) return;
    checkInFlight_ = false;
    ++checkSeq_;                     // late answers to that check are ignored
    diag_ = QStringLiteral("no answer within 10 s");
    applyState(QStringLiteral("missing"), {}, 0);
  });
  recheck_.setSingleShot(true);
  connect(&recheck_, &QTimer::timeout, this, [this] { check(false); });
  connect(&poller_, &QTimer::timeout, this, [this] { poll(); });
}

// ── Parsing ─────────────────────────────────────────────────────────────────

QJsonValue Gateway::parse(const QString& raw) {
  QString s = raw.trimmed();
  for (int layer = 0; layer < 3; ++layer) {
    if (s.isEmpty()) return QJsonValue(QJsonValue::Undefined);
    const QChar c = s.at(0);
    if (c != u'{' && c != u'[' && c != u'"') return QJsonValue(QJsonValue::Undefined);
    // QJsonDocument only takes objects/arrays at the top: wrap to read a string.
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(("[" + s + "]").toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray() || doc.array().size() != 1)
      return QJsonValue(QJsonValue::Undefined);
    const QJsonValue v = doc.array().at(0);
    if (!v.isString()) return (v.isObject() || v.isArray()) ? v : QJsonValue(QJsonValue::Undefined);
    s = v.toString().trimmed();   // one more layer of encoding
  }
  return QJsonValue(QJsonValue::Undefined);
}

bool Gateway::isHostError(const QJsonValue& v) {
  if (!v.isObject()) return false;
  const QJsonObject o = v.toObject();
  return o.value(QStringLiteral("error")).isString() && o.contains(QStringLiteral("module")) &&
         !o.contains(QStringLiteral("ok"));
}

// ── Status ──────────────────────────────────────────────────────────────────

void Gateway::start() { check(true); }

QJsonObject Gateway::status() const {
  return QJsonObject{
      {QStringLiteral("state"), state_},
      {QStringLiteral("models"), models_},
      {QStringLiteral("remoteCount"), remote_},
      {QStringLiteral("connectorCount"), connectors_},
      {QStringLiteral("gatewayDefault"), gatewayDefault_},
      {QStringLiteral("diag"), diag_},
  };
}

bool Gateway::hasLocalModel(const QString& id) const {
  for (const auto& m : models_)
    if (m.toObject().value(QStringLiteral("id")).toString() == id) return true;
  return false;
}

void Gateway::onModelsChanged() { check(false); }

void Gateway::scheduleRecheck() {
  if (state_ == QLatin1String("ready")) {
    missingStreak_ = 0;
    recheck_.start(recheckReadyMs);
  } else if (state_ == QLatin1String("missing")) {
    const int shift = std::min(missingStreak_++, 6);
    recheck_.start(std::min<qint64>(qint64(recheckNotReadyMs) << shift, recheckMissingMaxMs));
  } else {
    missingStreak_ = 0;
    recheck_.start(recheckNotReadyMs);
  }
}

void Gateway::check(bool manual) {
  if (checkInFlight_) return;
  checkInFlight_ = true;
  const quint64 seq = ++checkSeq_;
  if (manual && state_ != QLatin1String("checking")) {
    state_ = QStringLiteral("checking");
    emit statusChanged(status());
  }
  watchdog_.start(watchdogMs);
  QPointer<Gateway> self(this);

  transport_->call(QStringLiteral("settings"), {}, 8000, [self](bool ok, const QString& value, const QString&) {
    if (!self || !ok) return;
    const QJsonValue v = parse(value);
    const QString def = v.isObject() ? v.toObject().value(QStringLiteral("defaultModel")).toString() : QString();
    if (def != self->gatewayDefault_) {
      self->gatewayDefault_ = def;
      if (!self->checkInFlight_) emit self->statusChanged(self->status());
    }
  });

  transport_->call(QStringLiteral("connectors"), {}, 8000, [self](bool ok, const QString& value, const QString&) {
    if (!self) return;
    const QJsonValue v = ok ? parse(value) : QJsonValue(QJsonValue::Undefined);
    int count = -1;
    if (v.isArray()) count = v.toArray().size();
    else if (v.isObject() && !isHostError(v) && v.toObject().value(QStringLiteral("connectors")).isArray())
      count = v.toObject().value(QStringLiteral("connectors")).toArray().size();
    if (count != self->connectors_) {
      self->connectors_ = count;
      if (!self->checkInFlight_) emit self->statusChanged(self->status());
    }
  });

  transport_->call(QStringLiteral("models"), {}, 8000, [self, seq](bool ok, const QString& value, const QString& error) {
    if (!self || seq != self->checkSeq_ || !self->checkInFlight_) return;   // the watchdog gave up on it
    self->checkInFlight_ = false;
    self->watchdog_.stop();
    self->diag_ = describe(ok, value, error);
    QJsonValue v = ok ? parse(value) : QJsonValue(QJsonValue::Undefined);
    if (!ok || v.isUndefined() || isHostError(v)) {
      self->applyState(QStringLiteral("missing"), {}, 0);
      return;
    }
    QJsonArray list = v.isArray() ? v.toArray()
                                  : v.toObject().value(QStringLiteral("models")).toArray();  // {models:[…]} or an error object
    QJsonArray local;
    int remote = 0;
    for (const auto& item : list) {
      const QJsonObject m = item.toObject();
      if (m.isEmpty()) continue;
      if (m.value(QStringLiteral("privacy")).toString() == QLatin1String("local")) {
        const QString id = m.value(QStringLiteral("id")).toString();
        local.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), m.value(QStringLiteral("name")).toString(id)},
            {QStringLiteral("connectorName"), m.value(QStringLiteral("connectorName")).toString()},
        });
      } else {
        ++remote;
      }
    }
    self->applyState(local.isEmpty() ? (remote ? QStringLiteral("noLocal") : QStringLiteral("noModels"))
                                     : QStringLiteral("ready"),
                     local, remote);
    // AI Gateway fills its model list from its providers when asked to
    // (its own app does so when it opens): ask ourselves, at most every 20 s.
    if (local.isEmpty() && nowMs() - self->lastRefreshAt_ > self->refreshEveryMs) {
      self->lastRefreshAt_ = nowMs();
      self->transport_->call(QStringLiteral("refreshModels"), {}, 20000, [self](bool, const QString&, const QString&) {
        if (self) self->check(false);
      });
    }
  });
}

void Gateway::applyState(const QString& state, const QJsonArray& local, int remote) {
  state_ = state;
  models_ = local;
  remote_ = remote;
  emit statusChanged(status());   // always: diag may have changed too
  scheduleRecheck();
}

// ── Answers ─────────────────────────────────────────────────────────────────

bool Gateway::startAnswer(const QString& messageId, const QString& model, const QJsonArray& messages) {
  if (busy()) return false;
  messageId_ = messageId;
  model_ = model;
  text_.clear();
  jobId_.clear();
  watchId_.clear();
  misses_ = 0;
  polling_ = false;
  stopRequested_ = false;
  starting_ = true;
  const quint64 seq = ++answerSeq_;

  QJsonObject req{{QStringLiteral("messages"), messages}, {QStringLiteral("minPrivacy"), QStringLiteral("local")}};
  if (!model.trimmed().isEmpty()) req.insert(QStringLiteral("model"), model.trimmed());
  const QString body = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

  QPointer<Gateway> self(this);
  transport_->call(QStringLiteral("chat"), {QStringLiteral("locobrain"), body}, 20000,
                   [self, seq](bool ok, const QString& value, const QString& error) {
                     if (!self || seq != self->answerSeq_) return;
                     self->starting_ = false;
                     const QJsonValue v = ok ? parse(value) : QJsonValue(QJsonValue::Undefined);
                     if (!ok || v.isUndefined() || isHostError(v)) {
                       self->finish(QStringLiteral("error"), QString(), QString(),
                                    QStringLiteral("AI Gateway isn't running") +
                                        (!ok && !error.isEmpty() ? QStringLiteral(" (") + error + ")" : QString()));
                       return;
                     }
                     const QJsonObject o = v.toObject();
                     const QString jobId = o.value(QStringLiteral("jobId")).toString();
                     if (o.value(QStringLiteral("ok")) == QJsonValue(false) || jobId.isEmpty()) {
                       const QString e = o.value(QStringLiteral("error")).toString();
                       self->finish(QStringLiteral("error"), QString(), QString(),
                                    e.isEmpty() ? QStringLiteral("AI Gateway couldn't start the answer") : e);
                       return;
                     }
                     self->jobId_ = jobId;
                     self->watchId_ = o.value(QStringLiteral("watchId")).toString();
                     if (self->stopRequested_) { self->stop(); return; }
                     self->poller_.start(self->pollMs);
                     self->poll();
                   });
  return true;
}

void Gateway::stop() {
  if (!busy()) return;
  if (starting_ && jobId_.isEmpty()) { stopRequested_ = true; return; }
  if (!jobId_.isEmpty())
    transport_->call(QStringLiteral("cancel"), {jobId_}, 8000, [](bool, const QString&, const QString&) {});
  finish(QStringLiteral("cancelled"), text_, QString(), QString());
}

void Gateway::onJobUpdate(const QString& watchId) {
  if (watchId.isEmpty() || watchId != watchId_) return;
  polling_ = false;   // an event says something changed: look now
  poll();
}

void Gateway::poll() {
  if (jobId_.isEmpty()) return;
  if (polling_ && nowMs() - pollSentAt_ < 10000) return;   // a lost reply must not block polling for good
  polling_ = true;
  pollSentAt_ = nowMs();
  const QString id = jobId_;
  QPointer<Gateway> self(this);
  transport_->call(QStringLiteral("job"), {id}, 8000, [self, id](bool ok, const QString& value, const QString& error) {
    if (!self || id != self->jobId_) return;   // stopped or replaced meanwhile
    self->polling_ = false;
    const QJsonValue v = ok ? parse(value) : QJsonValue(QJsonValue::Undefined);
    const QJsonObject o = v.toObject();
    if (!ok || !v.isObject() || isHostError(v) || o.value(QStringLiteral("ok")) == QJsonValue(false)) {
      if (++self->misses_ >= 8) {
        QString e = o.value(QStringLiteral("error")).toString();
        if (e.isEmpty()) e = error.isEmpty() ? QStringLiteral("Lost contact with AI Gateway") : error;
        self->finish(QStringLiteral("error"), self->text_, QString(), e);
      }
      return;
    }
    self->misses_ = 0;
    const QString text = o.value(QStringLiteral("text")).toString();
    const QString state = o.value(QStringLiteral("state")).toString(QStringLiteral("running"));
    // Two polls can cross (an event polls at once): never go backwards.
    if (state == QLatin1String("running") && text.size() < self->text_.size()) return;
    if (text != self->text_) {
      self->text_ = text;
      emit self->answerProgress(self->messageId_, text);
    }
    const QString model = o.value(QStringLiteral("model")).toString();
    if (state == QLatin1String("done")) self->finish(QStringLiteral("done"), text, model, QString());
    else if (state == QLatin1String("error"))
      self->finish(QStringLiteral("error"), text, model,
                   o.value(QStringLiteral("error")).toString(QStringLiteral("The model couldn't answer")));
    else if (state == QLatin1String("cancelled")) self->finish(QStringLiteral("cancelled"), text, model, QString());
  });
}

void Gateway::finish(const QString& state, const QString& text, const QString& model, const QString& error) {
  const QString id = messageId_;
  const QString usedModel = model.isEmpty() ? model_ : model;
  poller_.stop();
  messageId_.clear();
  jobId_.clear();
  watchId_.clear();
  starting_ = false;
  polling_ = false;
  stopRequested_ = false;
  ++answerSeq_;   // anything still in flight for this answer is ignored
  emit answerEnded(id, state, text, usedModel, error);
  // An answer that failed to reach AI Gateway is a reason to look again.
  if (state == QLatin1String("error")) check(false);
}
