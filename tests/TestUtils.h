#pragma once
/**
 * Minimal test support, so that we do not depend on any external test framework.
 *
 * TEST(name) { ... }   defines and registers a test
 * CHECK(condition)     reports a failure and continues
 * CHECK_EQ(a, b)       compares numbers
 * CHECK_STR(a, b)      compares c strings (null is supported)
 * CHECK_NO_LEAK(fn)    calls the function and reports memory which was not released
 *
 * Each test is executed in its own process: so a crash, a sanitizer error or an
 * endless loop is reported as failure and does not prevent the other tests.
 * A single test can be selected by name: TEST_NAME=mime_resolver ./test_url
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>
#include <vector>

#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/lsan_interface.h>
// leaks are only checked by CHECK_NO_LEAK and not at the end of each test
extern "C" inline __attribute__((used)) const char* __asan_default_options() {
  return "leak_check_at_exit=0";
}
#endif

// seconds after which a test is considered to be hanging
const int TEST_TIMEOUT = 15;

/**
 * @brief Name and function of a test
 */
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
/**
 * @brief Adds a test to the list of all tests
 */
struct TestRegistration {
  TestRegistration(const char* name, void (*fn)()) {
    testCases().push_back({name, fn});
  }
};

inline void testFail(const char* file, int line, const std::string& msg) {
  const char* name = strrchr(file, '/');
  printf("  %s:%d: %s\n", name ? name + 1 : file, line, msg.c_str());
  fflush(stdout);
  testFailures()++;
}
inline void checkEq(const char* file, int line, const char* expr, double actual,
                    double expected) {
  if (actual != expected) {
    char msg[300];
    snprintf(msg, sizeof(msg), "%s is %g, expected %g", expr, actual, expected);
    testFail(file, line, msg);
  }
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
#define CHECK(cond)                                   \
  do {                                                \
    if (!(cond)) testFail(__FILE__, __LINE__, #cond); \
  } while (0)
#define CHECK_EQ(actual, expected) \
  checkEq(__FILE__, __LINE__, #actual, (actual), (expected))
#define CHECK_STR(actual, expected) \
  checkStr(__FILE__, __LINE__, #actual, (actual), (expected))

#if defined(__SANITIZE_ADDRESS__)
#define CHECK_NO_LEAK(fn)                                                \
  do {                                                                   \
    fn();                                                                \
    if (__lsan_do_recoverable_leak_check())                              \
      testFail(__FILE__, __LINE__, #fn " does not release its memory");  \
  } while (0)
#else
#define CHECK_NO_LEAK(fn) fn()
#endif

/// Executes a single test in a new process: returns true on success. We restart the program,
/// because the emulator has already started threads: a lock which is used by one of them at the
/// time of the fork would never be released in the new process.
inline bool runTest(const TestCase& test) {
  fflush(stdout);
  setenv("TEST_CHILD", test.name, 1);
  pid_t pid = fork();
  if (pid == 0) {
    alarm(TEST_TIMEOUT);
    dup2(1, 2);  // keep the sequence of the messages
    execl("/proc/self/exe", "test", (char*)nullptr);
    _exit(2);
  }
  int status = 0;
  if (pid < 0 || waitpid(pid, &status, 0) != pid) return false;
  if (WIFSIGNALED(status)) {
    if (WTERMSIG(status) == SIGALRM)
      printf("  hangs: stopped after %d seconds\n", TEST_TIMEOUT);
    else
      printf("  crashed: %s\n", strsignal(WTERMSIG(status)));
    return false;
  }
  return WEXITSTATUS(status) == 0;
}

inline int runTests() {
  // we are the new process for a single test
  const char* child = getenv("TEST_CHILD");
  if (child != nullptr) {
    for (auto& test : testCases()) {
      if (strcmp(child, test.name) == 0) test.fn();
    }
    fflush(stdout);
    _exit(testFailures() == 0 ? 0 : 1);
  }

  const char* only = getenv("TEST_NAME");
  std::vector<const char*> failed;
  int count = 0;
  for (auto& test : testCases()) {
    if (only != nullptr && strcmp(only, test.name) != 0) continue;
    count++;
    bool ok = runTest(test);
    printf("[%s] %s\n", ok ? "ok" : "FAILED", test.name);
    if (!ok) failed.push_back(test.name);
  }
  printf("%d tests, %d failed\n", count, (int)failed.size());
  for (auto name : failed) printf("  - %s\n", name);
  return failed.empty() && count > 0 ? 0 : 1;
}
