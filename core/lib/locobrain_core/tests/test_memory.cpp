#include <algorithm>
#include <string>

#include "check.h"
#include "locobrain_core/memory.h"
#include "locobrain_core/migrations.h"
#include "locobrain_core/store.h"
#include "locobrain_core/text.h"
#include "locobrain_core/turns.h"

using namespace locobrain_core;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

void test_split() {
  // Short text: one passage with its line range.
  auto one = split_text("hello\nworld", false);
  CHECK_EQ(one.size(), size_t(1));
  CHECK_EQ(one[0].text, std::string("hello\nworld"));
  CHECK_EQ(one[0].line_start, 1);
  CHECK_EQ(one[0].line_end, 2);

  // Empty and whitespace-only text: no passages.
  CHECK(split_text("", false).empty());
  CHECK(split_text("  \n\n \t\n", false).empty());

  // Long text breaks at blank lines past the target, never over the max.
  std::string code;
  for (int i = 0; i < 200; ++i) {
    code += "int value" + std::to_string(i) + " = " + std::to_string(i) + ";\n";
    if (i % 10 == 9) code += "\n";
  }
  auto parts = split_text(code, false, 300, 600);
  CHECK(parts.size() > 5);
  int prev_end = 0;
  bool ordered = true, within = true;
  for (const auto& p : parts) {
    if (p.line_start <= prev_end) ordered = false;
    if (p.text.size() > 600) within = false;
    prev_end = p.line_end;
  }
  CHECK(ordered);
  CHECK(within);

  // A single huge line is cut into pieces, valid UTF-8 kept.
  std::string blob;
  for (int i = 0; i < 1000; ++i) blob += "é";  // 2 bytes each
  auto cut = split_text(blob, false, 300, 501);
  CHECK(cut.size() >= 4);
  bool valid = true;
  for (const auto& p : cut) valid = valid && is_valid_utf8(p.text) && p.text.size() <= 501;
  CHECK(valid);

  // Markdown: headings start passages and are remembered; fenced "#" lines are not headings.
  std::string md = "# Forumer\nIntro line.\n\n";
  for (int i = 0; i < 30; ++i) md += "Background sentence number " + std::to_string(i) + ".\n";
  md += "\n## Sync\nPosts sync over Logos Delivery.\n```\n# not a heading\n```\n";
  auto sections = split_text(md, true, 1200, 2400);
  CHECK(sections.size() >= 2);
  CHECK_EQ(sections.front().heading, std::string("Forumer"));
  CHECK_EQ(sections.back().heading, std::string("Forumer › Sync"));  // the chain of headings (2.2)
  CHECK(contains(sections.back().text, "# not a heading"));

  // Headings nest by level; a new H2 replaces the previous H2.
  const std::string filler(220, 'x');
  auto chain = split_text("# Doc\n" + filler + "\n## A\n" + filler + "\n### A1\ntext a1 " + filler + "\n## B\ntext b", true, 1, 2400);
  CHECK(chain.size() >= 2);
  CHECK_EQ(chain.back().heading, std::string("Doc › B"));
  bool saw_a1 = false;
  for (const auto& p : chain) saw_a1 = saw_a1 || p.heading == "Doc › A › A1";
  CHECK(saw_a1);

  CHECK(is_markdown_name("README.md"));
  CHECK(is_markdown_name("docs/Guide.MARKDOWN"));
  CHECK(!is_markdown_name("main.cpp"));
}

