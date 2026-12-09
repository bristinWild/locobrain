// Remembered facts (2.3): storage, relevance, prompts and citations, and the
// learning step's prompt, parsing and guards; Ollama's chat call.
#include <string>

#include "check.h"
#include "fake_server.h"
#include "locobrain_core/facts.h"
#include "locobrain_core/ollama.h"
#include "locobrain_core/store.h"
#include "locobrain_core/turns.h"

using namespace locobrain_core;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

struct FakeClock {
  int64_t t = 1'000'000;
  Store::Clock fn() {
    return [this] { return t; };
  }
};

void test_store_facts() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  auto other = s.create_project("Other");
  CHECK_EQ(s.get_project(p.id)->learning, std::string("review"));
  s.set_project_learning(p.id, "auto");
  CHECK_EQ(s.get_project(p.id)->learning, std::string("auto"));
  CHECK_THROWS(StoreError, s.set_project_learning(p.id, "sometimes"));

  auto f1 = add_fact(s, p.id, "Forumer 0.3.0 targets Logos Testnet v0.4.", "candidate", "answer");
  CHECK(f1.has_value());
  clock.t += 10;
  auto f2 = add_fact(s, p.id, "The team decided to drop private payments.", "active", "user");
  CHECK(f2.has_value());
  // The same fact again (any case, punctuation): not added.
  CHECK(!add_fact(s, p.id, "forumer 0.3.0 targets logos testnet v0.4", "active", "user"));
  // Another project may know the same thing.
  CHECK(add_fact(s, other.id, "Forumer 0.3.0 targets Logos Testnet v0.4.", "active", "manual"));
  CHECK_THROWS(StoreError, add_fact(s, p.id, "  ", "active", "manual"));
  CHECK_THROWS(StoreError, add_fact(s, p.id, std::string(501, 'a'), "active", "manual"));
  CHECK_THROWS(StoreError, add_fact(s, p.id, "Valid text here", "maybe", "manual"));

  auto list = list_facts(s, p.id);
  CHECK_EQ(list.size(), size_t(2));
  CHECK_EQ(list[0].status, std::string("candidate"));  // to review first
  auto counts = fact_counts(s, p.id);
  CHECK(counts.active == 1 && counts.candidates == 1);

  set_fact_status(s, f1->id, "rejected");
  CHECK_EQ(list_facts(s, p.id).size(), size_t(1));      // rejected ones aren't listed
  CHECK(!add_fact(s, p.id, "Forumer 0.3.0 targets Logos Testnet v0.4", "candidate", "answer"));  // nor proposed again
  update_fact(s, f2->id, "The team dropped private payments: fees were too high.");
  CHECK(contains(get_fact(s, f2->id)->text, "fees"));
  delete_fact(s, f2->id);
  CHECK(!get_fact(s, f2->id));
  CHECK_THROWS(StoreError, delete_fact(s, f2->id));
  s.delete_project(p.id);
  CHECK(list_facts(s, p.id).empty());
}

