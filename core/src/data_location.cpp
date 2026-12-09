#include "data_location.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>

#include "locobrain_core/crypt.h"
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

QStringList appBackendDirs(const QString& dir) {
  // dir is <...>/module_data/locobrain_core/<instance>; 0.3.x kept its
  // database in <...>/module_data/locobrain_backend/<instance>.
  QDir moduleData(dir);
  if (!moduleData.cdUp() || !moduleData.cdUp()) return {};
  QDir backend(moduleData.filePath(QStringLiteral("locobrain_backend")));
  if (!backend.exists()) return {};
  QList<QPair<QDateTime, QString>> found;
  for (const QString& name : backend.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
    const QString d = backend.filePath(name);
    const QFileInfo db(QDir(d).filePath(kFile));
    if (regularFile(db.filePath())) found.append({db.lastModified(), d});
  }
  std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  QStringList out;
  for (const auto& f : found) out << f.second;
  return out;
}

namespace {

// SQLCipher files have no plain "SQLite format 3" header and can't be read
// without the passphrase, so VACUUM INTO can't copy them: copy the bytes
// instead (the database and its -wal; nothing writes to them any more).
// An empty main file (a WAL database never checkpointed) is not encrypted.
bool encrypted(const QString& path) {
  return locobrain_core::inspect_db_file(path.toStdString()) == locobrain_core::DbFile::Encrypted;
}

QString copyRaw(const QString& source, const QString& target) {
  if (!QFile::copy(source, target)) return QStringLiteral("can't copy the encrypted database");
  const QString wal = source + QStringLiteral("-wal");
  if (QFileInfo(wal).isFile() && !QFile::copy(wal, target + QStringLiteral("-wal"))) {
    QFile::remove(target);
    return QStringLiteral("can't copy the encrypted database's journal");
  }
  return {};
}

// The backup list belongs with the database it describes.
void copySidecars(const QString& from, const QString& to) {
  const QString name = QStringLiteral("backups.json");
  const QString src = QDir(from).filePath(name), dst = QDir(to).filePath(name);
  if (regularFile(src) && !QFileInfo::exists(dst) && QFile::copy(src, dst))
    QFile::setPermissions(dst, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

}  // namespace

Migration migrateIfNeeded(const QString& dir, const QStringList& candidates) {
  Migration m;
  const QString target = QDir(dir).filePath(kFile);
  if (QFileInfo::exists(target)) return m;   // already has a database: never overwrite
  for (const QString& c : candidates) {
    const QString source = QDir(c).filePath(kFile);
    if (QDir(c).absolutePath() == QDir(dir).absolutePath() || !regularFile(source)) continue;
    // Refuse a folder reached through a symlink too.
    if (QFileInfo(c).isSymLink()) continue;

    if (encrypted(source)) {
      const QString err = copyRaw(source, target);
      if (!err.isEmpty()) { m.error = err; m.from = c; return m; }
      QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
      copySidecars(c, dir);
      m.copied = true;
      m.from = c;
      return m;
    }

    sqlite3* db = nullptr;
    const QByteArray src = source.toUtf8();
    // Read-write (never create): a read-only connection can't use a database
    // whose -wal is still there, as after an app that was closed mid-write or
    // one still open. The contents are not changed; at most the journal is
    // folded back in.
    int rc = sqlite3_open_v2(src.constData(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW, nullptr);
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
    copySidecars(c, dir);
    m.copied = true;
    m.from = c;
    return m;
  }
  return m;
}

}  // namespace data_location
