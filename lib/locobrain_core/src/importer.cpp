#include "locobrain_core/importer.h"

#include <fnmatch.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "locobrain_core/memory.h"
#include "locobrain_core/text.h"

namespace fs = std::filesystem;

namespace locobrain_core {

namespace {

constexpr const char* kSplitVersion = "-s2";

std::string lower(std::string_view s) {
  std::string out(s);
  for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool ends_with(std::string_view s, std::string_view suffix) {
  return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

bool starts_with(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

// Reads at most `cap` + 1 bytes (so "too large" can be told apart).
std::optional<std::string> read_file(const fs::path& path, size_t cap) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::string data;
  data.resize(cap + 1);
  in.read(data.data(), static_cast<std::streamsize>(cap + 1));
  if (in.bad()) return std::nullopt;
  data.resize(static_cast<size_t>(in.gcount()));
  return data;
}

// Text for indexing: no BOM, LF line ends. nullopt if it isn't text.
std::optional<std::string> as_text(std::string data) {
  if (data.find('\0') != std::string::npos) return std::nullopt;
  if (starts_with(data, "\xEF\xBB\xBF")) data.erase(0, 3);
  if (!is_valid_utf8(data)) return std::nullopt;
  std::string out;
  out.reserve(data.size());
  for (size_t i = 0; i < data.size(); ++i) {
    if (data[i] == '\r' && i + 1 < data.size() && data[i + 1] == '\n') continue;
    out += data[i];
  }
  return out;
}

struct Candidate {
  fs::path path;
  std::string relative;  // with '/' separators
  uintmax_t size = 0;
  int64_t mtime = 0;     // file_clock ticks: compared, never shown
};

struct Scan {
  std::vector<Candidate> files;
  size_t too_large = 0;
  size_t not_text = 0;   // skipped by name (binary types)
  bool truncated = false;
};

IgnoreRules load_gitignore(const fs::path& root) {
  IgnoreRules rules;
  std::ifstream in(root / ".gitignore");
  std::string line;
  size_t n = 0;
  while (in && std::getline(in, line) && n++ < 2000) rules.add_line(line);
  return rules;
}

Scan scan(const fs::path& root, const ImportLimits& limits, const std::atomic<bool>* cancel) {
  Scan out;
  const IgnoreRules ignore = load_gitignore(root);
  std::error_code ec;
  fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
  if (ec) throw StoreError("Couldn't read that folder");
  size_t entries = 0;
  for (; it != end; it.increment(ec)) {
    if (ec) {
      ec.clear();
      continue;
    }
    if (cancel && cancel->load()) break;
    if (++entries > limits.max_entries_scanned) {
      out.truncated = true;
      break;
    }
    const fs::directory_entry& entry = *it;
    const fs::path& p = entry.path();
    const std::string name = p.filename().string();
    std::error_code sec;
    const auto status = entry.symlink_status(sec);
    if (sec || fs::is_symlink(status)) {
      if (!sec && fs::is_directory(entry.status(sec))) it.disable_recursion_pending();
      continue;  // never follow symlinks
    }
    std::string relative = fs::relative(p, root, sec).generic_string();
    if (sec) continue;
    if (fs::is_directory(status)) {
      if (skip_dir_name(name) || ignore.ignored(relative, true)) it.disable_recursion_pending();
      continue;
    }
    if (!fs::is_regular_file(status)) continue;
    if (skip_file_name(name)) {
      if (!starts_with(name, ".")) ++out.not_text;  // hidden files aren't counted
      continue;
    }
    if (ignore.ignored(relative, false)) continue;
    const uintmax_t size = entry.file_size(sec);
    if (sec) continue;
    if (size > limits.max_file_bytes) {
      ++out.too_large;
      continue;
    }
    const auto when = entry.last_write_time(sec);
    const int64_t mtime = sec ? 0 : static_cast<int64_t>(when.time_since_epoch().count());
    out.files.push_back({p, std::move(relative), size, mtime});
  }
  std::sort(out.files.begin(), out.files.end(),
            [](const Candidate& a, const Candidate& b) { return a.relative < b.relative; });
  return out;
}

struct Child {
  std::string id;
  std::string hash;
  int64_t file_size = -1;
  int64_t mtime = 0;
};

ImportReport run_import(Store& store, const Source& folder, const ImportLimits& limits,
                        const std::function<void(const ImportProgress&)>& progress,
                        const std::atomic<bool>* cancel) {
  ImportReport report;
  report.source_id = folder.id;
  const fs::path root(folder.path_or_ref);
  std::error_code ec;
  if (!fs::is_directory(root, ec)) {
    store.db()
        .prepare("UPDATE sources SET status = 'error', error = 'The folder is no longer there', updated_at = ?2 WHERE id = ?1")
        .bind(1, folder.id)
        .bind(2, store.now())
        .run();
    throw StoreError("The folder is no longer there");
  }
  store.db()
      .prepare("UPDATE sources SET status = 'importing', error = NULL, updated_at = ?2 WHERE id = ?1")
      .bind(1, folder.id)
      .bind(2, store.now())
      .run();

  if (progress) progress({"scanning", 0, 0});
  Scan found;
  try {
    found = scan(root, limits, cancel);
  } catch (...) {
    store.db()
        .prepare("UPDATE sources SET status = 'error', error = 'Couldn''t read that folder' WHERE id = ?1")
        .bind(1, folder.id)
        .run();
    throw;
  }
  report.skipped_too_large = found.too_large;
  report.skipped_not_text = found.not_text;
  // Cancelled while scanning: the file list is incomplete, so nothing may be
  // treated as deleted.
  if (cancel && cancel->load()) report.cancelled = true;

  std::map<std::string, Child> existing;
  {
    auto st = store.db().prepare(
        "SELECT path_or_ref, id, COALESCE(content_hash, ''), COALESCE(file_size, -1), COALESCE(mtime, 0) "
        "FROM sources WHERE parent_id = ?1");
    st.bind(1, folder.id);
    while (st.step()) existing[st.text(0)] = {st.text(1), st.text(2), st.integer(3), st.integer(4)};
  }

  std::set<std::string> kept;
  size_t total_bytes = 0, files_in = 0, done = 0;
  const size_t total = found.files.size();
  const int64_t now = store.now();
  constexpr size_t kBatch = 25;
  auto tx = std::make_unique<Transaction>(store.db());
  size_t in_batch = 0;

  try {
  for (const Candidate& c : found.files) {
    if (report.cancelled || (cancel && cancel->load())) {
      report.cancelled = true;
      break;
    }
    if (progress && (done % 10 == 0)) progress({"reading", total, done});
    ++done;
    if (total_bytes + c.size > limits.max_total_bytes) {
      ++report.skipped_over_limit;
      continue;
    }
    // Same size and time as last time, split by this version: unchanged,
    // without reading it (what makes automatic refresh cheap).
    {
      auto old = existing.find(c.relative);
      if (old != existing.end() && files_in < limits.max_files && c.mtime != 0 &&
          old->second.file_size == static_cast<int64_t>(c.size) && old->second.mtime == c.mtime &&
          old->second.hash.size() > 3 &&
          old->second.hash.compare(old->second.hash.size() - std::strlen(kSplitVersion), std::string::npos, kSplitVersion) == 0) {
        kept.insert(c.relative);
        ++files_in;
        total_bytes += c.size;
        ++report.unchanged;
        continue;
      }
    }
    auto raw = read_file(c.path, limits.max_file_bytes);
    if (!raw) {
      ++report.skipped_unreadable;
      continue;
    }
    if (raw->size() > limits.max_file_bytes) {
      ++report.skipped_too_large;
      continue;
    }
    auto text = as_text(std::move(*raw));
    if (!text) {
      ++report.skipped_not_text;
      continue;
    }
    if (trim(*text).empty()) continue;
    if (files_in >= limits.max_files) {
      ++report.skipped_over_limit;
      continue;
    }
    // The splitter's version is part of the hash, so when splitting changes
    // (2.2: heading chains), Refresh re-splits every file once.
    const std::string hash = fnv1a64_hex(*text) + kSplitVersion;
    kept.insert(c.relative);
    ++files_in;
    total_bytes += text->size();

    auto old = existing.find(c.relative);
    if (old != existing.end() && old->second.hash == hash) {
      // Same text (e.g. touched, or imported before sizes were kept):
      // remember the size and time so next time it isn't read.
      store.db()
          .prepare("UPDATE sources SET file_size = ?2, mtime = ?3 WHERE id = ?1")
          .bind(1, old->second.id)
          .bind(2, static_cast<int64_t>(c.size))
          .bind(3, c.mtime)
          .run();
      ++report.unchanged;
      continue;
    }
    std::string id;
    if (old != existing.end()) {
      id = old->second.id;
      store.db()
          .prepare("UPDATE sources SET content_hash = ?2, bytes = ?3, updated_at = ?4, status = 'ready', error = NULL, "
                   "file_size = ?5, mtime = ?6 WHERE id = ?1")
          .bind(1, id)
          .bind(2, hash)
          .bind(3, static_cast<int64_t>(text->size()))
          .bind(4, now)
          .bind(5, static_cast<int64_t>(c.size))
          .bind(6, c.mtime)
          .run();
      ++report.updated;
    } else {
      id = new_id();
      const std::string title = fs::path(c.relative).filename().string();
      store.db()
          .prepare("INSERT INTO sources(id, project_id, parent_id, kind, title, path_or_ref, content_hash, bytes, "
                   "created_at, updated_at, file_size, mtime) VALUES(?1, ?2, ?3, 'file', ?4, ?5, ?6, ?7, ?8, ?8, ?9, ?10)")
          .bind(1, id)
          .bind(2, folder.project_id)
          .bind(3, folder.id)
          .bind(4, title)
          .bind(5, c.relative)
          .bind(6, hash)
          .bind(7, static_cast<int64_t>(text->size()))
          .bind(8, now)
          .bind(9, static_cast<int64_t>(c.size))
          .bind(10, c.mtime)
          .run();
      ++report.added;
    }
    replace_passages(store, id, folder.project_id, c.relative, split_text(*text, is_markdown_name(c.relative)));
    if (++in_batch >= kBatch) {
      tx->commit();
      tx = std::make_unique<Transaction>(store.db());
      in_batch = 0;
    }
  }

  // Files gone from the folder (only when the whole folder was read).
  if (!report.cancelled && !found.truncated) {
    for (const auto& [path, child] : existing) {
      if (kept.count(path)) continue;
      store.db().prepare("DELETE FROM sources WHERE id = ?1").bind(1, child.id).run();
      ++report.removed;
    }
  }
  report.truncated = found.truncated;

  // Folder totals and state.
  int64_t bytes = 0;
  {
    auto st = store.db().prepare("SELECT COALESCE(SUM(bytes), 0) FROM sources WHERE parent_id = ?1");
    st.bind(1, folder.id);
    st.step();
    bytes = st.integer(0);
  }
  std::optional<std::string> note;
  if (report.cancelled) note = "Import cancelled. Refresh to finish it.";
  store.db()
      .prepare("UPDATE sources SET status = ?2, error = ?3, bytes = ?4, updated_at = ?5 WHERE id = ?1")
      .bind(1, folder.id)
      .bind(2, report.cancelled ? std::string("error") : std::string("ready"))
      .bind_optional(3, note)
      .bind(4, bytes)
      .bind(5, store.now())
      .run();
  tx->commit();
  } catch (...) {
    tx.reset();  // rolls back the unfinished batch
    store.db()
        .prepare("UPDATE sources SET status = 'error', error = 'The import failed. Refresh to try again.' WHERE id = ?1")
        .bind(1, folder.id)
        .run();
    throw;
  }

  if (auto s = get_source(store, folder.id)) report.passages = static_cast<size_t>(s->passage_count);
  if (progress) progress({"reading", total, total});
  return report;
}

// fnmatch with a "**" understood as "any number of folders".
bool glob(const std::string& pattern, const std::string& text, bool pathname) {
  if (pattern.find("**") != std::string::npos) {
    std::string p = pattern;
    // "a/**/b" also matches "a/b"
    size_t pos;
    while ((pos = p.find("/**/")) != std::string::npos) {
      if (fnmatch(p.substr(0, pos + 1).append(p.substr(pos + 4)).c_str(), text.c_str(), 0) == 0) return true;
      p.replace(pos, 4, "/*/");
    }
    if (starts_with(p, "**/")) {
      if (fnmatch(p.substr(3).c_str(), text.c_str(), 0) == 0) return true;
    }
    return fnmatch(p.c_str(), text.c_str(), 0) == 0;  // '*' crosses '/' here
  }
  return fnmatch(pattern.c_str(), text.c_str(), pathname ? FNM_PATHNAME : 0) == 0;
}

std::string canonical_folder(const std::string& raw) {
  std::string path = trim(raw);
  if (starts_with(path, "file://")) path.erase(0, 7);
  if (path.empty()) throw StoreError("Choose a folder to import");
  if (starts_with(path, "~/") || path == "~") {
    const char* home = std::getenv("HOME");
    if (home) path = std::string(home) + path.substr(1);
  }
  fs::path p(path);
  if (!p.is_absolute()) throw StoreError("Use the folder's full path");
  std::error_code ec;
  if (!fs::exists(p, ec)) throw StoreError("Folder not found");
  if (!fs::is_directory(p, ec)) throw StoreError("That's a file, not a folder");
  fs::path canon = fs::canonical(p, ec);
  if (ec) throw StoreError("Couldn't open that folder");
  if (canon == canon.root_path()) throw StoreError("Pick a project folder, not the whole disk");
  if (const char* home = std::getenv("HOME")) {
    std::error_code hec;
    const fs::path h = fs::canonical(home, hec);
    if (!hec && canon == h) throw StoreError("Pick a project folder, not your whole home folder");
  }
  return canon.string();
}

}  // namespace

// ── Names never imported ─────────────────────────────────────────────────────

bool skip_dir_name(std::string_view name) {
  if (starts_with(name, ".")) return true;  // .git, .venv, .idea, .direnv, …
  static const std::set<std::string, std::less<>> dirs = {
      "node_modules", "bower_components", "jspm_packages", "vendor", "target", "build", "builds", "dist",
      "out", "result", "__pycache__", "venv", "env", "coverage", "DerivedData", "Pods", "Carthage",
      "cmake-build-debug", "cmake-build-release", "bin", "obj", "tmp", "temp", "logs", "site-packages",
      "_build", "deps", "elm-stuff", "zig-cache", "zig-out",
  };
  return dirs.count(name) > 0 || starts_with(name, "result-") || starts_with(name, "cmake-build-");
}

bool skip_file_name(std::string_view raw) {
  if (starts_with(raw, ".")) return true;  // .env, .npmrc, .DS_Store, …
  const std::string name = lower(raw);
  static const std::set<std::string, std::less<>> exact = {
      "package-lock.json", "yarn.lock", "pnpm-lock.yaml", "cargo.lock", "flake.lock", "poetry.lock",
      "composer.lock", "gemfile.lock", "go.sum", "id_rsa", "id_dsa", "id_ecdsa", "id_ed25519",
      "credentials", "credentials.json", "secrets.json", "secrets.yaml", "secrets.yml", "thumbs.db",
  };
  if (exact.count(name)) return true;
  if (starts_with(name, "id_rsa") || starts_with(name, "id_ed25519")) return true;
  static const char* const suffixes[] = {
      // keys, certificates, wallets
      ".pem", ".key", ".p12", ".pfx", ".keystore", ".jks", ".crt", ".cer", ".der", ".asc", ".gpg", ".kdbx",
      // images, media, fonts
      ".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".ico", ".icns", ".tiff", ".psd", ".svg", ".heic",
      ".mp3", ".mp4", ".mov", ".wav", ".flac", ".ogg", ".webm", ".avi", ".mkv", ".ttf", ".otf", ".woff",
      ".woff2", ".eot",
      // archives, binaries, packages, databases
      ".zip", ".gz", ".tgz", ".bz2", ".xz", ".7z", ".rar", ".tar", ".zst", ".dmg", ".iso", ".pkg", ".deb",
      ".rpm", ".exe", ".dll", ".so", ".dylib", ".a", ".o", ".obj", ".lib", ".class", ".jar", ".war", ".wasm",
      ".pyc", ".pyo", ".bin", ".dat", ".lgx", ".db", ".sqlite", ".sqlite3", ".db-wal", ".db-shm", ".pdf",
      ".doc", ".docx", ".xls", ".xlsx", ".ppt", ".pptx", ".numbers", ".pages",
      // generated text
      ".min.js", ".min.css", ".map", ".lock", ".log",
  };
  for (const char* s : suffixes)
    if (ends_with(name, s)) return true;
  return false;
}

// ── .gitignore ───────────────────────────────────────────────────────────────

void IgnoreRules::add_line(std::string_view raw) {
  std::string line = trim(raw);
  if (line.empty() || line[0] == '#' || line[0] == '!') return;  // negations aren't supported
  if (starts_with(line, "\\#") || starts_with(line, "\\!")) line.erase(0, 1);
  Rule r;
  if (ends_with(line, "/")) {
    r.dir_only = true;
    line.pop_back();
  }
  if (starts_with(line, "/")) {
    r.anchored = true;
    line.erase(0, 1);
  } else if (line.find('/') != std::string::npos) {
    r.anchored = true;
  }
  if (line.empty()) return;
  r.pattern = line;
  rules_.push_back(std::move(r));
}

bool IgnoreRules::ignored(const std::string& relative_path, bool is_dir) const {
  const auto slash = relative_path.rfind('/');
  const std::string base = slash == std::string::npos ? relative_path : relative_path.substr(slash + 1);
  for (const auto& r : rules_) {
    if (r.dir_only && !is_dir) continue;
    if (r.anchored) {
      if (glob(r.pattern, relative_path, true)) return true;
    } else {
      if (glob(r.pattern, base, false)) return true;
    }
  }
  return false;
}

// ── Import ───────────────────────────────────────────────────────────────────

ImportReport import_folder(Store& store, const std::string& project_id, const std::string& root,
                           const ImportLimits& limits, const std::function<void(const ImportProgress&)>& progress,
                           const std::atomic<bool>* cancel) {
  if (!store.get_project(project_id)) throw StoreError("project not found");
  const std::string folder_path = canonical_folder(root);
  if (auto existing = find_folder(store, project_id, folder_path))
    return run_import(store, *existing, limits, progress, cancel);

  const std::string id = new_id();
  const int64_t now = store.now();
  std::string title = fs::path(folder_path).filename().string();
  if (title.empty()) title = folder_path;
  store.db()
      .prepare("INSERT INTO sources(id, project_id, kind, title, path_or_ref, status, created_at, updated_at) "
               "VALUES(?1, ?2, 'folder', ?3, ?4, 'importing', ?5, ?5)")
      .bind(1, id)
      .bind(2, project_id)
      .bind(3, title)
      .bind(4, folder_path)
      .bind(5, now)
      .run();
  return run_import(store, *get_source(store, id), limits, progress, cancel);
}

ImportReport refresh_folder(Store& store, const std::string& folder_source_id, const ImportLimits& limits,
                            const std::function<void(const ImportProgress&)>& progress,
                            const std::atomic<bool>* cancel) {
  const auto folder = get_source(store, folder_source_id);
  if (!folder || folder->kind != "folder") throw StoreError("folder not found");
  return run_import(store, *folder, limits, progress, cancel);
}

}  // namespace locobrain_core
