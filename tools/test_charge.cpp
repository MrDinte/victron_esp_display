// PC test of the AC charging times (src/charge_sched.h). Run: sh tools/test_wattcycle.sh
#include <cassert>
#include <cmath>
#include <cstdio>

#include "../src/charge_sched.h"
using namespace chg;

int main() {
  const int h = 60;
  assert(inWindow(10 * h, 10 * h, 15 * h) && inWindow(14 * h + 59, 10 * h, 15 * h));
  assert(!inWindow(15 * h, 10 * h, 15 * h) && !inWindow(9 * h, 10 * h, 15 * h));
  assert(inWindow(23 * h, 22 * h, 6 * h) && inWindow(2 * h, 22 * h, 6 * h) && !inWindow(12 * h, 22 * h, 6 * h));
  assert(inWindow(5, 7, 7));  // same time = all day
  assert(decide(false, 10 * h, 15 * h, 30, 20 * h, 80) == Why::Off);
  assert(decide(true, 10 * h, 15 * h, 30, -1, 80) == Why::NoClock);
  assert(decide(true, 10 * h, 15 * h, 30, 12 * h, 80) == Why::InHours);
  assert(decide(true, 10 * h, 15 * h, 30, 20 * h, 80) == Why::OutOfHours && !allowed(Why::OutOfHours));
  assert(decide(true, 10 * h, 15 * h, 30, 20 * h, 25) == Why::LowBattery);
  assert(decide(true, 10 * h, 15 * h, 0, 20 * h, 5) == Why::OutOfHours);
  assert(decide(true, 10 * h, 15 * h, 30, 20 * h, NAN) == Why::OutOfHours);
  printf("charge times: all good\n");
  return 0;
}
