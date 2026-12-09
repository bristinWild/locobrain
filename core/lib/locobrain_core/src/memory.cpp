#include "locobrain_core/memory.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

#include "locobrain_core/text.h"

namespace locobrain_core {

namespace {

// ── Splitting helpers ────────────────────────────────────────────────────────

struct Line {
  std::string_view text;
  int number;
};

std::vector<Line> split_lines(std::string_view text) {
  std::vector<Line> lines;
  size_t start = 0;
  int number = 1;
  while (start <= text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(start, end - start);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    lines.push_back({line, number++});
    if (end == text.size()) break;
    start = end + 1;
  }
  return lines;
}

bool blank(std::string_view s) {
  for (char c : s)
    if (c != ' ' && c != '\t') return false;
  return true;
}

// "## Title" → "Title" (ATX headings, levels 1–6); nullopt if not a heading.
std::optional<std::string> markdown_heading(std::string_view line) {
  size_t i = 0;
  while (i < line.size() && i < 3 && line[i] == ' ') ++i;
  size_t level = 0;
  while (i + level < line.size() && line[i + level] == '#') ++level;
  if (level == 0 || level > 6) return std::nullopt;
  const size_t after = i + level;
  if (after < line.size() && line[after] != ' ' && line[after] != '\t') return std::nullopt;
  std::string title = trim(line.substr(std::min(after, line.size())));
  while (!title.empty() && title.back() == '#') title.pop_back();  // closing #s
  title = trim(title);
  if (title.empty()) return std::nullopt;
  return title;
}

int heading_level(std::string_view line) {
  size_t i = 0;
  while (i < line.size() && line[i] == ' ') ++i;
  int level = 0;
  while (i < line.size() && line[i] == '#') ++i, ++level;
  return level;
}

bool is_fence(std::string_view line) {
  const std::string t = trim(line);
  return t.rfind("```", 0) == 0 || t.rfind("~~~", 0) == 0;
}

// ── Search helpers ───────────────────────────────────────────────────────────

const std::set<std::string>& stopwords() {
  static const std::set<std::string> words = {
      "a", "about", "after", "all", "also", "am", "an", "and", "any", "are", "as", "at", "be", "because",
      "been", "before", "being", "both", "but", "by", "can", "could", "did", "do", "does", "doing", "done",
      "for", "from", "get", "got", "had", "has", "have", "having", "he", "her", "here", "him", "his", "how",
      "i", "if", "in", "into", "is", "it", "its", "just", "know", "let", "like", "me", "more", "most", "my",
      "no", "not", "now", "of", "on", "one", "only", "or", "other", "our", "out", "over", "please", "same",
      "she", "should", "so", "some", "such", "tell", "than", "that", "the", "their", "them", "then", "there",
      "these", "they", "this", "those", "through", "to", "too", "us", "use", "used", "using", "very", "was",
      "we", "were", "what", "when", "where", "which", "while", "who", "whom", "why", "will", "with", "would",
      "you", "your", "see", "look", "explain", "describe", "show", "give", "want", "need", "thing", "things", "way",
  };
  return words;
}

constexpr const char* kSourceColumns =
    "s.id, s.project_id, s.parent_id, s.kind, s.title, s.path_or_ref, COALESCE(s.body, ''), s.bytes, s.status, "
    "s.error, s.created_at, s.updated_at, "
    "(SELECT COUNT(*) FROM sources f WHERE f.parent_id = s.id), "
    "(SELECT COUNT(*) FROM chunks c WHERE c.source_id = s.id OR c.source_id IN "
    "   (SELECT f.id FROM sources f WHERE f.parent_id = s.id))";

Source read_source(const Stmt& st) {
  Source s;
  s.id = st.text(0);
  s.project_id = st.text(1);
  s.parent_id = st.optional_text(2);
  s.kind = st.text(3);
  s.title = st.text(4);
  s.path_or_ref = st.text(5);
  s.body = st.text(6);
  s.bytes = st.integer(7);
  s.status = st.text(8);
  s.error = st.optional_text(9);
  s.created_at = st.integer(10);
  s.updated_at = st.integer(11);
  s.file_count = static_cast<int>(st.integer(12));
  s.passage_count = static_cast<int>(st.integer(13));
  return s;
}

std::string clean_title(const std::string& raw) {
  std::string t = collapse_whitespace(raw);
  if (t.empty()) throw StoreError("Note title can't be empty");
  if (utf8_length(t) > kMaxNoteTitle)
    throw StoreError("Note title is too long (max " + std::to_string(kMaxNoteTitle) + " characters)");
  return t;
}

void check_body(const std::string& body) {
  if (body.size() > kMaxNoteBody) throw StoreError("Note is too long (max 256 KB)");
  if (!is_valid_utf8(body)) throw StoreError("Note isn't valid text");
}

}  // namespace

// ── Splitting ────────────────────────────────────────────────────────────────

bool is_markdown_name(std::string_view name) {
  auto ends = [&](std::string_view suffix) {
    if (name.size() < suffix.size()) return false;
    for (size_t i = 0; i < suffix.size(); ++i)
      if (std::tolower(static_cast<unsigned char>(name[name.size() - suffix.size() + i])) != suffix[i]) return false;
    return true;
  };
  return ends(".md") || ends(".markdown") || ends(".mdx");
}

std::vector<Passage> split_text(std::string_view text, bool markdown, size_t target_bytes, size_t max_bytes) {
  if (max_bytes < 64) max_bytes = 64;
  if (target_bytes > max_bytes) target_bytes = max_bytes;
  std::vector<Passage> out;
  std::string current;
  std::string current_heading;  // heading chain where `current` started
  std::string heading;          // the chain at this point: "Title › Section › Sub"
  std::vector<std::pair<int, std::string>> stack;  // open headings (level, title)
  int first = 0, last = 0;
  bool in_fence = false;

  auto flush = [&] {
    if (!trim(current).empty()) out.push_back({std::move(current), current_heading, first, last});
    current.clear();
    first = last = 0;
  };
  auto append = [&](std::string_view piece, int number) {
    if (current.empty()) {
      if (blank(piece)) return;  // passages don't start with blank lines
      first = number;
      current_heading = heading;
    } else {
      current += '\n';
    }
    current += piece;
    if (!blank(piece)) last = number;  // nor end on them (line numbers)
  };

  // YAML front matter ("---" … "---" at the very top of a Markdown file) is
  // metadata for site generators, not text to search: skipped.
  const auto lines = split_lines(text);
  size_t start = 0;
  if (markdown && !lines.empty() && trim(lines[0].text) == "---") {
    bool keys = false;  // YAML has "key: value" lines; a lone rule at the top does not
    for (size_t i = 1; i < lines.size() && i < 200; ++i) {
      const auto t = trim(lines[i].text);
      if (t == "---" || t == "...") { if (keys) start = i + 1; break; }
      if (t.find(':') != std::string::npos) keys = true;
    }
  }
  for (size_t li = start; li < lines.size(); ++li) {
    const Line& line = lines[li];
    if (markdown) {
      if (is_fence(line.text)) in_fence = !in_fence;
      if (!in_fence) {
        if (auto h = markdown_heading(line.text)) {
          // A heading starts a new passage unless the current one is tiny.
          if (current.size() >= 200) flush();
          // Keep the chain of headings above it, so a passage deep in a
          // document still says which document and section it is from.
          const int level = heading_level(line.text);
          while (!stack.empty() && stack.back().first >= level) stack.pop_back();
          stack.push_back({level, utf8_prefix(*h, 80)});
          heading.clear();
          for (const auto& [lvl, title] : stack) heading += (heading.empty() ? "" : " › ") + title;
          if (current.empty()) current_heading = heading;
        }
      }
    }
    // A long line (minified code, a pasted blob) is cut into pieces.
    std::string_view rest = line.text;
    do {
      std::string_view piece = rest;
      if (piece.size() > max_bytes) {
        // utf8_prefix returns a copy: keep only its length, view into `rest`.
        const size_t keep = utf8_prefix(rest, max_bytes).size();
        piece = rest.substr(0, keep > 0 ? keep : max_bytes);  // 0: not UTF-8, cut anyway
      }
      if (!current.empty() && current.size() + 1 + piece.size() > max_bytes) flush();
      append(piece, line.number);
      rest.remove_prefix(piece.size());
      if (!rest.empty()) flush();
    } while (!rest.empty());
    // Past the target, a blank line ends the passage.
    if (current.size() >= target_bytes && blank(line.text)) flush();
  }
  flush();
  // Trim trailing blank lines' effect on the text (line numbers stay).
  for (auto& p : out) {
    while (!p.text.empty() && (p.text.back() == '\n' || p.text.back() == ' ' || p.text.back() == '\t'))
      p.text.pop_back();
  }
  return out;
}

// ── Sources ──────────────────────────────────────────────────────────────────

void replace_passages(Store& store, const std::string& source_id, const std::string& project_id,
                      const std::string& heading_prefix, const std::vector<Passage>& passages) {
  Db& db = store.db();
  db.prepare("DELETE FROM chunks WHERE source_id = ?1").bind(1, source_id).run();
  int64_t position = 0;
  for (const auto& p : passages) {
    std::string heading = heading_prefix;
    if (!p.heading.empty()) heading += heading.empty() ? p.heading : " › " + p.heading;
    auto st = db.prepare(
        "INSERT INTO chunks(source_id, project_id, position, heading, line_start, line_end, text) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)");
    st.bind(1, source_id)
        .bind(2, project_id)
        .bind(3, position++)
        .bind(4, heading)
        .bind(5, static_cast<int64_t>(p.line_start))
        .bind(6, static_cast<int64_t>(p.line_end))
        .bind(7, p.text)
        .run();
  }
}

Source add_note(Store& store, const std::string& project_id, const std::string& title, const std::string& body) {
  const std::string t = clean_title(title);
  check_body(body);
  if (!store.get_project(project_id)) throw StoreError("project not found");
  const int64_t now = store.now();
  const std::string id = new_id();
  Transaction tx(store.db());
  store.db()
      .prepare("INSERT INTO sources(id, project_id, kind, title, body, bytes, created_at, updated_at) "
               "VALUES(?1, ?2, 'note', ?3, ?4, ?5, ?6, ?6)")
      .bind(1, id)
      .bind(2, project_id)
      .bind(3, t)
      .bind(4, body)
      .bind(5, static_cast<int64_t>(body.size()))
      .bind(6, now)
      .run();
  replace_passages(store, id, project_id, t, split_text(body, true));
  tx.commit();
  return *get_source(store, id);
}

void update_note(Store& store, const std::string& id, const std::string& title, const std::string& body) {
  const auto src = get_source(store, id);
  if (!src || src->kind != "note") throw StoreError("note not found");
  const std::string t = clean_title(title);
  check_body(body);
  Transaction tx(store.db());
  store.db()
      .prepare("UPDATE sources SET title = ?2, body = ?3, bytes = ?4, updated_at = ?5 WHERE id = ?1")
      .bind(1, id)
      .bind(2, t)
      .bind(3, body)
      .bind(4, static_cast<int64_t>(body.size()))
      .bind(5, store.now())
      .run();
  replace_passages(store, id, src->project_id, t, split_text(body, true));
  tx.commit();
}

std::vector<Source> list_sources(Store& store, const std::string& project_id) {
  auto st = store.db().prepare(std::string("SELECT ") + kSourceColumns +
                               " FROM sources s WHERE s.project_id = ?1 AND s.parent_id IS NULL "
                               "ORDER BY s.updated_at DESC, s.created_at DESC");
  st.bind(1, project_id);
  std::vector<Source> out;
  while (st.step()) out.push_back(read_source(st));
  return out;
}

std::optional<Source> get_source(Store& store, const std::string& id) {
  auto st = store.db().prepare(std::string("SELECT ") + kSourceColumns + " FROM sources s WHERE s.id = ?1");
  st.bind(1, id);
  if (!st.step()) return std::nullopt;
  return read_source(st);
}

void delete_source(Store& store, const std::string& id) {
  store.db().prepare("DELETE FROM sources WHERE id = ?1").bind(1, id).run();
  if (store.db().changes() == 0) throw StoreError("source not found");
}

std::optional<Source> find_folder(Store& store, const std::string& project_id, const std::string& root) {
  auto st = store.db().prepare(std::string("SELECT ") + kSourceColumns +
                               " FROM sources s WHERE s.project_id = ?1 AND s.kind = 'folder' AND s.path_or_ref = ?2");
  st.bind(1, project_id).bind(2, root);
  if (!st.step()) return std::nullopt;
  return read_source(st);
}

int64_t passage_count(Store& store, const std::string& project_id) {
  auto st = store.db().prepare("SELECT COUNT(*) FROM chunks WHERE project_id = ?1");
  st.bind(1, project_id);
  st.step();
  return st.integer(0);
}

int recover_imports(Store& store) {
  store.db()
      .prepare("UPDATE sources SET status = 'error', error = 'The import was interrupted. Refresh to finish it.' "
               "WHERE status = 'importing'")
      .run();
  return store.db().changes();
}

// ── Search ───────────────────────────────────────────────────────────────────

std::vector<std::string> query_terms(std::string_view question) {
  std::vector<std::string> terms;
  std::set<std::string> seen;
  std::string word;
  auto take = [&] {
    if (word.empty()) return;
    const bool numeric = std::all_of(word.begin(), word.end(), [](char c) { return c >= '0' && c <= '9'; });
    if ((word.size() >= 2 || numeric) && !stopwords().count(word) && seen.insert(word).second && terms.size() < 16)
      terms.push_back(word);
    word.clear();
  };
  for (unsigned char c : question) {
    if (std::isalnum(c) || c >= 0x80) {
      word += static_cast<char>(std::tolower(c));
    } else {
      take();
    }
  }
  take();
  return terms;
}

std::string term_stem(const std::string& term) {
  // A light English stemmer: enough for "documented" to find
  // "documentation" and "tests" to find "tested". ASCII words only.
  const bool ascii = std::all_of(term.begin(), term.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
  if (!ascii || term.size() < 5) return term;
  static const char* const suffixes[] = {"ations", "ation", "ments", "ment", "ings", "ing", "ied", "ies", "ed", "es", "ly", "s"};
  for (const char* suf : suffixes) {
    const std::string_view sv(suf);
    if (term.size() > sv.size() + 3 && std::string_view(term).substr(term.size() - sv.size()) == sv)
      return term.substr(0, term.size() - sv.size());
  }
  return term;
}

std::string fts_query(const std::vector<std::string>& terms) {
  std::string q;
  for (const auto& t : terms) {
    const std::string stem = term_stem(t);
    std::string quoted = "\"";
    for (char c : stem) {
      if (c == '"') quoted += "\"\"";
      else quoted += c;
    }
    quoted += '"';
    if (utf8_length(stem) >= 4) quoted += '*';
    if (!q.empty()) q += " OR ";
    q += quoted;
  }
  return q;
}

namespace {

std::string lowered(std::string_view s) {
  std::string out(s);
  for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// A passage that is a list of words (a dictionary, a word list in code:
// one word a line, or "abandon", "ability", …) contains almost any word a
// question has, yet answers nothing. Most of its tokens are single words, alone
// on their line or quoted one by one.
bool word_list(std::string_view text) {
  size_t tokens = 0, lone = 0, lines = 0, short_lines = 0;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = text.substr(start, end - start);
    size_t in_line = 0;
    size_t i = 0;
    while (i < line.size()) {
      while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == ',')) ++i;
      const size_t b = i;
      while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != ',') ++i;
      if (i == b) continue;
      std::string_view tok = line.substr(b, i - b);
      ++tokens;
      ++in_line;
      // A quoted word ("abandon" or 'abandon'): a list item.
      if (tok.size() >= 3 && (tok.front() == '"' || tok.front() == '\'') && tok.back() == tok.front()) ++lone;
    }
    if (in_line > 0) {
      ++lines;
      if (in_line <= 2) ++short_lines;
    }
    start = end + 1;
  }
  if (tokens < 30) return false;
  const bool quoted = lone * 10 >= tokens * 6;                       // 60% quoted single words
  const bool one_a_line = lines >= 20 && short_lines * 10 >= lines * 8 && tokens <= lines * 2;  // 80% of lines are a word or two
  return quoted || one_a_line;
}

