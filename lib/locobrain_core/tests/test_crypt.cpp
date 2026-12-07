#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "locobrain_core/crypt.h"
#include "locobrain_core/db.h"
#include "locobrain_core/memory.h"
#include "locobrain_core/store.h"
#include "locobrain_core/text.h"

using namespace locobrain_core;
namespace fs = std::filesystem;

namespace {

struct TempDir {
  fs::path dir = fs::temp_directory_path() / ("locobrain-crypt-" + new_id());
  TempDir() { fs::create_directories(dir); }
  ~TempDir() { std::error_code ec; fs::remove_all(dir, ec); }
  std::string file() const { return (dir / "locobrain.sqlite3").string(); }
};

std::string slurp(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

const char* kSecret = "ZEBRAQUILL-secret-sentence";

void test_new_encrypted_database() {
  TempDir t;
  std::string pid;
  {
    Store s(t.file(), {}, "correct horse");
    pid = s.create_project("Private").id;
    add_note(s, pid, "Note", std::string("The password manager is ") + kSecret + ".");
  }
  CHECK(inspect_db_file(t.file()) == DbFile::Encrypted);
  CHECK(slurp(t.file()).find(kSecret) == std::string::npos);
  CHECK(slurp(t.file()).find("SQLite format") == std::string::npos);

  CHECK_THROWS(DbLocked, Store(t.file()));
  CHECK_THROWS(DbLocked, Store(t.file(), {}, "wrong"));
  Store s(t.file(), {}, "correct horse");
  CHECK(s.get_project(pid).has_value());
  CHECK(!search(s, pid, "password manager").empty());
}

void test_encrypt_existing() {
  TempDir t;
  std::string pid;
  {
    Store s(t.file());
    pid = s.create_project("Old").id;
    add_note(s, pid, "Note", std::string("Remember ") + kSecret + " for later.");
    add_note(s, pid, "Second", "Keyword search must keep working after encryption.");
  }
  CHECK(inspect_db_file(t.file()) == DbFile::Plain);
  CHECK(slurp(t.file()).find(kSecret) != std::string::npos);

  encrypt_database(t.file(), "s3cret pass");

  CHECK(inspect_db_file(t.file()) == DbFile::Encrypted);
  CHECK(slurp(t.file()).find(kSecret) == std::string::npos);
  CHECK(!fs::exists(t.file() + ".plain.old"));
  CHECK(!fs::exists(t.file() + ".enc.tmp"));
  CHECK(!fs::exists(t.file() + "-wal") || slurp(t.file() + "-wal").find(kSecret) == std::string::npos);
  const auto perms = fs::status(t.file()).permissions();
  CHECK((perms & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);

  CHECK_THROWS(DbLocked, Store(t.file()));
  Store s(t.file(), {}, "s3cret pass");
  CHECK(s.get_project(pid).has_value());
  CHECK(!search(s, pid, "keyword search").empty());
  CHECK(!search(s, pid, "Remember later").empty());
  add_note(s, pid, "Third", "Writes work after encryption too.");  // and it stays writable
  CHECK(!search(s, pid, "writes work").empty());

  // Not a plain database any more: refuses to do it twice.
  CHECK_THROWS(DbError, encrypt_database(t.file(), "again"));
  CHECK_THROWS(DbError, encrypt_database(t.file() + ".missing", "x"));
}

void test_change_passphrase() {
  TempDir t;
  std::string pid;
  {
    Store s(t.file(), {}, "one");
    pid = s.create_project("P").id;
  }
  CHECK_THROWS(DbLocked, change_passphrase(t.file(), "nope", "two"));
  CHECK_THROWS(DbError, change_passphrase(t.file(), "one", ""));
  change_passphrase(t.file(), "one", "two");
  CHECK_THROWS(DbLocked, Store(t.file(), {}, "one"));
  Store s(t.file(), {}, "two");
  CHECK(s.get_project(pid).has_value());
}

void test_wipe_and_edge_keys() {
  TempDir t;
  const std::string p = (t.dir / "x").string();
  { std::ofstream(p) << "hello plaintext"; }
  wipe_file(p);
  CHECK(!fs::exists(p));
  // A passphrase with quotes, spaces and non-ASCII bytes is just bytes.
  const std::string odd = "pa'ss \"w\xc3\xb6rd\" ; --";
  {
    Store s(t.file(), {}, odd);
    s.create_project("Odd");
  }
  Store s(t.file(), {}, odd);
  CHECK_EQ(s.list_projects().size(), size_t(1));
}

}  // namespace

void test_crypt() {
  test_new_encrypted_database();
  test_encrypt_existing();
  test_change_passphrase();
  test_wipe_and_edge_keys();
}
