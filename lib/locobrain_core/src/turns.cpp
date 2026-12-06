#include "locobrain_core/turns.h"

#include "locobrain_core/text.h"

namespace locobrain_core {

namespace {

constexpr size_t kHistoryLimit = 200;  // messages read back for the prompt

PromptOptions options_for(Store& store, const Conversation& conv, size_t budget) {
  PromptOptions o;
  o.base_instructions = default_base_instructions();
  if (auto p = store.get_project(conv.project_id)) o.project_instructions = p->instructions;
  o.history_budget_tokens = budget;
  return o;
}

std::optional<std::string> model_or_null(const std::string& model) {
  const std::string m = trim(model);
  if (m.empty()) return std::nullopt;
  return m;
}

}  // namespace

Turn start_turn(Store& store, const std::string& conversation_id, const std::string& text,
                const std::string& model, size_t history_budget_tokens) {
  const auto conv = store.get_conversation(conversation_id);
  if (!conv) throw StoreError("chat not found");
  if (trim(text).empty()) throw StoreError("Message can't be empty");

  const auto history = store.list_messages(conversation_id, kHistoryLimit);
  for (const auto& m : history)
    if (m.status == "streaming") throw StoreError("Wait for the current answer to finish");

  Turn t;
  t.prompt = assemble_prompt(options_for(store, *conv, history_budget_tokens), history, text);
  t.user = store.add_message(conversation_id, "user", text);
  t.assistant = store.add_message(conversation_id, "assistant", "", "streaming", model_or_null(model));
  return t;
}

Turn retry_turn(Store& store, const std::string& assistant_message_id, const std::string& model,
                size_t history_budget_tokens) {
  const auto answer = store.get_message(assistant_message_id);
  if (!answer || answer->role != "assistant") throw StoreError("answer not found");
  if (answer->status == "streaming") throw StoreError("Wait for the current answer to finish");
  const auto conv = store.get_conversation(answer->conversation_id);
  if (!conv) throw StoreError("chat not found");

  auto history = store.list_messages(conv->id, kHistoryLimit);
  if (history.empty() || history.back().id != answer->id) throw StoreError("Only the last answer can be retried");
  history.pop_back();  // the answer being replaced
  if (history.empty() || history.back().role != "user") throw StoreError("There is no question to retry");
  const Message question = history.back();
  history.pop_back();  // the question is sent as the new message

  Turn t;
  t.prompt = assemble_prompt(options_for(store, *conv, history_budget_tokens), history, question.content);
  store.delete_message(answer->id);
  t.user = question;
  t.assistant = store.add_message(conv->id, "assistant", "", "streaming", model_or_null(model));
  return t;
}

}  // namespace locobrain_core
