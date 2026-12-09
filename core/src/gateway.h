#pragma once

// LocoBrain's Model client (1.7): everything that talks to AI Gateway's core,
// in the backend. It used to live in QML (GatewayClient.qml, Store.qml); a
// module backend's view has no route to other modules, so it moved here.
//
// It knows AI Gateway only through GatewayTransport, so it is tested with a
// fake one (no Logos SDK needed); the backend supplies the real one, built on
// the typed `modules().ai_gateway_core.<method>AsyncResult(...)` wrappers.
//
// What it does:
//   - status: checks models()/connectors()/settings() on start, every 5 s
//     until a local model exists, then every 60 s, and on modelsChanged;
//     asks refreshModels() (at most every 20 s) while AI Gateway answers but
//     lists no model. State: checking | missing | noModels | noLocal | ready.
//   - one answer at a time: chat("locobrain", {model, messages,
//     minPrivacy: "local"}) -> job; job(jobId) every 400 ms and on each
//     jobUpdate for its watchId; stop() = cancel() and end at once.
//
// Answers can arrive as JSON text, as JSON text encoded again as a JSON
// string, or as Basecamp's own notice for a module that isn't running
// ({"error": "timeout", "module": "ai_gateway_core", ...}); parse() and
// isHostError() handle all three (docs/DEVELOPMENT.md §3).

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <memory>

// How the Gateway reaches AI Gateway's core. call() must answer exactly once:
// ok + the method's text result, or !ok + an error ("timeout", …).
class GatewayTransport {
public:
  using Done = std::function<void(bool ok, const QString& value, const QString& error)>;
  virtual ~GatewayTransport() = default;
  virtual void call(const QString& method, const QStringList& args, int timeoutMs, Done done) = 0;
};

class Gateway : public QObject {
  Q_OBJECT
public:
  explicit Gateway(GatewayTransport* transport, QObject* parent = nullptr);

  // ── Status ──
  void start();                          // first check + automatic re-checks
  void check(bool manual = false);       // manual: shows "checking" while it runs
  void onModelsChanged();                // AI Gateway's modelsChanged event
  QJsonObject status() const;            // {state, models, remoteCount, connectorCount, gatewayDefault, diag}
  QString state() const { return state_; }
  bool hasLocalModel(const QString& id) const;

  // ── Answers ──
  bool busy() const { return !messageId_.isEmpty(); }
  QString answeringMessageId() const { return messageId_; }
  // Starts an answer; false if one is already running.
  bool startAnswer(const QString& messageId, const QString& model, const QJsonArray& messages);
  void stop();                           // cancel; ends as "cancelled" with what arrived
  void onJobUpdate(const QString& watchId);

  // Helpers (public for tests)
  static QJsonValue parse(const QString& raw);
  static bool isHostError(const QJsonValue& v);

  // Timings (tests shorten them)
  int pollMs = 400;
  int watchdogMs = 10000;
  int recheckNotReadyMs = 5000;
  int recheckReadyMs = 60000;
  // While AI Gateway isn't there at all, wait longer each time (doubling up
  // to this): a call to a missing module costs a few seconds and logs a
  // warning, and on a server it may never be installed.
  int recheckMissingMaxMs = 300000;
  qint64 refreshEveryMs = 20000;

signals:
  void statusChanged(const QJsonObject& status);
  void answerProgress(const QString& messageId, const QString& text);
  // state: "done" | "cancelled" | "error"
  void answerEnded(const QString& messageId, const QString& state, const QString& text,
                   const QString& model, const QString& error);

private:
  void applyState(const QString& state, const QJsonArray& local, int remote);
  void poll();
  void finish(const QString& state, const QString& text, const QString& model, const QString& error);
  void scheduleRecheck();

  GatewayTransport* transport_;
  // status
  QString state_ = QStringLiteral("checking");
  int missingStreak_ = 0;   // checks in a row that found no AI Gateway
  QJsonArray models_;
  int remote_ = 0;
  int connectors_ = -1;
  QString gatewayDefault_;
  QString diag_;
  bool checkInFlight_ = false;
  quint64 checkSeq_ = 0;
  qint64 lastRefreshAt_ = 0;
  QTimer watchdog_;
  QTimer recheck_;
  // answer
  QString messageId_;
  QString jobId_;
  QString watchId_;
  QString text_;
  QString model_;
  bool starting_ = false;
  bool stopRequested_ = false;
  bool polling_ = false;
  qint64 pollSentAt_ = 0;
  int misses_ = 0;
  quint64 answerSeq_ = 0;
  QTimer poller_;
};
