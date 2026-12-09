#pragma once

// The one place SQLite is included. LocoBrain links SQLCipher (SQLite plus
// encryption at rest, built with FTS5); its header declares sqlite3_key only
// when SQLITE_HAS_CODEC is set.
#ifndef SQLITE_HAS_CODEC
#define SQLITE_HAS_CODEC 1
#endif
#include <sqlcipher/sqlite3.h>
