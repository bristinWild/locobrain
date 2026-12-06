#include "locobrain_core/turns.h"

#include "locobrain_core/memory.h"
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

// Memory for a question: its own words first; if that finds little, the
// question before it too (follow-ups like "and why?").
std::vector<SearchHit> recall(Store& store, const std::string& project_id, const std::string& question,
                              const std::vector<Message>& history) {
  if (passage_count(store, project_id) == 0) return {};
  auto hits = search(store, project_id, question);
  if (hits.size() < 2) {
    for (auto it = history.rbegin(); it != history.rend(); ++it) {
      if (it->role != "user") continue;
      hits = search(store, project_id, it->content + "\n" + question);
      break;
    }
  }
  return pick_passages(hits, kMemoryBudgetTokens);
}

void add_memory(PromptOptions& o, const std::vector<SearchHit>& picked) {
  int n = 0;
  for (const auto& h : picked) o.memory.push_back({++n, passage_label(h), h.text});
}

std::string citations_json(const std::vector<SearchHit>& picked) {
  if (picked.empty()) return "";
  std::string out = "[";
  int n = 0;
  for (const auto& h : picked) {
    if (n) out += ",";
    out += "{\"n\":" + std::to_string(++n);
    out += ",\"sourceId\":" + json_quote(h.source_id);
    out += ",\"rootId\":" + json_quote(h.root_id);
    out += ",\"title\":" + json_quote(h.root_title);
    out += ",\"kind\":" + json_quote(h.kind);
    out += ",\"path\":" + json_quote(h.path);
    out += ",\"heading\":" + json_quote(h.heading);
    out += ",\"lineStart\":" + std::to_string(h.line_start);
    out += ",\"lineEnd\":" + std::to_string(h.line_end);
    out += ",\"label\":" + json_quote(passage_label(h));
    out += ",\"text\":" + json_quote(utf8_prefix(h.text, 3000));
    out += "}";
  }
  out += "]";
  return out;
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
  auto options = options_for(store, *conv, history_budget_tokens);
  const auto picked = recall(store, conv->project_id, text, history);
  add_memory(options, picked);
  t.prompt = assemble_prompt(options, history, text);
  t.passages = picked.size();
  t.user = store.add_message(conversation_id, "user", text);
  t.assistant = store.add_message(conversation_id, "assistant", "", "streaming", model_or_null(model));
  if (!picked.empty()) {
    t.assistant.citations = citations_json(picked);
    store.set_message_citations(t.assistant.id, t.assistant.citations);
  }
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
  auto options = options_for(store, *conv, history_budget_tokens);
  const auto picked = recall(store, conv->project_id, question.content, history);
  add_memory(options, picked);
  t.prompt = assemble_prompt(options, history, question.content);
  t.passages = picked.size();
  store.delete_message(answer->id);
  t.user = question;
  t.assistant = store.add_message(conv->id, "assistant", "", "streaming", model_or_null(model));
  if (!picked.empty()) {
    t.assistant.citations = citations_json(picked);
    store.set_message_citations(t.assistant.id, t.assistant.citations);
  }
  return t;
}

}  // namespace locobrain_core
