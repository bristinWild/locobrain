#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "locobrain_core/importer.h"
#include "locobrain_core/memory.h"
#include "locobrain_core/store.h"

using namespace locobrain_core;
namespace fs = std::filesystem;

namespace {

void write(const fs::path& p, const std::string& content) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  out << content;
}

struct TempDir {
  fs::path path;
  TempDir() {
    std::string tmpl = (fs::temp_directory_path() / "locobrain-import-XXXXXX").string();
    path = mkdtemp(tmpl.data());
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

std::vector<std::string> file_paths(Store& s, const std::string& folder_id) {
  std::vector<std::string> out;
  auto st = s.db().prepare("SELECT path_or_ref FROM sources WHERE parent_id = ?1 ORDER BY path_or_ref");
  st.bind(1, folder_id);
  while (st.step()) out.push_back(st.text(0));
  return out;
}

void test_names_and_ignore() {
  CHECK(skip_dir_name(".git"));
  CHECK(skip_dir_name("node_modules"));
  CHECK(skip_dir_name("result-lgx"));
  CHECK(!skip_dir_name("src"));
  CHECK(skip_file_name(".env"));
  CHECK(skip_file_name("id_ed25519"));
  CHECK(skip_file_name("server.PEM"));
  CHECK(skip_file_name("logo.png"));
  CHECK(skip_file_name("app.min.js"));
  CHECK(skip_file_name("flake.lock"));
  CHECK(!skip_file_name("main.cpp"));
  CHECK(!skip_file_name("README.md"));

  IgnoreRules r;
  r.add_line("# comment");
  r.add_line("*.tmp");
  r.add_line("/generated");
  r.add_line("cache/");
  r.add_line("docs/**/draft.md");
  r.add_line("!keep.tmp");  // negations ignored
  CHECK(r.ignored("a/b/x.tmp", false));
  CHECK(r.ignored("keep.tmp", false));
  CHECK(r.ignored("generated", true));
  CHECK(!r.ignored("src/generated", true));  // anchored to the root
  CHECK(r.ignored("src/cache", true));
  CHECK(!r.ignored("src/cache", false));     // "cache/" is for folders only
  CHECK(r.ignored("docs/draft.md", false));
  CHECK(r.ignored("docs/a/b/draft.md", false));
  CHECK(!r.ignored("src/main.cpp", false));
}

void test_import_and_refresh() {
  TempDir dir;
  const fs::path root = dir.path / "forumer";
  write(root / "README.md", "# Forumer\nA serverless forum on Logos Delivery.\n");
  write(root / "src/sync.cpp", "// Sync posts over Logos Delivery\nvoid sync() {}\n");
  write(root / "src/empty.txt", "   \n");
  write(root / ".env", "SECRET=1\n");
  write(root / ".git/config", "[core]\n");
  write(root / "node_modules/x/index.js", "module.exports = 1;\n");
  write(root / "logo.png", "\x89PNG");
  write(root / "data.bin2", std::string("\0\1\2binary", 9));
  write(root / "latin1.txt", "caf\xe9\n");
  write(root / "big.txt", std::string(600 * 1024, 'a'));
  write(root / "notes/ignored.tmp", "ignored by gitignore\n");
  write(root / ".gitignore", "*.tmp\n");
  std::error_code ec;
  fs::create_symlink("/etc", root / "link-out", ec);           // never followed
  fs::create_symlink(root / "README.md", root / "link.md", ec);

  Store s(":memory:");
  auto p = s.create_project("Forumer");
  size_t progress_calls = 0;
  auto report = import_folder(s, p.id, root.string(), {}, [&](const ImportProgress&) { ++progress_calls; });
  CHECK(progress_calls > 0);
  CHECK_EQ(report.added, size_t(2));
  CHECK_EQ(report.skipped_too_large, size_t(1));
  CHECK(report.skipped_not_text >= 3);  // png (by name), binary, latin1
  CHECK(report.passages >= 2);
  auto paths = file_paths(s, report.source_id);
  CHECK_EQ(paths.size(), size_t(2));
  CHECK_EQ(paths[0], std::string("README.md"));
  CHECK_EQ(paths[1], std::string("src/sync.cpp"));

  auto folder = get_source(s, report.source_id);
  CHECK(folder.has_value());
  CHECK_EQ(folder->kind, std::string("folder"));
  CHECK_EQ(folder->title, std::string("forumer"));
  CHECK_EQ(folder->status, std::string("ready"));
  CHECK_EQ(folder->file_count, 2);
  CHECK(folder->bytes > 0);

  // Searchable, with file paths and line numbers.
  auto hits = search(s, p.id, "delivery sync");
  CHECK(!hits.empty());
  bool found_cpp = false;
  for (const auto& h : hits)
    if (h.path == "src/sync.cpp") {
      found_cpp = true;
      CHECK_EQ(h.root_id, report.source_id);
      CHECK_EQ(h.root_title, std::string("forumer"));
      CHECK_EQ(h.line_start, 1);
    }
  CHECK(found_cpp);
  // The path itself is searchable.
  CHECK(!search(s, p.id, "readme").empty());

  // Importing the same folder again refreshes it: change, add, delete.
  write(root / "src/sync.cpp", "// Sync posts over Logos Storage now\n");
  write(root / "docs/plan.md", "# Plan\nMemory layer next.\n");
  fs::remove(root / "README.md");
  auto again = import_folder(s, p.id, (root / "src" / "..").string());
  CHECK_EQ(again.source_id, report.source_id);
  CHECK_EQ(again.added, size_t(1));
  CHECK_EQ(again.updated, size_t(1));
  CHECK_EQ(again.removed, size_t(1));
  CHECK_EQ(list_sources(s, p.id).size(), size_t(1));
  CHECK(search(s, p.id, "readme").empty());
  CHECK(!search(s, p.id, "storage").empty());

  auto same = refresh_folder(s, report.source_id);
  CHECK_EQ(same.unchanged, size_t(2));
  CHECK_EQ(same.added + same.updated + same.removed, size_t(0));

  // Files split by an older LocoBrain (no version on the hash) are re-split.
  s.db().prepare("UPDATE sources SET content_hash = substr(content_hash, 1, 16) WHERE parent_id = ?1").bind(1, report.source_id).run();
  auto resplit = refresh_folder(s, report.source_id);
  CHECK_EQ(resplit.updated, size_t(2));
  CHECK_EQ(refresh_folder(s, report.source_id).unchanged, size_t(2));

  // Unchanged size and time: not read at all. Make a file unreadable: still
  // "unchanged" (it wasn't opened).
  {
    const auto sync = root / "src" / "sync.cpp";
    fs::permissions(sync, fs::perms::none, fs::perm_options::replace);
    auto quick = refresh_folder(s, report.source_id);
    if (::geteuid() != 0) CHECK_EQ(quick.skipped_unreadable, size_t(0));
    CHECK_EQ(quick.unchanged, size_t(2));
    fs::permissions(sync, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace);
    // A change that keeps the size: the time differs, so it is read.
    write(root / "src/sync.cpp", "// Sync posts over Logos Storage OKAY\n");
    fs::last_write_time(root / "src/sync.cpp", fs::last_write_time(root / "src/sync.cpp") + std::chrono::seconds(5));
    auto changed = refresh_folder(s, report.source_id);
    CHECK_EQ(changed.updated, size_t(1));
    CHECK(!search(s, p.id, "okay").empty());
  }

  // Limits.
  ImportLimits tiny;
  tiny.max_files = 1;
  auto limited = refresh_folder(s, report.source_id, tiny);
  CHECK_EQ(limited.skipped_over_limit, size_t(1));
  CHECK_EQ(limited.removed, size_t(1));  // over the limit now: dropped
  CHECK_EQ(get_source(s, report.source_id)->file_count, 1);

  // Cancel before reading: nothing removed, folder marked to refresh.
  std::atomic<bool> stop{true};
  auto cancelled = refresh_folder(s, report.source_id, {}, {}, &stop);
  CHECK(cancelled.cancelled);
  CHECK_EQ(cancelled.removed, size_t(0));
  CHECK_EQ(get_source(s, report.source_id)->status, std::string("error"));
  auto finished = refresh_folder(s, report.source_id);
  CHECK_EQ(get_source(s, report.source_id)->status, std::string("ready"));
  CHECK_EQ(get_source(s, report.source_id)->file_count, 2);
  (void)finished;

  // Folder gone.
  fs::remove_all(root);
  CHECK_THROWS(StoreError, refresh_folder(s, report.source_id));
  CHECK_EQ(get_source(s, report.source_id)->status, std::string("error"));

  // Deleting the folder source removes its files and passages.
  delete_source(s, report.source_id);
  CHECK_EQ(passage_count(s, p.id), int64_t(0));
}

void test_bad_folders() {
  Store s(":memory:");
  auto p = s.create_project("P");
  CHECK_THROWS(StoreError, import_folder(s, p.id, ""));
  CHECK_THROWS(StoreError, import_folder(s, p.id, "relative/path"));
  CHECK_THROWS(StoreError, import_folder(s, p.id, "/no/such/folder/locobrain"));
  CHECK_THROWS(StoreError, import_folder(s, p.id, "/"));
  if (const char* home = std::getenv("HOME")) CHECK_THROWS(StoreError, import_folder(s, p.id, home));
  TempDir dir;
  write(dir.path / "f.txt", "x");
  CHECK_THROWS(StoreError, import_folder(s, p.id, (dir.path / "f.txt").string()));
  CHECK_THROWS(StoreError, import_folder(s, "missing", dir.path.string()));
  // Nothing half-made was left behind.
  CHECK(list_sources(s, p.id).empty());
  // Interrupted imports are recovered.
  write(dir.path / "a.md", "hello");
  auto r = import_folder(s, p.id, dir.path.string());
  s.db().prepare("UPDATE sources SET status = 'importing' WHERE id = ?1").bind(1, r.source_id).run();
  CHECK_EQ(recover_imports(s), 1);
  CHECK_EQ(get_source(s, r.source_id)->status, std::string("error"));
}

}  // namespace

void test_importer() {
  test_names_and_ignore();
  test_import_and_refresh();
  test_bad_folders();
}
