// Renders the firmware's screens to raw RGB565 files, using the real UI code.
//   render <scene> <page> <out.raw>
// Scenes: day (solar charging, off shore), shore (plugged in, charging), night (on battery,
// low), error (can't reach the GX), setup (not set up yet), bare (a GX with only a battery monitor).
#include <lvgl.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

#include "data.h"
#include "model.h"
#include "net.h"
#include "screen_size.h"
#include "ui.h"
#include "victron.h"
#include "ui_common.h"
#include "victron.h"

static uint32_t fakeMs = 100000;
uint32_t millis() { return fakeMs; }

static Live L;
Live liveGet() { return L; }
void liveSet(const Live& v) { L = v; }

static Settings S;

// ---- fake history: a month of camper days -----------------------------------------
static std::vector<MinuteSample> mins;
static std::vector<DayRecord> dayv;  // 30 days, oldest first; last = today
static void makeHistory(time_t now) {
  struct tm t;
  localtime_r(&now, &t);
  float soc = 70;
  for (int d = 29; d >= 0; d--) {
    DayRecord r;
    struct tm dt = t;
    dt.tm_mday -= d;
    dt.tm_hour = 12;
    mktime(&dt);
    r.date = (dt.tm_year + 1900) * 10000 + (dt.tm_mon + 1) * 100 + dt.tm_mday;
    const float weather = 0.55f + 0.45f * (0.5f + 0.5f * sinf(d * 1.7f));
    const bool shoreDay = d % 6 == 2;  // a powered site now and then
    const int lastMin = d == 0 ? t.tm_hour * 60 + t.tm_min : 1440;
    for (int m = 0; m < lastMin; m++) {
      const float h = m / 60.0f;
      const float pv = 0.62f * powf(fmaxf(0, sinf(3.14159f * (h - 6) / 13)), 1.3f) * weather;
      const float dc = 0.025f + ((m / 7) % 3 == 0 ? 0.06f : 0);  // fridge cycling
      const float ac = 0.02f + 0.9f * expf(-powf(h - 7.5f, 2) / 0.3f) + 0.6f * expf(-powf(h - 18.5f, 2) / 0.8f);
      const float shore = shoreDay && h > 9 && h < 21 ? fmaxf(0, ac + 0.4f * (soc < 95)) : 0;
      const float batt = pv + shore - ac - dc;
      soc = fminf(100, fmaxf(5, soc + batt / 60 / 2.56f * 100));  // 200 Ah at 12.8 V
      const float hh = 1 / 60.0f;
      r.solar += pv * hh;
      r.acLoad += ac * hh;
      r.dcLoad += dc * hh;
      r.acIn += shore * hh;
      r.chg += fmaxf(0, batt) * hh;
      r.dis += fmaxf(0, -batt) * hh;
      r.socMin = fminf(r.socMin, soc);
      r.socMax = fmaxf(r.socMax, soc);
      dt.tm_hour = m / 60;
      dt.tm_min = m % 60;
      dt.tm_sec = 0;
      const time_t ts = mktime(&dt);
      if (now - ts < 24 * 3600) mins.push_back({(uint32_t)ts, pv, ac + dc, shore, batt, soc});
    }
    dayv.push_back(r);
  }
}

namespace data {
int minutes(MinuteSample* out, int max) {
  int n = 0;
  for (auto& m : mins)
    if (n < max) out[n++] = m;
  return n;
}
void days(DayRecord* out, int n) {
  for (int i = 0; i < n; i++) out[i] = dayv[30 - n + i];
}
DayRecord today() { return dayv.back(); }
uint32_t version() { return 1; }
void addReading(const Live&) {}
}  // namespace data

namespace victron {
std::string status() { return std::getenv("SIM_GXERR") ? std::getenv("SIM_GXERR") : "connected"; }
bool connected() { return !std::getenv("SIM_GXERR"); }
int messagesPerMinute() { return 412; }
bool write(const char*, float) { return true; }
}  // namespace victron

namespace board {
// SIM_BATT=<volts> for the round screen's own battery (default 3.95 V)
float batteryVolts() { return std::getenv("SIM_BATT") ? (float)atof(std::getenv("SIM_BATT")) : 3.95f; }
}  // namespace board

