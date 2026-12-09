#include "locobrain_core/prompt.h"

#include <algorithm>

#include "locobrain_core/text.h"

namespace locobrain_core {

const char* default_base_instructions() {
  return "You are LocoBrain, a private assistant running on the user's own computer. "
         "Answer clearly and concisely. Use Markdown for lists and code. "
         "If you don't know something, say so.";
}

std::vector<ChatMessage> assemble_prompt(const PromptOptions& options, const std::vector<Message>& history,
                                         const std::string& new_message) {
  std::vector<ChatMessage> out;

  std::string system = trim(options.base_instructions);
  const std::string project = trim(options.project_instructions);
  if (!project.empty()) {
    if (!system.empty()) system += "\n\n";
    system += "Instructions for this project:\n" + project;
  }
  if (!options.facts.empty()) {
    if (!system.empty()) system += "\n\n";
    system += "Remembered about this project (confirmed by the user):";
    for (const auto& f : options.facts) system += "\n- " + f;
  }
  if (!options.memory.empty()) {
    if (!system.empty()) system += "\n\n";
    system +=
        "From this project's memory (notes and files the user added). Use these passages when they help, "
        "and cite them by number, like [1]. If they don't answer the question, say so, then answer from "
        "general knowledge and make clear which is which.";
    for (const auto& m : options.memory) {
      system += "\n\n[" + std::to_string(m.number) + "] " + m.label + "\n" + m.text;
    }
  }
  if (!system.empty()) out.push_back({"system", system});

  // Walk back from the newest turn, keeping what fits the budget.
  std::vector<ChatMessage> kept;
  size_t used = 0;
  for (auto it = history.rbegin(); it != history.rend(); ++it) {
    const Message& m = *it;
    if (m.role != "user" && m.role != "assistant") continue;
    if (m.status != "complete" && m.status != "stopped") continue;
    if (trim(m.content).empty()) continue;
    const size_t cost = estimate_tokens(m.content);
    if (used + cost > options.history_budget_tokens) break;
    used += cost;
    kept.push_back({m.role, m.content});
  }
  // Don't start the history with an answer whose question was cut off.
  while (!kept.empty() && kept.back().role == "assistant") kept.pop_back();
  std::reverse(kept.begin(), kept.end());
  out.insert(out.end(), kept.begin(), kept.end());

  out.push_back({"user", new_message});
  return out;
}

}  // namespace locobrain_core
