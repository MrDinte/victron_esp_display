// Live readings from the Victron system, shared between the MQTT task and the screen.
//
// Power is in kW (like the history code), with the same signs everywhere:
//   acIn     + taking power from the grid / shore / generator, - feeding back
//   battery  + charging, - discharging
#pragma once

#include "compat.h"

static constexpr int MAX_MPPT = 4;
static constexpr int MAX_TANKS = 6;
static constexpr int MAX_TEMPS = 4;
static constexpr int MAX_SWITCHES = 6;
static constexpr int MAX_PACKS = 4;
static constexpr int MAX_CELLS = 8;
static constexpr int SOLAR_DAYS = 14;  // each charger's daily yield kept for the Solar page's chart

/** A solar charger (MPPT) or a PV inverter. */
struct SolarCharger {
  char name[28] = "";
  float kw = NAN;          // output power
  float pvV = NAN;         // panel voltage
  float todayKWh = NAN;    // yield today
  int state = -1;          // charger state (0 off, 3 bulk, 4 absorption, 5 float...)
  float days[SOLAR_DAYS] = {NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN};  // kWh a day, [0] today
  bool pvInverter = false;           // a PV inverter: none of the below
  // the charger's own page (solar chargers only; NAN / -1 = not sent)
  float battV = NAN, battA = NAN;   // what it puts into the battery
  float tempC = NAN;                // Dc/0/Temperature: only a few (VE.Can) models send one
  int error = -1;                   // ErrorCode, 0 = no problem (chargerError() in words)
  int mpp = -1;                     // MppOperationMode: 0 off, 1 voltage/current limited, 2 tracking
  int load = -1;                    // load output 0 off / 1 on (-1 = the model has none)
  float loadA = NAN;
  float maxW = NAN, maxPvV = NAN, minBattV = NAN, maxBattV = NAN;  // today
  float minBulk = NAN, minAbs = NAN, minFloat = NAN;              // minutes in each stage today
  float totalKWh = NAN;             // made since it was new (or last reset)
  int trackers = 0;                 // panel inputs, when more than one
  float trkV[4] = {NAN, NAN, NAN, NAN}, trkW[4] = {NAN, NAN, NAN, NAN};
};

/** A solar charger's error code in words ("" for none). */
const char* chargerError(int code);

struct Tank {
  char name[24] = "";
  int fluid = 0;           // 0 fuel, 1 fresh water, 2 waste water, 3 live well, 4 oil, 5 black water, 6 petrol, 7 diesel...
  float level = NAN;       // %
  float capacity = NAN;    // m3
  float remaining = NAN;   // m3
};

struct TempSensor {
  char name[24] = "";
  float c = NAN;
  float humidity = NAN;    // % (Ruuvi and similar), NAN when the sensor has none
  float pressure = NAN;    // hPa (Ruuvi)
  int type = 0;            // 0 battery, 1 fridge, 2 generic, 3 room, 4 outdoor, 5 water heater, 6 freezer
};

/** Something the screen can switch: a GX relay set to Manual, or a switch output
 *  (Energy Solutions SmartSwitch, GX IO-Extender) on Venus OS 3.50+. */
struct Switch {
  char name[32] = "";
  char path[72] = "";      // "<service>/<instance>/<path>": written as W/<portal id>/<path> {"value": 0|1}
  int state = -1;          // 1 on, 0 off, -1 unknown
  bool momentary = false;  // on only while held
};

/** One battery with its own BMS: a WattCycle read by the VicTouch battery bridge (DeviceName
 *  "vtbridge_...:b1"), or any battery service on the GX that publishes cell voltages. */
struct Pack {
  char name[24] = "";
  float soc = NAN, soh = NAN;   // %
  float v = NAN, a = NAN;       // volts, amps (+ charging)
  float remainAh = NAN, fullAh = NAN;
  float ttgMin = NAN;           // time to go, minutes
  int cycles = -1;
  int cells = 0;
  float cellV[MAX_CELLS] = {NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN};
  uint8_t balancing = 0;        // a bit per cell that is being balanced
  float mosC = NAN;             // BMS switch (MOSFET) temperature
  float cellC[2] = {NAN, NAN};  // cell temperature sensors
  char alarm[32] = "";          // the worst BMS warning or protection, in words
  int alarmLevel = 0;           // 1 warning, 2 alarm (protection on)
};

