// History kept on the board: one averaged sample per minute for the last 24 h,
// and one record per day (energy totals) for ~13 months.
// Saved to the board's flash ("storage" partition) so it survives power cuts.
#pragma once

#include "model.h"

struct MinuteSample {
  uint32_t t;  // epoch seconds, start of the minute
  float solar, house, acIn, battery, soc;  // kW (house = all loads), soc %
};

struct DayRecord {
  uint32_t date = 0;  // YYYYMMDD local; 0 = no data for that day
  float solar = 0;    // kWh made (measured by the screen)
  float acLoad = 0, dcLoad = 0;  // kWh used
  float acIn = 0;     // kWh taken from grid / shore / generator
  float acOut = 0;    // kWh fed back (grid-tied systems)
  float chg = 0, dis = 0;        // kWh into / out of the battery
  float socMin = 101, socMax = -1;  // %
  float house() const { return acLoad + dcLoad; }
};

namespace data {
void begin();
/** Call after every good reading. */
void addReading(const Live& l);
/** Last 24 h of minute samples, oldest first. Returns how many. */
int minutes(MinuteSample* out, int max);
/** The last `n` days ending today, oldest first. Days without data have date = 0. */
void days(DayRecord* out, int n);
/** Today's record so far (date 0 until the clock is set). */
DayRecord today();
/** Changes whenever the stored history changes (so screens know to redraw). */
uint32_t version();
}  // namespace data
