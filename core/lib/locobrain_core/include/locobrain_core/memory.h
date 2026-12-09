#pragma once

// Project memory (Phase 2, 2.1): sources and passages.
//
// A *source* is something the user added to a project: a note, or an imported
// folder whose files are child sources. Each note and file is split into
// *passages* (table `chunks`, README §6) indexed by SQLite FTS5 for keyword
// search. Everything is scoped by project: no query reads across projects.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "locobrain_core/store.h"

namespace locobrain_core {

struct Source {
  std::string id;
  std::string project_id;
  std::optional<std::string> parent_id;  // a file's folder
  std::string kind;                      // note | folder | file
  std::string title;                     // note title, folder name, file name
  std::string path_or_ref;               // folder: absolute root; file: path inside it
  std::string body;                      // notes only
  int64_t bytes = 0;                     // text size (folder: all its files)
  std::string status;                    // ready | importing | error
  std::optional<std::string> error;
  int64_t created_at = 0;
  int64_t updated_at = 0;
  // Filled by list_sources / get_source:
  int file_count = 0;                    // folder: files imported
  int passage_count = 0;                 // passages of the source (folder: of all its files)
};

// One piece of a note or file, as split_text makes it.
struct Passage {
  std::string text;
  std::string heading;                   // Markdown section it sits in ("" for code)
  int line_start = 0;                    // 1-based, inclusive
  int line_end = 0;
};

struct SearchHit {
  int64_t passage_id = 0;
  std::string source_id;                 // the note or file
  std::string root_id;                   // the note, or the folder the file is in
  std::string root_title;                // note title / folder name
  std::string kind;                      // note | file
  std::string path;                      // note title / file path inside its folder
  std::string heading;
  int line_start = 0;
  int line_end = 0;
  std::string text;
  double score = 0;                      // lower is better (FTS5 bm25)
  int position = 0;                      // order of the passage in its note or file
  double coverage = -1;                  // share of the question's words it has, weighted by how
                                         // telling each word is (0..1); -1: not a keyword hit
  double similarity = -1;                // cosine similarity to the question (meaning search); -1: none
};

// How well a hit answers its question, from its coverage and similarity:
// strong (most of the question's telling words, or close in meaning),
// partial, or weak (a passage that only shares a common word). Weak hits are
// not answers and are left out of what agents get (recall).
enum class Match { strong, partial, weak };
Match match_strength(const SearchHit& hit);
const char* match_name(Match m);

// ── Limits ───────────────────────────────────────────────────────────────────
constexpr size_t kMaxNoteTitle = 120;           // characters
constexpr size_t kMaxNoteBody = 256 * 1024;     // bytes

// ── Splitting ────────────────────────────────────────────────────────────────
// Splits text into passages of about `target_bytes` (never more than
// `max_bytes`), preferring blank lines and, for Markdown, headings as
// boundaries. Line numbers are kept so a citation can point into the file.
std::vector<Passage> split_text(std::string_view text, bool markdown, size_t target_bytes = 1200,
                                size_t max_bytes = 2400);

// True for file names treated as Markdown (headings become boundaries).
bool is_markdown_name(std::string_view name);

// ── Sources ──────────────────────────────────────────────────────────────────
Source add_note(Store& store, const std::string& project_id, const std::string& title, const std::string& body);
void update_note(Store& store, const std::string& id, const std::string& title, const std::string& body);

// Top-level sources of a project (notes and folders), newest change first.
std::vector<Source> list_sources(Store& store, const std::string& project_id);
std::optional<Source> get_source(Store& store, const std::string& id);
// Deletes a source with everything from it (a folder: its files and passages).
void delete_source(Store& store, const std::string& id);

// A folder already imported into the project from `root` (absolute path).
std::optional<Source> find_folder(Store& store, const std::string& project_id, const std::string& root);

// Number of passages in a project (0 = nothing to search).
int64_t passage_count(Store& store, const std::string& project_id);

// After a crash, imports left "importing" become "error". Returns how many.
int recover_imports(Store& store);

// Replaces a note's or file's passages (in the caller's transaction, if any).
void replace_passages(Store& store, const std::string& source_id, const std::string& project_id,
                      const std::string& heading_prefix, const std::vector<Passage>& passages);

// ── Search ───────────────────────────────────────────────────────────────────
// The words of `question` worth searching for: lower-cased, common words
// dropped, at most 16. Splits like FTS5's tokenizer (letters and digits).
std::vector<std::string> query_terms(std::string_view question);

// The stem a term is searched by: "documented" → "document", "tests" →
// "test" (a light suffix strip for ASCII words of 5+ letters).
std::string term_stem(const std::string& term);

// An FTS5 MATCH expression for `terms` ("" if none): each term's stem quoted,
// stems of 4+ characters also match as prefixes, joined with OR.
std::string fts_query(const std::vector<std::string>& terms);

// The project's passages that best match `question`, best first: FTS5
// candidates re-ranked by how many of the question's words they contain,
// whether the file's name matches, and overview files (README, manifests).
std::vector<SearchHit> search(Store& store, const std::string& project_id, std::string_view question,
                              size_t limit = 40);

// A passage of the project by id, with up to `around` passages before and
// after it from the same note or file, in order. Empty if the id is not a
// passage of this project.
std::vector<SearchHit> read_passages(Store& store, const std::string& project_id, int64_t passage_id, int around = 0);

// Picks what goes into a prompt: best first, at most `max_per_source` from
// one note or file, at most `max_items`, within `budget_tokens`.
std::vector<SearchHit> pick_passages(const std::vector<SearchHit>& hits, size_t budget_tokens = 1500,
                                     size_t max_items = 6, size_t max_per_source = 2);

// ── Meaning search (2.2) ─────────────────────────────────────────────────────
// Passages also get an embedding (a vector from a local embedding model, see
// ollama.h), stored normalised as float32 in chunks.embedding with the model
// that made it. A question's vector finds passages close in meaning, which
// are fused with the keyword results.

struct QueryVector {
  std::string model;           // must match chunks.embedding_model
  std::vector<float> values;   // the question's embedding
  float floor = 0.45f;         // minimum cosine similarity to count
};

struct PendingPassage {
  int64_t id = 0;
  std::string heading;
  std::string text;
};

// Passages (any project) with no embedding from `model` yet, oldest first.
std::vector<PendingPassage> passages_to_embed(Store& store, const std::string& model, size_t limit);

// Stores a passage's embedding (normalised here). Ignored if the passage was
// deleted meanwhile.
void store_embedding(Store& store, int64_t passage_id, const std::string& model, std::vector<float> values);

struct EmbeddingProgress {
  int64_t done = 0;   // passages embedded with the model
  int64_t total = 0;  // all passages
};
EmbeddingProgress embedding_progress(Store& store, const std::string& model);

// Whether a project has passages embedded with `model`.
bool has_embeddings(Store& store, const std::string& project_id, const std::string& model);

// The project's passages closest in meaning to the question, best first,
// above the vector's floor. `score` is minus the similarity.
std::vector<SearchHit> vector_search(Store& store, const std::string& project_id, const QueryVector& query,
                                     size_t limit = 40);

// Reciprocal rank fusion of the keyword and meaning results (k = 60): a
// passage ranked high in either, or found by both, comes first.
std::vector<SearchHit> fuse(const std::vector<SearchHit>& keyword, const std::vector<SearchHit>& meaning,
                            size_t limit = 40);

// Keyword search, plus meaning search when `query` is given; best first.
std::vector<SearchHit> search_hybrid(Store& store, const std::string& project_id, std::string_view question,
                                     const QueryVector* query, size_t limit = 40);

// Whether a question is worth a meaning search (not "hi" or "thanks").
bool worth_meaning_search(std::string_view question);

// "src/gateway.cpp (lines 12–40)", "Meeting notes › Decisions": how a
// passage is named in the prompt and in the answer's sources.
std::string passage_label(const SearchHit& hit);

}  // namespace locobrain_core
