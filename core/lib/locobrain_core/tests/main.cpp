// locobrain_core unit tests. Run with scripts/test-core.sh.

#include <cstdio>
#include <exception>

#include "check.h"
#include "locobrain_core/info.h"

static void run(const char* name, void (*fn)()) {
  const int before = lbtest::failures;
  try {
    fn();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "FAIL %s: unexpected exception: %s\n", name, e.what());
    ++lbtest::failures;
  }
  std::printf("%s %s\n", lbtest::failures == before ? "[ ok ]" : "[FAIL]", name);
}

int main() {
  std::printf("%s\n", locobrain_core::engine_name());
  run("text", test_text);
  run("store", test_store);
  run("prompt", test_prompt);
  run("turns", test_turns);
  run("memory", test_memory);
  run("importer", test_importer);
  run("meaning", test_meaning);
  run("facts", test_facts);
  run("map", test_map);
  run("crypt", test_crypt);
  run("access", test_access);
  if (lbtest::failures) {
    std::fprintf(stderr, "%d of %d checks failed\n", lbtest::failures, lbtest::checks);
    return 1;
  }
  std::printf("locobrain_core: all %d checks passed\n", lbtest::checks);
  return 0;
}
