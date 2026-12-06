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
  Message assistant;                // the answer placeholder (stored, "streaming", empty)
  std::vector<ChatMessage> prompt;  // system text + history that fits + the question
};

// Starts a turn: stores the user's message and an empty "streaming" answer,
// and assembles the prompt from the chat's earlier messages and its project's
// instructions. `model` is recorded on the answer (may be empty).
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