namespace net {
Settings settings() { return S; }
uint32_t settingsVersion() { return 1; }
bool apMode() { return std::getenv("SIM_AP") != nullptr; }
// SIM_WIFIERR="Wrong Wi-Fi password" etc.
std::string wifiProblem(bool) { return std::getenv("SIM_WIFIERR") ? std::getenv("SIM_WIFIERR") : ""; }
bool connected() { return !apMode(); }
std::string address() { return apMode() ? std::string("Join Wi-Fi \"" AP_NAME_STR "\"") : std::string("http://192.168.1.77/"); }
std::string ssidInUse() { return "CamperWiFi"; }
void factoryReset() {}
void restart() {}
void setPalette(uint8_t p) { S.palette = p; }
void setDimAfter(uint8_t m) { S.dimAfterMin = m; }
void setSleepAfter(uint8_t m) { S.sleepAfterMin = m; }
void setHomeStyle(uint8_t m) { S.homeStyle = m % HOME_STYLES; }
void setFlip(bool on) { S.flip = on; }
void setTheme(uint8_t t) { S.theme = t; }
void setBrightness(uint8_t b) { S.brightness = b; }
int wifiRssi() { return -58; }
static bool simHotspot = std::getenv("SIM_HOTSPOT") != nullptr;
void openSetupHotspot() { simHotspot = true; }
void closeSetupHotspot() { simHotspot = false; }
bool setupHotspotByHand() { return simHotspot; }
bool setupHotspotReady() { return simHotspot && !std::getenv("SIM_HOTSPOT_STARTING"); }
int setupHotspotMinutesLeft() { return simHotspot ? 10 : 0; }
void scanWifi() {}
bool wifiScanning() { return std::getenv("SIM_WIFISCANNING") != nullptr; }
std::vector<FoundWifi> foundWifi() {
  return {{"CamperWiFi", -48, false}, {"Telstra-5G-8A21", -61, false}, {"Caravan Park Guest", -70, true},
          {"NETGEAR42", -77, false}, {"Tim's iPhone", -80, false}};
}
void joinWifi(const std::string&, const std::string&) {}
// SIM_JOIN=1 trying, 2 joined, 3 failed
Join joinState() { return std::getenv("SIM_JOIN") ? (Join)atoi(std::getenv("SIM_JOIN")) : Join::Trying; }
std::string joinProblem() { return "Wrong password"; }
}  // namespace net

namespace ota {
Status status() {
  Status s;
  if (const char* v = std::getenv("SIM_OTA")) s.latest = v;
  if (std::getenv("SIM_OTA_PCT")) s.state = State::Downloading, s.percent = atoi(std::getenv("SIM_OTA_PCT"));
  if (const char* p = std::getenv("SIM_OTA_PROBLEM")) s.problem = p;
  return s;
}
bool updateAvailable() { return std::getenv("SIM_OTA") != nullptr; }
bool showDot() { return updateAvailable(); }
void checkNow() {}
bool installOnline(std::string&) { return true; }
}  // namespace ota

// SIM_TIME=<epoch seconds> pins the clock for repeatable screenshots.
extern "C" time_t time(time_t* t) {
  static const char* fixed = getenv("SIM_TIME");
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  const time_t v = fixed ? (time_t)atoll(fixed) : ts.tv_sec;
  if (t) *t = v;
  return v;
}

static constexpr int SW = board::SCREEN_W, SH = board::SCREEN_H;
static uint16_t fb[SW * SH];
static void flush(lv_disp_drv_t* d, const lv_area_t* a, lv_color_t* px) {
  for (int y = a->y1; y <= a->y2; y++)
    for (int x = a->x1; x <= a->x2; x++) fb[y * SW + x] = (px++)->full;
  lv_disp_flush_ready(d);
}

static void name(char* dst, size_t n, const char* s) { snprintf(dst, n, "%s", s); }

