// Bluetooth thermometers (Govee, Inkbird): reading their adverts (portable, also built on the PC
// by tools/test_wattcycle.sh). They don't need a connection: they shout their temperature,
// humidity and battery in their Bluetooth adverts every second or few.
//
// Inkbird IBS-TH2 (name "tps") and IBS-TH (name "sps"), from Bluetooth-Devices/inkbird-ble (MIT,
// no code copied): 9 bytes of manufacturer data where the "company id" is really the
// temperature: int16 x100 at 0, uint16 humidity x100 at 2 (0 or 0xFFFF = no humidity sensor,
// the temperature-only IBS-TH2), battery % at 7. Only the name tells it is an Inkbird.
//
// Govee, from Bluetooth-Devices/govee-ble (MIT, no code copied). Manufacturer data as it comes
// over the air, company id (2 bytes, low first) included:
//   0xEC88, 6 bytes:  H5072, H5075, H5129: packed temperature/humidity at 1..3, battery at 4
//   0x0001, 6 bytes:  H5100, H5101, H5102, H5103, H5104, H5105, H5110, H5174, H5177, GV5179: packed at 2..4, battery at 5
//   0x0001, 9 bytes:  H5178 (the main unit, sensor 0 at byte 2): packed at 3..5, battery at 6
//   0xEC88, 7 bytes:  H5074: int16 temperature x100 at 1, uint16 humidity x100 at 3, battery at 5
//   0xEC88, 9 bytes:  H5051, H5052, H5071: same as the H5074
//   0x8801, 9 bytes:  H5179: same, from byte 4
// "Packed": three bytes, big end first; the top bit means below zero; the rest is
// temperature x 10000 + humidity x 10. The battery byte's top bit means a sensor error.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace thermo {

struct Reading {
  bool ok = false;
  float tempC = 0, humidity = 0;  // humidity NAN = the sensor has none
  int battery = -1;  // %, -1 = not known
};

/** One Govee manufacturer-data field (company id first). ok = false when it isn't a Govee thermometer. */
Reading parseMfg(const uint8_t* mfg, size_t len);

/** One Inkbird manufacturer-data field (from a device called "tps" or "sps"). */
Reading parseInkbird(const uint8_t* mfg, size_t len);

/** A whole advert or scan response: its name (if any, into name) and a reading (if any).
    knownName = the name heard earlier from the same device (some send it in another packet). */
Reading parseAdvert(const uint8_t* adv, size_t len, char* name, size_t nameSize, const char* knownName = "");

/** Whether an advertised name is a thermometer we read ("GVH5075_2762", "Govee_H5179_3CD5", "GV5179_6319", "tps", "sps"). */
bool isThermoName(const char* name);
bool isInkbirdName(const char* name);

/** The model from the name ("H5075", "IBS-TH2"), "" when it can't tell. */
std::string modelOf(const char* name);
/** "Govee" or "Inkbird". */
const char* brandOf(const char* name);

/** Which Victron temperature type a sensor is shown as (dbus-mqtt-devices allows 0..2). */
enum Type { TYPE_BATTERY = 0, TYPE_FRIDGE = 1, TYPE_GENERIC = 2 };

/** A sensor chosen on the phone page. */
struct Saved {
  std::string addr;  // "aa:bb:cc:dd:ee:ff"
  std::string name;  // shown on the GX ("Fridge")
  int type = TYPE_GENERIC;
};

constexpr int MAX_SENSORS = 6;

/** The setting is "aa:bb:cc:dd:ee:ff=Name=type;..." (net.h Settings::thermometers). */
std::vector<Saved> parseSaved(const std::string& s);
std::string formatSaved(const std::vector<Saved>& v);
/** A name with the setting's separators taken out, at most 20 characters. */
std::string cleanName(const std::string& s);

}  // namespace thermo
