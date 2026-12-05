#include "locobrain_core/migrations.h"

#include <string>

#include "locobrain_core/db.h"

namespace locobrain_core {

namespace {

// Each entry moves the schema from version i to i + 1. Never edit a shipped
// step: add a new one. Table and column names follow docs/DEVELOPMENT.md §4,
// which follows the V1 design (README §6) so later phases only add.
const char* const kSteps[] = {
    // 1: Phase 1 (projects, conversations, messages, settings).
    R"sql(
CREATE TABLE IF NOT EXISTS meta (
  key   TEXT PRIMARY KEY,
  value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS settings (
  key   TEXT PRIMARY KEY,
  value TEXT NOT NULL
);

CREATE TABLE projects (
  id            TEXT PRIMARY KEY,
  name          TEXT NOT NULL,
  instructions  TEXT NOT NULL DEFAULT '',
  default_model TEXT,
  privacy_mode  TEXT NOT NULL DEFAULT 'private' CHECK (privacy_mode IN ('private', 'connectable')),
  created_at    INTEGER NOT NULL,
  updated_at    INTEGER NOT NULL
);

CREATE TABLE conversations (
  id         TEXT PRIMARY KEY,
  project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  title      TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);
CREATE INDEX conversations_by_project ON conversations(project_id, updated_at);

CREATE TABLE messages (
  seq             INTEGER PRIMARY KEY AUTOINCREMENT,
  id              TEXT NOT NULL UNIQUE,
  conversation_id TEXT NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,
  role            TEXT NOT NULL CHECK (role IN ('system', 'user', 'assistant')),
  content         TEXT NOT NULL DEFAULT '',
  model           TEXT,
  status          TEXT NOT NULL DEFAULT 'complete' CHECK (status IN ('complete', 'streaming', 'stopped', 'error')),
  error           TEXT,
  created_at      INTEGER NOT NULL
);
CREATE INDEX messages_by_conversation ON messages(conversation_id, seq);
)sql",
};

constexpr int kStepCount = static_cast<int>(sizeof(kSteps) / sizeof(kSteps[0]));

void ensure_meta(Db& db) {
  db.exec("CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL);");
}

}  // namespace

int latest_schema_version() { return kStepCount; }

int current_schema_version(Db& db) {
  ensure_meta(db);
  auto st = db.prepare("SELECT value FROM meta WHERE key = 'schema_version'");
  if (!st.step()) return 0;
  try {
    return std::stoi(st.text(0));
  } catch (...) {
    throw DbError("meta.schema_version is not a number");
  }
}

void migrate(Db& db) {
  int version = current_schema_version(db);
  if (version > kStepCount)
    throw DbError("database schema " + std::to_string(version) + " is newer than this LocoBrain (" +
                  std::to_string(kStepCount) + ")");
  while (version < kStepCount) {
    Transaction tx(db);
    db.exec(kSteps[version]);
    ++version;
    db.prepare("INSERT INTO meta(key, value) VALUES('schema_version', ?1) "
               "ON CONFLICT(key) DO UPDATE SET value = excluded.value")
        .bind(1, std::to_string(version))
        .run();
    tx.commit();
  }
}

}  // namespace locobrain_core
