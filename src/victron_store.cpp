// The Victron values we follow and how they become the screen's readings (Live).
// Plain C++ with no ESP-IDF calls, so the PC renderer in sim/ can use it too.
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "victron.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

// ---- words for Victron's numbers ---------------------------------------------------
const char* chargerError(int code) {
  switch (code) {
    case -1: case 0: return "";
    case 1: return "Battery too hot";
    case 2: return "Battery voltage too high";
    case 3: case 4: return "Battery temperature sensor wired wrong";
    case 5: return "Battery temperature sensor lost";
    case 6: case 7: return "Battery voltage sense wired wrong";
    case 8: return "Battery voltage sense lost";
    case 11: return "Battery voltage ripple too high";
    case 14: return "Battery too cold to charge";
    case 17: return "Charger too hot";
    case 18: return "Charger over current";
    case 19: return "Charger current reversed";
    case 20: return "Bulk time limit reached";
    case 21: return "Current sensor fault";
    case 26: return "Terminals too hot";
    case 28: return "Power stage fault";
    case 33: return "Panel voltage too high";
    case 34: return "Panel current too high";
    case 38: case 39: return "Panels shut off (battery voltage)";
    case 65: case 66: case 68: return "Lost touch with the other chargers";
    case 67: return "Lost touch with the BMS";
    case 116: case 117: case 119: return "Settings or firmware fault";
    default: return "Charger fault";
  }
}

const char* stateName(int s) {
  switch (s) {
    case 0: return "Off";
    case 1: return "Low power";
    case 2: return "Fault";
    case 3: return "Bulk";
    case 4: return "Absorption";
    case 5: return "Float";
    case 6: return "Storage";
    case 7: return "Equalise";
    case 8: return "Passthru";
    case 9: return "Inverting";
    case 10: return "Power assist";
    case 11: return "Power supply";
    case 244: return "Sustain";
    case 245: return "Starting up";
    case 246: return "Repeated absorption";
    case 247: return "Recondition";
    case 248: return "BatterySafe";
    case 250: return "Blocked";
    case 251: return "Test";
    case 252: return "External control";
    case 256: return "Discharging";
    case 257: return "Sustain";
    case 258: return "Recharge";
    case 259: return "Scheduled charge";
    default: return s < 0 ? "" : "Unknown";
  }
}

const char* sourceName(int s) {
  switch (s) {
    case SRC_GRID: return "Grid";
    case SRC_GENSET: return "Generator";
    case SRC_SHORE: return "Shore";
    default: return "AC in";
  }
}

const char* fluidName(int f) {
  static const char* const N[] = {"Fuel", "Fresh water", "Waste water", "Live well", "Oil", "Black water", "Petrol", "Diesel",
                                  "LPG", "LNG", "Hydraulic oil", "Raw water"};
  return f >= 0 && f < (int)(sizeof N / sizeof N[0]) ? N[f] : "Tank";
}

