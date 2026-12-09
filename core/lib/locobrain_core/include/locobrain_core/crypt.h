#pragma once

#include <string>

namespace locobrain_core {

// Encryption at rest (SQLCipher). The passphrase is the only key: a forgotten
// passphrase can't be recovered. Nothing here logs or returns user content.

enum class DbFile { Missing, Plain, Encrypted };

// Looks at the file's first bytes: a plain SQLite file starts with a fixed
// header; an encrypted one looks like random data. Missing or empty -> Missing.
DbFile inspect_db_file(const std::string& path);

// Encrypts the plain database at `path` in place. Copies it to a new encrypted
// file, checks the copy (integrity, row counts, search index), swaps it in, and
// only then overwrites and deletes the plaintext. On any failure the original
// is left untouched. Throws DbError.
void encrypt_database(const std::string& path, const std::string& passphrase);

// Re-encrypts an encrypted database under a new passphrase. Throws DbLocked
// when `old_passphrase` is wrong.
void change_passphrase(const std::string& path, const std::string& old_passphrase,
                       const std::string& new_passphrase);

// ── Backups (2.6) ────────────────────────────────────────────────────────────

// Writes a consistent copy of the live encrypted database at `path` to `dest`
// (SQLite's online backup, so chats can go on meanwhile). The copy is
// encrypted with the same passphrase and is a single file (no -wal). `dest`
// is replaced if it exists and is owner-only. Throws DbError / DbLocked.
void snapshot_encrypted(const std::string& path, const std::string& passphrase, const std::string& dest);

struct DbCheck {
  bool ok = false;
  int schema = 0;            // the schema version inside (0 when not ok)
  std::string problem;       // "locked" | "damaged" | "newer" | "" (never user content)
};

// Opens an encrypted database file with `passphrase` and checks it: it opens
// (else problem "locked"), passes integrity_check (else "damaged"), and its
// schema isn't newer than this build knows (else "newer"). Never modifies it.
DbCheck check_database(const std::string& path, const std::string& passphrase);

// Overwrites a file with zeros and removes it (best effort on journaling disks).
void wipe_file(const std::string& path);

}  // namespace locobrain_core