// Words of a path: "docs/releases/v0.3.0.md" → docs, releases, v0, 3, 0, md.
std::vector<std::string> path_words(std::string_view path) {
  std::vector<std::string> out;
  std::string w;
  for (unsigned char c : path) {
    if (std::isalnum(c) || c >= 0x80) w += static_cast<char>(std::tolower(c));
    else if (!w.empty()) { out.push_back(w); w.clear(); }
  }
  if (!w.empty()) out.push_back(w);
  return out;
}

// A version number in a path ("docs/releases/v0.3.0.md" → {0, 3, 0}); empty if none.
std::vector<int> path_version(std::string_view path) {
  std::vector<int> best;
  for (size_t i = 0; i < path.size(); ++i) {
    if (!std::isdigit(static_cast<unsigned char>(path[i]))) continue;
    if (i > 0 && (std::isalnum(static_cast<unsigned char>(path[i - 1])) && path[i - 1] != 'v' && path[i - 1] != 'V')) continue;
    std::vector<int> v;
    size_t j = i;
    while (j < path.size() && v.size() < 4) {
      int n = 0;
      size_t k = j;
      while (k < path.size() && std::isdigit(static_cast<unsigned char>(path[k])) && k - j < 6) n = n * 10 + (path[k++] - '0');
      if (k == j) break;
      v.push_back(n);
      j = k;
      if (j < path.size() && path[j] == '.' && j + 1 < path.size() && std::isdigit(static_cast<unsigned char>(path[j + 1]))) ++j;
      else break;
    }
    if (v.size() >= 2 && v > best) best = v;
    i = j;
  }
  return best;
}