void test_terms() {
  auto t = query_terms("Why did we drop the private payment feature for Forumer? See PR #58.");
  // Common words are dropped; names and numbers kept, lower-cased.
  CHECK_EQ(t.size(), size_t(7));
  CHECK_EQ(t[0], std::string("drop"));
  CHECK(std::find(t.begin(), t.end(), "forumer") != t.end());
  CHECK(std::find(t.begin(), t.end(), "58") != t.end());
  CHECK(std::find(t.begin(), t.end(), "pr") != t.end());
  CHECK(std::find(t.begin(), t.end(), "the") == t.end());
  CHECK(query_terms("what is it?").empty());
  // Underscores split like FTS5's tokenizer; duplicates dropped.
  auto u = query_terms("data_location data_location");
  CHECK_EQ(u.size(), size_t(2));

  CHECK_EQ(fts_query({}), std::string(""));
  CHECK_EQ(fts_query({"pr", "forumer"}), std::string("\"pr\" OR \"forumer\"*"));
  // Quotes can't break out of the term.
  CHECK_EQ(fts_query({"a\"b"}), std::string("\"a\"\"b\""));
}

struct FakeClock {
  int64_t t = 1'000'000;
  Store::Clock fn() {
    return [this] { return t; };
  }
};

void test_notes_and_search() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  CHECK_EQ(current_schema_version(s.db()), latest_schema_version());
  auto forumer = s.create_project("Forumer");
  auto other = s.create_project("Other");

  CHECK_EQ(passage_count(s, forumer.id), int64_t(0));
  CHECK(search(s, forumer.id, "delivery").empty());

  clock.t += 10;
  auto note = add_note(s, forumer.id, "Design decisions",
                       "# Sync\nForumer syncs posts over Logos Delivery.\n\n# Payments\n"
                       "We dropped private payments: RLN fees were too high for small tips.");
  CHECK_EQ(note.kind, std::string("note"));
  CHECK(note.passage_count >= 1);
  add_note(s, other.id, "Elsewhere", "Logos Delivery is mentioned in another project too.");

  // Search is scoped to the project.
  auto hits = search(s, forumer.id, "Why did we drop payments?");
  CHECK(!hits.empty());
  CHECK_EQ(hits[0].source_id, note.id);
  CHECK_EQ(hits[0].kind, std::string("note"));
  CHECK(contains(hits[0].text, "RLN fees"));
  for (const auto& h : search(s, forumer.id, "delivery")) CHECK_EQ(h.root_id, note.id);
  CHECK_EQ(search(s, other.id, "delivery").size(), size_t(1));
  // Prefix matching: "payment" finds "payments".
  CHECK(!search(s, forumer.id, "payment").empty());
  // Nothing worth searching: no results, no error.
  CHECK(search(s, forumer.id, "what is it?").empty());
  // FTS5 syntax in a question is just text.
  CHECK(search(s, forumer.id, "NEAR( \" OR * delivery").size() >= 1);

  // Listing, editing, validation.
  auto list = list_sources(s, forumer.id);
  CHECK_EQ(list.size(), size_t(1));
  CHECK_EQ(list[0].title, std::string("Design decisions"));
  clock.t += 10;
  update_note(s, note.id, "Decisions", "Forumer moved to Waku-free storage.");
  CHECK(search(s, forumer.id, "payments").empty());          // old passages gone
  CHECK_EQ(search(s, forumer.id, "storage").size(), size_t(1));
  CHECK_EQ(get_source(s, note.id)->title, std::string("Decisions"));
  CHECK_THROWS(StoreError, add_note(s, forumer.id, "  ", "x"));
  CHECK_THROWS(StoreError, add_note(s, forumer.id, std::string(121, 'a'), "x"));
  CHECK_THROWS(StoreError, add_note(s, forumer.id, "Big", std::string(kMaxNoteBody + 1, 'a')));
  CHECK_THROWS(StoreError, add_note(s, forumer.id, "Bad", std::string("\xff\xfe")));
  CHECK_THROWS(StoreError, add_note(s, "missing", "T", "x"));
  CHECK_THROWS(StoreError, update_note(s, "missing", "T", "x"));

  // Deleting a source removes its passages from search (FTS kept in step).
  delete_source(s, note.id);
  CHECK(search(s, forumer.id, "storage").empty());
  CHECK_EQ(passage_count(s, forumer.id), int64_t(0));
  CHECK_THROWS(StoreError, delete_source(s, note.id));

  // Deleting a project removes its memory.
  add_note(s, forumer.id, "Again", "Delivery again");
  s.delete_project(forumer.id);
  {
    auto st = s.db().prepare("SELECT COUNT(*) FROM chunks_fts WHERE chunks_fts MATCH 'again'");
    st.step();
    CHECK_EQ(st.integer(0), int64_t(0));
  }
}