namespace victron {

// After "N/<portal id>/". Narrow on purpose: a big system publishes thousands of paths.
const char* const TOPICS[] = {
    "system/0/Serial",
    "system/0/Dc/Battery/+",
    "system/0/Dc/Pv/Power",
    "system/0/Dc/System/Power",
    "system/0/Ac/Consumption/+/Power",
    "system/0/Ac/Grid/+/Power",
    "system/0/Ac/Genset/+/Power",
    "system/0/Ac/ActiveIn/Source",
    "settings/0/Settings/SystemSetup/AcInput1",
    "system/0/Ac/PvOnGrid/+/Power",
    "system/0/Ac/PvOnOutput/+/Power",
    "system/0/Ac/PvOnGenset/+/Power",
    "system/0/SystemState/State",
    "battery/+/ProductName",
    "battery/+/CustomName",
    "battery/+/Capacity",
    "battery/+/InstalledCapacity",
    "battery/+/Alarms/+",
    // batteries with their own BMS (WattCycle through the VicTouch battery bridge, serial-battery drivers)
    "battery/+/DeviceName",
    "battery/+/Soc",
    "battery/+/Soh",
    "battery/+/Dc/0/+",
    "battery/+/TimeToGo",
    "battery/+/History/ChargeCycles",
    "battery/+/Voltages/+",
    "battery/+/Balances/+",
    "battery/+/System/+",
    "solarcharger/+/Yield/Power",
    "solarcharger/+/State",
    "solarcharger/+/Pv/V",
    // a charger's own page
    "solarcharger/+/Dc/0/Voltage",
    "solarcharger/+/Dc/0/Current",
    "solarcharger/+/Dc/0/Temperature",
    "solarcharger/+/ErrorCode",
    "solarcharger/+/MppOperationMode",
    "solarcharger/+/Load/State",
    "solarcharger/+/Load/I",
    "solarcharger/+/Yield/User",
    "solarcharger/+/NrOfTrackers",
    "solarcharger/+/Pv/+/V",
    "solarcharger/+/Pv/+/P",
    "solarcharger/+/History/Daily/0/MaxPower",
    "solarcharger/+/History/Daily/0/MaxPvVoltage",
    "solarcharger/+/History/Daily/0/MinBatteryVoltage",
    "solarcharger/+/History/Daily/0/MaxBatteryVoltage",
    "solarcharger/+/History/Daily/0/TimeInBulk",
    "solarcharger/+/History/Daily/0/TimeInAbsorption",
    "solarcharger/+/History/Daily/0/TimeInFloat",
    // each charger keeps its daily yield: 14 days for the Solar page (SOLAR_DAYS)
    "solarcharger/+/History/Daily/0/Yield",
    "solarcharger/+/History/Daily/1/Yield",
    "solarcharger/+/History/Daily/2/Yield",
    "solarcharger/+/History/Daily/3/Yield",
    "solarcharger/+/History/Daily/4/Yield",
    "solarcharger/+/History/Daily/5/Yield",
    "solarcharger/+/History/Daily/6/Yield",
    "solarcharger/+/History/Daily/7/Yield",
    "solarcharger/+/History/Daily/8/Yield",
    "solarcharger/+/History/Daily/9/Yield",
    "solarcharger/+/History/Daily/10/Yield",
    "solarcharger/+/History/Daily/11/Yield",
    "solarcharger/+/History/Daily/12/Yield",
    "solarcharger/+/History/Daily/13/Yield",
    "solarcharger/+/ProductName",
    "solarcharger/+/CustomName",
    "pvinverter/+/Ac/Power",
    "pvinverter/+/ProductName",
    "pvinverter/+/CustomName",
    "vebus/+/Mode",
    "vebus/+/State",
    "vebus/+/ProductName",
    "vebus/+/CustomName",
    "vebus/+/Ac/ActiveIn/Connected",
    "vebus/+/Ac/ActiveIn/CurrentLimit",
    "vebus/+/Ac/ActiveIn/L1/+",
    "vebus/+/Ac/Out/L1/+",
    "vebus/+/Alarms/+",
    "multi/+/Mode",
    "multi/+/State",
    "multi/+/ProductName",
    "multi/+/CustomName",
    "multi/+/Ac/In/1/CurrentLimit",
    "multi/+/Ac/In/1/L1/+",
    "multi/+/Ac/Out/L1/+",
    "multi/+/Alarms/+",
    "inverter/+/Mode",
    "inverter/+/State",
    "inverter/+/ProductName",
    "inverter/+/CustomName",
    "inverter/+/Ac/Out/L1/+",
    "inverter/+/Alarms/+",
    "tank/+/Level",
    "tank/+/FluidType",
    "tank/+/CustomName",
    "tank/+/Capacity",
    "tank/+/Remaining",
    "tank/+/Status",
    "temperature/+/Temperature",
    "temperature/+/Humidity",
    "temperature/+/TemperatureType",
    "temperature/+/CustomName",
    "temperature/+/ProductName",
    "temperature/+/Pressure",
    // relays (switched only when their function on the GX is Manual) and switch outputs
    "system/0/Relay/0/State",
    "system/0/Relay/1/State",
    "settings/0/Settings/Relay/Function",
    "settings/0/Settings/Relay/1/Function",
    "switch/+/SwitchableOutput/+/State",
    "switch/+/SwitchableOutput/+/Name",
    "switch/+/SwitchableOutput/+/Settings/CustomName",
    "switch/+/SwitchableOutput/+/Settings/Type",
    nullptr,
};

// ---- JSON value -------------------------------------------------------------------------
float parseValue(const char* p, int len, char* s, int sLen) {
  if (s && sLen) s[0] = 0;
  if (!p || len <= 0) return NAN;
  // find "value" then the ':' after it
  const char* end = p + len;
  const char* k = nullptr;
  for (const char* q = p; q + 7 <= end; q++)
    if (!memcmp(q, "\"value\"", 7)) { k = q + 7; break; }
  if (!k) return NAN;
  while (k < end && (*k == ' ' || *k == ':')) k++;
  if (k >= end) return NAN;
  if (*k == '"') {
    k++;
    int n = 0;
    while (k < end && *k != '"' && s && n < sLen - 1) {
      if (*k == '\\' && k + 1 < end) k++;
      s[n++] = *k++;
    }
    if (s) s[n] = 0;
    return NAN;
  }
  if (*k == 'n') return NAN;  // null
  if (*k == 't') return 1;    // true
  if (*k == 'f') return 0;    // false
  if (*k == '[' || *k == '{') return NAN;
  char buf[32];
  int n = 0;
  while (k < end && n < 31 && (strchr("0123456789+-.eE", *k))) buf[n++] = *k++;
  buf[n] = 0;
  if (!n) return NAN;
  return strtof(buf, nullptr);
}

// ---- the store ----------------------------------------------------------------------------
Store::Store(int capacity) : cap(capacity) {
#ifdef ESP_PLATFORM
  // keep internal RAM for the screen: this goes in PSRAM
  e = (Entry*)heap_caps_calloc(cap, sizeof(Entry), MALLOC_CAP_SPIRAM);
  if (!e) e = (Entry*)calloc(cap, sizeof(Entry));
#else
  e = (Entry*)calloc(cap, sizeof(Entry));
#endif
  if (!e) cap = 0;
}

Store::~Store() { free(e); }

void Store::clear() { used = 0; nHeld = 0; }

int Store::find(const char* key) const {
  for (int i = 0; i < used; i++)
    if (!strcmp(e[i].key, key)) return i;
  return -1;
}

void Store::put(const char* topic, int tlen, const char* payload, int plen, uint32_t now) {
  char key[sizeof e[0].key];
  if (tlen <= 0 || tlen >= (int)sizeof key) return;
  memcpy(key, topic, tlen);
  key[tlen] = 0;
  int i = find(key);
  if (plen <= 0) {
    // empty payload: the device has gone
    if (i >= 0) e[i] = e[--used];
    return;
  }
  if (i < 0) {
    if (used >= cap) return;
    i = used++;
    memcpy(e[i].key, key, tlen + 1);
  }
  e[i].num = parseValue(payload, plen, e[i].str, sizeof e[i].str);
  e[i].ms = now;
  clock = now;
}

void Store::expire(uint32_t now, uint32_t maxAge) {
  clock = now;
  for (int i = 0; i < used;)
    if (now - e[i].ms > maxAge) e[i] = e[--used];
    else i++;
}

float Store::num(const char* key) const {
  const int i = find(key);
  return i < 0 ? NAN : e[i].num;
}

const char* Store::str(const char* key) const {
  const int i = find(key);
  return i < 0 ? "" : e[i].str;
}

int Store::instances(const char* service, int* out, int max) const {
  const size_t sl = strlen(service);
  int n = 0;
  for (int i = 0; i < used; i++) {
    if (strncmp(e[i].key, service, sl) || e[i].key[sl] != '/') continue;
    const int inst = atoi(e[i].key + sl + 1);
    bool seen = false;
    for (int k = 0; k < n; k++) seen = seen || out[k] == inst;
    if (seen || n >= max) continue;
    // keep them in order
    int k = n++;
    while (k > 0 && out[k - 1] > inst) out[k] = out[k - 1], k--;
    out[k] = inst;
  }
  return n;
}

float Store::numOf(const char* service, int inst, const char* path) const {
  char k[96];
  snprintf(k, sizeof k, "%s/%d/%s", service, inst, path);
  return num(k);
}

const char* Store::strOf(const char* service, int inst, const char* path) const {
  char k[96];
  snprintf(k, sizeof k, "%s/%d/%s", service, inst, path);
  return str(k);
}

static float sum3(const Store& s, const char* fmt, bool* any = nullptr) {
  float t = 0;
  bool got = false;
  for (int l = 1; l <= 3; l++) {
    char k[64];
    snprintf(k, sizeof k, fmt, l);
    const float v = s.num(k);
    if (!std::isnan(v)) t += v, got = true;
  }
  if (any) *any = got;
  return got ? t : NAN;
}

static float orZero(float v) { return std::isnan(v) ? 0 : v; }

/** Words for a battery alarm path (Alarms/<name>), and the order they matter in. */
static const char* const PACK_ALARMS[][2] = {
    {"InternalFailure", "BMS fault"},          {"HighCellVoltage", "Cell voltage high"},
    {"LowCellVoltage", "Cell voltage low"},    {"HighVoltage", "Voltage high"},
    {"LowVoltage", "Voltage low"},             {"HighChargeCurrent", "Charge current high"},
    {"HighDischargeCurrent", "Discharge current high"}, {"HighChargeTemperature", "Too hot to charge"},
    {"LowChargeTemperature", "Too cold to charge"}, {"HighTemperature", "Hot"},
    {"LowTemperature", "Cold"},                {"CellImbalance", "Cells out of balance"},
    {"LowSoc", "Low"},
};

void Store::composePacks(Live& o) const {
  o.nPacks = 0;
  int ids[8];
  const int n = instances("battery", ids, 8);
  struct Found { int id; char dn[40]; };
  Found f[MAX_PACKS];
  int nf = 0;
  for (int i = 0; i < n && nf < MAX_PACKS; i++) {
    const char* dn = strOf("battery", ids[i], "DeviceName");
    const bool bridge = !strncmp(dn, "vtbridge", 8);
    if (bridge && strstr(dn, ":bank")) continue;  // all the packs together: that's the battery monitor
    // other drivers: a battery with its own cell voltages (dbus-serialbattery and the like)
    if (!bridge && std::isnan(numOf("battery", ids[i], "Voltages/Cell1"))) continue;
    f[nf].id = ids[i];
    snprintf(f[nf].dn, sizeof f[nf].dn, "%s", dn);
    nf++;
  }
  // in the bridge's order (b1, b2...), then by instance
  for (int i = 1; i < nf; i++)  // (a few entries: insertion sort)
    for (int j = i; j > 0; j--) {
      const int c = strcmp(f[j - 1].dn, f[j].dn);
      if (c < 0 || (c == 0 && f[j - 1].id < f[j].id)) break;
      std::swap(f[j - 1], f[j]);
    }
  for (int i = 0; i < nf; i++) {
    Pack& p = o.packs[o.nPacks++];
    p = Pack();
    const int id = f[i].id;
    const char* nm = strOf("battery", id, "CustomName");
    if (!nm[0]) nm = strOf("battery", id, "ProductName");
    if (nm[0]) snprintf(p.name, sizeof p.name, "%s", nm);
    else snprintf(p.name, sizeof p.name, "Battery %d", i + 1);
    p.soc = numOf("battery", id, "Soc");
    p.soh = numOf("battery", id, "Soh");
    p.v = numOf("battery", id, "Dc/0/Voltage");
    p.a = numOf("battery", id, "Dc/0/Current");
    p.remainAh = numOf("battery", id, "Capacity");
    p.fullAh = numOf("battery", id, "InstalledCapacity");
    const float ttg = numOf("battery", id, "TimeToGo");
    p.ttgMin = ttg > 0 && ttg < 8640000 ? ttg / 60 : NAN;
    const float cyc = numOf("battery", id, "History/ChargeCycles");
    p.cycles = std::isnan(cyc) ? -1 : (int)cyc;
    p.mosC = numOf("battery", id, "System/MOSTemperature");
    p.cellC[0] = numOf("battery", id, "System/Temperature1");
    p.cellC[1] = numOf("battery", id, "System/Temperature2");
    if (std::isnan(p.cellC[0])) p.cellC[0] = numOf("battery", id, "Dc/0/Temperature");
    float nc = numOf("battery", id, "System/NrOfCellsPerBattery");
    char k[24];
    for (int c = 0; c < MAX_CELLS; c++) {
      snprintf(k, sizeof k, "Voltages/Cell%d", c + 1);
      p.cellV[c] = numOf("battery", id, k);
      if (!std::isnan(p.cellV[c]) && (std::isnan(nc) || nc < c + 1)) nc = c + 1;
      snprintf(k, sizeof k, "Balances/Cell%d", c + 1);
      if (numOf("battery", id, k) > 0.5f) p.balancing |= 1 << c;
    }
    p.cells = std::isnan(nc) ? 0 : std::min((int)nc, MAX_CELLS);
    for (const auto& a : PACK_ALARMS) {
      snprintf(k, sizeof k, "Alarms/%s", a[0]);
      const float v = numOf("battery", id, k);
      if (!std::isnan(v) && (int)v > p.alarmLevel) {
        p.alarmLevel = (int)v;
        snprintf(p.alarm, sizeof p.alarm, "%s", a[1]);
      }
    }
  }
}

void Store::compose(Live& o) const {
  // ---- battery
  o.soc = num("system/0/Dc/Battery/Soc");
  o.battV = num("system/0/Dc/Battery/Voltage");
  o.battA = num("system/0/Dc/Battery/Current");
  o.battTemp = num("system/0/Dc/Battery/Temperature");
  const float ttg = num("system/0/Dc/Battery/TimeToGo");  // seconds; null while charging
  o.ttgMin = ttg > 0 && ttg < 864000 * 10 ? ttg / 60 : NAN;
  o.consumedAh = num("system/0/Dc/Battery/ConsumedAmphours");
  float bw = num("system/0/Dc/Battery/Power");
  if (std::isnan(bw) && !std::isnan(o.battV) && !std::isnan(o.battA)) bw = o.battV * o.battA;
  o.battery = orZero(bw) / 1000;
  {
    int ids[8];
    const int n = instances("battery", ids, 8);
    o.battName[0] = 0;
    o.capacityAh = NAN;
    // the battery monitor: the first battery that isn't one of the bridge's single packs
    // (the bridge's "bank" counts: it is all the packs together)
    int pick = -1;
    for (int i = 0; i < n && pick < 0; i++) {
      const char* dn = strOf("battery", ids[i], "DeviceName");
      const bool bridgePack = !strncmp(dn, "vtbridge", 8) && !strstr(dn, ":bank");
      if (!bridgePack) pick = ids[i];
    }
    if (pick >= 0) {
      const char* nm = strOf("battery", pick, "CustomName");
      if (!nm[0]) nm = strOf("battery", pick, "ProductName");
      snprintf(o.battName, sizeof o.battName, "%s", nm);
      const bool bank = strstr(strOf("battery", pick, "DeviceName"), ":bank") != nullptr;
      // the bridge's Capacity is what is left (like serial-battery drivers); InstalledCapacity is the size
      o.capacityAh = bank ? numOf("battery", pick, "InstalledCapacity") : numOf("battery", pick, "Capacity");
      if (std::isnan(o.capacityAh)) o.capacityAh = numOf("battery", pick, "InstalledCapacity");
    }
    composePacks(o);
  }

  // ---- solar: chargers (DC) and PV inverters (AC)
  o.nMppt = 0;
  float today = 0, yday = 0, mpptW = 0;
  bool haveToday = false, haveYday = false;
  {
    int ids[8];
    const int n = instances("solarcharger", ids, 8);
    for (int i = 0; i < n; i++) {
      const float w = numOf("solarcharger", ids[i], "Yield/Power");
      const float t = numOf("solarcharger", ids[i], "History/Daily/0/Yield");
      const float y = numOf("solarcharger", ids[i], "History/Daily/1/Yield");
      mpptW += orZero(w);
      if (!std::isnan(t)) today += t, haveToday = true;
      if (!std::isnan(y)) yday += y, haveYday = true;
      if (o.nMppt >= MAX_MPPT) continue;
      SolarCharger& c = o.mppt[o.nMppt++];
      c = SolarCharger();
      const char* nm = strOf("solarcharger", ids[i], "CustomName");
      if (!nm[0]) nm = strOf("solarcharger", ids[i], "ProductName");
      if (nm[0]) snprintf(c.name, sizeof c.name, "%s", nm);
      else snprintf(c.name, sizeof c.name, "Solar charger %d", i + 1);
      c.kw = w / 1000;
      c.pvV = numOf("solarcharger", ids[i], "Pv/V");
      c.todayKWh = t;
      for (int d = 0; d < SOLAR_DAYS; d++) {
        char path[32];
        snprintf(path, sizeof path, "History/Daily/%d/Yield", d);
        c.days[d] = d == 0 ? t : d == 1 ? y : numOf("solarcharger", ids[i], path);
      }
      const float st = numOf("solarcharger", ids[i], "State");
      c.state = std::isnan(st) ? -1 : (int)st;
      // its own page
      auto cnum = [&](const char* path) { return numOf("solarcharger", ids[i], path); };
      auto ccode = [&](const char* path) { const float v = cnum(path); return std::isnan(v) ? -1 : (int)v; };
      c.battV = cnum("Dc/0/Voltage");
      c.battA = cnum("Dc/0/Current");
      c.tempC = cnum("Dc/0/Temperature");
      c.error = ccode("ErrorCode");
      c.mpp = ccode("MppOperationMode");
      if (c.mpp == 255) c.mpp = -1;  // "not available"
      c.load = ccode("Load/State");
      c.loadA = cnum("Load/I");
      c.totalKWh = cnum("Yield/User");
      c.maxW = cnum("History/Daily/0/MaxPower");
      c.maxPvV = cnum("History/Daily/0/MaxPvVoltage");
      c.minBattV = cnum("History/Daily/0/MinBatteryVoltage");
      c.maxBattV = cnum("History/Daily/0/MaxBatteryVoltage");
      c.minBulk = cnum("History/Daily/0/TimeInBulk");
      c.minAbs = cnum("History/Daily/0/TimeInAbsorption");
      c.minFloat = cnum("History/Daily/0/TimeInFloat");
      const float nt = cnum("NrOfTrackers");
      c.trackers = std::isnan(nt) || nt < 2 ? 0 : nt > 4 ? 4 : (int)nt;
      for (int k = 0; k < c.trackers; k++) {
        char path[16];
        snprintf(path, sizeof path, "Pv/%d/V", k);
        c.trkV[k] = cnum(path);
        snprintf(path, sizeof path, "Pv/%d/P", k);
        c.trkW[k] = cnum(path);
      }
    }
    const int m = instances("pvinverter", ids, 8);
    for (int i = 0; i < m && o.nMppt < MAX_MPPT; i++) {
      SolarCharger& c = o.mppt[o.nMppt++];
      c = SolarCharger();
      c.pvInverter = true;
      const char* nm = strOf("pvinverter", ids[i], "CustomName");
      if (!nm[0]) nm = strOf("pvinverter", ids[i], "ProductName");
      if (nm[0]) snprintf(c.name, sizeof c.name, "%s", nm);
      else snprintf(c.name, sizeof c.name, "PV inverter %d", i + 1);
      c.kw = numOf("pvinverter", ids[i], "Ac/Power") / 1000;
      c.pvV = NAN;
      c.todayKWh = NAN;
      c.state = -1;
      for (float& d : c.days) d = NAN;
    }
  }
  float dcPv = num("system/0/Dc/Pv/Power");
  if (std::isnan(dcPv)) dcPv = mpptW;
  const float acPv = orZero(sum3(*this, "system/0/Ac/PvOnGrid/L%d/Power")) + orZero(sum3(*this, "system/0/Ac/PvOnOutput/L%d/Power")) +
                     orZero(sum3(*this, "system/0/Ac/PvOnGenset/L%d/Power"));
  o.solar = (orZero(dcPv) + acPv) / 1000;
  o.solarToday = haveToday ? today : NAN;
  o.solarYesterday = haveYday ? yday : NAN;

  // ---- AC in, loads
  const float src = num("system/0/Ac/ActiveIn/Source");
  o.acSource = std::isnan(src) ? SRC_NONE : (int)src;
  const float type = num("settings/0/Settings/SystemSetup/AcInput1");  // 1 grid, 2 generator, 3 shore
  o.acInType = std::isnan(type) ? SRC_NONE : (int)type;
  o.acIn = (orZero(sum3(*this, "system/0/Ac/Grid/L%d/Power")) + orZero(sum3(*this, "system/0/Ac/Genset/L%d/Power"))) / 1000;
  o.acLoad = orZero(sum3(*this, "system/0/Ac/Consumption/L%d/Power")) / 1000;
  const float dc = num("system/0/Dc/System/Power");
  o.dcLoad = std::isnan(dc) ? NAN : dc / 1000;
  o.house = o.acLoad + (std::isnan(o.dcLoad) ? 0 : fmaxf(0, o.dcLoad));
  const float ss = num("system/0/SystemState/State");
  o.sysState = std::isnan(ss) ? -1 : (int)ss;

  // ---- inverter/charger: a MultiPlus/Quattro (vebus), a Multi RS (multi) or an inverter
  o.invMode = -1;
  o.invName[0] = 0;
  o.acInV = o.acInHz = o.acInA = o.acInLimit = o.acOutV = o.acOutHz = NAN;
  o.acConnected = o.acSource != SRC_NONE && o.acSource != SRC_INVERTING;
  {
    int ids[2];
    const char* svc = nullptr;
    for (const char* s : {"vebus", "multi", "inverter"})
      if (!svc && instances(s, ids, 2)) svc = s;
    if (svc) {
      const int i = ids[0];
      const char* nm = strOf(svc, i, "CustomName");
      if (!nm[0]) nm = strOf(svc, i, "ProductName");
      snprintf(o.invName, sizeof o.invName, "%s", nm[0] ? nm : "Inverter");
      const float md = numOf(svc, i, "Mode");
      o.invMode = std::isnan(md) ? -1 : (int)md;
      if (!strcmp(svc, "multi")) {
        o.acInV = numOf(svc, i, "Ac/In/1/L1/V");
        o.acInHz = numOf(svc, i, "Ac/In/1/L1/F");
        o.acInA = numOf(svc, i, "Ac/In/1/L1/I");
        o.acInLimit = numOf(svc, i, "Ac/In/1/CurrentLimit");
      } else {
        o.acInV = numOf(svc, i, "Ac/ActiveIn/L1/V");
        o.acInHz = numOf(svc, i, "Ac/ActiveIn/L1/F");
        o.acInA = numOf(svc, i, "Ac/ActiveIn/L1/I");
        o.acInLimit = numOf(svc, i, "Ac/ActiveIn/CurrentLimit");
        const float con = numOf(svc, i, "Ac/ActiveIn/Connected");
        if (!std::isnan(con)) o.acConnected = con > 0.5f;
      }
      o.acOutV = numOf(svc, i, "Ac/Out/L1/V");
      o.acOutHz = numOf(svc, i, "Ac/Out/L1/F");
      if (o.sysState < 0) {
        const float st = numOf(svc, i, "State");
        o.sysState = std::isnan(st) ? -1 : (int)st;
      }
    }
  }

  // ---- tanks
  o.nTanks = 0;
  {
    int ids[MAX_TANKS];
    const int n = instances("tank", ids, MAX_TANKS);
    for (int i = 0; i < n; i++) {
      Tank& t = o.tanks[o.nTanks++];
      const float ft = numOf("tank", ids[i], "FluidType");
      t.fluid = std::isnan(ft) ? 0 : (int)ft;
      const char* nm = strOf("tank", ids[i], "CustomName");
      snprintf(t.name, sizeof t.name, "%s", nm[0] ? nm : fluidName(t.fluid));
      const float status = numOf("tank", ids[i], "Status");
      t.level = !std::isnan(status) && status > 0.5f ? NAN : numOf("tank", ids[i], "Level");
      t.capacity = numOf("tank", ids[i], "Capacity");
      t.remaining = numOf("tank", ids[i], "Remaining");
    }
  }

  // ---- temperatures (battery temperature sensors are shown with the battery instead)
  o.nTemps = 0;
  {
    int ids[HELD_MAX];
    const int n = instances("temperature", ids, HELD_MAX);
    HeldTemp cur[HELD_MAX];
    int nCur = 0;
    for (int i = 0; i < n && nCur < HELD_MAX; i++) {
      const float ty = numOf("temperature", ids[i], "TemperatureType");
      const float c = numOf("temperature", ids[i], "Temperature");
      if (std::isnan(c)) continue;
      cur[nCur].inst = ids[i];
      cur[nCur].ms = clock;
      TempSensor& t = cur[nCur++].t;
      t = TempSensor{};
      t.type = std::isnan(ty) ? 2 : (int)ty;
      t.c = c;
      t.humidity = numOf("temperature", ids[i], "Humidity");
      t.pressure = numOf("temperature", ids[i], "Pressure");
      const char* nm = strOf("temperature", ids[i], "CustomName");
      if (!nm[0]) {
        static const char* const T[] = {"Battery", "Fridge", "Temperature", "Inside", "Outside", "Water heater", "Freezer"};
        nm = t.type >= 0 && t.type < 7 ? T[t.type] : "Temperature";
      }
      snprintf(t.name, sizeof t.name, "%s", nm);
    }
    // the ones missing just now but seen in the last few minutes keep their place and last reading
    for (int h = 0; h < nHeld && nCur < HELD_MAX; h++) {
      bool there = false;
      for (int k = 0; k < nCur; k++) there = there || cur[k].inst == held[h].inst;
      if (!there && clock - held[h].ms < TEMP_HOLD_MS) cur[nCur++] = held[h];
    }
    // in instance order, as before
    for (int a = 1; a < nCur; a++)
      for (int b = a; b > 0 && cur[b - 1].inst > cur[b].inst; b--) std::swap(cur[b - 1], cur[b]);
    nHeld = nCur;
    for (int k = 0; k < nCur; k++) held[k] = cur[k];
    for (int k = 0; k < nCur && o.nTemps < MAX_TEMPS; k++) o.temps[o.nTemps++] = cur[k].t;
  }

  // ---- relays the screen may switch: the GX's own, when set to Manual (function 2)
  o.nSwitches = 0;
  for (int r = 0; r < 2; r++) {
    char k[48];
    snprintf(k, sizeof k, "system/0/Relay/%d/State", r);
    const float st = num(k);
    if (std::isnan(st)) continue;
    const float fn = num(r == 0 ? "settings/0/Settings/Relay/Function" : "settings/0/Settings/Relay/1/Function");
    if (!std::isnan(fn) && (int)fn != 2) continue;  // alarm, generator, tank pump...: the GX drives it
    Switch& w = o.switches[o.nSwitches++];
    snprintf(w.name, sizeof w.name, "Relay %d", r + 1);
    snprintf(w.path, sizeof w.path, "%s", k);
    w.state = st > 0.5f ? 1 : 0;
  }
  // ...then switch outputs: "switch/<n>/SwitchableOutput/<x>/State", in a steady order
  {
    const int first = o.nSwitches;
    for (int i = 0; i < used && o.nSwitches < MAX_SWITCHES; i++) {
      const char* key = e[i].key;
      const char* so = strncmp(key, "switch/", 7) ? nullptr : strstr(key, "/SwitchableOutput/");
      const char* end = so ? strchr(so + 18, '/') : nullptr;
      if (!end || strcmp(end, "/State")) continue;
      char base[72], k[96];
      snprintf(base, sizeof base, "%.*s", (int)(end - key), key);
      snprintf(k, sizeof k, "%s/Settings/Type", base);
      const float ty = num(k);
      if (!std::isnan(ty) && ty > 2) continue;  // sliders, colour wheels...: not on this screen
      Switch& w = o.switches[o.nSwitches++];
      snprintf(k, sizeof k, "%s/Settings/CustomName", base);
      const char* nm = str(k);
      if (!nm[0]) {
        snprintf(k, sizeof k, "%s/Name", base);
        nm = str(k);
      }
      snprintf(w.name, sizeof w.name, "%s", nm[0] ? nm : "Switch");
      snprintf(w.path, sizeof w.path, "%s", key);
      w.state = std::isnan(e[i].num) ? -1 : e[i].num > 0.5f ? 1 : 0;
      w.momentary = !std::isnan(ty) && (int)ty == 0;
    }
    std::sort(o.switches + first, o.switches + o.nSwitches,
              [](const Switch& a, const Switch& b) { return strcmp(a.path, b.path) < 0; });
  }

  // ---- warnings and alarms (1 warning, 2 alarm): the worst one wins
  o.alarm[0] = 0;
  o.alarmLevel = 0;
  struct A { const char* svc; const char* path; const char* text; };
  static const A ALARMS[] = {
      {"battery", "Alarms/LowVoltage", "Low battery voltage"},  {"battery", "Alarms/HighVoltage", "High battery voltage"},
      {"battery", "Alarms/LowSoc", "Battery is low"},           {"battery", "Alarms/HighTemperature", "Battery is hot"},
      {"battery", "Alarms/LowTemperature", "Battery is cold"},  {"battery", "Alarms/HighChargeCurrent", "High charge current"},
      {"vebus", "Alarms/LowBattery", "Inverter: low battery"},  {"vebus", "Alarms/Overload", "Inverter overload"},
      {"vebus", "Alarms/HighTemperature", "Inverter is hot"},   {"multi", "Alarms/LowVoltage", "Inverter: low battery"},
      {"multi", "Alarms/Overload", "Inverter overload"},        {"multi", "Alarms/HighTemperature", "Inverter is hot"},
      {"inverter", "Alarms/LowVoltage", "Inverter: low battery"}, {"inverter", "Alarms/Overload", "Inverter overload"},
      {"inverter", "Alarms/HighTemperature", "Inverter is hot"},
  };
  for (const A& a : ALARMS) {
    int ids[8];
    const int n = instances(a.svc, ids, 8);
    for (int i = 0; i < n; i++) {
      const float v = numOf(a.svc, ids[i], a.path);
      if (!std::isnan(v) && (int)v > o.alarmLevel) {
        o.alarmLevel = (int)v;
        snprintf(o.alarm, sizeof o.alarm, "%s", a.text);
      }
    }
  }
}

}  // namespace victron