// Files that say what a project is and which version it's at.
bool overview_file(std::string_view path) {
  const auto slash = path.rfind('/');
  const std::string base = lowered(slash == std::string_view::npos ? path : path.substr(slash + 1));
  static const char* const names[] = {"readme.md", "readme", "readme.txt", "metadata.json", "package.json",
                                      "cargo.toml", "pyproject.toml", "go.mod", "changelog.md", "module.json",
                                      "manifest.json", "flake.nix", "agents.md", "claude.md"};
  for (const char* n : names)
    if (base == n) return true;
  return false;
}

}  // namespace

// Words that ask about the same thing in a project's files.
const std::map<std::string, std::vector<std::string>>& related_words() {
  static const std::map<std::string, std::vector<std::string>> m = {
      {"version", {"release"}},     {"versions", {"release"}},  {"latest", {"release"}},
      {"newest", {"release"}},      {"launched", {"release"}},  {"launch", {"release"}},
      {"released", {"version"}},    {"release", {"version"}},   {"releases", {"version"}},
      {"documented", {"docs"}},     {"documentation", {"docs"}}, {"tested", {"test"}},
      {"testing", {"test"}},        {"bug", {"fix"}},           {"bugs", {"fix"}},
      {"install", {"setup"}},       {"setup", {"install"}},     {"configure", {"config"}},
  };
  return m;
}

