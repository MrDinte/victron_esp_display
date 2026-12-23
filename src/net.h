// Wi-Fi, saved settings and the phone settings page.
//
// First start (or no Wi-Fi saved): the board opens a hotspot called
// "VicTouch-Setup". Join it from a phone and the setup page opens.
// Afterwards the same page is at the board's IP address, shown on screen.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

/** How the screen reaches the GX device (Settings::link). */
inline constexpr uint8_t LINK_LOCAL = 0;  // straight to the GX's own MQTT broker, on the same network
inline constexpr uint8_t LINK_VRM = 1;    // through Victron's VRM MQTT servers, from anywhere with internet

struct Settings {
  std::string ssid, pass;  // Wi-Fi
  // the Victron GX device (Cerbo GX, Ekrano, Venus GX...)
  uint8_t link = LINK_LOCAL;
  std::string vrmUser;     // LINK_VRM: the VRM log-in (email address)
  std::string vrmToken;    // LINK_VRM: a VRM access token (never shown on the page again)
  std::string host;        // LINK_LOCAL: its IP address
  uint16_t mqttPort = 1883;
  std::string mqttUser;    // usually empty
  std::string mqttPass;    // the GX password, when Local network security is "Weak"
  std::string portalId;    // VRM portal id; "" = use the first GX device that announces itself (local only)
  bool demo = false;       // show simulated data
  std::string tz = "AEST-10AEDT,M10.1.0,M4.1.0/3";  // POSIX time zone (default Sydney/Melbourne)
  uint8_t brightness = 80;
  std::string pinSalt, pinHash;  // optional settings PIN (hash only)
  // what the AC input is called on the screen: plain "AC" unless chosen otherwise
  uint8_t acName = 0;           // index into AC_NAMES: 0 AC, 1 Shore, 2 Grid, 3 Generator, 4 as the GX says
  uint8_t lowSoc = 20;          // battery shows in the warning colour at or below this %
  bool celsius = true;          // temperatures in C (false: F)
  // screen
  uint8_t palette = 0;          // see PALETTE_NAMES
  uint8_t theme = 0;            // 0 dark, 1 light, 2 auto (light by day, dark during the night hours below)
  uint8_t dimAfterMin = 5;      // dim after this many minutes without a touch; 0 = always on
  uint8_t dimLevel = 10;        // brightness when dimmed, %; 0 = backlight off
  uint8_t homeStyle = 0;        // Home page: 0 round gauges, 1 boxes like the GX device's Overview
  uint8_t sleepAfterMin = 10;   // backlight off after this many minutes without a touch; 0 = never
  bool flip = false;            // picture and touch turned 180 degrees (e.g. the knob with its cable out the top)
  bool nightDim = true;         // also dim overnight
  uint16_t nightStart = 20 * 60, nightEnd = 7 * 60;  // minutes after midnight
  std::string updateUrl;        // where to look for firmware updates ("" = the project's own site)
  // battery bridge only (wattcycle.h): the WattCycle batteries to read
  std::string packAddrs;        // "aa:bb:cc:dd:ee:ff=j,..." in order (b1, b2...); =w WattCycle, =j JBD, none = find out
  uint8_t packCount = 2;        // how many batteries there are
  std::string thermometers;     // Govee thermometers to pass on: "aa:bb:cc:dd:ee:ff=Name=type;..." (thermo_proto.h)
  // AC charging times (charge_sched.h): the MultiPlus charges from AC only from chgFrom to chgTo
  bool chgSched = false;
  uint16_t chgFrom = 10 * 60, chgTo = 15 * 60;  // minutes after midnight
  uint8_t chgMinSoc = 30;       // charge anyway below this SOC (%); 0 = never
};