void test_relevance_and_prompt() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  add_fact(s, p.id, "Forumer drops private payments because RLN fees are too high.", "active", "user");
  add_fact(s, p.id, "Forumer stores images in Logos Storage.", "active", "user");
  add_fact(s, p.id, "Forumer has a candidate fact about payments.", "candidate", "answer");

  auto picked = pick_facts(s, p.id, "why no payments?", nullptr);
  CHECK_EQ(picked.size(), size_t(1));                  // active and sharing a word ("payment")
  CHECK(contains(picked[0].text, "RLN"));
  CHECK(pick_facts(s, p.id, "tell me about forumer", nullptr).empty());  // the project's name alone doesn't count

  // Meaning: a fact with no shared words, close in meaning.
  const std::string model = "nomic-embed-text:latest";
  for (const auto& pf : facts_to_embed(s, model, 10))
    store_fact_embedding(s, pf.id, model, contains(pf.text, "images") ? std::vector<float>{1, 0} : std::vector<float>{0, 1});
  QueryVector q{model, {1, 0}, 0.45f};
  auto by_meaning = pick_facts(s, p.id, "where do pictures go", &q);
  CHECK_EQ(by_meaning.size(), size_t(1));
  CHECK(contains(by_meaning[0].text, "images"));
  // Editing a fact clears its vector.
  update_fact(s, by_meaning[0].id, "Forumer stores pictures in Logos Storage.");
  CHECK_EQ(facts_to_embed(s, model, 10).size(), size_t(1));

  // A turn: facts in the system text, and in the citations.
  auto c = s.create_conversation(p.id);
  auto t = start_turn(s, c.id, "Why did we drop payments?", "m");
  CHECK_EQ(t.facts, size_t(1));
  CHECK(contains(t.prompt[0].content, "Remembered about this project"));
  CHECK(contains(t.prompt[0].content, "RLN fees"));
  CHECK(contains(t.assistant.citations, "\"kind\":\"fact\""));
  CHECK_EQ(s.get_message(t.assistant.id)->citations, t.assistant.citations);
}

void test_learning() {
  auto msgs = learning_prompt("Forumer", {"Forumer uses Logos Delivery."}, "We picked SQLite for storage.",
                              "Noted [1].", {"README: storage is SQLite"});
  CHECK_EQ(msgs.size(), size_t(2));
  CHECK(contains(msgs[0].content, "\"Forumer\""));
  CHECK(contains(msgs[1].content, "Known facts:\n- Forumer uses Logos Delivery."));
  CHECK(contains(msgs[1].content, "[1] README: storage is SQLite"));
  auto no_sources = learning_prompt("P", {}, "u", "a", {});
  CHECK(contains(no_sources[1].content, "had no sources"));

  auto parsed = parse_learned(
      "Here are the facts:\n"
      "1. USER: The team picked SQLite for local storage.\n"
      "- SOURCES: Forumer 0.3.0 targets Logos Testnet v0.4 [1].\n"
      "* **USER:** \"Posts are signed with a persona key.\"\n"
      "USER: Is this a question?\n"
      "USER: short\n"
      "USER: The team picked SQLite for local storage.\n");
  CHECK_EQ(parsed.size(), size_t(3));
  CHECK(parsed[0].origin == "user" && parsed[0].text == "The team picked SQLite for local storage.");
  CHECK(parsed[1].origin == "answer" && parsed[1].text == "Forumer 0.3.0 targets Logos Testnet v0.4.");
  CHECK_EQ(parsed[2].text, std::string("Posts are signed with a persona key."));
  CHECK(parse_learned("NONE").empty());
  CHECK(parse_learned("Nothing worth remembering here.").empty());

  // qwen2.5:3b in Basecamp (2026-12-07): the question copied as the USER line,
  // and SOURCES as a heading over labelled bullets.
  auto qwen = parse_learned(
      "USER: we picked SQLite for local storage, why?\n\n"
      "SOURCES:\n"
      "- **Local Storage**: SQLite allows storing data locally on each user's device.\n"
      "- **Thread Safety**: All methods in `post_store.h` are thread-safe, allowing concurrent access.\n"
      "- **Ease of Use**: SQLite's SQL interface is well-documented.");
  CHECK_EQ(qwen.size(), size_t(3));
  CHECK(qwen[0].origin == "user" && qwen[0].text == "We picked SQLite for local storage.");
  CHECK(qwen[1].origin == "answer" && qwen[1].text == "SQLite allows storing data locally on each user's device.");
  CHECK(qwen[2].origin == "answer" && qwen[2].text.rfind("All methods in `post_store.h` are thread-safe", 0) == 0);
  auto qwen_kept = vet_learned(qwen, "we picked SQLite for local storage, why?\"",
                               {"post_store.h\n// Backed by SQLite (one file). Every method is thread-safe."});
  CHECK(!qwen_kept.empty() && qwen_kept[0].text == "We picked SQLite for local storage.");
  // Only a short question tail is cut; real questions and USER headings without
  // a section stay out.
  CHECK(parse_learned("USER: How does sync work in Forumer?").empty());
  CHECK(parse_learned("USER: we moved releases to main, is that right?")[0].text == "We moved releases to main.");
  CHECK(parse_learned("USER: we use Nix, but why does the build take so long on CI?").empty());
  CHECK(parse_learned("Some commentary line without a tag.\n- a bullet without a section either").empty());
  auto numbered = parse_learned("USER:\n1. The release branch is main\n2) Builds run on Nix");
  CHECK(numbered.size() == 2 && numbered[0].text == "The release branch is main." && numbered[1].origin == "user");
  CHECK(contains(learning_prompt("P", {}, "u", "a", {})[0].content, "not as their question"));

  CHECK(term_coverage("SQLite stores posts", "we use sqlite to store our posts") > 0.99);
  CHECK(term_coverage("Redis caches tokens", "we use sqlite") < 0.01);

  // Guards: a user fact must be in the user's words; an answer fact needs a
  // source that backs it; without sources, answer facts are dropped.
  std::vector<LearnedFact> facts = {
      {"user", "The team picked SQLite for local storage."},
      {"user", "Forumer runs on Ethereum mainnet."},                  // not what the user said
      {"answer", "Forumer 0.3.0 targets Logos Testnet v0.4."},
      {"answer", "Forumer 0.2.7 is the latest version."},             // not in the sources
  };
  auto vetted = vet_learned(facts, "We picked SQLite for our local storage, the team agreed.",
                            {"# Forumer 0.3.0\nForumer 0.3.0 targets Logos Testnet v0.4."});
  CHECK_EQ(vetted.size(), size_t(2));
  CHECK(vetted[0].text == "The team picked SQLite for local storage.");
  CHECK(vetted[1].text == "Forumer 0.3.0 targets Logos Testnet v0.4.");
  CHECK_EQ(vet_learned({{"answer", "Forumer 0.3.0 targets Logos Testnet v0.4."}}, "hi", {}).size(), size_t(0));
}