/** A camper with two solar chargers, a Multi, a battery monitor, three tanks and three temperatures. */
static void camper(Live& l) {
  l = Live();
  l.ok = true;
  l.updatedMs = fakeMs;
  name(l.portal, sizeof l.portal, "c0619ab1d2e3");
  name(l.battName, sizeof l.battName, "SmartShunt 500A");
  name(l.invName, sizeof l.invName, "MultiPlus 12/3000/120");
  l.capacityAh = 200;
  l.acInType = 3;  // AC input 1 is shore power
  l.solarYesterday = 2.84f;
  l.nMppt = 2;
  name(l.mppt[0].name, sizeof l.mppt[0].name, "Roof MPPT 100/30");
  name(l.mppt[1].name, sizeof l.mppt[1].name, "Portable panel 75/15");
  l.nTanks = 3;
  name(l.tanks[0].name, sizeof l.tanks[0].name, "Fresh water");
  l.tanks[0].fluid = 1, l.tanks[0].level = 64, l.tanks[0].capacity = 0.1f, l.tanks[0].remaining = 0.064f;
  name(l.tanks[1].name, sizeof l.tanks[1].name, "Grey water");
  l.tanks[1].fluid = 2, l.tanks[1].level = 38, l.tanks[1].capacity = 0.08f, l.tanks[1].remaining = NAN;
  name(l.tanks[2].name, sizeof l.tanks[2].name, "LPG");
  l.tanks[2].fluid = 8, l.tanks[2].level = 12, l.tanks[2].capacity = NAN, l.tanks[2].remaining = NAN;
  l.nTemps = 3;
  name(l.temps[0].name, sizeof l.temps[0].name, "Inside");
  l.temps[0].c = 22.4f, l.temps[0].humidity = 48, l.temps[0].type = 3;
  name(l.temps[1].name, sizeof l.temps[1].name, "Outside");
  l.temps[1].c = 14.1f, l.temps[1].humidity = NAN, l.temps[1].type = 4;
  name(l.temps[2].name, sizeof l.temps[2].name, "Fridge");
  l.temps[2].c = 3.6f, l.temps[2].humidity = NAN, l.temps[2].type = 1;
  l.temps[0].pressure = 1012;
  // SIM_TEMPS=<n> for 1..4 sensors (Ruuvi-style, with humidity)
  if (getenv("SIM_TEMPS")) {
    l.nTemps = atoi(getenv("SIM_TEMPS"));
    if (l.nTemps > 3) {
      name(l.temps[3].name, sizeof l.temps[3].name, "Bedroom");
      l.temps[3].c = 19.8f, l.temps[3].humidity = 55, l.temps[3].type = 3;
    }
  }
  l.nSwitches = 3;
  const char* const SW[][2] = {{"Water pump", "switch/1/SwitchableOutput/output_1/State"},
                               {"Outside lights", "switch/1/SwitchableOutput/output_2/State"},
                               {"Relay 1", "system/0/Relay/0/State"}};
  for (int i = 0; i < 3; i++) {
    name(l.switches[i].name, sizeof l.switches[i].name, SW[i][0]);
    name(l.switches[i].path, sizeof l.switches[i].path, SW[i][1]);
    l.switches[i].state = i == 1;
  }
  if (getenv("SIM_NOSWITCH")) l.nSwitches = 0;
}

