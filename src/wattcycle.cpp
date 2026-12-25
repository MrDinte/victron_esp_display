// Reads WattCycle, JBD and Basen batteries over Bluetooth (see wattcycle.h). NimBLE host, central role.
//
// WattCycle, per battery: connect -> bigger MTU -> find FFF1 (notify), FFF2 (write) and FFFA (auth) ->
// turn on notifications -> write "HiLink" to FFFA -> find out whether it wants frames starting
// 0x7E or 0x1E (ask for the product info with each) -> every 5 s ask for the analog values
// (cells, temperatures, current, voltage, capacity, SOC), every 30 s the warnings.
// JBD (Roamer etc., jbd_proto.h): find FF01 (notify) and FF02 (write), turn on notifications, ask for
// the BMS's name once, then every 5 s the basic info (0x03) and the cell voltages (0x04).
#include "wattcycle.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <new>
#include <strings.h>

#include "compat.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "thermo.h"
#include "host/ble_hs.h"
#include "basen_proto.h"
#include "jbd_proto.h"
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
  uint16_t jNotify = 0, jWrite = 0;  // JBD's FF01 / FF02
  uint16_t bNotify = 0, bWrite = 0;  // Basen's FA01 / FA02
  uint16_t gNotify = 0, gWrite = 0;  // the first notify / write characteristics (for a battery chosen as JBD)
  uint16_t defs[32] = {};     // every characteristic's declaration handle
  int nDefs = 0;
  char uuids[64] = "";        // the 16-bit characteristics it has, for the phone page when it's none we know
  Kind kind = Kind::Unknown;  // found from the characteristics once connected
  uint8_t head = 0;           // WattCycle: 0x7E or 0x1E once known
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

const char* kindName(Kind k, const char* name) {
  if (k == Kind::WattCycle) return "WattCycle";
  if (k != Kind::Jbd && k != Kind::Basen) return "battery";
  for (const char* p = name; p && *p; p++)
    if (!strncasecmp(p, "roam", 4)) return "Roamer";
  return k == Kind::Jbd ? "JBD" : "Basen";
}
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

std::vector<Wanted> parseWanted(const std::string& s) {
  std::vector<Wanted> out;
  size_t p = 0;
  while (p < s.size()) {
    size_t e = s.find(',', p);
    if (e == std::string::npos) e = s.size();
    std::string a = s.substr(p, e - p);
    a.erase(std::remove(a.begin(), a.end(), ' '), a.end());
    for (char& c : a) c = (char)tolower((unsigned char)c);
    Wanted w;
    const size_t eq = a.find('=');
    if (eq != std::string::npos) {
      const char t = eq + 1 < a.size() ? a[eq + 1] : 0;
      w.kind = t == 'w' ? Kind::WattCycle : t == 'j' ? Kind::Jbd : t == 'b' ? Kind::Basen : Kind::Unknown;
      a.resize(eq);
    }
    ble_addr_t t;
    bool dup = false;
    for (const auto& x : out) dup = dup || x.addr == a;
    if (a.size() == 17 && parseAddr(a, t) && !dup) {
      w.addr = a;
      out.push_back(w);
    }
    p = e + 1;
  }
  return out;
}

