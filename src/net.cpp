#include "net.h"

#include <algorithm>
#include <ctime>
#include <mutex>
#include <strings.h>
#include <vector>

#ifndef GC_BRIDGE
#include "board.h"
#else
#include "thermo.h"
#include "wattcycle.h"
#endif
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/sha256.h"
#include "victron.h"
#include "model.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "ota.h"

#ifndef EH_VERSION
#define EH_VERSION "0.0.0"
#endif

static const char* TAG = "net";

namespace net {

static Settings S;
static std::mutex lock;
static volatile uint32_t version = 1;
static volatile bool ap = false, apBecauseNoWifi = false, haveIp = false;
// "Change Wi-Fi" on the screen: open the setup hotspot now, even while on Wi-Fi
static volatile bool apByHand = false, openRequested = false, closeRequested = false;
static volatile uint32_t apOpenedMs = 0;  // hand-opened hotspot: opened, or last seen with a phone on it
// why the last Wi-Fi attempt failed (ESP-IDF disconnect reason; 0 = none / connected)
static volatile uint8_t lastReason = 0;
static constexpr uint32_t AP_BY_HAND_MS = 10 * 60 * 1000;  // closes itself 10 minutes after the last phone left
// The saved Wi-Fi is tried twice, then the screen stops and opens the setup hotspot: a screen
// that keeps trying scans every channel and throws the phone off the hotspot. It tries again
// every 2 minutes, but only when no phone has been on the hotspot for 2 minutes.
static constexpr int STA_TRIES = 2;
static constexpr uint32_t STA_RETRY_MS = 2 * 60 * 1000;
static volatile int staTries = 0;
static volatile bool staGaveUp = false;
static volatile uint32_t staGaveUpMs = 0, phoneSeenMs = 0;
// staHold: switching networks, don't reconnect on our own. staGen: bumped on every switch.
static volatile bool staHold = false;
static volatile uint32_t staGen = 0;
// Changing Wi-Fi on the screen: look for networks, then try one before saving it.
static std::vector<FoundWifi> found;
static volatile bool scanRequested = false, scanning = false;
static volatile bool joinRequested = false, joining = false;
static volatile uint8_t joinSt = (uint8_t)Join::Idle, joinReason = 0;
static std::string joinSsid, joinPass;
static uint32_t joinStartMs = 0;
static char ipStr[16] = "";
static uint32_t staStartMs = 0, connectedSinceMs = 0;
static std::vector<std::string> networks;
static int pinFails = 0;
static uint32_t pinLockedUntil = 0;
static esp_netif_t *staIf = nullptr, *apIf = nullptr;
static bool sntpStarted = false;

static const char* AP_NAME = AP_NAME_STR;
static const char* AP_IP = "192.168.4.1";

Settings settings() {
  std::lock_guard<std::mutex> g(lock);
  return S;
}
uint32_t settingsVersion() { return version; }
bool apMode() { return ap; }
// Marked open straight away, so the screen keeps showing the QR code while the
// hotspot starts (listing the nearby networks first takes a few seconds).
void openSetupHotspot() {
  apOpenedMs = millis();
  apByHand = true;
  openRequested = true;
}
void closeSetupHotspot() { closeRequested = true; }
bool setupHotspotByHand() { return apByHand; }
bool setupHotspotReady() { return apByHand && ap; }
int setupHotspotMinutesLeft() {
  if (!apByHand) return 0;
  const uint32_t gone = millis() - apOpenedMs;
  return gone >= AP_BY_HAND_MS ? 0 : (int)((AP_BY_HAND_MS - gone + 59999) / 60000);
}
bool connected() { return haveIp; }
static std::string plainQuotes(const std::string& in);
std::string ssidInUse() {
  wifi_ap_record_t info;
  // for the screen, whose fonts have no curly quotes ("Tim’s iPhone" -> "Tim's iPhone")
  if (haveIp && esp_wifi_sta_get_ap_info(&info) == ESP_OK) return plainQuotes(std::string((const char*)info.ssid));
  return "";
}
std::string address() {
  if (haveIp) return std::string("http://") + ipStr + "/";
  if (ap) return std::string("Join Wi-Fi \"") + AP_NAME + "\"";
  return "";
}

// Where things are on this screen, for the phone page's hints.
#define DEVICE_WORD "screen"  // the bridge's page says "bridge" instead (see page())
#ifdef GC_BRIDGE
#define SCREEN_SETTINGS "this page"
#define SCREEN_ADDRESS "in your router's list of devices (it is called victouch-bridge)"
#elif defined(GC_KNOB18)
#define SCREEN_SETTINGS "the round screen's Settings page (turn the knob)"
#define SCREEN_ADDRESS "on the round screen's Settings page"
#elif defined(GC_40)
#define SCREEN_SETTINGS "the screen's Settings page (swipe, or tap the arrows)"
#define SCREEN_ADDRESS "on the screen's Settings page"
#else
#define SCREEN_SETTINGS "the screen's Settings &amp; info page"
#define SCREEN_ADDRESS "at the bottom of the screen"
#endif

// ---- settings storage ------------------------------------------------------
static std::string getStr(nvs_handle_t h, const char* key, const std::string& def) {
  size_t len = 0;
  if (nvs_get_str(h, key, nullptr, &len) != ESP_OK || len == 0) return def;
  std::string v(len, '\0');
  nvs_get_str(h, key, v.data(), &len);
  v.resize(len ? len - 1 : 0);
  return v;
}

static void load() {
  nvs_handle_t h;
  if (nvs_open("vt", NVS_READONLY, &h) != ESP_OK) return;
  S.ssid = getStr(h, "ssid", "");
  S.pass = getStr(h, "pass", "");
  nvs_get_u8(h, "link", &S.link);
  if (S.link > LINK_VRM) S.link = LINK_LOCAL;
  S.vrmUser = getStr(h, "vrmuser", "");
  S.vrmToken = getStr(h, "vrmtok", "");
  S.host = getStr(h, "host", "");
  nvs_get_u16(h, "port", &S.mqttPort);
  S.mqttUser = getStr(h, "muser", "");
  S.mqttPass = getStr(h, "mpass", "");
  S.portalId = getStr(h, "portal", "");
  uint8_t u8 = 0;
  if (nvs_get_u8(h, "demo", &u8) == ESP_OK) S.demo = u8;
  S.tz = getStr(h, "tz", S.tz);
  nvs_get_u8(h, "bright", &S.brightness);
  nvs_get_u8(h, "acname", &S.acName);
  if (S.acName >= AC_NAME_CHOICES) S.acName = 0;
  nvs_get_u8(h, "lowsoc", &S.lowSoc);
  if (nvs_get_u8(h, "celsius", &u8) == ESP_OK) S.celsius = u8;
  nvs_get_u8(h, "palette", &S.palette);
  if (S.palette >= PALETTES) S.palette = 0;
  nvs_get_u8(h, "theme", &S.theme);
  if (S.theme > 2) S.theme = 0;
  nvs_get_u8(h, "dimafter", &S.dimAfterMin);
  nvs_get_u8(h, "dimlevel", &S.dimLevel);
  nvs_get_u8(h, "sleepafter", &S.sleepAfterMin);
  nvs_get_u8(h, "home", &S.homeStyle);
  if (nvs_get_u8(h, "flip", &u8) == ESP_OK) S.flip = u8;
  if (nvs_get_u8(h, "nightdim", &u8) == ESP_OK) S.nightDim = u8;
  nvs_get_u16(h, "nstart", &S.nightStart);
  nvs_get_u16(h, "nend", &S.nightEnd);
  S.pinSalt = getStr(h, "psalt", "");
  S.pinHash = getStr(h, "phash", "");
  S.updateUrl = getStr(h, "updurl", "");
  S.packAddrs = getStr(h, "packs", "");
  nvs_get_u8(h, "npacks", &S.packCount);
  if (S.packCount < 1 || S.packCount > 4) S.packCount = 2;
  S.thermometers = getStr(h, "gvs", "");
  {
    uint8_t on = 0;
    nvs_get_u8(h, "chgon", &on);
    S.chgSched = on;
    nvs_get_u16(h, "chgfrom", &S.chgFrom);
    nvs_get_u16(h, "chgto", &S.chgTo);
    nvs_get_u8(h, "chgsoc", &S.chgMinSoc);
    if (S.chgFrom >= 24 * 60) S.chgFrom = 10 * 60;
    if (S.chgTo >= 24 * 60) S.chgTo = 15 * 60;
    if (S.chgMinSoc > 90) S.chgMinSoc = 30;
  }
  nvs_close(h);
}

static void save() {
  nvs_handle_t h;
  if (nvs_open("vt", NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_str(h, "ssid", S.ssid.c_str());
  nvs_set_str(h, "pass", S.pass.c_str());
  nvs_set_u8(h, "link", S.link);
  nvs_set_str(h, "vrmuser", S.vrmUser.c_str());
  nvs_set_str(h, "vrmtok", S.vrmToken.c_str());
  nvs_set_str(h, "host", S.host.c_str());
  nvs_set_u16(h, "port", S.mqttPort);
  nvs_set_str(h, "muser", S.mqttUser.c_str());
  nvs_set_str(h, "mpass", S.mqttPass.c_str());
  nvs_set_str(h, "portal", S.portalId.c_str());
  nvs_set_u8(h, "demo", S.demo ? 1 : 0);
  nvs_set_str(h, "tz", S.tz.c_str());
  nvs_set_u8(h, "bright", S.brightness);
  nvs_set_u8(h, "acname", S.acName);
  nvs_set_u8(h, "lowsoc", S.lowSoc);
  nvs_set_u8(h, "celsius", S.celsius ? 1 : 0);
  nvs_set_u8(h, "palette", S.palette);
  nvs_set_u8(h, "theme", S.theme);
  nvs_set_u8(h, "dimafter", S.dimAfterMin);
  nvs_set_u8(h, "dimlevel", S.dimLevel);
  nvs_set_u8(h, "sleepafter", S.sleepAfterMin);
  nvs_set_u8(h, "home", S.homeStyle);
  nvs_set_u8(h, "flip", S.flip ? 1 : 0);
  nvs_set_u8(h, "nightdim", S.nightDim ? 1 : 0);
  nvs_set_u16(h, "nstart", S.nightStart);
  nvs_set_u16(h, "nend", S.nightEnd);
  nvs_set_str(h, "psalt", S.pinSalt.c_str());
  nvs_set_str(h, "phash", S.pinHash.c_str());
  nvs_set_str(h, "updurl", S.updateUrl.c_str());
  nvs_set_str(h, "packs", S.packAddrs.c_str());
  nvs_set_u8(h, "npacks", S.packCount);
  nvs_set_str(h, "gvs", S.thermometers.c_str());
  nvs_set_u8(h, "chgon", S.chgSched ? 1 : 0);
  nvs_set_u16(h, "chgfrom", S.chgFrom);
  nvs_set_u16(h, "chgto", S.chgTo);
  nvs_set_u8(h, "chgsoc", S.chgMinSoc);
  nvs_commit(h);
  nvs_close(h);
  version = version + 1;
}

void setTheme(uint8_t theme) {
  std::lock_guard<std::mutex> g(lock);
  S.theme = theme % 3;
  save();
}

void setPackAddrs(const std::string& addrs) {
  std::lock_guard<std::mutex> g(lock);
  S.packAddrs = addrs;
  save();
}

void setPalette(uint8_t palette) {
  std::lock_guard<std::mutex> g(lock);
  S.palette = palette % PALETTES;
  save();
}

void setDimAfter(uint8_t minutes) {
  std::lock_guard<std::mutex> g(lock);
  S.dimAfterMin = minutes;
  save();
}

void setSleepAfter(uint8_t minutes) {
  std::lock_guard<std::mutex> g(lock);
  S.sleepAfterMin = minutes;
  save();
}

void setFlip(bool on) {
  std::lock_guard<std::mutex> g(lock);
  S.flip = on;
  save();
}

void setHomeStyle(uint8_t style) {
  std::lock_guard<std::mutex> g(lock);
  S.homeStyle = style % HOME_STYLES;
  save();
}

void setBrightness(uint8_t percent) {
  std::lock_guard<std::mutex> g(lock);
  S.brightness = (uint8_t)constrain((int)percent, 5, 100);
  save();
}

int wifiRssi() {
  wifi_ap_record_t r;
  return haveIp && esp_wifi_sta_get_ap_info(&r) == ESP_OK ? r.rssi : 0;
}


void factoryReset() {
  nvs_handle_t h;
  if (nvs_open("vt", NVS_READWRITE, &h) == ESP_OK) {
    nvs_erase_all(h);
    nvs_commit(h);
    nvs_close(h);
  }
  ESP_LOGW(TAG, "settings cleared, restarting");
  vTaskDelay(pdMS_TO_TICKS(300));
  esp_restart();
}

// ---- PIN -------------------------------------------------------------------
static std::string hashPin(const std::string& pin, const std::string& salt) {
  uint8_t out[32];
  const std::string s = salt + ":" + pin;
  mbedtls_sha256((const uint8_t*)s.data(), s.size(), out, 0);
  for (int i = 0; i < 5000; i++) mbedtls_sha256(out, 32, out, 0);  // slow guessing down a little
  char hex[65];
  for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", out[i]);
  return hex;
}

/** "" when the PIN is accepted (or none is set), otherwise a message. Caller holds `lock`. */
static std::string checkPin(const std::string& pin) {
  if (S.pinHash.empty()) return "";
  if (millis() < pinLockedUntil) return "Too many wrong PINs. Wait " + std::to_string((pinLockedUntil - millis()) / 1000 + 1) + " seconds.";
  if (hashPin(pin, S.pinSalt) == S.pinHash) {
    pinFails = 0;
    return "";
  }
  pinFails++;
  if (pinFails >= 5) pinLockedUntil = millis() + 60000UL * (1UL << std::min(pinFails - 5, 4));
  return "Wrong PIN.";
}

// ---- pages -----------------------------------------------------------------
static std::string esc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (c == '\'') o += "&#39;";
    else o += c;
  }
  return o;
}

static const char* STYLE = R"CSS(
:root{--bg:#0b0a0d;--card:#18151b;--ink:#ffffff;--muted:#a39ca8;--line:#2c2830;--acc:#3d8edb;--bad:#ffb020}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 -apple-system,"Segoe UI",Roboto,Arial,sans-serif}
main{max-width:560px;margin:0 auto;padding:22px 16px 48px}h1{font-size:26px;margin:4px 0 4px}p.l{color:var(--muted);margin:0 0 18px}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;margin-bottom:14px}
.card h2{font-size:13px;letter-spacing:.12em;text-transform:uppercase;color:var(--muted);margin:0 0 12px}
label{display:block;font-size:14px;font-weight:600;margin:10px 0 6px}
input,select{width:100%;height:46px;padding:0 12px;font:inherit;color:var(--ink);background:var(--bg);border:1px solid var(--line);border-radius:10px}
.row{display:grid;grid-template-columns:1fr 1fr;gap:10px}.chk{display:flex;gap:10px;align-items:center;margin-top:12px}.chk input{width:22px;height:22px}
button{width:100%;height:50px;margin-top:6px;border:0;border-radius:12px;background:var(--acc);color:#ffffff;font:inherit;font-weight:700;font-size:17px}
.help{color:var(--muted);font-size:14px;margin:8px 0 0}button.sec{background:var(--line)}button[hidden]{display:none}
input[type=file]{height:auto;padding:10px}.tou{border-top:1px solid var(--line);padding-top:10px;margin-top:10px}.tou[hidden]{display:none}progress{width:100%;height:10px;accent-color:var(--acc);margin-top:10px}.ok{color:var(--acc)}.bad{color:var(--bad)}.kv{display:flex;justify-content:space-between;gap:12px;padding:4px 0}
)CSS";

[[maybe_unused]] static const char* TZS[][2] = {
    {"AEST-10AEDT,M10.1.0,M4.1.0/3", "Sydney, Melbourne, Canberra, Hobart"},
    {"AEST-10", "Brisbane"},
    {"ACST-9:30ACDT,M10.1.0,M4.1.0/3", "Adelaide"},
    {"ACST-9:30", "Darwin"},
    {"AWST-8", "Perth"},
    {"NZST-12NZDT,M9.5.0,M4.1.0/3", "New Zealand"},
    {"GMT0BST,M3.5.0/1,M10.5.0", "UK, Ireland"},
    {"CET-1CEST,M3.5.0,M10.5.0/3", "Central Europe"},
    {"EET-2EEST,M3.5.0/3,M10.5.0/4", "Eastern Europe"},
    {"EST5EDT,M3.2.0,M11.1.0", "US Eastern"},
    {"CST6CDT,M3.2.0,M11.1.0", "US Central"},
    {"MST7MDT,M3.2.0,M11.1.0", "US Mountain"},
    {"PST8PDT,M3.2.0,M11.1.0", "US Pacific"},
    {"UTC0", "UTC"},
};

static const char* OTA_JS = R"JS(
(()=>{const l=document.getElementById('link');if(!l)return;l.onchange=()=>{const v=l.value=='1',p=document.getElementById('portal');
document.getElementById('loc').hidden=v;document.getElementById('vrm').hidden=!v;p.placeholder=v?'needed for VRM':'found by itself';
p.labels[0].textContent=v?'Portal ID':'Portal ID (optional)';};})();
(()=>{const b=document.getElementById('restart'),m=document.getElementById('rmsg');if(!b)return;
b.onclick=async()=>{if(!confirm('Restart the screen? It takes about 20 seconds.'))return;const p=(document.getElementById('pin')||{}).value||'';
try{const r=await fetch('/restart',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'pin='+encodeURIComponent(p)});
const j=await r.json();if(!r.ok){m.textContent=j.error||'Something went wrong.';return;}m.textContent='Restarting... this page reloads in 25 seconds.';setTimeout(()=>location.reload(),25000);}
catch(e){m.textContent='The screen did not answer.';}};})();
(()=>{const $=i=>document.getElementById(i),pin=()=>($('pin')||{}).value||'';let timer,latest='';
const busy=s=>s=='downloading'||s=='writing';
function show(j){latest=j.latest||'';$('olatest').textContent=j.latest||(j.state=='checking'?'checking...':'not checked yet');
$('omsg').textContent=j.state=='checking'?'Checking...':(j.problem&&!busy(j.state)?j.problem:(j.message||''));$('oprog').hidden=!busy(j.state);$('oprog').value=j.percent||0;
$('oinstall').hidden=!j.available||busy(j.state)||j.state=='done';if(j.available)$('oinstall').textContent='Install version '+j.latest;}
function restarting(){clearInterval(timer);$('omsg').textContent='Update installed. The screen is restarting - this page reloads in 30 seconds.';$('oprog').hidden=true;setTimeout(()=>location.reload(),30000);}
async function status(){const r=await fetch('/ota/status');const j=await r.json();show(j);return j;}
function poll(){clearInterval(timer);timer=setInterval(async()=>{try{const j=await status();if(j.state=='done')restarting();else if(!busy(j.state)&&j.state!='checking')clearInterval(timer);}catch(e){restarting();}},1500);}
async function post(u){try{const r=await fetch(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'pin='+encodeURIComponent(pin())});
const j=await r.json();if(!r.ok){$('omsg').textContent=j.error||'Something went wrong.';return false;}show(j);return true;}catch(e){$('omsg').textContent='The screen did not answer.';return false;}}
$('ocheck').onclick=async()=>{if(await post('/ota/check'))poll();};
$('oinstall').onclick=async()=>{if(confirm('Install version '+latest+'? The screen restarts when it is done (about a minute).')&&await post('/ota/install'))poll();};
$('oupload').onclick=()=>{const f=$('ofile').files[0];if(!f){$('omsg').textContent='Choose the firmware file first.';return;}
if(!confirm('Install '+f.name+'? The screen restarts when it is done.'))return;
const x=new XMLHttpRequest();x.open('POST','/update');x.setRequestHeader('X-PIN',pin());x.setRequestHeader('Content-Type','application/octet-stream');
$('oprog').hidden=false;$('oprog').value=0;$('omsg').textContent='Sending '+f.name+'...';
x.upload.onprogress=e=>{if(e.lengthComputable)$('oprog').value=Math.round(e.loaded*100/e.total);};
x.onload=()=>{let j={};try{j=JSON.parse(x.responseText);}catch(e){}if(x.status==200)restarting();else{$('oprog').hidden=true;$('omsg').textContent=j.error||'Update failed.';}};
x.onerror=()=>{$('oprog').hidden=true;$('omsg').textContent='The upload was cut off. The current version keeps running.';};x.send(f);};
status().then(j=>{if(busy(j.state)||j.state=='checking')poll();}).catch(()=>{});})();
)JS";

