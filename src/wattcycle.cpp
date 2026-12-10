// Reads WattCycle batteries over Bluetooth (see wattcycle.h). NimBLE host, central role.
//
// Per battery: connect -> bigger MTU -> find FFF1 (notify), FFF2 (write) and FFFA (auth) ->
// turn on notifications -> write "HiLink" to FFFA -> find out whether it wants frames starting
// 0x7E or 0x1E (ask for the product info with each) -> every 5 s ask for the analog values
// (cells, temperatures, current, voltage, capacity, SOC), every 30 s the warnings.
#include "wattcycle.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <new>

#include "compat.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "thermo.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "net.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
// NimBLE's os.h defines min() and max() as macros, which break std::min / std::max
#undef min
#undef max

static const char* TAG = "wattcycle";

namespace wattcycle {

static constexpr uint32_t POLL_MS = 5000;     // analog values
static constexpr int WARN_EVERY = 6;          // warnings every 6th poll (30 s)
static constexpr uint32_t ANSWER_MS = 3000;   // wait this long for an answer
static constexpr uint32_t SCAN_MS = 8000;     // one look round
static constexpr uint32_t SCAN_GAP_MS = 20000;
static constexpr uint32_t THERMO_GAP_MS = 20000;  // listen for Govee thermometers this often when some are chosen
static constexpr uint32_t LOOK_GAP_MS = 60000;   // and this often when none are (for the phone page's list)

struct Slot {
  PackState pub;              // what packs() hands out
  ble_addr_t addr{};
  bool typeKnown = false;     // the address type is learnt from a scan
  uint16_t conn = BLE_HS_CONN_HANDLE_NONE;
  bool connecting = false, ready = false;
  uint16_t hNotify = 0, hWrite = 0, hAuth = 0, hCccd = 0, nextDef = 0xFFFF;
  uint8_t head = 0;           // 0x7E or 0x1E once known
  uint32_t retryAt = 0, readyAt = 0, lastPoll = 0;
  int polls = 0, fails = 0, connFails = 0;
  bool haveProduct = false;
  // the answer being put together from notifications, and the last whole one
  uint8_t rx[320];
  size_t rxLen = 0;
  uint8_t frame[320];
  size_t frameLen = 0;
  SemaphoreHandle_t got = nullptr;
};

static std::mutex lock;  // slots' public parts, the seen list, frames
static Slot slots[MAX_PACKS];
static int nSlots = 0;
static std::string slotsFor;  // the packAddrs the slots were made from
static std::vector<Seen> seen;
static std::vector<ble_addr_t> seenAddr;
static uint8_t ownAddrType = 0;
static volatile bool synced = false;
static volatile bool scanning = false;
static uint32_t lastScanEnd = 0;
static uint32_t pauseUntil = 0;

static void addrStr(const ble_addr_t& a, char* out) {
  snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", a.val[5], a.val[4], a.val[3], a.val[2], a.val[1], a.val[0]);
}

static bool parseAddr(const std::string& s, ble_addr_t& a) {
  unsigned b[6];
  if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) return false;
  for (int i = 0; i < 6; i++) a.val[5 - i] = (uint8_t)b[i];
  a.type = BLE_ADDR_PUBLIC;
  return true;
}

static std::vector<std::string> splitAddrs(const std::string& s) {
  std::vector<std::string> out;
  size_t p = 0;
  while (p < s.size()) {
    size_t e = s.find(',', p);
    if (e == std::string::npos) e = s.size();
    std::string a = s.substr(p, e - p);
    a.erase(std::remove(a.begin(), a.end(), ' '), a.end());
    for (char& c : a) c = (char)tolower((unsigned char)c);
    ble_addr_t t;
    if (a.size() == 17 && parseAddr(a, t)) out.push_back(a);
    p = e + 1;
  }
  return out;
}

static Slot* slotByConn(uint16_t conn) {
  for (int i = 0; i < nSlots; i++)
    if (slots[i].conn == conn) return &slots[i];
  return nullptr;
}

