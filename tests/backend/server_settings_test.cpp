// Tests for core/src/server_settings.{h,cpp}: server.json and the passphrase
// file used to unlock without a window (0.4.0).
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

#include "server_settings.h"

static int fails = 0;
#define CHECK(c, what)                                                     \
  do {                                                                     \
    if (!(c)) { std::printf("FAIL %s (line %d)\n", what, __LINE__); ++fails; } \
    else std::printf("ok   %s\n", what);                                   \
  } while (0)

static void put(const QString& path, const QByteArray& data, QFileDevice::Permissions perms) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
  f.write(data);
  f.close();
  QFile::setPermissions(path, perms);
}

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir tmp;
  const QDir dir(tmp.path());
  const auto own = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

  auto none = server_settings::load(dir.path());
  CHECK(!none.present && none.error.isEmpty() && none.passphraseFile.isEmpty(), "no server.json: nothing set");

  const QString pf = dir.filePath("pass");
  put(dir.filePath("server.json"),
      QByteArray("{\"passphraseFile\":\"") + pf.toUtf8() + "\",\"ollama\":\"127.0.0.1:11500\"}",
      own | QFileDevice::ReadGroup | QFileDevice::ReadOther);
  auto s = server_settings::load(dir.path());
  CHECK(s.present && s.error.isEmpty() && s.passphraseFile == pf && s.ollama == "127.0.0.1:11500",
        "server.json read (others may read it)");

  QString why;
  put(pf, "correct horse\n", own);
  CHECK(server_settings::readPassphrase(pf, &why) == "correct horse", "passphrase read, newline dropped");

  why.clear();
  put(pf, "correct horse\n", own | QFileDevice::ReadGroup);
  CHECK(server_settings::readPassphrase(pf, &why).isEmpty() && why.contains("other users"),
        "group-readable passphrase file refused");

  why.clear();
  put(pf, "\n", own);
  CHECK(server_settings::readPassphrase(pf, &why).isEmpty() && why.contains("empty"), "empty passphrase file refused");

  why.clear();
  put(pf, "correct horse", own);
  const QString link = dir.filePath("link");
  QFile::link(pf, link);
  CHECK(server_settings::readPassphrase(link, &why).isEmpty() && why.contains("symlink"), "symlinked passphrase file refused");

  why.clear();
  CHECK(server_settings::readPassphrase(dir.filePath("missing"), &why).isEmpty() && !why.isEmpty(),
        "missing passphrase file refused");

  put(dir.filePath("server.json"), "{\"passphraseFile\":\"relative/pass\"}", own);
  auto rel = server_settings::load(dir.path());
  CHECK(rel.passphraseFile.isEmpty() && rel.error.contains("absolute"), "relative passphrase path refused");

  put(dir.filePath("server.json"), "{\"passphraseFile\":\"/x\"}", own | QFileDevice::WriteOther);
  auto writable = server_settings::load(dir.path());
  CHECK(writable.passphraseFile.isEmpty() && writable.error.contains("changed by other users"),
        "server.json writable by others is ignored");

  put(dir.filePath("server.json"), "not json", own);
  CHECK(!server_settings::load(dir.path()).error.isEmpty(), "broken server.json reported");

  std::printf(fails ? "server_settings: %d FAILED\n" : "server_settings: all passed\n", fails);
  return fails ? 1 : 0;
}
