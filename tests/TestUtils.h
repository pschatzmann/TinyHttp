#pragma once
/**
 * Minimal test support, so that we do not depend on any external test framework.
 *
 * TEST(name) { ... }   defines and registers a test
 * CHECK(condition)     reports a failure and continues
 * CHECK_EQ(a, b)       compares numbers
 * CHECK_STR(a, b)      compares c strings (null is supported)
 * KNOWN_BUG(condition) the correct behavior, which the library does not provide
 *                      yet: fails as soon as the condition is true, so that it
 *                      gets replaced by a CHECK when the bug has been fixed
 */
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

struct TestCase {
  const char* name;
  void (*fn)();
};

inline std::vector<TestCase>& testCases() {
  static std::vector<TestCase> cases;
  return cases;
}
inline int& testFailures() {
  static int count = 0;
  return count;
}
inline int& testKnownBugs() {
  static int count = 0;
  return count;
}
struct TestRegistration {
  TestRegistration(const char* name, void (*fn)()) {
    testCases().push_back({name, fn});
  }
};

inline void testFail(const char* file, int line, const std::string& msg) {
  printf("%s:%d: FAILED: %s\n", file, line, msg.c_str());
  testFailures()++;
}
inline void checkEq(const char* file, int line, const char* expr, double actual,
                    double expected) {
  if (actual != expected)
    testFail(file, line, std::string(expr) + " is " + std::to_string(actual) +
                             ", expected " + std::to_string(expected));
}
inline void checkStr(const char* file, int line, const char* expr,
                     const char* actual, const char* expected) {
  bool equal = (actual == nullptr || expected == nullptr)
                   ? actual == expected
                   : strcmp(actual, expected) == 0;
  if (!equal)
    testFail(file, line, std::string(expr) + " is '" +
                             (actual ? actual : "(null)") + "', expected '" +
                             (expected ? expected : "(null)") + "'");
}

#define TEST(name)                                       \
  static void test_##name();                             \
  static TestRegistration reg_##name(#name, test_##name); \
  static void test_##name()
#define CHECK(cond)                                     \
  do {                                                  \
    if (!(cond)) testFail(__FILE__, __LINE__, #cond);   \
  } while (0)
#define CHECK_EQ(actual, expected) \
  checkEq(__FILE__, __LINE__, #actual, (actual), (expected))
#define CHECK_STR(actual, expected) \
  checkStr(__FILE__, __LINE__, #actual, (actual), (expected))
#define KNOWN_BUG(cond)                                                    \
  do {                                                                     \
    if (cond)                                                              \
      testFail(__FILE__, __LINE__, "fixed - replace KNOWN_BUG by CHECK: " #cond); \
    else {                                                                 \
      printf("%s:%d: known bug: %s\n", __FILE__, __LINE__, #cond);         \
      testKnownBugs()++;                                                   \
    }                                                                      \
  } while (0)

inline int runTests() {
  for (auto& test : testCases()) {
    int before = testFailures();
    test.fn();
    printf("[%s] %s\n", testFailures() == before ? "ok" : "FAILED", test.name);
  }
  printf("%d tests, %d failures, %d known bugs\n", (int)testCases().size(),
         testFailures(), testKnownBugs());
  return testFailures() == 0 ? 0 : 1;
}
