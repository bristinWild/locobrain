#include "mcp.h"

#include <algorithm>
#include <cctype>

#include <QDateTime>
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
constexpr size_t kPassageBytes = 2600;  // above the splitter's largest passage (2400): never cut
constexpr size_t kTokensPerPassage = 700;  // recall's budget grows with k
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
                                  "Returns remembered facts and the passages that match, each with where it came from, how well it matches "
                                  "(strong or partial) and a passage number for read_passage. Says so plainly when nothing matches."},
                  {"inputSchema", schema({{"query", QJsonObject{{"type", "string"}, {"description", "What to look for, as a question or keywords"}}},
                                          {"k", QJsonObject{{"type", "integer"}, {"description", "How many passages per project (1 to 10, default 5)"}}},
                                          {"projects", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}},
                                                                   {"description", "Other projects to search too, by name: only those this connection "
                                                                                   "may read (get_project_context lists them). This project is always searched."}}}},
                                         {"query"})},
                  {"annotations", readOnly}},
      QJsonObject{{"name", "read_passage"},
                  {"description", "Read a passage recall returned, in full, with the passages just before and after it in the same "
                                  "file or note. Use it when a passage is cut off or you need its context."},
                  {"inputSchema", schema({{"passage", QJsonObject{{"type", "integer"}, {"description", "The passage number from recall"}}},
                                          {"around", QJsonObject{{"type", "integer"}, {"description", "How many passages before and after (0 to 3, default 1)"}}}},
                                         {"passage"})},
                  {"annotations", readOnly}},
      QJsonObject{{"name", "get_project_context"},
                  {"description", "A short overview of the project: its instructions, the facts remembered so far, what it holds, "
                                  "and which other projects this connection may read."},
                  {"inputSchema", schema({{"project", QJsonObject{{"type", "string"}, {"description", "Another readable project (default: this one)"}}}}, {})},
                  {"annotations", readOnly}},
      QJsonObject{{"name", "list_memories"},
                  {"description", "Browse the facts remembered for this project, newest first."},
                  {"inputSchema", schema({{"filter", QJsonObject{{"type", "string"}, {"description", "Only facts containing this text"}}},
                                          {"limit", QJsonObject{{"type", "integer"}, {"description", "How many (1 to 100, default 30)"}}},
                                          {"project", QJsonObject{{"type", "string"}, {"description", "Another readable project (default: this one)"}}}},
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

// Cuts at the last paragraph or sentence end before `max`, never inside one,
// and says how to read the rest.
QString clippedPassage(const std::string& text, size_t max, int64_t id) {
  if (text.size() <= max) return q(text);
  std::string t = lc::clip_utf8(text, max);
  size_t cut = t.rfind("\n\n");
  if (cut == std::string::npos || cut < max / 2) {
    size_t best = std::string::npos;
    for (const char* end : {". ", ".\n", "? ", "! ", "\n"}) {
      const size_t at = t.rfind(end);
      if (at != std::string::npos && (best == std::string::npos || at > best)) best = at + 1;
    }
    cut = best;
  }
  if (cut != std::string::npos && cut >= max / 2) t.resize(cut);
  while (!t.empty() && (t.back() == ' ' || t.back() == '\n')) t.pop_back();
  return q(t) + QStringLiteral("\n(continues: read_passage %1)").arg(id);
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
    if (lc::is_owner_key(token)) {
      if (!lc::check_owner_key(store_, token)) return fail(QStringLiteral("That owner key isn't valid (it may have been replaced)."));
      session = McpSession{};
      session.owner = true;
      session.label = "owner";
      session.ownerHash = lc::sha256_hex(token);
      if (quiet) return QByteArray();
      return line({{"ok", true}, {"owner", true}});
    }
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

  if (session.owner) return handleOwner(req, id, session);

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

    // 0.4.0 read grants: other projects this connection may read.
    const auto home = store_.get_project(pid);
    const std::string homeName = home ? home->name : std::string();
    auto findProject = [&](const std::string& ref) -> std::optional<lc::Project> {
      std::optional<lc::Project> byName;
      for (const auto& p : store_.list_projects()) {
        if (p.id == ref) return p;
        if (lower(p.name) == lower(ref)) { if (byName) return std::nullopt; byName = p; }
      }
      return byName;
    };
    // The project an optional "project" argument names, if this connection may read it.
    auto readable = [&](const std::string& ref, QString* why) -> std::optional<lc::Project> {
      if (ref.empty()) return home;
      const auto p = findProject(ref);
      if (!p) { *why = QStringLiteral("There's no project \"%1\" this connection can see.").arg(q(ref)); return std::nullopt; }
      const auto rc = lc::can_read(store_, connection, p->id);
      if (!rc.ok) { *why = q(rc.reason); return std::nullopt; }
      return p;
    };
    // A read in a granted project goes in THAT project's log, naming where the agent comes from.
    auto logIn = [&](const std::string& projectId, const std::string& action, const std::string& detail, const char* outcome) {
      if (projectId == pid) { logCall(action, detail, outcome); return; }
      lc::log_access(store_, projectId, session.connectionId, session.label + " (from " + homeName + ")", action, detail, outcome);
    };
    auto grantedProjects = [&]() {
      std::vector<std::pair<lc::Project, std::optional<int64_t>>> out;
      for (const auto& g : lc::list_grants(store_, session.connectionId)) {
        if (!lc::can_read(store_, connection, g.project_id).ok) continue;
        if (const auto p = store_.get_project(g.project_id)) out.emplace_back(*p, g.expires_at);
      }
      return out;
    };

    if (tool == "recall") {
      const std::string query = argString(args, "query");
      if (query.empty()) return rpcResult(id, textResult(QStringLiteral("Give a query to look for."), true));
      const int k = argInt(args, "k", kDefaultK, 1, kMaxK);
      // This project first, then the other projects asked for that it may read.
      std::vector<lc::Project> targets;
      if (home) targets.push_back(*home);
      QStringList refused;
      for (const auto& v : args.value("projects").toArray()) {
        const std::string ref = s(v.toString());
        if (ref.empty()) continue;
        QString why;
        const auto p = readable(ref, &why);
        if (!p) { refused << why; continue; }
        if (std::none_of(targets.begin(), targets.end(), [&](const lc::Project& t) { return t.id == p->id; })) targets.push_back(*p);
      }
      const bool many = targets.size() > 1;
      QString out;
      for (const auto& target : targets) {
        const std::string tp = target.id;
        std::optional<lc::QueryVector> qv;
        try { if (embed_) qv = embed_(tp, query); } catch (...) {}
        const auto facts = lc::pick_facts(store_, tp, query, qv ? &*qv : nullptr, 600, 8);
        const auto hits = lc::search_hybrid(store_, tp, query, qv ? &*qv : nullptr, 30);
        // Weak hits only share a common word with the question: not answers.
        std::vector<lc::SearchHit> good;
        int weak = 0;
        for (const auto& h : hits) {
          if (lc::match_strength(h) == lc::Match::weak) ++weak;
          else good.push_back(h);
        }
        const auto picked = lc::pick_passages(good, kTokensPerPassage * static_cast<size_t>(k), static_cast<size_t>(k), 2);
        if (many) out += QStringLiteral("## Project \"%1\"%2\n").arg(q(target.name), tp == pid ? QStringLiteral(" (this one)") : QString());
        if (!facts.empty()) {
          out += QStringLiteral("Remembered facts:\n");
          for (const auto& f : facts) out += QStringLiteral("- ") + clipped(f.text, kFactBytes) + QLatin1Char('\n');
          out += QLatin1Char('\n');
        }
        const bool allPartial = !picked.empty() && std::none_of(picked.begin(), picked.end(), [](const lc::SearchHit& h) {
          return lc::match_strength(h) == lc::Match::strong;
        });
        int n = 0;
        for (const auto& h : picked) {
          if (n == 0) out += allPartial ? QStringLiteral("Passages (only partial matches: check they answer the question):\n")
                                        : QStringLiteral("Passages:\n");
          out += QStringLiteral("[%1] %2 · %3 match · passage %4\n%5\n\n")
                     .arg(++n)
                     .arg(q(lc::passage_label(h)), QString::fromLatin1(lc::match_name(lc::match_strength(h))))
                     .arg(h.passage_id)
                     .arg(clippedPassage(h.text, kPassageBytes, h.passage_id));
        }
        if (picked.empty())
          out += weak > 0 ? QStringLiteral("No passage matched well: nothing in this project's files or notes answers that. "
                                           "Don't answer from this memory; say it isn't there.\n\n")
                          : QStringLiteral("Nothing in this project's files or notes matches that.\n\n");
        logIn(tp, "recall", query, "ok");
      }
      if (!refused.isEmpty()) out += QStringLiteral("Not searched:\n- ") + refused.join(QStringLiteral("\n- ")) + QStringLiteral("\n\n");
      out += QStringLiteral("To read a passage in full with the text around it, call read_passage with its passage number.");
      lc::touch_connection(store_, session.connectionId);
      return rpcResult(id, textResult(out.trimmed()));
    }

    if (tool == "read_passage") {
      const auto v = args.value("passage");
      if (!v.isDouble()) return rpcResult(id, textResult(QStringLiteral("Give the passage number from recall."), true));
      const auto pid64 = static_cast<int64_t>(v.toDouble());
      const int around = argInt(args, "around", 1, 0, 3);
      auto parts = lc::read_passages(store_, pid, pid64, around);
      std::string where = pid;
      if (parts.empty())
        for (const auto& [gp, until] : grantedProjects()) {
          (void)until;
          parts = lc::read_passages(store_, gp.id, pid64, around);
          if (!parts.empty()) { where = gp.id; break; }
        }
      if (parts.empty()) {
        logCall("read_passage", std::to_string(pid64), "error");
        return rpcResult(id, textResult(QStringLiteral("There's no passage %1 in the projects this connection may read.").arg(pid64), true));
      }
      const auto& first = parts.front();
      QString out = q(first.path.empty() ? first.root_title : first.path) + QStringLiteral("\n\n");
      for (const auto& h : parts) {
        out += QStringLiteral("── passage %1%2 · %3\n").arg(h.passage_id).arg(h.passage_id == pid64 ? QStringLiteral(" (asked for)") : QString(),
                                                                          q(lc::passage_label(h)));
        out += q(lc::clip_utf8(h.text, kPassageBytes)) + QStringLiteral("\n\n");
      }
      logIn(where, "read_passage", std::to_string(pid64), "ok");
      lc::touch_connection(store_, session.connectionId);
      return rpcResult(id, textResult(out.trimmed()));
    }

    if (tool == "get_project_context") {
      QString why;
      const auto p = readable(argString(args, "project"), &why);
      if (!p) return rpcResult(id, textResult(why, true));
      const std::string pid = p->id;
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
      if (pid == session.projectId) {
        const auto granted = grantedProjects();
        if (!granted.empty()) {
          out += QStringLiteral("\nThis connection may also read (recall with projects=[...]):\n");
          for (const auto& [gp, until] : granted)
            out += QStringLiteral("- %1%2\n").arg(q(gp.name), until ? QStringLiteral(" (until ") +
                                                       QDateTime::fromMSecsSinceEpoch(*until).toString(Qt::ISODate) + QLatin1Char(')') : QString());
        }
      }
      logIn(pid, "get_project_context", "", "ok");
      lc::touch_connection(store_, session.connectionId);
      return rpcResult(id, textResult(out.trimmed()));
    }

    if (tool == "list_memories") {
      QString why;
      const auto p = readable(argString(args, "project"), &why);
      if (!p) return rpcResult(id, textResult(why, true));
      const std::string pid = p->id;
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
      logIn(pid, "list_memories", filter, "ok");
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

// ── Owner (0.4.0) ────────────────────────────────────────────────────────────
// What the window does, for a program holding the owner key: projects, who may
// connect, and the log. It never reads a project's memory itself (connect an
// agent for that). Each change is written to that project's access log as
// "owner".

namespace {

QJsonArray ownerToolList() {
  auto tool = [](const char* name, const char* desc, const QJsonObject& props, const QJsonArray& req, bool readOnly) {
    return QJsonObject{{"name", name}, {"description", desc}, {"inputSchema", schema(props, req)},
                       {"annotations", QJsonObject{{"readOnlyHint", readOnly}, {"destructiveHint", false}}}};
  };
  const QJsonObject project{{"type", "string"}, {"description", "Project name or id"}};
  return {
      tool("list_projects", "Every project: name, id, Private or Connectable, and how many agent connections it has.", {}, {}, true),
      tool("create_project", "Create a project (it starts Private).",
           {{"name", QJsonObject{{"type", "string"}, {"description", "Its name"}}}}, {"name"}, false),
      tool("set_project_access", "Make a project Connectable (agents with a connection may use it) or Private (every agent refused).",
           {{"project", project}, {"mode", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"private", "connectable"}}}}},
           {"project", "mode"}, false),
      tool("create_connection", "Let one agent use one Connectable project (its home). Returns its token once, with the setup for the agent. grant_read lets it read others too.",
           {{"project", project},
            {"label", QJsonObject{{"type", "string"}, {"description", "Who it is for, e.g. \"shrooms-agent-3\""}}},
            {"access", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"read", "read_write"}}, {"description", "Default read"}}},
            {"days", QJsonObject{{"type", "integer"}, {"description", "Days until it expires (default 30, 0 = never)"}}}},
           {"project", "label"}, false),
      tool("list_connections", "A project's agent connections: id, label, access, expiry, last use, revoked.",
           {{"project", project}}, {"project"}, true),
      tool("revoke_connection", "End a connection at once (its log entries stay).",
           {{"connection", QJsonObject{{"type", "string"}, {"description", "Connection id from list_connections"}}}},
           {"connection"}, false),
      tool("grant_read", "Let a connection also READ another Connectable project (its writes stay in its own project).",
           {{"connection", QJsonObject{{"type", "string"}, {"description", "Connection id"}}}, {"project", project},
            {"days", QJsonObject{{"type", "integer"}, {"description", "Days until this grant expires (default 30, 0 = never)"}}}},
           {"connection", "project"}, false),
      tool("revoke_grant", "Stop a connection reading a project it was granted.",
           {{"connection", QJsonObject{{"type", "string"}, {"description", "Connection id"}}}, {"project", project}},
           {"connection", "project"}, false),
      tool("access_log", "What agents did in a project, newest first.",
           {{"project", project}, {"limit", QJsonObject{{"type", "integer"}, {"description", "1 to 500, default 50"}}}},
           {"project"}, true),
  };
}

