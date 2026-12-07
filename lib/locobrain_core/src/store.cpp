#include "locobrain_core/store.h"

#include <chrono>

#include "locobrain_core/migrations.h"
#include "locobrain_core/text.h"

namespace locobrain_core {

namespace {

bool valid_role(const std::string& r) { return r == "system" || r == "user" || r == "assistant"; }

bool valid_status(const std::string& s) {
  return s == "complete" || s == "streaming" || s == "stopped" || s == "error";
}

std::string clean_name(const std::string& raw, size_t max_chars, const char* what) {
  std::string name = collapse_whitespace(raw);
  if (name.empty()) throw StoreError(std::string(what) + " can't be empty");
  if (utf8_length(name) > max_chars)
    throw StoreError(std::string(what) + " is too long (max " + std::to_string(max_chars) + " characters)");
  return name;
}

Project read_project(const Stmt& st) {
  Project p;
  p.id = st.text(0);
  p.name = st.text(1);
  p.instructions = st.text(2);
  p.default_model = st.optional_text(3);
  p.privacy_mode = st.text(4);
  p.created_at = st.integer(5);
  p.updated_at = st.integer(6);
  p.conversation_count = static_cast<int>(st.integer(7));
  p.learning = st.text(8);
  return p;
}

constexpr const char* kProjectColumns =
    "p.id, p.name, p.instructions, p.default_model, p.privacy_mode, p.created_at, p.updated_at, "
    "(SELECT COUNT(*) FROM conversations c WHERE c.project_id = p.id), p.learning";

Message read_message(const Stmt& st) {
  Message m;
  m.seq = st.integer(0);
  m.id = st.text(1);
  m.conversation_id = st.text(2);
  m.role = st.text(3);
  m.content = st.text(4);
  m.model = st.optional_text(5);
  m.status = st.text(6);
  m.error = st.optional_text(7);
  m.created_at = st.integer(8);
  m.citations = st.text(9);
  return m;
}

constexpr const char* kMessageColumns =
    "seq, id, conversation_id, role, content, model, status, error, created_at, citations";

}  // namespace

Store::Store(const std::string& path, Clock clock, const std::string& key)
    : db_(path, key), clock_(std::move(clock)) {
  migrate(db_);
}

int64_t Store::now() {
  if (clock_) return clock_();
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// ── Projects ─────────────────────────────────────────────────────────────────

Project Store::create_project(const std::string& name) {
  const std::string clean = clean_name(name, kMaxProjectName, "Project name");
  const int64_t t = now();
  const std::string id = new_id();
  db_.prepare("INSERT INTO projects(id, name, created_at, updated_at) VALUES(?1, ?2, ?3, ?3)")
      .bind(1, id)
      .bind(2, clean)
      .bind(3, t)
      .run();
  return require_project(id);
}

std::vector<Project> Store::list_projects() {
  std::vector<Project> out;
  auto st = db_.prepare(std::string("SELECT ") + kProjectColumns +
                        " FROM projects p ORDER BY p.updated_at DESC, p.created_at DESC");
  while (st.step()) out.push_back(read_project(st));
  return out;
}

std::optional<Project> Store::get_project(const std::string& id) {
  auto st = db_.prepare(std::string("SELECT ") + kProjectColumns + " FROM projects p WHERE p.id = ?1");
  st.bind(1, id);
  if (!st.step()) return std::nullopt;
  return read_project(st);
}

Project Store::require_project(const std::string& id) {
  auto p = get_project(id);
  if (!p) throw StoreError("project not found");
  return *p;
}

void Store::rename_project(const std::string& id, const std::string& name) {
  const std::string clean = clean_name(name, kMaxProjectName, "Project name");
  db_.prepare("UPDATE projects SET name = ?2, updated_at = ?3 WHERE id = ?1")
      .bind(1, id)
      .bind(2, clean)
      .bind(3, now())
      .run();
  if (db_.changes() == 0) throw StoreError("project not found");
}

void Store::set_project_instructions(const std::string& id, const std::string& instructions) {
  const std::string text = trim(instructions);
  if (text.size() > kMaxInstructions) throw StoreError("Instructions are too long (max 8 KB)");
  db_.prepare("UPDATE projects SET instructions = ?2, updated_at = ?3 WHERE id = ?1")
      .bind(1, id)
      .bind(2, text)
      .bind(3, now())
      .run();
  if (db_.changes() == 0) throw StoreError("project not found");
}

void Store::set_project_model(const std::string& id, const std::optional<std::string>& model) {
  std::optional<std::string> m;
  if (model && !trim(*model).empty()) m = trim(*model);
  db_.prepare("UPDATE projects SET default_model = ?2, updated_at = ?3 WHERE id = ?1")
      .bind(1, id)
      .bind_optional(2, m)
      .bind(3, now())
      .run();
  if (db_.changes() == 0) throw StoreError("project not found");
}

void Store::set_project_learning(const std::string& id, const std::string& mode) {
  if (mode != "off" && mode != "review" && mode != "auto") throw StoreError("Unknown learning mode");
  require_project(id);
  db_.prepare("UPDATE projects SET learning = ?2 WHERE id = ?1").bind(1, id).bind(2, mode).run();
}

void Store::set_project_privacy(const std::string& id, const std::string& mode) {
  if (mode != "private" && mode != "connectable") throw StoreError("Unknown privacy mode");
  require_project(id);
  db_.prepare("UPDATE projects SET privacy_mode = ?2 WHERE id = ?1").bind(1, id).bind(2, mode).run();
}

void Store::delete_project(const std::string& id) {
  db_.prepare("DELETE FROM projects WHERE id = ?1").bind(1, id).run();
  if (db_.changes() == 0) throw StoreError("project not found");
}

// ── Conversations ────────────────────────────────────────────────────────────

Conversation Store::create_conversation(const std::string& project_id, const std::string& title) {
  require_project(project_id);
  std::string clean = collapse_whitespace(title);
  if (utf8_length(clean) > kMaxTitle) clean = title_from_message(clean, kMaxTitle);
  const int64_t t = now();
  const std::string id = new_id();
  Transaction tx(db_);
  db_.prepare("INSERT INTO conversations(id, project_id, title, created_at, updated_at) VALUES(?1, ?2, ?3, ?4, ?4)")
      .bind(1, id)
      .bind(2, project_id)
      .bind(3, clean)
      .bind(4, t)
      .run();
  db_.prepare("UPDATE projects SET updated_at = ?2 WHERE id = ?1").bind(1, project_id).bind(2, t).run();
  tx.commit();
  return *get_conversation(id);
}

std::vector<Conversation> Store::list_conversations(const std::string& project_id) {
  std::vector<Conversation> out;
  auto st = db_.prepare(
      "SELECT c.id, c.project_id, c.title, c.created_at, c.updated_at, "
      "  COALESCE((SELECT substr(m.content, 1, 200) FROM messages m WHERE m.conversation_id = c.id "
      "            ORDER BY m.seq DESC LIMIT 1), '') "
      "FROM conversations c WHERE c.project_id = ?1 ORDER BY c.updated_at DESC, c.created_at DESC");
  st.bind(1, project_id);
  while (st.step()) {
    Conversation c;
    c.id = st.text(0);
    c.project_id = st.text(1);
    c.title = st.text(2);
    c.created_at = st.integer(3);
    c.updated_at = st.integer(4);
    c.preview = utf8_prefix(collapse_whitespace(st.text(5)), 140);
    out.push_back(std::move(c));
  }
  return out;
}

std::optional<Conversation> Store::get_conversation(const std::string& id) {
  auto st = db_.prepare("SELECT id, project_id, title, created_at, updated_at FROM conversations WHERE id = ?1");
  st.bind(1, id);
  if (!st.step()) return std::nullopt;
  Conversation c;
  c.id = st.text(0);
  c.project_id = st.text(1);
  c.title = st.text(2);
  c.created_at = st.integer(3);
  c.updated_at = st.integer(4);
  return c;
}

void Store::rename_conversation(const std::string& id, const std::string& title) {
  const std::string clean = clean_name(title, kMaxTitle, "Chat title");
  db_.prepare("UPDATE conversations SET title = ?2 WHERE id = ?1").bind(1, id).bind(2, clean).run();
  if (db_.changes() == 0) throw StoreError("chat not found");
}

void Store::delete_conversation(const std::string& id) {
  db_.prepare("DELETE FROM conversations WHERE id = ?1").bind(1, id).run();
  if (db_.changes() == 0) throw StoreError("chat not found");
}

// ── Messages ─────────────────────────────────────────────────────────────────

void Store::touch(const std::string& conversation_id, int64_t at) {
  db_.prepare("UPDATE conversations SET updated_at = ?2 WHERE id = ?1").bind(1, conversation_id).bind(2, at).run();
  db_.prepare("UPDATE projects SET updated_at = ?2 WHERE id = (SELECT project_id FROM conversations WHERE id = ?1)")
      .bind(1, conversation_id)
      .bind(2, at)
      .run();
}

Message Store::add_message(const std::string& conversation_id, const std::string& role, const std::string& content,
                           const std::string& status, const std::optional<std::string>& model) {
  if (!valid_role(role)) throw StoreError("unknown role");
  if (!valid_status(status)) throw StoreError("unknown status");
  if (content.size() > kMaxMessage) throw StoreError("Message is too long (max 256 KB)");
  if (role == "user" && trim(content).empty()) throw StoreError("Message can't be empty");
  auto conv = get_conversation(conversation_id);
  if (!conv) throw StoreError("chat not found");

  const int64_t t = now();
  const std::string id = new_id();
  Transaction tx(db_);
  db_.prepare("INSERT INTO messages(id, conversation_id, role, content, model, status, created_at) "
              "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)")
      .bind(1, id)
      .bind(2, conversation_id)
      .bind(3, role)
      .bind(4, content)
      .bind_optional(5, model)
      .bind(6, status)
      .bind(7, t)
      .run();
  if (role == "user" && conv->title.empty())
    db_.prepare("UPDATE conversations SET title = ?2 WHERE id = ?1")
        .bind(1, conversation_id)
        .bind(2, title_from_message(content))
        .run();
  touch(conversation_id, t);
  tx.commit();
  return *get_message(id);
}

void Store::update_message(const std::string& id, const std::string& content, const std::string& status,
                           const std::optional<std::string>& error, const std::optional<std::string>& model) {
  if (!valid_status(status)) throw StoreError("unknown status");
  if (content.size() > kMaxMessage) throw StoreError("Message is too long (max 256 KB)");
  db_.prepare("UPDATE messages SET content = ?2, status = ?3, error = ?4, model = COALESCE(?5, model) WHERE id = ?1")
      .bind(1, id)
      .bind(2, content)
      .bind(3, status)
      .bind_optional(4, error)
      .bind_optional(5, model)
      .run();
  if (db_.changes() == 0) throw StoreError("message not found");
}

void Store::set_message_citations(const std::string& id, const std::string& citations_json) {
  std::optional<std::string> v;
  if (!citations_json.empty()) v = citations_json;
  db_.prepare("UPDATE messages SET citations = ?2 WHERE id = ?1").bind(1, id).bind_optional(2, v).run();
  if (db_.changes() == 0) throw StoreError("message not found");
}

std::optional<Message> Store::get_message(const std::string& id) {
  auto st = db_.prepare(std::string("SELECT ") + kMessageColumns + " FROM messages WHERE id = ?1");
  st.bind(1, id);
  if (!st.step()) return std::nullopt;
  return read_message(st);
}

std::vector<Message> Store::list_messages(const std::string& conversation_id, size_t limit,
                                          std::optional<int64_t> before_seq) {
  // Newest `limit` (older than before_seq), returned oldest first.
  auto st = db_.prepare(std::string("SELECT * FROM (SELECT ") + kMessageColumns +
                        " FROM messages WHERE conversation_id = ?1 AND seq < ?2 ORDER BY seq DESC LIMIT ?3) "
                        "ORDER BY seq ASC");
  st.bind(1, conversation_id).bind(2, before_seq.value_or(INT64_MAX)).bind(3, static_cast<int64_t>(limit));
  std::vector<Message> out;
  while (st.step()) out.push_back(read_message(st));
  return out;
}

void Store::delete_message(const std::string& id) {
  db_.prepare("DELETE FROM messages WHERE id = ?1").bind(1, id).run();
  if (db_.changes() == 0) throw StoreError("message not found");
}

int Store::recover_interrupted() {
  db_.prepare("UPDATE messages SET status = 'stopped' WHERE status = 'streaming'").run();
  return db_.changes();
}

// ── Settings ─────────────────────────────────────────────────────────────────

std::optional<std::string> Store::get_setting(const std::string& key) {
  auto st = db_.prepare("SELECT value FROM settings WHERE key = ?1");
  st.bind(1, key);
  if (!st.step()) return std::nullopt;
  return st.text(0);
}

void Store::set_setting(const std::string& key, const std::string& value) {
  db_.prepare("INSERT INTO settings(key, value) VALUES(?1, ?2) ON CONFLICT(key) DO UPDATE SET value = excluded.value")
      .bind(1, key)
      .bind(2, value)
      .run();
}

}  // namespace locobrain_core
