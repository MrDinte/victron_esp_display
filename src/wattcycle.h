// VicTouch battery bridge: reads WattCycle and JBD (Roamer, Xiaoxiang...) batteries over Bluetooth
// (NimBLE, as a central).
//
// The batteries to read are in Settings::packAddrs ("aa:bb:cc:dd:ee:ff,..."). While fewer than
// Settings::packCount are saved, the bridge looks for batteries nearby (WattCycle: names starting
// XDZN or WT; JBD: service FF00 advertised, or names starting SP/DP + digit, JBD, xiaoxiang, Roamer)
// and saves the strongest ones, so it keeps to the same batteries from then on, not a neighbour's.
// Which kind a battery is shows once connected (FFF1/FFF2 = WattCycle, FF01/FF02 = JBD). Each battery is asked for its readings every 5 seconds over its own connection.
// A WattCycle takes one Bluetooth connection at a time: while the bridge holds it, the phone app
// can't connect (pauseFor() lets go for a while).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "wattcycle_proto.h"

namespace wattcycle {

constexpr int MAX_PACKS = 4;

enum class Link { Looking, Connecting, Connected, Reading, Paused };
enum class Kind : uint8_t { Unknown, WattCycle, Jbd };
/** "WattCycle", "JBD", "Roamer" (a JBD whose name says Roamer), "battery". */
const char* kindName(Kind k, const char* name);

struct PackState {
  char addr[18] = "";       // "aa:bb:cc:dd:ee:ff"
  char name[24] = "";       // what it calls itself ("XDZN_001_EF2F")
  int rssi = 0;             // dBm, last seen
  Link link = Link::Looking;
  Kind kind = Kind::Unknown;  // the kind heard in its advert, then the one found once connected
  uint32_t updatedMs = 0;   // millis() of the last good reading (0 = none yet)
  Reading r;
  Warnings w;
  Product p;
  char problem[128] = "";    // why it isn't reading, in plain words
};

struct Seen {
  char addr[18];
  char name[24];
  int rssi;
  Kind kind;
};

/** Start Bluetooth and the reader task. Call after net::begin() (needs NVS). */
void begin();
/** The saved batteries, in the saved order. Returns how many. */
int packs(PackState* out, int max);
/** Batteries heard recently, strongest first (for the phone page). */
std::vector<Seen> nearby();
/** Let go of the batteries for this long (so the battery's phone app can connect); 0 = carry on now. */
void pauseFor(uint32_t ms);
/** Milliseconds left of a pause, 0 = reading. */
uint32_t pausedMs();
/** A reading this old or older is not passed on. */
constexpr uint32_t STALE_MS = 60000;

}  // namespace wattcycle
