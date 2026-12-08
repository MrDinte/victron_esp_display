// The round 360x360 layout for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8.
// Pages: Now, Battery, Solar, AC input (shore / grid / generator), Tanks & temperatures,
// Today, Settings, This screen and Connection. Turn the knob (or swipe) to change page;
// the edge ring shows the battery charge (solar against yesterday on the Solar page).
#include <cstdarg>
#include <ctime>

#include "board.h"
#include "ui.h"
#include "ui_common.h"
#include "victron.h"

#ifndef EH_VERSION
#define EH_VERSION "0.0.0"
#endif

namespace ui {

static constexpr int S = board::SCREEN_W;  // 360
static constexpr int C = S / 2;            // centre
enum { P_NOW, P_BATT, P_SOLAR, P_AC, P_TANKS, P_TODAY, P_SET, P_SCREEN, P_CONN, PAGES };

static const char* DASH = "-";                 // built-in fonts
static const char* BIG_DASH = "\xE2\x80\x93";  // en dash, only in the eh_num_* fonts

static lv_obj_t *tiles, *ring, *statusDot, *statusLbl, *dots[PAGES];
static int page = 0;
// Now
static lv_obj_t *nBody, *nSetup, *nSoc, *nBattLine, *nSolar, *nSolarSub, *nAcLbl, *nAc, *nAcSub, *nLoad, *nLoadSub;
// Battery
static lv_obj_t *bBody, *bCap, *bFill, *bPct, *bState, *bEta, *bVA;
// Solar
static lv_obj_t *sNow, *sNowUnit, *sToday, *sYday, *sInfo;
// AC input
static lv_obj_t *aTitle, *aPow, *aPowUnit, *aLine, *aLimit, *aInv, *aLoads;
// Tanks & temperatures
static constexpr int R_TANKS = 4, R_TEMPS = 4;
static lv_obj_t *kTank[R_TANKS], *kTankName[R_TANKS], *kTankPct[R_TANKS], *kTankFill[R_TANKS];
static lv_obj_t *kTemp[R_TEMPS], *kTempName[R_TEMPS], *kTempVal[R_TEMPS], *kNone;
// Today
static lv_obj_t *tSolar, *tAcIn, *tAcInName, *tUsed, *tChg, *tDis;
// Settings
static lv_obj_t *xAddr, *xWifi, *xPal, *xTheme, *xFw, *xReset;
// "Change Wi-Fi": the setup hotspot is open; a QR code for the phone to join it
static lv_obj_t *wifiBox, *wifiCard, *wifiSteps, *wifiWait, *wifiClose;
// This screen
static lv_obj_t *dBatt, *dBattSub, *dBright, *dDim, *dWifi, *dUp;
// Connection: each link from Wi-Fi to the GX device, with a coloured dot
enum { C_ROW_WIFI, C_ROW_ADDR, C_ROW_NET, C_ROW_GX, C_ROW_MQTT, C_ROW_DATA, C_ROWS };
static lv_obj_t *cDot[C_ROWS], *cVal[C_ROWS], *cProblem;
static uint32_t installAskedAt = 0;

static constexpr int BATT_W = 112, BATT_H = 54, BATT_PAD = 5, BATT_BORDER = 5;

// ---- helpers -------------------------------------------------------------------
static lv_obj_t* centred(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, int y, const char* text = "") {
  lv_obj_t* l = label(parent, font, color, text);
  lv_obj_set_width(l, 260);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_recolor(l, true);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
  return l;
}

/** A big number with a small unit after it ("680 W"), centred as one. */
static lv_obj_t* bigValue(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* unit, int y, lv_obj_t** unitOut = nullptr) {
  lv_obj_t* row = plain(parent);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 5, 0);
  lv_obj_t* v = label(row, font, color, font == &eh_num_56 || font == &eh_num_76 ? BIG_DASH : DASH);
  lv_obj_t* u = label(row, &lv_font_montserrat_16, C_MUTED, unit);
  lv_obj_set_style_pad_bottom(u, font->line_height > 60 ? 12 : 7, 0);
  lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
  if (unitOut) *unitOut = u;
  return v;
}

/** "Solar made ........ 3.2 kWh" rows. */
static lv_obj_t* listRow(lv_obj_t* parent, const char* name, lv_color_t color, int y, lv_obj_t** nameOut = nullptr) {
  lv_obj_t* r = plain(parent);
  lv_obj_set_size(r, 236, 34);
  lv_obj_align(r, LV_ALIGN_TOP_MID, 0, y);
  lv_obj_t* k = label(r, &lv_font_montserrat_16, C_MUTED, name);
  lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);
  if (nameOut) *nameOut = k;
  lv_obj_t* v = label(r, &lv_font_montserrat_22, color, DASH);
  lv_label_set_recolor(v, true);
  lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
  return v;
}

static lv_obj_t* pill(lv_obj_t* parent, int w, int y, lv_event_cb_t cb, lv_event_code_t code = LV_EVENT_CLICKED) {
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, w, 34);
  lv_obj_align(b, LV_ALIGN_TOP_MID, 0, y);
  lv_obj_set_style_bg_color(b, C_TILE, 0);
  lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 17, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_t* l = label(b, &lv_font_montserrat_16, C_INK);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, code, nullptr);
  return l;
}

/** Power with its unit in one string, or "-" when unknown. */
static const char* power(char* b, size_t n, float kw) {
  if (std::isnan(kw)) return DASH;
  fmtPowerUnit(b, n, kw);
  return b;
}

static void setKwh(lv_obj_t* l, float v) {
  if (std::isnan(v)) lv_label_set_text(l, DASH);
  else lv_label_set_text_fmt(l, v < 10 ? "%.2f kWh" : "%.1f kWh", v);
}

