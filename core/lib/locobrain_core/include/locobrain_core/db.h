#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace locobrain_core {

// Any SQLite failure. The message never contains user content: only what
// SQLite reports about the statement and the step that failed.
class DbError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The file is encrypted and the key is missing or wrong. Never says which.
class DbLocked : public DbError {
 public:
  using DbError::DbError;
};

class Stmt;

// A thin RAII wrapper over one SQLite connection.
class Db {
 public:
  // Opens (or creates) the database at `path`; ":memory:" for tests.
  // Turns on foreign keys and WAL, and makes a new file owner-only (0600).
  // A non-empty `key` is the passphrase: a new file is created encrypted, an
  // existing one must be encrypted with that passphrase. An encrypted file
  // opened with no key or a wrong key throws DbLocked.
  explicit Db(const std::string& path, const std::string& key = {});
  ~Db();
  Db(const Db&) = delete;
  Db& operator=(const Db&) = delete;

  // Runs one or more statements with no parameters and no results.
  void exec(std::string_view sql);

  Stmt prepare(std::string_view sql);

  // Rows changed by the last INSERT / UPDATE / DELETE.
  int changes() const;
  int64_t last_insert_rowid() const;

  sqlite3* handle() const { return db_; }

 private:
  sqlite3* db_ = nullptr;
};

// One prepared statement. Bind with 1-based indexes, then step().
class Stmt {
 public:
  Stmt(sqlite3* db, std::string_view sql);
  ~Stmt();
  Stmt(Stmt&& other) noexcept;
  Stmt(const Stmt&) = delete;
  Stmt& operator=(const Stmt&) = delete;

  Stmt& bind(int index, std::string_view text);
  Stmt& bind(int index, int64_t value);
  Stmt& bind_optional(int index, const std::optional<std::string>& text);  // nullopt -> NULL
  Stmt& bind_null(int index);
  Stmt& bind_blob(int index, const void* data, size_t bytes);

  // true while a row is available; false when done.
  bool step();
  // For statements that return no rows.
  void run();

  std::string text(int column) const;                  // NULL -> ""
  std::optional<std::string> optional_text(int column) const;
  int64_t integer(int column) const;
  double real(int column) const;
  bool is_null(int column) const;
  // A BLOB column: its bytes (valid until the next step) and size.
  const void* blob(int column) const;
  size_t blob_size(int column) const;

 private:
  sqlite3* db_ = nullptr;
  sqlite3_stmt* stmt_ = nullptr;
};

// Commits on commit(); rolls back if destroyed first (e.g. on an exception).
class Transaction {
 public:
  explicit Transaction(Db& db);
  ~Transaction();
  void commit();

 private:
  Db& db_;
  bool done_ = false;
};

}  // namespace locobrain_core
