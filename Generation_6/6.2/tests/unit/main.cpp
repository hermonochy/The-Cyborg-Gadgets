#include <cstring>

#include "../host/shim/Arduino.h"
#include "Check.h"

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
