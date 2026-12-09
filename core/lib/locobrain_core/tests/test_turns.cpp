#include <string>

#include "check.h"
#include "locobrain_core/store.h"
#include "locobrain_core/turns.h"

using namespace locobrain_core;

namespace {

struct FakeClock {
  int64_t t = 1'000'000;
  Store::Clock fn() {
    return [this] { return t; };
  }
};

void test_start_turn() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  s.set_project_instructions(p.id, "Answer in one line.");
  auto c = s.create_conversation(p.id);

  // First turn: system text with the project's instructions, then the question.
  clock.t += 10;
  auto t1 = start_turn(s, c.id, "What is Forumer?", "qwen2.5:0.5b");
  CHECK_EQ(t1.prompt.size(), size_t(2));
  CHECK_EQ(t1.prompt[0].role, std::string("system"));
  CHECK(t1.prompt[0].content.find("Answer in one line.") != std::string::npos);
  CHECK_EQ(t1.prompt[1].role, std::string("user"));
  CHECK_EQ(t1.prompt[1].content, std::string("What is Forumer?"));
  CHECK_EQ(t1.user.role, std::string("user"));
  CHECK_EQ(t1.assistant.role, std::string("assistant"));
  CHECK_EQ(t1.assistant.status, std::string("streaming"));
  CHECK(t1.assistant.content.empty());
  CHECK(t1.assistant.model.has_value() && *t1.assistant.model == "qwen2.5:0.5b");
  // The first message titles the chat.
  CHECK_EQ(s.get_conversation(c.id)->title, std::string("What is Forumer?"));

  // While the answer streams, a second question is refused.
  CHECK_THROWS(StoreError, start_turn(s, c.id, "And?", ""));

  // The answer finishes; the next turn carries the history.
  s.update_message(t1.assistant.id, "A private forum.", "complete");
  clock.t += 10;
  auto t2 = start_turn(s, c.id, "Who runs it?", "");
  CHECK_EQ(t2.prompt.size(), size_t(4));
  CHECK_EQ(t2.prompt[1].content, std::string("What is Forumer?"));
  CHECK_EQ(t2.prompt[2].role, std::string("assistant"));
  CHECK_EQ(t2.prompt[2].content, std::string("A private forum."));
  CHECK_EQ(t2.prompt[3].content, std::string("Who runs it?"));
  CHECK(!t2.assistant.model.has_value());  // empty model: not recorded
  CHECK_EQ(s.list_messages(c.id).size(), size_t(4));

  // Bad input.
  s.update_message(t2.assistant.id, "Nobody.", "complete");
  CHECK_THROWS(StoreError, start_turn(s, c.id, "   ", ""));
  CHECK_THROWS(StoreError, start_turn(s, "nope", "Hi", ""));
  CHECK_EQ(s.list_messages(c.id).size(), size_t(4));  // nothing stored by refusals
}

void test_retry_turn() {
  FakeClock clock;
  Store s(":memory:", clock.fn());
  auto p = s.create_project("Forumer");
  auto c = s.create_conversation(p.id);

  auto t1 = start_turn(s, c.id, "One?", "m1");
  s.update_message(t1.assistant.id, "Uno.", "complete");
  clock.t += 10;
  auto t2 = start_turn(s, c.id, "Two?", "m1");

  // Can't retry while streaming.
  CHECK_THROWS(StoreError, retry_turn(s, t2.assistant.id, "m1"));
  s.update_message(t2.assistant.id, "", "error", std::string("Model not found"));

  // Retry: same question, history before it, a fresh placeholder.
  clock.t += 10;
  auto r = retry_turn(s, t2.assistant.id, "m2");
  CHECK_EQ(r.user.id, t2.user.id);
  CHECK(r.assistant.id != t2.assistant.id);
  CHECK_EQ(r.assistant.status, std::string("streaming"));
  CHECK(r.assistant.model.has_value() && *r.assistant.model == "m2");
  CHECK(!s.get_message(t2.assistant.id).has_value());  // the failed answer is gone
  CHECK_EQ(r.prompt.size(), size_t(4));                 // system, One?, Uno., Two?
  CHECK_EQ(r.prompt[1].content, std::string("One?"));
  CHECK_EQ(r.prompt[2].content, std::string("Uno."));
  CHECK_EQ(r.prompt[3].content, std::string("Two?"));
  auto msgs = s.list_messages(c.id);
  CHECK_EQ(msgs.size(), size_t(4));
  CHECK_EQ(msgs.back().id, r.assistant.id);

  // A stopped answer can be retried too; an older one can't.
  s.update_message(r.assistant.id, "Do", "stopped");
  CHECK_THROWS(StoreError, retry_turn(s, t1.assistant.id, ""));
  auto r2 = retry_turn(s, r.assistant.id, "");
  CHECK_EQ(s.list_messages(c.id).size(), size_t(4));

  // Not an answer, or unknown.
  s.update_message(r2.assistant.id, "Dos.", "complete");
  CHECK_THROWS(StoreError, retry_turn(s, t1.user.id, ""));
  CHECK_THROWS(StoreError, retry_turn(s, "nope", ""));
}

}  // namespace

void test_turns() {
  test_start_turn();
  test_retry_turn();
}
