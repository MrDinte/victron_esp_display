// Look and helpers shared by both screen layouts.
#include "ui_common.h"

#include <cstring>
#include <ctime>

bool themeIsLight(const Settings& s) {
  if (s.theme == 1) return true;
  if (s.theme != 2) return false;
  const time_t now = time(nullptr);
  if (now < 1700000000) return false;  // clock not set yet: stay dark
  struct tm t;
  localtime_r(&now, &t);
  const int m = t.tm_hour * 60 + t.tm_min;
  const bool night = s.nightStart < s.nightEnd ? (m >= s.nightStart && m < s.nightEnd) : (m >= s.nightStart || m < s.nightEnd);
  return !night;
}

namespace ui {

void applyPalette(int p, bool light) {
  struct Pal { uint32_t bg, tile, ink, muted, faint, accent, solar, acin, batt, load, dc, good, warn, bad; };
  static const Pal darks[PALETTES] = {
      // Victron: navy, Victron blue, amber sun, pink shore power, teal AC loads, violet DC loads
      {0x0c1118, 0x161d27, 0xf2f5f8, 0x93a0b0, 0x263140, 0x3d8edb, 0xf6a623, 0xe8709f, 0x3d8edb, 0x29c4a9, 0x8f7cf7, 0x45c486, 0xff9a3c, 0xff5252},
      // Sunset: black, hot pink and amber
      {0x0b0a0d, 0x18151b, 0xffffff, 0xa39ca8, 0x2c2830, 0xff2d87, 0xffb020, 0x4fc3f7, 0xff4b97, 0xff8fbf, 0xc9a0ff, 0xff4b97, 0xffb020, 0xff5b5b},
      // Forest: deep green, gold sun, sky-blue AC loads
      {0x0b120e, 0x152019, 0xeef5ef, 0x93a598, 0x243329, 0x4cc38a, 0xf2c14e, 0xb49cf2, 0x4cc38a, 0x6fb3e8, 0xe58f65, 0x4cc38a, 0xff9a3c, 0xff5b5b},
      // Mono: black and white with one cyan accent (easiest to read in sunlight)
      {0x000000, 0x141414, 0xffffff, 0x9a9a9a, 0x2a2a2a, 0x00c8ff, 0xffffff, 0x9a9a9a, 0x00c8ff, 0xd0d0d0, 0x8a8a8a, 0x00c8ff, 0xffb020, 0xff4040},
      // Ocean: deep sea blue, aqua battery, coral AC, sea-green AC loads
      {0x07141c, 0x0f2230, 0xeaf6fb, 0x8aa6b5, 0x1d3444, 0x22c7d6, 0xffc24b, 0xff7a6b, 0x22c7d6, 0x7ee08a, 0xa59cff, 0x3ccf91, 0xffa23c, 0xff5757},
      // Outback: red-earth brown, burnt orange battery, sky-blue AC, gum-leaf green AC loads
      {0x140c08, 0x22160f, 0xf8eee6, 0xb39c8c, 0x3a2a20, 0xe8743b, 0xf7c548, 0x6ec6ff, 0xe8743b, 0x9ccc65, 0xd09cff, 0x8bc34a, 0xffb020, 0xff4d4d},
  };
  static const Pal lights[PALETTES] = {
      {0xf5f7fa, 0xe8edf3, 0x111a24, 0x5a6776, 0xd0d8e2, 0x1f6fc0, 0xd98200, 0xc2417c, 0x1f6fc0, 0x0f9a83, 0x6a55e0, 0x1d9a5c, 0xd76a00, 0xd62f2f},
      {0xffffff, 0xf6f1f4, 0x141116, 0x6d6671, 0xe6dde3, 0xff2d87, 0xd98200, 0x0b8bc4, 0xd3175f, 0xe85e9d, 0x8e5ad6, 0xd3175f, 0xd97706, 0xd62f2f},
      {0xf6f9f6, 0xe6eee8, 0x102016, 0x56685b, 0xcfdcd2, 0x1e8f5a, 0xb07d00, 0x8a5cd6, 0x1e8f5a, 0x2d78b8, 0xc0562b, 0x1e8f5a, 0xc96500, 0xd03030},
      {0xffffff, 0xefefef, 0x000000, 0x5c5c5c, 0xd6d6d6, 0x007ab8, 0x000000, 0x6a6a6a, 0x007ab8, 0x333333, 0x777777, 0x007ab8, 0xc96500, 0xcc2020},
      {0xf3f9fb, 0xe2eef3, 0x0b2230, 0x52707f, 0xc9dde6, 0x0a8fa0, 0xc98a00, 0xd9503f, 0x0a8fa0, 0x2e9a48, 0x5b4fd6, 0x1d9a5c, 0xd06a00, 0xd62f2f},
      {0xfbf6f1, 0xf1e7dd, 0x24150c, 0x76604f, 0xe2d3c4, 0xc0531f, 0xb98100, 0x1f7fc2, 0xc0531f, 0x55882a, 0x8a4fc9, 0x3f8f2a, 0xc96500, 0xcc2b2b},
  };
  const int i = p >= 0 && p < PALETTES ? p : 0;
  const Pal& c = light ? lights[i] : darks[i];
  C_BG = lv_color_hex(c.bg);
  C_TILE = lv_color_hex(c.tile);
  C_INK = lv_color_hex(c.ink);
  C_MUTED = lv_color_hex(c.muted);
  C_FAINT = lv_color_hex(c.faint);
  C_ACCENT = lv_color_hex(c.accent);
  C_SOLAR = lv_color_hex(c.solar);
  C_ACIN = lv_color_hex(c.acin);
  C_BATT = lv_color_hex(c.batt);
  C_LOAD = lv_color_hex(c.load);
  C_DC = lv_color_hex(c.dc);
  C_GOOD = lv_color_hex(c.good);
  C_WARN = lv_color_hex(c.warn);
  C_BAD = lv_color_hex(c.bad);
}

const char* hx(lv_color_t c) {
  static char buf[12][8];
  static int i = 0;
  i = (i + 1) % 12;
  const uint32_t v = lv_color_to32(c);
  snprintf(buf[i], sizeof buf[i], "%06lx", (unsigned long)(v & 0xFFFFFF));
  return buf[i];
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_label_set_text(l, text);
  return l;
}

lv_obj_t* plain(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

void fmtPower(char* buf, size_t n, const char** unit, float kw) {
  const float a = fabsf(kw);
  if (std::isnan(kw)) {
    snprintf(buf, n, "-");
    *unit = "W";
  } else if (a < 0.9995f) {
    snprintf(buf, n, "%.0f", a * 1000);
    *unit = "W";
  } else if (a < 9.995f) {
    snprintf(buf, n, "%.2f", a);
    *unit = "kW";
  } else {
    snprintf(buf, n, "%.1f", a);
    *unit = "kW";
  }
}

void fmtPowerUnit(char* buf, size_t n, float kw) {
  char v[16];
  const char* u;
  fmtPower(v, sizeof v, &u, kw);
  snprintf(buf, n, "%s %s", v, u);
}

void fmtTemp(char* buf, size_t n, float c, bool celsius) {
  if (std::isnan(c)) snprintf(buf, n, "-");
  else if (celsius) snprintf(buf, n, "%.1f\xC2\xB0" "C", c);
  else snprintf(buf, n, "%.0f\xC2\xB0" "F", c * 9 / 5 + 32);
}

bool duration(char* buf, size_t n, float minutes) {
  if (!(minutes >= 0) || std::isinf(minutes)) return false;
  const int m = (int)lroundf(minutes);
  if (m < 60) snprintf(buf, n, "%d min", m < 1 ? 1 : m);
  else if (m / 60 >= 48) snprintf(buf, n, "%d days", m / 60 / 24);
  else if (m % 60) snprintf(buf, n, "%d h %d min", m / 60, m % 60);
  else snprintf(buf, n, "%d h", m / 60);
  return true;
}

/** "AC" (the default), or Shore / Grid / Generator: chosen on the phone page, or as the GX says
 *  (the input in use, else what the GX's AC input 1 is set to). */
const char* acInName(const Live& l, const Settings& s) {
  if (s.acName < AC_NAME_CHOICES - 1) return AC_NAMES[s.acName];
  for (int c : {l.acSource, l.acInType}) {
    if (c == SRC_GRID) return "Grid";
    if (c == SRC_GENSET) return "Generator";
    if (c == SRC_SHORE) return "Shore";
  }
  return "AC";
}

const char* acInLower(const Live& l, const Settings& s) {
  const char* n = acInName(l, s);
  if (!strcmp(n, "Shore")) return "shore";
  if (!strcmp(n, "Grid")) return "grid";
  if (!strcmp(n, "Generator")) return "generator";
  return n;  // "AC" stays in capitals
}

const char* tankIcon(int fluid) {
  switch (fluid) {
    case 0: case 4: case 6: case 7: case 8: case 9: case 10: return ICON_FUEL;
    default: return ICON_WATER;
  }
}

bool socLow(const Live& l, const Settings& s) { return !std::isnan(l.soc) && l.soc <= s.lowSoc; }

bool fresh(const Live& l) { return l.ok && millis() - l.updatedMs < 60000; }

StatusNow statusNow(const Live& l, const Settings& s, bool brief) {
  StatusNow r;
  auto put = [&](lv_color_t c, const char* fmt, auto... args) {
    snprintf(r.text, sizeof r.text, fmt, args...);
    r.color = c;
  };
  const ota::Status os = ota::status();
  const bool installing = os.state == ota::State::Downloading || os.state == ota::State::Writing;
  char t[24];
  if (installing) {
    put(C_MUTED, "Updating firmware %d%%", os.percent);
  } else if (os.state == ota::State::Done) {
    put(C_MUTED, "%s", brief ? "Restarting..." : "Update installed - restarting");
  } else if (!s.demo && !gxSetUp(s)) {
    put(C_MUTED, "%s", "Not set up yet");
  } else if (!net::connected() && !s.demo) {
    const std::string why = net::wifiProblem(brief);
    if (!why.empty()) put(C_WARN, "%s", why.c_str());
    else put(C_MUTED, "%s", net::apMode() ? (brief ? "Can't join Wi-Fi" : "Can't join Wi-Fi - fix it from your phone") : "Joining Wi-Fi...");
  } else if (!fresh(l)) {
    put(C_MUTED, "%s", l.updatedMs ? (brief ? "Can't reach the GX" : "Can't reach the GX device - see Settings") : "Connecting to the GX...");
  } else if (l.alarmLevel > 0 && l.alarm[0]) {
    put(l.alarmLevel >= 2 ? C_BAD : C_WARN, "%s", l.alarm);
  } else if (socLow(l, s)) {
    put(C_WARN, "Battery low - %d%%", (int)lroundf(l.soc));
  } else if (l.acConnected && l.battery > IDLE_KW) {
    put(C_GOOD, brief ? "On %s - charging" : "On %s power - charging the battery", acInLower(l, s));
  } else if (l.acConnected) {
    put(C_ACIN, brief ? "On %s" : "On %s power", acInLower(l, s));
  } else if (l.solar > IDLE_KW && l.battery > IDLE_KW) {
    put(C_GOOD, "%s", brief ? "Solar charging battery" : "Solar is charging the battery");
  } else if (l.battery < -IDLE_KW && duration(t, sizeof t, l.ttgMin)) {
    put(C_MUTED, brief ? "On battery - %s left" : "Running on battery - %s left", t);
  } else if (l.battery < -IDLE_KW) {
    put(C_MUTED, "%s", "Running on battery");
  } else if (l.solar > IDLE_KW) {
    put(C_GOOD, "%s", "Running on solar");
  } else {
    put(C_MUTED, "%s", "All quiet");
  }
  return r;
}

PackSharing packSharing(const Live& l) {
  PackSharing r;
  int n = 0;
  float total = 0, vLo = 1e9f, vHi = -1e9f, sLo = 1e9f, sHi = -1e9f;
  for (int i = 0; i < l.nPacks; i++) {
    const Pack& p = l.packs[i];
    if (std::isnan(p.a) || std::isnan(p.v)) continue;
    n++;
    total += p.a;
    vLo = std::min(vLo, p.v), vHi = std::max(vHi, p.v);
    if (!std::isnan(p.soc)) sLo = std::min(sLo, p.soc), sHi = std::max(sHi, p.soc);
  }
  if (n < 2 || n != l.nPacks) return r;
  r.have = true;
  r.dV = vHi - vLo;
  r.dSoc = sHi >= sLo ? sHi - sLo : NAN;
  const bool busy = std::fabs(total) >= 5;  // below 5 A the split says little
  float worst = 0;
  for (int i = 0; i < n; i++) {
    r.share[i] = busy ? l.packs[i].a / total * 100 : NAN;
    if (busy) worst = std::max(worst, std::fabs(r.share[i] - 100.0f / n));
  }
  if (busy && worst > 15) {
    r.level = 1;
    if (n == 2) snprintf(r.text, sizeof r.text, "Uneven: %.0f%% / %.0f%% of the current", r.share[0], r.share[1]);
    else snprintf(r.text, sizeof r.text, "Uneven: one pack is doing more of the work");
  } else if (r.dV > 0.1f) {
    r.level = 1;
    snprintf(r.text, sizeof r.text, "Uneven: %.2f V apart", r.dV);
  } else if (!std::isnan(r.dSoc) && r.dSoc > 10) {
    r.level = 1;
    snprintf(r.text, sizeof r.text, "Uneven: %.0f%% apart in charge", r.dSoc);
  } else if (busy && n == 2) {
    snprintf(r.text, sizeof r.text, "Sharing evenly: %.0f%% / %.0f%%", r.share[0], r.share[1]);
  } else {
    snprintf(r.text, sizeof r.text, "Sharing evenly");
  }
  return r;
}

bool packCells(const Pack& p, int& lo, int& hi) {
  lo = hi = -1;
  for (int c = 0; c < p.cells && c < MAX_CELLS; c++) {
    if (std::isnan(p.cellV[c])) continue;
    if (lo < 0 || p.cellV[c] < p.cellV[lo]) lo = c;
    if (hi < 0 || p.cellV[c] > p.cellV[hi]) hi = c;
  }
  return lo >= 0;
}

}  // namespace ui
