#pragma once

// A tiny, dependency-free test harness for locobrain_core.

#include <cstdio>
#include <exception>
#include <string>

namespace lbtest {
inline int failures = 0;
inline int checks = 0;
}  // namespace lbtest

#define CHECK(cond)                                                                 \
  do {                                                                              \
    ++lbtest::checks;                                                               \
    if (!(cond)) {                                                                  \
      std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
      ++lbtest::failures;                                                           \
    }                                                                               \
  } while (0)

#define CHECK_EQ(a, b)                                                              \
  do {                                                                              \
    ++lbtest::checks;                                                               \
    if (!((a) == (b))) {                                                            \
      std::fprintf(stderr, "FAIL %s:%d  %s == %s\n", __FILE__, __LINE__, #a, #b);   \
      ++lbtest::failures;                                                           \
    }                                                                               \
  } while (0)

// Passes when `expr` throws an exception of type `type`.
#define CHECK_THROWS(type, expr)                                                    \
  do {                                                                              \
    ++lbtest::checks;                                                               \
    bool thrown_ = false;                                                           \
    try {                                                                           \
      expr;                                                                         \
    } catch (const type&) {                                                         \
      thrown_ = true;                                                               \
    } catch (...) {                                                                 \
    }                                                                               \
    if (!thrown_) {                                                                 \
      std::fprintf(stderr, "FAIL %s:%d  %s throws %s\n", __FILE__, __LINE__, #expr, #type); \
      ++lbtest::failures;                                                           \
    }                                                                               \
  } while (0)

void test_text();
void test_store();
void test_prompt();
void test_turns();
void test_memory();
void test_importer();
void test_meaning();
void test_facts();
void test_map();
void test_crypt();
void test_access();
