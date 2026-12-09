#include "locobrain_core/db.h"

#include "locobrain_core/sqlite.h"

#include <filesystem>
#include <utility>

namespace locobrain_core {

namespace {

[[noreturn]] void fail(sqlite3* db, const char* what) {
  std::string msg = what;
  if (db) {
    msg += ": ";
    msg += sqlite3_errmsg(db);
  }
  throw DbError(msg);
}

}  // namespace

Db::Db(const std::string& path, const std::string& key) {
  const bool on_disk = path != ":memory:" && !path.empty();
  const bool existed = on_disk && std::filesystem::exists(path);
  if (sqlite3_open_v2(path.c_str(), &db_,
                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                      nullptr) != SQLITE_OK) {
    std::string msg = "open database";
    if (db_) {
      msg += ": ";
      msg += sqlite3_errmsg(db_);
      sqlite3_close(db_);
      db_ = nullptr;
    }
    throw DbError(msg);
  }
  sqlite3_busy_timeout(db_, 5000);
  if (!key.empty() && sqlite3_key(db_, key.data(), static_cast<int>(key.size())) != SQLITE_OK) {
    sqlite3_close(db_);
    db_ = nullptr;
    throw DbError("set passphrase");
  }
  // The first read proves the key (or that the file isn't encrypted).
  if (sqlite3_exec(db_, "SELECT count(*) FROM sqlite_master;", nullptr, nullptr, nullptr) != SQLITE_OK) {
    const int rc = sqlite3_errcode(db_);
    sqlite3_close(db_);
    db_ = nullptr;
    if (rc == SQLITE_NOTADB) throw DbLocked("database is locked");
    throw DbError("open database: unreadable");
  }
  exec("PRAGMA foreign_keys = ON;");
  if (on_disk) {
    exec("PRAGMA journal_mode = WAL;");
    if (!existed) {
      std::error_code ec;  // best effort: owner read/write only
      std::filesystem::permissions(path,
                                   std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                   std::filesystem::perm_options::replace, ec);
    }
  }
}

Db::~Db() {
  if (db_) sqlite3_close_v2(db_);
}

void Db::exec(std::string_view sql) {
  std::string s(sql);
  char* err = nullptr;
  if (sqlite3_exec(db_, s.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
    std::string msg = std::string("exec: ") + (err ? err : "unknown error");
    sqlite3_free(err);
    throw DbError(msg);
  }
}

Stmt Db::prepare(std::string_view sql) { return Stmt(db_, sql); }

int Db::changes() const { return sqlite3_changes(db_); }
int64_t Db::last_insert_rowid() const { return sqlite3_last_insert_rowid(db_); }

Stmt::Stmt(sqlite3* db, std::string_view sql) : db_(db) {
  if (sqlite3_prepare_v2(db_, sql.data(), static_cast<int>(sql.size()), &stmt_, nullptr) != SQLITE_OK)
    fail(db_, "prepare");
}

Stmt::~Stmt() {
  if (stmt_) sqlite3_finalize(stmt_);
}

Stmt::Stmt(Stmt&& other) noexcept : db_(other.db_), stmt_(std::exchange(other.stmt_, nullptr)) {}

Stmt& Stmt::bind(int index, std::string_view text) {
  if (sqlite3_bind_text(stmt_, index, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT) != SQLITE_OK)
    fail(db_, "bind text");
  return *this;
}

Stmt& Stmt::bind(int index, int64_t value) {
  if (sqlite3_bind_int64(stmt_, index, value) != SQLITE_OK) fail(db_, "bind integer");
  return *this;
}

Stmt& Stmt::bind_optional(int index, const std::optional<std::string>& text) {
  return text ? bind(index, std::string_view(*text)) : bind_null(index);
}

Stmt& Stmt::bind_null(int index) {
  if (sqlite3_bind_null(stmt_, index) != SQLITE_OK) fail(db_, "bind null");
  return *this;
}

bool Stmt::step() {
  const int rc = sqlite3_step(stmt_);
  if (rc == SQLITE_ROW) return true;
  if (rc == SQLITE_DONE) return false;
  fail(db_, "step");
}

void Stmt::run() {
  while (step()) {
  }
}

std::string Stmt::text(int column) const {
  const auto* p = sqlite3_column_text(stmt_, column);
  if (!p) return {};
  return std::string(reinterpret_cast<const char*>(p), static_cast<size_t>(sqlite3_column_bytes(stmt_, column)));
}

std::optional<std::string> Stmt::optional_text(int column) const {
  if (sqlite3_column_type(stmt_, column) == SQLITE_NULL) return std::nullopt;
  return text(column);
}

int64_t Stmt::integer(int column) const { return sqlite3_column_int64(stmt_, column); }

double Stmt::real(int column) const { return sqlite3_column_double(stmt_, column); }

Stmt& Stmt::bind_blob(int index, const void* data, size_t bytes) {
  if (sqlite3_bind_blob64(stmt_, index, data, static_cast<sqlite3_uint64>(bytes), SQLITE_TRANSIENT) != SQLITE_OK)
    fail(db_, "bind blob");
  return *this;
}

const void* Stmt::blob(int column) const { return sqlite3_column_blob(stmt_, column); }

size_t Stmt::blob_size(int column) const { return static_cast<size_t>(sqlite3_column_bytes(stmt_, column)); }

bool Stmt::is_null(int column) const { return sqlite3_column_type(stmt_, column) == SQLITE_NULL; }

Transaction::Transaction(Db& db) : db_(db) { db_.exec("BEGIN IMMEDIATE;"); }

Transaction::~Transaction() {
  if (!done_) {
    try {
      db_.exec("ROLLBACK;");
    } catch (...) {
    }
  }
}

void Transaction::commit() {
  db_.exec("COMMIT;");
  done_ = true;
}

}  // namespace locobrain_core