static void setProblem(Slot& s, const char* text) {
  std::lock_guard<std::mutex> g(lock);
  snprintf(s.pub.problem, sizeof s.pub.problem, "%s", text);
}

static void setLink(Slot& s, Link l) {
  std::lock_guard<std::mutex> g(lock);
  s.pub.link = l;
}

/** A 16-bit UUID, also when it comes as the full 128-bit Bluetooth base form. */
static uint16_t uuid16(const ble_uuid_any_t& u) {
  if (u.u.type == BLE_UUID_TYPE_16) return u.u16.value;
  if (u.u.type == BLE_UUID_TYPE_128) {
    static const uint8_t BASE[12] = {0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00};
    if (!memcmp(u.u128.value, BASE, 12) && !u.u128.value[14] && !u.u128.value[15]) return (uint16_t)(u.u128.value[12] | u.u128.value[13] << 8);
  }
  return 0;
}

static void dropConnection(Slot& s, const char* why) {
  if (s.conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(s.conn, BLE_ERR_REM_USER_CONN_TERM);
  if (why) setProblem(s, why);
}

// ---- connecting and finding the characteristics -----------------------------------------
static int onGap(struct ble_gap_event* ev, void* arg);

static int onWritten(uint16_t conn, const struct ble_gatt_error* err, struct ble_gatt_attr*, void*) {
  Slot* s = slotByConn(conn);
  if (!s) return 0;
  if (err->status != 0) {
    dropConnection(*s, "It didn't accept the request for readings.");
    return 0;
  }
  // notifications are on: say hello
  static const uint8_t HILINK[] = {'H', 'i', 'L', 'i', 'n', 'k'};
  if (s->hAuth) ble_gattc_write_no_rsp_flat(conn, s->hAuth, HILINK, sizeof HILINK);
  s->readyAt = millis() + 500;
  s->ready = true;
  setLink(*s, Link::Connected);
  ESP_LOGI(TAG, "%s: connected", s->pub.addr);
  return 0;
}

static int onDsc(uint16_t conn, const struct ble_gatt_error* err, uint16_t, const struct ble_gatt_dsc* dsc, void*) {
  Slot* s = slotByConn(conn);
  if (!s) return 0;
  if (err->status == 0) {
    if (uuid16(dsc->uuid) == BLE_GATT_DSC_CLT_CFG_UUID16 && !s->hCccd) s->hCccd = dsc->handle;
    return 0;
  }
  if (err->status != BLE_HS_EDONE) {
    dropConnection(*s, "Bluetooth trouble while setting up (descriptors).");
    return 0;
  }
  if (!s->hCccd) s->hCccd = s->hNotify + 1;  // where it nearly always is
  static const uint8_t ON[2] = {1, 0};
  if (ble_gattc_write_flat(conn, s->hCccd, ON, 2, onWritten, nullptr)) dropConnection(*s, "Bluetooth trouble while setting up.");
  return 0;
}

static int onChr(uint16_t conn, const struct ble_gatt_error* err, const struct ble_gatt_chr* chr, void*) {
  Slot* s = slotByConn(conn);
  if (!s) return 0;
  if (err->status == 0) {
    const uint16_t u = uuid16(chr->uuid);
    if (u == 0xFFF1) s->hNotify = chr->val_handle;
    else if (u == 0xFFF2) s->hWrite = chr->val_handle;
    else if (u == 0xFFFA) s->hAuth = chr->val_handle;
    if (s->hNotify && chr->def_handle > s->hNotify && chr->def_handle - 1 < s->nextDef) s->nextDef = chr->def_handle - 1;
    return 0;
  }
  if (err->status != BLE_HS_EDONE || !s->hNotify || !s->hWrite) {
    dropConnection(*s, "This doesn't look like a WattCycle battery (no FFF1/FFF2).");
    return 0;
  }
  if (ble_gattc_disc_all_dscs(conn, s->hNotify, s->nextDef, onDsc, nullptr)) dropConnection(*s, "Bluetooth trouble while setting up.");
  return 0;
}

static int onMtu(uint16_t conn, const struct ble_gatt_error*, uint16_t, void*) {
  Slot* s = slotByConn(conn);
  if (s && ble_gattc_disc_all_chrs(conn, 1, 0xFFFF, onChr, nullptr)) dropConnection(*s, "Bluetooth trouble while setting up.");
  return 0;
}

static void onNotify(Slot& s, const uint8_t* d, size_t n) {
  std::lock_guard<std::mutex> g(lock);
  if (s.rxLen == 0) {
    // an answer starts with its head byte; skip anything else
    while (n && d[0] != 0x7E && d[0] != 0x1E) d++, n--;
    if (!n) return;
  }
  if (s.rxLen + n > sizeof s.rx) {
    s.rxLen = 0;
    return;
  }
  memcpy(s.rx + s.rxLen, d, n);
  s.rxLen += n;
  if (s.rxLen < 8) return;
  const size_t want = frameLength(s.rx, s.rxLen);
  if (!want || want > sizeof s.rx) {
    s.rxLen = 0;
    return;
  }
  if (s.rxLen >= want) {
    memcpy(s.frame, s.rx, want);
    s.frameLen = want;
    s.rxLen = 0;
    xSemaphoreGive(s.got);
  }
}

static int onGap(struct ble_gap_event* ev, void* arg) {
  Slot* s = (Slot*)arg;
  switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
      s->connecting = false;
      if (ev->connect.status != 0) {
        s->connFails++;
        s->retryAt = millis() + std::min(60000u, 5000u * s->connFails);
        setLink(*s, Link::Looking);
        setProblem(*s, "Can't connect. Is it in range? Is the WattCycle app open on a phone (it takes one connection at a time)?");
        return 0;
      }
      s->conn = ev->connect.conn_handle;
      s->hNotify = s->hWrite = s->hAuth = s->hCccd = 0;
      s->nextDef = 0xFFFF;
      s->ready = false;
      s->head = 0;
      s->rxLen = 0;
      s->fails = 0;
      setLink(*s, Link::Connecting);
      // a bigger MTU means fewer pieces per answer; then find the characteristics
      if (ble_gattc_exchange_mtu(s->conn, onMtu, nullptr)) onMtu(s->conn, nullptr, 0, nullptr);
      return 0;
    case BLE_GAP_EVENT_DISCONNECT:
      ESP_LOGI(TAG, "%s: disconnected (reason 0x%x)", s->pub.addr, ev->disconnect.reason);
      s->conn = BLE_HS_CONN_HANDLE_NONE;
      s->ready = false;
      s->connecting = false;
      s->retryAt = millis() + 5000;
      setLink(*s, pauseUntil ? Link::Paused : Link::Looking);
      return 0;
    case BLE_GAP_EVENT_NOTIFY_RX: {
      if (ev->notify_rx.attr_handle != s->hNotify) return 0;
      uint8_t buf[260];
      uint16_t n = 0;
      if (ble_hs_mbuf_to_flat(ev->notify_rx.om, buf, sizeof buf, &n) == 0) onNotify(*s, buf, n);
      return 0;
    }
    default:
      return 0;
  }
}

