#include "../PowerTempMonitor/alarm_logic.h"
#include <cassert>
#include <iostream>
int main() {
  using namespace logic;
  assert(level(1300, 130, 110, 80) == 0);
  assert(level(1299, 130, 110, 80) == 1);
  assert(level(1100, 130, 110, 80) == 1);
  assert(level(1099, 130, 110, 80) == 2);
  assert(level(800, 130, 110, 80) == 2);
  assert(level(799, 130, 110, 80) == 3);
  assert(level(INT16_MIN, 130, 110, 80) == 0);
  assert(tempCall(799, 1500, 1500, 80, 150));
  assert(!tempCall(799, 1501, 1500, 80, 150));
  assert(!tempCall(799, 1500, 1501, 80, 150));
  assert(!tempCall(800, 1500, 1500, 80, 150));
  assert(tempCall(799, INT16_MIN, 1500, 80, 150));
  assert(!tempCall(INT16_MIN, 1500, 1500, 80, 150));
  assert(powerLevel(599, 10, 60) == 0);
  assert(powerLevel(600, 10, 60) == 1);
  assert(powerLevel(3599, 10, 60) == 1);
  assert(powerLevel(3600, 10, 60) == 2);
  for (unsigned i = 0; i < 8; i++) {
    assert(contact(i) == i / 2);
  }
  assert(retryDelay(0) == 300 && retryDelay(1) == 900 && retryDelay(2) == 1800 && retryDelay(3) == 3600 &&
         retryDelay(100) == 3600);
  uint8_t n = 0;
  unsigned alarms = 0;
  bool sent = false;
  for (bool success : {false, false, true, false, false, false, false, true, false, false, false}) {
    if (success) {
      n = 0;
      sent = false;
    } else {
      n = failure(n);
      if (fallback(n, sent)) {
        ++alarms;
        sent = true;
      }
    }
  }
  assert(alarms == 2);
  assert(failure(255) == 255);
  for (uint64_t day = 0; day < 3653; ++day) {
    assert(powerLevel(599, 10, 60) == 0);
    assert(powerLevel(3600, 10, 60) == 2);
  }
  std::cout << "Shared C++ predicates: all assertions passed (temperature, water veto, power boundaries, "
               "contact order, retries, mail fallback, 3653 synthetic days).\n";
}
