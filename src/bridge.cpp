// VicTouch battery bridge: sends the WattCycle / JBD readings (wattcycle.cpp) to the GX device.
//
// The GX needs the community driver dbus-mqtt-devices (freakent, MIT; installed with
// docs/cerbo/install.sh). It turns MQTT clients into D-Bus devices:
//   1. we publish device/<id>/Status {"clientId":..,"connected":1,"version":..,"services":{"bank":"battery","b1":"battery",..}}
//   2. it answers on device/<id>/DBus {"portalId":..,"deviceInstance":{"b1":5,..}}
//   3. we send values through device/<id>/Proxy {"topicPath":"W/<portal>/battery/<n>","values":{"Soc":81,..}}
// The last will (connected 0) takes the batteries off the GX when the bridge goes away.
//
// Each battery becomes its own battery service (b1, b2...), and with 2 or more there is also
// "bank": all of them together, which can be picked as the system's battery monitor when there
// is no SmartShunt. Nothing that steers chargers (CVL, CCL, allow to charge) is ever sent: the
// bridge only reports, so a lost Bluetooth link can't stop charging.
//
// Bluetooth thermometers (Govee, Inkbird) chosen on the phone page (thermo.h) become temperature services t1, t2...
// with humidity. dbus-mqtt-devices doesn't add services to a device it already knows, so every
// time the bridge connects it first says connected 0, then registers what it has now.
//
// This file stands in for victron.cpp on the bridge (same functions, for net.cpp and ota.cpp).
#include <atomic>
#include <mutex>

#include "cJSON.h"
#include "compat.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "thermo.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "net.h"
#include "victron.h"
#include "wattcycle.h"

static const char* TAG = "bridge";

namespace victron {

static std::mutex lock;
static esp_mqtt_client_handle_t client = nullptr;
static std::atomic<bool> up{false};
static std::atomic<bool> registered{false};
static std::string statusText = "not set up";
static char clientId[24];
static std::string portal;
// services: [0] bank, [1..MAX_PACKS] b1.., then t1.. (Govee thermometers)
static constexpr int T0 = 1 + wattcycle::MAX_PACKS;
static constexpr int NSVC = T0 + thermo::MAX_SENSORS;
static int instances[NSVC];                      // -1 = not given
static int nServices = 0;                        // how many packs were registered
static std::vector<thermo::Saved> sensors;        // the thermometers that were registered
static bool named[NSVC];
static std::atomic<uint32_t> registerAt{0};      // when to send the Status (after the connected 0)
static int perSecond[60];
static uint32_t secStamp[60];
static volatile bool pauseWanted = false;

std::string status() {
  std::lock_guard<std::mutex> g(lock);
  return statusText;
}
bool connected() { return up && registered; }
bool write(const char*, float) { return false; }
void pause(bool on) { pauseWanted = on; }

int messagesPerMinute() {
  std::lock_guard<std::mutex> g(lock);
  const uint32_t now = millis() / 1000;
  int n = 0;
  for (int i = 0; i < 60; i++)
    if (now - secStamp[i] < 60) n += perSecond[i];
  return n;
}

static void setStatus(const std::string& s) {
  std::lock_guard<std::mutex> g(lock);
  statusText = s;
}

static void counted() {
  std::lock_guard<std::mutex> g(lock);
  const uint32_t sec = millis() / 1000;
  const int k = sec % 60;
  if (secStamp[k] != sec) secStamp[k] = sec, perSecond[k] = 0;
  perSecond[k]++;
}

static const char* serviceId(int i, char* buf) {
  if (i == 0) return "bank";
  if (i >= T0) snprintf(buf, 12, "t%d", i - T0 + 1);
  else snprintf(buf, 12, "b%d", i);
  return buf;
}

/** The Status message: who we are and which batteries and thermometers we bring (connected 0 = take them away). */
static std::string statusJson(bool on, int packs, int temps) {
  cJSON* o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "clientId", clientId);
  cJSON_AddNumberToObject(o, "connected", on ? 1 : 0);
  cJSON_AddStringToObject(o, "version", "VicTouch bridge " EH_VERSION);
  cJSON* sv = cJSON_AddObjectToObject(o, "services");
  char b[12];
  if (packs > 1) cJSON_AddStringToObject(sv, "bank", "battery");
  for (int i = 1; i <= packs; i++) cJSON_AddStringToObject(sv, serviceId(i, b), "battery");
  for (int i = 0; i < temps; i++) cJSON_AddStringToObject(sv, serviceId(T0 + i, b), "temperature");
  char* t = cJSON_PrintUnformatted(o);
  std::string s = t ? t : "";
  cJSON_free(t);
  cJSON_Delete(o);
  return s;
}

