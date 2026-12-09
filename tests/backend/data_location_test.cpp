// Tests for src/data_location.{h,cpp}: choosing the data folder and copying
// the pre-1.7 database in once.
#include <QCoreApplication>
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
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
  QTemporaryDir tmp;
  // SQLITE_OPEN_NOFOLLOW refuses a path with a symlink anywhere in it, and
  // macOS's temp folder sits under /var -> /private/var: use the real path.
  const QDir root(QFileInfo(tmp.path()).canonicalFilePath());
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
    if (!m.copied) std::printf("     copied=%d from=%s error=%s\n", m.copied, qPrintable(m.from), qPrintable(m.error));
  }
  {
    locobrain_core::Store s((newDir + "/locobrain.sqlite3").toStdString());
    const auto projects = s.list_projects();
    CHECK(projects.size() == 1 && projects[0].name == "Forumer" && projects[0].instructions == "Answer briefly.",
          "projects survive the move");
    CHECK(s.get_setting("theme").value_or("") == "dark", "settings survive the move");
    CHECK(!projects.empty() && s.list_conversations(projects[0].id).size() == 1, "chats survive the move");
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
  // 0.4.0: the app backend's folders next to the core's, newest first.
  {
    const QString md = root.filePath("md/module_data");
    const QString core = md + "/locobrain_core/c1";
    const QString older = md + "/locobrain_backend/a1", newer = md + "/locobrain_backend/b2";
    QDir().mkpath(core);
    QDir().mkpath(older);
    QDir().mkpath(newer);
    QDir().mkpath(md + "/locobrain_backend/empty");
    // Stands in for an SQLCipher file: no plain header, so it is copied byte for byte.
    const QByteArray cipher = QByteArray(4096, '\x5a');
    for (const QString& d : {older, newer}) {
      QFile f(d + "/locobrain.sqlite3");
      f.open(QIODevice::WriteOnly);
      f.write(cipher);
    }
    QFile w(newer + "/locobrain.sqlite3-wal");
    w.open(QIODevice::WriteOnly);
    w.write("journal");
    w.close();
    QFile b(newer + "/backups.json");
    b.open(QIODevice::WriteOnly);
    b.write("[]");
    b.close();
    QFile old(older + "/locobrain.sqlite3");
    old.open(QIODevice::ReadWrite);
    old.setFileTime(QDateTime::currentDateTime().addDays(-1), QFileDevice::FileModificationTime);
    old.close();

    const QStringList dirs = data_location::appBackendDirs(core);
    CHECK(dirs.size() == 2 && dirs[0] == newer && dirs[1] == older, "app backend folders found, newest first");
    auto m = data_location::migrateIfNeeded(core, dirs);
    QFile got(core + "/locobrain.sqlite3");
    got.open(QIODevice::ReadOnly);
    CHECK(m.copied && m.from == newer && got.readAll() == cipher, "encrypted database copied byte for byte");
    CHECK(QFile::exists(core + "/locobrain.sqlite3-wal"), "its journal comes too");
    CHECK(QFile::exists(core + "/backups.json"), "backups.json comes with it");
    CHECK(data_location::appBackendDirs(root.filePath("nowhere/x")).isEmpty(), "no app folder: none listed");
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