void test_pick_and_label() {
  std::vector<SearchHit> hits;
  for (int i = 0; i < 5; ++i) {
    SearchHit h;
    h.source_id = i < 3 ? "a" : "b" + std::to_string(i);
    h.kind = "file";
    h.path = "src/x.cpp";
    h.line_start = 10 * i + 1;
    h.line_end = 10 * i + 9;
    h.text = std::string(400, 'x');  // ~100 tokens
    hits.push_back(h);
  }
  auto picked = pick_passages(hits, 10000, 6, 2);
  CHECK_EQ(picked.size(), size_t(4));  // at most 2 from "a"
  auto tight = pick_passages(hits, 250, 6, 2);
  CHECK_EQ(tight.size(), size_t(2));  // budget
  CHECK_EQ(passage_label(hits[0]), std::string("src/x.cpp (lines 1–9)"));
  SearchHit note;
  note.kind = "note";
  note.path = "Decisions";
  note.heading = "Decisions › Sync";
  CHECK_EQ(passage_label(note), std::string("Decisions › Sync"));
}

void test_turn_with_memory() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  auto c = s.create_conversation(p.id);

  // No memory: the prompt is as in Phase 1, no citations.
  auto t0 = start_turn(s, c.id, "Hello", "m");
  CHECK_EQ(t0.passages, size_t(0));
  CHECK(t0.assistant.citations.empty());
  CHECK(!contains(t0.prompt[0].content, "project's memory"));
  s.update_message(t0.assistant.id, "Hi", "complete");

  add_note(s, p.id, "Decisions", "We dropped private payments because RLN fees were too high.");
  clock.t += 10;
  auto t1 = start_turn(s, c.id, "Why did we drop private payments?", "m");
  CHECK_EQ(t1.passages, size_t(1));
  CHECK(contains(t1.prompt[0].content, "[1] Decisions"));
  CHECK(contains(t1.prompt[0].content, "RLN fees"));
  CHECK(contains(t1.assistant.citations, "\"n\":1"));
  CHECK(contains(t1.assistant.citations, "\"kind\":\"note\""));
  // Saved with the answer.
  CHECK_EQ(s.get_message(t1.assistant.id)->citations, t1.assistant.citations);
  s.update_message(t1.assistant.id, "Fees [1].", "complete");

  // A follow-up with no searchable words uses the previous question.
  clock.t += 10;
  auto t2 = start_turn(s, c.id, "and why?", "m");
  CHECK_EQ(t2.passages, size_t(1));
  s.update_message(t2.assistant.id, "Because.", "stopped");

  // Retry recomputes memory too.
  clock.t += 10;
  auto r = retry_turn(s, t2.assistant.id, "m");
  CHECK_EQ(r.passages, size_t(1));
  CHECK(!r.assistant.citations.empty());
}

void test_ranking() {
  // Stems: word forms find each other.
  CHECK_EQ(term_stem("documented"), std::string("document"));
  CHECK_EQ(term_stem("documentation"), std::string("document"));
  CHECK_EQ(term_stem("tests"), std::string("test"));
  CHECK_EQ(term_stem("sync"), std::string("sync"));       // short words stay
  CHECK_EQ(term_stem("rln"), std::string("rln"));

  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  // The project's name is everywhere; it shouldn't decide the ranking.
  for (int i = 0; i < 12; ++i)
    add_note(s, p.id, "Code " + std::to_string(i),
             "forumer internals: the latest schema version of forumer table " + std::to_string(i) + " forumer forumer");
  add_note(s, p.id, "Releases", "Forumer 0.3.0 release notes: built for Logos testnet 0.4.");
  add_note(s, p.id, "Docs", "How Forumer uses RLN: documentation of rate limiting, tested on testnet.");

  // Word forms: "documented" and "tested" find "documentation" and "tested".
  auto rln = search(s, p.id, "is RLN documented and tested?");
  CHECK(!rln.empty() && rln[0].path == "Docs");
  // Related words: "launched" also searches "release".
  auto launch = search(s, p.id, "was forumer launched for testnet 0.4?");
  CHECK(!launch.empty() && launch[0].path == "Releases");
}