std::vector<SearchHit> search(Store& store, const std::string& project_id, std::string_view question,
                              size_t limit) {
  const auto terms = query_terms(question);
  // Each question word and its related words (searched together).
  std::vector<std::vector<std::string>> groups;
  std::vector<std::string> all;
  for (const auto& t : terms) {
    std::vector<std::string> g{term_stem(t)};
    auto rel = related_words().find(t);
    if (rel != related_words().end())
      for (const auto& r : rel->second) g.push_back(term_stem(r));
    for (const auto& x : g)
      if (std::find(all.begin(), all.end(), x) == all.end()) all.push_back(x);
    groups.push_back(std::move(g));
  }
  const std::string match = fts_query(all);
  std::vector<SearchHit> out;
  if (match.empty()) return out;
  auto st = store.db().prepare(
      "SELECT c.id, c.source_id, COALESCE(s.parent_id, s.id), COALESCE(p.title, s.title), s.kind, "
      "  CASE WHEN s.kind = 'file' THEN s.path_or_ref ELSE s.title END, "
      "  c.heading, c.line_start, c.line_end, c.text, bm25(chunks_fts, 1.0, 0.6) AS score, c.position "
      "FROM chunks_fts "
      "JOIN chunks c ON c.id = chunks_fts.rowid "
      "JOIN sources s ON s.id = c.source_id "
      "LEFT JOIN sources p ON p.id = s.parent_id "
      "WHERE chunks_fts MATCH ?1 AND c.project_id = ?2 "
      "ORDER BY score LIMIT ?3");
  // More candidates than asked for: they are re-ranked below.
  st.bind(1, match).bind(2, project_id).bind(3, static_cast<int64_t>(std::max<size_t>(limit * 3, 60)));
  while (st.step()) {
    SearchHit h;
    h.passage_id = st.integer(0);
    h.source_id = st.text(1);
    h.root_id = st.text(2);
    h.root_title = st.text(3);
    h.kind = st.text(4);
    h.path = st.text(5);
    h.heading = st.text(6);
    h.line_start = static_cast<int>(st.integer(7));
    h.line_end = static_cast<int>(st.integer(8));
    h.text = st.text(9);
    h.score = st.real(10);
    h.position = static_cast<int>(st.integer(11));
    out.push_back(std::move(h));
  }
  if (out.empty()) return out;

  // Re-rank. FTS5's bm25 rewards a passage that repeats one word; a question
  // is better answered by one that has more of its words, in a file whose
  // name matches, and overview files (README, manifests) know the basics.
  // How telling each word is: a word in most of the project's passages
  // (often the project's own name) says little.
  double total = static_cast<double>(passage_count(store, project_id));
  if (total < 1) total = 1;
  std::vector<double> weight;
  double weight_sum = 0;
  for (const auto& g : groups) {
    auto c = store.db().prepare(
        "SELECT COUNT(*) FROM chunks_fts JOIN chunks c ON c.id = chunks_fts.rowid "
        "WHERE chunks_fts MATCH ?1 AND c.project_id = ?2");
    c.bind(1, fts_query({g[0]})).bind(2, project_id);
    c.step();
    const double df = static_cast<double>(c.integer(0));
    const double w = std::log(1.0 + total / (1.0 + df));
    weight.push_back(w);
    weight_sum += w;
  }
  double best_bm25 = 0;
  for (const auto& h : out) best_bm25 = std::min(best_bm25, h.score);
  std::vector<std::pair<double, size_t>> ranked;
  for (size_t i = 0; i < out.size(); ++i) {
    const SearchHit& h = out[i];
    const std::string text = lowered(h.text) + "\n" + lowered(h.heading);
    const auto words = path_words(h.kind == "file" ? h.path : h.root_title);
    double covered = 0;
    size_t named = 0;
    for (size_t gi = 0; gi < groups.size(); ++gi) {
      bool in_text = false, in_name = false;
      for (const auto& stem : groups[gi]) {
        if (text.find(stem) != std::string::npos) in_text = true;
        for (const auto& w : words)
          if (w.rfind(stem, 0) == 0 || (w.size() >= 4 && stem.rfind(w, 0) == 0)) in_name = true;
      }
      if (in_text) covered += weight[gi];
      if (in_name && weight[gi] > 0.5) ++named;  // the project's own name doesn't count
    }
    double coverage = weight_sum > 0 ? covered / weight_sum : 0;
    if (word_list(h.text)) coverage *= 0.25;  // has the words, answers nothing
    out[i].coverage = coverage;
    const double relevance = best_bm25 < 0 ? h.score / best_bm25 : 0;  // 0..1, 1 = best keyword match
    double score = 2.0 * coverage + 1.0 * relevance + 0.8 * static_cast<double>(std::min<size_t>(named, 2));
    if (h.kind == "file" && overview_file(h.path)) score += 0.4;
    if (h.kind == "note") score += 0.3;  // the user wrote it for this
    ranked.push_back({-score, i});
  }
  // "latest" / "newest" / "current": among versioned files (release notes,
  // changelogs per version), the highest version goes first.
  const bool wants_latest = std::any_of(terms.begin(), terms.end(), [](const std::string& t) {
    return t == "latest" || t == "newest" || t == "current" || t == "recent";
  });
  if (wants_latest) {
    std::vector<int> top;
    for (const auto& h : out)
      if (h.kind == "file") top = std::max(top, path_version(h.path));
    if (!top.empty())
      for (auto& [neg, i] : ranked)
        if (out[i].kind == "file" && path_version(out[i].path) == top) neg -= 0.6;
  }
  std::stable_sort(ranked.begin(), ranked.end());
  std::vector<SearchHit> sorted;
  for (size_t k = 0; k < ranked.size() && sorted.size() < limit; ++k) {
    sorted.push_back(std::move(out[ranked[k].second]));
    sorted.back().score = ranked[k].first;  // lower is better, as before
  }
  return sorted;
}

