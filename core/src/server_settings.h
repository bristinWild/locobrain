#pragma once

// Settings for running LocoBrain without a window (0.4.0, headless).
//
// An optional file `server.json` in the core's data folder:
//   {
//     "passphraseFile": "/home/svc/.locobrain-passphrase",   // unlock at start
//     "ollama": "127.0.0.1:11434"                              // embeddings
//   }
// Both keys are optional; with no file nothing changes. The passphrase file
// opens the memory without anyone typing: anyone who can read it can read the
// memory. So it is used only when it is a regular file (not a symlink), owned
// by this user and readable by nobody else (0600 or 0400). server.json itself
// must not be writable by anyone else. Neither the file's content nor its path
// is ever logged.

#include <QString>

namespace server_settings {

struct Settings {
  bool present = false;     // server.json exists
  QString passphraseFile;   // "" = not set
  QString ollama;           // "" = not set
  QString error;            // why server.json, or a key in it, was not used
};

// Reads <dir>/server.json.
Settings load(const QString& dir);

// The passphrase in `path`, trailing newline removed. Empty (with `error`
// set) when the file is missing, a symlink, not ours, readable by others, or
// empty.
QString readPassphrase(const QString& path, QString* error);

}  // namespace server_settings
