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

// Overwrites a file with zeros and removes it (best effort on journaling disks).
void wipe_file(const std::string& path);

}  // namespace locobrain_core
