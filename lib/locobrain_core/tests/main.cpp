// locobrain_core unit tests. Deliberately dependency-free: a tiny CHECK macro
// and one main(). Run with scripts/test-core.sh.

#include <cstdio>
#include <cstring>

#include "locobrain_core/info.h"

static int failures = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (!(cond)) {                                                      \
      std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                       \
    }                                                                   \
  } while (0)

static void test_info() {
  CHECK(std::strncmp(locobrain_core::engine_name(), "locobrain_core", 14) == 0);
  CHECK(locobrain_core::schema_version() == 0);
}

int main() {
  test_info();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("locobrain_core: all tests passed\n");
  return 0;
}
