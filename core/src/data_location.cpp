#include "data_location.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "locobrain_core/sqlite.h"

namespace data_location {

namespace {
const QString kFile = QStringLiteral("locobrain.sqlite3");
const QString kSub = QStringLiteral("module_data/locobrain");

bool regularFile(const QString& path) {
  const QFileInfo fi(path);
  return fi.exists() && fi.isFile() && !fi.isSymLink();
}
}  // namespace

QString chooseDir(const QString& persistencePath) {
  if (!persistencePath.isEmpty()) return persistencePath;
  const QString userDir = qEnvironmentVariable("LOGOS_USER_DIR");
  if (!userDir.isEmpty()) return QDir(userDir).filePath(kSub);
  return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(kSub);
}

QStringList legacyDirs() {
  QStringList dirs;
  const QString userDir = qEnvironmentVariable("LOGOS_USER_DIR");
  if (!userDir.isEmpty()) dirs << QDir(userDir).filePath(kSub);
  // ui-host's AppDataLocation: <GenericData>/Logos/ui-host (macOS:
  // ~/Library/Application Support, Linux: ~/.local/share).
  const QString generic = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  if (!generic.isEmpty()) dirs << QDir(generic).filePath(QStringLiteral("Logos/ui-host/") + kSub);
  return dirs;
}

Migration migrateIfNeeded(const QString& dir, const QStringList& candidates) {
  Migration m;
  const QString target = QDir(dir).filePath(kFile);
  if (QFileInfo::exists(target)) return m;   // already has a database: never overwrite
  for (const QString& c : candidates) {
    const QString source = QDir(c).filePath(kFile);
    if (QDir(c).absolutePath() == QDir(dir).absolutePath() || !regularFile(source)) continue;
    // Refuse a folder reached through a symlink too.
    if (QFileInfo(c).isSymLink()) continue;

    sqlite3* db = nullptr;
    const QByteArray src = source.toUtf8();
    int rc = sqlite3_open_v2(src.constData(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW, nullptr);
    if (rc == SQLITE_OK) {
      sqlite3_stmt* st = nullptr;
      rc = sqlite3_prepare_v2(db, "VACUUM INTO ?1", -1, &st, nullptr);
      if (rc == SQLITE_OK) {
        const QByteArray dst = target.toUtf8();
        sqlite3_bind_text(st, 1, dst.constData(), dst.size(), SQLITE_TRANSIENT);
        rc = sqlite3_step(st);
        if (rc == SQLITE_DONE) rc = SQLITE_OK;
      }
      sqlite3_finalize(st);
    }
    const QString err = rc == SQLITE_OK ? QString() : QString::fromUtf8(db ? sqlite3_errmsg(db) : "can't open");
    sqlite3_close(db);
    if (rc != SQLITE_OK) {
      QFile::remove(target);   // never leave a half-written copy
      m.error = err;
      m.from = c;
      return m;
    }
    QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    m.copied = true;
    m.from = c;
    return m;
  }
  return m;
}

}  // namespace data_location
