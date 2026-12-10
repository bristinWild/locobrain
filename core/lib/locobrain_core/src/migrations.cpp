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

    // 2: Phase 2 memory (2.1): sources (notes, imported folders and their
    // files), passages ("chunks", README §6) with an FTS5 keyword index kept
    // in step by triggers, and the citations an answer was given.
    R"sql(
CREATE TABLE sources (
  id           TEXT PRIMARY KEY,
  project_id   TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  parent_id    TEXT REFERENCES sources(id) ON DELETE CASCADE,
  kind         TEXT NOT NULL CHECK (kind IN ('note', 'folder', 'file')),
  title        TEXT NOT NULL DEFAULT '',
  path_or_ref  TEXT NOT NULL DEFAULT '',
  body         TEXT,
  content_hash TEXT,
  bytes        INTEGER NOT NULL DEFAULT 0,
  status       TEXT NOT NULL DEFAULT 'ready' CHECK (status IN ('ready', 'importing', 'error')),
  error        TEXT,
  author       TEXT NOT NULL DEFAULT 'user',
  created_at   INTEGER NOT NULL,
  updated_at   INTEGER NOT NULL
);
CREATE INDEX sources_by_project ON sources(project_id, parent_id);
CREATE UNIQUE INDEX sources_child_path ON sources(parent_id, path_or_ref) WHERE parent_id IS NOT NULL;

CREATE TABLE chunks (
  id              INTEGER PRIMARY KEY,
  source_id       TEXT NOT NULL REFERENCES sources(id) ON DELETE CASCADE,
  project_id      TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  position        INTEGER NOT NULL,
  heading         TEXT NOT NULL DEFAULT '',
  line_start      INTEGER NOT NULL DEFAULT 0,
  line_end        INTEGER NOT NULL DEFAULT 0,
  text            TEXT NOT NULL,
  embedding       BLOB,
  embedding_model TEXT
);
CREATE INDEX chunks_by_source ON chunks(source_id, position);
CREATE INDEX chunks_by_project ON chunks(project_id);

CREATE VIRTUAL TABLE chunks_fts USING fts5(
  text, heading, content='chunks', content_rowid='id', tokenize='unicode61 remove_diacritics 2'
);
CREATE TRIGGER chunks_ai AFTER INSERT ON chunks BEGIN
  INSERT INTO chunks_fts(rowid, text, heading) VALUES (new.id, new.text, new.heading);
END;
CREATE TRIGGER chunks_ad AFTER DELETE ON chunks BEGIN
  INSERT INTO chunks_fts(chunks_fts, rowid, text, heading) VALUES ('delete', old.id, old.text, old.heading);
END;
CREATE TRIGGER chunks_au AFTER UPDATE OF text, heading ON chunks BEGIN
  INSERT INTO chunks_fts(chunks_fts, rowid, text, heading) VALUES ('delete', old.id, old.text, old.heading);
  INSERT INTO chunks_fts(rowid, text, heading) VALUES (new.id, new.text, new.heading);
END;

ALTER TABLE messages ADD COLUMN citations TEXT;
)sql",

    // 3: 2.3 and auto-refresh. Remembered facts (learned from chats or added
    // by the user), each project's learning mode, and the file size and time
    // that let a refresh skip unchanged files without reading them.
    R"sql(
ALTER TABLE projects ADD COLUMN learning TEXT NOT NULL DEFAULT 'review' CHECK (learning IN ('off', 'review', 'auto'));
ALTER TABLE sources ADD COLUMN file_size INTEGER;
ALTER TABLE sources ADD COLUMN mtime INTEGER;

CREATE TABLE facts (
  id              TEXT PRIMARY KEY,
  project_id      TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  text            TEXT NOT NULL,
  status          TEXT NOT NULL CHECK (status IN ('candidate', 'active', 'rejected')),
  origin          TEXT NOT NULL CHECK (origin IN ('user', 'answer', 'manual')),
  conversation_id TEXT REFERENCES conversations(id) ON DELETE SET NULL,
  message_id      TEXT,
  embedding       BLOB,
  embedding_model TEXT,
  created_at      INTEGER NOT NULL,
  updated_at      INTEGER NOT NULL
);
CREATE INDEX facts_by_project ON facts(project_id, status);
)sql",
    // 4: 3.1 / 3.2. Agents: who may reach a Connectable project (token kept
    // only as a hash), what they did (the access log), and who proposed a fact.
    R"sql(
ALTER TABLE facts ADD COLUMN author TEXT;
CREATE TABLE connections (
  id           TEXT PRIMARY KEY,
  project_id   TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  label        TEXT NOT NULL,
  token_hash   TEXT NOT NULL UNIQUE,
  access       TEXT NOT NULL CHECK (access IN ('read', 'read_write')),
  expires_at   INTEGER,
  created_at   INTEGER NOT NULL,
  last_used_at INTEGER,
  revoked_at   INTEGER
);
CREATE INDEX connections_by_project ON connections(project_id);
CREATE TABLE access_log (
  id            INTEGER PRIMARY KEY AUTOINCREMENT,
  project_id    TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  connection_id TEXT,
  label         TEXT NOT NULL,
  action        TEXT NOT NULL,
  detail        TEXT NOT NULL,
  outcome       TEXT NOT NULL CHECK (outcome IN ('ok', 'denied', 'error')),
  at            INTEGER NOT NULL
);
CREATE INDEX access_by_project ON access_log(project_id, at);
)sql",
    // 5: 0.4.0 read grants (#5). A connection keeps its one home project and
    // may also READ other Connectable projects, each grant with its own expiry.
    R"sql(
CREATE TABLE connection_grants (
  connection_id TEXT NOT NULL REFERENCES connections(id) ON DELETE CASCADE,
  project_id    TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
  expires_at    INTEGER,
  created_at    INTEGER NOT NULL,
  revoked_at    INTEGER,
  PRIMARY KEY (connection_id, project_id)
);
CREATE INDEX grants_by_project ON connection_grants(project_id);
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