std::vector<SearchHit> pick_passages(const std::vector<SearchHit>& hits, size_t budget_tokens, size_t max_items,
                                     size_t max_per_source) {
  std::vector<SearchHit> out;
  std::map<std::string, size_t> per_source;
  size_t used = 0;
  for (const auto& h : hits) {
    if (out.size() >= max_items) break;
    if (per_source[h.source_id] >= max_per_source) continue;
    const size_t cost = estimate_tokens(h.text) + estimate_tokens(passage_label(h));
    if (used + cost > budget_tokens) continue;  // a smaller one further down may still fit
    used += cost;
    ++per_source[h.source_id];
    out.push_back(h);
  }
  return out;
}

Match match_strength(const SearchHit& hit) {
  // Keyword coverage is weighted by how telling each word is, so a passage
  // that only shares a word found all over the project ("port" in a network
  // project) covers little of a question whose telling word ("clipboard") is
  // nowhere. Meaning similarity: for nomic-style embeddings, related passages
  // score about 0.55 and up, close ones 0.65 and up.
  if (hit.coverage < 0 && hit.similarity < 0) return Match::partial;  // nothing to judge by
  if (hit.coverage >= 0.6 || hit.similarity >= 0.65) return Match::strong;
  if (hit.coverage >= 0.35 || hit.similarity >= 0.55) return Match::partial;
  return Match::weak;
}

