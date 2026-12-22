// Reads a Victron system from its GX device (Cerbo GX, Ekrano, Venus GX, a Raspberry Pi
// running Venus OS...) over MQTT: on the local network, or from anywhere through Victron's
// VRM MQTT servers (Settings::link; see victron.cpp).
//
// On the GX device: Settings > Integrations > MQTT access (older versions: Settings >
// Services > MQTT on LAN). From Venus OS 3.50, Settings > General > Local network security
// must allow it ("Unsecured", or "Weak" with the GX password entered on the phone page).
//
// How it works (Victron's dbus-flashmq): every value on the GX's D-Bus is published as
//   N/<portal id>/<service>/<instance>/<path>   payload {"value": ...}
// The GX only publishes while a client sends R/<portal id>/keepalive at least every 60 s.
// It always announces N/<portal id>/system/0/Serial, which is how the portal id is found.
#pragma once

#include <string>

#include "model.h"

namespace victron {
/** Start the MQTT task. It follows the settings (GX address, login, portal id, demo). */
void begin();
/** For the phone page and the Connection page: "connected", "connecting to 192.168.1.20...", "wrong password". */
std::string status();
/** Connected to the GX device's MQTT broker. */
bool connected();
/** Messages received in the last minute (shows the data is flowing). */
int messagesPerMinute();
/** Ask the GX to change a value: publishes W/<portal id>/<path> {"value": v}, where path is
 *  "<service>/<instance>/<D-Bus path>" (e.g. a Switch::path). Through VRM the access token
 *  needs "Full Control". False when not connected. */
bool write(const char* path, float value);
/** Disconnect from the GX device while a firmware update downloads (frees memory and the
 *  network for it); false connects again. */
void pause(bool on);
/** The screen is asleep: stop the GX's stream (hundreds of messages a minute) and take one full
 *  snapshot every 4 minutes instead; false streams again at once. Saves the knob's battery and VRM data. */
void quiet(bool on);
/** Battery bridge only: what the AC charging times are doing now, in words (bridge.cpp). */
std::string chargeStatus();

// ---- the parts below are plain C++ so the PC test (sim/) can use them --------------

/** Latest value of each D-Bus path we follow, keyed by "<service>/<instance>/<path>". */
class Store {
 public:
  explicit Store(int capacity = 320);
  ~Store();
  /** Remember one message. topic = "<service>/<instance>/<path>"; payload = the JSON text (may be empty). */
  void put(const char* topic, int topicLen, const char* payload, int payloadLen, uint32_t nowMs);
  /** Forget everything (new GX device). */
  void clear();
  /** Forget values not refreshed for `maxAgeMs` (devices that were removed). */
  void expire(uint32_t nowMs, uint32_t maxAgeMs);
  /** Fill `out` from what is known. Doesn't touch ok/updatedMs/error. */
  void compose(Live& out) const;

  float num(const char* key) const;
  const char* str(const char* key) const;
  int count() const { return used; }

 private:
  struct Entry {
    char key[72];
    char str[30];
    float num;
    uint32_t ms;
  };
  Entry* e;
  int cap, used = 0;
  uint32_t clock = 0;  // the latest time put() or expire() was given
  // Temperature sensors seen lately: one that drops out for a moment (a null, or the battery bridge
  // re-registering after a Wi-Fi blip) keeps its place with its last reading for a while, so the
  // Sensors page doesn't jump between 3 gauges and 2 and back ("shakes up and down", 2026-12-15).
  struct HeldTemp {
    int inst;
    TempSensor t;
    uint32_t ms;
  };
  static constexpr int HELD_MAX = 8;
  static constexpr uint32_t TEMP_HOLD_MS = 3 * 60 * 1000;
  mutable HeldTemp held[HELD_MAX];
  mutable int nHeld = 0;
  int find(const char* key) const;
  /** Live::packs from the battery services that are single packs with their own BMS. */
  void composePacks(Live& o) const;
  /** Instance numbers seen for a service, e.g. all "solarcharger/<n>/...". */
  int instances(const char* service, int* out, int max) const;
  float numOf(const char* service, int inst, const char* path) const;
  const char* strOf(const char* service, int inst, const char* path) const;
};

/** {"value": 12.5} -> 12.5; {"value": null} / empty -> NAN. Strings go to `s` (may be null). */
float parseValue(const char* payload, int len, char* s, int sLen);

/** The topics to follow, after "N/<portal id>/". */
extern const char* const TOPICS[];
}  // namespace victron

/** Simulated system for demo mode: a caravan or boat with solar, shore power, tanks. */
void demoFill(Live& out);
/** Demo mode: two WattCycle packs that follow out.soc and out.battA. */
void demoPacks(Live& out);
/** Demo mode: switch one of the made-up switches. */
void demoSwitch(const char* path, float value);