static constexpr int PALETTES = 6;
/** Palette names, index = Settings::palette. */
static constexpr int HOME_STYLES = 2;
inline const char* const HOME_STYLE_NAMES[HOME_STYLES] = {"Gauges", "Boxes"};
inline const char* const PALETTE_NAMES[PALETTES] = {"Victron", "Sunset", "Forest", "Mono", "Red", "Neon"};
/** Theme names, index = Settings::theme. */
inline const char* const THEME_NAMES[3] = {"Dark", "Light", "Auto"};
/** Names for the AC input, index = Settings::acName. */
inline constexpr int AC_NAME_CHOICES = 5;
inline const char* const AC_NAMES[AC_NAME_CHOICES] = {"AC", "Shore", "Grid", "Generator", "As the GX says"};
/** The GX connection has what it needs: an IP address, or (VRM) a portal ID, email and token. */
inline bool gxSetUp(const Settings& s) {
  return s.link == LINK_VRM ? !s.portalId.empty() && !s.vrmUser.empty() && !s.vrmToken.empty() : !s.host.empty();
}
/** Victron's MQTT server for a VRM portal ID: mqtt<sum of its characters % 128>.victronenergy.com
 *  (the rule from victronenergy/dbus-flashmq). */
inline std::string vrmBroker(const std::string& portalId) {
  unsigned sum = 0;
  for (char c : portalId)
    if (c != ' ') sum += (unsigned char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
  return "mqtt" + std::to_string(sum % 128) + ".victronenergy.com";
}
/** Should the screen be light right now? (Auto: light outside the night hours.) */
bool themeIsLight(const Settings& s);
/** Timeout choices offered on screen and on the phone page (minutes; 0 = always on). */
inline const uint8_t DIM_CHOICES[5] = {0, 1, 5, 15, 30};
/** Sleep (backlight off) choices, minutes; 0 = never. */
inline const uint8_t SLEEP_CHOICES[6] = {0, 5, 10, 15, 30, 60};

namespace net {
void begin();
/** A copy of the current settings (safe from any task). */
Settings settings();
/** Bumped every time settings are saved, so the MQTT task can reconnect. */
uint32_t settingsVersion();
bool apMode();             // setup hotspot is running
/** Why Wi-Fi isn't working, in plain words ("Wrong Wi-Fi password"), or "" (connected, or just trying). */
std::string wifiProblem(bool brief);
/** "Change Wi-Fi" on the screen: open the setup hotspot now. It stays open while a phone is
 *  on it and closes 10 minutes after the last one leaves, on closeSetupHotspot(), or when new
 *  Wi-Fi is saved and the screen restarts. */
void openSetupHotspot();
void closeSetupHotspot();
/** The hotspot was opened from the screen and is still meant to be open. */
bool setupHotspotByHand();
/** ...and it is actually up, so a phone can join it now (it takes a few seconds to start). */
bool setupHotspotReady();
/** Minutes until the hand-opened hotspot closes by itself (0 = not open). */
int setupHotspotMinutesLeft();
bool connected();          // joined Wi-Fi
std::string address();     // what to type on a phone
std::string ssidInUse();
/** Wipe every saved setting (Wi-Fi, GX device, PIN) and restart. */
void factoryReset();
/** Restart the screen (settings and history are kept). */
void restart();
/** Change and save one screen setting from the on-screen buttons. */
void setPalette(uint8_t palette);
void setTheme(uint8_t theme);
void setDimAfter(uint8_t minutes);
void setSleepAfter(uint8_t minutes);
void setHomeStyle(uint8_t style);
void setFlip(bool on);
void setBrightness(uint8_t percent);
/** Battery bridge: save the batteries' Bluetooth addresses (found by themselves). */
void setPackAddrs(const std::string& addrs);
/** Wi-Fi signal in dBm (e.g. -58), or 0 when not on Wi-Fi. */
int wifiRssi();

// ---- Changing Wi-Fi on the screen itself, without a phone ----
struct FoundWifi {
  std::string ssid;
  int rssi;   // dBm
  bool open;  // no password
};
/** Look for nearby Wi-Fi now (takes a few seconds; wifiScanning() until done). */
void scanWifi();
bool wifiScanning();
/** What the last look found, strongest first. */
std::vector<FoundWifi> foundWifi();
/** Try this network. It is saved only once the screen has joined it; if it can't
 *  (wrong password, not found), the screen goes back to the Wi-Fi it had. */
void joinWifi(const std::string& ssid, const std::string& pass);
enum class Join { Idle, Trying, Joined, Failed };
Join joinState();
/** Why the last try failed, in plain words ("Wrong password"). */
std::string joinProblem();
}  // namespace net

/** Name of the setup hotspot. */
#ifdef GC_BRIDGE
#define AP_NAME_STR "VicTouch-Bridge"
#else
#define AP_NAME_STR "VicTouch-Setup"
#endif
