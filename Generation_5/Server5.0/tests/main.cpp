#include <cstring>

#include "Check.h"

int main(int argc, char** argv) {
  int failedTests = 0;
  for (const TestCase& test : testCases()) {
    if (argc > 1 && !std::strstr(test.name, argv[1])) continue;
    const int before = checksFailed;
    test.body();
    failedTests += checksFailed != before;
    printf("%s %s\n", checksFailed == before ? "ok    " : "FAILED", test.name);
    std::fflush(stdout);
  }
  printf("\n%d checks, %d failed\n", checksRun, checksFailed);
  return failedTests ? 1 : 0;
}
