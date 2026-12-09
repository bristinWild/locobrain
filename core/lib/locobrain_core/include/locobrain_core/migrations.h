#pragma once

namespace locobrain_core {

class Db;

// Highest schema version this build knows.
int latest_schema_version();

// The schema version recorded in the database (0 for a new, empty one).
int current_schema_version(Db& db);

// Brings the database up to latest_schema_version(). Numbered, forward-only;
// each step runs in its own transaction and records meta.schema_version.
// Throws DbError if a step fails, or if the database is newer than this build
// (opened by a later LocoBrain): we never touch a schema we don't know.
void migrate(Db& db);

}  // namespace locobrain_core