// ---- pages ----------------------------------------------------------------------
static void roundNow(lv_obj_t* t) {
  nBody = plain(t);
  lv_obj_set_size(nBody, S, S);
  centred(nBody, &lv_font_montserrat_16, C_MUTED, 40, "Battery");
  nSoc = bigValue(nBody, &eh_num_76, C_BATT, "%", 58);
  nBattLine = centred(nBody, &lv_font_montserrat_18, C_BATT, 142);
  lv_obj_set_width(nBattLine, 280);
  lv_label_set_long_mode(nBattLine, LV_LABEL_LONG_DOT);
  // three columns: Solar | AC input | Loads
  auto col = [&](int cx, const char* name, lv_color_t color, lv_obj_t** lbl, lv_obj_t** val, lv_obj_t** sub) {
    lv_obj_t* c = plain(nBody);
    lv_obj_set_size(c, 100, 84);
    lv_obj_set_pos(c, cx - 50, 180);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* l = label(c, &lv_font_montserrat_14, C_MUTED, name);
    if (lbl) *lbl = l;
    *val = label(c, &lv_font_montserrat_22, color, DASH);
    *sub = label(c, &lv_font_montserrat_14, C_MUTED, "");
    lv_obj_set_width(*sub, 100);
    lv_obj_set_style_text_align(*sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(*sub, LV_LABEL_LONG_DOT);
  };
  col(C - 104, "Solar", C_SOLAR, nullptr, &nSolar, &nSolarSub);
  col(C, "AC", C_ACIN, &nAcLbl, &nAc, &nAcSub);
  col(C + 104, "Loads", C_LOAD, nullptr, &nLoad, &nLoadSub);

  // before set-up, or when Wi-Fi can't be joined: how to reach the phone page
  nSetup = centred(t, &lv_font_montserrat_20, C_INK, 92, "");
  lv_obj_set_width(nSetup, 250);
  lv_obj_align(nSetup, LV_ALIGN_TOP_MID, 0, 92);
  lv_label_set_long_mode(nSetup, LV_LABEL_LONG_WRAP);
  lv_obj_add_flag(nSetup, LV_OBJ_FLAG_HIDDEN);
}

static void roundBattery(lv_obj_t* t) {
  // a battery lying on its side, filling left to right with the charge
  const int bx = C - BATT_W / 2 - 4, by = 52;
  bBody = plain(t);
  lv_obj_set_size(bBody, BATT_W, BATT_H);
  lv_obj_set_pos(bBody, bx, by);
  lv_obj_set_style_radius(bBody, 12, 0);
  lv_obj_set_style_border_color(bBody, C_FAINT, 0);
  lv_obj_set_style_border_width(bBody, BATT_BORDER, 0);
  lv_obj_set_style_pad_all(bBody, BATT_PAD, 0);
  bCap = plain(t);
  lv_obj_set_size(bCap, 9, 22);
  lv_obj_set_pos(bCap, bx + BATT_W + 1, by + (BATT_H - 22) / 2);
  lv_obj_set_style_radius(bCap, 4, 0);
  lv_obj_set_style_bg_color(bCap, C_FAINT, 0);
  lv_obj_set_style_bg_opa(bCap, LV_OPA_COVER, 0);
  bFill = plain(bBody);
  lv_obj_set_size(bFill, 0, LV_PCT(100));
  lv_obj_align(bFill, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_style_radius(bFill, 6, 0);
  lv_obj_set_style_bg_color(bFill, C_BATT, 0);
  lv_obj_set_style_bg_opa(bFill, LV_OPA_COVER, 0);

  bPct = bigValue(t, &eh_num_76, C_BATT, "%", 110);
  bState = centred(t, &lv_font_montserrat_20, C_BATT, 194);
  bEta = centred(t, &lv_font_montserrat_16, C_MUTED, 224);
  bVA = centred(t, &lv_font_montserrat_16, C_MUTED, 248);
}

static void roundSolar(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_16, C_MUTED, 50, "Solar now");
  sNow = bigValue(t, &eh_num_76, C_SOLAR, "W", 70, &sNowUnit);
  sToday = listRow(t, "Today", C_SOLAR, 158);
  sYday = listRow(t, "Yesterday", C_INK, 192);
  sInfo = centred(t, &lv_font_montserrat_14, C_MUTED, 234);
  lv_obj_set_width(sInfo, 250);
  lv_label_set_long_mode(sInfo, LV_LABEL_LONG_DOT);
}

static void roundAc(lv_obj_t* t) {
  aTitle = centred(t, &lv_font_montserrat_16, C_MUTED, 44, "AC");
  aPow = bigValue(t, &eh_num_56, C_ACIN, "W", 64, &aPowUnit);
  aLine = centred(t, &lv_font_montserrat_16, C_MUTED, 130);
  lv_obj_set_width(aLine, 280);
  aLimit = listRow(t, "Input limit", C_INK, 156);
  aInv = listRow(t, "Inverter", C_BATT, 190);
  aLoads = listRow(t, "AC loads", C_LOAD, 224);
}

static void roundTanks(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_16, C_MUTED, 30, "Tanks & temperatures");
  for (int i = 0; i < R_TANKS; i++) {
    kTank[i] = plain(t);
    lv_obj_set_size(kTank[i], 224, 42);
    kTankName[i] = label(kTank[i], &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_set_width(kTankName[i], 170);
    lv_label_set_long_mode(kTankName[i], LV_LABEL_LONG_DOT);
    lv_obj_align(kTankName[i], LV_ALIGN_TOP_LEFT, 0, 0);
    kTankPct[i] = label(kTank[i], &lv_font_montserrat_18, C_INK, DASH);
    lv_obj_align(kTankPct[i], LV_ALIGN_TOP_RIGHT, 0, -1);
    lv_obj_t* bar = plain(kTank[i]);
    lv_obj_set_size(bar, 224, 10);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, 0, -4);
    lv_obj_set_style_radius(bar, 5, 0);
    lv_obj_set_style_clip_corner(bar, true, 0);
    lv_obj_set_style_bg_color(bar, C_TILE, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    kTankFill[i] = plain(bar);
    lv_obj_set_size(kTankFill[i], 0, LV_PCT(100));
    lv_obj_set_style_bg_opa(kTankFill[i], LV_OPA_COVER, 0);
  }
  for (int i = 0; i < R_TEMPS; i++) {
    kTemp[i] = plain(t);
    lv_obj_set_size(kTemp[i], 224, 32);
    kTempName[i] = label(kTemp[i], &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_set_width(kTempName[i], 160);
    lv_label_set_long_mode(kTempName[i], LV_LABEL_LONG_DOT);
    lv_obj_align(kTempName[i], LV_ALIGN_LEFT_MID, 0, 0);
    kTempVal[i] = label(kTemp[i], &lv_font_montserrat_20, C_INK, DASH);
    lv_obj_align(kTempVal[i], LV_ALIGN_RIGHT_MID, 0, 0);
  }
  kNone = centred(t, &lv_font_montserrat_16, C_MUTED, 140, "No tank or temperature\nsensors on the GX device");
}

static void roundToday(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_16, C_MUTED, 46, "Today");
  tSolar = listRow(t, "Solar made", C_SOLAR, 68);
  tAcIn = listRow(t, "From AC", C_ACIN, 102, &tAcInName);
  tUsed = listRow(t, "Used", C_LOAD, 136);
  tChg = listRow(t, "Into battery", C_BATT, 170);
  tDis = listRow(t, "Out of battery", C_BATT, 204);
}

static void firmwareTap(lv_event_t*) {
  if (!ota::updateAvailable()) {
    ota::checkNow();
    return;
  }
  if (installAskedAt && millis() - installAskedAt < 8000) {
    installAskedAt = 0;
    std::string err;
    ota::installOnline(err);
  } else {
    installAskedAt = millis() | 1;
  }
}

static void resetEvent(lv_event_t* e) {
  static uint32_t pressedAt = 0;
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) {
    pressedAt = millis();
  } else if (code == LV_EVENT_PRESSING && pressedAt) {
    const uint32_t held = millis() - pressedAt;
    if (held >= 5000) {
      lv_label_set_text(xReset, "Clearing settings...");
      lv_refr_now(nullptr);
      net::factoryReset();
    } else {
      lv_label_set_text_fmt(xReset, "Keep holding... %lu", (unsigned long)(5 - held / 1000));
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    pressedAt = 0;
    lv_label_set_text(xReset, "Reset all (hold 5 s)");
  }
}

static void roundSettings(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_16, C_MUTED, 40, "Settings on your phone");
  xAddr = centred(t, &lv_font_montserrat_18, C_INK, 60);
  lv_label_set_long_mode(xAddr, LV_LABEL_LONG_DOT);
  xWifi = centred(t, &lv_font_montserrat_14, C_MUTED, 82);
  lv_label_set_long_mode(xWifi, LV_LABEL_LONG_DOT);
  lv_obj_t* cw = pill(t, 190, 104, [](lv_event_t*) { net::openSetupHotspot(); });
  lv_label_set_text(cw, LV_SYMBOL_WIFI "  Change Wi-Fi");
  xPal = pill(t, 220, 144, [](lv_event_t*) { net::setPalette((uint8_t)((net::settings().palette + 1) % PALETTES)); });
  xTheme = pill(t, 240, 184, [](lv_event_t*) { net::setTheme((uint8_t)((net::settings().theme + 1) % 3)); });
  xFw = pill(t, 250, 224, firmwareTap);
  lv_label_set_long_mode(xFw, LV_LABEL_LONG_DOT);
  lv_obj_set_width(xFw, 230);
  lv_obj_set_style_text_align(xFw, LV_TEXT_ALIGN_CENTER, 0);
  xReset = pill(t, 190, 264, resetEvent, LV_EVENT_ALL);
  lv_obj_set_style_text_color(xReset, C_WARN, 0);
  lv_obj_set_style_text_font(xReset, &lv_font_montserrat_14, 0);
  lv_label_set_text(xReset, "Reset all (hold 5 s)");
  lv_obj_t* b = lv_obj_get_parent(xReset);
  lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(b, C_FAINT, 0);
  lv_obj_set_style_border_width(b, 1, 0);
}