static void registerNow() {
  if (!client) return;
  const std::string t = std::string("device/") + clientId + "/Status";
  esp_mqtt_client_publish(client, t.c_str(), statusJson(true, nServices, (int)sensors.size()).c_str(), 0, 1, 0);
  counted();
  setStatus("connected to the GX, waiting for dbus-mqtt-devices to answer...");
}

/** device/<id>/DBus: the GX's portal id and the device instance of each battery. */
static void onDbus(const char* data, int len) {
  cJSON* o = cJSON_ParseWithLength(data, len);
  if (!o) return;
  const cJSON* pid = cJSON_GetObjectItem(o, "portalId");
  const cJSON* inst = cJSON_GetObjectItem(o, "deviceInstance");
  if (cJSON_IsString(pid) && cJSON_IsObject(inst)) {
    std::lock_guard<std::mutex> g(lock);
    portal = pid->valuestring;
    char b[12];
    for (int i = 0; i < NSVC; i++) {
      const cJSON* n = cJSON_GetObjectItem(inst, serviceId(i, b));
      instances[i] = cJSON_IsNumber(n) ? n->valueint : -1;
      named[i] = false;
    }
    registered = true;
    statusText = "sending to the GX (portal " + portal + ")";
    ESP_LOGI(TAG, "registered with the GX %s", portal.c_str());
  }
  cJSON_Delete(o);
}

static void onEvent(void*, esp_event_base_t, int32_t id, void* data) {
  auto* ev = (esp_mqtt_event_handle_t)data;
  switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED: {
      up = true;
      registered = false;
      const std::string t = std::string("device/") + clientId + "/DBus";
      esp_mqtt_client_subscribe(client, t.c_str(), 0);
      // forget what the GX knew about us (it keeps a device's old list of services), then register
      const std::string st = std::string("device/") + clientId + "/Status";
      const std::string off = statusJson(false, nServices, (int)sensors.size());
      esp_mqtt_client_publish(client, st.c_str(), off.c_str(), 0, 1, 0);
      registerAt = millis() + 2000;
      setStatus("connected to the GX, registering...");
      break;
    }
    case MQTT_EVENT_DISCONNECTED:
      up = false;
      registered = false;
      setStatus("can't reach the GX device: check its IP address, and that MQTT access is on");
      break;
    case MQTT_EVENT_ERROR:
      if (ev->error_handle && ev->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED)
        setStatus(ev->error_handle->connect_return_code == MQTT_CONNECTION_REFUSE_BAD_USERNAME ||
                          ev->error_handle->connect_return_code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED
                      ? "the GX wants its password (Local network security is Weak): enter it below"
                      : "the GX device refused the connection");
      break;
    case MQTT_EVENT_DATA:
      if (ev->current_data_offset == 0 && ev->data_len == ev->total_data_len && ev->topic_len > 5 &&
          !strncmp(ev->topic + ev->topic_len - 5, "/DBus", 5))
        onDbus(ev->data, ev->data_len);
      break;
    default:
      break;
  }
}

