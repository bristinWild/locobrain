// Tests for src/gateway.{h,cpp} with a scripted fake AI Gateway.
// Build: see tests/backend/CMakeLists.txt (needs Qt 6 Core).
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include <cstdio>
#include <functional>
#include <map>

#include "gateway.h"

static int fails = 0;
#define CHECK(c, what)                                                     \
  do {                                                                     \
    if (!(c)) { std::printf("FAIL %s (line %d)\n", what, __LINE__); ++fails; } \
    else std::printf("ok   %s\n", what);                                   \
  } while (0)

// Answers each call after a short delay, like the real bridge.
class FakeTransport : public GatewayTransport {
public:
  std::function<std::tuple<bool, QString, QString>(const QString&, const QStringList&)> reply;
  std::map<QString, int> calls;
  bool silent = false;
  void call(const QString& method, const QStringList& args, int, Done done) override {
    ++calls[method];
    if (silent) return;
    auto r = reply(method, args);
    QTimer::singleShot(5, [done, r] { done(std::get<0>(r), std::get<1>(r), std::get<2>(r)); });
  }
};

static void pump(int ms) {
  QElapsedTimer t; t.start();
  while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
}
static QString json(const QJsonValue& v) {
  return QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
}
static QString doubleEncoded(const QJsonValue& v) { return json(QJsonValue(json(v))); }