// ---- This screen: its own battery, brightness, dimming, Wi-Fi signal ----------------
/** Lithium cell voltage to % (rough, resting voltage). */
static int battPercent(float v) {
  static const float V[] = {3.30f, 3.50f, 3.60f, 3.65f, 3.70f, 3.75f, 3.80f, 3.90f, 4.00f, 4.10f, 4.20f};
  static const int P[] = {0, 5, 12, 20, 30, 40, 50, 65, 80, 90, 100};
  if (v <= V[0]) return 0;
  for (int i = 1; i < 11; i++)
    if (v < V[i]) return P[i - 1] + (int)((v - V[i - 1]) / (V[i] - V[i - 1]) * (P[i] - P[i - 1]));
  return 100;
}

static void brightnessStep(int d) {
  const int b = net::settings().brightness;
  net::setBrightness((uint8_t)LV_MAX(5, LV_MIN(100, (b / 10 + d) * 10)));
}

static void roundScreen(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_16, C_MUTED, 40, "This screen");
  dBatt = centred(t, &lv_font_montserrat_28, C_INK, 62);
  dBattSub = centred(t, &lv_font_montserrat_14, C_MUTED, 96);
  // brightness: - 80% +
  lv_obj_t* row = plain(t);
  lv_obj_set_size(row, 240, 44);
  lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 124);
  auto step = [&](const char* sym, lv_align_t al, lv_event_cb_t cb) {
    lv_obj_t* b = lv_btn_create(row);
    lv_obj_set_size(b, 56, 40);
    lv_obj_align(b, al, 0, 0);
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 20, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = label(b, &lv_font_montserrat_22, C_INK, sym);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  };
  step(LV_SYMBOL_MINUS, LV_ALIGN_LEFT_MID, [](lv_event_t*) { brightnessStep(-1); });
  step(LV_SYMBOL_PLUS, LV_ALIGN_RIGHT_MID, [](lv_event_t*) { brightnessStep(+1); });
  dBright = label(row, &lv_font_montserrat_16, C_MUTED, "");
  lv_label_set_recolor(dBright, true);
  lv_obj_align(dBright, LV_ALIGN_CENTER, 0, 0);
  dDim = pill(t, 220, 178, [](lv_event_t*) {
    const uint8_t cur = net::settings().dimAfterMin;
    int i = 0;
    while (i < 5 && DIM_CHOICES[i] != cur) i++;
    net::setDimAfter(DIM_CHOICES[(i + 1) % 5]);
  });
  dWifi = centred(t, &lv_font_montserrat_14, C_MUTED, 226);
  dUp = centred(t, &lv_font_montserrat_14, C_MUTED, 248);
}

