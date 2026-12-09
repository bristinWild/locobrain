#pragma once

// Remembered facts (2.3): what LocoBrain learns from chats, or what the user
// tells it to remember, per project.
//
// After an answer, a local model proposes up to 3 facts from the exchange,
// each marked as something the USER said or something the answer took from
// its SOURCES. Guards keep a wrong answer from becoming a "fact": a SOURCES
// fact needs a cited passage to back it, a USER fact must be in the user's
// own words, and both are checked word by word against those texts.
//
// Statuses: candidate (waits for review), active (used in chats), rejected
// (kept so the same fact isn't proposed again). Learning mode per project:
// off, review (all facts wait), auto (the user's own facts are active at
// once; facts from answers still wait).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "locobrain_core/memory.h"
#include "locobrain_core/prompt.h"
#include "locobrain_core/store.h"

namespace locobrain_core {

struct Fact {
  std::string id;
  std::string project_id;
  std::string text;
  std::string status;                         // candidate | active | rejected
  std::string origin;                         // user | answer | manual
  std::optional<std::string> conversation_id;
  std::optional<std::string> message_id;      // the answer it was learned from
  std::optional<std::string> author;          // 3.1: the agent connection that proposed it
  int64_t created_at = 0;
  int64_t updated_at = 0;
};

constexpr size_t kMaxFact = 500;  // bytes

// Adds a fact. Returns nullopt (adds nothing) if the project already has the
// same fact in any status. Throws StoreError for an empty or too long text.
std::optional<Fact> add_fact(Store& store, const std::string& project_id, const std::string& text,
                             const std::string& status, const std::string& origin,
                             const std::optional<std::string>& conversation_id = std::nullopt,
                             const std::optional<std::string>& message_id = std::nullopt,
                             const std::optional<std::string>& author = std::nullopt);
std::optional<Fact> get_fact(Store& store, const std::string& id);
// Candidates and active facts, candidates first, newest first (rejected
// ones are kept but not listed).
std::vector<Fact> list_facts(Store& store, const std::string& project_id);
void update_fact(Store& store, const std::string& id, const std::string& text);
void set_fact_status(Store& store, const std::string& id, const std::string& status);
void delete_fact(Store& store, const std::string& id);

struct FactCounts {
  int active = 0;
  int candidates = 0;
};
FactCounts fact_counts(Store& store, const std::string& project_id);

// Embeddings, as for passages (2.2).
struct PendingFact {
  std::string id;
  std::string text;
};
std::vector<PendingFact> facts_to_embed(Store& store, const std::string& model, size_t limit);
void store_fact_embedding(Store& store, const std::string& id, const std::string& model, std::vector<float> values);

// The active facts that bear on `question` (shared words, or close in
// meaning with `query`), best first, within a small budget.
std::vector<Fact> pick_facts(Store& store, const std::string& project_id, std::string_view question,
                             const QueryVector* query, size_t budget_tokens = 400, size_t max_items = 8);

// ── Learning ─────────────────────────────────────────────────────────────────

struct LearnedFact {
  std::string origin;  // user | answer
  std::string text;
};

// What a local model is asked after an exchange.
std::vector<ChatMessage> learning_prompt(const std::string& project_name, const std::vector<std::string>& known_facts,
                                         const std::string& user_text, const std::string& answer_text,
                                         const std::vector<std::string>& source_texts);

// Its reply, line by line: "USER: …" / "SOURCES: …" (bullets and quotes
// tolerated), "NONE" for nothing. At most 3; too short or too long lines,
// questions and duplicates are dropped.
std::vector<LearnedFact> parse_learned(std::string_view reply);

// The share of `text`'s searchable words that appear in `reference` (0..1).
double term_coverage(std::string_view text, std::string_view reference);

// Keeps the facts the exchange backs: USER facts mostly in the user's words,
// answer facts mostly in the cited passages' words (none without citations).
std::vector<LearnedFact> vet_learned(const std::vector<LearnedFact>& facts, const std::string& user_text,
                                     const std::vector<std::string>& source_texts);

}  // namespace locobrain_core