#ifdef GC_BRIDGE
// ---- battery bridge: what the batteries say, and which ones to read ------------------------
static std::string fmt(const char* f, double v) {
  char b[32];
  if (std::isnan(v)) return "-";
  snprintf(b, sizeof b, f, v);
  return b;
}

static std::string batteriesStatus() {
  static wattcycle::PackState ps[wattcycle::MAX_PACKS];  // ~0.5 KB each: not on the web server's stack
  static std::mutex psLock;
  std::lock_guard<std::mutex> g(psLock);
  const int n = wattcycle::packs(ps, wattcycle::MAX_PACKS);
  std::string h;
  if (!n) h += "<p class=help>No batteries chosen yet: looking for WattCycle, JBD and Basen (Roamer) batteries nearby...</p>";
  if (wattcycle::pausedMs())
    h += "<p class=help>Letting go of the batteries for another " + std::to_string((wattcycle::pausedMs() + 59999) / 60000) +
         " min, so the battery's phone app can connect.</p>";
  for (int i = 0; i < n; i++) {
    const wattcycle::PackState& p = ps[i];
    const wattcycle::Reading& r = p.r;
    const bool fresh = p.updatedMs && millis() - p.updatedMs < wattcycle::STALE_MS;
    h += "<h3 style='margin:14px 0 4px'>Battery " + std::to_string(i + 1) + " <small style='font-weight:400'>" +
         (p.kind == wattcycle::Kind::Unknown ? std::string() : wattcycle::kindName(p.kind, p.name)) + "</small> <small style='font-weight:400;color:#8a93a6'>" + esc(p.name[0] ? p.name : "") + " " +
         p.addr + (p.rssi ? " (" + std::to_string(p.rssi) + " dBm)" : std::string()) + "</small></h3>";
    if (!fresh) {
      h += "<p class=help>" + esc(p.problem[0] ? p.problem : "No reading yet.") + "</p>";
      if (!p.updatedMs) continue;
      h += "<p class=help>Last reading " + std::to_string((millis() - p.updatedMs) / 1000) + " s ago:</p>";
    }
    h += "<div class=kv><span>Charge</span><b>" + fmt("%.0f %%", r.soc) + " of " + fmt("%.0f Ah", r.designAh > 0 ? r.designAh : r.fullAh) + "</b></div>";
    // the BMS's own learnt figures (the Cerbo gets the design size; a learnt one can drift far off until a full charge)
    h += "<div class=kv><span>BMS has learnt</span><b>" + fmt("%.1f", r.remainAh) + " of " + fmt("%.1f Ah", r.fullAh) + "</b></div>";
    h += "<div class=kv><span>Now</span><b>" + fmt("%.2f V", r.volts) + ", " + fmt("%+.1f A", r.amps) + ", " + fmt("%.0f W", r.volts * r.amps) + "</b></div>";
    std::string cells;
    for (int c = 0; c < r.cells; c++) cells += (c ? " " : "") + fmt("%.3f", r.cellV[c]) + ((p.w.balancing >> c & 1) ? "*" : "");
    h += "<div class=kv><span>Cells (V)</span><b>" + cells + "</b></div>";
    std::string t = r.mosC == r.mosC || r.pcbC == r.pcbC ? "BMS " + fmt("%.1f", r.mosC) + ", board " + fmt("%.1f", r.pcbC) : std::string();
    for (int c = 0; c < r.nCellTemps; c++) t += (t.empty() ? "cells " : ", cells ") + fmt("%.1f", r.cellC[c]);
    h += "<div class=kv><span>Temperatures (C)</span><b>" + t + "</b></div>";
    h += "<div class=kv><span>Cycles, health</span><b>" + (r.cycles >= 0 ? std::to_string(r.cycles) : std::string("-")) + ", " + fmt("%.0f %%", r.soh) + "</b></div>";
    if (p.w.have)
      h += std::string("<div class=kv><span>BMS</span><b class=") + (p.w.prot1 || p.w.prot2 || p.w.fault ? "bad" : p.w.warn1 || p.w.warn2 ? "" : "ok") + ">" +
           (p.w.prot1 || p.w.prot2 || p.w.fault ? "protection on (" + fmt("%.0f", p.w.prot1) + "/" + fmt("%.0f", p.w.prot2) + "/" + fmt("%.0f", p.w.fault) + ")"
            : p.w.warn1 || p.w.warn2 ? "warning (" + fmt("%.0f", p.w.warn1) + "/" + fmt("%.0f", p.w.warn2) + ")"
                                     : std::string("all good")) +
           "</b></div>";
    if (p.p.firmware[0]) h += std::string("<div class=kv><span>") + (p.kind == wattcycle::Kind::WattCycle ? "BMS firmware" : "BMS") + "</span><b>" + esc(p.p.firmware) + (p.p.serial[0] ? ", serial " + esc(p.p.serial) : "") + "</b></div>";
  }
  return h;
}

