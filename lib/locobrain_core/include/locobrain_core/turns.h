#pragma once

#include <optional>
#include <string>
#include <vector>

#include "locobrain_core/prompt.h"
#include "locobrain_core/store.h"

namespace locobrain_core {

// One chat turn, ready to send: what was stored and what goes to the model.
struct Turn {
  Message user;                     // the question (stored, "complete")
  Message assistant;                // the answer placeholder (stored, "streaming", empty; citations set)
  std::vector<ChatMessage> prompt;  // system text + memory + history that fits + the question
  size_t passages = 0;              // memory passages given to the model (2.1)
};

// How much of the prompt goes to the project's memory (2.1). Small local
// models have short contexts (Ollama's default is 4096 tokens).
constexpr size_t kMemoryBudgetTokens = 1500;

// Starts a turn: stores the user's message and an empty "streaming" answer,
// and assembles the prompt from the chat's earlier messages and its project's
// instructions. `model` is recorded on the answer (may be empty).
//
// From 2.1 the project's memory is searched for the question (and, if that
// finds little, for the question before it); the best passages go into the
// system text and are saved on the answer as its citations (JSON):
//   [{"n": 1, "sourceId", "rootId", "title", "kind", "path", "heading",
//     "lineStart", "lineEnd", "label", "text"}, …]
//
// Refused (StoreError) while the chat already has an answer streaming, so two
// answers never interleave.
Turn start_turn(Store& store, const std::string& conversation_id, const std::string& text,
                const std::string& model, size_t history_budget_tokens = 3000);

// Retries the last answer of a chat: removes it (whatever its state) and
// stores a fresh "streaming" answer to the same question, with the prompt
// rebuilt from the messages before that question. Only the chat's last
// message can be retried, and only when it is an answer that has ended.
Turn retry_turn(Store& store, const std::string& assistant_message_id, const std::string& model,
                size_t history_budget_tokens = 3000);

}  // namespace locobrain_core
