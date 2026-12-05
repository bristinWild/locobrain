#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace locobrain_core {

// Leading and trailing ASCII whitespace removed.
std::string trim(std::string_view s);

// Runs of whitespace (spaces, tabs, newlines) collapsed to one space; trimmed.
std::string collapse_whitespace(std::string_view s);

// At most `max_bytes` bytes of `s`, never cutting a UTF-8 character in half.
std::string utf8_prefix(std::string_view s, size_t max_bytes);

// Number of UTF-8 characters (code points) in `s`.
size_t utf8_length(std::string_view s);

// A conversation title from the first user message: whitespace collapsed,
// at most `max_chars` characters, "…" added when cut. Empty input -> "New chat".
std::string title_from_message(std::string_view text, size_t max_chars = 48);

// Rough token count for budgeting (about 4 bytes per token, rounded up, plus
// a small per-message overhead). An estimate, never sent anywhere.
size_t estimate_tokens(std::string_view text);

// A random 128-bit id as 32 lowercase hex characters.
std::string new_id();

}  // namespace locobrain_core