/** AC charging times (charge_sched.h, bridge.cpp). */
static std::string chargeCard(const Settings& s) {
  char from[12], to[12];
  snprintf(from, sizeof from, "%02u:%02u", s.chgFrom / 60, s.chgFrom % 60);
  snprintf(to, sizeof to, "%02u:%02u", s.chgTo / 60, s.chgTo % 60);
  std::string h = "<div class=card><h2>AC charging times</h2><input type=hidden name=chgcard value=1>"
                  "<div class=chk><input type=checkbox id=chgon name=chgon";
  h += s.chgSched ? " checked" : "";
  h += std::string("><label for=chgon style='margin:0'>Only charge from AC between these times</label></div><div class=row><div><label for=chgfrom>From</label>"
                   "<input type=time id=chgfrom name=chgfrom value='") + from + "'></div><div><label for=chgto>Until</label><input type=time id=chgto name=chgto value='" + to +
       "'></div></div><label for=chgsoc>Charge anyway when the battery is below</label><select id=chgsoc name=chgsoc>";
  for (int v : {0, 10, 20, 30, 40, 50, 60})
    h += "<option value=" + std::to_string(v) + (s.chgMinSoc == v ? " selected" : "") + ">" + (v ? std::to_string(v) + " %" : std::string("never")) + "</option>";
  h += "</select><label for=tz>Time zone</label><select id=tz name=tz>";
  bool tzListed = false;
  for (auto& z : TZS) {
    tzListed = tzListed || s.tz == z[0];
    h += std::string("<option value='") + z[0] + "'" + (s.tz == z[0] ? " selected" : "") + ">" + z[1] + "</option>";
  }
  if (!tzListed) h += "<option value='" + esc(s.tz) + "' selected>" + esc(s.tz) + "</option>";
  h += "</select><div class=kv><span>Now</span><b>" + esc(victron::chargeStatus()) + "</b></div>"
       "<p class=help>Outside these times the bridge turns the MultiPlus's charge current down to 0: AC still runs the van, "
       "only the charging stops, and solar carries on as usual. Untick and Save and the normal charge current goes straight back. "
       "It only changes the MultiPlus's working memory, so switching the MultiPlus off and on also puts it back. "
       "If the bridge loses power while charging is stopped, the MultiPlus stays at 0 until then. "
       "Doesn't work with DVCC's \"Limit charge current\" on (the Cerbo sets the charge current itself then).</p></div>";
  return h;
}

/** The battery type choice: a = find out by itself, w = WattCycle, j = JBD. */
static std::string packTypeSelect(const std::string& name, wattcycle::Kind k) {
  using wattcycle::Kind;
  std::string h = "<select name=" + name + ">";
  h += std::string("<option value=a") + (k == Kind::Unknown ? " selected" : "") + ">Find out by itself</option>";
  h += std::string("<option value=w") + (k == Kind::WattCycle ? " selected" : "") + ">WattCycle</option>";
  h += std::string("<option value=j") + (k == Kind::Jbd ? " selected" : "") + ">JBD (Xiaoxiang, Overkill, some Roamers)</option>";
  h += std::string("<option value=b") + (k == Kind::Basen ? " selected" : "") + ">Basen (Roamer SMART2 / SMART3, RoamXD...)</option>";
  return h + "</select>";
}

static std::string batteriesCard(const Settings& s) {
  const std::vector<wattcycle::Wanted> saved = wattcycle::parseWanted(s.packAddrs);
  wattcycle::PackState ps[wattcycle::MAX_PACKS];
  const int np = wattcycle::packs(ps, wattcycle::MAX_PACKS);
  std::string h = "<div class=card><h2>Batteries</h2><input type=hidden name=pcard value=1>";
  if (saved.empty()) h += "<p class=help>None chosen yet. Tick yours below and pick the type, then Save.</p>";
  for (size_t i = 0; i < saved.size(); i++) {
    const std::string n = std::to_string(i);
    const char* nm = "";
    int rssi = 0;
    for (int k = 0; k < np; k++)
      if (saved[i].addr == ps[k].addr) nm = ps[k].name, rssi = ps[k].rssi;
    h += "<h3 style='margin:14px 0 4px'>Battery " + std::to_string(i + 1) + " <small style='font-weight:400;color:#8a93a6'>" + esc(nm) + " " +
         saved[i].addr + (rssi ? " (" + std::to_string(rssi) + " dBm)" : std::string()) + "</small></h3>";
    h += "<input type=hidden name=pa" + n + " value='" + saved[i].addr + "'><label>Type</label>" + packTypeSelect("pt" + n, saved[i].kind) +
         "<label><input type=checkbox name=px" + n + " value=1> Stop reading this one</label>";
  }
  // everything with a name heard nearby, so a battery the bridge doesn't recognise can be picked too
  std::string near;
  int j = 0;
  for (const auto& x : wattcycle::nearby()) {
    bool have = false;
    for (const auto& w : saved) have = have || w.addr == x.addr;
    if (have || j >= 24) continue;
    const std::string n = std::to_string(j++);
    const std::string what = x.kind == wattcycle::Kind::Unknown ? std::string("not recognised") : wattcycle::kindName(x.kind, x.name);
    near += "<div class=row><div><label><input type=checkbox name=padd" + n + " value='" + x.addr + "'> " + esc(x.name) + " <small>(" + what + ", " +
            x.addr + ", " + std::to_string(x.rssi) + " dBm)</small></label></div><div>" + packTypeSelect("paddt" + n, x.kind) + "</div></div>";
  }
  if ((int)saved.size() < wattcycle::MAX_PACKS) {
    h += near.empty() ? std::string("<p class=help>Nothing heard yet (the bridge listens every minute; reload this page in a while).</p>")
                      : "<p class=help>Heard nearby: batteries it recognises first, then everything else, strongest first:</p>" + near;
    const int ago = wattcycle::lastLookAgoS();
    h += "<p class=help>" + (ago < 0 ? std::string("Hasn't looked round yet.") : "Last looked round " + std::to_string(ago) + " s ago; " +
         std::to_string(wattcycle::nearby().size()) + " devices with a name heard so far.") +
         " A battery whose phone app is connected stops showing itself: close the app (and nRF Connect) first.</p>";
    h += "<label for=padda>Or add one by its Bluetooth address</label><div class=row><div><input id=padda name=padda autocomplete=off autocapitalize=off "
         "placeholder='aa:bb:cc:dd:ee:ff'></div><div>" + packTypeSelect("paddat", wattcycle::Kind::Unknown) + "</div></div>";
  }
  h += "<label for=npacks>How many batteries</label><select id=npacks name=npacks>";
  for (int i = 1; i <= wattcycle::MAX_PACKS; i++) h += "<option value=" + std::to_string(i) + (s.packCount == i ? " selected" : "") + ">" + std::to_string(i) + "</option>";
  h += "</select><p class=help>While fewer are chosen, the bridge adds the strongest WattCycle, JBD or Basen (Roamer) batteries it recognises by itself. "
       "Check they are yours (a neighbour's could be nearby): the address is in the battery app. \"Find out by itself\" works for WattCycle, "
       "JBD and Basen (Roamer SMART) batteries; pick the type when it doesn't. Up to " + std::to_string(wattcycle::MAX_PACKS) + ".</p>";
  h += "<button type=button class=sec id=bpause>Let the battery app connect (10 min)</button>"
       "<p class=help>A battery takes one Bluetooth connection at a time. While the bridge is reading it, the phone app (WattCycle, Roamer, Xiaoxiang) can't connect.</p></div>";
  return h;
}

/** "Inkbird IBS-TH2", "Govee H5075". */
static std::string thermoKind(const char* name) {
  const std::string m = thermo::modelOf(name);
  return std::string(thermo::brandOf(name)) + (m.empty() ? "" : " " + m);
}

/** What a Bluetooth thermometer says now, in a few words. */
static std::string thermoNow(const thermo::Sensor& x) {
  if (!x.updatedMs) return "heard, no reading yet";
  const uint32_t age = (millis() - x.updatedMs) / 1000;
  std::string t = fmt("%.1f C", x.tempC);
  if (!std::isnan(x.humidity)) t += ", " + fmt("%.0f %%", x.humidity);
  if (x.battery >= 0) t += ", battery " + std::to_string(x.battery) + " %";
  t += age < 60 ? ", " + std::to_string(age) + " s ago" : ", " + std::to_string(age / 60) + " min ago";
  return t;
}

static std::string thermoCard(const Settings& s) {
  static const char* TYPES[] = {"Battery", "Fridge", "Other (generic)"};
  const std::vector<thermo::Saved> saved = thermo::parseSaved(s.thermometers);
  std::string h = "<div class=card><h2>Bluetooth thermometers</h2>";
  if (saved.empty()) h += "<p class=help>None chosen yet. Tick the ones to pass on to the GX below, then Save.</p>";
  for (size_t i = 0; i < saved.size(); i++) {
    const thermo::Saved& g = saved[i];
    thermo::Sensor x;
    const bool heard = thermo::find(g.addr.c_str(), x);
    const bool fresh = heard && x.updatedMs && millis() - x.updatedMs < thermo::STALE_MS;
    const std::string n = std::to_string(i);
    h += "<h3 style='margin:14px 0 4px'>Sensor " + std::to_string(i + 1) + " <small style='font-weight:400;color:#8a93a6'>" +
         esc(heard && x.name[0] ? thermoKind(x.name) : "") + " " + g.addr + (heard ? " (" + std::to_string(x.rssi) + " dBm)" : std::string()) + "</small></h3>";
    h += std::string("<div class=kv><span>Now</span><b class=") + (fresh ? "ok" : "bad") + ">" + (heard ? esc(thermoNow(x)) : std::string("not heard yet")) + "</b></div>";
    h += "<input type=hidden name=ga" + n + " value='" + g.addr + "'><div class=row><div><label for=gn" + n + ">Name on the GX</label><input id=gn" + n +
         " name=gn" + n + " maxlength=20 value='" + esc(g.name) + "'></div><div><label for=gt" + n + ">Shown as</label><select id=gt" + n + " name=gt" + n + ">";
    for (int t = 2; t >= 0; t--) h += "<option value=" + std::to_string(t) + (g.type == t ? " selected" : "") + ">" + TYPES[t] + "</option>";
    h += "</select></div></div><label><input type=checkbox name=gx" + n + " value=1> Stop passing this one on</label>";
  }
  int j = 0;
  std::string near;
  for (const thermo::Sensor& x : thermo::list()) {
    bool have = false;
    for (const auto& g : saved) have = have || g.addr == x.addr;
    if (have || j >= 8) continue;
    near += "<label><input type=checkbox name=gadd" + std::to_string(j++) + " value='" + x.addr + "'> " + esc(thermoKind(x.name)) + " " + x.addr +
            " (" + std::to_string(x.rssi) + " dBm): " + esc(thermoNow(x)) + "</label>";
  }
  if ((int)saved.size() < thermo::MAX_SENSORS) {
    h += near.empty() ? std::string("<p class=help>No other thermometers heard yet (the bridge listens every minute; reload this page in a while).</p>")
                      : "<p class=help>Heard nearby (warm one in your hand to tell which is which):</p>" + near;
  }
  h += "<p class=help>Each one shows on the GX as a temperature sensor (with humidity when it has it): Venus OS, VRM with graphs, and the screens' "
       "Sensors page. Inkbird IBS-TH2 and IBS-TH; Govee H5072, H5074, H5075, H5100-H5105, H5174, H5177, H5179 and the like. Up to " +
       std::to_string(thermo::MAX_SENSORS) + ". They need no pairing and their own phone apps keep working.</p></div>";
  return h;
}
#endif

