#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

struct TestCase {
  const char* name;
  std::function<void()> body;
};
inline std::vector<TestCase>& testCases() {
  static std::vector<TestCase> cases;
  return cases;
}
struct TestRegistration {
  TestRegistration(const char* name, std::function<void()> body) { testCases().push_back({name, std::move(body)}); }
};
inline int checksRun = 0, checksFailed = 0;

template <class A, class B>
void checkEqual(const A& actual, const B& expected, const char* expression, const char* file, int line) {
  ++checksRun;
  if (actual == expected) return;
  ++checksFailed;
  std::ostringstream text;
  text << actual << "  expected  " << expected;
  printf("  FAILED %s:%d  %s\n         got  %s\n", file, line, expression, text.str().c_str());
}
inline void checkNear(double actual, double expected, double tolerance, const char* expression, const char* file, int line) {
  ++checksRun;
  if (std::fabs(actual - expected) <= tolerance) return;
  ++checksFailed;
  printf("  FAILED %s:%d  %s\n         got  %.15g  expected  %.15g\n", file, line, expression, actual, expected);
}
#define TEST(name) \
  static void name(); \
  static const TestRegistration name##Registration(#name, name); \
  static void name()
#define CHECK(condition) checkEqual(static_cast<bool>(condition), true, #condition, __FILE__, __LINE__)
#define EQUAL(actual, expected) checkEqual(actual, expected, #actual, __FILE__, __LINE__)
#define NEAR(actual, expected, tolerance) checkNear(actual, expected, tolerance, #actual, __FILE__, __LINE__)
