#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "locobrain_core/store.h"

namespace locobrain_core {

// One message as sent to the model (OpenAI chat format: role + content).
struct ChatMessage {
  std::string role;
  std::string content;
};

// A passage from the project's memory, numbered as the answer should cite it.
struct MemoryPassage {
  int number = 0;           // [1], [2], …
  std::string label;        // "src/gateway.cpp (lines 12–40)"
  std::string text;
};

struct PromptOptions {
  // LocoBrain's own system text, then the project's instructions.
  std::string base_instructions;
  std::string project_instructions;
  // Token budget for earlier turns (the system text and the new message are
  // always included). Small local models have short contexts: start small.
  size_t history_budget_tokens = 3000;
  // Passages from the project's memory for this question (2.1), already
  // chosen to fit their own budget. Added to the system text.
  std::vector<MemoryPassage> memory;
  // Facts the user confirmed for this project (2.3), relevant to this
  // question. Added before the passages.
  std::vector<std::string> facts;
};

// The base system text LocoBrain sends with every chat.
const char* default_base_instructions();

// Builds what one chat turn sends to the model:
//   [system]   base instructions + project instructions + memory passages
//   [history]  the most recent earlier turns that fit the budget, oldest first
//   [user]     `new_message`
// From `history` (oldest first) only user and assistant messages with content
// are used: complete ones, and stopped answers (what the user saw). Failed
// answers and empty placeholders are left out.
std::vector<ChatMessage> assemble_prompt(const PromptOptions& options, const std::vector<Message>& history,
                                         const std::string& new_message);

}  // namespace locobrain_core