static std::string page(const std::string& message, bool good) {
  const Live l = liveGet();
  const Settings s = settings();
  std::string h;
  h.reserve(9000);
  h += "<!doctype html><html lang=en><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><title>VicTouch</title><style>";
  h += STYLE;
#ifdef GC_BRIDGE
  h += "</style></head><body><main><h1>VicTouch battery bridge</h1><p class=l>Reads WattCycle, JBD and Basen (Roamer) batteries over Bluetooth and sends them to the Victron GX device.</p>";
#else
  h += "</style></head><body><main><h1>VicTouch</h1><p class=l>Settings for the Victron screen.</p>";
#endif
  if (!message.empty()) h += std::string("<div class='card ") + (good ? "ok" : "bad") + "'>" + esc(message) + "</div>";

  h += "<div class=card><h2>Status</h2>";
  h += "<div class=kv><span>Wi-Fi</span><b>" + (haveIp ? esc(ssidInUse()) + " (" + ipStr + ")" : std::string("not connected")) + "</b></div>";
#ifdef GC_BRIDGE
  h += std::string("<div class=kv><span>GX device</span><b class=") + (victron::connected() ? "ok" : "bad") + ">" + esc(victron::status()) + "</b></div>";
  h += batteriesStatus();
#else
  h += std::string("<div class=kv><span>GX device</span><b class=") + (l.ok ? "ok" : "bad") + ">" + esc(s.demo ? std::string("demo data") : victron::status()) + "</b></div>";
#endif
  if (l.portal[0] && !s.demo) h += std::string("<div class=kv><span>Portal ID</span><b>") + esc(l.portal) + "</b></div>";
  if (!l.ok && l.error[0]) h += "<p class=help>" + esc(l.error) + "</p>";
  if (l.ok) {
    char b[240];
    snprintf(b, sizeof b, "<div class=kv><span>Now</span><b>battery %.0f%%, solar %.0f W, loads %.0f W</b></div>", l.soc, l.solar * 1000, l.house * 1000);
    h += b;
  }
  h += "<div class=kv><span>Firmware</span><b>" EH_VERSION "</b></div>"
       "<button type=button class=sec id=restart>Restart " DEVICE_WORD "</button><p class=help id=rmsg>Settings and history are kept.";
  if (!s.pinHash.empty()) h += " Fill in your current PIN (at the bottom) first.";
  h += "</p></div>";

  h += "<form method=post action=/save>";
  h += "<div class=card><h2>Wi-Fi</h2><label for=ssid>Network</label><input id=ssid name=ssid list=nets autocomplete=off autocapitalize=off value='" +
       esc(s.ssid) + "'><datalist id=nets>";
  {
    std::lock_guard<std::mutex> g(lock);
    for (const auto& n : networks) h += "<option value='" + esc(n) + "'>";
  }
  h += "</datalist><label for=pass>Password</label><input id=pass name=pass type=password placeholder='";
  h += s.pass.empty() ? "Wi-Fi password" : "Saved - leave blank to keep";
  h += "'>";
  if (ap)
    h += "<p class=help>You're on the screen's own hotspot, which has no internet. If your phone offers to switch back to "
         "another Wi-Fi, choose to stay connected until you've pressed Save.</p>";
  h += "</div>";

#ifdef GC_BRIDGE
  const bool vrm = false;
  h += "<div class=card><h2>Victron GX device</h2>";
#else
  const bool vrm = s.link == LINK_VRM;
  h += std::string("<div class=card><h2>Victron GX device</h2><label for=link>Connect</label><select id=link name=link>"
       "<option value=0") + (vrm ? "" : " selected") + ">On this network (straight to the GX device)</option><option value=1" + (vrm ? " selected" : "") +
       ">From anywhere, through VRM (internet)</option></select>";
#endif
  // straight to the GX device on the same network
  h += std::string("<div id=loc") + (vrm ? " hidden" : "") +
       "><label for=host>GX device IP address</label><input id=host name=host inputmode=decimal autocomplete=off "
       "autocapitalize=off placeholder='192.168.1.20' value='" + esc(s.host) +
       "'><p class=help>Cerbo GX, Ekrano, Venus GX or a Raspberry Pi with Venus OS. Its address is under Settings, Ethernet or Wi-Fi on the GX device. "
       "Give it a fixed address in your router so it doesn't change. The screen and the GX device must be on the same network.</p>"
       "<label for=mpass>GX password (only if needed)</label><input id=mpass name=mpass type=password autocomplete=off placeholder='" +
       std::string(s.mqttPass.empty() ? "leave blank if Local network security is Unsecured" : "Saved - leave blank to keep (type - to clear)") +
       "'><div class=row><div><label for=port>MQTT port</label><input id=port name=port inputmode=numeric value='" + std::to_string(s.mqttPort) +
       "'></div><div><label for=muser>MQTT user name</label><input id=muser name=muser autocomplete=off autocapitalize=off placeholder='rarely needed' value='" +
       esc(s.mqttUser) +
       "'></div></div><p class=help>On the GX device switch on <b>Settings, Integrations, MQTT access</b> (older versions: Settings, Services, MQTT on LAN). "
       "From Venus OS 3.50, <b>Settings, General, Access &amp; Security, Local network security profile</b> must be <b>Weak</b> with the GX password entered above, or <b>Unsecured</b>. <b>Secured</b> doesn't work.</p></div>";
#ifdef GC_BRIDGE
  h += "<p class=help>The GX device also needs the free add-on <b>dbus-mqtt-devices</b>: see the install page (VicTouch, Battery bridge) for the one command that installs it.</p></div>";
  h += batteriesCard(s);
  h += thermoCard(s);
  h += chargeCard(s);
#else
  // through Victron's VRM MQTT servers
  h += std::string("<div id=vrm") + (vrm ? "" : " hidden") +
       "><label for=vrmuser>VRM email</label><input id=vrmuser name=vrmuser inputmode=email autocomplete=off autocapitalize=off placeholder='you@example.com' value='" +
       esc(s.vrmUser) + "'><label for=vrmtok>VRM access token</label><input id=vrmtok name=vrmtok type=password autocomplete=off placeholder='" +
       std::string(s.vrmToken.empty() ? "paste the token from VRM" : "Saved - leave blank to keep (type - to clear)") +
       "'><p class=help>Make a token on the VRM website: <b>vrm.victronenergy.com/access-tokens</b> (or your name at the top right, Preferences, "
       "Integrations, Access tokens), press Add, copy it and paste it here. Deleting it in VRM cuts the screen off at any time.</p>"
       "<p class=help>The GX device must be online in VRM, with <b>Settings, Integrations, MQTT access</b> on (older Venus OS: Settings, VRM online portal, "
       "VRM two-way communication). While this screen is on, the GX device sends its live data to VRM all the time: on mobile data in a van or boat, "
       "keep an eye on your data use.</p></div>";
  h += std::string("<label for=portal>Portal ID") + (vrm ? "" : " (optional)") +
       "</label><input id=portal name=portal autocomplete=off autocapitalize=off maxlength=15 placeholder='" + (vrm ? "needed for VRM" : "found by itself") +
       "' value='" + esc(s.portalId) +
       "'><p class=help>On the GX device: Settings, VRM online portal, VRM Portal ID. On the VRM website: the system's Settings, General.</p>"
       "<div class=chk><input type=checkbox id=demo name=demo value=1" + (s.demo ? " checked" : "") +
       "><label for=demo style='margin:0'>Show demo data instead</label></div>"
       "<p class=help>The screen only reads; it never changes anything on your system.</p></div>";

  h += "<div class=card><h2>System</h2><label for=acname>Call the AC input</label><select id=acname name=acname>";
  for (int i = 0; i < AC_NAME_CHOICES; i++) h += "<option value=" + std::to_string(i) + (s.acName == i ? " selected" : "") + ">" + AC_NAMES[i] + "</option>";
  h += "</select><div class=row><div><label for=lowsoc>Low battery warning (%)</label><input id=lowsoc name=lowsoc inputmode=numeric value='" +
       std::to_string(s.lowSoc) + "'></div><div><label for=units>Temperatures</label><select id=units name=units><option value=c" +
       (s.celsius ? " selected" : "") + ">Celsius</option><option value=f" + (!s.celsius ? " selected" : "") + ">Fahrenheit</option></select></div></div></div>";

  h += "<div class=card><h2>Screen</h2><label for=tz>Time zone</label><select id=tz name=tz>";
  bool tzListed = false;
  for (auto& z : TZS) {
    tzListed = tzListed || s.tz == z[0];
    h += std::string("<option value='") + z[0] + "'" + (s.tz == z[0] ? " selected" : "") + ">" + z[1] + "</option>";
  }
  if (!tzListed) h += "<option value='" + esc(s.tz) + "' selected>" + esc(s.tz) + "</option>";
  h += "</select><label for=palette>Colours</label><select id=palette name=palette>";
  for (int i = 0; i < PALETTES; i++) h += "<option value=" + std::to_string(i) + (s.palette == i ? " selected" : "") + ">" + PALETTE_NAMES[i] + "</option>";
#ifndef GC_KNOB18  // the knob keeps the round gauges
  h += "</select><label for=home>Home page</label><select id=home name=home>";
  static const char* HOME_TEXT[HOME_STYLES] = {"Round gauges", "Boxes, like the GX device's Overview"};
  for (int i = 0; i < HOME_STYLES; i++) h += "<option value=" + std::to_string(i) + (s.homeStyle == i ? " selected" : "") + ">" + HOME_TEXT[i] + "</option>";
#endif
  h += "</select><label for=theme>Theme</label><select id=theme name=theme>";
  static const char* THEME_TEXT[3] = {"Dark", "Light", "Auto: light by day, dark during the night hours below"};
  for (int i = 0; i < 3; i++) h += "<option value=" + std::to_string(i) + (s.theme == i ? " selected" : "") + ">" + THEME_TEXT[i] + "</option>";
  h += "</select><div class=row><div><label for=bright>Brightness (%)</label><input id=bright name=bright inputmode=numeric value='" + std::to_string(s.brightness) +
       "'></div><div><label for=dimlevel>Dimmed brightness (%)</label><input id=dimlevel name=dimlevel inputmode=numeric value='" + std::to_string(s.dimLevel) +
       "'></div></div><label for=dimafter>Dim the screen</label><select id=dimafter name=dimafter>";
  for (uint8_t m : DIM_CHOICES) {
    const std::string text = m == 0 ? "Never (always on)" : "After " + std::to_string(m) + (m == 1 ? " minute" : " minutes") + " without a touch";
    h += "<option value=" + std::to_string(m) + (s.dimAfterMin == m ? " selected" : "") + ">" + text + "</option>";
  }
  h += "</select><label for=sleepafter>Turn the screen off (a touch or the knob wakes it)</label><select id=sleepafter name=sleepafter>";
  for (uint8_t m : SLEEP_CHOICES) {
    const std::string text = m == 0 ? "Never" : "After " + std::to_string(m) + " minutes without a touch";
    h += "<option value=" + std::to_string(m) + (s.sleepAfterMin == m ? " selected" : "") + ">" + text + "</option>";
  }
  char ns[16], ne[16];
  snprintf(ns, sizeof ns, "%02u:%02u", s.nightStart / 60, s.nightStart % 60);
  snprintf(ne, sizeof ne, "%02u:%02u", s.nightEnd / 60, s.nightEnd % 60);
  h += std::string("</select><div class=chk><input type=checkbox id=nightdim name=nightdim value=1") + (s.nightDim ? " checked" : "") +
       "><label for=nightdim style='margin:0'>Also dim overnight</label></div>" +
       "<div class=chk><input type=checkbox id=flip name=flip value=1" + (s.flip ? " checked" : "") +
       "><label for=flip style='margin:0'>Upside down (picture and touch turned round)</label></div><div class=row><div><label for=nstart>From</label><input type=time id=nstart name=nstart value='" + ns +
       "'></div><div><label for=nend>Until</label><input type=time id=nend name=nend value='" + ne +
       "'></div></div><p class=help>Touching the screen brings it back to full brightness. Dimmed brightness 0 turns the backlight off.</p></div>";

#endif
  h += "<div class=card><h2>Firmware</h2><div class=kv><span>On this " DEVICE_WORD "</span><b>" EH_VERSION "</b></div>"
       "<div class=kv><span>Newest online</span><b id=olatest>-</b></div><p class=help id=omsg></p><progress id=oprog max=100 hidden></progress>"
       "<button type=button class=sec id=ocheck>Check for updates</button><button type=button id=oinstall hidden>Install update</button>"
       "<label for=ofile style='margin-top:16px'>Or install a firmware file (ends in -app.bin)</label><input type=file id=ofile accept='.bin'>"
       "<button type=button class=sec id=oupload>Install file</button>"
       "<label for=updurl style='margin-top:16px'>Update address (leave blank for the normal one)</label><input id=updurl name=updurl autocapitalize=off autocomplete=off placeholder='" +
       std::string(ota::DEFAULT_URL) + "' value='" + esc(s.updateUrl) +
       "'><p class=help>The screen looks for new versions when it starts and twice a day after that, but only installs one when you press Install (here or on " SCREEN_SETTINGS "). "
       "Only signed firmware is accepted. Your settings and history are kept. If a new version won't start, the screen goes back to the old one by itself.";
  if (!s.pinHash.empty()) h += " Fill in your current PIN below first.";
  h += "</p></div>";
  h += "<div class=card><h2>Settings PIN</h2>";
  if (!s.pinHash.empty()) h += "<label for=pin>Current PIN (needed to save)</label><input id=pin name=pin type=password inputmode=numeric autocomplete=off>";
  h += std::string("<label for=newpin>") + (s.pinHash.empty() ? "Set a PIN (optional, 4-8 digits)" : "New PIN (optional, 4-8 digits; 0000 removes it)") +
       "</label><input id=newpin name=newpin type=password inputmode=numeric autocomplete=off>"
#ifdef GC_BRIDGE
       "<p class=help>Forgot the PIN? Hold the bridge's <b>BOOT</b> button for 5 seconds: everything is wiped, Wi-Fi too.</p></div>";
#else
       "<p class=help>Forgot the PIN? Go to " SCREEN_SETTINGS " and hold <b>Reset all</b> for 5 seconds.</p></div>";
#endif
  h += "<button type=submit>Save</button></form></main><script>";
  h += OTA_JS;
#ifdef GC_BRIDGE
  h += "(()=>{const b=document.getElementById('bpause');if(b)b.onclick=async()=>{const p=(document.getElementById('pin')||{}).value||'';"
       "await fetch('/pause',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'pin='+encodeURIComponent(p)});location.reload();};})();";
  h += "</script></body></html>";
  // everything on this page that talks about "the screen" means the bridge
  for (auto [from, to] : {std::pair<const char*, const char*>{"The screen", "The bridge"}, {"the screen", "the bridge"}, {"this screen", "this bridge"},
                          {"Restart screen", "Restart bridge"}}) {
    for (size_t at = h.find(from); at != std::string::npos; at = h.find(from, at + strlen(to))) h.replace(at, strlen(from), to);
  }
#else
  h += "</script></body></html>";
#endif
  return h;
}