std::string joinWanted(const std::vector<Wanted>& v) {
  std::string s;
  for (const auto& w : v) {
    if (!s.empty()) s += ',';
    s += w.addr;
    if (w.kind == Kind::WattCycle) s += "=w";
    if (w.kind == Kind::Jbd) s += "=j";
    if (w.kind == Kind::Basen) s += "=b";
  }
  return s;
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
  if (s->kind == Kind::WattCycle && s->hAuth) ble_gattc_write_no_rsp_flat(conn, s->hAuth, HILINK, sizeof HILINK);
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
    else if (u == 0xFF01) s->jNotify = chr->val_handle;
    else if (u == 0xFF02) s->jWrite = chr->val_handle;
    // Basen (Roamer SMART2/3, named RoamXD-..., service FA00)
    else if (u == 0xFA01) s->bNotify = chr->val_handle;
    else if (u == 0xFA02) s->bWrite = chr->val_handle;
    // the first of each that isn't one of Bluetooth's own (0x2Axx)
    if ((u >> 8) != 0x2A) {
      if (!s->gNotify && (chr->properties & BLE_GATT_CHR_PROP_NOTIFY)) s->gNotify = chr->val_handle;
      if (!s->gWrite && (chr->properties & (BLE_GATT_CHR_PROP_WRITE | BLE_GATT_CHR_PROP_WRITE_NO_RSP))) s->gWrite = chr->val_handle;
    }
    if (u && u != 0x2A00 && u != 0x2A01 && u != 0x2A04 && u != 0x2A05 && u != 0x2AA6 && strlen(s->uuids) < sizeof s->uuids - 6) {
      char b[8];
      snprintf(b, sizeof b, "%s%04X", s->uuids[0] ? " " : "", u);
      strcat(s->uuids, b);
    }
    if (s->nDefs < 32) s->defs[s->nDefs++] = chr->def_handle;
    return 0;
  }
  if (err->status != BLE_HS_EDONE) {
    dropConnection(*s, "Bluetooth trouble while setting up (characteristics).");
    return 0;
  }
  // the type chosen on the phone page wins; otherwise what it has decides
  const Kind want = s->pub.chosen;
  const bool any = want == Kind::Unknown;
  if ((any || want == Kind::WattCycle) && s->hNotify && s->hWrite) {
    s->kind = Kind::WattCycle;
  } else if ((any || want == Kind::Jbd) && s->jNotify && s->jWrite) {
    s->kind = Kind::Jbd;  // FF01 / FF02, no hello
    s->hNotify = s->jNotify, s->hWrite = s->jWrite, s->hAuth = 0;
  } else if ((any || want == Kind::Basen) && s->bNotify && s->bWrite) {
    s->kind = Kind::Basen;  // FA01 / FA02, no hello
    s->hNotify = s->bNotify, s->hWrite = s->bWrite, s->hAuth = 0;
  } else if ((want == Kind::Jbd || want == Kind::Basen) && s->gNotify && s->gWrite) {
    s->kind = want;  // chosen: try its first notify / write pair
    s->hNotify = s->gNotify, s->hWrite = s->gWrite, s->hAuth = 0;
  } else {
    char why[128];
    if (want == Kind::WattCycle)
      snprintf(why, sizeof why, "Not a WattCycle (no FFF1/FFF2; it has %s). Try another type.", s->uuids[0] ? s->uuids : "nothing");
    else
      snprintf(why, sizeof why, "Not a battery the bridge knows (it has %s). Send this line to get it added.", s->uuids[0] ? s->uuids : "no characteristics");
    dropConnection(*s, why);
    return 0;
  }
  {
    std::lock_guard<std::mutex> g(lock);
    s->pub.kind = s->kind;
  }
  // the notify characteristic's descriptors run up to the next characteristic
  for (int i = 0; i < s->nDefs; i++)
    if (s->defs[i] > s->hNotify && s->defs[i] - 1 < s->nextDef) s->nextDef = s->defs[i] - 1;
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
  const bool jbdFrames = s.kind == Kind::Jbd, basenFrames = s.kind == Kind::Basen;
  if (s.rxLen == 0) {
    // an answer starts with its head byte; skip anything else
    while (n && (jbdFrames ? d[0] != 0xDD : basenFrames ? d[0] != 0x3A && d[0] != 0x3B : d[0] != 0x7E && d[0] != 0x1E)) d++, n--;
    if (!n) return;
  }
  if (s.rxLen + n > sizeof s.rx) {
    s.rxLen = 0;
    return;
  }
  memcpy(s.rx + s.rxLen, d, n);
  s.rxLen += n;
  if (s.rxLen < (jbdFrames || basenFrames ? 4u : 8u)) return;
  const size_t want = jbdFrames ? jbd::frameLength(s.rx, s.rxLen) : basenFrames ? basen::frameLength(s.rx, s.rxLen) : frameLength(s.rx, s.rxLen);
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
        setProblem(*s, "Can't connect. Is it in range? Is the battery's app open on a phone (it takes one connection at a time)?");
        return 0;
      }
      s->conn = ev->connect.conn_handle;
      s->hNotify = s->hWrite = s->hAuth = s->hCccd = 0;
      s->jNotify = s->jWrite = 0;
      s->gNotify = s->gWrite = 0;
      s->bNotify = s->bWrite = 0;
      s->nDefs = 0;
      s->uuids[0] = 0;
      s->kind = Kind::Unknown;
      s->haveProduct = false;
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
  if (ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data)) return 0;
  bool ff00 = false, fa00 = false;  // JBD's service; Basen's (RoamXD-... Roamers)
  for (int i = 0; i < f.num_uuids16; i++) ff00 = ff00 || f.uuids16[i].value == 0xFF00, fa00 = fa00 || f.uuids16[i].value == 0xFA00;
  char name[24] = "";
  if (f.name && f.name_len) snprintf(name, sizeof name, "%.*s", (int)std::min<int>(f.name_len, sizeof name - 1), (const char*)f.name);
  Kind kind = Kind::Unknown;
  if (!strncmp(name, "XDZN", 4) || !strncmp(name, "WT", 2)) kind = Kind::WattCycle;
  else if (fa00 || (!ff00 && !strncasecmp(name, "roam", 4))) kind = Kind::Basen;
  else if (ff00 || ((name[0] == 'S' || name[0] == 'D') && name[1] == 'P' && name[2] >= '0' && name[2] <= '9') || !strncasecmp(name, "JBD", 3) ||
           !strncasecmp(name, "xiaoxiang", 9))
    kind = Kind::Jbd;
  thermo::Sensor th;
  const bool isThermo = thermo::find(a, th);
  std::lock_guard<std::mutex> g(lock);
  bool found = false;
  for (size_t i = 0; i < seen.size(); i++)
    if (!strcmp(seen[i].addr, a)) {
      seen[i].rssi = ev->disc.rssi;
      if (kind != Kind::Unknown) seen[i].kind = kind;
      if (name[0]) snprintf(seen[i].name, sizeof seen[i].name, "%s", name);
      seenAddr[i] = ev->disc.addr;
      found = true;
    }
  // anything with a name (not a thermometer) goes on the list, so a battery the bridge doesn't recognise can
  // still be chosen on the phone page; one it recognises takes the place of an unknown one when the list is full
  if (!found && !isThermo && (name[0] || kind != Kind::Unknown)) {
    Seen n;
    snprintf(n.addr, sizeof n.addr, "%s", a);
    snprintf(n.name, sizeof n.name, "%s", name[0] ? name : kind == Kind::Jbd ? "JBD BMS" : kind == Kind::Basen ? "Basen BMS" : "WattCycle");
    n.rssi = ev->disc.rssi;
    n.kind = kind;
    int put = seen.size() < 24 ? (int)seen.size() : -1;
    for (size_t i = 0; put < 0 && kind != Kind::Unknown && i < seen.size(); i++)
      if (seen[i].kind == Kind::Unknown) put = (int)i;
    if (put == (int)seen.size()) seen.push_back(n), seenAddr.push_back(ev->disc.addr);
    else if (put >= 0) seen[put] = n, seenAddr[put] = ev->disc.addr;
  }
  for (int i = 0; i < nSlots; i++)
    if (!strcmp(slots[i].pub.addr, a)) {
      slots[i].addr = ev->disc.addr;
      slots[i].typeKnown = true;
      slots[i].pub.rssi = ev->disc.rssi;
      if (name[0]) snprintf(slots[i].pub.name, sizeof slots[i].pub.name, "%s", name);
      if (slots[i].pub.kind == Kind::Unknown) slots[i].pub.kind = kind;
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
static bool send(Slot& s, const uint8_t* req, size_t reqLen, uint8_t* out, size_t& len) {
  {
    std::lock_guard<std::mutex> g(lock);
    s.rxLen = 0;
    s.frameLen = 0;
  }
  xSemaphoreTake(s.got, 0);
  if (ble_gattc_write_no_rsp_flat(s.conn, s.hWrite, req, reqLen)) return false;
  if (xSemaphoreTake(s.got, pdMS_TO_TICKS(ANSWER_MS)) != pdTRUE) return false;
  std::lock_guard<std::mutex> g(lock);
  len = s.frameLen;
  memcpy(out, s.frame, len);
  return len > 0;
}

static bool ask(Slot& s, uint8_t head, uint16_t dp, uint8_t* out, size_t& len) {
  uint8_t req[11];
  buildRead(head, dp, req);
  return send(s, req, sizeof req, out, len);
}

/** A JBD BMS: asks for `cmd` and checks the answer. */
static bool askJbd(Slot& s, uint8_t cmd, uint8_t* out, const uint8_t*& data, size_t& len) {
  uint8_t req[7];
  size_t n = 0, rl = jbd::buildRead(cmd, req);
  uint8_t c;
  return send(s, req, rl, out, n) && jbd::parseFrame(out, n, c, data, len) && c == cmd;
}

static void gotReading(Slot& s, const Reading& r) {
  std::lock_guard<std::mutex> g(lock);
  s.pub.r = r;
  s.pub.updatedMs = millis();
  s.pub.link = Link::Reading;
  s.pub.problem[0] = 0;
  s.fails = 0;
  s.connFails = 0;
}

static void pollJbd(Slot& s) {
  static uint8_t f[320];
  const uint8_t* d;
  size_t dl;
  if (!s.haveProduct && askJbd(s, jbd::CMD_NAME, f, d, dl)) {
    Product p;
    jbd::parseName(d, dl, p);
    std::lock_guard<std::mutex> g(lock);
    s.pub.p = p;
    s.haveProduct = true;
    ESP_LOGI(TAG, "%s: JBD BMS %s", s.pub.addr, p.firmware);
  }
  Reading r;
  Warnings w;
  if (!askJbd(s, jbd::CMD_BASIC, f, d, dl) || !jbd::parseBasic(d, dl, r, w)) {
    if (++s.fails >= 4) dropConnection(s, s.pub.updatedMs ? "It stopped answering; connecting again."
                                                         : "Connected, but it doesn't answer. Is the BMS's phone app connected?");
    return;
  }
  {
    std::lock_guard<std::mutex> g(lock);
    for (int c = 0; c < MAX_CELLS; c++) r.cellV[c] = s.pub.r.cellV[c];  // kept until the cells' answer
  }
  if (askJbd(s, jbd::CMD_CELLS, f, d, dl)) jbd::parseCells(d, dl, r);
  for (int c = r.cells; c < MAX_CELLS; c++) r.cellV[c] = NAN;
  gotReading(s, r);
  std::lock_guard<std::mutex> g(lock);
  s.pub.w = w;
}

/** A Basen BMS (Roamer SMART2/3): asks for `type` and checks the answer. */
static bool askBasen(Slot& s, uint8_t type, uint8_t* out, const uint8_t*& data, size_t& len) {
  uint8_t req[9];
  size_t n = 0, rl = basen::buildRead(type, req);
  uint8_t t;
  return send(s, req, rl, out, n) && basen::parseFrame(out, n, t, data, len) && t == type;
}

static void pollBasen(Slot& s) {
  static uint8_t f[320];
  const uint8_t* d;
  size_t dl;
  Reading r;
  Warnings w;
  {
    std::lock_guard<std::mutex> g(lock);
    r = s.pub.r;  // capacity, cycles and cells are kept until asked again
    w = s.pub.w;
  }
  if (!askBasen(s, basen::T_STATUS, f, d, dl) || !basen::parseStatus(d, dl, r, w)) {
    if (++s.fails >= 4) dropConnection(s, s.pub.updatedMs ? "It stopped answering; connecting again."
                                                         : "Connected, but it doesn't answer. Is the battery's phone app connected?");
    return;
  }
  const bool slow = s.polls++ % WARN_EVERY == 0;  // every 30 s
  if ((slow || std::isnan(r.designAh)) && askBasen(s, basen::T_INFO, f, d, dl)) basen::parseInfo(d, dl, r);
  if (askBasen(s, basen::T_CELLS1, f, d, dl)) {
    for (float& v : r.cellV) v = NAN;
    r.cells = 0;
    if (basen::parseCells(basen::T_CELLS1, d, dl, r) == 12 && askBasen(s, basen::T_CELLS2, f, d, dl)) basen::parseCells(basen::T_CELLS2, d, dl, r);
  }
  uint32_t bits;
  if (slow && askBasen(s, basen::T_BALANCE, f, d, dl) && basen::parseBalancing(d, dl, bits)) w.balancing = bits;
  if (!s.haveProduct) {
    std::lock_guard<std::mutex> g(lock);
    snprintf(s.pub.p.firmware, sizeof s.pub.p.firmware, "Basen BMS");
    s.haveProduct = true;
  }
  gotReading(s, r);
  std::lock_guard<std::mutex> g(lock);
  s.pub.w = w;
}

static void poll(Slot& s) {
  if (s.kind == Kind::Jbd) {
    pollJbd(s);
    return;
  }
  if (s.kind == Kind::Basen) {
    pollBasen(s);
    return;
  }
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
    if (parseAnalog(d, dl, r)) gotReading(s, r);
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
  const std::vector<Wanted> want = parseWanted(addrs);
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
    snprintf(s.pub.addr, sizeof s.pub.addr, "%s", w.addr.c_str());
    parseAddr(w.addr, s.addr);
    s.pub.chosen = s.pub.kind = w.kind;
    for (size_t k = 0; k < seen.size(); k++)
      if (w.addr == seen[k].addr) {
        s.addr = seenAddr[k];
        s.typeKnown = true;
        s.pub.rssi = seen[k].rssi;
        snprintf(s.pub.name, sizeof s.pub.name, "%s", seen[k].name);
        if (w.kind == Kind::Unknown) s.pub.kind = seen[k].kind;
      }
    snprintf(s.pub.problem, sizeof s.pub.problem, "Not heard yet. Close its phone app (or turn the phone's Bluetooth off): it talks to one thing at a time.");
    nSlots++;
  }
}