const char* match_name(Match m) {
  switch (m) {
    case Match::strong: return "strong";
    case Match::partial: return "partial";
    default: return "weak";
  }
}

std::string passage_label(const SearchHit& hit) {
  std::string label = hit.path.empty() ? hit.root_title : hit.path;
  if (hit.kind == "file") {
    // "docs/releases/v0.3.0.md › Forumer 0.3.0 › Not supported": the heading
    // starts with the path, then the Markdown sections (2.2).
    if (hit.heading.size() > hit.path.size() && hit.heading.compare(0, hit.path.size(), hit.path) == 0)
      label = hit.heading;
    if (hit.line_start > 0) {
      label += " (line";
      if (hit.line_end > hit.line_start) label += "s " + std::to_string(hit.line_start) + "–" + std::to_string(hit.line_end);
      else label += " " + std::to_string(hit.line_start);
      label += ")";
    }
  } else {
    // A note: its heading already starts with the title.
    if (!hit.heading.empty() && hit.heading != hit.path) label = hit.heading;
  }
  return label;
}

// ── Meaning search (2.2) ─────────────────────────────────────────────────────

namespace {

void normalise(std::vector<float>& v) {
  double sum = 0;
  for (float x : v) sum += static_cast<double>(x) * x;
  const double norm = std::sqrt(sum);
  if (norm > 0)
    for (auto& x : v) x = static_cast<float>(x / norm);
}

constexpr const char* kHitColumns =
    "SELECT c.id, c.source_id, COALESCE(s.parent_id, s.id), COALESCE(p.title, s.title), s.kind, "
    "  CASE WHEN s.kind = 'file' THEN s.path_or_ref ELSE s.title END, "
    "  c.heading, c.line_start, c.line_end, c.text, c.position "
    "FROM chunks c JOIN sources s ON s.id = c.source_id LEFT JOIN sources p ON p.id = s.parent_id ";

SearchHit read_hit(const Stmt& st) {
  SearchHit h;
  h.passage_id = st.integer(0);
  h.source_id = st.text(1);
  h.root_id = st.text(2);
  h.root_title = st.text(3);
  h.kind = st.text(4);
  h.path = st.text(5);
  h.heading = st.text(6);
  h.line_start = static_cast<int>(st.integer(7));
  h.line_end = static_cast<int>(st.integer(8));
  h.text = st.text(9);
  h.position = static_cast<int>(st.integer(10));
  return h;
}

}  // namespace