// ---- form parsing ------------------------------------------------------------
static std::string urlDecode(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '+') o += ' ';
    else if (s[i] == '%' && i + 2 < s.size()) {
      o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
      i += 2;
    } else o += s[i];
  }
  return o;
}

static std::string formField(const std::string& body, const char* name) {
  const std::string key = std::string(name) + "=";
  size_t p = 0;
  while (p < body.size()) {
    size_t e = body.find('&', p);
    if (e == std::string::npos) e = body.size();
    if (body.compare(p, key.size(), key) == 0) return urlDecode(body.substr(p + key.size(), e - p - key.size()));
    p = e + 1;
  }
  return "";
}

static bool hasField(const std::string& body, const char* name) {
  const std::string key = std::string(name) + "=";
  return body.compare(0, key.size(), key) == 0 || body.find("&" + key) != std::string::npos;
}

static std::string trim(std::string s) {
  while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && isspace((unsigned char)s[i])) i++;
  return s.substr(i);
}

// ---- HTTP handlers -------------------------------------------------------------
static esp_err_t sendPage(httpd_req_t* req, const char* status, const std::string& msg, bool good) {
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  const std::string h = page(msg, good);
  return httpd_resp_send(req, h.data(), h.size());
}

static esp_err_t handleRoot(httpd_req_t* req) { return sendPage(req, "200 OK", "", true); }

void restart() {
  ESP_LOGI(TAG, "restart requested");
  vTaskDelay(pdMS_TO_TICKS(300));
  esp_restart();
}

static void restartTask(void*);
/** Restart in a couple of seconds (after the reply is sent); right away if there's no memory for that. */
static void restartSoon() {
  if (xTaskCreate(restartTask, "restart", 2048, nullptr, 1, nullptr) != pdPASS) {
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
  }
}

static void restartTask(void*) {
  vTaskDelay(pdMS_TO_TICKS(2000));
  esp_restart();
}

// ---- firmware updates ------------------------------------------------------------
static std::string jsonEsc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += c;
    else if ((unsigned char)c >= 0x20) o += c;
  }
  return o;
}