static void stopClient() {
  if (!client) return;
  esp_mqtt_client_stop(client);
  esp_mqtt_client_destroy(client);
  client = nullptr;
  up = false;
  registered = false;
}

static void startClient(const Settings& s) {
  stopClient();
  if (s.host.empty()) {
    setStatus("enter the GX device's IP address below");
    return;
  }
  nServices = std::min<int>(std::max<int>(s.packCount, 1), wattcycle::MAX_PACKS);
  sensors = thermo::parseSaved(s.thermometers);
  static std::string host, user, pass, will;
  host = s.host;
  user = s.mqttUser;
  pass = s.mqttPass;
  if (!pass.empty() && user.empty()) user = "victouch";
  will = statusJson(false, nServices, (int)sensors.size());
  static std::string willTopic;
  willTopic = std::string("device/") + clientId + "/Status";
  esp_mqtt_client_config_t c = {};
  c.broker.address.hostname = host.c_str();
  c.broker.address.port = s.mqttPort;
  c.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  c.credentials.client_id = clientId;
  if (!user.empty()) c.credentials.username = user.c_str();
  if (!pass.empty()) c.credentials.authentication.password = pass.c_str();
  c.session.keepalive = 30;
  c.session.last_will.topic = willTopic.c_str();
  c.session.last_will.msg = will.c_str();
  c.session.last_will.msg_len = (int)will.size();
  c.session.last_will.qos = 1;
  c.network.reconnect_timeout_ms = 5000;
  c.network.timeout_ms = 8000;
  c.buffer.size = 2048;
  c.buffer.out_size = 4096;
  c.task.stack_size = 6144;
  c.task.priority = 4;
  client = esp_mqtt_client_init(&c);
  if (!client) {
    setStatus("out of memory");
    return;
  }
  esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onEvent, nullptr);
  if (esp_mqtt_client_start(client) != ESP_OK) {
    esp_mqtt_client_destroy(client);
    client = nullptr;
    setStatus("not enough memory to start the link to the GX");
    return;
  }
  setStatus("connecting to " + s.host + "...");
}

// ---- values ---------------------------------------------------------------------------------
static void num(cJSON* v, const char* k, float x, int decimals) {
  if (std::isnan(x)) {
    cJSON_AddNullToObject(v, k);
    return;
  }
  const float m = powf(10, decimals);
  cJSON_AddNumberToObject(v, k, roundf(x * m) / m);
}

/** Victron alarm levels from the BMS's protection (2) and warning (1) bits. */
struct Alarms {
  int highCellV = 0, lowCellV = 0, highV = 0, lowV = 0, highChargeA = 0, highDischargeA = 0, internal = 0;
  int highChargeT = 0, lowChargeT = 0, highT = 0, lowT = 0, imbalance = 0;
  void bits(uint8_t r1, uint8_t r2, int level) {
    auto up = [&](int& a, bool on) { if (on && a < level) a = level; };
    up(highCellV, r1 & 0x01), up(lowCellV, r1 & 0x02), up(highV, r1 & 0x04), up(lowV, r1 & 0x08);
    up(highChargeA, r1 & 0x10), up(highDischargeA, r1 & 0x20), up(internal, r1 & 0x40);
    if (r1 & 0x80 && highV < 1) highV = 1;  // charge voltage high: a warning only
    up(highChargeT, r2 & 0x01), up(highT, r2 & 0x02), up(lowChargeT, r2 & 0x04), up(lowT, r2 & 0x08);
    up(highT, r2 & 0x10), up(highT, r2 & 0x20), up(lowT, r2 & 0x40);
  }
  void worst(const Alarms& o) {
    int* a = &highCellV;
    const int* b = &o.highCellV;
    for (int i = 0; i < 12; i++) a[i] = std::max(a[i], b[i]);
  }
  void put(cJSON* v) const {
    cJSON_AddNumberToObject(v, "Alarms/HighCellVoltage", highCellV);
    cJSON_AddNumberToObject(v, "Alarms/LowCellVoltage", lowCellV);
    cJSON_AddNumberToObject(v, "Alarms/HighVoltage", highV);
    cJSON_AddNumberToObject(v, "Alarms/LowVoltage", lowV);
    cJSON_AddNumberToObject(v, "Alarms/HighChargeCurrent", highChargeA);
    cJSON_AddNumberToObject(v, "Alarms/HighDischargeCurrent", highDischargeA);
    cJSON_AddNumberToObject(v, "Alarms/InternalFailure", internal);
    cJSON_AddNumberToObject(v, "Alarms/HighChargeTemperature", highChargeT);
    cJSON_AddNumberToObject(v, "Alarms/LowChargeTemperature", lowChargeT);
    cJSON_AddNumberToObject(v, "Alarms/HighTemperature", highT);
    cJSON_AddNumberToObject(v, "Alarms/LowTemperature", lowT);
    cJSON_AddNumberToObject(v, "Alarms/CellImbalance", imbalance);
  }
};

