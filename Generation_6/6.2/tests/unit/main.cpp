#include <cstring>

#include "../host/shim/Arduino.h"
#include "Check.h"

// The stack of a script is searched for its objects, so it must be the real one.
extern "C" const char* __asan_default_options() { return "detect_stack_use_after_return=0"; }

int main(int argc, char** argv) {
  hostLogEnabled = argc > 2;
  for (const TestCase& test : testCases()) {
    if (argc > 1 && !std::strstr(test.name, argv[1])) continue;
    const int before = checksFailed;
    test.body();
    printf("%s %s\n", checksFailed == before ? "ok    " : "FAILED", test.name);
  }
  printf("\n%d checks, %d failed\n", checksRun, checksFailed);
  std::fflush(stdout);
  std::_Exit(checksFailed ? 1 : 0);
}