static esp_err_t handleSave(httpd_req_t* req) {
  if (req->content_len > 4000) return sendPage(req, "400 Bad Request", "Form too large.", false);
  std::string body(req->content_len, '\0');
  size_t got = 0;
  while (got < body.size()) {
    const int r = httpd_req_recv(req, body.data() + got, body.size() - got);
    if (r <= 0) return ESP_FAIL;
    got += r;
  }
  auto parseHm = [](const std::string& v, uint16_t& out) -> bool {
    int hh, mm;
    if (sscanf(v.c_str(), "%d:%d", &hh, &mm) != 2 || hh < 0 || hh > 23 || mm < 0 || mm > 59) return false;
    out = (uint16_t)(hh * 60 + mm);
    return true;
  };
  std::string ssid = trim(formField(body, "ssid")), host = trim(formField(body, "host"));
  const long port = strtol(formField(body, "port").c_str(), nullptr, 10);
  const long bright = strtol(formField(body, "bright").c_str(), nullptr, 10);
  const long lowSoc = strtol(formField(body, "lowsoc").c_str(), nullptr, 10);
  const std::string newPin = formField(body, "newpin");
  std::string portalId = trim(formField(body, "portal"));
  for (char& c : portalId) c = (char)tolower((unsigned char)c);
  if (port < 1 || port > 65535) return sendPage(req, "400 Bad Request", "The MQTT port should be a number like 1883.", false);
  if (lowSoc < 0 || lowSoc > 90) return sendPage(req, "400 Bad Request", "The low battery warning should be 0 to 90 %.", false);
  for (char c : portalId)
    if (!isxdigit((unsigned char)c)) return sendPage(req, "400 Bad Request", "The Portal ID is 12 letters and numbers (0-9, a-f), e.g. c0619ab12345. Leave it empty to find it by itself.", false);
  for (char c : host)
    if (isspace((unsigned char)c) || c == '/' || c == ':') return sendPage(req, "400 Bad Request", "Enter just the GX device's address, e.g. 192.168.1.20.", false);
  // VRM: email, access token (pasted with or without the "Token " in front) and the portal ID
  const bool linkVrm = formField(body, "link") == "1";
  const std::string vrmUser = trim(formField(body, "vrmuser"));
  std::string vrmTok = trim(formField(body, "vrmtok"));
  if (vrmTok.size() > 6 && strncasecmp(vrmTok.c_str(), "Token ", 6) == 0) vrmTok = trim(vrmTok.substr(6));
  for (char c : vrmTok)
    if (isspace((unsigned char)c) || c == '\'' || c == '"') return sendPage(req, "400 Bad Request", "The VRM access token has a space or quote in it. Copy it again from VRM.", false);
  if (linkVrm && !hasField(body, "demo")) {
    const bool haveToken = vrmTok.size() > 1 || (vrmTok.empty() && !settings().vrmToken.empty());
    if (vrmUser.find('@') == std::string::npos || vrmUser.find(' ') != std::string::npos)
      return sendPage(req, "400 Bad Request", "Enter the email address you log in to VRM with.", false);
    if (!haveToken)
      return sendPage(req, "400 Bad Request", "Paste a VRM access token. Make one at vrm.victronenergy.com/access-tokens.", false);
    if (portalId.empty())
      return sendPage(req, "400 Bad Request", "Through VRM the screen needs the Portal ID: on the GX device, Settings, VRM online portal.", false);
  }
  const long palette = strtol(formField(body, "palette").c_str(), nullptr, 10);
  const long dimAfter = strtol(formField(body, "dimafter").c_str(), nullptr, 10);
  const long dimLevel = strtol(formField(body, "dimlevel").c_str(), nullptr, 10);
  uint16_t nStart = 20 * 60, nEnd = 7 * 60;
  const bool nightDim = hasField(body, "nightdim");
  const bool flip = hasField(body, "flip");
  if (nightDim && (!parseHm(trim(formField(body, "nstart")), nStart) || !parseHm(trim(formField(body, "nend")), nEnd) || nStart == nEnd))
    return sendPage(req, "400 Bad Request", "Night dimming: enter a start and end time, e.g. 20:00 until 07:00.", false);
  if (dimLevel < 0 || dimLevel > 100) return sendPage(req, "400 Bad Request", "Dimmed brightness should be 0 to 100 %.", false);
#ifdef GC_BRIDGE
  uint16_t chgFrom = 10 * 60, chgTo = 15 * 60;
  const bool chgCard = hasField(body, "chgcard"), chgOn = hasField(body, "chgon");
  if (chgCard && chgOn && (!parseHm(trim(formField(body, "chgfrom")), chgFrom) || !parseHm(trim(formField(body, "chgto")), chgTo) || chgFrom == chgTo))
    return sendPage(req, "400 Bad Request", "AC charging times: enter a start and end time, e.g. 10:00 until 15:00.", false);
#endif
  if (!newPin.empty() && newPin != "0000") {
    bool digits = newPin.size() >= 4 && newPin.size() <= 8;
    for (char c : newPin) digits = digits && isdigit((unsigned char)c);
    if (!digits) return sendPage(req, "400 Bad Request", "The PIN must be 4 to 8 digits.", false);
  }
  std::string pinErr;
  {
    std::lock_guard<std::mutex> g(lock);
    pinErr = checkPin(formField(body, "pin"));
  }
  if (!pinErr.empty()) return sendPage(req, "403 Forbidden", pinErr, false);
  bool wifiChanged;
  {
    std::lock_guard<std::mutex> g(lock);
    const std::string oldSsid = S.ssid, oldPass = S.pass;
    S.ssid = ssid;
    const std::string pass = formField(body, "pass");
    if (!pass.empty()) S.pass = pass;
    else if (ssid != oldSsid) S.pass = "";
    S.link = linkVrm ? LINK_VRM : LINK_LOCAL;
    S.vrmUser = vrmUser.substr(0, 100);
    if (vrmTok == "-") S.vrmToken.clear();
    else if (!vrmTok.empty()) S.vrmToken = vrmTok.substr(0, 200);  // blank keeps the saved token
    S.host = host;
    S.mqttPort = (uint16_t)port;
    S.mqttUser = trim(formField(body, "muser")).substr(0, 63);
    const std::string mp = formField(body, "mpass");
    if (mp == "-") S.mqttPass.clear();
    else if (!mp.empty()) S.mqttPass = mp.substr(0, 63);  // blank keeps the saved password
    S.portalId = portalId.substr(0, 15);
    S.demo = hasField(body, "demo");
    S.acName = (uint8_t)constrain(strtol(formField(body, "acname").c_str(), nullptr, 10), 0L, (long)AC_NAME_CHOICES - 1);
    S.lowSoc = (uint8_t)lowSoc;
    S.celsius = formField(body, "units") != "f";
    const std::string tz = formField(body, "tz");
    if (!tz.empty()) S.tz = tz;
    S.brightness = (uint8_t)constrain(bright, 5L, 100L);
    S.palette = (uint8_t)constrain(palette, 0L, (long)PALETTES - 1);
    if (hasField(body, "theme")) S.theme = (uint8_t)constrain(strtol(formField(body, "theme").c_str(), nullptr, 10), 0L, 2L);
    S.dimAfterMin = (uint8_t)constrain(dimAfter, 0L, 60L);
    S.dimLevel = (uint8_t)dimLevel;
    if (hasField(body, "home")) S.homeStyle = (uint8_t)constrain(strtol(formField(body, "home").c_str(), nullptr, 10), 0L, (long)HOME_STYLES - 1);
    if (hasField(body, "sleepafter")) S.sleepAfterMin = (uint8_t)constrain(strtol(formField(body, "sleepafter").c_str(), nullptr, 10), 0L, 120L);
    S.nightDim = nightDim;
    S.flip = flip;
    if (nightDim) S.nightStart = nStart, S.nightEnd = nEnd;
#ifdef GC_BRIDGE
    if (hasField(body, "pcard")) {
      // the batteries card: the chosen ones with their type (unless taken off), the ticked ones, a typed address
      std::string list;
      char k[12];
      int removed = 0;
      for (int i = 0; i < wattcycle::MAX_PACKS; i++) {
        snprintf(k, sizeof k, "pa%d", i);
        if (!hasField(body, k)) break;
        const std::string a = formField(body, k);
        snprintf(k, sizeof k, "px%d", i);
        if (hasField(body, k)) {
          removed++;
          continue;
        }
        snprintf(k, sizeof k, "pt%d", i);
        list += a + "=" + formField(body, k) + ",";
      }
      for (int j = 0; j < 24; j++) {
        snprintf(k, sizeof k, "padd%d", j);
        if (!hasField(body, k)) continue;
        const std::string a = formField(body, k);
        snprintf(k, sizeof k, "paddt%d", j);
        list += a + "=" + formField(body, k) + ",";
      }
      const std::string typed = trim(formField(body, "padda"));
      if (!typed.empty()) list += typed + "=" + formField(body, "paddat");
      std::vector<wattcycle::Wanted> v = wattcycle::parseWanted(list);
      if ((int)v.size() > wattcycle::MAX_PACKS) v.resize(wattcycle::MAX_PACKS);
      long n = hasField(body, "npacks") ? strtol(formField(body, "npacks").c_str(), nullptr, 10) : S.packCount;
      if (removed && n == S.packCount) n = (long)v.size();  // taken off: don't pick it again by itself
      if ((long)v.size() > n) n = (long)v.size();
      S.packCount = (uint8_t)constrain(n, 1L, (long)wattcycle::MAX_PACKS);
      S.packAddrs = wattcycle::joinWanted(v);
    }
    {
      // the thermometers card: the chosen ones (unless taken off), then the ticked new ones
      std::vector<thermo::Saved> v;
      char k[12];
      for (int i = 0; i < thermo::MAX_SENSORS; i++) {
        snprintf(k, sizeof k, "ga%d", i);
        if (!hasField(body, k)) break;
        thermo::Saved g;
        g.addr = formField(body, k);
        snprintf(k, sizeof k, "gx%d", i);
        if (hasField(body, k)) continue;
        snprintf(k, sizeof k, "gn%d", i);
        g.name = thermo::cleanName(formField(body, k));
        snprintf(k, sizeof k, "gt%d", i);
        g.type = (int)constrain(strtol(formField(body, k).c_str(), nullptr, 10), 0L, 2L);
        v.push_back(g);
      }
      for (int j = 0; j < 8; j++) {
        snprintf(k, sizeof k, "gadd%d", j);
        if (!hasField(body, k)) continue;
        thermo::Saved g;
        g.addr = formField(body, k);
        std::string tag = g.addr.size() == 17 ? g.addr.substr(12, 2) + g.addr.substr(15, 2) : "";
        for (char& c : tag) c = (char)toupper((unsigned char)c);
        thermo::Sensor x;
        g.name = std::string(thermo::find(g.addr.c_str(), x) ? thermo::brandOf(x.name) : "Sensor") + " " + tag;
        v.push_back(g);
      }
      // the setting is only rewritten when the card was on the page that was sent
      if (hasField(body, "ga0") || !v.empty()) S.thermometers = thermo::formatSaved(thermo::parseSaved(thermo::formatSaved(v)));
    }
    if (chgCard) {
      S.chgSched = chgOn;
      if (chgOn) S.chgFrom = chgFrom, S.chgTo = chgTo;
      if (hasField(body, "chgsoc")) S.chgMinSoc = (uint8_t)constrain(strtol(formField(body, "chgsoc").c_str(), nullptr, 10), 0L, 90L);
    }
#endif
    if (hasField(body, "updurl")) {
      const std::string u = trim(formField(body, "updurl"));
      S.updateUrl = u == ota::DEFAULT_URL ? "" : u;
    }
    if (newPin == "0000") {
      S.pinSalt.clear();
      S.pinHash.clear();
    } else if (!newPin.empty()) {
      char salt[17];
      snprintf(salt, sizeof salt, "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
      S.pinSalt = salt;
      S.pinHash = hashPin(newPin, S.pinSalt);
    }
    save();
    wifiChanged = S.ssid != oldSsid || S.pass != oldPass;
    setenv("TZ", S.tz.c_str(), 1);
    tzset();
  }
  if (wifiChanged) {
    restartSoon();
    return sendPage(req, "200 OK",
                    "Saved. The screen is restarting to join \"" + ssid +
                        "\". Reconnect your phone to that Wi-Fi, then open the address shown " SCREEN_ADDRESS ".",
                    true);
  }
  return sendPage(req, "200 OK", "Saved.", true);
}

// Live readings as JSON, for scripts and Home Assistant: /api/live
#ifdef GC_BRIDGE
static esp_err_t handleLive(httpd_req_t* req) {
  static wattcycle::PackState ps[wattcycle::MAX_PACKS];
  static std::mutex psLock;
  std::lock_guard<std::mutex> g(psLock);
  const int n = wattcycle::packs(ps, wattcycle::MAX_PACKS);
  auto num = [](float v) {
    char b[24];
    if (std::isnan(v)) return std::string("null");
    snprintf(b, sizeof b, "%.3f", v);
    return std::string(b);
  };
  std::string b = std::string("{\"gx\":\"") + jsonEsc(victron::status()) + "\",\"batteries\":[";
  for (int i = 0; i < n; i++) {
    const auto& p = ps[i];
    const auto& r = p.r;
    b += std::string(i ? "," : "") + "{\"address\":\"" + p.addr + "\",\"name\":\"" + jsonEsc(p.name) + "\",\"ageSeconds\":" +
         (p.updatedMs ? std::to_string((millis() - p.updatedMs) / 1000) : std::string("null")) + ",\"soc\":" + num(r.soc) + ",\"voltage\":" +
         num(r.volts) + ",\"current\":" + num(r.amps) + ",\"remainingAh\":" + num(r.remainAh) + ",\"fullAh\":" + num(r.fullAh) +
         ",\"cycles\":" + std::to_string(r.cycles) + ",\"soh\":" + num(r.soh) + ",\"mosC\":" + num(r.mosC) + ",\"cells\":[";
    for (int c = 0; c < r.cells; c++) b += (c ? "," : "") + num(r.cellV[c]);
    b += "],\"protection\":[" + std::to_string(p.w.prot1) + "," + std::to_string(p.w.prot2) + "," + std::to_string(p.w.fault) + "],\"balancing\":" +
         std::to_string(p.w.balancing) + "}";
  }
  b += "],\"thermometers\":[";
  int k = 0;
  for (const thermo::Saved& gs : thermo::parseSaved(net::settings().thermometers)) {
    thermo::Sensor x;
    const bool have = thermo::find(gs.addr.c_str(), x) && x.updatedMs;
    b += std::string(k++ ? "," : "") + "{\"address\":\"" + gs.addr + "\",\"name\":\"" + jsonEsc(gs.name) + "\",\"ageSeconds\":" +
         (have ? std::to_string((millis() - x.updatedMs) / 1000) : std::string("null")) + ",\"c\":" + (have ? num(x.tempC) : "null") +
         ",\"humidity\":" + (have ? num(x.humidity) : "null") + ",\"battery\":" + (have && x.battery >= 0 ? std::to_string(x.battery) : "null") + "}";
  }
  b += "]}";
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, b.data(), b.size());
}
#else
static esp_err_t handleLive(httpd_req_t* req) {
  const Live l = liveGet();
  auto num = [](float v) {
    char b[24];
    if (std::isnan(v)) return std::string("null");
    snprintf(b, sizeof b, "%.3f", v);
    return std::string(b);
  };
  std::string b = std::string("{\"ok\":") + (l.ok ? "true" : "false") + ",\"demo\":" + (l.demo ? "true" : "false") +
                  ",\"ageSeconds\":" + std::to_string(l.updatedMs ? (millis() - l.updatedMs) / 1000 : 0) + ",\"portal\":\"" + jsonEsc(l.portal) +
                  "\",\"power_kw\":{\"solar\":" + num(l.solar) + ",\"acIn\":" + num(l.acIn) + ",\"acLoads\":" + num(l.acLoad) + ",\"dcLoads\":" +
                  num(l.dcLoad) + ",\"battery\":" + num(l.battery) + "},\"battery\":{\"soc\":" + num(l.soc) + ",\"voltage\":" + num(l.battV) +
                  ",\"current\":" + num(l.battA) + ",\"temperature\":" + num(l.battTemp) + ",\"timeToGoMinutes\":" + num(l.ttgMin) + ",\"timeToFullMinutes\":" + num(timeToFullMin(l)) +
                  "},\"solar\":{\"todayKWh\":" + num(l.solarToday) + ",\"yesterdayKWh\":" + num(l.solarYesterday) + "},\"acIn\":{\"source\":\"" +
                  sourceName(l.acSource) + "\",\"connected\":" + (l.acConnected ? "true" : "false") + ",\"voltage\":" + num(l.acInV) +
                  "},\"state\":\"" + stateName(l.sysState) + "\",\"tanks\":[";
  for (int i = 0; i < l.nTanks; i++) b += std::string(i ? "," : "") + "{\"name\":\"" + jsonEsc(l.tanks[i].name) + "\",\"level\":" + num(l.tanks[i].level) + "}";
  b += "],\"temperatures\":[";
  for (int i = 0; i < l.nTemps; i++) b += std::string(i ? "," : "") + "{\"name\":\"" + jsonEsc(l.temps[i].name) + "\",\"c\":" + num(l.temps[i].c) + "}";
  b += std::string("],\"alarm\":\"") + jsonEsc(l.alarm) + "\"}";
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, b.data(), b.size());
}
#endif