static Alarms alarmsOf(const wattcycle::PackState& p) {
  Alarms a;
  if (p.w.have) {
    a.bits(p.w.warn1, p.w.warn2, 1);
    a.bits(p.w.prot1, p.w.prot2, 2);
    if (p.w.fault) a.internal = 2;
  }
  float lo = 99, hi = 0;
  for (int c = 0; c < p.r.cells; c++)
    if (!std::isnan(p.r.cellV[c])) lo = std::min(lo, p.r.cellV[c]), hi = std::max(hi, p.r.cellV[c]);
  if (hi > lo && hi - lo > 0.2f) a.imbalance = 1;
  return a;
}

static float cellTemp(const wattcycle::Reading& r) {
  float s = 0;
  int n = 0;
  for (int i = 0; i < r.nCellTemps; i++)
    if (!std::isnan(r.cellC[i])) s += r.cellC[i], n++;
  return n ? s / n : r.mosC;
}

/** Sends one battery's values (or nulls when its reading is old). */
/** The battery's size: its design capacity (e.g. 314 Ah), not the full capacity its BMS has learnt, which can
 *  drift far off (owner, 2026-12-21: one 314 Ah WattCycle said 73.8 Ah). Falls back to the learnt one. */
static float sizeAh(const wattcycle::Reading& r) { return r.designAh > 0 ? r.designAh : r.fullAh; }
/** Ah left: the BMS's charge % of that size (its own Ah left belongs to the learnt capacity). */
static float leftAh(const wattcycle::Reading& r) { return r.soc >= 0 && sizeAh(r) > 0 ? r.soc / 100 * sizeAh(r) : r.remainAh; }

