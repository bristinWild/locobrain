#include <string>
#include <vector>

#include "check.h"
#include "locobrain_core/prompt.h"

using namespace locobrain_core;

namespace {

Message msg(const std::string& role, const std::string& content, const std::string& status = "complete") {
  Message m;
  m.role = role;
  m.content = content;
  m.status = status;
  return m;
}

}  // namespace

void test_prompt() {
  // System text: base + project instructions.
  {
    PromptOptions o;
    o.base_instructions = "Base.";
    o.project_instructions = "Be brief.";
    auto p = assemble_prompt(o, {}, "Hello");
    CHECK_EQ(p.size(), size_t(2));
    CHECK_EQ(p[0].role, std::string("system"));
    CHECK(p[0].content.find("Base.") == 0);
    CHECK(p[0].content.find("Be brief.") != std::string::npos);
    CHECK_EQ(p[1].role, std::string("user"));
    CHECK_EQ(p[1].content, std::string("Hello"));
  }
  // No project instructions: base only; nothing at all: no system message.
  {
    PromptOptions o;
    o.base_instructions = "Base.";
    CHECK_EQ(assemble_prompt(o, {}, "Hi")[0].content, std::string("Base."));
    PromptOptions none;
    auto p = assemble_prompt(none, {}, "Hi");
    CHECK_EQ(p.size(), size_t(1));
    CHECK_EQ(p[0].role, std::string("user"));
  }
  // History filtering: errors, empty placeholders and system rows are left out;
  // stopped answers (what the user saw) are kept.
  {
    PromptOptions o;
    std::vector<Message> h = {
        msg("user", "Q1"),          msg("assistant", "A1"),
        msg("user", "Q2"),          msg("assistant", "", "error"),
        msg("user", "Q3"),          msg("assistant", "partial A3", "stopped"),
        msg("system", "ignored"),   msg("assistant", "", "streaming"),
    };
    auto p = assemble_prompt(o, h, "Q4");
    std::vector<std::string> got;
    for (auto& m : p) got.push_back(m.content);
    std::vector<std::string> want = {"Q1", "A1", "Q2", "Q3", "partial A3", "Q4"};
    CHECK(got == want);
  }
  // Budget: the newest turns that fit are kept, oldest dropped, and history
  // never starts with an answer whose question was cut.
  {
    PromptOptions o;
    o.base_instructions = "Base.";
    std::vector<Message> h;
    for (int i = 0; i < 20; ++i) {
      h.push_back(msg("user", "question " + std::to_string(i) + std::string(400, 'q')));
      h.push_back(msg("assistant", "answer " + std::to_string(i) + std::string(400, 'a')));
    }
    o.history_budget_tokens = 1000;  // ~ 9 messages of ~105 tokens each
    auto p = assemble_prompt(o, h, "new");
    CHECK(p.size() < h.size() + 2);
    CHECK_EQ(p.front().role, std::string("system"));
    CHECK_EQ(p[1].role, std::string("user"));          // history starts with a question
    CHECK_EQ(p.back().content, std::string("new"));
    CHECK(p[p.size() - 2].content.find("answer 19") == 0);  // newest turn kept
    size_t used = 0;
    for (size_t i = 1; i + 1 < p.size(); ++i) used += (p[i].content.size() + 3) / 4 + 4;
    CHECK(used <= o.history_budget_tokens);
  }
  // Zero budget: just system + the new message.
  {
    PromptOptions o;
    o.base_instructions = "Base.";
    o.history_budget_tokens = 0;
    auto p = assemble_prompt(o, {msg("user", "old"), msg("assistant", "old answer")}, "new");
    CHECK_EQ(p.size(), size_t(2));
  }
  CHECK(std::string(default_base_instructions()).find("LocoBrain") != std::string::npos);
}
