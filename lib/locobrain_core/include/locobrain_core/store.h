#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "locobrain_core/db.h"

namespace locobrain_core {

struct Project {
  std::string id;
  std::string name;
  std::string instructions;
  std::optional<std::string> default_model;  // nullopt: use the app default
  std::string privacy_mode;                  // "private" | "connectable" (3.1)
  std::string learning = "review";           // 2.3: off | review | auto
  int64_t created_at = 0;                    // ms since epoch
  int64_t updated_at = 0;
  int conversation_count = 0;                // filled by list/get
};

struct Conversation {
  std::string id;
  std::string project_id;
  std::string title;
  int64_t created_at = 0;
  int64_t updated_at = 0;
  std::string preview;                       // start of the last message (list only)
};

struct Message {
  int64_t seq = 0;                           // insertion order within the database
  std::string id;
  std::string conversation_id;
  std::string role;                          // system | user | assistant
  std::string content;
  std::optional<std::string> model;
  std::string status;                        // complete | streaming | stopped | error
  std::optional<std::string> error;
  int64_t created_at = 0;
  std::string citations;                     // JSON array of the passages it was given (2.1); "" if none
};

// A rule was broken by the caller's input (empty name, unknown id, ...).
// Distinct from DbError, which means the database itself failed.
class StoreError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Projects, conversations, messages and settings in one SQLite file.
// Not thread-safe: the backend uses it from one worker thread.
class Store {
 public:
  using Clock = std::function<int64_t()>;  // ms since epoch

  // Opens the database at `path` (":memory:" in tests) and migrates it.
  // `key`: the database passphrase (empty: unencrypted). Throws DbLocked when
  // the file is encrypted and the key is missing or wrong.
  explicit Store(const std::string& path, Clock clock = {}, const std::string& key = {});

  // ── Limits ─────────────────────────────────────────────────────────────────
  static constexpr size_t kMaxProjectName = 80;          // characters
  static constexpr size_t kMaxTitle = 120;               // characters
  static constexpr size_t kMaxInstructions = 8 * 1024;   // bytes
  static constexpr size_t kMaxMessage = 256 * 1024;      // bytes

  // ── Projects ───────────────────────────────────────────────────────────────
  Project create_project(const std::string& name);
  std::vector<Project> list_projects();  // most recently active first
  std::optional<Project> get_project(const std::string& id);
  void rename_project(const std::string& id, const std::string& name);
  void set_project_instructions(const std::string& id, const std::string& instructions);
  void set_project_model(const std::string& id, const std::optional<std::string>& model);
  // 2.3: "off" (learn nothing from chats), "review" (facts wait for the
  // user), "auto" (what the user says is remembered at once).
  void set_project_learning(const std::string& id, const std::string& mode);
  void set_project_privacy(const std::string& id, const std::string& mode);  // private | connectable
  void delete_project(const std::string& id);  // also its conversations and messages

  // ── Conversations ──────────────────────────────────────────────────────────
  Conversation create_conversation(const std::string& project_id, const std::string& title = "");
  std::vector<Conversation> list_conversations(const std::string& project_id);  // newest activity first
  std::optional<Conversation> get_conversation(const std::string& id);
  void rename_conversation(const std::string& id, const std::string& title);
  void delete_conversation(const std::string& id);

  // ── Messages ───────────────────────────────────────────────────────────────
  // Appends a message. Updates the conversation's and project's activity time.
  // The first user message of an untitled conversation also titles it.
  Message add_message(const std::string& conversation_id, const std::string& role, const std::string& content,
                      const std::string& status = "complete", const std::optional<std::string>& model = std::nullopt);

  // Updates an assistant message as its answer streams in and when it ends.
  void update_message(const std::string& id, const std::string& content, const std::string& status,
                      const std::optional<std::string>& error = std::nullopt,
                      const std::optional<std::string>& model = std::nullopt);

  std::optional<Message> get_message(const std::string& id);

  // Oldest first. With `before_seq`, only messages older than it (paging back).
  std::vector<Message> list_messages(const std::string& conversation_id, size_t limit = 200,
                                     std::optional<int64_t> before_seq = std::nullopt);

  // Records the memory passages an answer was given (JSON array, 2.1).
  void set_message_citations(const std::string& id, const std::string& citations_json);

  // Removes a message (used by Retry to drop a failed or stopped answer).
  void delete_message(const std::string& id);

  // After a crash, answers left "streaming" become "stopped". Returns how many.
  int recover_interrupted();

  // ── Settings ───────────────────────────────────────────────────────────────
  std::optional<std::string> get_setting(const std::string& key);
  void set_setting(const std::string& key, const std::string& value);

  Db& db() { return db_; }
  int64_t now();  // ms since epoch, from the clock given (tests) or the system

 private:
  void touch(const std::string& conversation_id, int64_t at);
  Project require_project(const std::string& id);

  Db db_;
  Clock clock_;
};

}  // namespace locobrain_core