static void sendPack(int k, const wattcycle::PackState& p, bool fresh) {
  const int inst = instances[k];
  if (inst < 0 || !client) return;
  cJSON* o = cJSON_CreateObject();
  char tp[64];
  snprintf(tp, sizeof tp, "W/%s/battery/%d", portal.c_str(), inst);
  cJSON_AddStringToObject(o, "topicPath", tp);
  cJSON* v = cJSON_AddObjectToObject(o, "values");
  const wattcycle::Reading& r = p.r;
  const float x = fresh ? 1 : NAN;  // NAN * anything = null
  if (!named[k]) {
    char nm[24];
    snprintf(nm, sizeof nm, "%s %d", p.kind == wattcycle::Kind::Unknown ? "Battery" : wattcycle::kindName(p.kind, p.name), k);
    cJSON_AddStringToObject(v, "CustomName", nm);
    if (p.p.serial[0]) cJSON_AddStringToObject(v, "Serial", p.p.serial);
  }
  num(v, "Soc", r.soc * x, 0);
  num(v, "Soh", r.soh * x, 0);
  num(v, "Dc/0/Voltage", r.volts * x, 2);
  num(v, "Dc/0/Current", r.amps * x, 1);
  num(v, "Dc/0/Power", r.volts * r.amps * x, 0);
  num(v, "Dc/0/Temperature", cellTemp(r) * x, 1);
  num(v, "Capacity", leftAh(r) * x, 1);
  num(v, "InstalledCapacity", sizeAh(r) * x, 1);
  num(v, "ConsumedAmphours", (leftAh(r) - sizeAh(r)) * x, 1);
  num(v, "TimeToGo", r.amps < -0.5f ? leftAh(r) / -r.amps * 3600 * x : NAN, 0);
  num(v, "History/ChargeCycles", r.cycles >= 0 ? r.cycles * x : NAN, 0);
  num(v, "System/NrOfCellsPerBattery", r.cells, 0);
  num(v, "System/NrOfBatteries", 1, 0);
  num(v, "System/BatteriesParallel", 1, 0);
  num(v, "System/BatteriesSeries", 1, 0);
  num(v, "System/MOSTemperature", r.mosC * x, 1);
  num(v, "System/PcbTemperature", r.pcbC * x, 1);
  num(v, "System/Temperature1", r.cellC[0] * x, 1);
  num(v, "System/Temperature2", r.cellC[1] * x, 1);
  int lo = -1, hi = -1;
  float sum = 0;
  char k2[24];
  for (int c = 0; c < r.cells && c < 8; c++) {
    snprintf(k2, sizeof k2, "Voltages/Cell%d", c + 1);
    num(v, k2, r.cellV[c] * x, 3);
    snprintf(k2, sizeof k2, "Balances/Cell%d", c + 1);
    num(v, k2, p.w.have ? (float)(p.w.balancing >> c & 1) * x : NAN, 0);
    if (std::isnan(r.cellV[c])) continue;
    sum += r.cellV[c];
    if (lo < 0 || r.cellV[c] < r.cellV[lo]) lo = c;
    if (hi < 0 || r.cellV[c] > r.cellV[hi]) hi = c;
  }
  num(v, "Voltages/Sum", lo >= 0 ? sum * x : NAN, 3);
  num(v, "Voltages/Diff", lo >= 0 ? (r.cellV[hi] - r.cellV[lo]) * x : NAN, 3);
  num(v, "System/MinCellVoltage", lo >= 0 ? r.cellV[lo] * x : NAN, 3);
  num(v, "System/MaxCellVoltage", hi >= 0 ? r.cellV[hi] * x : NAN, 3);
  if (lo >= 0 && fresh) {
    snprintf(k2, sizeof k2, "C%d", lo + 1);
    cJSON_AddStringToObject(v, "System/MinVoltageCellId", k2);
    snprintf(k2, sizeof k2, "C%d", hi + 1);
    cJSON_AddStringToObject(v, "System/MaxVoltageCellId", k2);
  }
  num(v, "Balancing", p.w.have ? (p.w.balancing ? 1 : 0) * x : NAN, 0);
  if (fresh) alarmsOf(p).put(v);
  // the BMS's own registers, for anyone who wants them
  num(v, "Bms/Protection1", p.w.have ? p.w.prot1 * x : NAN, 0);
  num(v, "Bms/Protection2", p.w.have ? p.w.prot2 * x : NAN, 0);
  num(v, "Bms/Fault", p.w.have ? p.w.fault * x : NAN, 0);
  num(v, "Bms/Warning1", p.w.have ? p.w.warn1 * x : NAN, 0);
  num(v, "Bms/Warning2", p.w.have ? p.w.warn2 * x : NAN, 0);
  num(v, "Bms/DesignCapacity", r.designAh * x, 1);
  char* t = cJSON_PrintUnformatted(o);
  if (t) {
    const std::string topic = std::string("device/") + clientId + "/Proxy";
    if (esp_mqtt_client_publish(client, topic.c_str(), t, 0, 0, 0) >= 0) {
      counted();
      named[k] = p.kind != wattcycle::Kind::Unknown;  // name it again once its kind is known
    }
    cJSON_free(t);
  }
  cJSON_Delete(o);
}

