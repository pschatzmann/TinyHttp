// Tests for the Ticker
#include <Arduino.h>
#include "TinyHttp/Utils/Ticker.h"
#include "TestUtils.h"

using namespace tinyhttp;

static void count(void* ctx) { (*(int*)ctx)++; }

TEST(ticker_repeats_and_stops) {
  Ticker ticker;
  int fast = 0, later = 0;
  int id = ticker.schedule(20, count, UNDEFINED_SCHEDULE, UNDEFINED_SCHEDULE, &fast);
  ticker.schedule(20, count, millis() + 100000, UNDEFINED_SCHEDULE, &later);
  ticker.doLoop();
  CHECK_EQ(fast, 1);
  // not due again yet
  delay(30);
  ticker.doLoop();
  CHECK_EQ(fast, 2);
  CHECK_EQ(later, 0);
  ticker.stop(id);
  delay(30);
  ticker.doLoop();
  CHECK_EQ(fast, 2);
}

TEST(ticker_stop_is_immediate) {
  Ticker ticker;
  int calls = 0;
  int id = ticker.schedule(0, count, UNDEFINED_SCHEDULE, UNDEFINED_SCHEDULE, &calls);
  ticker.stop(id);
  ticker.doLoop();
  CHECK_EQ(calls, 0);
}

/**
 * @brief Ticker with a simulated time
 */
class TestTicker : public Ticker {
 public:
  uint32_t time = 0;
  size_t size() { return entries.size(); }

 protected:
  uint32_t now() override { return time; }
};

TEST(ticker_instances_are_independent) {
  Ticker ticker;
  int calls = 0, other_calls = 0;
  ticker.schedule(0, count, UNDEFINED_SCHEDULE, UNDEFINED_SCHEDULE, &calls);
  {
    Ticker other;
    other.schedule(0, count, UNDEFINED_SCHEDULE, UNDEFINED_SCHEDULE, &other_calls);
    other.stopAll();
  }
  ticker.doLoop();
  CHECK_EQ(calls, 1);
  CHECK_EQ(other_calls, 0);
}

TEST(ticker_overflow_of_millis) {
  TestTicker ticker;
  ticker.time = 0xFFFFFFFF - 50;
  int calls = 0;
  ticker.schedule(100, count, UNDEFINED_SCHEDULE, UNDEFINED_SCHEDULE, &calls);
  for (int j = 0; j < 100; j++) {
    ticker.doLoop();
    ticker.time += 10;
  }
  CHECK_EQ(calls, 10);
}

TEST(ticker_start_and_end) {
  TestTicker ticker;
  ticker.time = 1000;
  int calls = 0, past = 0;
  ticker.schedule(10, count, 1100, 1125, &calls);
  ticker.schedule(1000, count, 0, UNDEFINED_SCHEDULE, &past);
  ticker.doLoop();
  CHECK_EQ(calls, 0);
  CHECK_EQ(past, 1);
  for (; ticker.time < 1500; ticker.time += 5) ticker.doLoop();
  CHECK_EQ(calls, 3);
  // the finished entry has been removed
  CHECK_EQ(ticker.size(), 1);
}

static Ticker* active_ticker = nullptr;
TEST(ticker_changed_by_callback) {
  Ticker ticker;
  active_ticker = &ticker;
  int calls = 0;
  ticker.schedule(0, [](void* ctx) {
    active_ticker->stopAll();
    active_ticker->schedule(0, count, UNDEFINED_SCHEDULE, UNDEFINED_SCHEDULE, ctx);
    active_ticker->doLoop();
  }, UNDEFINED_SCHEDULE, UNDEFINED_SCHEDULE, &calls);
  ticker.doLoop();
  ticker.doLoop();
  CHECK(calls >= 2);
}

int main() { return runTests(); }