static esp_err_t sendJson(httpd_req_t* req, const char* status, const std::string& body) {
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, body.data(), body.size());
}

static esp_err_t sendError(httpd_req_t* req, const char* status, const std::string& msg) {
  return sendJson(req, status, "{\"error\":\"" + jsonEsc(msg) + "\"}");
}

static esp_err_t sendOtaStatus(httpd_req_t* req) {
  static const char* NAMES[] = {"idle", "checking", "downloading", "writing", "done", "failed"};
  const ota::Status o = ota::status();
  const std::string body = std::string("{\"version\":\"" EH_VERSION "\",\"latest\":\"") + jsonEsc(o.latest) + "\",\"available\":" +
                           (ota::updateAvailable() ? "true" : "false") + ",\"state\":\"" + NAMES[(int)o.state] + "\",\"percent\":" +
                           std::to_string(o.percent) + ",\"message\":\"" + jsonEsc(o.message) + "\",\"problem\":\"" + jsonEsc(o.problem) + "\"}";
  return sendJson(req, "200 OK", body);
}

/** "" when the request may change things (right PIN, or no PIN set). */
static std::string otaPin(const std::string& pin) {
  std::lock_guard<std::mutex> g(lock);
  return checkPin(pin);
}

static std::string readSmallBody(httpd_req_t* req) {
  std::string body;
  if (req->content_len > 200) return body;
  body.resize(req->content_len);
  size_t got = 0;
  while (got < body.size()) {
    const int n = httpd_req_recv(req, body.data() + got, body.size() - got);
    if (n <= 0) return "";
    got += n;
  }
  return body;
}

static esp_err_t handleOtaStatus(httpd_req_t* req) { return sendOtaStatus(req); }

static esp_err_t handleRestart(httpd_req_t* req) {
  const std::string err = otaPin(formField(readSmallBody(req), "pin"));
  if (!err.empty()) return sendError(req, "403 Forbidden", err);
  ESP_LOGI(TAG, "restart from the phone page");
  const esp_err_t r = sendJson(req, "200 OK", "{\"ok\":true}");
  restartSoon();
  return r;
}

#ifdef GC_BRIDGE
static esp_err_t handlePause(httpd_req_t* req) {
  const std::string err = otaPin(formField(readSmallBody(req), "pin"));
  if (!err.empty()) return sendError(req, "403 Forbidden", err);
  wattcycle::pauseFor(10 * 60 * 1000);
  return sendJson(req, "200 OK", "{\"ok\":true}");
}
#endif

static esp_err_t handleOtaCheck(httpd_req_t* req) {
  const std::string err = otaPin(formField(readSmallBody(req), "pin"));
  if (!err.empty()) return sendError(req, "403 Forbidden", err);
  if (!connected()) return sendError(req, "409 Conflict", "The screen isn't on your home Wi-Fi, so it can't look online.");
  ota::checkNow();
  return sendOtaStatus(req);
}

static esp_err_t handleOtaInstall(httpd_req_t* req) {
  std::string err = otaPin(formField(readSmallBody(req), "pin"));
  if (!err.empty()) return sendError(req, "403 Forbidden", err);
  if (!ota::installOnline(err)) return sendError(req, "409 Conflict", err);
  return sendOtaStatus(req);
}

static esp_err_t handleUpload(httpd_req_t* req) {
  char pinBuf[24] = "";
  httpd_req_get_hdr_value_str(req, "X-PIN", pinBuf, sizeof pinBuf);
  std::string err = otaPin(pinBuf);
  if (!err.empty()) return sendError(req, "403 Forbidden", err);
  // The setup hotspot has no password, so never take firmware while it is open.
  if (!connected() || ap) return sendError(req, "409 Conflict", "Connect the screen to your home Wi-Fi first, then install updates from there.");
  if (!ota::uploadBegin(req->content_len, err)) return sendError(req, "400 Bad Request", err);
  ESP_LOGI(TAG, "firmware upload, %u bytes", (unsigned)req->content_len);
  const size_t CHUNK = 4096;
  char* buf = (char*)malloc(CHUNK);
  size_t left = req->content_len;
  bool ok = buf != nullptr;
  if (!ok) err = "out of memory";
  int timeouts = 0;
  while (ok && left > 0) {
    const int n = httpd_req_recv(req, buf, std::min(left, CHUNK));
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5) continue;
    if (n <= 0) {
      ok = false;
      err = "the upload was cut off";
      break;
    }
    timeouts = 0;
    ok = ota::uploadWrite(buf, n, err);
    left -= n;
  }
  free(buf);
  if (!ok) {
    ota::uploadAbort();
    ESP_LOGW(TAG, "upload failed: %s", err.c_str());
    return sendError(req, "400 Bad Request", err);
  }
  if (!ota::uploadEnd(err)) return sendError(req, "400 Bad Request", err);
  ESP_LOGI(TAG, "firmware uploaded, restarting");
  const esp_err_t r = sendOtaStatus(req);
  restartSoon();
  return r;
}

// Anything else (including phones' captive-portal checks) goes to the settings page.
static esp_err_t redirectHome(httpd_req_t* req, httpd_err_code_t) {
  const std::string loc = std::string("http://") + (ap && !haveIp ? AP_IP : ipStr) + "/";
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", loc.c_str());
  return httpd_resp_send(req, nullptr, 0);
}

static void startHttp() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.stack_size = 10240;
  cfg.lru_purge_enable = true;
  cfg.max_uri_handlers = 13;
  cfg.recv_wait_timeout = 10;
  httpd_handle_t server = nullptr;
  if (httpd_start(&server, &cfg) != ESP_OK) {
    ESP_LOGE(TAG, "web server didn't start");
    return;
  }
  httpd_uri_t root = {"/", HTTP_GET, handleRoot, nullptr};
  httpd_uri_t save = {"/save", HTTP_POST, handleSave, nullptr};
  httpd_uri_t live = {"/api/live", HTTP_GET, handleLive, nullptr};
  httpd_uri_t ostatus = {"/ota/status", HTTP_GET, handleOtaStatus, nullptr};
  httpd_uri_t ocheck = {"/ota/check", HTTP_POST, handleOtaCheck, nullptr};
  httpd_uri_t oinstall = {"/ota/install", HTTP_POST, handleOtaInstall, nullptr};
  httpd_uri_t upload = {"/update", HTTP_POST, handleUpload, nullptr};
  httpd_uri_t rst = {"/restart", HTTP_POST, handleRestart, nullptr};
  httpd_register_uri_handler(server, &root);
  httpd_register_uri_handler(server, &save);
  httpd_register_uri_handler(server, &live);
  httpd_register_uri_handler(server, &ostatus);
  httpd_register_uri_handler(server, &ocheck);
  httpd_register_uri_handler(server, &oinstall);
  httpd_register_uri_handler(server, &upload);
  httpd_register_uri_handler(server, &rst);
#ifdef GC_BRIDGE
  httpd_uri_t pause = {"/pause", HTTP_POST, handlePause, nullptr};
  httpd_register_uri_handler(server, &pause);
#endif
  httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, redirectHome);
}

// ---- captive-portal DNS: answer every name with our own address --------------
static void dnsTask(void*) {
  const int sock = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(53);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  bind(sock, (sockaddr*)&addr, sizeof addr);
  uint8_t buf[512];
  for (;;) {
    sockaddr_in from;
    socklen_t fl = sizeof from;
    const int n = recvfrom(sock, buf, sizeof buf - 16, 0, (sockaddr*)&from, &fl);
    if (n < 12 || !ap) continue;
    // Find the end of the question (name labels + type + class).
    int p = 12;
    while (p < n && buf[p]) p += buf[p] + 1;
    p += 5;
    if (p > n) continue;
    buf[2] = 0x81;  // response, recursion desired
    buf[3] = 0x80;  // recursion available, no error
    buf[6] = 0, buf[7] = 1;   // one answer
    buf[8] = buf[9] = buf[10] = buf[11] = 0;
    const uint8_t ans[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 192, 168, 4, 1};
    memcpy(buf + p, ans, sizeof ans);
    sendto(sock, buf, p + sizeof ans, 0, (sockaddr*)&from, fl);
  }
}

// ---- Wi-Fi -----------------------------------------------------------------
static void scan() {
  wifi_scan_config_t sc = {};
  // may be refused while a connection attempt is under way: try a few times
  bool ok = false;
  for (int i = 0; i < 8 && !ok; i++) {
    ok = esp_wifi_scan_start(&sc, true) == ESP_OK;
    if (!ok) vTaskDelay(pdMS_TO_TICKS(700));
  }
  if (!ok) return;
  uint16_t n = 20;
  wifi_ap_record_t recs[20];
  esp_wifi_scan_get_ap_records(&n, recs);
  std::vector<FoundWifi> f;
  for (int i = 0; i < n; i++) {
    const std::string s((const char*)recs[i].ssid);
    if (s.empty()) continue;
    auto same = std::find_if(f.begin(), f.end(), [&](const FoundWifi& w) { return w.ssid == s; });
    if (same == f.end()) f.push_back({s, recs[i].rssi, recs[i].authmode == WIFI_AUTH_OPEN});
    else if (recs[i].rssi > same->rssi) same->rssi = recs[i].rssi;
  }
  std::sort(f.begin(), f.end(), [](const FoundWifi& a, const FoundWifi& b) { return a.rssi > b.rssi; });
  std::lock_guard<std::mutex> g(lock);
  networks.clear();
  for (const auto& w : f) networks.push_back(w.ssid);
  found = std::move(f);
}

/** Leave the current network (if any) and start joining another: 2 goes, as always. */
static void switchSta(const std::string& ssid, const std::string& pass) {
  staHold = true;
  staGen = staGen + 1;
  esp_wifi_disconnect();
  haveIp = false;
  vTaskDelay(pdMS_TO_TICKS(300));
  wifi_config_t c = {};
  snprintf((char*)c.sta.ssid, sizeof c.sta.ssid, "%s", ssid.c_str());
  snprintf((char*)c.sta.password, sizeof c.sta.password, "%s", pass.c_str());
  esp_wifi_set_config(WIFI_IF_STA, &c);
  staGaveUp = false;
  staTries = 1;
  staStartMs = millis();
  staHold = false;
  esp_wifi_connect();
}

static void startAP(bool noWifi) {
  if (ap) return;
  ap = true;
  apBecauseNoWifi = noWifi;
  esp_wifi_set_mode(WIFI_MODE_APSTA);
  wifi_config_t c = {};
  strcpy((char*)c.ap.ssid, AP_NAME);
  c.ap.ssid_len = strlen(AP_NAME);
  c.ap.channel = 1;
  c.ap.max_connection = 4;
  c.ap.authmode = WIFI_AUTH_OPEN;
  esp_wifi_set_config(WIFI_IF_AP, &c);
  ESP_LOGI(TAG, "setup hotspot \"%s\" at %s", AP_NAME, AP_IP);
}

static void stopAP() {
  if (!ap) return;
  esp_wifi_set_mode(WIFI_MODE_STA);
  ap = false;
  ESP_LOGI(TAG, "setup hotspot closed");
}

static bool noApReason(uint8_t r) {
  return r == WIFI_REASON_NO_AP_FOUND || r == WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY ||
         r == WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD || r == WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD;
}

