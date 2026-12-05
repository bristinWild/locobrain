#include <set>
#include <string>

#include "check.h"
#include "locobrain_core/text.h"

using namespace locobrain_core;

void test_text() {
  CHECK_EQ(trim("  hi \n"), std::string("hi"));
  CHECK_EQ(collapse_whitespace("  a \n\t b  "), std::string("a b"));

  // UTF-8 safety: "é" is 2 bytes, "ঘ" (Assamese/Bengali) is 3 bytes.
  CHECK_EQ(utf8_prefix("aé", 2), std::string("a"));
  CHECK_EQ(utf8_prefix("ঘঘ", 4), std::string("ঘ"));
  CHECK_EQ(utf8_length("aéঘ"), size_t(3));

  CHECK_EQ(title_from_message("   "), std::string("New chat"));
  CHECK_EQ(title_from_message("Draft release notes"), std::string("Draft release notes"));
  const std::string long_title = title_from_message(
      "Draft short release notes for Forumer 0.3.0 with video posts and testnet support");
  CHECK(utf8_length(long_title) <= 48);
  CHECK(long_title.size() >= 3 && long_title.substr(long_title.size() - 3) == "\xE2\x80\xA6");
  CHECK(long_title.find("Draft short release notes") == 0);
  // A title made of non-Latin text is cut on character boundaries.
  const std::string bn = title_from_message(std::string(60 * 3, 'x').replace(0, 180, [] {
    std::string s;
    for (int i = 0; i < 60; ++i) s += "ঘ";
    return s;
  }()));
  CHECK(utf8_length(bn) <= 48);

  CHECK(estimate_tokens("") > 0);
  CHECK(estimate_tokens(std::string(400, 'a')) > estimate_tokens(std::string(40, 'a')));

  std::set<std::string> ids;
  for (int i = 0; i < 1000; ++i) {
    const std::string id = new_id();
    CHECK_EQ(id.size(), size_t(32));
    ids.insert(id);
  }
  CHECK_EQ(ids.size(), size_t(1000));
}
