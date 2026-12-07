#pragma once

#include <optional>
#include <string>
#include <vector>

#include "locobrain_core/memory.h"
#include "locobrain_core/prompt.h"
#include "locobrain_core/store.h"

namespace locobrain_core {

// One chat turn, ready to send: what was stored and what goes to the model.
struct Turn {
  Message user;                     // the question (stored, "complete")
  Message assistant;                // the answer placeholder (stored, "streaming", empty; citations set)
  std::vector<ChatMessage> prompt;  // system text + memory + history that fits + the question
  size_t passages = 0;              // memory passages given to the model (2.1)
  size_t facts = 0;                 // remembered facts given to the model (2.3)
};

// How much of the prompt goes to the project's memory (2.1). Small local
// models have short contexts (Ollama's default is 4096 tokens).
constexpr size_t kMemoryBudgetTokens = 1500;

// A turn in two steps (2.2), so the question can be embedded (a call to
// Ollama, possibly slow) between them without holding anything up:
//   begin_turn / begin_retry  store the question and an empty "streaming"
//                             answer (validated like start_turn / retry_turn);
//   prepare_turn              searches memory (with `query` if given), builds
//                             the prompt and saves the citations.
// The turn's prompt is empty until prepare_turn.
Turn begin_turn(Store& store, const std::string& conversation_id, const std::string& text, const std::string& model);
Turn begin_retry(Store& store, const std::string& assistant_message_id, const std::string& model);
void prepare_turn(Store& store, Turn& turn, size_t history_budget_tokens = 3000, const QueryVector* query = nullptr);

// Starts a turn: stores the user's message and an empty "streaming" answer,
// and assembles the prompt from the chat's earlier messages and its project's
// instructions. `model` is recorded on the answer (may be empty).
//
// From 2.1 the project's memory is searched for the question (and, if that
// finds little, for the question before it); the best passages go into the
// system text and are saved on the answer as its citations (JSON):
//   [{"n": 1, "sourceId", "rootId", "title", "kind", "path", "heading",
//     "lineStart", "lineEnd", "label", "text"}, …]
// plus, from 2.3, the remembered facts it was given:
//   {"n": 0, "kind": "fact", "sourceId": fact id, "label", "text"}
//
// Refused (StoreError) while the chat already has an answer streaming, so two
// answers never interleave.
// From 2.2, `query` (the question's embedding, if meaning search is on) adds
// passages close in meaning to the keyword ones.
Turn start_turn(Store& store, const std::string& conversation_id, const std::string& text,
                const std::string& model, size_t history_budget_tokens = 3000, const QueryVector* query = nullptr);

// Retries the last answer of a chat: removes it (whatever its state) and
// stores a fresh "streaming" answer to the same question, with the prompt
// rebuilt from the messages before that question. Only the chat's last
// message can be retried, and only when it is an answer that has ended.
Turn retry_turn(Store& store, const std::string& assistant_message_id, const std::string& model,
                size_t history_budget_tokens = 3000, const QueryVector* query = nullptr);

// The text to embed for a turn's meaning search (2.2): the question, with the
// previous question in front when it says too little on its own ("and
// why?"). For a retry, pass the answer's id instead and get its question.
std::string memory_query(Store& store, const std::string& conversation_id, const std::string& text);
std::optional<std::string> retry_question(Store& store, const std::string& assistant_message_id);

}  // namespace locobrain_core