void test_ollama_chat() {
  auto c = parse_chat_content(
      R"({"model":"qwen2.5:3b","message":{"role":"assistant","content":"USER: café 😀 \"q\"\nNONE"},"done":true})");
  CHECK(c.has_value());
  CHECK_EQ(*c, std::string("USER: caf\xC3\xA9 \xF0\x9F\x98\x80 \"q\"\nNONE"));
  CHECK(!parse_chat_content(R"({"error":"x"})"));

  CHECK_EQ(*pick_chat_model({"nomic-embed-text:latest", "qwen2.5:3b"}, "ollama/qwen2.5:3b"), std::string("qwen2.5:3b"));
  CHECK_EQ(*pick_chat_model({"nomic-embed-text:latest", "llama3.2:latest"}, "ollama/qwen2.5:3b"), std::string("llama3.2:latest"));
  CHECK_EQ(*pick_chat_model({"qwen2.5:3b"}, "qwen2.5:3b:latest"), std::string("qwen2.5:3b"));
  CHECK(!pick_chat_model({"nomic-embed-text:latest", "mxbai-embed-large"}, ""));

  lbtest::FakeServer srv([](const std::string& req) {
    if (req.find("/api/chat") == std::string::npos) return lbtest::http("{}", false, 404);
    return lbtest::http(R"({"message":{"role":"assistant","content":"USER: A fact worth keeping here."},"done":true})", true);
  });
  std::string err;
  auto reply = Ollama(srv.address()).chat("qwen2.5:3b", {{"system", "s"}, {"user", "line \"1\""}}, &err, 3000);
  CHECK(reply && *reply == "USER: A fact worth keeping here.");
  CHECK(contains(srv.last_request, "\"stream\":false"));
  CHECK(contains(srv.last_request, "\"content\":\"line \\\"1\\\"\""));
}

}  // namespace

void test_facts() {
  test_store_facts();
  test_relevance_and_prompt();
  test_learning();
  test_ollama_chat();
}