// ---- looking for batteries ----------------------------------------------------------------
static int onScan(struct ble_gap_event* ev, void*) {
  if (ev->type == BLE_GAP_EVENT_DISC_COMPLETE) {
    scanning = false;
    lastScanEnd = millis();
    return 0;
  }
  if (ev->type != BLE_GAP_EVENT_DISC) return 0;
  char a[18];
  addrStr(ev->disc.addr, a);
  thermo::heard(a, ev->disc.rssi, ev->disc.data, ev->disc.length_data);
  struct ble_hs_adv_fields f;
  if (ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data) || !f.name || !f.name_len) return 0;
  char name[24];
  snprintf(name, sizeof name, "%.*s", (int)std::min<int>(f.name_len, sizeof name - 1), (const char*)f.name);
  if (strncmp(name, "XDZN", 4) && strncmp(name, "WT", 2)) return 0;
  std::lock_guard<std::mutex> g(lock);
  bool found = false;
  for (size_t i = 0; i < seen.size(); i++)
    if (!strcmp(seen[i].addr, a)) {
      seen[i].rssi = ev->disc.rssi;
      snprintf(seen[i].name, sizeof seen[i].name, "%s", name);
      seenAddr[i] = ev->disc.addr;
      found = true;
    }
  if (!found && seen.size() < 12) {
    Seen n;
    snprintf(n.addr, sizeof n.addr, "%s", a);
    snprintf(n.name, sizeof n.name, "%s", name);
    n.rssi = ev->disc.rssi;
    seen.push_back(n);
    seenAddr.push_back(ev->disc.addr);
  }
  for (int i = 0; i < nSlots; i++)
    if (!strcmp(slots[i].pub.addr, a)) {
      slots[i].addr = ev->disc.addr;
      slots[i].typeKnown = true;
      slots[i].pub.rssi = ev->disc.rssi;
      snprintf(slots[i].pub.name, sizeof slots[i].pub.name, "%s", name);
    }
  return 0;
}