/** All the packs together, only while every one of them has a fresh reading. */
static void sendBank(const wattcycle::PackState* ps, int n, bool allFresh) {
  const int inst = instances[0];
  if (inst < 0 || !client || n < 2) return;
  cJSON* o = cJSON_CreateObject();
  char tp[64];
  snprintf(tp, sizeof tp, "W/%s/battery/%d", portal.c_str(), inst);
  cJSON_AddStringToObject(o, "topicPath", tp);
  cJSON* v = cJSON_AddObjectToObject(o, "values");
  const float x = allFresh ? 1 : NAN;
  if (!named[0]) {
    bool allWc = true;
    for (int i = 0; i < n; i++) allWc = allWc && ps[i].kind == wattcycle::Kind::WattCycle;
    cJSON_AddStringToObject(v, "CustomName", allWc ? "WattCycle bank" : "Battery bank");
  }
  float vs = 0, a = 0, rem = 0, full = 0, tMax = -99, cLo = 99, cHi = 0, socSum = 0;
  int cells = 0;
  Alarms al;
  for (int i = 0; i < n; i++) {
    const wattcycle::Reading& r = ps[i].r;
    vs += r.volts, a += r.amps, rem += leftAh(r), full += sizeAh(r), socSum += r.soc;
    tMax = std::max(tMax, cellTemp(r));
    cells = r.cells;
    for (int c = 0; c < r.cells; c++)
      if (!std::isnan(r.cellV[c])) cLo = std::min(cLo, r.cellV[c]), cHi = std::max(cHi, r.cellV[c]);
    al.worst(alarmsOf(ps[i]));
  }
  const float volts = vs / n;
  num(v, "Soc", (full > 0 ? rem / full * 100 : socSum / n) * x, 0);
  num(v, "Dc/0/Voltage", volts * x, 2);
  num(v, "Dc/0/Current", a * x, 1);
  num(v, "Dc/0/Power", volts * a * x, 0);
  num(v, "Dc/0/Temperature", tMax * x, 1);
  num(v, "Capacity", rem * x, 1);
  num(v, "InstalledCapacity", full * x, 1);
  num(v, "ConsumedAmphours", (rem - full) * x, 1);
  num(v, "TimeToGo", a < -0.5f ? rem / -a * 3600 * x : NAN, 0);
  num(v, "System/NrOfCellsPerBattery", cells, 0);
  num(v, "System/NrOfBatteries", n, 0);
  num(v, "System/BatteriesParallel", n, 0);
  num(v, "System/BatteriesSeries", 1, 0);
  num(v, "System/MinCellVoltage", cHi > 0 ? cLo * x : NAN, 3);
  num(v, "System/MaxCellVoltage", cHi > 0 ? cHi * x : NAN, 3);
  if (allFresh) al.put(v);
  char* t = cJSON_PrintUnformatted(o);
  if (t) {
    const std::string topic = std::string("device/") + clientId + "/Proxy";
    if (esp_mqtt_client_publish(client, topic.c_str(), t, 0, 0, 0) >= 0) counted(), named[0] = true;
    cJSON_free(t);
  }
  cJSON_Delete(o);
}