static void updateScreenPage(const Settings& s) {
  const float v = board::batteryVolts();
  if (std::isnan(v) || v < 2.5f) {
    lv_label_set_text(dBatt, "No battery");
    lv_label_set_text(dBattSub, "running on USB power");
  } else {
    const int pct = battPercent(v);
    // There's no charging signal, so go by the voltage: a charger holds the cell near 4.2 V.
    const bool charging = v >= 4.15f;
    const lv_color_t c = charging ? C_GOOD : pct <= 15 ? C_WARN : C_INK;
    lv_label_set_text_fmt(dBatt, "#%s %s# Battery #%s %d%%#", hx(c),
                          charging ? LV_SYMBOL_CHARGE : pct > 60 ? LV_SYMBOL_BATTERY_3 : pct > 30 ? LV_SYMBOL_BATTERY_2 : pct > 10 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY,
                          hx(c), pct);
    lv_label_set_text_fmt(dBattSub, "%.2f V  -  %s", v, charging ? "charging or full (USB)" : "on battery");
  }
  lv_label_set_text_fmt(dBright, "Brightness #%s %u%%#", hx(C_INK), s.brightness);
  if (s.dimAfterMin) lv_label_set_text_fmt(dDim, "Dim after %u min", s.dimAfterMin);
  else lv_label_set_text(dDim, "Screen always on");
  const int rssi = net::wifiRssi();
  const std::string why = net::wifiProblem(true);
  if (!rssi) lv_label_set_text_fmt(dWifi, "Wi-Fi: %s", why.empty() ? "not connected" : why.c_str());
  else lv_label_set_text_fmt(dWifi, "Wi-Fi signal: %s (%d dBm)", rssi > -60 ? "good" : rssi > -72 ? "fair" : "weak", rssi);
  const uint32_t up = millis() / 60000;
  if (up < 60) lv_label_set_text_fmt(dUp, "On for %lu min", (unsigned long)up);
  else if (up < 48 * 60) lv_label_set_text_fmt(dUp, "On for %lu h %lu min", (unsigned long)(up / 60), (unsigned long)(up % 60));
  else lv_label_set_text_fmt(dUp, "On for %lu days", (unsigned long)(up / 1440));
}

