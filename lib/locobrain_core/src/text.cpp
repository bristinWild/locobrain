#include "locobrain_core/text.h"

#include <array>
#include <cctype>
#include <cstdint>
#include <random>

namespace locobrain_core {

namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

bool is_continuation(unsigned char c) { return (c & 0xC0) == 0x80; }

}  // namespace

std::string trim(std::string_view s) {
  size_t b = 0, e = s.size();
  while (b < e && is_space(s[b])) ++b;
  while (e > b && is_space(s[e - 1])) --e;
  return std::string(s.substr(b, e - b));
}

std::string collapse_whitespace(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  bool pending_space = false;
  for (char c : s) {
    if (is_space(c)) {
      pending_space = !out.empty();
      continue;
    }
    if (pending_space) out.push_back(' ');
    pending_space = false;
    out.push_back(c);
  }
  return out;
}

std::string utf8_prefix(std::string_view s, size_t max_bytes) {
  if (s.size() <= max_bytes) return std::string(s);
  size_t cut = max_bytes;
  while (cut > 0 && is_continuation(static_cast<unsigned char>(s[cut]))) --cut;
  return std::string(s.substr(0, cut));
}

size_t utf8_length(std::string_view s) {
  size_t n = 0;
  for (unsigned char c : s)
    if (!is_continuation(c)) ++n;
  return n;
}

std::string title_from_message(std::string_view text, size_t max_chars) {
  std::string t = collapse_whitespace(text);
  if (t.empty()) return "New chat";
  if (utf8_length(t) <= max_chars) return t;
  // Walk to the byte where character number `max_chars - 1` ends, then cut
  // back to the last space so a word isn't split (unless that loses too much).
  size_t chars = 0, i = 0;
  while (i < t.size() && chars < max_chars - 1) {
    ++i;
    while (i < t.size() && is_continuation(static_cast<unsigned char>(t[i]))) ++i;
    ++chars;
  }
  std::string head = t.substr(0, i);
  const size_t space = head.find_last_of(' ');
  if (space != std::string::npos && space >= head.size() / 2) head.resize(space);
  return trim(head) + "\xE2\x80\xA6";  // "…"
}

size_t estimate_tokens(std::string_view text) { return (text.size() + 3) / 4 + 4; }

std::string new_id() {
  static thread_local std::mt19937_64 rng{[] {
    std::random_device rd;
    std::seed_seq seq{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
    return std::mt19937_64(seq);
  }()};
  static constexpr char kHex[] = "0123456789abcdef";
  std::string id(32, '0');
  for (int half = 0; half < 2; ++half) {
    uint64_t v = rng();
    for (int i = 0; i < 16; ++i) {
      id[half * 16 + i] = kHex[v & 0xF];
      v >>= 4;
    }
  }
  return id;
}

}  // namespace locobrain_core