/** One Bluetooth thermometer (nulls when it hasn't been heard for a while). */
static void sendSensor(int i, uint32_t now) {
  const int k = T0 + i;
  const int inst = instances[k];
  if (inst < 0 || !client) return;
  const thermo::Saved& g = sensors[i];
  thermo::Sensor x;
  const bool fresh = thermo::find(g.addr.c_str(), x) && x.updatedMs && now - x.updatedMs < thermo::STALE_MS;
  cJSON* o = cJSON_CreateObject();
  char tp[64];
  snprintf(tp, sizeof tp, "W/%s/temperature/%d", portal.c_str(), inst);
  cJSON_AddStringToObject(o, "topicPath", tp);
  cJSON* v = cJSON_AddObjectToObject(o, "values");
  if (!named[k]) {
    // the name and type set on the bridge's page (sent once per registration: one renamed on the GX keeps that name till then)
    cJSON_AddStringToObject(v, "CustomName", g.name.empty() ? "Thermometer" : g.name.c_str());
    cJSON_AddNumberToObject(v, "TemperatureType", g.type);
  }
  const float f = fresh ? 1 : NAN;
  cJSON_AddNumberToObject(v, "Status", fresh ? 0 : 1);
  num(v, "Temperature", x.tempC * f, 1);
  if (!fresh || !std::isnan(x.humidity)) num(v, "Humidity", x.humidity * f, 1);  // left out for one without a humidity sensor
  cJSON_AddNumberToObject(v, "Alarms/LowBattery", fresh && x.battery >= 0 && x.battery <= 15 ? 1 : 0);
  char* t = cJSON_PrintUnformatted(o);
  if (t) {
    const std::string topic = std::string("device/") + clientId + "/Proxy";
    if (esp_mqtt_client_publish(client, topic.c_str(), t, 0, 0, 0) >= 0) counted(), named[k] = true;
    cJSON_free(t);
  }
  cJSON_Delete(o);
}

static void task(void*) {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  // letters, digits and _ only: dbus-mqtt-devices rejects any other client id without a word (0.6.0 used a dash
  // and was never answered: "connected to the GX, waiting for dbus-mqtt-devices to answer...")
  snprintf(clientId, sizeof clientId, "vtbridge_%02x%02x%02x", mac[3], mac[4], mac[5]);
  uint32_t seenVersion = 0, lastSend = 0, lastRegister = 0;
  bool wifiUp = false;
  static wattcycle::PackState ps[wattcycle::MAX_PACKS];  // off the stack (about 0.4 KB each)
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(500));
    const uint32_t now = millis();
    if (pauseWanted) {
      if (client) stopClient(), setStatus("paused while the firmware updates");
      continue;
    }
    const bool wifi = net::connected();
    const uint32_t v = net::settingsVersion();
    if (wifi && (!wifiUp || v != seenVersion || (!client && now - lastRegister > 15000))) {
      seenVersion = v;
      lastRegister = now;
      startClient(net::settings());
    }
    if (!wifi && wifiUp) stopClient(), setStatus("not on Wi-Fi");
    wifiUp = wifi;
    if (!registered) {
      // just connected: register once the connected 0 has gone through
      const uint32_t at = registerAt;
      if (up && at && (int32_t)(now - at) >= 0) registerAt = 0, lastRegister = now, registerNow();
      // dbus-mqtt-devices not answering: ask again now and then (it may have restarted)
      if (up && !registerAt && now - lastRegister > 30000) lastRegister = now, registerNow();
      if (up && !registerAt && now - lastRegister > 20000)
        setStatus("connected to the GX, but dbus-mqtt-devices doesn't answer: is it installed? (see the install page)");
      continue;
    }
    if (now - lastSend < 5000) continue;
    lastSend = now;
    const int n = wattcycle::packs(ps, wattcycle::MAX_PACKS);
    bool allFresh = n >= 2;
    for (int i = 0; i < n && i < nServices; i++) {
      const bool fresh = ps[i].updatedMs && now - ps[i].updatedMs < wattcycle::STALE_MS;
      allFresh = allFresh && fresh;
      sendPack(i + 1, ps[i], fresh);
    }
    if (n == nServices) sendBank(ps, n, allFresh);
    for (int i = 0; i < (int)sensors.size(); i++) sendSensor(i, now);
  }
}

void begin() {
  for (int& i : instances) i = -1;
  xTaskCreatePinnedToCore(task, "bridge", 8192, nullptr, 2, nullptr, 0);
}

}  // namespace victron
