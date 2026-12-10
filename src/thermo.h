// VicTouch battery bridge: Bluetooth thermometers (Govee, Inkbird) heard nearby (thermo_proto.h decodes them).
// wattcycle.cpp's Bluetooth scan hands every advert to heard(); bridge.cpp sends the chosen
// sensors (Settings::thermometers) to the GX as temperature sensors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "thermo_proto.h"

namespace thermo {

struct Sensor {
  char addr[18] = "";     // "a4:c1:38:dd:db:f8"
  char name[24] = "";     // what it calls itself ("GVH5075_DBF8", "tps")
  int rssi = 0;
  float tempC = 0, humidity = 0;
  int battery = -1;
  uint32_t updatedMs = 0;  // millis() of the last reading (0 = none yet)
  uint32_t heardMs = 0;
};

/** One advert or scan response (from the Bluetooth scan). */
void heard(const char* addr, int rssi, const uint8_t* adv, size_t len);
/** Thermometers with a reading, strongest first. */
std::vector<Sensor> list();
/** The sensor with this address, if it has been heard. */
bool find(const char* addr, Sensor& out);
/** A reading this old or older is not passed on (they send every few seconds; the bridge listens every 30 s or so). */
constexpr uint32_t STALE_MS = 5 * 60000;

}  // namespace thermo