// ---- demo mode: a camper with 400 W of solar, shore power in the evening ------------------
static int demoSwitchState[3] = {0, 1, 0};

void demoFill(Live& out) {
  static float soc = 78, phase = 0;
  phase += 0.02f;
  const float sun = fmaxf(0, sinf(phase * 0.3f)) * 0.42f + 0.02f * sinf(phase * 3);
  const float fridge = (int)(phase * 2) % 3 == 0 ? 0.065f : 0.004f;
  const float ac = 0.18f + 0.9f * fmaxf(0, sinf(phase * 0.9f + 1)) * ((int)(phase) % 4 == 0);
  const bool shore = fmodf(phase, 20) > 14;
  clearLive(out);
  out.ok = true;
  out.demo = true;
  snprintf(out.portal, sizeof out.portal, "demo");
  out.solar = fmaxf(0, sun);
  out.acLoad = ac;
  out.dcLoad = 0.012f + fridge;
  out.acSource = shore ? SRC_SHORE : SRC_INVERTING;
  out.acConnected = shore;
  out.acIn = shore ? ac + 0.35f : 0;
  out.battery = out.solar + out.acIn - out.acLoad - out.dcLoad - 0.02f;
  out.house = out.acLoad + out.dcLoad;
  soc = constrain(soc + out.battery * 0.05f, 5.0f, 100.0f);
  out.soc = soc;
  out.battV = 12.9f + soc / 100 * 0.6f + out.battery * 0.4f;
  out.battA = out.battery * 1000 / out.battV;
  out.battTemp = 21.5f;
  out.ttgMin = out.battery < -0.005f ? soc / 100 * 200 * 12.8f / (-out.battery * 1000) * 60 : NAN;
  out.consumedAh = -(100 - soc) * 2;
  out.capacityAh = 200;
  snprintf(out.battName, sizeof out.battName, "SmartShunt 500A");
  out.solarToday = 1.23f + phase * 0.01f;
  out.solarYesterday = 1.87f;
  out.nMppt = 2;
  snprintf(out.mppt[0].name, sizeof out.mppt[0].name, "Roof MPPT");
  out.mppt[0].kw = out.solar * 0.7f;
  out.mppt[0].pvV = sun > 0.01f ? 38.2f : 0;
  out.mppt[0].todayKWh = out.solarToday * 0.7f;
  out.mppt[0].state = sun > 0.01f ? (soc > 95 ? 5 : 3) : 0;
  snprintf(out.mppt[1].name, sizeof out.mppt[1].name, "Portable panel");
  out.mppt[1].kw = out.solar * 0.3f;
  out.mppt[1].pvV = sun > 0.01f ? 19.6f : 0;
  out.mppt[1].todayKWh = out.solarToday * 0.3f;
  out.mppt[1].state = out.mppt[0].state;
  for (int i = 0; i < 2; i++) {  // each charger's own page
    SolarCharger& c = out.mppt[i];
    c.battV = out.battV, c.battA = c.kw * 1000 / out.battV, c.error = 0, c.mpp = sun > 0.01f ? 2 : 0;
    c.load = i == 1 ? 1 : -1, c.loadA = i == 1 ? 0.8f : NAN;
    c.maxW = i ? 120 : 290, c.maxPvV = i ? 21.4f : 40.8f, c.minBattV = 12.7f, c.maxBattV = 13.6f;
    c.minBulk = 170, c.minAbs = 20, c.minFloat = 0, c.totalKWh = i ? 210.4f : 980.2f;
  }
  // 14 made-up days, sunny and cloudy
  static const float DAYS[SOLAR_DAYS] = {0, 1.87f, 2.6f, 0.9f, 2.2f, 2.9f, 2.4f, 1.1f, 0.6f, 2.0f, 2.7f, 2.8f, 1.6f, 2.3f};
  for (int d = 0; d < SOLAR_DAYS; d++) {
    const float day = d == 0 ? out.solarToday : DAYS[d];
    out.mppt[0].days[d] = day * 0.7f, out.mppt[1].days[d] = day * 0.3f;
  }
  out.acInV = shore ? 238.5f : NAN;
  out.acInHz = shore ? 50.0f : NAN;
  out.acInA = shore ? out.acIn * 1000 / 238.5f : NAN;
  out.acInLimit = 15;
  out.acOutV = 230.1f;
  out.acOutHz = 50.0f;
  out.invMode = 3;
  out.sysState = shore ? (soc > 95 ? 5 : 3) : 9;
  snprintf(out.invName, sizeof out.invName, "MultiPlus 12/2000");
  out.nTanks = 3;
  snprintf(out.tanks[0].name, sizeof out.tanks[0].name, "Fresh water");
  out.tanks[0].fluid = 1, out.tanks[0].level = 64, out.tanks[0].capacity = 0.1f, out.tanks[0].remaining = 0.064f;
  snprintf(out.tanks[1].name, sizeof out.tanks[1].name, "Grey water");
  out.tanks[1].fluid = 2, out.tanks[1].level = 31, out.tanks[1].capacity = 0.08f, out.tanks[1].remaining = 0.025f;
  snprintf(out.tanks[2].name, sizeof out.tanks[2].name, "LPG");
  out.tanks[2].fluid = 8, out.tanks[2].level = 12, out.tanks[2].capacity = 0.009f, out.tanks[2].remaining = 0.001f;
  out.nTemps = 3;
  snprintf(out.temps[0].name, sizeof out.temps[0].name, "Inside");
  out.temps[0].type = 3, out.temps[0].c = 21.4f, out.temps[0].humidity = 48;
  snprintf(out.temps[1].name, sizeof out.temps[1].name, "Outside");
  out.temps[1].type = 4, out.temps[1].c = 6.3f, out.temps[1].humidity = 81;
  snprintf(out.temps[2].name, sizeof out.temps[2].name, "Fridge");
  out.temps[2].type = 1, out.temps[2].c = 4.1f, out.temps[2].humidity = NAN;
  out.temps[0].pressure = 1013;
  // things to switch
  static const char* const SW[][2] = {{"Water pump", "switch/1/SwitchableOutput/output_1/State"},
                                      {"Outside lights", "switch/1/SwitchableOutput/output_2/State"},
                                      {"Relay 1", "system/0/Relay/0/State"}};
  out.nSwitches = 3;
  for (int i = 0; i < 3; i++) {
    snprintf(out.switches[i].name, sizeof out.switches[i].name, "%s", SW[i][0]);
    snprintf(out.switches[i].path, sizeof out.switches[i].path, "%s", SW[i][1]);
    out.switches[i].state = demoSwitchState[i];
  }
  demoPacks(out);
}