/** Fewer batteries saved than wanted: save the strongest batteries heard that aren't saved yet. */
static void adoptNearby(const Settings& st) {
  std::vector<Wanted> have = parseWanted(st.packAddrs);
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
    if (x.kind == Kind::Unknown) continue;  // only ones it recognises are picked by themselves
    bool dup = false;
    for (const auto& w : have) dup = dup || w.addr == x.addr;
    if (dup) continue;
    Wanted w;
    w.addr = x.addr;
    have.push_back(w);
    added = true;
    ESP_LOGI(TAG, "using %s (%s, %d dBm)", x.addr, x.name, x.rssi);
  }
  if (!added) return;
  net::setPackAddrs(joinWanted(have));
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
  // batteries it recognises first (a busy caravan park has plenty of stronger phones and TVs), then by strength
  std::sort(s.begin(), s.end(), [](const Seen& a, const Seen& b) {
    const bool ka = a.kind != Kind::Unknown, kb = b.kind != Kind::Unknown;
    return ka != kb ? ka : a.rssi > b.rssi;
  });
  return s;
}

int lastLookAgoS() { return lastScanEnd ? (int)((millis() - lastScanEnd) / 1000) : -1; }

void pauseFor(uint32_t ms) { pauseUntil = ms ? (millis() + ms) | 1 : 0; }

uint32_t pausedMs() {
  const uint32_t u = pauseUntil;
  return u && (int32_t)(u - millis()) > 0 ? u - millis() : 0;
}

}  // namespace wattcycle
