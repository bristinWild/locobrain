#pragma once

// Where LocoBrain keeps its database (1.7), and moving it there once.
//
// As a module backend, LocoBrain gets a data folder from the host:
// LogosModuleContext::instancePersistencePath() ("survives upgrades, wiped on
// uninstall"). Before 1.7 the backend ran in ui-host and kept its database
// under ui-host's own folder (Logos/ui-host/module_data/locobrain), or under
// $LOGOS_USER_DIR/module_data/locobrain when Basecamp set that.
//
// On first start with an empty new folder, the newest-looking old database is
// copied in with SQLite's VACUUM INTO (a consistent copy, WAL included). The
// old file is left where it was. Only regular files are read, never through a
// symlink.

#include <QString>
#include <QStringList>

namespace data_location {

// The folder to use: the host's persistence path when there is one, else the
// pre-1.7 rule (LOGOS_USER_DIR, else AppDataLocation) for tests and dev runs.
QString chooseDir(const QString& persistencePath);

// Folders an older LocoBrain may have used, most likely first.
QStringList legacyDirs();

// 0.4.0: the app's backend folders (module_data/locobrain_backend/<instance>)
// next to the core's folder `dir`, newest database first. Plain or encrypted
// databases are both copied (encrypted ones byte for byte), with backups.json.
QStringList appBackendDirs(const QString& dir);

struct Migration {
  bool copied = false;
  QString from;     // folder the database came from
  QString error;    // set if a copy was attempted and failed
};

// If `dir` has no locobrain.sqlite3, copy one from the first legacy folder
// that has it. `dir` must exist.
Migration migrateIfNeeded(const QString& dir, const QStringList& candidates);

}  // namespace data_location