void demoPacks(Live& out) {
  // two WattCycle 314 Ah packs in parallel, sharing the battery current a little unevenly
  out.nPacks = 2;
  const float soc = std::isnan(out.soc) ? 70 : out.soc;
  const float amps = std::isnan(out.battA) ? 0 : out.battA;
  static const float CELL_OFS[2][4] = {{0.002f, -0.001f, 0.004f, -0.003f}, {0.001f, 0.000f, -0.002f, 0.009f}};
  for (int i = 0; i < 2; i++) {
    Pack& p = out.packs[i];
    p = Pack();
    snprintf(p.name, sizeof p.name, "WattCycle %d", i + 1);
    p.soc = std::min(100.0f, soc + (i ? -2.0f : 1.0f));
    p.soh = i ? 99 : 100;
    p.fullAh = 314;
    p.remainAh = p.fullAh * p.soc / 100;
    p.a = amps * (i ? 0.47f : 0.53f);
    p.cells = 4;
    const float cell = 3.2f + p.soc / 100 * 0.12f + p.a * 0.0008f;
    p.v = 0;
    for (int c = 0; c < 4; c++) p.cellV[c] = cell + CELL_OFS[i][c], p.v += p.cellV[c];
    p.balancing = i ? 0x08 : 0;
    p.ttgMin = p.a < -0.5f ? p.remainAh / -p.a * 60 : NAN;
    p.cycles = i ? 41 : 38;
    p.mosC = 24.5f + i, p.cellC[0] = 21.0f + i * 0.5f, p.cellC[1] = 21.3f + i * 0.4f;
  }
}

void demoSwitch(const char* path, float value) {
  static const char* const P[] = {"switch/1/SwitchableOutput/output_1/State", "switch/1/SwitchableOutput/output_2/State",
                                  "system/0/Relay/0/State"};
  for (int i = 0; i < 3; i++)
    if (!strcmp(path, P[i])) demoSwitchState[i] = value > 0.5f ? 1 : 0;
}