static void startScan() {
  if (scanning || ble_gap_disc_active()) return;
  struct ble_gap_disc_params p = {};
  p.passive = 0;  // names are often in the scan response
  // every advert, not just the first from each device: a Govee sends its name and its
  // reading in different packets, and a reading is wanted from every look round
  p.filter_duplicates = 0;
  p.itvl = 0x50;
  p.window = 0x30;
  if (ble_gap_disc(ownAddrType, SCAN_MS, &p, onScan, nullptr) == 0) scanning = true;
}

// ---- asking for readings --------------------------------------------------------------------
/** Sends a read and waits for the whole answer. */
static bool ask(Slot& s, uint8_t head, uint16_t dp, uint8_t* out, size_t& len) {
  {
    std::lock_guard<std::mutex> g(lock);
    s.rxLen = 0;
    s.frameLen = 0;
  }
  xSemaphoreTake(s.got, 0);
  uint8_t req[11];
  buildRead(head, dp, req);
  if (ble_gattc_write_no_rsp_flat(s.conn, s.hWrite, req, sizeof req)) return false;
  if (xSemaphoreTake(s.got, pdMS_TO_TICKS(ANSWER_MS)) != pdTRUE) return false;
  std::lock_guard<std::mutex> g(lock);
  len = s.frameLen;
  memcpy(out, s.frame, len);
  return len > 0;
}

static void poll(Slot& s) {
  static uint8_t f[320];
  size_t n = 0;
  uint16_t dp;
  const uint8_t* d;
  size_t dl;
  if (!s.head) {
    // which frame head does it answer? (ask for the product info with each)
    for (uint8_t h : {(uint8_t)0x7E, (uint8_t)0x1E}) {
      if (ask(s, h, DP_PRODUCT, f, n) && parseFrame(f, n, dp, d, dl) && dp == DP_PRODUCT) {
        s.head = h;
        Product p;
        if (parseProduct(d, dl, p)) {
          std::lock_guard<std::mutex> g(lock);
          s.pub.p = p;
          s.haveProduct = true;
        }
        ESP_LOGI(TAG, "%s: answers frames starting 0x%02X (firmware %s)", s.pub.addr, h, s.pub.p.firmware);
        break;
      }
    }
    if (!s.head) {
      if (++s.fails >= 3) dropConnection(s, "Connected, but it doesn't answer. Try turning the battery's Bluetooth off and on (or wait).");
      return;
    }
  }
  if (ask(s, s.head, DP_ANALOG, f, n) && parseFrame(f, n, dp, d, dl) && dp == DP_ANALOG) {
    Reading r;
    if (parseAnalog(d, dl, r)) {
      std::lock_guard<std::mutex> g(lock);
      s.pub.r = r;
      s.pub.updatedMs = millis();
      s.pub.link = Link::Reading;
      s.pub.problem[0] = 0;
      s.fails = 0;
      s.connFails = 0;
    }
  } else if (++s.fails >= 4) {
    dropConnection(s, "It stopped answering; connecting again.");
    return;
  }
  if (s.polls++ % WARN_EVERY == 0 && ask(s, s.head, DP_WARNING, f, n) && parseFrame(f, n, dp, d, dl) && dp == DP_WARNING) {
    Warnings w;
    if (parseWarnings(d, dl, w)) {
      std::lock_guard<std::mutex> g(lock);
      s.pub.w = w;
    }
  }
}

