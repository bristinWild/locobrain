#pragma once

// Folder import (2.1): turns a folder or repo the user picked into a folder
// source whose text files are split into passages.
//
// Safety rules:
//   - reads only inside the chosen folder, never follows symlinks;
//   - skips hidden files and folders (.git, .env, …), dependency and build
//     folders, key and certificate files, binaries, and what the folder's
//     root .gitignore ignores;
//   - text files only (valid UTF-8, no NUL bytes), within size limits.
// Refreshing an imported folder re-reads it: changed files are re-split, new
// ones added, deleted ones removed. A file whose size and modification time
// are the same as last time isn't read at all (automatic refresh, 2.3).

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "locobrain_core/store.h"

namespace locobrain_core {

struct ImportLimits {
  size_t max_file_bytes = 512 * 1024;        // larger files are skipped
  size_t max_files = 5000;                   // files imported per folder
  size_t max_total_bytes = 64 * 1024 * 1024; // text imported per folder
  size_t max_entries_scanned = 200000;       // stop walking huge trees
};

struct ImportProgress {
  std::string stage;   // "scanning" | "reading"
  size_t files_total = 0;
  size_t files_done = 0;
};

struct ImportReport {
  std::string source_id;
  size_t added = 0;
  size_t updated = 0;
  size_t unchanged = 0;
  size_t removed = 0;
  size_t skipped_not_text = 0;   // binary, not UTF-8, or a known binary type
  size_t skipped_too_large = 0;
  size_t skipped_over_limit = 0; // past max_files / max_total_bytes
  size_t skipped_unreadable = 0;
  size_t passages = 0;           // passages in the folder after the import
  bool cancelled = false;
  bool truncated = false;        // the folder had more entries than max_entries_scanned
};

// Root .gitignore rules (a practical subset: comments, blank lines, "dir/",
// "/anchored", globs with * ? [ ], "**"; negations are ignored).
class IgnoreRules {
 public:
  void add_line(std::string_view line);
  bool ignored(const std::string& relative_path, bool is_dir) const;

 private:
  struct Rule {
    std::string pattern;
    bool dir_only = false;
    bool anchored = false;   // contains a '/': matched against the whole path
  };
  std::vector<Rule> rules_;
};

// True for names LocoBrain never imports: hidden files and folders, folders
// like node_modules or build output, keys and certificates, known binaries.
bool skip_dir_name(std::string_view name);
bool skip_file_name(std::string_view name);

// Imports `root` (an absolute path to a folder) into the project. If that
// folder is already in the project it is refreshed instead. `store` must be
// used by this thread only (the backend gives the import its own Store).
// Throws StoreError for a bad folder ("Folder not found", …).
ImportReport import_folder(Store& store, const std::string& project_id, const std::string& root,
                           const ImportLimits& limits = {},
                           const std::function<void(const ImportProgress&)>& progress = {},
                           const std::atomic<bool>* cancel = nullptr);

// Re-reads an imported folder (same rules as import_folder).
ImportReport refresh_folder(Store& store, const std::string& folder_source_id, const ImportLimits& limits = {},
                            const std::function<void(const ImportProgress&)>& progress = {},
                            const std::atomic<bool>* cancel = nullptr);

}  // namespace locobrain_core
