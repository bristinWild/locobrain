# Finds SQLCipher (SQLite with encryption). Needs FTS5: LocoBrain's search uses it.
# Hints: CMAKE_PREFIX_PATH or SQLCIPHER_ROOT. Headers are <sqlcipher/sqlite3.h>.
find_path(SQLCIPHER_INCLUDE_DIR sqlcipher/sqlite3.h HINTS ${SQLCIPHER_ROOT}/include)
find_library(SQLCIPHER_LIBRARY NAMES sqlcipher libsqlcipher HINTS ${SQLCIPHER_ROOT}/lib)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SQLCipher DEFAULT_MSG SQLCIPHER_LIBRARY SQLCIPHER_INCLUDE_DIR)
if(SQLCipher_FOUND AND NOT TARGET SQLCipher::SQLCipher)
    find_package(OpenSSL QUIET COMPONENTS Crypto)
    add_library(SQLCipher::SQLCipher UNKNOWN IMPORTED)
    set_target_properties(SQLCipher::SQLCipher PROPERTIES
        IMPORTED_LOCATION "${SQLCIPHER_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${SQLCIPHER_INCLUDE_DIR}")
    if(TARGET OpenSSL::Crypto)
        set_property(TARGET SQLCipher::SQLCipher APPEND PROPERTY INTERFACE_LINK_LIBRARIES OpenSSL::Crypto)
    endif()
endif()
