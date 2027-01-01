// Tests for the Ticker
#include <Arduino.h>
#include "Utils/Ticker.h"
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

int main() { return runTests(); }