static const QJsonArray kModels{
    QJsonObject{{"id", "ollama/qwen2.5:0.5b"}, {"name", "qwen2.5:0.5b"}, {"connectorName", "Ollama"}, {"privacy", "local"}},
    QJsonObject{{"id", "venice/large"}, {"name", "Venice"}, {"connectorName", "Venice"}, {"privacy", "no-retention"}}};

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);

  // ── parse ──
  CHECK(Gateway::parse("[1,2]").isArray(), "parse: plain JSON");
  CHECK(Gateway::parse(doubleEncoded(QJsonArray{1})).isArray(), "parse: JSON encoded twice");
  CHECK(Gateway::parse("").isUndefined() && Gateway::parse("hello").isUndefined(), "parse: not JSON");
  CHECK(Gateway::isHostError(Gateway::parse(R"({"error":"timeout","method":"models","module":"ai_gateway_core"})")),
        "host timeout notice recognised");
  CHECK(!Gateway::isHostError(Gateway::parse(R"({"ok":false,"error":"x","module":"y"})")), "AI Gateway's own error isn't a host notice");

  // ── status: ready, double-encoded ──
  {
    FakeTransport t;
    t.reply = [](const QString& m, const QStringList&) -> std::tuple<bool, QString, QString> {
      if (m == "models") return {true, doubleEncoded(kModels), {}};
      if (m == "connectors") return {true, doubleEncoded(QJsonArray{QJsonObject{{"id", "ollama"}}}), {}};
      if (m == "settings") return {true, doubleEncoded(QJsonObject{{"defaultModel", "ollama/qwen2.5:0.5b"}}), {}};
      return {true, "{}", {}};
    };
    Gateway g(&t);
    g.start();
    pump(100);
    CHECK(g.state() == "ready", "ready with a local model (double-encoded answers)");
    CHECK(g.status()["models"].toArray().size() == 1 && g.status()["remoteCount"].toInt() == 1, "remote model filtered out");
    CHECK(g.status()["connectorCount"].toInt() == 1 && g.status()["gatewayDefault"].toString() == "ollama/qwen2.5:0.5b",
          "connectors and default read");
    CHECK(t.calls["refreshModels"] == 0, "no refresh when models exist");
  }

  // ── status: AI Gateway not running (host notice), then it starts ──
  {
    FakeTransport t;
    bool up = false;
    t.reply = [&up](const QString& m, const QStringList&) -> std::tuple<bool, QString, QString> {
      if (!up) return {true, R"({"error":"timeout","method":"x","module":"ai_gateway_core"})", {}};
      if (m == "models") return {true, json(kModels), {}};
      return {true, "[]", {}};
    };
    Gateway g(&t);
    g.recheckNotReadyMs = 100;
    g.start();
    pump(60);
    CHECK(g.state() == "missing", "host timeout notice -> missing");
    CHECK(t.calls["refreshModels"] == 0, "no refresh while AI Gateway isn't running");
    up = true;
    pump(250);
    CHECK(g.state() == "ready", "re-check finds AI Gateway once it runs");
  }

  // ── status: lazy model list -> refreshModels once ──
  {
    FakeTransport t;
    bool refreshed = false;
    t.reply = [&refreshed](const QString& m, const QStringList&) -> std::tuple<bool, QString, QString> {
      if (m == "refreshModels") { refreshed = true; return {true, R"({"ok":true})", {}}; }
      if (m == "models") return {true, refreshed ? json(kModels) : "[]", {}};
      if (m == "connectors") return {true, R"([{"id":"ollama"}])", {}};
      return {true, "{}", {}};
    };
    Gateway g(&t);
    g.recheckNotReadyMs = 50;
    g.start();
    pump(200);
    CHECK(g.state() == "ready" && t.calls["refreshModels"] == 1, "empty list -> refreshModels once -> ready");
  }

  // ── status: no answer at all -> watchdog ──
  {
    FakeTransport t;
    t.silent = true;
    Gateway g(&t);
    g.watchdogMs = 80;
    g.recheckNotReadyMs = 100000;
    g.start();
    pump(40);
    CHECK(g.state() == "checking", "checking while nothing answers");
    pump(100);
    CHECK(g.state() == "missing" && g.status()["diag"].toString().contains("no answer"), "watchdog ends checking");
  }

  // ── answers: stream to the end ──
  {
    FakeTransport t;
    int n = 0;
    QString sentBody;
    t.reply = [&](const QString& m, const QStringList& a) -> std::tuple<bool, QString, QString> {
      if (m == "chat") { sentBody = a.value(1); return {true, doubleEncoded(QJsonObject{{"ok", true}, {"jobId", "j1"}, {"watchId", "w1"}}), {}}; }
      if (m == "job") {
        ++n;
        const QString text = QString("Hello").left(n * 2);
        const bool done = n >= 3;
        return {true, json(QJsonObject{{"ok", true}, {"state", done ? "done" : "running"}, {"text", done ? "Hello" : text}, {"model", "ollama/qwen2.5:0.5b"}}), {}};
      }
      return {true, "[]", {}};
    };
    Gateway g(&t);
    g.pollMs = 20;
    QStringList progress;
    QString endState, endText, endModel;
    QObject::connect(&g, &Gateway::answerProgress, [&](const QString&, const QString& txt) { progress << txt; });
    QObject::connect(&g, &Gateway::answerEnded, [&](const QString& id, const QString& st, const QString& txt, const QString& mod, const QString&) {
      if (id == "m1") { endState = st; endText = txt; endModel = mod; }
    });
    CHECK(g.startAnswer("m1", "ollama/qwen2.5:0.5b", QJsonArray{QJsonObject{{"role", "user"}, {"content", "hi"}}}), "answer starts");
    CHECK(!g.startAnswer("m2", "", {}), "a second answer is refused while one runs");
    pump(200);
    const QJsonObject req = QJsonDocument::fromJson(sentBody.toUtf8()).object();
    CHECK(req["minPrivacy"].toString() == "local" && req["model"].toString() == "ollama/qwen2.5:0.5b", "request: local only, chosen model");
    CHECK(endState == "done" && endText == "Hello" && endModel == "ollama/qwen2.5:0.5b", "answer ends done with full text and model");
    CHECK(progress.size() >= 2 && progress.last() == "Hello", "progress streamed");
    CHECK(!g.busy(), "not busy after the end");
  }

  // ── answers: stop mid-way ──
  {
    FakeTransport t;
    t.reply = [&](const QString& m, const QStringList&) -> std::tuple<bool, QString, QString> {
      if (m == "chat") return {true, R"({"ok":true,"jobId":"j2","watchId":"w2"})", {}};
      if (m == "job") return {true, R"({"ok":true,"state":"running","text":"Partial"})", {}};
      return {true, R"({"ok":true})", {}};
    };
    Gateway g(&t);
    g.pollMs = 20;
    QString endState, endText;
    QObject::connect(&g, &Gateway::answerEnded, [&](const QString&, const QString& st, const QString& txt, const QString&, const QString&) { endState = st; endText = txt; });
    g.startAnswer("m3", "", {});
    pump(80);
    g.stop();
    pump(30);
    CHECK(endState == "cancelled" && endText == "Partial", "stop keeps the partial answer");
    CHECK(t.calls["cancel"] == 1, "cancel sent");
  }

  // ── answers: AI Gateway not running ──
  {
    FakeTransport t;
    t.reply = [&](const QString&, const QStringList&) -> std::tuple<bool, QString, QString> {
      return {true, R"({"error":"timeout","method":"chat","module":"ai_gateway_core"})", {}};
    };
    Gateway g(&t);
    QString endState, endError;
    QObject::connect(&g, &Gateway::answerEnded, [&](const QString&, const QString& st, const QString&, const QString&, const QString& e) { endState = st; endError = e; });
    g.startAnswer("m4", "", {});
    pump(60);
    CHECK(endState == "error" && endError.startsWith("AI Gateway isn't running"), "chat while AI Gateway isn't running -> clear error");
  }

  // ── answers: model error from the provider ──
  {
    FakeTransport t;
    t.reply = [&](const QString& m, const QStringList&) -> std::tuple<bool, QString, QString> {
      if (m == "chat") return {true, R"({"ok":true,"jobId":"j5","watchId":"w5"})", {}};
      if (m == "job") return {true, R"({"ok":true,"state":"error","text":"","error":"Connection refused"})", {}};
      return {true, "[]", {}};
    };
    Gateway g(&t);
    g.pollMs = 20;
    QString endError;
    QObject::connect(&g, &Gateway::answerEnded, [&](const QString&, const QString&, const QString&, const QString&, const QString& e) { endError = e; });
    g.startAnswer("m5", "", {});
    pump(80);
    CHECK(endError == "Connection refused", "provider error passed through");
  }

  std::printf(fails ? "gateway: %d FAILED\n" : "gateway: all passed\n", fails);
  return fails ? 1 : 0;
}