std::vector<SearchHit> read_passages(Store& store, const std::string& project_id, int64_t passage_id, int around) {
  std::vector<SearchHit> out;
  around = std::clamp(around, 0, 3);
  std::string source_id;
  int position = 0;
  {
    auto st = store.db().prepare("SELECT source_id, position FROM chunks WHERE id = ?1 AND project_id = ?2");
    st.bind(1, passage_id).bind(2, project_id);
    if (!st.step()) return out;
    source_id = st.text(0);
    position = static_cast<int>(st.integer(1));
  }
  auto st = store.db().prepare(std::string(kHitColumns) +
                               "WHERE c.source_id = ?1 AND c.project_id = ?2 AND c.position BETWEEN ?3 AND ?4 "
                               "ORDER BY c.position");
  st.bind(1, source_id).bind(2, project_id).bind(3, static_cast<int64_t>(position - around))
      .bind(4, static_cast<int64_t>(position + around));
  while (st.step()) out.push_back(read_hit(st));
  return out;
}

std::vector<PendingPassage> passages_to_embed(Store& store, const std::string& model, size_t limit) {
  auto st = store.db().prepare(
      "SELECT id, heading, text FROM chunks WHERE embedding IS NULL OR embedding_model IS NOT ?1 "
      "ORDER BY id LIMIT ?2");
  st.bind(1, model).bind(2, static_cast<int64_t>(limit));
  std::vector<PendingPassage> out;
  while (st.step()) out.push_back({st.integer(0), st.text(1), st.text(2)});
  return out;
}

void store_embedding(Store& store, int64_t passage_id, const std::string& model, std::vector<float> values) {
  if (values.empty()) return;
  normalise(values);
  store.db()
      .prepare("UPDATE chunks SET embedding = ?2, embedding_model = ?3 WHERE id = ?1")
      .bind(1, passage_id)
      .bind_blob(2, values.data(), values.size() * sizeof(float))
      .bind(3, model)
      .run();
}