void test_file_ranking() {
  // Files: a matching file name, overview files and the latest version win.
  Store s(":memory:");
  auto p = s.create_project("P");
  auto add_file = [&](const std::string& path, const std::string& text) {
    const std::string id = new_id();
    s.db().prepare("INSERT INTO sources(id, project_id, kind, title, path_or_ref, created_at, updated_at) "
                   "VALUES(?1, ?2, 'file', ?3, ?3, 0, 0)")
        .bind(1, id).bind(2, p.id).bind(3, path).run();
    replace_passages(s, id, p.id, path, split_text(text, is_markdown_name(path)));
  };
  add_file("docs/skills.md", "Read the version from metadata json. The json version field. json json version.");
  add_file("metadata.json", "{\"name\": \"forumer\", \"version\": \"0.3.0\"}");
  add_file("docs/releases/v0.2.7.md", "# Forumer 0.2.7\nRelease notes for this version.");
  add_file("docs/releases/v0.3.0.md", "# Forumer 0.3.0\nRelease notes for this version.");
  add_file("docs/releases/v0.1.0-draft.txt", "unrelated text");  // older: not first
  auto meta = search(s, p.id, "what is the version in metadata.json");
  CHECK(!meta.empty() && meta[0].path == "metadata.json");
  auto latest = search(s, p.id, "what is the latest version?");
  CHECK(!latest.empty() && latest[0].path == "docs/releases/v0.3.0.md");
}

}  // namespace

void test_front_matter() {
  // YAML front matter at the top of a Markdown file is not searchable text.
  auto parts = split_text("---\ntitle: Release notes\ntags: [mesh, relay]\n---\n# Relay\nThe relay listens on port 7400.\n", true);
  CHECK_EQ(parts.size(), size_t(1));
  CHECK(!contains(parts[0].text, "tags:"));
  CHECK(contains(parts[0].text, "port 7400"));
  CHECK_EQ(parts[0].line_start, 5);  // line numbers still point into the file
  // A rule at the top with no "key: value" lines is kept.
  auto rule = split_text("---\nJust text\n---\nmore", true);
  CHECK(contains(rule[0].text, "Just text"));
  // Not Markdown: untouched.
  auto plain = split_text("---\na: b\n---\nx", false);
  CHECK(contains(plain[0].text, "a: b"));
}