/** Where the inverter/charger's AC input comes from (com.victronenergy.system /Ac/ActiveIn/Source). */
enum AcSource { SRC_NONE = 0, SRC_GRID = 1, SRC_GENSET = 2, SRC_SHORE = 3, SRC_INVERTING = 240 };

struct Live {
  bool ok = false;           // a recent reading from the GX device
  bool demo = false;         // simulated data
  uint32_t updatedMs = 0;    // millis() of the last message from the GX device
  char error[120] = "";      // the last problem, in plain words
  char portal[16] = "";      // the GX device's VRM portal id (from MQTT)

  // ---- power now, kW
  float solar = 0;           // all solar: MPPTs + PV inverters
  float acIn = 0;            // grid / shore / generator (sum of phases)
  float acLoad = 0;          // AC consumption (sum of phases)
  float dcLoad = NAN;        // DC system loads (NAN when the system doesn't know)
  float battery = 0;         // + charging, - discharging
  float house = 0;           // all loads: acLoad + dcLoad (for history)

  // ---- battery (system/0/Dc/Battery, or the battery monitor)
  float soc = NAN;           // %
  float battV = NAN;
  float battA = NAN;         // + charging
  float battTemp = NAN;      // C
  float ttgMin = NAN;        // time to go, minutes (NAN when charging / unknown)
  float consumedAh = NAN;    // since last full (negative, as Victron shows it)
  float capacityAh = NAN;    // battery capacity, when the monitor reports it
  char battName[28] = "";

  // ---- solar
  float solarToday = NAN;    // kWh, from the chargers' own daily history
  float solarYesterday = NAN;
  int nMppt = 0;
  SolarCharger mppt[MAX_MPPT];

  // ---- inverter/charger and AC input
  int acSource = SRC_NONE;   // AcSource
  int acInType = SRC_NONE;   // what AC input 1 is wired to (GX setting): grid, generator or shore
  bool acConnected = false;  // AC input present
  float acInV = NAN, acInHz = NAN, acInA = NAN;
  float acInLimit = NAN;     // input current limit, A
  float acOutV = NAN, acOutHz = NAN;
  int sysState = -1;         // system/0/SystemState/State
  int invMode = -1;          // 1 charger only, 2 inverter only, 3 on, 4 off
  char invName[28] = "";

  // ---- tanks and temperatures
  int nTanks = 0;
  Tank tanks[MAX_TANKS];
  int nTemps = 0;
  TempSensor temps[MAX_TEMPS];

  // ---- relays and switches the screen can turn on and off
  int nSwitches = 0;
  Switch switches[MAX_SWITCHES];

  // ---- batteries with their own BMS (WattCycle through the battery bridge), one per pack
  int nPacks = 0;
  Pack packs[MAX_PACKS];

  // ---- warnings: "Low battery", "Inverter overload"...; alarmLevel 1 warning, 2 alarm
  char alarm[64] = "";
  int alarmLevel = 0;
};

/** Resets to "nothing known". Copies from a static blank, so no 1.6 KB temporary lands on a small task stack. */
inline void clearLive(Live& l) {
  static const Live blank{};
  l = blank;
}

/** Minutes until the battery is full at the current charge current: the Ah still to go in (battery size
 *  x what's missing, or the Ah used when the size isn't known) / the amps going in. NAN when not charging
 *  or unknown. A rough guide: the charger tapers off near full, so the last few % take longer. */
inline float timeToFullMin(const Live& l) {
  if (std::isnan(l.soc) || std::isnan(l.battA) || l.battA < 0.5f || l.soc >= 99.5f) return NAN;
  float cap = l.capacityAh;
  if (!(cap > 0)) {
    cap = 0;
    for (int i = 0; i < l.nPacks; i++)
      if (l.packs[i].fullAh > 0) cap += l.packs[i].fullAh;
  }
  float need = NAN;
  if (cap > 0) need = cap * (100 - l.soc) / 100;
  else if (l.consumedAh < -0.1f) need = -l.consumedAh;
  if (!(need > 0)) return NAN;
  const float m = need / l.battA * 60;
  return m < 60 * 24 * 14 ? m : NAN;
}

/** Thread-safe copy of the latest readings. */
Live liveGet();
void liveSet(const Live& v);

/** Plain words for Victron's charger/system states ("Bulk", "Float", "Inverting"...). */
const char* stateName(int state);
/** "Shore", "Grid", "Generator", or "AC in" (the GX's own names; the screen says "AC" unless set otherwise). */
const char* sourceName(int source);
/** "Fresh water", "Waste water", "Diesel"... */
const char* fluidName(int fluid);