/** "Tim’s iPhone" and "Tim's iPhone" are the same network to a person: compare without quote styles. */
static std::string plainQuotes(const std::string& in) {
  std::string o;
  for (size_t i = 0; i < in.size(); i++) {
    const unsigned char c = in[i];
    if (c == 0xE2 && i + 2 < in.size() && (unsigned char)in[i + 1] == 0x80) {
      const unsigned char d = in[i + 2];
      if (d == 0x98 || d == 0x99) { o += '\''; i += 2; continue; }
      if (d == 0x9C || d == 0x9D) { o += '"'; i += 2; continue; }
    }
    if (c == 0xCA && i + 1 < in.size() && (unsigned char)in[i + 1] == 0xBC) { o += '\''; i++; continue; }
    o += (char)c;
  }
  while (!o.empty() && o.back() == ' ') o.pop_back();
  return o;
}

static bool badPassReason(uint8_t r) {
  return r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_AUTH_FAIL ||
         r == WIFI_REASON_MIC_FAILURE;
}
static bool refusedReason(uint8_t r) {
  return r == WIFI_REASON_ASSOC_FAIL || r == WIFI_REASON_CONNECTION_FAIL || r == WIFI_REASON_AUTH_EXPIRE;
}

std::string wifiProblem(bool brief) {
  const uint8_t r = lastReason;
  std::string ssid;
  {
    std::lock_guard<std::mutex> g(lock);
    ssid = S.ssid;
  }
  if (haveIp || !r || ssid.empty()) return "";
  // short enough for the round screen's status line (brief) or beside the 7" hint
  // (the screen's fonts have no curly quotes; cut on a whole character)
  ssid = plainQuotes(ssid);
  const size_t max = brief ? 16 : 20;
  if (ssid.size() > max) {
    size_t cut = max - 1;
    while (cut > 0 && ((unsigned char)ssid[cut] & 0xC0) == 0x80) cut--;
    ssid = ssid.substr(0, cut) + "...";
  }
  if (noApReason(r)) return brief ? "Can't find " + ssid : "Can't find Wi-Fi \"" + ssid + "\"";
  if (badPassReason(r)) return "Wrong Wi-Fi password";
  if (refusedReason(r)) return brief ? ssid + " won't let it join" : "\"" + ssid + "\" won't let the screen join";
  return "";  // other reasons: "Joining Wi-Fi..." as before
}

void scanWifi() {
  scanning = true;
  scanRequested = true;
}
bool wifiScanning() { return scanning; }
std::vector<FoundWifi> foundWifi() {
  std::lock_guard<std::mutex> g(lock);
  return found;
}
void joinWifi(const std::string& ssid, const std::string& pass) {
  {
    std::lock_guard<std::mutex> g(lock);
    joinSsid = ssid;
    joinPass = pass;
  }
  joinSt = (uint8_t)Join::Trying;
  joinRequested = true;
}
Join joinState() { return (Join)joinSt; }
std::string joinProblem() {
  const uint8_t r = joinReason;
  if (noApReason(r)) return "Can't find that Wi-Fi";
  if (badPassReason(r)) return "Wrong password";
  if (refusedReason(r)) return "That Wi-Fi won't let it join";
  return "That Wi-Fi didn't answer";
}

static void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    if (!settings().ssid.empty() && !staGaveUp) {
      staTries = 1;
      esp_wifi_connect();
    }
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    lastReason = ((wifi_event_sta_disconnected_t*)data)->reason;
    if (haveIp) ESP_LOGW(TAG, "Wi-Fi lost, reconnecting");
    else ESP_LOGW(TAG, "can't join Wi-Fi (reason %u)", (unsigned)lastReason);
    if (haveIp) {
      staStartMs = millis();
      staTries = 0;
    }
    haveIp = false;
    if ((settings().ssid.empty() && !joining) || staGaveUp || staHold) {
      // nothing to join, already stopped trying, or switching networks
    } else if (staTries >= STA_TRIES) {
      // stop here, so the setup hotspot stays steady for as long as a phone needs it
      staGaveUp = true;
      staGaveUpMs = millis();
      ESP_LOGW(TAG, "stopped trying the saved Wi-Fi after %d goes", STA_TRIES);
    } else {
      const uint32_t gen = staGen;
      vTaskDelay(pdMS_TO_TICKS(2000));
      if (gen == staGen && !staHold && !staGaveUp) {  // not switched to another network meanwhile
        staTries = staTries + 1;
        esp_wifi_connect();
      }
    }
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    auto* e = (ip_event_got_ip_t*)data;
    snprintf(ipStr, sizeof ipStr, IPSTR, IP2STR(&e->ip_info.ip));
    haveIp = true;
    staTries = 0;
    staGaveUp = false;
    lastReason = 0;
    connectedSinceMs = millis();
    ESP_LOGI(TAG, "connected: %s", ipStr);
    if (!sntpStarted) {
      esp_sntp_config_t sc = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
      esp_netif_sntp_init(&sc);
      sntpStarted = true;
    }
  }
}

static void watchTask(void*) {
  for (;;) {
    // "Change Wi-Fi" on the screen: look for networks, or try the one picked
    if (scanRequested) {
      scanRequested = false;
      scan();
      scanning = false;
    }
    if (joinRequested) {
      joinRequested = false;
      std::string ssid, pass;
      {
        std::lock_guard<std::mutex> g(lock);
        ssid = joinSsid;
        pass = joinPass;
      }
      ESP_LOGI(TAG, "trying Wi-Fi \"%s\" from the screen", ssid.c_str());
      joining = true;
      joinStartMs = millis();
      lastReason = 0;
      switchSta(ssid, pass);
    }
    if (joining) {
      wifi_ap_record_t info;
      std::string want;
      {
        std::lock_guard<std::mutex> g(lock);
        want = joinSsid;
      }
      if (haveIp && esp_wifi_sta_get_ap_info(&info) == ESP_OK && want == (const char*)info.ssid) {
        // joined: now it's worth saving
        {
          std::lock_guard<std::mutex> g(lock);
          S.ssid = joinSsid;
          S.pass = joinPass;
          save();
        }
        joining = false;
        apBecauseNoWifi = false;
        joinSt = (uint8_t)Join::Joined;
        ESP_LOGI(TAG, "joined \"%s\" and saved it", want.c_str());
      } else if (staGaveUp || millis() - joinStartMs > 40000) {
        joinReason = lastReason;
        joining = false;
        joinSt = (uint8_t)Join::Failed;
        ESP_LOGW(TAG, "couldn't join \"%s\" (reason %u), back to the saved Wi-Fi", want.c_str(), (unsigned)joinReason);
        const Settings back = settings();
        if (!back.ssid.empty()) switchSta(back.ssid, back.pass);
      }
    }
    const Settings s = settings();
    // Can't find the network? If one nearby has the same name apart from the apostrophes
    // (an iPhone's "Tim’s iPhone" typed as "Tim's iPhone"), use that one.
    static std::string quoteChecked;
    if (!joining && !haveIp && !s.ssid.empty() && noApReason(lastReason) && quoteChecked != s.ssid &&
        (staGaveUp || millis() - staStartMs > 15000)) {
      quoteChecked = s.ssid;
      scan();
      std::string match;
      {
        std::lock_guard<std::mutex> g(lock);
        for (const auto& n : networks)
          if (n != S.ssid && plainQuotes(n) == plainQuotes(S.ssid)) match = n;
        if (!match.empty()) {
          ESP_LOGI(TAG, "using Wi-Fi \"%s\" for \"%s\"", match.c_str(), S.ssid.c_str());
          S.ssid = match;
          save();
        }
      }
      if (!match.empty()) {
        wifi_config_t c = {};
        esp_wifi_get_config(WIFI_IF_STA, &c);
        snprintf((char*)c.sta.ssid, sizeof c.sta.ssid, "%s", match.c_str());
        esp_wifi_set_config(WIFI_IF_STA, &c);
        staGaveUp = false;
        staTries = 1;
        staStartMs = millis();
        esp_wifi_connect();
      }
    }
    // Stopped trying (or no luck for 45 s): open the setup hotspot, so it can be fixed from a phone.
    if (!joining && !haveIp && !ap && !s.ssid.empty() && (staGaveUp || millis() - staStartMs > 45000)) {
      scan();
      startAP(false);
    }
    // Opened from the screen ("Change Wi-Fi"): list the networks for the phone page, then open it.
    if (openRequested) {
      openRequested = false;
      if (!ap) {
        scan();
        startAP(false);
      }
    }
    // A phone on the hotspot keeps a hand-opened one open (the 10 minutes start when the last
    // one leaves) and stops the screen trying the old Wi-Fi again.
    if (ap) {
      wifi_sta_list_t phones;
      if (esp_wifi_ap_get_sta_list(&phones) == ESP_OK && phones.num > 0) {
        phoneSeenMs = millis();
        if (apByHand) apOpenedMs = millis();
      }
    }
    // Stopped trying the saved Wi-Fi: have another 2 goes now and then, so the screen comes back
    // by itself when the router was only slow to start. Never while someone is using the hotspot.
    if (!joining && staGaveUp && !haveIp && !s.ssid.empty() && millis() - staGaveUpMs > STA_RETRY_MS &&
        millis() - phoneSeenMs > STA_RETRY_MS) {
      ESP_LOGI(TAG, "trying the saved Wi-Fi again");
      staGaveUp = false;
      staTries = 1;
      staStartMs = millis();
      esp_wifi_connect();
    }
    if (closeRequested || (apByHand && millis() - apOpenedMs > AP_BY_HAND_MS)) {
      closeRequested = false;
      apByHand = false;
      if (ap && haveIp && !apBecauseNoWifi) stopAP();  // still needed when Wi-Fi isn't working
    }
    // Joined home Wi-Fi again: close a hotspot we opened because of a failure.
    if (haveIp && ap && !apBecauseNoWifi && !apByHand && millis() - connectedSinceMs > 15000) stopAP();
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void begin() {
  esp_err_t e = nvs_flash_init();
  if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  load();
#if !defined(GC_43) && !defined(GC_40) && !defined(GC_KNOB18) && !defined(GC_BRIDGE)
  // 7", once (0.6.5): before 0.5.2 its brightness buttons worked backwards, so a screen made "bright" then
  // kept a low setting, which is very dim since the fix (owner, 2026-12-13: "it's very dim"). Back to full.
  {
    nvs_handle_t h;
    uint8_t done = 0;
    if (nvs_open("vt", NVS_READWRITE, &h) == ESP_OK) {
      if (nvs_get_u8(h, "bfix", &done) != ESP_OK) {
        if (S.brightness < 50) S.brightness = 100;
        nvs_set_u8(h, "bfix", 1);
        nvs_set_u8(h, "bright", S.brightness);
        nvs_commit(h);
      }
      nvs_close(h);
    }
  }
#endif
  setenv("TZ", S.tz.c_str(), 1);
  tzset();
  // the backlight stays off until the first frame (main.cpp): Wi-Fi starting with the
  // backlight at full is the biggest current spike, too much for a weak battery or supply

  esp_netif_init();
  esp_event_loop_create_default();
  staIf = esp_netif_create_default_wifi_sta();
  apIf = esp_netif_create_default_wifi_ap();
  #ifdef GC_BRIDGE
  esp_netif_set_hostname(staIf, "victouch-bridge");
#else
  esp_netif_set_hostname(staIf, "victouch");
#endif
  wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&wc);
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr);

  esp_wifi_set_mode(WIFI_MODE_STA);
  if (!S.ssid.empty()) {
    wifi_config_t c = {};
    snprintf((char*)c.sta.ssid, sizeof c.sta.ssid, "%s", S.ssid.c_str());
    snprintf((char*)c.sta.password, sizeof c.sta.password, "%s", S.pass.c_str());
    esp_wifi_set_config(WIFI_IF_STA, &c);
  }
  esp_wifi_start();
  staStartMs = millis();
  if (S.ssid.empty()) {
    scan();  // list nearby networks on the setup page
    startAP(true);
  }
  else ESP_LOGI(TAG, "joining \"%s\"", S.ssid.c_str());

  startHttp();
  xTaskCreate(dnsTask, "dns", 3072, nullptr, 2, nullptr);
  xTaskCreate(watchTask, "netwatch", 5120, nullptr, 1, nullptr);
}

}  // namespace net
