#include "locobrain_core/turns.h"

#include <algorithm>

#include "locobrain_core/facts.h"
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
                              const std::vector<Message>& history, const QueryVector* query) {
  if (passage_count(store, project_id) == 0) return {};
  auto hits = search_hybrid(store, project_id, question, query);
  if (hits.size() < 2) {
    for (auto it = history.rbegin(); it != history.rend(); ++it) {
      if (it->role != "user") continue;
      hits = search_hybrid(store, project_id, it->content + "\n" + question, query);
      break;
    }
  }
  return pick_passages(hits, kMemoryBudgetTokens);
}

void add_memory(PromptOptions& o, const std::vector<SearchHit>& picked) {
  int n = 0;
  for (const auto& h : picked) o.memory.push_back({++n, passage_label(h), h.text});
}

std::string citations_json(const std::vector<SearchHit>& picked, const std::vector<Fact>& facts = {}) {
  if (picked.empty() && facts.empty()) return "";
  std::string out = "[";
  int n = 0;
  bool first = true;
  for (const auto& f : facts) {
    if (!first) out += ",";
    first = false;
    out += "{\"n\":0,\"kind\":\"fact\",\"sourceId\":" + json_quote(f.id) +
           ",\"label\":\"Remembered\",\"text\":" + json_quote(f.text) + "}";
  }
  if (!first && !picked.empty()) out += ",";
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

Turn begin_turn(Store& store, const std::string& conversation_id, const std::string& text, const std::string& model) {
  const auto conv = store.get_conversation(conversation_id);
  if (!conv) throw StoreError("chat not found");
  if (trim(text).empty()) throw StoreError("Message can't be empty");
  for (const auto& m : store.list_messages(conversation_id, kHistoryLimit))
    if (m.status == "streaming") throw StoreError("Wait for the current answer to finish");
  Turn t;
  t.user = store.add_message(conversation_id, "user", text);
  t.assistant = store.add_message(conversation_id, "assistant", "", "streaming", model_or_null(model));
  return t;
}

Turn begin_retry(Store& store, const std::string& assistant_message_id, const std::string& model) {
  const auto answer = store.get_message(assistant_message_id);
  if (!answer || answer->role != "assistant") throw StoreError("answer not found");
  if (answer->status == "streaming") throw StoreError("Wait for the current answer to finish");
  const auto conv = store.get_conversation(answer->conversation_id);
  if (!conv) throw StoreError("chat not found");
  auto history = store.list_messages(conv->id, kHistoryLimit);
  if (history.empty() || history.back().id != answer->id) throw StoreError("Only the last answer can be retried");
  history.pop_back();
  if (history.empty() || history.back().role != "user") throw StoreError("There is no question to retry");
  Turn t;
  t.user = history.back();
  store.delete_message(answer->id);
  t.assistant = store.add_message(conv->id, "assistant", "", "streaming", model_or_null(model));
  return t;
}

void prepare_turn(Store& store, Turn& t, size_t history_budget_tokens, const QueryVector* query) {
  const auto conv = store.get_conversation(t.user.conversation_id);
  if (!conv) throw StoreError("chat not found");
  // Earlier turns: everything before the question.
  auto history = store.list_messages(conv->id, kHistoryLimit);
  history.erase(std::remove_if(history.begin(), history.end(), [&](const Message& m) { return m.seq >= t.user.seq; }),
                history.end());
  auto options = options_for(store, *conv, history_budget_tokens);
  const auto picked = recall(store, conv->project_id, t.user.content, history, query);
  add_memory(options, picked);
  const auto facts = pick_facts(store, conv->project_id, t.user.content, query);
  for (const auto& f : facts) options.facts.push_back(f.text);
  t.prompt = assemble_prompt(options, history, t.user.content);
  t.passages = picked.size();
  t.facts = facts.size();
  t.assistant.citations = citations_json(picked, facts);
  if (!t.assistant.citations.empty()) store.set_message_citations(t.assistant.id, t.assistant.citations);
}

Turn start_turn(Store& store, const std::string& conversation_id, const std::string& text,
                const std::string& model, size_t history_budget_tokens, const QueryVector* query) {
  Turn t = begin_turn(store, conversation_id, text, model);
  prepare_turn(store, t, history_budget_tokens, query);
  return t;
}

Turn retry_turn(Store& store, const std::string& assistant_message_id, const std::string& model,
                size_t history_budget_tokens, const QueryVector* query) {
  Turn t = begin_retry(store, assistant_message_id, model);
  prepare_turn(store, t, history_budget_tokens, query);
  return t;
}

std::string memory_query(Store& store, const std::string& conversation_id, const std::string& text) {
  if (query_terms(text).size() >= 2) return text;
  const auto history = store.list_messages(conversation_id, 20);
  for (auto it = history.rbegin(); it != history.rend(); ++it)
    if (it->role == "user" && it->content != text) return it->content + "\n" + text;
  return text;
}

std::optional<std::string> retry_question(Store& store, const std::string& assistant_message_id) {
  const auto answer = store.get_message(assistant_message_id);
  if (!answer) return std::nullopt;
  const auto history = store.list_messages(answer->conversation_id, kHistoryLimit);
  for (size_t i = history.size(); i-- > 0;) {
    if (history[i].id != answer->id) continue;
    for (size_t j = i; j-- > 0;)
      if (history[j].role == "user") return history[j].content;
    break;
  }
  return std::nullopt;
}

}  // namespace locobrain_core
