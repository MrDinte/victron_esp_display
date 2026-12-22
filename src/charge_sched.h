// AC charging times (battery bridge): when the MultiPlus may charge from AC. Plain C++ so the PC test
// (tools/test_wattcycle.sh) can check it.
//
// The bridge stops AC charging by writing 0 to the Multi's vebus/<n>/Dc/0/MaxChargeCurrent and gives it
// back by writing the value it had before. Victron's own DVCC uses the same path: a write only changes the
// value in the Multi's RAM (dbus-systemcalc-py, delegates/dvcc.py), so a Multi restart also brings back the
// charge current set in VictronConnect / VEConfigure. AC still passes through to the loads; solar chargers
// aren't touched.
#pragma once

#include <cmath>
#include <cstdint>

namespace chg {

/** Is `nowMin` (minutes after midnight) inside from..to? The window may run past midnight (22:00-06:00). */
inline bool inWindow(int nowMin, int from, int to) {
  if (from == to) return true;
  return from < to ? nowMin >= from && nowMin < to : nowMin >= from || nowMin < to;
}

enum class Why { Off, InHours, LowBattery, NoClock, OutOfHours };

/** May the Multi charge from AC now? `nowMin` -1 = the time isn't known yet (then it may: never block blind);
 *  soc NAN = not known; minSoc 0 = no low-battery override. */
inline Why decide(bool on, int from, int to, int minSoc, int nowMin, float soc) {
  if (!on) return Why::Off;
  if (nowMin < 0) return Why::NoClock;
  if (inWindow(nowMin, from, to)) return Why::InHours;
  if (minSoc > 0 && !std::isnan(soc) && soc < minSoc) return Why::LowBattery;
  return Why::OutOfHours;
}

inline bool allowed(Why w) { return w != Why::OutOfHours; }

}  // namespace chg
