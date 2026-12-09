#include "locobrain_core/crypt.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

#include <chrono>
#include <thread>

#include "locobrain_core/db.h"
#include "locobrain_core/migrations.h"
#include "locobrain_core/sqlite.h"

namespace locobrain_core {

namespace fs = std::filesystem;

namespace {

void remove_quiet(const std::string& p) {
  std::error_code ec;
  fs::remove(p, ec);
}

void remove_sidecars(const std::string& path) {
  remove_quiet(path + "-wal");
  remove_quiet(path + "-shm");
  remove_quiet(path + "-journal");
}

std::map<std::string, int64_t> row_counts(Db& db) {
  std::map<std::string, int64_t> out;
  std::vector<std::string> names;
  auto st = db.prepare(
      "SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' ORDER BY name");
  while (st.step()) names.push_back(st.text(0));
  for (const auto& n : names) {
    std::string quoted = "\"";
    for (char c : n) quoted += (c == '"') ? std::string("\"\"") : std::string(1, c);
    quoted += "\"";
    auto cs = db.prepare("SELECT count(*) FROM " + quoted);
    cs.step();
    out[n] = cs.integer(0);
  }
  return out;
}

}  // namespace

DbFile inspect_db_file(const std::string& path) {
  std::error_code ec;
  if (!fs::exists(path, ec) || fs::file_size(path, ec) == 0) return DbFile::Missing;
  std::ifstream f(path, std::ios::binary);
  char head[16] = {};
  f.read(head, sizeof head);
  if (f.gcount() == 16 && std::memcmp(head, "SQLite format 3", 16) == 0) return DbFile::Plain;
  return DbFile::Encrypted;
}

void wipe_file(const std::string& path) {
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (!ec) {
    const int fd = ::open(path.c_str(), O_WRONLY);
    if (fd >= 0) {
      std::vector<char> zeros(1 << 16, 0);
      uintmax_t left = size;
      while (left > 0) {
        const size_t n = static_cast<size_t>(left < zeros.size() ? left : zeros.size());
        if (::write(fd, zeros.data(), n) != static_cast<ssize_t>(n)) break;
        left -= n;
      }
      ::fsync(fd);
      ::close(fd);
    }
  }
  remove_quiet(path);
}

void encrypt_database(const std::string& path, const std::string& passphrase) {
  if (passphrase.empty()) throw DbError("passphrase is empty");
  if (inspect_db_file(path) != DbFile::Plain) throw DbError("database is not a plain database");

  const std::string tmp = path + ".enc.tmp";
  const std::string old = path + ".plain.old";
  remove_quiet(tmp);
  remove_sidecars(tmp);
  remove_quiet(old);

  std::map<std::string, int64_t> plain_counts;
  try {
    {
      Db plain(path);
      plain.exec("PRAGMA wal_checkpoint(TRUNCATE);");
      plain_counts = row_counts(plain);
      {
        auto attach = plain.prepare("ATTACH DATABASE ?1 AS enc KEY ?2");
        attach.bind(1, tmp).bind(2, passphrase);
        attach.run();
      }
      plain.exec("SELECT sqlcipher_export('enc');");
      plain.exec("DETACH DATABASE enc;");
    }
    {
      Db enc(tmp, passphrase);  // proves the key works
      {
        auto ic = enc.prepare("PRAGMA integrity_check");
        if (!ic.step() || ic.text(0) != "ok") throw DbError("encrypted copy failed its integrity check");
      }
      if (row_counts(enc) != plain_counts) throw DbError("encrypted copy has different row counts");
      bool has_fts = false;
      {
        auto q = enc.prepare("SELECT 1 FROM sqlite_master WHERE name = 'chunks_fts'");
        has_fts = q.step();
      }
      if (has_fts) enc.exec("INSERT INTO chunks_fts(chunks_fts) VALUES('integrity-check');");
      enc.exec("PRAGMA wal_checkpoint(TRUNCATE);");
    }
  } catch (...) {
    remove_quiet(tmp);
    remove_sidecars(tmp);
    throw;
  }
  remove_sidecars(tmp);
  {
    std::error_code pec;  // owner read/write only, as for any LocoBrain database
    fs::permissions(tmp, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, pec);
  }

  // Swap: the plaintext is moved aside, never overwritten, until the new file is in place.
  std::error_code ec;
  fs::rename(path, old, ec);
  if (ec) {
    remove_quiet(tmp);
    throw DbError("swap: cannot move the old database aside");
  }
  fs::rename(tmp, path, ec);
  if (ec) {
    fs::rename(old, path, ec);
    remove_quiet(tmp);
    throw DbError("swap: cannot put the encrypted database in place");
  }
  remove_sidecars(path);  // leftovers of the plaintext's WAL
  wipe_file(old);
}

void change_passphrase(const std::string& path, const std::string& old_passphrase,
                       const std::string& new_passphrase) {
  if (new_passphrase.empty()) throw DbError("passphrase is empty");
  Db db(path, old_passphrase);
  db.exec("PRAGMA wal_checkpoint(TRUNCATE);");
  if (sqlite3_rekey(db.handle(), new_passphrase.data(), static_cast<int>(new_passphrase.size())) != SQLITE_OK)
    throw DbError("change passphrase failed");
  db.exec("PRAGMA wal_checkpoint(TRUNCATE);");
}

void snapshot_encrypted(const std::string& path, const std::string& passphrase, const std::string& dest) {
  if (passphrase.empty()) throw DbError("passphrase is empty");
  remove_quiet(dest);
  remove_sidecars(dest);
  Db src(path, passphrase);
  sqlite3* out = nullptr;
  if (sqlite3_open_v2(dest.c_str(), &out, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
    if (out) sqlite3_close(out);
    throw DbError("snapshot: cannot create the copy");
  }
  auto fail_with = [&](const char* what) {
    sqlite3_close(out);
    remove_quiet(dest);
    remove_sidecars(dest);
    throw DbError(what);
  };
  if (sqlite3_key(out, passphrase.data(), static_cast<int>(passphrase.size())) != SQLITE_OK) fail_with("snapshot: key");
  sqlite3_backup* b = sqlite3_backup_init(out, "main", src.handle(), "main");
  if (!b) fail_with("snapshot: cannot start");
  int rc = SQLITE_OK;
  for (int tries = 0; tries < 100; ++tries) {
    rc = sqlite3_backup_step(b, -1);
    if (rc != SQLITE_BUSY && rc != SQLITE_LOCKED) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  sqlite3_backup_finish(b);
  if (rc != SQLITE_DONE) fail_with("snapshot: copy failed");
  // One file, not WAL: what is uploaded is exactly this file.
  sqlite3_exec(out, "PRAGMA journal_mode = DELETE;", nullptr, nullptr, nullptr);
  sqlite3_close(out);
  remove_sidecars(dest);
  std::error_code pec;
  fs::permissions(dest, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, pec);
  if (check_database(dest, passphrase).ok == false) {
    remove_quiet(dest);
    throw DbError("snapshot: the copy failed its check");
  }
}

DbCheck check_database(const std::string& path, const std::string& passphrase) {
  DbCheck r;
  if (inspect_db_file(path) != DbFile::Encrypted) {
    r.problem = "damaged";
    return r;
  }
  try {
    // A read-only open of a copy would leave no -wal; a normal open then closing is fine too.
    Db db(path, passphrase);
    {
      auto ic = db.prepare("PRAGMA integrity_check");
      if (!ic.step() || ic.text(0) != "ok") {
        r.problem = "damaged";
        return r;
      }
    }
    r.schema = current_schema_version(db);
    if (r.schema > latest_schema_version()) {
      r.problem = "newer";
      return r;
    }
    r.ok = true;
  } catch (const DbLocked&) {
    r.problem = "locked";
  } catch (const std::exception&) {
    r.problem = "damaged";
  }
  return r;
}

}  // namespace locobrain_core