void test_match_and_read() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Mesh");
  auto other = s.create_project("Other");
  // Many passages about ports, none about the clipboard.
  std::string body;
  for (int i = 0; i < 12; ++i)
    body += "# Service " + std::to_string(i) + "\nService " + std::to_string(i) + " listens on port " +
            std::to_string(7000 + i) + " of the mesh.\n\n";
  body += "# Payments\nThe gifter is a one-time entry in the ledger, never charged twice.\n";
  auto note = add_note(s, p.id, "Ports", body);
  add_note(s, other.id, "Secret", "The clipboard sync uses port 9999.");

  // A question whose telling word is nowhere: every hit is weak.
  auto miss = search(s, p.id, "what port does the clipboard use");
  CHECK(!miss.empty());
  for (const auto& h : miss) {
    CHECK(h.coverage >= 0 && h.coverage < 0.35);
    CHECK(match_strength(h) == Match::weak);
  }
  // A question it answers: the best hit is strong.
  auto hit = search(s, p.id, "which port does service 7 listen on");
  CHECK(!hit.empty());
  CHECK(match_strength(hit[0]) == Match::strong);
  auto gift = search(s, p.id, "is the gifter charged twice");
  CHECK(!gift.empty());
  CHECK(match_strength(gift[0]) == Match::strong);

  // Hits know their place in the note; read_passages returns it with neighbours.
  const auto& g = gift[0];
  auto around = read_passages(s, p.id, g.passage_id, 1);
  CHECK(!around.empty());
  CHECK(std::any_of(around.begin(), around.end(), [&](const SearchHit& h) { return h.passage_id == g.passage_id; }));
  for (size_t i = 1; i < around.size(); ++i) CHECK(around[i].position > around[i - 1].position);
  CHECK(around.size() <= 3);
  auto alone = read_passages(s, p.id, g.passage_id, 0);
  CHECK_EQ(alone.size(), size_t(1));
  CHECK(contains(alone[0].text, "gifter"));
  // Scoped to the project: another project's passage is not readable.
  auto secret = search(s, other.id, "clipboard");
  CHECK(!secret.empty());
  CHECK(read_passages(s, p.id, secret[0].passage_id, 1).empty());
  CHECK(read_passages(s, p.id, 999999, 1).empty());
  (void)note;

  // Meaning hits and unknown hits.
  SearchHit close;
  close.similarity = 0.7;
  CHECK(match_strength(close) == Match::strong);
  SearchHit near;
  near.similarity = 0.5;
  CHECK(match_strength(near) == Match::weak);
  SearchHit unknown;
  CHECK(match_strength(unknown) == Match::partial);
}

void test_word_lists() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  // A word list in code: quoted words, a few to a line.
  std::string code = "const WORDS = [\n";
  const char* words[] = {"abandon", "ability", "able", "about", "above", "absent", "absorb", "abstract", "absurd",
                         "abuse", "access", "accident", "account", "accuse", "achieve", "acid", "acoustic", "acquire",
                         "across", "act", "action", "actor", "actress", "actual", "adapt", "add", "addict", "address",
                         "adjust", "admit", "chicken", "recipe", "rice", "spice", "zebra", "zone", "zoo"};
  for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); ++i) code += std::string("  \"") + words[i] + "\",\n";
  code += "];\n";
  add_note(s, p.id, "wordlist.js", code);
  // One word a line.
  std::string plain;
  for (const char* w : words) plain += std::string(w) + "\n";
  add_note(s, p.id, "words.txt", plain);

  // Only the word lists have the words: every hit is weak.
  auto miss = search(s, p.id, "biriyani recipe with chicken and rice");
  CHECK(!miss.empty());
  for (const auto& h : miss) CHECK(match_strength(h) == Match::weak);

  // With a real recipe in the project, it comes first and is strong.
  add_note(s, p.id, "Shared recipes", "# Chicken biriyani\nSoak the rice, brown the chicken with the spices, then layer and cook on low heat.");
  auto hit = search(s, p.id, "biriyani recipe with chicken and rice");
  CHECK(!hit.empty());
  CHECK(contains(hit[0].text, "biriyani"));
  CHECK(match_strength(hit[0]) == Match::strong);

  // Prose is not a word list.
  std::string prose;
  for (int i = 0; i < 12; ++i) prose += "The relay forwards packets between peers that cannot reach each other directly.\n";
  auto prose_hits = search(s, p.id, "relay forwards packets");
  (void)prose_hits;
  add_note(s, p.id, "Relay", prose);
  auto relay = search(s, p.id, "relay forwards packets");
  CHECK(!relay.empty());
  CHECK(match_strength(relay[0]) == Match::strong);
}

void test_memory() {
  test_ranking();
  test_file_ranking();
  test_split();
  test_terms();
  test_notes_and_search();
  test_pick_and_label();
  test_turn_with_memory();
  test_front_matter();
  test_match_and_read();
  test_word_lists();
}