EmbeddingProgress embedding_progress(Store& store, const std::string& model) {
  auto st = store.db().prepare(
      "SELECT COUNT(*), COALESCE(SUM(embedding IS NOT NULL AND embedding_model = ?1), 0) FROM chunks");
  st.bind(1, model);
  st.step();
  return {st.integer(1), st.integer(0)};
}

bool has_embeddings(Store& store, const std::string& project_id, const std::string& model) {
  auto st = store.db().prepare(
      "SELECT EXISTS(SELECT 1 FROM chunks WHERE project_id = ?1 AND embedding_model = ?2 AND embedding IS NOT NULL)");
  st.bind(1, project_id).bind(2, model);
  st.step();
  return st.integer(0) != 0;
}

std::vector<SearchHit> vector_search(Store& store, const std::string& project_id, const QueryVector& query,
                                     size_t limit) {
  std::vector<SearchHit> out;
  if (query.values.empty()) return out;
  std::vector<float> q = query.values;
  normalise(q);
  // Brute force over the project's vectors: a few thousand passages take
  // milliseconds. (An index is for later, if projects grow large.)
  std::vector<std::pair<float, int64_t>> scored;
  {
    auto st = store.db().prepare(
        "SELECT id, embedding FROM chunks WHERE project_id = ?1 AND embedding_model = ?2 AND embedding IS NOT NULL");
    st.bind(1, project_id).bind(2, query.model);
    while (st.step()) {
      const size_t bytes = st.blob_size(1);
      if (bytes != q.size() * sizeof(float)) continue;  // another dimension: skip
      const auto* v = static_cast<const float*>(st.blob(1));
      double dot = 0;
      for (size_t k = 0; k < q.size(); ++k) dot += static_cast<double>(q[k]) * v[k];
      if (dot >= query.floor) scored.push_back({static_cast<float>(dot), st.integer(0)});
    }
  }
  std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  if (scored.size() > limit) scored.resize(limit);
  for (const auto& [sim, id] : scored) {
    auto st = store.db().prepare(std::string(kHitColumns) + "WHERE c.id = ?1");
    st.bind(1, id);
    if (!st.step()) continue;
    SearchHit h = read_hit(st);
    h.score = -sim;
    h.similarity = sim;
    out.push_back(std::move(h));
  }
  return out;
}

std::vector<SearchHit> fuse(const std::vector<SearchHit>& keyword, const std::vector<SearchHit>& meaning,
                            size_t limit) {
  constexpr double k = 60;
  std::map<int64_t, std::pair<double, const SearchHit*>> score;
  std::map<int64_t, std::pair<double, double>> signal;  // best coverage, best similarity
  std::vector<int64_t> order;
  auto add = [&](const std::vector<SearchHit>& list) {
    for (size_t r = 0; r < list.size(); ++r) {
      auto [it, fresh] = score.try_emplace(list[r].passage_id, 0.0, &list[r]);
      if (fresh) order.push_back(list[r].passage_id);
      it->second.first += 1.0 / (k + static_cast<double>(r) + 1.0);
      auto [sit, sfresh] = signal.try_emplace(list[r].passage_id, list[r].coverage, list[r].similarity);
      if (!sfresh) {
        sit->second.first = std::max(sit->second.first, list[r].coverage);
        sit->second.second = std::max(sit->second.second, list[r].similarity);
      }
    }
  };
  add(keyword);
  add(meaning);
  std::stable_sort(order.begin(), order.end(),
                   [&](int64_t a, int64_t b) { return score[a].first > score[b].first; });
  std::vector<SearchHit> out;
  for (int64_t id : order) {
    if (out.size() >= limit) break;
    SearchHit h = *score[id].second;
    h.score = -score[id].first;
    h.coverage = signal[id].first;
    h.similarity = signal[id].second;
    out.push_back(std::move(h));
  }
  return out;
}

bool worth_meaning_search(std::string_view question) {
  // "hi", "thanks", "ok": nothing to look up.
  return query_terms(question).size() >= 2;
}

std::vector<SearchHit> search_hybrid(Store& store, const std::string& project_id, std::string_view question,
                                     const QueryVector* query, size_t limit) {
  auto keyword = search(store, project_id, question, limit);
  if (!query || query->values.empty()) return keyword;
  auto meaning = vector_search(store, project_id, *query, limit);
  if (meaning.empty()) return keyword;
  return fuse(keyword, meaning, limit);
}

}  // namespace locobrain_core
