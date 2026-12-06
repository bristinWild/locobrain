// Tests for src/data_location.{h,cpp}: choosing the data folder and copying
// the pre-1.7 database in once.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

#include "data_location.h"
#include "locobrain_core/store.h"

static int fails = 0;
#define CHECK(c, what)                                                     \
  do {                                                                     \
    if (!(c)) { std::printf("FAIL %s (line %d)\n", what, __LINE__); ++fails; } \
    else std::printf("ok   %s\n", what);                                   \
  } while (0)

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir root;
  const QString oldDir = root.filePath("ui-host/module_data/locobrain");
  const QString newDir = root.filePath("persist");
  QDir().mkpath(oldDir);
  QDir().mkpath(newDir);

  CHECK(data_location::chooseDir(newDir) == newDir, "host persistence path is used when given");

  // An old database with a project and an uncheckpointed WAL.
  {
    locobrain_core::Store s((oldDir + "/locobrain.sqlite3").toStdString());
    auto p = s.create_project("Forumer");
    s.set_project_instructions(p.id, "Answer briefly.");
    auto c = s.create_conversation(p.id);
    s.add_message(c.id, "user", "Hi");
    s.set_setting("theme", "dark");
    // The Store stays open here on purpose: the copy must be consistent anyway.
    auto m = data_location::migrateIfNeeded(newDir, {root.filePath("nothing-here"), oldDir});
    CHECK(m.copied && m.from == oldDir && m.error.isEmpty(), "old database copied from the legacy folder");
  }
  {
    locobrain_core::Store s((newDir + "/locobrain.sqlite3").toStdString());
    const auto projects = s.list_projects();
    CHECK(projects.size() == 1 && projects[0].name == "Forumer" && projects[0].instructions == "Answer briefly.",
          "projects survive the move");
    CHECK(s.get_setting("theme").value_or("") == "dark", "settings survive the move");
    CHECK(s.list_conversations(projects[0].id).size() == 1, "chats survive the move");
  }
  CHECK(QFile::exists(oldDir + "/locobrain.sqlite3"), "old database left in place");
  CHECK((QFile::permissions(newDir + "/locobrain.sqlite3") & (QFileDevice::ReadOther | QFileDevice::ReadGroup)) == 0,
        "copy is private (0600)");

  auto again = data_location::migrateIfNeeded(newDir, {oldDir});
  CHECK(!again.copied, "never overwrites an existing database");

  // A symlinked old database is not followed.
  {
    const QString linkDir = root.filePath("linked");
    const QString fresh = root.filePath("fresh");
    QDir().mkpath(linkDir);
    QDir().mkpath(fresh);
    QFile::link(oldDir + "/locobrain.sqlite3", linkDir + "/locobrain.sqlite3");
    auto m = data_location::migrateIfNeeded(fresh, {linkDir});
    CHECK(!m.copied && !QFile::exists(fresh + "/locobrain.sqlite3"), "symlinked database is ignored");
  }
  // Nothing to migrate.
  {
    const QString empty = root.filePath("empty");
    QDir().mkpath(empty);
    auto m = data_location::migrateIfNeeded(empty, {root.filePath("none")});
    CHECK(!m.copied && m.error.isEmpty(), "no old database: nothing happens");
  }
  std::printf(fails ? "data_location: %d FAILED\n" : "data_location: all passed\n", fails);
  return fails ? 1 : 0;
}