int main(int argc, char** argv) {
  setenv("TZ", "AEST-10", 1);
  tzset();
  lv_init();
  static lv_color_t buf[SW * 100];
  static lv_disp_draw_buf_t db;
  lv_disp_draw_buf_init(&db, buf, nullptr, SW * 100);
  static lv_disp_drv_t dd;
  lv_disp_drv_init(&dd);
  dd.hor_res = SW;
  dd.ver_res = SH;
  dd.flush_cb = flush;
  dd.draw_buf = &db;
  lv_disp_drv_register(&dd);

  S.host = "192.168.1.50";
  makeHistory(time(nullptr));
  const char* scene = argc > 1 ? argv[1] : "day";
  camper(L);
  const DayRecord td = dayv.back();
  if (!strcmp(scene, "day")) {
    L.solar = 0.412f, L.acIn = 0, L.acLoad = 0.085f, L.dcLoad = 0.047f;
    L.battery = L.solar - L.acLoad - L.dcLoad, L.soc = 76, L.battV = 13.42f, L.battA = 20.6f, L.battTemp = 19.5f;
    L.consumedAh = -48.2f, L.ttgMin = NAN, L.solarToday = 1.96f, L.sysState = 9, L.invMode = 3;
    L.acSource = 3, L.acConnected = false, L.acInLimit = 15, L.acOutV = 230.4f, L.acOutHz = 50.0f;
    L.mppt[0].kw = 0.318f, L.mppt[0].pvV = 38.6f, L.mppt[0].todayKWh = 1.52f, L.mppt[0].state = 3;
    L.mppt[1].kw = 0.094f, L.mppt[1].pvV = 21.2f, L.mppt[1].todayKWh = 0.44f, L.mppt[1].state = 3;
  } else if (!strcmp(scene, "shore")) {
    L.solar = 0.021f, L.acIn = 0.96f, L.acLoad = 0.31f, L.dcLoad = 0.052f;
    L.battery = 0.62f, L.soc = 88, L.battV = 14.21f, L.battA = 43.4f, L.battTemp = 21.0f;
    L.consumedAh = -24.0f, L.ttgMin = NAN, L.solarToday = 2.31f, L.sysState = 4, L.invMode = 3;
    L.acSource = 3, L.acConnected = true, L.acInV = 238.6f, L.acInHz = 50.02f, L.acInA = 4.1f, L.acInLimit = 15;
    L.acOutV = 238.1f, L.acOutHz = 50.0f;
    L.mppt[0].kw = 0.017f, L.mppt[0].pvV = 19.2f, L.mppt[0].todayKWh = 1.81f, L.mppt[0].state = 5;
    L.mppt[1].kw = 0.004f, L.mppt[1].pvV = 14.4f, L.mppt[1].todayKWh = 0.50f, L.mppt[1].state = 5;
  } else if (!strcmp(scene, "night")) {
    L.solar = 0, L.acIn = 0, L.acLoad = 0.21f, L.dcLoad = 0.064f;
    L.battery = -0.274f, L.soc = 18, L.battV = 12.71f, L.battA = -21.6f, L.battTemp = 12.0f;
    L.consumedAh = -164.0f, L.ttgMin = 101, L.solarToday = 2.62f, L.sysState = 9, L.invMode = 3;
    L.acSource = 240, L.acConnected = false, L.acInLimit = 15, L.acOutV = 230.0f, L.acOutHz = 50.0f;
    L.mppt[0].kw = 0, L.mppt[0].pvV = 0.4f, L.mppt[0].todayKWh = 2.03f, L.mppt[0].state = 0;
    L.mppt[1].kw = 0, L.mppt[1].pvV = 0.2f, L.mppt[1].todayKWh = 0.59f, L.mppt[1].state = 0;
    L.tanks[1].level = 86;
    snprintf(L.alarm, sizeof L.alarm, "%s", "");
  } else if (!strcmp(scene, "bare")) {
    // only a battery monitor on the GX: no solar, no inverter, no tanks
    L = Live();
    L.ok = true, L.updatedMs = fakeMs;
    name(L.battName, sizeof L.battName, "BMV-712");
    L.soc = 64, L.battV = 12.98f, L.battA = -3.2f, L.battery = -0.041f, L.ttgMin = 1260, L.consumedAh = -36;
    L.dcLoad = 0.041f;
  } else if (!strcmp(scene, "error")) {
    L = Live();
    L.ok = false;
    L.updatedMs = 1;
    snprintf(L.error, sizeof L.error, "%s", "The GX device is there but MQTT is off: Settings, Integrations, MQTT access.");
    setenv("SIM_GXERR", L.error, 1);
  } else if (!strcmp(scene, "setup")) {
    L = Live();
    S.host = "";
  }
  (void)td;
  // each charger's own page: made-up readings to go with the scene (SIM_MPPTERR=<n> gives charger n a fault,
  // SIM_TRACKERS=1 gives the first charger two panel inputs)
  {
    const bool shore = !strcmp(scene, "shore"), night = !strcmp(scene, "night");
    for (int i = 0; i < L.nMppt && i < 2; i++) {
      SolarCharger& c = L.mppt[i];
      c.battV = L.battV + (i ? 0.04f : 0.02f);
      c.battA = c.kw * 1000 / c.battV;
      c.error = 0;
      c.mpp = night ? 0 : shore ? 1 : 2;
      c.load = i == 1 ? 1 : -1;
      c.loadA = i == 1 ? 0.8f : NAN;
      c.maxW = i ? 118 : 412;
      c.maxPvV = i ? 22.8f : 41.2f;
      c.minBattV = shore ? 13.12f : 12.61f;
      c.maxBattV = shore ? 14.34f : night ? 13.71f : 13.58f;
      c.minBulk = shore ? 148 : night ? 262 : 186 - 6 * i;
      c.minAbs = shore ? 64 : night ? 75 : 0;
      c.minFloat = shore ? 95 : night ? 41 : 0;
      c.totalKWh = i ? 312.9f : 1284.6f;
    }
    if (getenv("SIM_TRACKERS") && L.nMppt > 0) {
      SolarCharger& c = L.mppt[0];
      c.trackers = 2;
      c.trkV[0] = c.pvV, c.trkV[1] = c.pvV - 0.7f;
      c.trkW[0] = c.kw * 540, c.trkW[1] = c.kw * 460;
    }
    if (getenv("SIM_MPPTERR")) {
      const int k = atoi(getenv("SIM_MPPTERR")) - 1;
      if (k >= 0 && k < L.nMppt) L.mppt[k].error = 33;
    }
  }
  // each charger's last 14 days (SIM_MPPT=<n> for 1..4 chargers)
  if (getenv("SIM_MPPT") && L.nMppt > 0) {
    static const char* const NAMES[] = {"Roof MPPT 100/30", "Portable panel 75/15", "Awning MPPT 75/10", "Rear MPPT 100/20"};
    L.nMppt = atoi(getenv("SIM_MPPT"));
    for (int i = 2; i < L.nMppt; i++) {
      L.mppt[i] = L.mppt[1];
      name(L.mppt[i].name, sizeof L.mppt[i].name, NAMES[i]);
    }
  }
  {
    static const float SUN[SOLAR_DAYS] = {0, 1.0f, 0.86f, 0.32f, 0.71f, 0.97f, 0.83f, 0.41f, 0.22f, 0.66f, 0.92f, 0.95f, 0.55f, 0.78f};
    static const float SIZE[] = {2.1f, 0.62f, 0.38f, 1.2f};
    for (int i = 0; i < L.nMppt; i++)
      for (int d = 0; d < SOLAR_DAYS; d++) L.mppt[i].days[d] = d == 0 ? L.mppt[i].todayKWh : SIZE[i] * SUN[d];
    if (L.nMppt > 0) L.solarYesterday = 0;
    for (int i = 0; i < L.nMppt; i++) L.solarYesterday += L.mppt[i].days[1];
  }
  if (L.ok && strcmp(scene, "bare") && !getenv("SIM_NOPACKS")) demoPacks(L);
  L.house = L.acLoad + (std::isnan(L.dcLoad) ? 0 : L.dcLoad);

  if (getenv("SIM_VRM")) {  // reached through VRM instead of the local network
    S.link = LINK_VRM, S.vrmUser = "me@example.com", S.vrmToken = "x", S.portalId = "c0619ab12345";
    snprintf(L.portal, sizeof L.portal, "%s", S.portalId.c_str());
  }
  if (getenv("SIM_SHORE_NAME")) S.acName = (uint8_t)atoi(getenv("SIM_SHORE_NAME"));
  if (getenv("SIM_HOME")) S.homeStyle = (uint8_t)atoi(getenv("SIM_HOME"));  // 1 = boxes
  if (getenv("SIM_PALETTE")) S.palette = (uint8_t)atoi(getenv("SIM_PALETTE"));
  if (getenv("SIM_LIGHT")) S.theme = 1;
  if (getenv("SIM_F")) S.celsius = false;
  ui::applyPalette(S.palette, S.theme == 1);
  ui::create();
  for (int i = 0; i < 60; i++) fakeMs += 33, lv_tick_inc(33), lv_timer_handler();
  if (argc > 2) {
#if defined(GC_KNOB18)
    const char* pages[] = {"now", "battery", "batteries", "solar", "ac", "sensors", "today", "settings", "screen", "connection"};  // no Controls
#endif
#if defined(GC_40)
    const char* pages[] = {"now", "controls", "battery", "batteries", "solar", "ac", "sensors", "today", "settings", "screen", "connection"};
#endif
#if defined(GC_KNOB18) || defined(GC_40)
    void simTanks();
    if (!strcmp(argv[2], "tanks")) simTanks(), argv[2] = (char*)"sensors";  // tanks are a view of the Sensors page
    // Batteries page: SIM_PACKS=<1..4> packs, SIM_PACKALARM=<1 warning, 2 protection> on the last one,
    // SIM_PACK=<n> pack n's own page open
    if (getenv("SIM_PACKS") && L.nPacks > 0) {
      const int n = atoi(getenv("SIM_PACKS"));
      for (int i = 2; i < n && i < MAX_PACKS; i++) {
        L.packs[i] = L.packs[i % 2];
        snprintf(L.packs[i].name, sizeof L.packs[i].name, "WattCycle %d", i + 1);
      }
      L.nPacks = n < 1 ? 1 : n > MAX_PACKS ? MAX_PACKS : n;
    }
    if (getenv("SIM_PACKALARM") && L.nPacks > 0) {
      Pack& p = L.packs[L.nPacks - 1];
      p.alarmLevel = atoi(getenv("SIM_PACKALARM"));
      snprintf(p.alarm, sizeof p.alarm, "%s", p.alarmLevel >= 2 ? "Cell over voltage protection" : "Cell voltage high");
    }
    void simOpenPack(int n);
    if (getenv("SIM_PACK")) simOpenPack(atoi(getenv("SIM_PACK")));
    void simSolarDays();
    if (getenv("SIM_SOLARDAYS")) simSolarDays();
    void simChargers();
    if (getenv("SIM_CHARGERS")) simChargers();  // the chargers side by side (knob, 4")  // solar's last 14 days open (knob, 4")
#endif
    void simCharger(int n);
    if (getenv("SIM_CHARGER")) simCharger(atoi(getenv("SIM_CHARGER")));  // charger n's own page open
#if defined(GC_KNOB18) || defined(GC_40)
#else
    const char* pages[] = {"now", "controls", "battery", "batteries", "solar", "ac", "tanks", "sensors", "today", "history", "info"};
#endif
    for (int i = 0; i < (int)(sizeof pages / sizeof pages[0]); i++)
      if (!strcmp(argv[2], pages[i])) ui::showPage(i);
#if !defined(GC_KNOB18) && !defined(GC_40)
    if (!strcmp(argv[2], "history7")) ui::showPage(9), ui::setRanges(7);
    if (!strcmp(argv[2], "history30")) ui::showPage(9), ui::setRanges(30);
#endif
  }
  // SIM_WIFIPICK=<view 1 list, 2 password, 3 name, 4 joining>, SIM_KEYPAGE, SIM_TYPED
  if (getenv("SIM_WIFIPICK"))
    ui::simWifiPicker(atoi(getenv("SIM_WIFIPICK")), getenv("SIM_KEYPAGE") ? atoi(getenv("SIM_KEYPAGE")) : 0, "CamperWiFi",
                      getenv("SIM_TYPED") ? getenv("SIM_TYPED") : "");
  ui::update();
  for (int i = 0; i < 30; i++) fakeMs += 33, lv_tick_inc(33), lv_timer_handler();
  ui::update();
  for (int i = 0; i < 30; i++) fakeMs += 33, lv_tick_inc(33), lv_timer_handler();
  FILE* f = fopen(argc > 3 ? argv[3] : "out.raw", "wb");
  fwrite(fb, 2, SW * SH, f);
  fclose(f);
  return 0;
}