// ---- the task -----------------------------------------------------------------------------------
/** Settings changed: let go of every battery and make the slots again from the saved addresses. */
static void syncSlots(const std::string& addrs) {
  const std::vector<std::string> want = splitAddrs(addrs);
  for (int i = 0; i < nSlots; i++)
    if (slots[i].conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(slots[i].conn, BLE_ERR_REM_USER_CONN_TERM);
  for (int t = 0; t < 30; t++) {  // up to 3 s for the disconnects to come through
    bool any = false;
    for (int i = 0; i < nSlots; i++) any = any || slots[i].conn != BLE_HS_CONN_HANDLE_NONE || slots[i].connecting;
    if (!any) break;
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  std::lock_guard<std::mutex> g(lock);
  nSlots = 0;
  for (const auto& w : want) {
    if (nSlots >= MAX_PACKS) break;
    Slot& s = slots[nSlots];
    SemaphoreHandle_t sem = s.got;
    s.~Slot();
    new (&s) Slot();
    s.got = sem;
    snprintf(s.pub.addr, sizeof s.pub.addr, "%s", w.c_str());
    parseAddr(w, s.addr);
    for (size_t k = 0; k < seen.size(); k++)
      if (w == seen[k].addr) {
        s.addr = seenAddr[k];
        s.typeKnown = true;
        s.pub.rssi = seen[k].rssi;
        snprintf(s.pub.name, sizeof s.pub.name, "%s", seen[k].name);
      }
    snprintf(s.pub.problem, sizeof s.pub.problem, "Looking for it...");
    nSlots++;
  }
}

/** Fewer batteries saved than wanted: save the strongest WattCycles heard that aren't saved yet. */
static void adoptNearby(const Settings& st) {
  std::vector<std::string> have = splitAddrs(st.packAddrs);
  if ((int)have.size() >= st.packCount) return;
  std::vector<Seen> s;
  {
    std::lock_guard<std::mutex> g(lock);
    s = seen;
  }
  std::sort(s.begin(), s.end(), [](const Seen& a, const Seen& b) { return a.rssi > b.rssi; });
  bool added = false;
  for (const Seen& x : s) {
    if ((int)have.size() >= st.packCount) break;
    if (std::find(have.begin(), have.end(), std::string(x.addr)) != have.end()) continue;
    have.push_back(x.addr);
    added = true;
    ESP_LOGI(TAG, "using %s (%s, %d dBm)", x.addr, x.name, x.rssi);
  }
  if (!added) return;
  std::string joined;
  for (const auto& a : have) joined += (joined.empty() ? "" : ",") + a;
  net::setPackAddrs(joined);
}

static void task(void*) {
  while (!synced) vTaskDelay(pdMS_TO_TICKS(100));
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(200));
    const uint32_t now = millis();
    const Settings st = net::settings();
    if (st.packAddrs != slotsFor) {
      slotsFor = st.packAddrs;
      syncSlots(st.packAddrs);
    }
    bool busy = scanning;
    for (int i = 0; i < nSlots; i++) busy = busy || slots[i].connecting;
    // Govee thermometers are only heard while looking round
    const bool thermoDue = !lastScanEnd || now - lastScanEnd > (st.thermometers.empty() ? LOOK_GAP_MS : THERMO_GAP_MS);
    // paused for the phone app (the thermometers are still listened to)
    if (pauseUntil && (int32_t)(now - pauseUntil) >= 0) pauseUntil = 0;
    if (pauseUntil) {
      for (int i = 0; i < nSlots; i++) {
        if (slots[i].conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(slots[i].conn, BLE_ERR_REM_USER_CONN_TERM);
        setLink(slots[i], Link::Paused);
      }
      if (thermoDue && !busy) startScan();
      continue;
    }
    // look round when batteries are missing or not yet seen, or for the thermometers
    bool needScan = nSlots < st.packCount;
    for (int i = 0; i < nSlots; i++) needScan = needScan || (!slots[i].typeKnown && slots[i].conn == BLE_HS_CONN_HANDLE_NONE);
    if (thermoDue && !busy) {
      startScan();
      continue;
    }
    if (!scanning && lastScanEnd && nSlots < st.packCount) adoptNearby(st);
    if (needScan && !busy && (!lastScanEnd || now - lastScanEnd > SCAN_GAP_MS)) {
      startScan();
      continue;
    }
    // connect, one at a time and not while looking round
    if (!busy) {
      for (int i = 0; i < nSlots; i++) {
        Slot& s = slots[i];
        if (s.conn != BLE_HS_CONN_HANDLE_NONE || s.connecting || !s.typeKnown || (int32_t)(now - s.retryAt) < 0) continue;
        s.connecting = true;
        setLink(s, Link::Connecting);
        setProblem(s, "Connecting...");
        const int rc = ble_gap_connect(ownAddrType, &s.addr, 15000, nullptr, onGap, &s);
        if (rc) {
          s.connecting = false;
          s.retryAt = now + 5000;
          ESP_LOGW(TAG, "%s: connect failed to start (%d)", s.pub.addr, rc);
        }
        break;
      }
    }
    // readings
    for (int i = 0; i < nSlots; i++) {
      Slot& s = slots[i];
      if (!s.ready || s.conn == BLE_HS_CONN_HANDLE_NONE || (int32_t)(now - s.readyAt) < 0) continue;
      if (s.lastPoll && now - s.lastPoll < POLL_MS) continue;
      s.lastPoll = now;
      poll(s);
    }
  }
}

static void onSync() {
  ble_hs_util_ensure_addr(0);
  ble_hs_id_infer_auto(0, &ownAddrType);
  synced = true;
}

static void onReset(int reason) {
  ESP_LOGW(TAG, "Bluetooth reset (%d)", reason);
  synced = false;
}

static void hostTask(void*) {
  nimble_port_run();
  nimble_port_freertos_deinit();
}

void begin() {
  if (nimble_port_init() != ESP_OK) {
    ESP_LOGE(TAG, "Bluetooth didn't start");
    return;
  }
  ble_hs_cfg.sync_cb = onSync;
  ble_hs_cfg.reset_cb = onReset;
  ble_att_set_preferred_mtu(247);
  for (Slot& sl : slots) sl.got = xSemaphoreCreateBinary();
  nimble_port_freertos_init(hostTask);
  xTaskCreatePinnedToCore(task, "wattcycle", 8192, nullptr, 2, nullptr, 0);
}

int packs(PackState* out, int max) {
  std::lock_guard<std::mutex> g(lock);
  int n = 0;
  for (int i = 0; i < nSlots && n < max; i++) out[n++] = slots[i].pub;
  return n;
}

std::vector<Seen> nearby() {
  std::lock_guard<std::mutex> g(lock);
  std::vector<Seen> s = seen;
  std::sort(s.begin(), s.end(), [](const Seen& a, const Seen& b) { return a.rssi > b.rssi; });
  return s;
}

void pauseFor(uint32_t ms) { pauseUntil = ms ? (millis() + ms) | 1 : 0; }

uint32_t pausedMs() {
  const uint32_t u = pauseUntil;
  return u && (int32_t)(u - millis()) > 0 ? u - millis() : 0;
}

}  // namespace wattcycle