QString when(int64_t ms) {
  return QDateTime::fromMSecsSinceEpoch(ms).toString(Qt::ISODate);
}

}  // namespace

QByteArray McpEngine::handleOwner(const QJsonObject& req, const QJsonValue& id, McpSession& session) {
  const std::string method = s(req.value("method").toString());
  try {
    if (store_.get_setting("owner_key_hash").value_or("") != session.ownerHash) {
      session.closeAfterReply = true;
      return rpcError(id, -32001, QStringLiteral("The owner key was replaced: connect again with the new one."));
    }
    if (method == "ping") return rpcResult(id, {});
    if (method == "initialize") {
      const QString asked = req.value("params").toObject().value("protocolVersion").toString();
      QString version = QString::fromLatin1(kVersions[0]);
      for (const char* v : kVersions)
        if (asked == QLatin1String(v)) version = asked;
      session.initialized = true;
      return rpcResult(id, {{"protocolVersion", version},
                            {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", false}}}}},
                            {"serverInfo", QJsonObject{{"name", "locobrain-owner"}, {"version", LOCOBRAIN_VERSION}}},
                            {"instructions", QStringLiteral("You hold LocoBrain's owner key: you manage projects and agent connections. "
                                                            "You can't read a project's memory here; create a connection for that.")}});
    }
    if (method == "tools/list") return rpcResult(id, {{"tools", ownerToolList()}});
    if (method != "tools/call") return rpcError(id, -32601, QStringLiteral("Method not found"));

    const QJsonObject params = req.value("params").toObject();
    const std::string tool = s(params.value("name").toString());
    const QJsonObject args = params.value("arguments").toObject();
    auto error = [&](const QString& why) { return rpcResult(id, textResult(why, true)); };
    auto findProject = [&](const std::string& ref) -> std::optional<lc::Project> {
      if (ref.empty()) return std::nullopt;
      std::optional<lc::Project> byName;
      for (const auto& p : store_.list_projects()) {
        if (p.id == ref) return p;
        if (lower(p.name) == lower(ref)) {
          if (byName) return std::nullopt;   // two projects of that name: use the id
          byName = p;
        }
      }
      return byName;
    };
    auto log = [&](const std::string& projectId, const std::string& action, const std::string& detail) {
      lc::log_access(store_, projectId, std::nullopt, "owner", action, detail, "ok");
    };

    if (tool == "list_projects") {
      QString out;
      for (const auto& p : store_.list_projects()) {
        int live = 0;
        for (const auto& c : lc::list_connections(store_, p.id)) if (!c.revoked_at) ++live;
        out += QStringLiteral("- %1 · id %2 · %3 · %4 connection(s)\n")
                   .arg(q(p.name), q(p.id), q(p.privacy_mode)).arg(live);
      }
      return rpcResult(id, textResult(out.isEmpty() ? QStringLiteral("No projects yet.") : out.trimmed()));
    }
    if (tool == "create_project") {
      const std::string name = argString(args, "name");
      if (name.empty()) return error(QStringLiteral("Give the project a name."));
      const auto p = store_.create_project(name);
      log(p.id, "owner:create_project", name);
      return rpcResult(id, textResult(QStringLiteral("Created \"%1\" (id %2). It is Private: use set_project_access to let agents in.")
                                          .arg(q(p.name), q(p.id))));
    }
    if (tool == "set_project_access") {
      const auto p = findProject(argString(args, "project"));
      if (!p) return error(QStringLiteral("No such project (or two share that name: use its id)."));
      const std::string mode = argString(args, "mode");
      if (mode != "private" && mode != "connectable") return error(QStringLiteral("mode is private or connectable."));
      store_.set_project_privacy(p->id, mode);
      log(p->id, "owner:set_project_access", mode);
      return rpcResult(id, textResult(QStringLiteral("\"%1\" is now %2.").arg(q(p->name), q(mode))));
    }
    if (tool == "create_connection") {
      const auto p = findProject(argString(args, "project"));
      if (!p) return error(QStringLiteral("No such project (or two share that name: use its id)."));
      std::string access = argString(args, "access");
      if (access.empty() || access == "read") access = "read";
      const int days = argInt(args, "days", 30, 0, 3650);
      std::optional<int64_t> expires;
      if (days > 0) expires = store_.now() + static_cast<int64_t>(days) * 86400000LL;
      const auto made = lc::create_connection(store_, p->id, argString(args, "label"), access, expires);
      log(p->id, "owner:create_connection", made.connection.label + " (" + access + ")");
      QString out = QStringLiteral("Connection %1 for \"%2\" on \"%3\" (%4%5).\n\nToken (shown once): %6\n")
                        .arg(q(made.connection.id), q(made.connection.label), q(p->name), q(access))
                        .arg(expires ? QStringLiteral(", until ") + when(*expires) : QStringLiteral(", no expiry"))
                        .arg(q(made.token));
      if (!helper_.empty() && !socket_.empty())
        out += QStringLiteral("\nAgent setup: run %1 --socket %2 --project %3 with LOCOBRAIN_TOKEN set to the token "
                              "(in the agent's environment, never on its command line).")
                   .arg(q(helper_), q(socket_), q(p->name));
      return rpcResult(id, textResult(out.trimmed()));
    }
    if (tool == "grant_read" || tool == "revoke_grant") {
      const auto c = lc::get_connection(store_, argString(args, "connection"));
      if (!c) return error(QStringLiteral("No such connection."));
      const auto p = findProject(argString(args, "project"));
      if (!p) return error(QStringLiteral("No such project (or two share that name: use its id)."));
      const auto from = store_.get_project(c->project_id);
      const std::string who = c->label + " (from " + (from ? from->name : std::string("?")) + ")";
      if (tool == "revoke_grant") {
        lc::revoke_grant(store_, c->id, p->id);
        log(p->id, "owner:revoke_grant", who);
        return rpcResult(id, textResult(QStringLiteral("%1 can no longer read \"%2\".").arg(q(who), q(p->name))));
      }
      const int days = argInt(args, "days", 30, 0, 3650);
      std::optional<int64_t> expires;
      if (days > 0) expires = store_.now() + static_cast<int64_t>(days) * 86400000LL;
      lc::grant_read(store_, c->id, p->id, expires);
      log(p->id, "owner:grant_read", who);
      return rpcResult(id, textResult(QStringLiteral("%1 may now read \"%2\"%3.")
                                          .arg(q(who), q(p->name), expires ? QStringLiteral(" until ") + when(*expires) : QString())));
    }
    if (tool == "list_connections") {
      const auto p = findProject(argString(args, "project"));
      if (!p) return error(QStringLiteral("No such project (or two share that name: use its id)."));
      QString out;
      for (const auto& c : lc::list_connections(store_, p->id)) {
        out += QStringLiteral("- %1 · %2 · %3 · %4 · %5%6\n")
                   .arg(q(c.id), q(c.label), q(c.access))
                   .arg(c.expires_at ? QStringLiteral("until ") + when(*c.expires_at) : QStringLiteral("no expiry"))
                   .arg(c.last_used_at ? QStringLiteral("last used ") + when(*c.last_used_at) : QStringLiteral("never used"))
                   .arg(c.revoked_at ? QStringLiteral(" · REVOKED") : QString());
        for (const auto& g : lc::list_grants(store_, c.id)) {
          const auto gp = store_.get_project(g.project_id);
          out += QStringLiteral("    also reads %1 · %2%3\n")
                     .arg(gp ? q(gp->name) : q(g.project_id))
                     .arg(g.expires_at ? QStringLiteral("until ") + when(*g.expires_at) : QStringLiteral("no expiry"))
                     .arg(g.revoked_at ? QStringLiteral(" · REVOKED") : QString());
        }
      }
      return rpcResult(id, textResult(out.isEmpty() ? QStringLiteral("No connections.") : out.trimmed()));
    }
    if (tool == "revoke_connection") {
      const auto c = lc::get_connection(store_, argString(args, "connection"));
      if (!c) return error(QStringLiteral("No such connection."));
      lc::revoke_connection(store_, c->id);
      log(c->project_id, "owner:revoke_connection", c->label);
      return rpcResult(id, textResult(QStringLiteral("Revoked %1 (\"%2\"). Its agent is refused from its next call.").arg(q(c->id), q(c->label))));
    }
    if (tool == "access_log") {
      const auto p = findProject(argString(args, "project"));
      if (!p) return error(QStringLiteral("No such project (or two share that name: use its id)."));
      const int limit = argInt(args, "limit", 50, 1, 500);
      QString out;
      for (const auto& e : lc::list_access(store_, p->id, static_cast<size_t>(limit))) {
        out += QStringLiteral("- %1 · %2 · %3 · %4%5\n")
                   .arg(when(e.at), q(e.label), q(e.action), q(e.outcome))
                   .arg(e.detail.empty() ? QString() : QStringLiteral(" · \"") + clipped(e.detail, 120) + QStringLiteral("\""));
      }
      return rpcResult(id, textResult(out.isEmpty() ? QStringLiteral("Nothing logged.") : out.trimmed()));
    }
    return rpcError(id, -32602, QStringLiteral("Unknown tool"));
  } catch (const lc::StoreError& e) {
    return rpcResult(id, textResult(q(e.what()), true));
  } catch (const std::exception&) {
    return rpcResult(id, textResult(QStringLiteral("LocoBrain couldn't do that right now."), true));
  }
}

