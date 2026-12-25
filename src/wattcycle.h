// VicTouch battery bridge: reads WattCycle and JBD (Roamer, Xiaoxiang...) batteries over Bluetooth
// (NimBLE, as a central).
//
// The batteries to read are in Settings::packAddrs ("aa:bb:cc:dd:ee:ff=j,..."; =w WattCycle, =j JBD, nothing =
// find out). The phone page lists every named Bluetooth device heard, so any can be chosen with its type. While
// fewer than Settings::packCount are saved, the bridge also picks the strongest batteries it recognises (WattCycle:
// names starting XDZN or WT; JBD: service FF00/FA00 advertised, or names starting SP/DP + digit, JBD, xiaoxiang,
// Roam) and saves them, so it keeps to the same batteries from then on, not a neighbour's.
// Unless chosen, the kind shows once connected (FFF1/FFF2 = WattCycle, FF01/FF02 = JBD, FA01/FA02 = Basen: Roamer
// SMART2/3); a battery chosen as JBD or Basen without its usual characteristics is tried on its first notify and
// write ones. Each battery is asked for its readings every 5 seconds over its own connection.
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
enum class Kind : uint8_t { Unknown, WattCycle, Jbd, Basen };
/** "WattCycle", "JBD", "Basen", "Roamer" (a JBD or Basen whose name says Roam), "battery". */
const char* kindName(Kind k, const char* name);

struct PackState {
  char addr[18] = "";       // "aa:bb:cc:dd:ee:ff"
  char name[24] = "";       // what it calls itself ("XDZN_001_EF2F")
  int rssi = 0;             // dBm, last seen
  Link link = Link::Looking;
  Kind kind = Kind::Unknown;  // the kind heard in its advert, then the one found once connected
  Kind chosen = Kind::Unknown;  // the type picked on the phone page (Unknown = find out)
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

/** One saved battery: its address and the type chosen for it. */
struct Wanted {
  std::string addr;
  Kind kind = Kind::Unknown;
};
/** "aa:bb:cc:dd:ee:ff=j,..." -> the valid entries, in order (lower case). */
std::vector<Wanted> parseWanted(const std::string& s);
/** The other way round. */
std::string joinWanted(const std::vector<Wanted>& v);

/** Start Bluetooth and the reader task. Call after net::begin() (needs NVS). */
void begin();
/** The saved batteries, in the saved order. Returns how many. */
int packs(PackState* out, int max);
/** Batteries, and other named Bluetooth devices (kind Unknown), heard recently, strongest first (for the phone page). */
std::vector<Seen> nearby();
/** Seconds since the last look round ended (-1 = none yet). */
int lastLookAgoS();

/** Let go of the batteries for this long (so the battery's phone app can connect); 0 = carry on now. */
void pauseFor(uint32_t ms);
/** Milliseconds left of a pause, 0 = reading. */
uint32_t pausedMs();
/** A reading this old or older is not passed on. */
constexpr uint32_t STALE_MS = 60000;

}  // namespace wattcycle
