#include "mcp.h"

#include <algorithm>
#include <cctype>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "locobrain_core/access.h"
#include "locobrain_core/facts.h"
#include "locobrain_core/memory.h"

namespace lc = locobrain_core;

namespace {

constexpr int kMaxK = 10;
constexpr int kDefaultK = 5;
constexpr size_t kPassageBytes = 1500;
constexpr size_t kFactBytes = 400;
const char* const kVersions[] = {"2025-06-18", "2025-03-26", "2024-11-05"};

QString q(const std::string& s) { return QString::fromStdString(s); }
std::string s(const QString& v) { return v.toStdString(); }

QByteArray line(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n'; }

QByteArray rpcError(const QJsonValue& id, int code, const QString& message) {
  return line({{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", code}, {"message", message}}}});
}
QByteArray rpcResult(const QJsonValue& id, const QJsonObject& result) {
  return line({{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
}
QJsonObject textResult(const QString& text, bool isError = false) {
  QJsonObject o{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}};
  if (isError) o["isError"] = true;
  return o;
}

std::string lower(std::string v) {
  std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return v;
}

QJsonObject schema(const QJsonObject& props, const QJsonArray& required) {
  QJsonObject o{{"type", "object"}, {"properties", props}};
  if (!required.isEmpty()) o["required"] = required;
  return o;
}

QJsonArray toolList() {
  const QJsonObject readOnly{{"readOnlyHint", true}};
  return {
      QJsonObject{{"name", "recall"},
                  {"description", "Search this project's memory (notes, files and remembered facts) for what bears on a question. "
                                  "Returns remembered facts and the best matching passages, with where each came from."},
                  {"inputSchema", schema({{"query", QJsonObject{{"type", "string"}, {"description", "What to look for, as a question or keywords"}}},
                                          {"k", QJsonObject{{"type", "integer"}, {"description", "How many passages (1 to 10, default 5)"}}}},
                                         {"query"})},
                  {"annotations", readOnly}},
      QJsonObject{{"name", "get_project_context"},
                  {"description", "A short overview of the project: its instructions, the facts remembered so far and what it holds."},
                  {"inputSchema", schema({}, {})},
                  {"annotations", readOnly}},
      QJsonObject{{"name", "list_memories"},
                  {"description", "Browse the facts remembered for this project, newest first."},
                  {"inputSchema", schema({{"filter", QJsonObject{{"type", "string"}, {"description", "Only facts containing this text"}}},
                                          {"limit", QJsonObject{{"type", "integer"}, {"description", "How many (1 to 100, default 30)"}}}},
                                         {})},
                  {"annotations", readOnly}},
      QJsonObject{{"name", "remember"},
                  {"description", "Suggest a fact for this project's memory. It waits for the user to accept it in LocoBrain. "
                                  "Needs a read-write connection."},
                  {"inputSchema", schema({{"text", QJsonObject{{"type", "string"}, {"description", "One short, self-contained fact"}}}}, {"text"})},
                  {"annotations", QJsonObject{{"readOnlyHint", false}, {"destructiveHint", false}}}},
  };
}

std::string argString(const QJsonObject& args, const char* key) {
  const auto v = args.value(key);
  return v.isString() ? s(v.toString()) : std::string();
}
int argInt(const QJsonObject& args, const char* key, int def, int lo, int hi) {
  const auto v = args.value(key);
  if (!v.isDouble()) return def;
  return std::clamp(static_cast<int>(v.toDouble()), lo, hi);
}

QString clipped(const std::string& text, size_t max) {
  std::string t = lc::clip_utf8(text, max);
  if (t.size() < text.size()) t += "…";
  return q(t);
}

}  // namespace

QByteArray McpEngine::connect(const QByteArray& raw, McpSession& session) {
  auto fail = [](const QString& why) { return line({{"ok", false}, {"error", why}}); };
  QJsonParseError pe;
  const auto doc = QJsonDocument::fromJson(raw, &pe);
  if (pe.error != QJsonParseError::NoError || !doc.isObject()) return fail(QStringLiteral("That wasn't a valid connect message."));
  const std::string token = s(doc.object().value("token").toString());
  const std::string project = s(doc.object().value("project").toString());
  const bool quiet = doc.object().value("quiet").toBool(false);   // the shell helper wants no "ok" line on the agent's stream
  try {
    auto auth = lc::authenticate(store_, token);
    if (!auth.ok) {
      // Log against the project only when the token itself was recognised.
      return fail(q(auth.reason));
    }
    const auto p = store_.get_project(auth.connection.project_id);
    if (!project.empty() && project != p->id && lower(project) != lower(p->name)) {
      lc::log_access(store_, p->id, auth.connection.id, auth.connection.label, "connect", "wrong project name", "denied");
      return fail(QStringLiteral("This token is for another project (\"%1\").").arg(q(p->name)));
    }
    session = McpSession{auth.connection.id, p->id, auth.connection.label, false, false};
    lc::touch_connection(store_, auth.connection.id);
    lc::log_access(store_, p->id, auth.connection.id, auth.connection.label, "connect", "", "ok");
    if (quiet) return QByteArray();
    return line({{"ok", true}, {"project", q(p->name)}, {"access", q(auth.connection.access)}});
  } catch (const std::exception&) {
    return fail(QStringLiteral("LocoBrain couldn't check the token right now."));
  }
}

QByteArray McpEngine::handle(const QByteArray& raw, McpSession& session) {
  QJsonParseError pe;
  const auto doc = QJsonDocument::fromJson(raw, &pe);
  if (pe.error != QJsonParseError::NoError) return rpcError(QJsonValue::Null, -32700, QStringLiteral("Parse error"));
  if (!doc.isObject()) return rpcError(QJsonValue::Null, -32600, QStringLiteral("Invalid request"));
  const QJsonObject req = doc.object();
  const QString method = req.value("method").toString();
  const bool isNotification = !req.contains("id");
  const QJsonValue id = req.value("id");
  if (method.isEmpty()) return isNotification ? QByteArray() : rpcError(id, -32600, QStringLiteral("Invalid request"));
  if (isNotification) return {};   // notifications/initialized, notifications/cancelled, …

  // Is this connection still allowed? (Revoked, expired or the project went Private.)
  try {
    const auto still = lc::recheck(store_, session.connectionId);
    if (!still.ok) {
      session.closeAfterReply = true;
      return rpcError(id, -32001, q(still.reason));
    }
    const auto connection = still.connection;
    auto logCall = [&](const std::string& action, const std::string& detail, const char* outcome) {
      lc::log_access(store_, session.projectId, session.connectionId, session.label, action, detail, outcome);
    };

    if (method == "ping") return rpcResult(id, {});
    if (method == "initialize") {
      const QString asked = req.value("params").toObject().value("protocolVersion").toString();
      QString version = QString::fromLatin1(kVersions[0]);
      for (const char* v : kVersions)
        if (asked == QLatin1String(v)) version = asked;
      session.initialized = true;
      const auto p = store_.get_project(session.projectId);
      return rpcResult(id, {{"protocolVersion", version},
                            {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", false}}}}},
                            {"serverInfo", QJsonObject{{"name", "locobrain"}, {"version", LOCOBRAIN_VERSION}}},
                            {"instructions", QStringLiteral("This is the memory of the LocoBrain project \"%1\". Use recall to look things up before answering "
                                                            "questions about it. remember only suggests a fact; the user accepts it in LocoBrain.")
                                                 .arg(p ? q(p->name) : QString())}});
    }
    if (method == "tools/list") return rpcResult(id, {{"tools", toolList()}});
    if (method != "tools/call") return rpcError(id, -32601, QStringLiteral("Method not found"));

    const QJsonObject params = req.value("params").toObject();
    const std::string tool = s(params.value("name").toString());
    const QJsonObject args = params.value("arguments").toObject();
    const std::string pid = session.projectId;

    if (tool == "recall") {
      const std::string query = argString(args, "query");
      if (query.empty()) return rpcResult(id, textResult(QStringLiteral("Give a query to look for."), true));
      const int k = argInt(args, "k", kDefaultK, 1, kMaxK);
      std::optional<lc::QueryVector> qv;
      try { if (embed_) qv = embed_(pid, query); } catch (...) {}
      const auto facts = lc::pick_facts(store_, pid, query, qv ? &*qv : nullptr, 600, 8);
      const auto hits = lc::search_hybrid(store_, pid, query, qv ? &*qv : nullptr, 30);
      const auto picked = lc::pick_passages(hits, 3000, static_cast<size_t>(k), 2);
      QString out;
      if (!facts.empty()) {
        out += QStringLiteral("Remembered facts:\n");
        for (const auto& f : facts) out += QStringLiteral("- ") + clipped(f.text, kFactBytes) + QLatin1Char('\n');
        out += QLatin1Char('\n');
      }
      int n = 0;
      for (const auto& h : picked) {
        if (n == 0) out += QStringLiteral("Passages:\n");
        out += QStringLiteral("[%1] %2\n%3\n\n").arg(++n).arg(q(lc::passage_label(h)), clipped(h.text, kPassageBytes));
      }
      if (out.isEmpty()) out = QStringLiteral("Nothing in this project's memory matches that.");
      logCall("recall", query, "ok");
      lc::touch_connection(store_, session.connectionId);
      return rpcResult(id, textResult(out.trimmed()));
    }

    if (tool == "get_project_context") {
      const auto p = store_.get_project(pid);
      QString out = QStringLiteral("Project: %1\n").arg(p ? q(p->name) : QString());
      if (p && !p->instructions.empty()) out += QStringLiteral("Instructions: ") + clipped(p->instructions, 800) + QLatin1Char('\n');
      auto facts = lc::list_facts(store_, pid);
      facts.erase(std::remove_if(facts.begin(), facts.end(), [](const lc::Fact& f) { return f.status != "active"; }), facts.end());
      out += QStringLiteral("\nRemembered facts (%1):\n").arg(facts.size());
      for (size_t i = 0; i < facts.size() && i < 30; ++i) out += QStringLiteral("- ") + clipped(facts[i].text, 300) + QLatin1Char('\n');
      if (facts.size() > 30) out += QStringLiteral("… and %1 more (use list_memories)\n").arg(facts.size() - 30);
      const auto sources = lc::list_sources(store_, pid);
      out += QStringLiteral("\nSources (%1):\n").arg(sources.size());
      for (size_t i = 0; i < sources.size() && i < 30; ++i) {
        const auto& src = sources[i];
        out += QStringLiteral("- %1 (%2, %3 passages)\n").arg(q(src.title), q(src.kind)).arg(src.passage_count);
      }
      logCall("get_project_context", "", "ok");
      lc::touch_connection(store_, session.connectionId);
      return rpcResult(id, textResult(out.trimmed()));
    }

    if (tool == "list_memories") {
      const std::string filter = lower(argString(args, "filter"));
      const int limit = argInt(args, "limit", 30, 1, 100);
      auto facts = lc::list_facts(store_, pid);
      QString out;
      int n = 0;
      for (const auto& f : facts) {
        if (f.status != "active") continue;
        if (!filter.empty() && lower(f.text).find(filter) == std::string::npos) continue;
        if (n++ >= limit) break;
        out += QStringLiteral("- ") + clipped(f.text, kFactBytes) + QLatin1Char('\n');
      }
      if (out.isEmpty()) out = QStringLiteral("No remembered facts match.");
      logCall("list_memories", filter, "ok");
      lc::touch_connection(store_, session.connectionId);
      return rpcResult(id, textResult(out.trimmed()));
    }

    if (tool == "remember") {
      const std::string text = argString(args, "text");
      if (!connection.can_write()) {
        logCall("remember", text, "denied");
        return rpcResult(id, textResult(QStringLiteral("This connection is read-only. The user can allow writing in LocoBrain."), true));
      }
      try {
        const auto fact = lc::add_fact(store_, pid, text, "candidate", "manual", std::nullopt, std::nullopt, session.label);
        logCall("remember", text, "ok");
        lc::touch_connection(store_, session.connectionId);
        return rpcResult(id, textResult(fact ? QStringLiteral("Suggested. It will appear in LocoBrain for the user to accept or dismiss.")
                                             : QStringLiteral("Not added: this project already knows it or the user dismissed it before.")));
      } catch (const lc::StoreError& e) {
        logCall("remember", text, "error");
        return rpcResult(id, textResult(q(e.what()), true));
      }
    }

    return rpcError(id, -32602, QStringLiteral("Unknown tool"));
  } catch (const std::exception&) {
    return rpcResult(id, textResult(QStringLiteral("LocoBrain couldn't do that right now."), true));
  }
}