// ---- Connection: Wi-Fi -> internet -> GX device -> MQTT -> data ---------------------
static void roundConnection(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_16, C_MUTED, 30, "Connection");
  static const char* NAMES[C_ROWS] = {"Wi-Fi", "Address", "Internet", "GX device", "MQTT", "Data"};
  for (int i = 0; i < C_ROWS; i++) {
    lv_obj_t* r = plain(t);
    lv_obj_set_size(r, 272, 28);
    lv_obj_align(r, LV_ALIGN_TOP_MID, 0, 56 + i * 30);
    cDot[i] = plain(r);
    lv_obj_set_size(cDot[i], 8, 8);
    lv_obj_set_style_radius(cDot[i], 4, 0);
    lv_obj_set_style_bg_opa(cDot[i], LV_OPA_COVER, 0);
    lv_obj_align(cDot[i], LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* k = label(r, &lv_font_montserrat_14, C_MUTED, NAMES[i]);
    lv_obj_align(k, LV_ALIGN_LEFT_MID, 14, 0);
    cVal[i] = label(r, &lv_font_montserrat_14, C_INK, DASH);
    lv_obj_set_width(cVal[i], 170);
    lv_obj_set_style_text_align(cVal[i], LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(cVal[i], LV_LABEL_LONG_DOT);
    lv_obj_align(cVal[i], LV_ALIGN_RIGHT_MID, 0, 0);
  }
  cProblem = centred(t, &lv_font_montserrat_14, C_WARN, 240);
  lv_obj_set_width(cProblem, 250);
  lv_obj_align(cProblem, LV_ALIGN_TOP_MID, 0, 240);
  lv_label_set_long_mode(cProblem, LV_LABEL_LONG_DOT);
  lv_obj_set_height(cProblem, 54);  // three lines at most
}

/** One row: green = working, amber = a problem to fix, grey = not used / waiting. */
static void connRow(int i, int level, const char* fmt, ...) {
  char b[80];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  lv_label_set_text(cVal[i], b);
  lv_obj_set_style_bg_color(cDot[i], level > 0 ? C_GOOD : level < 0 ? C_WARN : C_FAINT, 0);
}

static void updateConnection(const Live& l, const Settings& s, bool ok) {
  const bool online = net::connected();
  // Wi-Fi
  const std::string why = net::wifiProblem(true);
  const int rssi = net::wifiRssi();
  if (online) connRow(C_ROW_WIFI, rssi > -75 ? 1 : -1, "%s, %s", net::ssidInUse().c_str(), rssi > -60 ? "good" : rssi > -72 ? "fair" : "weak");
  else if (!why.empty()) connRow(C_ROW_WIFI, -1, "%s", why.c_str());
  else if (net::apMode()) connRow(C_ROW_WIFI, -1, "%s", "not connected");
  else connRow(C_ROW_WIFI, 0, "%s", "joining...");
  // address (where the phone settings page is)
  const std::string addr = net::address();
  std::string host = addr.substr(addr.find("//") == std::string::npos ? 0 : addr.find("//") + 2);
  if (!host.empty() && host.back() == '/') host.pop_back();
  if (online) connRow(C_ROW_ADDR, 1, "%s", host.c_str());
  else connRow(C_ROW_ADDR, 0, "%s", DASH);
  // internet: for the clock and updates, and for the GX device itself when it's reached through VRM
  const bool clockSet = time(nullptr) > 1700000000;
  if (!online) connRow(C_ROW_NET, 0, "%s", DASH);
  else if (clockSet) connRow(C_ROW_NET, 1, "%s", "OK");
  else connRow(C_ROW_NET, 0, "%s", "no reply yet (clock not set)");
  // the GX device, its MQTT broker and the data coming from it
  if (s.demo) {
    connRow(C_ROW_GX, 0, "%s", "demo data");
    connRow(C_ROW_MQTT, 0, "%s", DASH);
    connRow(C_ROW_DATA, 1, "%s", "demo data");
  } else if (!gxSetUp(s)) {
    connRow(C_ROW_GX, -1, "%s", "not set up");
    connRow(C_ROW_MQTT, 0, "%s", DASH);
    connRow(C_ROW_DATA, 0, "%s", DASH);
  } else {
    const std::string broker = vrmBroker(s.portalId);
    if (s.link == LINK_VRM) connRow(C_ROW_GX, online ? (victron::connected() ? 1 : 0) : 0, "VRM, %s", broker.substr(0, broker.find('.')).c_str());
    else connRow(C_ROW_GX, online ? (victron::connected() ? 1 : 0) : 0, "%s:%u", s.host.c_str(), s.mqttPort);
    if (!online) connRow(C_ROW_MQTT, 0, "%s", DASH);
    else if (victron::connected()) connRow(C_ROW_MQTT, 1, "OK, %d msg/min", victron::messagesPerMinute());
    else connRow(C_ROW_MQTT, l.error[0] ? -1 : 0, "%s", l.error[0] ? "can't connect" : "connecting...");
    if (ok) connRow(C_ROW_DATA, 1, "%s, %lu s ago", l.portal[0] ? l.portal : "OK", (unsigned long)((millis() - l.updatedMs) / 1000));
    else if (victron::connected()) connRow(C_ROW_DATA, -1, "%s", l.portal[0] ? "waiting for data..." : "no portal ID yet");
    else connRow(C_ROW_DATA, 0, "%s", DASH);
  }
  // what's wrong, in the GX connection's own words
  if (!ok && online && !s.demo && gxSetUp(s)) {
    const std::string st = victron::status();
    lv_label_set_text(cProblem, l.error[0] ? l.error : st.c_str());
  } else {
    lv_label_set_text(cProblem, "");
  }
}

// "Change Wi-Fi": shown while the setup hotspot is open from the Settings page.
static void buildWifiBox(lv_obj_t* scr) {
  wifiBox = plain(scr);
  lv_obj_set_size(wifiBox, S, S);
  lv_obj_set_style_bg_color(wifiBox, C_BG, 0);
  lv_obj_set_style_bg_opa(wifiBox, LV_OPA_COVER, 0);
  lv_obj_add_flag(wifiBox, LV_OBJ_FLAG_CLICKABLE);  // keep touches off the page underneath
  centred(wifiBox, &lv_font_montserrat_20, C_INK, 30, "Change Wi-Fi");
  // QR code to join the hotspot: always black on white, so any phone camera reads it
  // shown only once the hotspot is really up: a phone that scans too early finds no network
  // and goes back to its own Wi-Fi
  lv_obj_t* card = wifiCard = plain(wifiBox);
  lv_obj_set_size(card, 146, 146);
  lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 60);
  lv_obj_set_style_radius(card, 12, 0);
  lv_obj_set_style_bg_color(card, lv_color_white(), 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  lv_obj_t* qr = lv_qrcode_create(card, 128, lv_color_black(), lv_color_white());
  static const char JOIN[] = "WIFI:T:nopass;S:" AP_NAME_STR ";;";
  lv_qrcode_update(qr, JOIN, sizeof JOIN - 1);
  lv_obj_center(qr);
  lv_obj_t* steps = wifiSteps = centred(wifiBox, &lv_font_montserrat_14, C_MUTED, 212, "");
  lv_obj_set_width(steps, 290);
  lv_obj_align(steps, LV_ALIGN_TOP_MID, 0, 212);
  lv_label_set_text_fmt(steps,
                        "Scan to join #%s " AP_NAME_STR "#\nPhone says no internet? Stay on it.\nPick the new Wi-Fi and Save.\nNo page? Open #%s 192.168.4.1#",
                        hx(C_INK), hx(C_INK));
  wifiWait = centred(wifiBox, &lv_font_montserrat_16, C_MUTED, 150, "Starting the hotspot...\nThe code shows when\nit's ready to join.");
  wifiClose = pill(wifiBox, 150, 290, [](lv_event_t*) { net::closeSetupHotspot(); });
  lv_label_set_text(wifiClose, "Close");
  lv_obj_add_flag(wifiBox, LV_OBJ_FLAG_HIDDEN);
}

// ---- build ---------------------------------------------------------------------
static void onScroll(lv_event_t*) { page = lv_obj_get_index(lv_tileview_get_tile_act(tiles)); }

void create() {
  lv_obj_t* scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C_BG, 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  // edge ring: battery charge (solar against yesterday on the Solar page)
  ring = lv_arc_create(scr);
  lv_obj_set_size(ring, S - 8, S - 8);
  lv_obj_center(ring);
  lv_arc_set_rotation(ring, 270);
  lv_arc_set_bg_angles(ring, 0, 360);
  lv_arc_set_range(ring, 0, 100);
  lv_arc_set_value(ring, 0);
  lv_obj_remove_style(ring, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(ring, 10, LV_PART_MAIN);
  lv_obj_set_style_arc_width(ring, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(ring, C_FAINT, LV_PART_MAIN);
  lv_obj_set_style_arc_color(ring, C_BATT, LV_PART_INDICATOR);

  tiles = lv_tileview_create(scr);
  lv_obj_set_size(tiles, S, S);
  lv_obj_set_style_bg_opa(tiles, LV_OPA_TRANSP, 0);
  lv_obj_set_scrollbar_mode(tiles, LV_SCROLLBAR_MODE_OFF);
  lv_obj_t* t[PAGES];
  for (int i = 0; i < PAGES; i++) {
    const lv_dir_t dir = i == 0 ? (lv_dir_t)LV_DIR_RIGHT : i == PAGES - 1 ? (lv_dir_t)LV_DIR_LEFT : (lv_dir_t)(LV_DIR_LEFT | LV_DIR_RIGHT);
    t[i] = lv_tileview_add_tile(tiles, i, 0, dir);
    lv_obj_set_scrollbar_mode(t[i], LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(t[i], LV_OBJ_FLAG_SCROLLABLE);
  }
  lv_obj_add_event_cb(tiles, onScroll, LV_EVENT_VALUE_CHANGED, nullptr);
  roundNow(t[P_NOW]);
  roundBattery(t[P_BATT]);
  roundSolar(t[P_SOLAR]);
  roundAc(t[P_AC]);
  roundTanks(t[P_TANKS]);
  roundToday(t[P_TODAY]);
  roundSettings(t[P_SET]);
  roundScreen(t[P_SCREEN]);
  roundConnection(t[P_CONN]);

  // status line and page dots along the bottom
  lv_obj_t* st = plain(scr);
  lv_obj_set_size(st, LV_SIZE_CONTENT, 24);
  lv_obj_set_flex_flow(st, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(st, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(st, 7, 0);
  lv_obj_align(st, LV_ALIGN_TOP_MID, 0, 282);
  statusDot = plain(st);
  lv_obj_set_size(statusDot, 8, 8);
  lv_obj_set_style_radius(statusDot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(statusDot, LV_OPA_COVER, 0);
  statusLbl = label(st, &lv_font_montserrat_14, C_MUTED, "Starting...");
  lv_obj_set_style_max_width(statusLbl, 250, 0);
  lv_label_set_long_mode(statusLbl, LV_LABEL_LONG_DOT);
  for (int i = 0; i < PAGES; i++) {
    dots[i] = plain(scr);
    lv_obj_set_size(dots[i], 6, 6);
    lv_obj_set_style_radius(dots[i], 3, 0);
    lv_obj_set_style_bg_opa(dots[i], LV_OPA_COVER, 0);
  }
  buildWifiBox(scr);
  update();
}

void rebuild() {
  const int keep = page;
  lv_obj_clean(lv_scr_act());
  create();
  showPage(keep);
}

void showPage(int p) {
  page = (p % PAGES + PAGES) % PAGES;
  lv_obj_set_tile_id(tiles, page, 0, LV_ANIM_OFF);
}

void knob(int clicks) {
  page = ((page + clicks) % PAGES + PAGES) % PAGES;  // round and round
  lv_obj_set_tile_id(tiles, page, 0, LV_ANIM_ON);
}

void setRanges(int) {}  // the round screen has no range buttons

// ---- update --------------------------------------------------------------------
static void updateNow(const Live& l, const Settings& s, bool ok, bool low) {
  char b[32];
  const bool needSetup = net::apMode() || (!s.demo && !gxSetUp(s));
  if (needSetup) {
    if (net::apMode())
      lv_label_set_text_fmt(nSetup, "To set up, join the Wi-Fi\n#%s " AP_NAME_STR "#\non your phone", hx(C_ACCENT));
    else
      lv_label_set_text_fmt(nSetup, "Open\n#%s %s#\non your phone to finish setting up", hx(C_ACCENT), net::address().c_str());
    lv_obj_clear_flag(nSetup, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(nBody, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_add_flag(nSetup, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(nBody, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(nAcLbl, acInName(l, s));
  if (!ok) {
    lv_label_set_text(nSoc, BIG_DASH);
    for (lv_obj_t* o : {nSolar, nAc, nLoad}) lv_label_set_text(o, DASH);
    for (lv_obj_t* o : {nBattLine, nSolarSub, nAcSub, nLoadSub}) lv_label_set_text(o, "");
    return;
  }
  if (!std::isnan(l.soc)) lv_label_set_text_fmt(nSoc, "%d", (int)lroundf(l.soc));
  else lv_label_set_text(nSoc, BIG_DASH);
  lv_obj_set_style_text_color(nSoc, low ? C_WARN : C_BATT, 0);
  char t[24];
  fmtPowerUnit(b, sizeof b, l.battery);
  if (l.battery > IDLE_KW) lv_label_set_text_fmt(nBattLine, LV_SYMBOL_CHARGE " Charging %s", b);
  else if (l.battery < -IDLE_KW && duration(t, sizeof t, l.ttgMin)) lv_label_set_text_fmt(nBattLine, "Using %s - %s left", b, t);
  else if (l.battery < -IDLE_KW) lv_label_set_text_fmt(nBattLine, "Using %s", b);
  else lv_label_set_text(nBattLine, "Idle");
  lv_obj_set_style_text_color(nBattLine, low ? C_WARN : C_BATT, 0);

  lv_label_set_text(nSolar, power(b, sizeof b, l.solar));
  if (!std::isnan(l.solarToday)) lv_label_set_text_fmt(nSolarSub, "%.1f kWh", l.solarToday);
  else lv_label_set_text(nSolarSub, "");
  lv_label_set_text(nAc, l.acConnected ? power(b, sizeof b, fabsf(l.acIn)) : DASH);
  lv_label_set_text(nAcSub, l.acConnected ? "connected" : "no power");
  lv_obj_set_style_text_color(nAc, l.acConnected ? C_ACIN : C_MUTED, 0);
  lv_label_set_text(nLoad, power(b, sizeof b, l.house));
  if (!std::isnan(l.dcLoad) && !std::isnan(l.acLoad)) {
    char d[16];
    fmtPowerUnit(d, sizeof d, l.dcLoad);
    lv_label_set_text_fmt(nLoadSub, "DC %s", d);
  } else {
    lv_label_set_text(nLoadSub, "");
  }
}

static void updateBatteryPage(const Live& l, bool haveSoc, bool low) {
  char b[32];
  if (!haveSoc) {
    lv_label_set_text(bPct, BIG_DASH);
    lv_obj_set_width(bFill, 0);
    for (lv_obj_t* o : {bState, bEta, bVA}) lv_label_set_text(o, "");
    return;
  }
  const int soc = (int)lroundf(l.soc);
  lv_label_set_text_fmt(bPct, "%d", soc);
  const int inner = BATT_W - 2 * (BATT_BORDER + BATT_PAD);
  lv_obj_set_width(bFill, soc <= 0 ? 0 : LV_MAX(6, inner * LV_MIN(soc, 100) / 100));
  lv_obj_set_style_bg_color(bFill, low ? C_WARN : C_BATT, 0);
  lv_obj_set_style_text_color(bPct, low ? C_WARN : C_BATT, 0);
  fmtPowerUnit(b, sizeof b, l.battery);
  char eta[48] = "", d[24];
  if (l.battery > IDLE_KW) {
    const char* st = l.sysState >= 3 && l.sysState <= 7 ? stateName(l.sysState) : nullptr;  // Bulk, Absorption, Float...
    lv_label_set_text_fmt(bState, LV_SYMBOL_CHARGE " Charging %s", b);
    if (st) snprintf(eta, sizeof eta, "%s", st);
  } else if (l.battery < -IDLE_KW) {
    lv_label_set_text_fmt(bState, "Discharging %s", b);
    if (duration(d, sizeof d, l.ttgMin)) snprintf(eta, sizeof eta, "%s left", d);
  } else {
    lv_label_set_text(bState, soc >= 99 ? "Full" : "Idle");
  }
  if (!eta[0] && !std::isnan(l.consumedAh) && fabsf(l.consumedAh) >= 0.1f) snprintf(eta, sizeof eta, "%.1f Ah used", fabsf(l.consumedAh));
  lv_label_set_text(bEta, eta);
  lv_obj_set_style_text_color(bState, low ? C_WARN : C_BATT, 0);
  if (!std::isnan(l.battV) && !std::isnan(l.battA)) lv_label_set_text_fmt(bVA, "%.2f V   %+.1f A", l.battV, l.battA);
  else if (!std::isnan(l.battV)) lv_label_set_text_fmt(bVA, "%.2f V", l.battV);
  else lv_label_set_text(bVA, "");
}

static void updateSolarPage(const Live& l, bool ok) {
  char v[16];
  const char* u;
  fmtPower(v, sizeof v, &u, l.solar);
  lv_label_set_text(sNow, ok && !std::isnan(l.solar) ? v : BIG_DASH);
  lv_label_set_text(sNowUnit, u);
  setKwh(sToday, ok ? l.solarToday : NAN);
  setKwh(sYday, ok ? l.solarYesterday : NAN);
  if (!ok || l.nMppt == 0) {
    lv_label_set_text(sInfo, ok ? "No solar chargers found" : "");
  } else if (l.nMppt == 1) {
    const SolarCharger& c = l.mppt[0];
    if (!std::isnan(c.pvV)) lv_label_set_text_fmt(sInfo, "%s - panels %.0f V", c.state >= 0 ? stateName(c.state) : "On", c.pvV);
    else lv_label_set_text(sInfo, c.state >= 0 ? stateName(c.state) : "");
  } else {
    lv_label_set_text_fmt(sInfo, "%d chargers - %s", l.nMppt, l.mppt[0].state >= 0 ? stateName(l.mppt[0].state) : "On");
  }
}

static void updateAcPage(const Live& l, const Settings& s, bool ok) {
  char b[32];
  const char* u;
  lv_label_set_text(aTitle, acInName(l, s));
  fmtPower(b, sizeof b, &u, fabsf(l.acIn));
  lv_label_set_text(aPow, ok && l.acConnected && !std::isnan(l.acIn) ? b : BIG_DASH);
  lv_obj_set_style_text_color(aPow, l.acConnected ? C_ACIN : C_MUTED, 0);
  lv_label_set_text(aPowUnit, u);
  if (!ok) {
    lv_label_set_text(aLine, "");
    for (lv_obj_t* o : {aLimit, aInv, aLoads}) lv_label_set_text(o, DASH);
    return;
  }
  if (l.acConnected) {
    char v[40] = "";
    if (!std::isnan(l.acInV)) snprintf(v, sizeof v, "  %.0f V", l.acInV);
    if (!std::isnan(l.acInHz)) snprintf(v + strlen(v), sizeof v - strlen(v), "  %.1f Hz", l.acInHz);
    lv_label_set_text_fmt(aLine, "#%s Connected#%s", hx(C_GOOD), v);
  } else {
    lv_label_set_text(aLine, "Not connected");
  }
  if (!std::isnan(l.acInLimit)) lv_label_set_text_fmt(aLimit, "%.1f A", l.acInLimit);
  else lv_label_set_text(aLimit, DASH);
  lv_label_set_text(aInv, l.sysState >= 0 ? stateName(l.sysState) : DASH);
  lv_label_set_text(aLoads, power(b, sizeof b, l.acLoad));
}

static void updateTanksPage(const Live& l, const Settings& s, bool ok) {
  const int nt = ok ? std::min(l.nTanks, R_TANKS) : 0;
  // as many temperatures as still fit (the page shows about five rows)
  const int nm = ok ? std::min(l.nTemps, std::min(R_TEMPS, nt >= 4 ? 1 : nt == 3 ? 2 : 4)) : 0;
  int y = nt + nm >= 5 ? 56 : 64;
  for (int i = 0; i < R_TANKS; i++) {
    if (i >= nt) {
      lv_obj_add_flag(kTank[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    const Tank& t = l.tanks[i];
    lv_obj_clear_flag(kTank[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(kTank[i], LV_ALIGN_TOP_MID, 0, y);
    y += 44;
    lv_label_set_text(kTankName[i], t.name);
    const bool waste = t.fluid == 2 || t.fluid == 5;
    const bool warn = !std::isnan(t.level) && (waste ? t.level >= 80 : t.level <= 15);
    const lv_color_t c = warn ? C_WARN : waste ? C_MUTED : t.fluid == 1 ? C_ACCENT : C_SOLAR;
    lv_obj_set_style_bg_color(kTankFill[i], c, 0);
    lv_obj_set_style_text_color(kTankPct[i], warn ? C_WARN : C_INK, 0);
    if (std::isnan(t.level)) {
      lv_label_set_text(kTankPct[i], DASH);
      lv_obj_set_width(kTankFill[i], 0);
    } else {
      lv_label_set_text_fmt(kTankPct[i], "%.0f%%", t.level);
      lv_obj_set_width(kTankFill[i], (int)(224 * constrain(t.level, 0.0f, 100.0f) / 100));
    }
  }
  for (int i = 0; i < R_TEMPS; i++) {
    if (i >= nm) {
      lv_obj_add_flag(kTemp[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    const TempSensor& t = l.temps[i];
    lv_obj_clear_flag(kTemp[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(kTemp[i], LV_ALIGN_TOP_MID, 0, y);
    y += 34;
    lv_label_set_text(kTempName[i], t.name);
    char b[16];
    fmtTemp(b, sizeof b, t.c, s.celsius);
    lv_label_set_text(kTempVal[i], b);
  }
  if (ok && nt == 0 && nm == 0) lv_obj_clear_flag(kNone, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(kNone, LV_OBJ_FLAG_HIDDEN);
}

static void updateTodayPage(const Live& l, const Settings& s, bool ok) {
  lv_label_set_text_fmt(tAcInName, "From %s", acInLower(l, s));
  const DayRecord d = data::today();
  if (!d.date) {
    for (lv_obj_t* o : {tSolar, tAcIn, tUsed, tChg, tDis}) lv_label_set_text(o, DASH);
    return;
  }
  setKwh(tSolar, ok && !std::isnan(l.solarToday) ? l.solarToday : d.solar);  // the chargers' own count when there is one
  setKwh(tAcIn, d.acIn);
  setKwh(tUsed, d.house());
  setKwh(tChg, d.chg);
  setKwh(tDis, d.dis);
}

static void updateSettingsPage(const Live& l, const Settings& s) {
  const std::string addr = net::address();
  lv_label_set_text(xAddr, addr.length() ? addr.c_str() : DASH);
  lv_label_set_text_fmt(xWifi, "Wi-Fi: %s", net::connected() ? net::ssidInUse().c_str() : net::apMode() ? "not connected" : "connecting...");
  lv_label_set_text_fmt(xPal, "Colours: %s", PALETTE_NAMES[s.palette % PALETTES]);
  lv_label_set_text_fmt(xTheme, "Theme: %s", THEME_NAMES[s.theme % 3]);
  const ota::Status os = ota::status();
  if (os.state == ota::State::Downloading || os.state == ota::State::Writing) {
    lv_label_set_text_fmt(xFw, "Installing update... %d%%", os.percent);
  } else if (os.state == ota::State::Done) {
    lv_label_set_text(xFw, "Update installed - restarting");
  } else if (ota::updateAvailable()) {
    if (installAskedAt && millis() - installAskedAt < 8000) lv_label_set_text_fmt(xFw, "#%s Tap again to install %s#", hx(C_GOOD), os.latest.c_str());
    else lv_label_set_text_fmt(xFw, "#%s %s available - tap#", hx(C_GOOD), os.latest.c_str());
  } else if (os.state == ota::State::Checking) {
    lv_label_set_text(xFw, "Checking for updates...");
  } else {
    lv_label_set_text(xFw, "VicTouch " EH_VERSION);
  }
  lv_label_set_recolor(xFw, true);
}

void update() {
  const Live l = liveGet();
  const Settings s = net::settings();
  const bool ok = fresh(l);

  // "Change Wi-Fi" hotspot open
  if (net::setupHotspotByHand()) {
    lv_obj_clear_flag(wifiBox, LV_OBJ_FLAG_HIDDEN);
    const bool ready = net::setupHotspotReady();
    for (lv_obj_t* o : {wifiCard, wifiSteps}) ready ? lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    ready ? lv_obj_add_flag(wifiWait, LV_OBJ_FLAG_HIDDEN) : lv_obj_clear_flag(wifiWait, LV_OBJ_FLAG_HIDDEN);
    if (ready) lv_label_set_text_fmt(wifiClose, "Close  (%d min)", net::setupHotspotMinutesLeft());
    else lv_label_set_text(wifiClose, "Cancel");
  } else {
    lv_obj_add_flag(wifiBox, LV_OBJ_FLAG_HIDDEN);
  }

  // page dots: the current one wider
  int x = C - (PAGES * 6 + (PAGES - 1) * 6 + 10) / 2;
  for (int i = 0; i < PAGES; i++) {
    const int w = i == page ? 16 : 6;
    lv_obj_set_size(dots[i], w, 6);
    lv_obj_set_pos(dots[i], x, 314);
    lv_obj_set_style_bg_color(dots[i], i == page ? C_INK : C_FAINT, 0);
    x += w + 6;
  }

  // status line (the Tanks, Settings, This screen and Connection pages have no room for it)
  const StatusNow stat = statusNow(l, s, true);
  lv_label_set_text(statusLbl, stat.text);
  lv_obj_set_style_text_color(statusLbl, stat.color, 0);
  lv_obj_set_style_bg_color(statusDot, stat.color, 0);
  if (page == P_TANKS || page == P_SET || page == P_SCREEN || page == P_CONN) lv_obj_add_flag(lv_obj_get_parent(statusLbl), LV_OBJ_FLAG_HIDDEN);
  else lv_obj_clear_flag(lv_obj_get_parent(statusLbl), LV_OBJ_FLAG_HIDDEN);

  // edge ring
  const bool haveSoc = ok && !std::isnan(l.soc);
  const bool low = haveSoc && socLow(l, s);
  if (page == P_NOW || page == P_BATT) {
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_HIDDEN);
    lv_arc_set_value(ring, haveSoc ? (int)lroundf(l.soc) : 0);
    lv_obj_set_style_arc_color(ring, low ? C_WARN : C_BATT, LV_PART_INDICATOR);
  } else if (page == P_SOLAR) {
    // today's solar against yesterday's
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_HIDDEN);
    const bool both = ok && !std::isnan(l.solarToday) && !std::isnan(l.solarYesterday) && l.solarYesterday > 0.05f;
    lv_arc_set_value(ring, both ? (int)lroundf(fminf(1, l.solarToday / l.solarYesterday) * 100) : 0);
    lv_obj_set_style_arc_color(ring, C_SOLAR, LV_PART_INDICATOR);
  } else {
    lv_obj_add_flag(ring, LV_OBJ_FLAG_HIDDEN);
  }

  updateNow(l, s, ok, low);
  updateBatteryPage(l, haveSoc, low);
  updateSolarPage(l, ok);
  updateAcPage(l, s, ok);
  updateTanksPage(l, s, ok);
  updateTodayPage(l, s, ok);
  updateSettingsPage(l, s);
  updateScreenPage(s);
  updateConnection(l, s, ok);
}

}  // namespace ui
