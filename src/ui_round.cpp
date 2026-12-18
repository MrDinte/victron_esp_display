// The round 360x360 layout for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8.
// Pages: Now (Venus OS "Brief"-style gauges), Controls (relays, switches, screen shortcuts),
// Battery, Batteries (each pack with its own BMS: WattCycle through the battery bridge),
// Solar, AC input (shore / grid / generator), Tanks, Sensors (temperature and humidity,
// Bluetooth ones too), Today, Settings, This screen and Connection. Turn the knob
// (or swipe) to change page; the edge ring shows the battery charge on the Battery page and
// solar against yesterday on the Solar page.
// The 4" ES3C40P (GC_40, 480x320) shows these same pages scaled by 8/9 into a 320x320 square
// in the middle (ui_scale.h), with page arrows left and right in place of the knob.
#include <cstdarg>
#include <ctime>
#include <string>
#include <vector>

#include "board.h"
#include "ui.h"
#include "ui_common.h"
#include "victron.h"
#include "ui_scale.h"  // last: scales these 360x360 pages for the 4" (no change on the knob)

#ifndef EH_VERSION
#define EH_VERSION "0.0.0"
#endif

namespace ui {

static constexpr int S = 360;  // the pages' size in design pixels (the knob's screen; 320 real on the 4")
static constexpr int C = S / 2;            // centre
// Tanks and temperatures share one page (P_SENS) with a "Temps | Tanks" switch at the top (owner, 2026-12-17: "remove
// the duplicate sensor page off the round knob screen": as two pages the knob stopped twice on the same switch).
#ifdef GC_KNOB18
// The knob has no Controls page (owner, 2026-12-18: "remove the controls tab ... I don't need relay control on this
// device"): its brightness, theme, colours and Wi-Fi are on Settings and This screen. P_CTRL stays as a name, but no
// tile is made for it (TILES), and Now has only the Settings shortcut.
enum { P_NOW, P_BATT, P_PACKS, P_SOLAR, P_AC, P_SENS, P_TODAY, P_SET, P_SCREEN, P_CONN, P_CTRL, PAGES };
static constexpr bool HAS_CONTROLS = false;
static constexpr int TILES = P_CTRL;
#else
enum { P_NOW, P_CTRL, P_BATT, P_PACKS, P_SOLAR, P_AC, P_SENS, P_TODAY, P_SET, P_SCREEN, P_CONN, PAGES };
static constexpr bool HAS_CONTROLS = true;
static constexpr int TILES = PAGES;
#endif
// Two rounds of pages: Now..Today, and Settings, This screen, Connection. The knob, the side arrows and
// swipes stay in the round you're in; Settings is opened with the cog, and Home leaves it (owner,
// 2026-12-15: "hide settings page from the swipes just accessible from the settings cog").
static int roundLo(int p) { return p < P_SET ? P_NOW : P_SET; }
static int roundHi(int p) { return p < P_SET ? P_SET - 1 : TILES - 1; }

static const char* DASH = "-";                 // built-in fonts
static const char* BIG_DASH = "\xE2\x80\x93";  // en dash, only in the eh_num_* fonts

static lv_obj_t *tiles, *ring, *statusDot, *statusLbl, *dots[PAGES];
static int page = 0;
// Now
static lv_obj_t* nUpdDot;  // red dot on the Settings shortcut while an update is available
static lv_obj_t *nBody, *nSetup, *nSoc, *nBattLine, *nSolar, *nAcLbl, *nAc, *nLoad, *nTanksLbl;
// Now: gauges round the edge, filling from the bottom up. Left: battery, then up to 2 tanks.
// Right: solar, AC input, loads, each against the most it has shown since the screen started.
static constexpr int G_N = 3, G_R0 = 172, G_STEP = 15, G_W = 10;
static lv_obj_t *gLeft[G_N], *gRight[G_N];
static float gPeak[G_N] = {0.4f, 1.0f, 0.6f};  // kW, the least each gauge goes up to
// Controls: relays and switches, then screen shortcuts
static lv_obj_t *qRow[MAX_SWITCHES], *qName[MAX_SWITCHES], *qSw[MAX_SWITCHES], *qHold[MAX_SWITCHES];
static lv_obj_t *qNone, *qNote, *qBright, *qTheme, *qPal, *qHome;
static char qPath[MAX_SWITCHES][72];
static int qWant[MAX_SWITCHES];
static uint32_t qAt[MAX_SWITCHES];  // when the screen asked the GX to switch it (0 = not waiting)
// Sensors: a round gauge per sensor (temperature outside, humidity inside)
static lv_obj_t *eBox[MAX_TEMPS], *eTArc[MAX_TEMPS], *eHArc[MAX_TEMPS], *eName[MAX_TEMPS], *eVal[MAX_TEMPS], *eHum[MAX_TEMPS], *eNone;
static int eLayout = -1;
// Battery
static lv_obj_t *bBody, *bCap, *bFill, *bPct, *bState, *bEta, *bVA;
// Batteries: each pack with its own BMS. An overview of the packs side by side (no scrolling);
// a tap on one opens its own page with all its BMS data and cells.
static lv_obj_t *pTop, *pTitle, *pEmpty, *pEmptySub, *pShare, *pHint;
static lv_obj_t *pCol[MAX_PACKS], *pName[MAX_PACKS], *pCap[MAX_PACKS], *pBody[MAX_PACKS], *pFill[MAX_PACKS], *pSoc[MAX_PACKS],
    *pV[MAX_PACKS], *pA[MAX_PACKS];
// A pack's own page (owner, 2026-12-09: "make each battery icon clickable and then it opens new page not
// able to be scrolled from ... subpage that has cell health"): a tap on a battery in the overview opens it
// over everything; Back, Home or a knob turn closes it. Not one of the pages the knob turns through.
static lv_obj_t *pCard[MAX_PACKS], *pCardName[MAX_PACKS], *pCardSoc[MAX_PACKS], *pCardFill[MAX_PACKS], *pPower[MAX_PACKS],
    *pAh[MAX_PACKS], *pSpread[MAX_PACKS], *pTemps[MAX_PACKS], *pLife[MAX_PACKS], *pStatus[MAX_PACKS];
static lv_obj_t *pCell[MAX_PACKS][MAX_CELLS], *pCellFill[MAX_PACKS][MAX_CELLS], *pCellV[MAX_PACKS][MAX_CELLS], *pCellTag[MAX_PACKS][MAX_CELLS];
static constexpr int PK_CELL_H = 34;  // a cell's upright bar
static lv_obj_t* pDetail = nullptr;  // the open pack's page
static int pOpen = -1;                 // which pack it shows, -1 = closed
static int pLayout = -1;
static constexpr int PK_TOP_H = 300;  // the overview: what shows before scrolling
#ifdef GC_SIM
static int simOpenPack = -1;
#endif
// Solar
static lv_obj_t *sNow, *sNowUnit, *sToday, *sYday, *sInfo, *sHint, *sHintBtn;
// Solar's last 14 days, a column a day with a block per charger (owner, 2026-12-16: "can you get the solar
// history per controller on the screen?"): a tap on the Solar page opens it over everything, like a pack's page.
static lv_obj_t *sDays, *sDaysTotal, *sDaysNone, *sDaysSeg[SOLAR_DAYS][MAX_MPPT], *sDaysName[SOLAR_DAYS];
static lv_obj_t *sKeyRow[MAX_MPPT], *sKeyName[MAX_MPPT], *sKeyKwh[MAX_MPPT];
static bool sDaysOpen = false;
#ifdef GC_SIM
static bool simSolarDays = false;
static bool simTanks = false;
static bool simChargers = false;  // SIM_CHARGERS: the chargers side by side open  // SIM "tanks": the Sensors page showing its tanks
#endif
// AC input
static lv_obj_t *aTitle, *aPow, *aPowUnit, *aLine, *aLimit, *aInv, *aLoads;
// Tanks & temperatures
static constexpr int R_TANKS = 5;
static lv_obj_t *kTank[R_TANKS], *kTankName[R_TANKS], *kTankPct[R_TANKS], *kTankFill[R_TANKS], *kNone;
// Today
static lv_obj_t *tSolar, *tAcIn, *tAcInName, *tUsed, *tChg, *tDis;
// Settings
static lv_obj_t *xAddr, *xWifi, *xPal, *xTheme, *xFw, *xReset;
// "Change Wi-Fi": the setup hotspot is open; a QR code for the phone to join it
static lv_obj_t *wifiBox, *wifiCard, *wifiSteps, *wifiWait, *wifiClose;
// This screen
static lv_obj_t *dBatt, *dBattSub, *dBright, *dDim, *dSleep, *dFlip, *dWifi;
// Connection: each link from Wi-Fi to the GX device, with a coloured dot
enum { C_ROW_WIFI, C_ROW_ADDR, C_ROW_NET, C_ROW_GX, C_ROW_MQTT, C_ROW_DATA, C_ROWS };
static lv_obj_t *cDot[C_ROWS], *cVal[C_ROWS], *cProblem;
static uint32_t installAskedAt = 0;
static lv_obj_t* nSetupBtn;  // "Choose Wi-Fi" on the Now page while there's no Wi-Fi
static void openWifiPicker();

static constexpr int BATT_W = 112, BATT_H = 54, BATT_PAD = 5, BATT_BORDER = 5;

// ---- helpers -------------------------------------------------------------------
static void show(lv_obj_t* o, bool on) { on ? lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
// The Home page "Boxes" style is on the 4" only; the knob keeps the round gauges (owner, 2026-12-17)
#ifdef GC_40
static constexpr bool HOME_BOXES = true;
#else
static constexpr bool HOME_BOXES = false;
#endif
static bool boxesHome(const Settings& s) { return HOME_BOXES && s.homeStyle == 1; }

static void syncHome();
static void openPack(int i);
static void openSolarDays(bool on);
static void openCharger(int i);
static void openChargers(bool on);
static void closeOverlays() {
  openPack(-1);
  openChargers(false);
  openSolarDays(false);
  openCharger(-1);
}
static void goPage(int p) {
  closeOverlays();
  page = p;
  lv_obj_set_tile_id(tiles, page, 0, LV_ANIM_ON);
  syncHome();
}

/** Fresh water blue, waste grey, fuel and gas amber; warning colour when nearly empty (waste: nearly full). */
static lv_color_t tankColor(const Tank& t) {
  const bool waste = t.fluid == 2 || t.fluid == 5;
  const bool warn = !std::isnan(t.level) && (waste ? t.level >= 80 : t.level <= 15);
  // fresh water: a lighter blue than the battery's
  return warn ? C_WARN : waste ? C_MUTED : t.fluid == 1 ? lv_color_mix(lv_color_white(), C_ACCENT, 110) : C_SOLAR;
}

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

/** A bigger pill (42 px, 20 px text) for the Wi-Fi screens. */
static lv_obj_t* bigPill(lv_obj_t* parent, int w, int y, lv_event_cb_t cb) {
  lv_obj_t* l = pill(parent, w, y, cb);
  lv_obj_t* b = lv_obj_get_parent(l);
  lv_obj_set_height(b, 42);
  lv_obj_set_style_radius(b, 21, 0);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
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
/** One gauge of the Now page: i = 0 outermost. Left ones fill up the left side, right ones the right. */
static lv_obj_t* gauge(lv_obj_t* parent, int i, bool right) {
  const int r = G_R0 - i * G_STEP;
  lv_obj_t* a = lv_arc_create(parent);
  lv_obj_set_size(a, 2 * r, 2 * r);
  lv_obj_align(a, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_style_pad_all(a, 0, 0);
  if (right) {
    lv_arc_set_bg_angles(a, 300, 60);
    lv_arc_set_mode(a, LV_ARC_MODE_REVERSE);  // from the bottom up
  } else {
    lv_arc_set_bg_angles(a, 120, 240);
  }
  lv_arc_set_range(a, 0, 100);
  lv_arc_set_value(a, 0);
  lv_obj_remove_style(a, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(a, G_W, LV_PART_MAIN);
  lv_obj_set_style_arc_width(a, G_W, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, C_FAINT, LV_PART_MAIN);
  lv_obj_set_style_arc_opa(a, LV_OPA_60, LV_PART_MAIN);
  return a;
}

static lv_obj_t* nTile;  // the Now page
static void roundBoxes(lv_obj_t* t);

static void roundNow(lv_obj_t* t) {
  nTile = t;
  if (HOME_BOXES) roundBoxes(t);
  nBody = plain(t);
  lv_obj_set_size(nBody, S, S);
  for (int i = 0; i < G_N; i++) {
    gLeft[i] = gauge(nBody, i, false);
    gRight[i] = gauge(nBody, i, true);
  }
  // shortcuts at the top: Controls and Settings
  auto shortcut = [](int dx, const char* sym, lv_event_cb_t cb) -> lv_obj_t* {
    lv_obj_t* b = lv_btn_create(nTile);  // on the page itself: both Home styles keep them
    lv_obj_set_size(b, 46, 46);
    lv_obj_align(b, LV_ALIGN_TOP_MID, dx, 12);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = label(b, &lv_font_montserrat_20, C_MUTED, sym);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    return b;
  };
  const int gap = HOME_BOXES ? 54 : 29;
  if (HAS_CONTROLS) shortcut(-gap, LV_SYMBOL_POWER, [](lv_event_t*) { goPage(P_CTRL); });
  // switch the whole Home page between the round gauges and the boxes
  if (HOME_BOXES)
    shortcut(0, LV_SYMBOL_SHUFFLE, [](lv_event_t*) {
      net::setHomeStyle((uint8_t)((net::settings().homeStyle + 1) % HOME_STYLES));
      update();
    });
  lv_obj_t* setBtn = shortcut(HAS_CONTROLS ? gap : 0, LV_SYMBOL_SETTINGS, [](lv_event_t*) { goPage(P_SET); });
  // red dot on the Settings shortcut while a newer firmware version is available
  lv_obj_add_flag(setBtn, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_set_style_pad_all(setBtn, 0, 0);
  nUpdDot = plain(setBtn);
  lv_obj_set_size(nUpdDot, 14, 14);
  lv_obj_set_style_radius(nUpdDot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(nUpdDot, lv_color_hex(0xff3b30), 0);
  lv_obj_set_style_bg_opa(nUpdDot, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(nUpdDot, C_BG, 0);
  lv_obj_set_style_border_width(nUpdDot, 2, 0);
  lv_obj_align(nUpdDot, LV_ALIGN_TOP_RIGHT, 2, -2);
  lv_obj_clear_flag(nUpdDot, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(nUpdDot, LV_OBJ_FLAG_HIDDEN);
  nSoc = bigValue(nBody, &eh_num_76, C_BATT, "%", 66);
  nBattLine = centred(nBody, &lv_font_montserrat_18, C_BATT, 148);
  lv_obj_set_size(nBattLine, 250, 22);  // one line
  lv_label_set_long_mode(nBattLine, LV_LABEL_LONG_DOT);
  // three values: Solar | AC input | Loads, coloured like their gauges
  auto col = [&](int cx, const char* name, lv_color_t color, lv_obj_t** lbl, lv_obj_t** val) {
    lv_obj_t* c = plain(nBody);
    lv_obj_set_size(c, 78, 46);
    lv_obj_set_pos(c, cx - 39, 176);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* l = label(c, &lv_font_montserrat_14, C_MUTED, name);
    if (lbl) *lbl = l;
    *val = label(c, &lv_font_montserrat_20, color, DASH);
  };
  col(C - 76, "Solar", C_SOLAR, nullptr, &nSolar);
  col(C, "AC", C_ACIN, &nAcLbl, &nAc);
  col(C + 76, "Loads", C_LOAD, nullptr, &nLoad);
  // tank levels (or solar today), one line
  nTanksLbl = centred(nBody, &lv_font_montserrat_16, C_MUTED, 230);
  lv_obj_set_size(nTanksLbl, 226, 20);  // one line
  lv_label_set_long_mode(nTanksLbl, LV_LABEL_LONG_DOT);

  // before set-up, or when Wi-Fi can't be joined: how to reach the phone page
  nSetup = centred(t, &lv_font_montserrat_20, C_INK, 92, "");
  lv_obj_set_width(nSetup, 250);
  lv_obj_align(nSetup, LV_ALIGN_TOP_MID, 0, 92);
  lv_label_set_long_mode(nSetup, LV_LABEL_LONG_WRAP);
  lv_obj_add_flag(nSetup, LV_OBJ_FLAG_HIDDEN);
  lv_obj_t* sb = bigPill(t, 220, 196, [](lv_event_t*) { openWifiPicker(); });
  lv_label_set_text(sb, LV_SYMBOL_WIFI "  Choose Wi-Fi");
  nSetupBtn = lv_obj_get_parent(sb);
  lv_obj_add_flag(nSetupBtn, LV_OBJ_FLAG_HIDDEN);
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
  lv_label_set_long_mode(bEta, LV_LABEL_LONG_DOT);  // one line: "Absorption - full in 2 h 10 min"
  lv_obj_set_height(bEta, 20);
  bVA = centred(t, &lv_font_montserrat_16, C_MUTED, 248);
}

// ---- Batteries: each pack with its own BMS (WattCycle through the battery bridge) ----------
/** Open pack i's own page (or close it with -1). */
static void openPack(int i) {
  pOpen = i;
  if (!pDetail) return;
  show(pDetail, i >= 0);
  for (int k = 0; k < MAX_PACKS; k++) show(pCard[k], k == i);
}

/** A thin bar with a fill child (width set in %). */
static lv_obj_t* packBar(lv_obj_t* parent, int w, int h, lv_obj_t** fill) {
  lv_obj_t* bar = plain(parent);
  lv_obj_set_size(bar, w, h);
  lv_obj_set_style_radius(bar, h / 2, 0);
  lv_obj_set_style_clip_corner(bar, true, 0);
  lv_obj_set_style_bg_color(bar, C_FAINT, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  *fill = plain(bar);
  lv_obj_set_size(*fill, 0, LV_PCT(100));
  lv_obj_set_style_radius(*fill, h / 2, 0);
  lv_obj_set_style_bg_color(*fill, C_BATT, 0);
  lv_obj_set_style_bg_opa(*fill, LV_OPA_COVER, 0);
  return bar;
}

static void roundPacks(lv_obj_t* t) {
  // overview: the packs side by side, each an upright battery filling with its charge; tap one for its page
  pTop = plain(t);
  lv_obj_set_size(pTop, S, PK_TOP_H);
  pTitle = centred(pTop, &lv_font_montserrat_20, C_INK, 22, "Batteries");
  for (int i = 0; i < MAX_PACKS; i++) {
    lv_obj_t* c = pCol[i] = plain(pTop);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(c, 6);
    lv_obj_set_style_radius(c, 12, 0);
    lv_obj_set_style_bg_color(c, C_TILE, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(c, [](lv_event_t* e) { openPack((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED,
                        (void*)(intptr_t)i);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    pName[i] = label(c, &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_set_style_text_align(pName[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(pName[i], LV_LABEL_LONG_DOT);
    lv_obj_set_style_pad_bottom(pName[i], 6, 0);
    pCap[i] = plain(c);
    lv_obj_set_style_radius(pCap[i], 3, 0);
    lv_obj_set_style_bg_color(pCap[i], C_FAINT, 0);
    lv_obj_set_style_bg_opa(pCap[i], LV_OPA_COVER, 0);
    pBody[i] = plain(c);
    lv_obj_set_style_radius(pBody[i], 10, 0);
    lv_obj_set_style_border_color(pBody[i], C_FAINT, 0);
    lv_obj_set_style_border_width(pBody[i], 4, 0);
    lv_obj_set_style_pad_all(pBody[i], 3, 0);
    pFill[i] = plain(pBody[i]);
    lv_obj_set_size(pFill[i], LV_PCT(100), 0);
    lv_obj_align(pFill[i], LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_radius(pFill[i], 5, 0);
    lv_obj_set_style_bg_color(pFill[i], C_BATT, 0);
    lv_obj_set_style_bg_opa(pFill[i], LV_OPA_COVER, 0);
    pSoc[i] = label(c, &lv_font_montserrat_28, C_BATT, DASH);
    lv_obj_set_style_pad_top(pSoc[i], 4, 0);
    pV[i] = label(c, &lv_font_montserrat_16, C_INK, "");
    pA[i] = label(c, &lv_font_montserrat_14, C_MUTED, "");
  }
  // do the packs share the work evenly?
  pShare = centred(pTop, &lv_font_montserrat_16, C_GOOD, 252);
  lv_obj_set_size(pShare, 300, LV_SIZE_CONTENT);
  lv_label_set_long_mode(pShare, LV_LABEL_LONG_DOT);
  lv_obj_align(pShare, LV_ALIGN_TOP_MID, 0, 252);
  pHint = centred(pTop, &lv_font_montserrat_14, C_MUTED, 280);
  pEmpty = centred(pTop, &lv_font_montserrat_18, C_INK, 104, "No batteries with their\nown BMS yet.");
  pEmptySub = centred(pTop, &lv_font_montserrat_16, C_MUTED, 162,
                      "WattCycle batteries show here once the VicTouch battery bridge is sending them to the GX device.");
  lv_obj_set_width(pEmptySub, 270);

  pLayout = -1;
}

/** Each pack's own page: built on the screen over the pages, after them (the Home button goes over it). */
static void buildPackDetail(lv_obj_t* scr) {
  pDetail = plain(scr);
  lv_obj_set_size(pDetail, S, S);
  lv_obj_set_style_radius(pDetail, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(pDetail, C_BG, 0);
  lv_obj_set_style_bg_opa(pDetail, LV_OPA_COVER, 0);
  lv_obj_add_flag(pDetail, LV_OBJ_FLAG_CLICKABLE);  // taps and swipes stop here: the pages below don't move
  // Back to the overview
  lv_obj_t* back = lv_btn_create(pDetail);
  lv_obj_set_size(back, 110, 34);
  lv_obj_align(back, LV_ALIGN_TOP_MID, 0, 10);
  lv_obj_set_style_radius(back, 17, 0);
  lv_obj_set_style_bg_color(back, C_TILE, 0);
  lv_obj_set_style_bg_color(back, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(back, 0, 0);
  lv_obj_set_style_pad_all(back, 0, 0);
  lv_obj_set_ext_click_area(back, 8);
  lv_obj_center(label(back, &lv_font_montserrat_16, C_INK, LV_SYMBOL_LEFT "  Back"));
  lv_obj_add_event_cb(back, [](lv_event_t*) { openPack(-1); }, LV_EVENT_CLICKED, nullptr);

  for (int i = 0; i < MAX_PACKS; i++) {
    lv_obj_t* k = pCard[i] = plain(pDetail);
    lv_obj_set_size(k, 252, LV_SIZE_CONTENT);  // clear of the Home button
    lv_obj_set_style_radius(k, 20, 0);
    lv_obj_set_style_bg_color(k, C_TILE, 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(k, 8, 0);
    lv_obj_set_style_pad_ver(k, 10, 0);
    lv_obj_set_flex_flow(k, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(k, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(k, 2, 0);
    lv_obj_align(k, LV_ALIGN_CENTER, 0, 4);
    // name and charge, with a bar
    lv_obj_t* h = plain(k);
    lv_obj_set_size(h, 236, 28);
    pCardName[i] = label(h, &lv_font_montserrat_20, C_INK, "");
    lv_obj_set_width(pCardName[i], 166);
    lv_label_set_long_mode(pCardName[i], LV_LABEL_LONG_DOT);
    lv_obj_align(pCardName[i], LV_ALIGN_LEFT_MID, 0, 0);
    pCardSoc[i] = label(h, &lv_font_montserrat_20, C_BATT, DASH);
    lv_obj_align(pCardSoc[i], LV_ALIGN_RIGHT_MID, 0, 0);
    packBar(k, 236, 8, &pCardFill[i]);
    // V  A  W, then Ah and time to go
    pPower[i] = label(k, &lv_font_montserrat_16, C_INK, "");
    lv_label_set_recolor(pPower[i], true);
    lv_obj_set_style_pad_top(pPower[i], 4, 0);
    pAh[i] = label(k, &lv_font_montserrat_14, C_MUTED, "");
    // cells: an upright bar each (the lowest short, the highest full), mV, lowest / highest marked
    lv_obj_t* ch = plain(k);
    lv_obj_set_size(ch, 236, 22);
    lv_obj_set_style_pad_top(ch, 2, 0);
    lv_obj_align(label(ch, &lv_font_montserrat_14, C_INK, "Cells"), LV_ALIGN_LEFT_MID, 0, 0);
    pSpread[i] = label(ch, &lv_font_montserrat_14, C_GOOD, "");
    lv_obj_align(pSpread[i], LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_t* cr = plain(k);
    lv_obj_set_size(cr, 236, PK_CELL_H + 34);
    lv_obj_set_flex_flow(cr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cr, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    for (int c = 0; c < MAX_CELLS; c++) {
      lv_obj_t* col = pCell[i][c] = plain(cr);
      lv_obj_set_size(col, 56, PK_CELL_H + 34);  // narrowed for many cells in the update
      lv_obj_t* tr = plain(col);
      lv_obj_set_size(tr, 18, PK_CELL_H);
      lv_obj_align(tr, LV_ALIGN_TOP_MID, 0, 0);
      lv_obj_set_style_radius(tr, 5, 0);
      lv_obj_set_style_clip_corner(tr, true, 0);
      lv_obj_set_style_bg_color(tr, C_FAINT, 0);
      lv_obj_set_style_bg_opa(tr, LV_OPA_COVER, 0);
      pCellFill[i][c] = plain(tr);
      lv_obj_set_size(pCellFill[i][c], LV_PCT(100), 0);
      lv_obj_align(pCellFill[i][c], LV_ALIGN_BOTTOM_MID, 0, 0);
      lv_obj_set_style_bg_color(pCellFill[i][c], C_BATT, 0);
      lv_obj_set_style_bg_opa(pCellFill[i][c], LV_OPA_COVER, 0);
      pCellV[i][c] = label(col, &lv_font_montserrat_14, C_INK, DASH);
      lv_obj_align(pCellV[i][c], LV_ALIGN_TOP_MID, 0, PK_CELL_H + 1);
      pCellTag[i][c] = label(col, &lv_font_montserrat_12, C_MUTED, "");
      lv_obj_align(pCellTag[i][c], LV_ALIGN_TOP_MID, 0, PK_CELL_H + 18);
    }
    // temperatures, cycles, health
    pTemps[i] = label(k, &lv_font_montserrat_14, C_MUTED, "");
    lv_label_set_recolor(pTemps[i], true);
    pLife[i] = label(k, &lv_font_montserrat_14, C_MUTED, "");
    lv_label_set_recolor(pLife[i], true);
    // what the BMS says: its worst warning, or all clear
    pStatus[i] = label(k, &lv_font_montserrat_16, C_GOOD, "");
    lv_obj_set_width(pStatus[i], 236);
    lv_obj_set_style_text_align(pStatus[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(pStatus[i], LV_LABEL_LONG_DOT);
    lv_obj_set_style_pad_top(pStatus[i], 4, 0);
  }
  openPack(-1);
}

/** Size and place the overview's batteries for n packs (0 = the empty message). */
static void layoutPacks(int n) {
  if (n == pLayout) return;
  pLayout = n;
  struct L { int cx[MAX_PACKS]; int colW, bw, bh; const lv_font_t *socF, *nameF; };
  static const L LAYOUT[MAX_PACKS + 1] = {
      {{}, 0, 0, 0, nullptr, nullptr},
      {{C}, 160, 72, 96, &lv_font_montserrat_28, &lv_font_montserrat_16},
      {{C - 66, C + 66}, 128, 64, 92, &lv_font_montserrat_28, &lv_font_montserrat_16},
      {{C - 90, C, C + 90}, 88, 54, 86, &lv_font_montserrat_24, &lv_font_montserrat_14},
      {{C - 102, C - 34, C + 34, C + 102}, 64, 42, 80, &lv_font_montserrat_20, &lv_font_montserrat_14},  // clear of Home
  };
  const L& lay = LAYOUT[n];
  for (int i = 0; i < MAX_PACKS; i++) {
    show(pCol[i], i < n);
    if (i >= n) continue;
    lv_obj_set_size(pCol[i], lay.colW, LV_SIZE_CONTENT);
    lv_obj_set_pos(pCol[i], lay.cx[i] - lay.colW / 2, 52);
    lv_obj_set_style_text_font(pName[i], lay.nameF, 0);
    lv_obj_set_width(pName[i], lay.colW);
    (lv_obj_set_height)(pName[i], lay.nameF->line_height + px(6));  // one line (and its gap): dots when too long
    lv_obj_set_size(pCap[i], lay.bw * 2 / 5, 7);
    lv_obj_set_size(pBody[i], lay.bw, lay.bh);
    lv_obj_set_style_text_font(pSoc[i], lay.socF, 0);
    lv_obj_set_style_text_font(pV[i], n <= 2 ? &lv_font_montserrat_16 : &lv_font_montserrat_14, 0);
  }
  show(pEmpty, n == 0);
  show(pEmptySub, n == 0);
  show(pHint, n > 0);
  lv_label_set_text(pHint, n == 1 ? "Tap the battery for its cells" : "Tap a battery for its cells");
  if (pOpen >= n) openPack(-1);
}

static bool sHasChargers = false;  // a charger with its own page (not only PV inverters)
/** The Solar page's button: the chargers side by side (like Batteries), or straight to the 14 days without any. */
static void openSolarMore() { sHasChargers ? openChargers(true) : openSolarDays(true); }

static void roundSolar(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_16, C_MUTED, 50, "Solar now");
  sNow = bigValue(t, &eh_num_76, C_SOLAR, "W", 70, &sNowUnit);
  sToday = listRow(t, "Today", C_SOLAR, 152);
  sYday = listRow(t, "Yesterday", C_INK, 184);
  sInfo = centred(t, &lv_font_montserrat_14, C_MUTED, 220);
  lv_obj_set_width(sInfo, 250);
  lv_label_set_long_mode(sInfo, LV_LABEL_LONG_DOT);
  // a big button for the 14 days and each charger (owner, 2026-12-17: "pressing the txt is very hard"); the whole
  // page still takes the tap too
  lv_obj_t* b = sHintBtn = lv_btn_create(t);
  lv_obj_set_size(b, 220, 36);
  lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 242);
  lv_obj_set_style_radius(b, 18, 0);
  lv_obj_set_style_bg_color(b, C_TILE, 0);
  lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_pad_all(b, 0, 0);
  lv_obj_set_ext_click_area(b, 6);
  sHint = label(b, &lv_font_montserrat_16, C_ACCENT, "Last 14 days");
  lv_obj_center(sHint);
  lv_obj_add_event_cb(b, [](lv_event_t*) { openSolarMore(); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(t, [](lv_event_t*) { if (!lv_obj_has_flag(sHintBtn, LV_OBJ_FLAG_HIDDEN)) openSolarMore(); },
                      LV_EVENT_CLICKED, nullptr);
}

static void openSolarDays(bool on) {
  sDaysOpen = on;
  if (sDays) show(sDays, on);
}

// ---- the chargers side by side, like the Batteries page (owner, 2026-12-18: "something similar to the battery page,
// larger mppt button like battery 1 & 2"): a box with the panel symbol, its power, state and today; tap one for its page.
static lv_obj_t *sChg, *sChgCol[MAX_MPPT], *sChgName[MAX_MPPT], *sChgBox[MAX_MPPT], *sChgIcon[MAX_MPPT],
    *sChgW[MAX_MPPT], *sChgState[MAX_MPPT], *sChgToday[MAX_MPPT], *sChgHint, *sChgDays;
static bool sChgOpen = false;

static void openChargers(bool on) {
  sChgOpen = on;
  if (sChg) show(sChg, on);
}

static lv_obj_t* overlayBack(lv_obj_t* parent, lv_event_cb_t cb) {
  lv_obj_t* back = lv_btn_create(parent);
  lv_obj_set_size(back, 110, 34);
  lv_obj_align(back, LV_ALIGN_TOP_MID, 0, 10);
  lv_obj_set_style_radius(back, 17, 0);
  lv_obj_set_style_bg_color(back, C_TILE, 0);
  lv_obj_set_style_bg_color(back, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(back, 0, 0);
  lv_obj_set_style_pad_all(back, 0, 0);
  lv_obj_set_ext_click_area(back, 8);
  lv_obj_center(label(back, &lv_font_montserrat_16, C_INK, LV_SYMBOL_LEFT "  Back"));
  lv_obj_add_event_cb(back, cb, LV_EVENT_CLICKED, nullptr);
  return back;
}

static void buildChargers(lv_obj_t* scr) {
  sChg = plain(scr);
  lv_obj_set_size(sChg, S, S);
  lv_obj_set_style_radius(sChg, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(sChg, C_BG, 0);
  lv_obj_set_style_bg_opa(sChg, LV_OPA_COVER, 0);
  lv_obj_add_flag(sChg, LV_OBJ_FLAG_CLICKABLE);  // taps and swipes stop here
  overlayBack(sChg, [](lv_event_t*) { openChargers(false); });
  for (int i = 0; i < MAX_MPPT; i++) {
    lv_obj_t* c = sChgCol[i] = plain(sChg);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(c, 6);
    lv_obj_set_style_radius(c, 12, 0);
    lv_obj_set_style_bg_color(c, C_TILE, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(c, [](lv_event_t* e) { openCharger((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED,
                        (void*)(intptr_t)i);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_ver(c, 4, 0);
    lv_obj_set_style_pad_row(c, 3, 0);
    sChgName[i] = label(c, &lv_font_montserrat_16, C_MUTED, "");
    lv_label_set_long_mode(sChgName[i], LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(sChgName[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t* b = sChgBox[i] = plain(c);  // an outline box with the panel symbol (owner, 2026-12-18: no fill)
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, C_FAINT, 0);
    sChgIcon[i] = label(b, &eh_icons_44, C_SOLAR, ICON_PANEL);
    lv_obj_center(sChgIcon[i]);
    sChgW[i] = label(c, &lv_font_montserrat_24, C_SOLAR, "");
    sChgState[i] = label(c, &lv_font_montserrat_14, C_INK, "");
    lv_label_set_long_mode(sChgState[i], LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(sChgState[i], LV_TEXT_ALIGN_CENTER, 0);
    sChgToday[i] = label(c, &lv_font_montserrat_14, C_MUTED, "");
    lv_label_set_long_mode(sChgToday[i], LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(sChgToday[i], LV_TEXT_ALIGN_CENTER, 0);
  }
  sChgHint = centred(sChg, &lv_font_montserrat_14, C_MUTED, 252, "Tap a charger for its details");
  lv_obj_t* d = sChgDays = lv_btn_create(sChg);
  lv_obj_set_size(d, 200, 36);
  lv_obj_align(d, LV_ALIGN_TOP_MID, 0, 276);
  lv_obj_set_style_radius(d, 18, 0);
  lv_obj_set_style_bg_color(d, C_TILE, 0);
  lv_obj_set_style_bg_color(d, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(d, 0, 0);
  lv_obj_set_style_pad_all(d, 0, 0);
  lv_obj_set_ext_click_area(d, 6);
  lv_obj_center(label(d, &lv_font_montserrat_16, C_ACCENT, "Last 14 days  " LV_SYMBOL_RIGHT));
  lv_obj_add_event_cb(d, [](lv_event_t*) { openSolarDays(true); }, LV_EVENT_CLICKED, nullptr);
  openChargers(false);
}

static void updateChargers(const Live& l, bool ok) {
  if (!sChgOpen) return;
  const int n = ok ? std::min(l.nMppt, MAX_MPPT) : 0;
  struct L {
    int cx[MAX_MPPT], colW, bw, bh;
    const lv_font_t *wF, *nameF;
  };
  constexpr int C = S / 2;
  static const L LAYOUT[MAX_MPPT + 1] = {
      {{}, 0, 0, 0, nullptr, nullptr},
      {{C}, 180, 150, 96, &lv_font_montserrat_28, &lv_font_montserrat_16},
      {{C - 66, C + 66}, 128, 108, 90, &lv_font_montserrat_28, &lv_font_montserrat_16},
      {{C - 90, C, C + 90}, 88, 80, 80, &lv_font_montserrat_24, &lv_font_montserrat_14},
      {{C - 102, C - 34, C + 34, C + 102}, 64, 58, 70, &lv_font_montserrat_20, &lv_font_montserrat_14},  // clear of Home
  };
  const L& lay = LAYOUT[n];
  for (int i = 0; i < MAX_MPPT; i++) {
    show(sChgCol[i], i < n);
    if (i >= n) continue;
    const SolarCharger& c = l.mppt[i];
    lv_obj_set_size(sChgCol[i], lay.colW, LV_SIZE_CONTENT);
    lv_obj_set_pos(sChgCol[i], lay.cx[i] - lay.colW / 2, 52);
    lv_obj_set_style_text_font(sChgName[i], lay.nameF, 0);
    lv_obj_set_width(sChgName[i], lay.colW);
    (lv_obj_set_height)(sChgName[i], lay.nameF->line_height);  // one line, dots when too long
    lv_label_set_text(sChgName[i], c.name);
    lv_obj_set_size(sChgBox[i], lay.bw, lay.bh);
    // the symbol in the solar colour while it makes power, muted when it doesn't
    lv_obj_set_style_text_font(sChgIcon[i], n <= 2 ? &eh_icons_44 : &eh_icons_28, 0);
    lv_obj_set_style_text_color(sChgIcon[i], !std::isnan(c.kw) && c.kw * 1000 >= 1 ? C_SOLAR : C_MUTED, 0);
    lv_obj_set_style_text_font(sChgW[i], lay.wF, 0);
    if (std::isnan(c.kw)) lv_label_set_text(sChgW[i], DASH);
    else if (c.kw >= 1) lv_label_set_text_fmt(sChgW[i], "%.2f kW", c.kw);
    else lv_label_set_text_fmt(sChgW[i], "%.0f W", c.kw * 1000);
    const int err = c.error;
    lv_obj_set_width(sChgState[i], lay.colW);
    (lv_obj_set_height)(sChgState[i], lv_font_montserrat_14.line_height);  // one line: the charger's page has it in full
    lv_obj_set_style_text_color(sChgState[i], err > 0 ? C_BAD : C_INK, 0);
    lv_label_set_text(sChgState[i], err > 0 ? chargerError(err) : c.state >= 0 ? stateName(c.state) : c.pvInverter ? "PV inverter" : "");
    lv_obj_set_width(sChgToday[i], lay.colW);
    if (std::isnan(c.todayKWh)) lv_label_set_text(sChgToday[i], "");
    else lv_label_set_text_fmt(sChgToday[i], n >= 3 ? "%.1f kWh" : "Today %.2f kWh", c.todayKWh);
    c.pvInverter ? lv_obj_clear_flag(sChgCol[i], LV_OBJ_FLAG_CLICKABLE) : lv_obj_add_flag(sChgCol[i], LV_OBJ_FLAG_CLICKABLE);
  }
  lv_label_set_text(sChgHint, n == 1 ? "Tap the charger for its details" : "Tap a charger for its details");
}

/** Each charger's colour in the chart: shades of the solar colour (the same as on the 7"). */
static lv_color_t chargerColor(int i) {
  switch (i) {
    case 0: return C_SOLAR;
    case 1: return lv_color_mix(C_SOLAR, C_BG, 150);
    case 2: return lv_color_mix(lv_color_white(), C_SOLAR, 120);
    default: return lv_color_mix(C_SOLAR, C_BG, 90);
  }
}

static lv_obj_t *sKeyDot[MAX_MPPT], *sKeyMore[MAX_MPPT];
static constexpr int SD_X = 61, SD_PITCH = 17, SD_BAR = 12, SD_TOP = 102, SD_BOTTOM = 210;  // the chart, clear of Home

static void buildSolarDays(lv_obj_t* scr) {
  sDays = plain(scr);
  lv_obj_set_size(sDays, S, S);
  lv_obj_set_style_radius(sDays, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(sDays, C_BG, 0);
  lv_obj_set_style_bg_opa(sDays, LV_OPA_COVER, 0);
  lv_obj_add_flag(sDays, LV_OBJ_FLAG_CLICKABLE);  // taps and swipes stop here
  lv_obj_t* back = lv_btn_create(sDays);
  lv_obj_set_size(back, 110, 34);
  lv_obj_align(back, LV_ALIGN_TOP_MID, 0, 10);
  lv_obj_set_style_radius(back, 17, 0);
  lv_obj_set_style_bg_color(back, C_TILE, 0);
  lv_obj_set_style_bg_color(back, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(back, 0, 0);
  lv_obj_set_style_pad_all(back, 0, 0);
  lv_obj_set_ext_click_area(back, 8);
  lv_obj_center(label(back, &lv_font_montserrat_16, C_INK, LV_SYMBOL_LEFT "  Back"));
  lv_obj_add_event_cb(back, [](lv_event_t*) { openSolarDays(false); }, LV_EVENT_CLICKED, nullptr);
  centred(sDays, &lv_font_montserrat_18, C_INK, 52, "Solar - last 14 days");
  sDaysTotal = centred(sDays, &lv_font_montserrat_14, C_MUTED, 76);
  sDaysNone = centred(sDays, &lv_font_montserrat_16, C_MUTED, 140, "The solar chargers haven't sent their history yet.");
  // a faint base line under the bars
  lv_obj_t* base = plain(sDays);
  lv_obj_set_size(base, SOLAR_DAYS * SD_PITCH, 1);
  lv_obj_set_pos(base, SD_X, SD_BOTTOM);
  lv_obj_set_style_bg_opa(base, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(base, C_FAINT, 0);
  for (int d = 0; d < SOLAR_DAYS; d++) {
    for (int i = 0; i < MAX_MPPT; i++) {
      lv_obj_t* g = sDaysSeg[d][i] = plain(sDays);
      lv_obj_set_style_radius(g, 2, 0);
      lv_obj_set_style_bg_opa(g, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(g, chargerColor(i), 0);
    }
    sDaysName[d] = label(sDays, &lv_font_montserrat_12, C_MUTED, "");
    lv_obj_set_width(sDaysName[d], SD_PITCH);
    lv_obj_set_style_text_align(sDaysName[d], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(sDaysName[d], SD_X + (SOLAR_DAYS - 1 - d) * SD_PITCH, SD_BOTTOM + 4);
  }
  // a key: each charger's colour, name and its 14 days, as big buttons that open the charger's own page (owner,
  // 2026-12-17: "make larger button ... pressing the txt is very hard"). Placed by updateSolarDays(): one or two
  // chargers get a full-width row each, three or four a 2 x 2 grid.
  for (int i = 0; i < MAX_MPPT; i++) {
    lv_obj_t* r = sKeyRow[i] = lv_btn_create(sDays);
    lv_obj_set_style_radius(r, 18, 0);
    lv_obj_set_style_bg_color(r, C_TILE, 0);
    lv_obj_set_style_bg_color(r, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_set_ext_click_area(r, 3);
    lv_obj_add_event_cb(r, [](lv_event_t* e) { openCharger((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED,
                        (void*)(intptr_t)i);
    lv_obj_t* k = sKeyDot[i] = plain(r);
    lv_obj_set_size(k, 10, 10);
    lv_obj_set_style_radius(k, 2, 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(k, chargerColor(i), 0);
    sKeyName[i] = label(r, &lv_font_montserrat_14, C_INK, "");
    (lv_obj_set_height)(sKeyName[i], lv_font_montserrat_14.line_height);  // one line, dots when too long
    lv_label_set_long_mode(sKeyName[i], LV_LABEL_LONG_DOT);
    sKeyKwh[i] = label(r, &lv_font_montserrat_14, C_MUTED, "");
    sKeyMore[i] = label(r, &lv_font_montserrat_14, C_MUTED, LV_SYMBOL_RIGHT);
    lv_obj_align(sKeyMore[i], LV_ALIGN_RIGHT_MID, -12, 0);
  }
  openSolarDays(false);
}

static void updateSolarDays(const Live& l, bool ok) {
  const int n = ok ? l.nMppt : 0;
  float day[SOLAR_DAYS], peak = 0, total = 0;
  int known = 0;
  for (int d = 0; d < SOLAR_DAYS; d++) {
    day[d] = NAN;
    for (int i = 0; i < n; i++)
      if (!std::isnan(l.mppt[i].days[d])) day[d] = (std::isnan(day[d]) ? 0 : day[d]) + l.mppt[i].days[d];
    if (!std::isnan(day[d])) peak = fmaxf(peak, day[d]), total += day[d], known++;
  }
  const bool have = known >= 2;
  int chargers = 0;  // solar chargers with their own page (not PV inverters)
  for (int i = 0; i < n; i++) chargers += !l.mppt[i].pvInverter;
  sHasChargers = chargers > 0;
  show(sHintBtn, have || chargers > 0);
  lv_label_set_text(sHint, chargers > 1 ? "Chargers  " LV_SYMBOL_RIGHT
                           : chargers   ? "The charger  " LV_SYMBOL_RIGHT
                                        : "Last 14 days  " LV_SYMBOL_RIGHT);
  if (sChgDays) show(sChgDays, have);
  if (!sDaysOpen) return;
  show(sDaysNone, !have);
  show(sDaysTotal, have);
  if (have) lv_label_set_text_fmt(sDaysTotal, "#%s %.1f kWh# - about %.1f kWh a day", hx(C_SOLAR), total, total / known);
  peak = fmaxf(peak, 0.1f);
  const int barH = SD_BOTTOM - SD_TOP;
  for (int d = 0; d < SOLAR_DAYS; d++) {
    const int x = SD_X + (SOLAR_DAYS - 1 - d) * SD_PITCH;  // today on the right
    int y = SD_BOTTOM;
    for (int i = 0; i < MAX_MPPT; i++) {
      const float k = have && i < n ? l.mppt[i].days[d] : NAN;
      const int h = std::isnan(k) ? 0 : (int)lroundf(k / peak * barH);
      show(sDaysSeg[d][i], h >= 2);
      if (h < 2) continue;
      y -= h;
      lv_obj_set_pos(sDaysSeg[d][i], x + (SD_PITCH - SD_BAR) / 2, y);
      lv_obj_set_size(sDaysSeg[d][i], SD_BAR, h - 1);
    }
    // the weekday's first letter, today's in full colour
    const time_t now = time(nullptr) - (time_t)d * 86400;
    struct tm t;
    localtime_r(&now, &t);
    static const char* const WD[] = {"S", "M", "T", "W", "T", "F", "S"};
    lv_label_set_text(sDaysName[d], have ? WD[t.tm_wday] : "");
    lv_obj_set_style_text_color(sDaysName[d], d == 0 ? C_INK : C_MUTED, 0);
  }
  const bool grid = n > 2;  // 3 or 4 chargers: 2 x 2 buttons, the kWh under the name
  for (int i = 0; i < MAX_MPPT; i++) {
    show(sKeyRow[i], i < n);
    if (i >= n) continue;
    const SolarCharger& c = l.mppt[i];
    float sum = 0;
    for (float k : c.days) if (!std::isnan(k)) sum += k;
    lv_obj_t* r = sKeyRow[i];
    if (grid) {
      lv_obj_set_size(r, 116, 42);
      lv_obj_align(r, LV_ALIGN_TOP_MID, i % 2 ? 61 : -61, 232 + i / 2 * 46);
      lv_obj_align(sKeyDot[i], LV_ALIGN_TOP_LEFT, 12, 7);
      lv_obj_set_width(sKeyName[i], 66);
      lv_obj_align(sKeyName[i], LV_ALIGN_TOP_LEFT, 26, 4);
      lv_obj_set_style_text_font(sKeyKwh[i], &lv_font_montserrat_12, 0);
      lv_obj_align(sKeyKwh[i], LV_ALIGN_BOTTOM_LEFT, 26, -4);
      lv_obj_align(sKeyMore[i], LV_ALIGN_RIGHT_MID, -10, 0);
    } else {
      lv_obj_set_size(r, 244, 40);
      lv_obj_align(r, LV_ALIGN_TOP_MID, 0, 232 + i * 46);
      lv_obj_align(sKeyDot[i], LV_ALIGN_LEFT_MID, 16, 0);
      lv_obj_set_width(sKeyName[i], 112);
      lv_obj_align(sKeyName[i], LV_ALIGN_LEFT_MID, 32, 0);
      lv_obj_set_style_text_font(sKeyKwh[i], &lv_font_montserrat_14, 0);
      lv_obj_align(sKeyKwh[i], LV_ALIGN_RIGHT_MID, -32, 0);
      lv_obj_align(sKeyMore[i], LV_ALIGN_RIGHT_MID, -12, 0);
    }
    lv_label_set_text(sKeyName[i], c.name);
    if (have) lv_label_set_text_fmt(sKeyKwh[i], "%.1f kWh", sum);
    else lv_label_set_text(sKeyKwh[i], "");
    show(sKeyMore[i], !c.pvInverter);
    c.pvInverter ? lv_obj_clear_flag(r, LV_OBJ_FLAG_CLICKABLE) : lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
  }
}

// ---- a charger's own page (owner, 2026-12-17: "can you get any information off the mppt like temp etc?") ----
// Opened from the chargers listed under solar's 14 days; Back returns there.
static lv_obj_t *cPage, *cName, *cState, *cPow, *cPowUnit, *cPanels, *cBatt, *cToday, *cLastName, *cLast, *cStage[3], *cStageKey;
static int cOpen = -1;
#ifdef GC_SIM
static int simOpenCharger = -1;
#endif

static void openCharger(int i) {
  cOpen = i;
  if (cPage) show(cPage, i >= 0);
}

static lv_color_t stageColor(int k) { return k == 0 ? C_SOLAR : k == 1 ? C_ACCENT : C_GOOD; }

/** A smaller "name ..... value" row (16 px), for the charger's page. */
static lv_obj_t* smallRow(lv_obj_t* parent, const char* name, int y, lv_obj_t** nameOut = nullptr) {
  lv_obj_t* r = plain(parent);
  lv_obj_set_size(r, 240, 26);
  lv_obj_align(r, LV_ALIGN_TOP_MID, 0, y);
  lv_obj_t* k = label(r, &lv_font_montserrat_16, C_MUTED, name);
  lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);
  if (nameOut) *nameOut = k;
  lv_obj_t* v = label(r, &lv_font_montserrat_16, C_INK, DASH);
  lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
  return v;
}

static void buildCharger(lv_obj_t* scr) {
  cPage = plain(scr);
  lv_obj_set_size(cPage, S, S);
  lv_obj_set_style_radius(cPage, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(cPage, C_BG, 0);
  lv_obj_set_style_bg_opa(cPage, LV_OPA_COVER, 0);
  lv_obj_add_flag(cPage, LV_OBJ_FLAG_CLICKABLE);  // taps and swipes stop here
  lv_obj_t* back = lv_btn_create(cPage);
  lv_obj_set_size(back, 110, 34);
  lv_obj_align(back, LV_ALIGN_TOP_MID, 0, 10);
  lv_obj_set_style_radius(back, 17, 0);
  lv_obj_set_style_bg_color(back, C_TILE, 0);
  lv_obj_set_style_bg_color(back, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(back, 0, 0);
  lv_obj_set_style_pad_all(back, 0, 0);
  lv_obj_set_ext_click_area(back, 8);
  lv_obj_center(label(back, &lv_font_montserrat_16, C_INK, LV_SYMBOL_LEFT "  Back"));
  lv_obj_add_event_cb(back, [](lv_event_t*) { openCharger(-1); }, LV_EVENT_CLICKED, nullptr);
  cName = centred(cPage, &lv_font_montserrat_18, C_INK, 50);
  lv_obj_set_width(cName, 250);
  (lv_obj_set_height)(cName, lv_font_montserrat_18.line_height);
  lv_label_set_long_mode(cName, LV_LABEL_LONG_DOT);
  cState = centred(cPage, &lv_font_montserrat_14, C_MUTED, 72);
  lv_obj_set_width(cState, 250);
  (lv_obj_set_height)(cState, lv_font_montserrat_14.line_height);
  lv_label_set_long_mode(cState, LV_LABEL_LONG_DOT);
  cPow = bigValue(cPage, &eh_num_56, C_SOLAR, "W", 90, &cPowUnit);
  cPanels = smallRow(cPage, "Panels", 154);
  cBatt = smallRow(cPage, "Battery", 180);
  cToday = smallRow(cPage, "Today", 206);
  cLast = smallRow(cPage, "Since new", 232, &cLastName);
  // the charge stages today, as one bar
  lv_obj_t* bar = plain(cPage);
  lv_obj_set_size(bar, 200, 10);
  lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 266);
  lv_obj_set_style_radius(bar, 5, 0);
  lv_obj_set_style_clip_corner(bar, true, 0);
  lv_obj_set_style_bg_color(bar, C_FAINT, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  for (int k = 0; k < 3; k++) {
    cStage[k] = plain(bar);
    lv_obj_set_size(cStage[k], 0, LV_PCT(100));
    lv_obj_set_style_bg_color(cStage[k], stageColor(k), 0);
    lv_obj_set_style_bg_opa(cStage[k], LV_OPA_COVER, 0);
  }
  cStageKey = centred(cPage, &lv_font_montserrat_12, C_MUTED, 282);
  lv_obj_set_width(cStageKey, 230);
  openCharger(-1);
}

/** Minutes as "3h06" or "45m" (short: the round screen is narrow). */
static void fmtMinutes(char* b, size_t n, float m) {
  if (std::isnan(m)) snprintf(b, n, "-");
  else if (m < 60) snprintf(b, n, "%dm", (int)m);
  else snprintf(b, n, "%dh%02d", (int)m / 60, (int)m % 60);
}

static void updateCharger(const Live& l, const Settings& s, bool ok) {
  if (cOpen < 0) return;
  if (cOpen >= l.nMppt || l.mppt[cOpen].pvInverter) {
    if (ok) openCharger(-1);
    return;
  }
  const SolarCharger& c = l.mppt[cOpen];
  lv_label_set_text(cName, c.name);
  const char* err = chargerError(c.error);
  static const char* const MPP[] = {"off", "limited", "tracking"};
  if (err[0]) lv_label_set_text_fmt(cState, "#%s %s#", hx(C_BAD), err);
  else if (c.state >= 0 && c.mpp >= 0 && c.mpp <= 2)
    lv_label_set_text_fmt(cState, "#%s %s# - %s - #%s no problems#", hx(C_SOLAR), stateName(c.state), MPP[c.mpp], hx(C_GOOD));
  else lv_label_set_text_fmt(cState, "#%s %s#", hx(C_SOLAR), c.state >= 0 ? stateName(c.state) : "");
  char v[16], b[64];
  const char* u;
  fmtPower(v, sizeof v, &u, c.kw);
  lv_label_set_text(cPow, ok && !std::isnan(c.kw) ? v : BIG_DASH);
  lv_label_set_text(cPowUnit, u);
  // panels: volts and amps (or each input's volts on a charger with several)
  if (c.trackers > 1) {
    b[0] = 0;
    for (int k = 0; k < c.trackers && k < 3; k++) snprintf(b + strlen(b), sizeof b - strlen(b), "%s%.0f", k ? " / " : "", c.trkV[k]);
    strncat(b, " V", sizeof b - strlen(b) - 1);
    lv_label_set_text(cPanels, b);
  } else if (!std::isnan(c.pvV) && c.pvV > 5 && !std::isnan(c.kw)) {
    lv_label_set_text_fmt(cPanels, "%.1f V  %.1f A", c.pvV, c.kw * 1000 / c.pvV);
  } else if (!std::isnan(c.pvV)) {
    lv_label_set_text_fmt(cPanels, "%.1f V", c.pvV);
  } else {
    lv_label_set_text(cPanels, DASH);
  }
  // into the battery, with its temperature when the charger has a sensor
  b[0] = 0;
  if (!std::isnan(c.battV)) snprintf(b, sizeof b, "%.2f V", c.battV);
  if (!std::isnan(c.battA)) snprintf(b + strlen(b), sizeof b - strlen(b), "%s%.1f A", b[0] ? "  " : "", c.battA);
  if (!std::isnan(c.tempC)) {
    char t[16];
    fmtTemp(t, sizeof t, c.tempC, s.celsius);
    snprintf(b + strlen(b), sizeof b - strlen(b), "%s%s", b[0] ? "  " : "", t);
  }
  lv_label_set_text(cBatt, b[0] ? b : DASH);
  // today: yield and the best power
  b[0] = 0;
  if (!std::isnan(c.todayKWh)) snprintf(b, sizeof b, "%.2f kWh", c.todayKWh);
  if (!std::isnan(c.maxW)) snprintf(b + strlen(b), sizeof b - strlen(b), "%sbest %.0f W", b[0] ? "  " : "", c.maxW);
  lv_label_set_text(cToday, b[0] ? b : DASH);
  // the load output when it has one, else what it made since new
  if (c.load >= 0) {
    lv_label_set_text(cLastName, "Load output");
    if (c.load == 1 && !std::isnan(c.loadA)) lv_label_set_text_fmt(cLast, "On  %.1f A", c.loadA);
    else lv_label_set_text(cLast, c.load ? "On" : "Off");
    lv_obj_set_style_text_color(cLast, c.load == 1 ? C_GOOD : C_INK, 0);
  } else {
    lv_label_set_text(cLastName, "Since new");
    if (std::isnan(c.totalKWh)) lv_label_set_text(cLast, DASH);
    else lv_label_set_text_fmt(cLast, "%.0f kWh", c.totalKWh);
    lv_obj_set_style_text_color(cLast, C_INK, 0);
  }
  // stages
  const float m[3] = {c.minBulk, c.minAbs, c.minFloat};
  float sum = 0;
  for (float x : m) if (!std::isnan(x)) sum += x;
  static const char* const NAME[] = {"Bulk", "Abs", "Float"};
  b[0] = 0;
  for (int k = 0; k < 3; k++) {
    char t[20];
    fmtMinutes(t, sizeof t, m[k]);
    snprintf(b + strlen(b), sizeof b - strlen(b), "%s#%s %s# %s", k ? "  " : "", hx(stageColor(k)), NAME[k], t);
  }
  lv_label_set_text(cStageKey, sum > 0 ? b : "");
  const lv_coord_t full = lv_obj_get_content_width(lv_obj_get_parent(cStage[0]));  // real pixels
  for (int k = 0; k < 3; k++)
    (lv_obj_set_width)(cStage[k], sum > 0 && !std::isnan(m[k]) ? (lv_coord_t)lroundf(full * m[k] / sum) : 0);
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

/** "Temps | Tanks" at the top of the Sensors page, in place of the title (owner, 2026-12-17: "add button on sensor
 *  page to switch between water and temps"): a tap flips the page between the temperatures and the tanks. */
static lv_obj_t *eTemps, *eTanks, *eSwitch;
static bool tanksView = false;
static void showTanksView(bool tanks) {
  tanksView = tanks;
  if (!eSwitch) return;
  show(eTanks, tanks);
  show(eTemps, !tanks);
  lv_btnmatrix_set_btn_ctrl(eSwitch, tanks ? 1 : 0, LV_BTNMATRIX_CTRL_CHECKED);
}

static void tankTempSwitch(lv_obj_t* t) {
  static const char* MAP[] = {"Temps", "Tanks", ""};
  lv_obj_t* m = eSwitch = lv_btnmatrix_create(t);
  lv_btnmatrix_set_map(m, MAP);
  lv_btnmatrix_set_btn_ctrl_all(m, LV_BTNMATRIX_CTRL_CHECKABLE);
  lv_btnmatrix_set_one_checked(m, true);
  lv_btnmatrix_set_btn_ctrl(m, 0, LV_BTNMATRIX_CTRL_CHECKED);
  lv_obj_set_size(m, 176, 36);
  lv_obj_align(m, LV_ALIGN_TOP_MID, 0, 16);
  lv_obj_set_style_bg_color(m, C_TILE, 0);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(m, 0, 0);
  lv_obj_set_style_radius(m, 18, 0);
  lv_obj_set_style_pad_all(m, 3, 0);
  lv_obj_set_style_pad_gap(m, 3, 0);
  const lv_style_selector_t checked = (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_CHECKED;
  lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
  lv_obj_set_style_radius(m, 15, LV_PART_ITEMS);
  lv_obj_set_style_text_color(m, C_MUTED, LV_PART_ITEMS);
  lv_obj_set_style_text_font(m, &lv_font_montserrat_16, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, checked);
  lv_obj_set_style_bg_color(m, C_INK, checked);
  lv_obj_set_style_text_color(m, C_BG, checked);
  lv_obj_set_ext_click_area(m, 6);
  lv_obj_add_event_cb(
      m,
      [](lv_event_t* e) {
        const uint16_t i = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
        if (i != LV_BTNMATRIX_BTN_NONE) showTanksView(i == 1);
      },
      LV_EVENT_VALUE_CHANGED, nullptr);
}

static void roundTanks(lv_obj_t* t) {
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
  kNone = centred(t, &lv_font_montserrat_16, C_MUTED, 140, "No tank sensors\non the GX device");
}

// ---- Sensors: temperature (outer ring) and humidity (inner ring), like Venus OS's Environment ----
static void roundSensors(lv_obj_t* t) {
  for (int i = 0; i < MAX_TEMPS; i++) {
    lv_obj_t* b = eBox[i] = plain(t);
    for (lv_obj_t** a : {&eTArc[i], &eHArc[i]}) {
      *a = lv_arc_create(b);
      lv_obj_set_style_pad_all(*a, 0, 0);
      lv_arc_set_bg_angles(*a, 135, 45);
      lv_obj_remove_style(*a, nullptr, LV_PART_KNOB);
      lv_obj_clear_flag(*a, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_style_arc_color(*a, C_TILE, LV_PART_MAIN);
    }
    lv_arc_set_range(eTArc[i], -20, 50);
    lv_arc_set_range(eHArc[i], 0, 100);
    lv_obj_set_style_arc_color(eHArc[i], C_ACCENT, LV_PART_INDICATOR);
    lv_obj_t* col = plain(b);
    lv_obj_set_size(col, LV_PCT(62), LV_SIZE_CONTENT);
    lv_obj_center(col);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    eName[i] = label(col, &lv_font_montserrat_14, C_MUTED, "");
    lv_obj_set_width(eName[i], LV_PCT(100));
    lv_obj_set_style_text_align(eName[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(eName[i], LV_LABEL_LONG_DOT);
    eVal[i] = label(col, &lv_font_montserrat_22, C_INK, DASH);
    eHum[i] = label(col, &lv_font_montserrat_14, C_ACCENT, "");
    lv_obj_set_width(eHum[i], LV_PCT(100));
    lv_obj_set_style_text_align(eHum[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(eHum[i], LV_LABEL_LONG_DOT);
  }
  eNone = centred(t, &lv_font_montserrat_16, C_MUTED, 140, "No temperature sensors\non the GX device.\nBluetooth ones (Ruuvi...)\nshow here once the GX\nhas found them.");
  eLayout = -1;
}

/** Size and place the gauges for n sensors. */
static void layoutSensors(int n) {
  if (n == eLayout) return;
  eLayout = n;
  struct L { int d; int pos[MAX_TEMPS][2]; };
  static const L LAYOUT[MAX_TEMPS + 1] = {
      {0, {}},
      {196, {{C, 186}}},
      {138, {{108, 178}, {252, 178}}},
      {124, {{116, 128}, {244, 128}, {C, 244}}},
      {118, {{118, 122}, {242, 122}, {118, 244}, {242, 244}}},
  };
  const L& lay = LAYOUT[n];
  const int w1 = lay.d >= 180 ? 14 : 10, w2 = w1 - 3;
  const lv_font_t* nameF = lay.d >= 180 ? &lv_font_montserrat_18 : lay.d >= 130 ? &lv_font_montserrat_16 : &lv_font_montserrat_14;
  const lv_font_t* valF = lay.d >= 180 ? &lv_font_montserrat_40 : lay.d >= 130 ? &lv_font_montserrat_28 : &lv_font_montserrat_22;
  for (int i = 0; i < MAX_TEMPS; i++) {
    show(eBox[i], i < n);
    if (i >= n) continue;
    lv_obj_set_size(eBox[i], lay.d, lay.d);
    lv_obj_set_pos(eBox[i], lay.pos[i][0] - lay.d / 2, lay.pos[i][1] - lay.d / 2);
    lv_obj_set_size(eTArc[i], lay.d, lay.d);
    lv_obj_center(eTArc[i]);
    const int dh = lay.d - 2 * (w1 + 5);
    lv_obj_set_size(eHArc[i], dh, dh);
    lv_obj_center(eHArc[i]);
    lv_obj_set_style_arc_width(eTArc[i], w1, LV_PART_MAIN);
    lv_obj_set_style_arc_width(eTArc[i], w1, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(eHArc[i], w2, LV_PART_MAIN);
    lv_obj_set_style_arc_width(eHArc[i], w2, LV_PART_INDICATOR);
    lv_obj_set_style_text_font(eName[i], nameF, 0);
    lv_obj_set_height(eName[i], nameF->line_height);  // one line, dots when too long
    lv_obj_set_style_text_font(eVal[i], valF, 0);
    lv_obj_set_style_text_font(eHum[i], nameF, 0);
  }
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
  lv_obj_t* cw = pill(t, 190, 104, [](lv_event_t*) { openWifiPicker(); });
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

// ---- Controls: relays and switches on the GX, then shortcuts for this screen ---------------
static void brightnessStep(int d);

static void switchTap(lv_event_t* e) {
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  lv_obj_t* sw = lv_event_get_target(e);
  const bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
  if (victron::write(qPath[i], on ? 1 : 0)) {
    qWant[i] = on ? 1 : 0;
    qAt[i] = lv_tick_get() | 1;
    lv_label_set_text(qNote, "");
  } else {
    on ? lv_obj_clear_state(sw, LV_STATE_CHECKED) : lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_label_set_text(qNote, "Not connected to the GX device");
  }
}

static void holdEvent(lv_event_t* e) {
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) {
    lv_label_set_text(qNote, victron::write(qPath[i], 1) ? "" : "Not connected to the GX device");
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    victron::write(qPath[i], 0);
  }
}

static lv_obj_t* ctlPill(lv_obj_t* parent, lv_event_cb_t cb) {
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, 250, 46);
  lv_obj_set_style_bg_color(b, C_TILE, 0);
  lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 23, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_t* l = label(b, &lv_font_montserrat_18, C_INK, "");
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  return l;
}

static void roundControls(lv_obj_t* t) {
  centred(t, &lv_font_montserrat_20, C_INK, 22, "Controls");
  lv_obj_t* list = plain(t);
  lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_size(list, 262, 252);
  lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 54);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(list, 8, 0);
  lv_obj_set_style_pad_bottom(list, 40, 0);
  for (int i = 0; i < MAX_SWITCHES; i++) {
    lv_obj_t* r = qRow[i] = plain(list);
    lv_obj_set_size(r, 250, 54);
    lv_obj_set_style_radius(r, 16, 0);
    lv_obj_set_style_bg_color(r, C_TILE, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    qName[i] = label(r, &lv_font_montserrat_20, C_INK, "");
    lv_obj_set_width(qName[i], 150);
    lv_label_set_long_mode(qName[i], LV_LABEL_LONG_DOT);
    lv_obj_align(qName[i], LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_t* sw = qSw[i] = lv_switch_create(r);
    lv_obj_set_size(sw, 64, 34);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -12, 0);
    lv_obj_set_style_bg_color(sw, C_FAINT, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, C_GOOD, (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
    lv_obj_add_event_cb(sw, switchTap, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)i);
    lv_obj_t* h = qHold[i] = lv_btn_create(r);
    lv_obj_set_size(h, 76, 36);
    lv_obj_align(h, LV_ALIGN_RIGHT_MID, -10, 0);
    lv_obj_set_style_radius(h, 18, 0);
    lv_obj_set_style_shadow_width(h, 0, 0);
    lv_obj_set_style_bg_color(h, C_FAINT, 0);
    lv_obj_set_style_bg_color(h, C_GOOD, LV_STATE_PRESSED);
    lv_obj_t* hl = label(h, &lv_font_montserrat_16, C_INK, "Hold");
    lv_obj_center(hl);
    lv_obj_add_event_cb(h, holdEvent, LV_EVENT_ALL, (void*)(intptr_t)i);
    lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
  }
  qNone = label(list, &lv_font_montserrat_16, C_MUTED, "Nothing to switch yet.\nOn the GX, set a relay's\nfunction to Manual.");
  lv_obj_set_width(qNone, 240);
  lv_obj_set_style_text_align(qNone, LV_TEXT_ALIGN_CENTER, 0);
  qNote = label(list, &lv_font_montserrat_14, C_WARN, "");
  lv_obj_set_width(qNote, 240);
  lv_obj_set_style_text_align(qNote, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(qNote, LV_LABEL_LONG_WRAP);
  // shortcuts for this screen
  lv_obj_t* br = plain(list);
  lv_obj_set_size(br, 250, 46);
  auto step = [&](const char* sym, lv_align_t al, lv_event_cb_t cb) {
    lv_obj_t* b = lv_btn_create(br);
    lv_obj_set_size(b, 56, 46);
    lv_obj_align(b, al, 0, 0);
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 23, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = label(b, &lv_font_montserrat_22, C_INK, sym);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  };
  step(LV_SYMBOL_MINUS, LV_ALIGN_LEFT_MID, [](lv_event_t*) { brightnessStep(-1); });
  step(LV_SYMBOL_PLUS, LV_ALIGN_RIGHT_MID, [](lv_event_t*) { brightnessStep(+1); });
  qBright = label(br, &lv_font_montserrat_18, C_INK, "");
  lv_obj_align(qBright, LV_ALIGN_CENTER, 0, 0);
  qTheme = ctlPill(list, [](lv_event_t*) { net::setTheme((uint8_t)((net::settings().theme + 1) % 3)); });
  qPal = ctlPill(list, [](lv_event_t*) { net::setPalette((uint8_t)((net::settings().palette + 1) % PALETTES)); });
  qHome = HOME_BOXES ? ctlPill(list, [](lv_event_t*) { net::setHomeStyle((uint8_t)((net::settings().homeStyle + 1) % HOME_STYLES)); }) : nullptr;
  lv_label_set_text(ctlPill(list, [](lv_event_t*) { openWifiPicker(); }), LV_SYMBOL_WIFI "  Change Wi-Fi");
  lv_label_set_text(ctlPill(list, [](lv_event_t*) { goPage(P_SET); }), LV_SYMBOL_SETTINGS "  All settings");
}

static void updateControls(const Live& l, const Settings& s, bool ok) {
  if (!HAS_CONTROLS) return;
  const int n = ok ? l.nSwitches : 0;
  for (int i = 0; i < MAX_SWITCHES; i++) {
    show(qRow[i], i < n);
    if (i >= n) continue;
    const Switch& w = l.switches[i];
    if (strcmp(qPath[i], w.path)) {  // a different switch in this row now
      snprintf(qPath[i], sizeof qPath[i], "%s", w.path);
      qAt[i] = 0;
    }
    lv_label_set_text(qName[i], w.name);
    show(qSw[i], !w.momentary);
    show(qHold[i], w.momentary);
    if (qAt[i]) {
      if (w.state == qWant[i]) {
        qAt[i] = 0;  // done
      } else if (lv_tick_elaps(qAt[i]) > 6000) {
        qAt[i] = 0;
        lv_label_set_text(qNote, s.link == LINK_VRM ? "The GX didn't switch it. Through VRM the access token needs Full Control."
                                                    : "The GX didn't switch it. Is the relay's function set to Manual?");
      }
    }
    if (!qAt[i]) w.state == 1 ? lv_obj_add_state(qSw[i], LV_STATE_CHECKED) : lv_obj_clear_state(qSw[i], LV_STATE_CHECKED);
  }
  show(qNone, n == 0);
  show(qNote, lv_label_get_text(qNote)[0] != 0);
  lv_label_set_text_fmt(qBright, "Brightness %d%%", s.brightness);
  lv_label_set_text_fmt(qTheme, "Theme: %s", THEME_NAMES[s.theme % 3]);
  lv_label_set_text_fmt(qPal, "Colours: %s", PALETTE_NAMES[s.palette % PALETTES]);
  if (qHome) lv_label_set_text_fmt(qHome, "Home: %s", HOME_STYLE_NAMES[s.homeStyle % HOME_STYLES]);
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
  dDim = pill(t, 220, 174, [](lv_event_t*) {
    const uint8_t cur = net::settings().dimAfterMin;
    int i = 0;
    while (i < 5 && DIM_CHOICES[i] != cur) i++;
    net::setDimAfter(DIM_CHOICES[(i + 1) % 5]);
  });
  dSleep = pill(t, 220, 214, [](lv_event_t*) {
    const uint8_t cur = net::settings().sleepAfterMin;
    int i = 0;
    while (i < 6 && SLEEP_CHOICES[i] != cur) i++;
    net::setSleepAfter(SLEEP_CHOICES[(i + 1) % 6]);
  });
  // upside down, e.g. with the cable out the top (owner, 2026-12-18)
  dFlip = pill(t, 220, 254, [](lv_event_t*) { net::setFlip(!net::settings().flip); });
  dWifi = centred(t, &lv_font_montserrat_14, C_MUTED, 296);
  lv_obj_set_width(dWifi, 230);
  lv_label_set_long_mode(dWifi, LV_LABEL_LONG_DOT);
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
  else lv_label_set_text(dDim, "Never dims");
  if (s.sleepAfterMin) lv_label_set_text_fmt(dSleep, "Sleep after %u min", s.sleepAfterMin);
  else lv_label_set_text(dSleep, "Never sleeps");
  lv_label_set_text(dFlip, s.flip ? "Upside down: on" : "Upside down: off");
  // Wi-Fi and how long it's been on, on one line
  const int rssi = net::wifiRssi();
  const std::string why = net::wifiProblem(true);
  const uint32_t up = millis() / 60000;
  char on[24];
  if (up < 60) snprintf(on, sizeof on, "on %lu min", (unsigned long)up);
  else if (up < 48 * 60) snprintf(on, sizeof on, "on %lu h", (unsigned long)(up / 60));
  else snprintf(on, sizeof on, "on %lu days", (unsigned long)(up / 1440));
  if (!rssi) lv_label_set_text_fmt(dWifi, "Wi-Fi: %s", why.empty() ? "not connected" : why.c_str());
  else lv_label_set_text_fmt(dWifi, "Wi-Fi %s (%d dBm), %s", rssi > -60 ? "good" : rssi > -72 ? "fair" : "weak", rssi, on);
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
  // what's wrong, in the GX connection's own words; else why the last update didn't work
  const std::string otaProblem = ota::status().problem;
  if (!ok && online && !s.demo && gxSetUp(s)) {
    const std::string st = victron::status();
    lv_label_set_text(cProblem, l.error[0] ? l.error : st.c_str());
  } else {
    lv_label_set_text(cProblem, otaProblem.c_str());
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


// ---- Change Wi-Fi on the screen itself, no phone needed ------------------------------
// A list of nearby networks, then a big keyboard for the password. The screen tries the
// network before saving it, so a typo doesn't lose the Wi-Fi it had.
enum { WV_OFF, WV_LIST, WV_PASS, WV_NAME, WV_JOIN };
enum { ROW_AGAIN = -1, ROW_NAME = -2, ROW_PHONE = -3 };
static int wifiView = WV_OFF, keyPage = 0;
static std::string wifiPicked, wifiTyped;  // kept when the screen is rebuilt (colours change)
static bool listScanning = false, keyNote = false;
static std::vector<net::FoundWifi> listNets;
static uint32_t joinedAt = 0;
static lv_obj_t *pickBox, *pickList, *keyBox, *keyBack, *keyText, *keys;
static lv_obj_t *joinBox, *joinSpin, *joinMsg, *joinAgain, *joinOther;

// Keyboard: 4 pages of big keys, 7 to a row (alphabetical: a QWERTY row of 10 would need
// small keys on a round screen). The bottom row has hidden spacers at the ends, where the
// round edge cuts in. Every page has its keys in the same places:
enum { K_DEL = 26, K_MODE_A = 28, K_MODE_B = 29, K_SPACE = 30, K_JOIN = 31, K_COUNT = 33 };
static const char* KB_LOWER[] = {"a", "b", "c", "d", "e", "f", "g", "\n", "h", "i", "j", "k", "l", "m", "n", "\n",
                                 "o", "p", "q", "r", "s", "t", "u", "\n", "v", "w", "x", "y", "z", LV_SYMBOL_BACKSPACE, "\n",
                                 " ", "ABC", "123", " ", "Join", " ", ""};
static const char* KB_UPPER[] = {"A", "B", "C", "D", "E", "F", "G", "\n", "H", "I", "J", "K", "L", "M", "N", "\n",
                                 "O", "P", "Q", "R", "S", "T", "U", "\n", "V", "W", "X", "Y", "Z", LV_SYMBOL_BACKSPACE, "\n",
                                 " ", "abc", "123", " ", "Join", " ", ""};
static const char* KB_NUM[] = {"1", "2", "3", "4", "5", "6", "7", "\n", "8", "9", "0", "-", "_", ".", "@", "\n",
                               "!", "#", "$", "%", "&", "*", "+", "\n", "=", "?", "/", ":", ";", LV_SYMBOL_BACKSPACE, "\n",
                               " ", "abc", "#+=", " ", "Join", " ", ""};
static const char* KB_SYM[] = {"(", ")", "[", "]", "{", "}", "~", "\n", "<", ">", "\\", "|", "^", "`", ",", "\n",
                               "'", "\"", ".", "-", "_", "@", "#", "\n", "&", "*", "+", "=", "?", LV_SYMBOL_BACKSPACE, "\n",
                               " ", "abc", "123", " ", "Join", " ", ""};
static const char** KB_MAPS[4] = {KB_LOWER, KB_UPPER, KB_NUM, KB_SYM};
static const int MODE_A[4] = {1, 0, 0, 0}, MODE_B[4] = {2, 2, 3, 2};  // page each mode key goes to
static lv_btnmatrix_ctrl_t kbCtrl[K_COUNT];

static lv_obj_t* fullBox(lv_obj_t* scr) {
  lv_obj_t* b = plain(scr);
  lv_obj_set_size(b, S, S);
  lv_obj_set_style_bg_color(b, C_BG, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);  // keep touches off the page underneath
  lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
  return b;
}

static void setKeyPage(int p) {
  keyPage = p;
  lv_btnmatrix_set_map(keys, KB_MAPS[p]);
  lv_btnmatrix_set_ctrl_map(keys, kbCtrl);
}

/** What's typed so far, big; the end of it when it's too long to fit. */
static void showTyped() {
  const lv_font_t* f = &lv_font_montserrat_24;
  if (keyNote) {
    lv_obj_set_style_text_font(keyText, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(keyText, C_WARN, 0);
    lv_label_set_text(keyText, "At least 8 characters");
    return;
  }
  if (wifiTyped.empty()) {
    lv_obj_set_style_text_font(keyText, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(keyText, C_MUTED, 0);
    lv_label_set_text(keyText, wifiView == WV_NAME ? "Type the Wi-Fi name" : "Type the password");
    return;
  }
  lv_obj_set_style_text_font(keyText, f, 0);
  lv_obj_set_style_text_color(keyText, C_INK, 0);
  std::string tail = wifiTyped, shown;
  for (bool cut = false;; cut = true) {
    shown = cut ? "..." + tail : tail;
    lv_point_t sz;
    lv_txt_get_size(&sz, shown.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (sz.x <= ui::px(226) || tail.size() <= 1) break;  // sz is in real pixels
    tail.erase(0, 1);
  }
  lv_label_set_text(keyText, shown.c_str());
}

static void setWifiView(int v);

static void keyEvent(lv_event_t* e) {
  lv_obj_t* m = lv_event_get_target(e);
  const uint16_t id = lv_btnmatrix_get_selected_btn(m);
  if (id == LV_BTNMATRIX_BTN_NONE) return;
  keyNote = false;
  const size_t max = wifiView == WV_NAME ? 32 : 63;
  if (id == K_DEL) {
    if (!wifiTyped.empty()) wifiTyped.pop_back();
  } else if (id == K_MODE_A) {
    setKeyPage(MODE_A[keyPage]);
  } else if (id == K_MODE_B) {
    setKeyPage(MODE_B[keyPage]);
  } else if (id == K_SPACE) {
    if (wifiTyped.size() < max) wifiTyped += ' ';
  } else if (id == K_JOIN) {
    if (wifiView == WV_NAME) {
      if (wifiTyped.empty()) return;
      wifiPicked = wifiTyped;
      wifiTyped.clear();
      setWifiView(WV_PASS);  // no password: press Join with nothing typed
      return;
    }
    if (!wifiTyped.empty() && wifiTyped.size() < 8) {
      keyNote = true;
    } else {
      net::joinWifi(wifiPicked, wifiTyped);
      setWifiView(WV_JOIN);
      return;
    }
  } else {
    const char* k = lv_btnmatrix_get_btn_text(m, id);
    if (k && wifiTyped.size() < max) wifiTyped += k;
  }
  showTyped();
}

static void listRow(const char* text, int id, bool current) {
  lv_obj_t* b = lv_btn_create(pickList);
  lv_obj_set_size(b, lv_pct(100), 52);
  lv_obj_set_style_radius(b, 14, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_pad_hor(b, 14, 0);
  if (id >= 0) {
    lv_obj_set_style_bg_color(b, C_TILE, 0);
  } else {  // actions look different from networks
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(b, C_FAINT, 0);
    lv_obj_set_style_border_width(b, 2, 0);
  }
  lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_t* l = label(b, &lv_font_montserrat_22, id >= 0 ? C_INK : C_MUTED, text);
  lv_obj_set_width(l, current ? 196 : 226);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
  if (current) {
    lv_obj_t* tick = label(b, &lv_font_montserrat_22, C_GOOD, LV_SYMBOL_OK);
    lv_obj_align(tick, LV_ALIGN_RIGHT_MID, 0, 0);
  }
  lv_obj_add_event_cb(
      b,
      [](lv_event_t* e) {
        const int i = (int)(intptr_t)lv_event_get_user_data(e);
        if (i == ROW_AGAIN) {
          net::scanWifi();
          setWifiView(WV_LIST);
        } else if (i == ROW_NAME) {
          wifiPicked.clear();
          wifiTyped.clear();
          setWifiView(WV_NAME);
        } else if (i == ROW_PHONE) {
          setWifiView(WV_OFF);
          net::openSetupHotspot();
        } else if (i >= 0 && i < (int)listNets.size()) {
          wifiPicked = listNets[i].ssid;
          wifiTyped.clear();
          if (listNets[i].open) {
            net::joinWifi(wifiPicked, "");
            setWifiView(WV_JOIN);
          } else {
            setWifiView(WV_PASS);
          }
        }
      },
      LV_EVENT_CLICKED, (void*)(intptr_t)id);
}

static void fillList() {
  listScanning = net::wifiScanning();
  lv_obj_clean(pickList);
  lv_obj_scroll_to_y(pickList, 0, LV_ANIM_OFF);
  if (listScanning || (listNets = net::foundWifi()).empty()) {
    lv_obj_t* l = label(pickList, &lv_font_montserrat_22, C_MUTED, listScanning ? "Looking for Wi-Fi..." : "No Wi-Fi found");
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_ver(l, 14, 0);
    if (listScanning) return;
  }
  const std::string cur = net::ssidInUse();
  for (size_t i = 0; i < listNets.size(); i++) listRow(listNets[i].ssid.c_str(), (int)i, listNets[i].ssid == cur);
  listRow(LV_SYMBOL_REFRESH "  Look again", ROW_AGAIN, false);
  listRow(LV_SYMBOL_EDIT "  Type a name", ROW_NAME, false);
  listRow("Use a phone", ROW_PHONE, false);
}

static void updateJoin() {
  const net::Join j = net::joinState();
  const bool trying = j == net::Join::Trying || j == net::Join::Idle;
  show(joinSpin, trying);
  show(joinAgain, j == net::Join::Failed);
  show(lv_obj_get_parent(joinOther), !trying);
  if (trying) {
    lv_obj_set_style_text_color(joinMsg, C_INK, 0);
    lv_label_set_text_fmt(joinMsg, "Joining\n%s ...", wifiPicked.c_str());
  } else if (j == net::Join::Joined) {
    lv_obj_set_style_text_color(joinMsg, C_GOOD, 0);
    lv_label_set_text_fmt(joinMsg, "Connected to\n%s", wifiPicked.c_str());
    lv_label_set_text(joinOther, "Done");
    if (!joinedAt) joinedAt = lv_tick_get();
    if (lv_tick_elaps(joinedAt) > 5000) setWifiView(WV_OFF);  // closes by itself
  } else {
    lv_obj_set_style_text_color(joinMsg, C_WARN, 0);
    lv_label_set_text_fmt(joinMsg, "%s\n%s", net::joinProblem().c_str(), wifiPicked.c_str());
    lv_label_set_text(joinOther, "Choose another");
  }
}

static void setWifiView(int v) {
  wifiView = v;
  show(pickBox, v == WV_LIST);
  show(keyBox, v == WV_PASS || v == WV_NAME);
  show(joinBox, v == WV_JOIN);
  if (v == WV_LIST) fillList();
  if (v == WV_PASS || v == WV_NAME) {
    std::string back = LV_SYMBOL_LEFT "  ";
    back += v == WV_NAME ? "Wi-Fi name" : wifiPicked;
    lv_label_set_text(keyBack, back.c_str());
    showTyped();
  }
  if (v == WV_JOIN) {
    joinedAt = 0;
    updateJoin();
  }
  if (v == WV_OFF) wifiTyped.clear();
}

static void openWifiPicker() {
  net::scanWifi();
  wifiPicked.clear();
  wifiTyped.clear();
  keyNote = false;
  if (keyBox) setKeyPage(0);
  setWifiView(WV_LIST);
}

static void buildWifiPicker(lv_obj_t* scr) {
  // the list of networks
  pickBox = fullBox(scr);
  centred(pickBox, &lv_font_montserrat_24, C_INK, 22, "Choose Wi-Fi");
  pickList = plain(pickBox);
  lv_obj_add_flag(pickList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(pickList, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(pickList, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_size(pickList, 272, 216);
  lv_obj_align(pickList, LV_ALIGN_TOP_MID, 0, 60);
  lv_obj_set_flex_flow(pickList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(pickList, 8, 0);
  lv_label_set_text(bigPill(pickBox, 150, 284, [](lv_event_t*) { setWifiView(WV_OFF); }), "Cancel");

  // the keyboard, for the password (or the name of a hidden network)
  keyBox = fullBox(scr);
  keyBack = label(keyBox, &lv_font_montserrat_20, C_MUTED, "");
  lv_obj_set_width(keyBack, 200);
  lv_label_set_long_mode(keyBack, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(keyBack, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_ver(keyBack, 6, 0);
  lv_obj_align(keyBack, LV_ALIGN_TOP_MID, 0, 16);
  lv_obj_add_flag(keyBack, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(keyBack, [](lv_event_t*) { setWifiView(WV_LIST); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* field = plain(keyBox);
  lv_obj_set_size(field, 250, 42);
  lv_obj_align(field, LV_ALIGN_TOP_MID, 0, 54);
  lv_obj_set_style_radius(field, 10, 0);
  lv_obj_set_style_bg_color(field, C_TILE, 0);
  lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(field, C_ACCENT, 0);
  lv_obj_set_style_border_width(field, 2, 0);
  keyText = label(field, &lv_font_montserrat_24, C_INK, "");
  lv_obj_center(keyText);
  for (int i = 0; i < K_COUNT; i++) kbCtrl[i] = 1 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT;
  kbCtrl[K_DEL] = 2;  // acts on press and repeats while held
  kbCtrl[27] = kbCtrl[32] = 2 | LV_BTNMATRIX_CTRL_HIDDEN;
  kbCtrl[K_MODE_A] = kbCtrl[K_MODE_B] = 4 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT;
  kbCtrl[K_SPACE] = 3 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT;
  kbCtrl[K_JOIN] = 4 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT | LV_BTNMATRIX_CTRL_CHECKED;
  keys = lv_btnmatrix_create(keyBox);
  lv_obj_set_size(keys, 316, 212);
  lv_obj_align(keys, LV_ALIGN_TOP_MID, 0, 102);
  lv_obj_set_style_bg_opa(keys, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(keys, 0, 0);
  lv_obj_set_style_outline_width(keys, 0, 0);
  lv_obj_set_style_pad_all(keys, 0, 0);
  lv_obj_set_style_pad_row(keys, 5, 0);
  lv_obj_set_style_pad_column(keys, 5, 0);
  lv_obj_set_style_bg_color(keys, C_TILE, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(keys, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(keys, C_FAINT, (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(keys, C_ACCENT, (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(keys, C_INK, LV_PART_ITEMS);
  lv_obj_set_style_text_color(keys, lv_color_white(), (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_font(keys, &lv_font_montserrat_22, LV_PART_ITEMS);
  lv_obj_set_style_radius(keys, 8, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(keys, 0, LV_PART_ITEMS);
  lv_obj_set_style_border_width(keys, 0, LV_PART_ITEMS);
  lv_obj_set_style_outline_width(keys, 0, LV_PART_ITEMS);
  lv_obj_add_event_cb(keys, keyEvent, LV_EVENT_VALUE_CHANGED, nullptr);
  setKeyPage(keyPage);

  // joining, then joined or not
  joinBox = fullBox(scr);
  joinSpin = lv_spinner_create(joinBox, 1000, 60);
  lv_obj_set_size(joinSpin, 56, 56);
  lv_obj_align(joinSpin, LV_ALIGN_TOP_MID, 0, 60);
  lv_obj_set_style_arc_color(joinSpin, C_FAINT, LV_PART_MAIN);
  lv_obj_set_style_arc_color(joinSpin, C_ACCENT, LV_PART_INDICATOR);
  lv_obj_set_style_arc_width(joinSpin, 6, LV_PART_MAIN);
  lv_obj_set_style_arc_width(joinSpin, 6, LV_PART_INDICATOR);
  joinMsg = label(joinBox, &lv_font_montserrat_24, C_INK, "");
  lv_obj_set_width(joinMsg, 270);
  lv_obj_set_style_text_align(joinMsg, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(joinMsg, LV_LABEL_LONG_WRAP);
  lv_obj_align(joinMsg, LV_ALIGN_TOP_MID, 0, 132);
  lv_obj_t* again = bigPill(joinBox, 210, 222, [](lv_event_t*) { setWifiView(WV_PASS); });
  lv_label_set_text(again, "Try again");
  joinAgain = lv_obj_get_parent(again);
  joinOther = bigPill(joinBox, 210, 272, [](lv_event_t*) {
    if (net::joinState() == net::Join::Joined) setWifiView(WV_OFF);
    else {
      net::scanWifi();
      setWifiView(WV_LIST);
    }
  });
  setWifiView(wifiView);  // the same view again after a rebuild
}

#ifdef GC_SIM
void simWifiPicker(int view, int page, const char* picked, const char* typed) {
  wifiPicked = picked;
  wifiTyped = typed;
  setKeyPage(page);
  setWifiView(view);
}
#endif

// ---- build ---------------------------------------------------------------------
// Home: a small round button at the top of every page but Now, back to Now in one tap
// (owner, 2026-12-09: "i want a back to home button on every page").
static lv_obj_t* homeBtn = nullptr;
static void syncHome() {
#ifdef GC_40
  if (homeBtn) lv_obj_add_flag(homeBtn, LV_OBJ_FLAG_HIDDEN);  // the 4" has Home in its side shortcuts
#else
  if (homeBtn) page == P_NOW ? lv_obj_add_flag(homeBtn, LV_OBJ_FLAG_HIDDEN) : lv_obj_clear_flag(homeBtn, LV_OBJ_FLAG_HIDDEN);
#endif
}

static void onScroll(lv_event_t*) {
  page = lv_obj_get_index(lv_tileview_get_tile_act(tiles));
  syncHome();
}

#ifdef GC_40
// The 4" has no knob: shortcut buttons down each side (owner, 2026-12-16: "shortcut buttons on the larger
// screen ... Home / Battery / Solar / Sensors / Settings"); swiping turns the page. Real pixels throughout.
struct SideShortcut {
  const char* icon;
  const char* name;
  int page;
};
static const SideShortcut SIDE[] = {{ICON_HOME, "Home", P_NOW},       {ICON_BATT, "Battery", P_BATT},
                                    {ICON_SUN, "Solar", P_SOLAR},     {ICON_THERMO, "Sensors", P_SENS},
                                    {ICON_COG, "Settings", P_SET}};
static constexpr int N_SIDE = 5;
static lv_obj_t *sideBtn[N_SIDE], *sideIcon[N_SIDE], *sideName[N_SIDE], *sideUpd;

static void sideShortcuts(lv_obj_t* screen) {
  const int colW = (board::SCREEN_W - board::SCREEN_H) / 2;  // 80 each side
  const int bw = colW - 8, bh = 96, gap = 8;
  for (int i = 0; i < N_SIDE; i++) {
    const bool right = i >= 3;  // Home, Battery, Solar on the left; Sensors, Settings on the right
    const int k = right ? i - 3 : i, n = right ? 2 : 3;
    const int top = (board::SCREEN_H - (n * bh + (n - 1) * gap)) / 2;
    lv_obj_t* b = sideBtn[i] = lv_btn_create(screen);
    (lv_obj_set_size)(b, bw, bh);
    (lv_obj_set_pos)(b, right ? board::SCREEN_W - colW + 4 : 4, top + k * (bh + gap));
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    (lv_obj_set_style_radius)(b, 14, 0);
    (lv_obj_set_style_shadow_width)(b, 0, 0);
    (lv_obj_set_style_pad_all)(b, 0, 0);
    sideIcon[i] = lv_label_create(b);
    lv_label_set_text(sideIcon[i], SIDE[i].icon);
    (lv_obj_set_style_text_font)(sideIcon[i], &eh_icons_28, 0);
    (lv_obj_align)(sideIcon[i], LV_ALIGN_CENTER, 0, -12);
    sideName[i] = lv_label_create(b);
    lv_label_set_text(sideName[i], SIDE[i].name);
    (lv_obj_set_style_text_font)(sideName[i], &lv_font_montserrat_14, 0);
    (lv_obj_align)(sideName[i], LV_ALIGN_CENTER, 0, 20);
    lv_obj_add_event_cb(
        b, [](lv_event_t* e) { goPage((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED,
        (void*)(intptr_t)SIDE[i].page);
  }
  // red dot on Settings while a newer firmware version is available
  sideUpd = lv_obj_create(sideBtn[N_SIDE - 1]);
  lv_obj_remove_style_all(sideUpd);
  (lv_obj_set_size)(sideUpd, 12, 12);
  (lv_obj_set_style_radius)(sideUpd, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(sideUpd, lv_color_hex(0xff3b30), 0);
  lv_obj_set_style_bg_opa(sideUpd, LV_OPA_COVER, 0);
  (lv_obj_align)(sideUpd, LV_ALIGN_TOP_RIGHT, -6, 6);
  lv_obj_clear_flag(sideUpd, LV_OBJ_FLAG_CLICKABLE);
}

static void syncSide() {
  for (int i = 0; i < N_SIDE; i++) {
    const bool on = SIDE[i].page == P_SET ? page >= P_SET : page == SIDE[i].page;
    lv_obj_set_style_bg_color(sideBtn[i], on ? C_FAINT : C_TILE, 0);
    lv_obj_set_style_text_color(sideIcon[i], on ? C_ACCENT : C_MUTED, 0);
    lv_obj_set_style_text_color(sideName[i], on ? C_INK : C_MUTED, 0);
  }
  show(sideUpd, ota::showDot());
}
#endif

void create() {
  lv_obj_t* screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, C_BG, 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
#ifdef GC_40
  // the round pages go in a square in the middle; the shortcuts take the sides
  sideShortcuts(screen);
  lv_obj_t* scr = lv_obj_create(screen);
  lv_obj_remove_style_all(scr);
  lv_obj_set_size(scr, S, S);
  lv_obj_center(scr);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
#else
  lv_obj_t* scr = screen;
#endif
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
  lv_obj_t* t[PAGES] = {};
  for (int i = 0; i < TILES; i++) {
    const lv_dir_t dir = i == roundLo(i) ? (lv_dir_t)LV_DIR_RIGHT : i == roundHi(i) ? (lv_dir_t)LV_DIR_LEFT : (lv_dir_t)(LV_DIR_LEFT | LV_DIR_RIGHT);
    t[i] = lv_tileview_add_tile(tiles, i, 0, dir);
    lv_obj_set_scrollbar_mode(t[i], LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(t[i], LV_OBJ_FLAG_SCROLLABLE);
  }
  lv_obj_add_event_cb(tiles, onScroll, LV_EVENT_VALUE_CHANGED, nullptr);
  roundNow(t[P_NOW]);
  if (HAS_CONTROLS) roundControls(t[P_CTRL]);
  roundBattery(t[P_BATT]);
  roundPacks(t[P_PACKS]);
  roundSolar(t[P_SOLAR]);
  roundAc(t[P_AC]);
  eTemps = plain(t[P_SENS]);  // the Sensors page's two views, under its switch
  lv_obj_set_size(eTemps, S, S);
  eTanks = plain(t[P_SENS]);
  lv_obj_set_size(eTanks, S, S);
  roundSensors(eTemps);
  roundTanks(eTanks);
  tankTempSwitch(t[P_SENS]);
  showTanksView(false);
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
  buildPackDetail(scr);  // a pack's own page, over the pages
  buildChargers(scr);     // solar's chargers side by side, over the pages
  buildSolarDays(scr);    // solar's last 14 days, over those
  buildCharger(scr);      // a charger's own page, over those
  // Home, above the pages and a pack's page (the Wi-Fi overlays built next cover it)
  homeBtn = lv_btn_create(scr);
  lv_obj_set_size(homeBtn, 32, 32);
  lv_obj_align(homeBtn, LV_ALIGN_LEFT_MID, 20, 0);  // left edge, inside the edge ring, clear of the page content
  lv_obj_set_style_radius(homeBtn, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(homeBtn, C_TILE, 0);
  lv_obj_set_style_bg_color(homeBtn, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(homeBtn, 0, 0);
  lv_obj_set_style_pad_all(homeBtn, 0, 0);
  lv_obj_set_ext_click_area(homeBtn, 8);
  lv_obj_t* hl = label(homeBtn, &lv_font_montserrat_16, C_MUTED, LV_SYMBOL_HOME);
  lv_obj_center(hl);
  lv_obj_add_event_cb(homeBtn, [](lv_event_t*) { goPage(P_NOW); }, LV_EVENT_CLICKED, nullptr);
  syncHome();
  buildWifiBox(scr);
  buildWifiPicker(scr);
  update();
}

void rebuild() {
  const int keep = page;
  lv_obj_clean(lv_scr_act());
  create();
  showPage(keep);
}

void showPage(int p) {
  closeOverlays();
  page = (p % PAGES + PAGES) % PAGES;
  lv_obj_set_tile_id(tiles, page, 0, LV_ANIM_OFF);
  syncHome();
}

// One page per turn of the knob, at most one every KNOB_GAP_MS: a quick spin used to fly past
// several pages at once. Clicks that come in while a page is still sliding in are dropped.
static constexpr uint32_t KNOB_GAP_MS = 350;
static uint32_t lastKnobMs = 0;

void knob(int clicks) {
  if (wifiView == WV_LIST) {  // the knob scrolls the list of networks, one row a click
    if (clicks) lv_obj_scroll_by_bounded(pickList, 0, clicks > 0 ? -60 : 60, LV_ANIM_ON);
    return;
  }
  if (clicks == 0 || wifiView == WV_JOIN) return;
  if (lv_tick_elaps(lastKnobMs) < KNOB_GAP_MS) return;
  lastKnobMs = lv_tick_get();
  if (pOpen >= 0 || sDaysOpen || sChgOpen || cOpen >= 0) {  // a pack's page or a solar overlay is open: the turn takes you back
    closeOverlays();
    return;
  }
  const int step = clicks > 0 ? 1 : -1;
  if (wifiView == WV_PASS || wifiView == WV_NAME) {  // ...or flips the keyboard page
    setKeyPage(((keyPage + step) % 4 + 4) % 4);
    return;
  }
  const int lo = roundLo(page), n = roundHi(page) - lo + 1;
  page = lo + ((page - lo + step) % n + n) % n;  // round and round, within the pages or within Settings
  lv_obj_set_tile_id(tiles, page, 0, LV_ANIM_ON);
  syncHome();
}

void setRanges(int) {}  // the round screen has no range buttons

// ---- update --------------------------------------------------------------------

// ---- Now page, "Boxes" style: like the GX device's Overview (owner, 2026-12-17: "a new dashboard so we can switch the
// whole thing so home page looks more like a cerbogx with the boxes"). AC and the inverter/charger along the top; solar,
// the battery and AC loads across the middle; DC loads under the battery. Short lines with a dot running the way the
// power flows. Tap a box for its page.
struct RBox {
  lv_obj_t *box, *title, *value, *sub, *fill;
};
static lv_obj_t* nBoxes;
static RBox rAcIn, rInv, rSolar, rBatt, rAcLoad, rDc;
struct RFlow {
  int x0, y0, len;
  bool down;
  lv_obj_t* dot;
  int dir;
};
static RFlow qAcIn, qAcLoad, qInvBatt, qSolar, qDc;
static uint32_t boxesSeen = 0;

static void roundBox(lv_obj_t* parent, RBox& b, int x, int y, int w, int h, lv_color_t color, const char* name, int page,
                     const lv_font_t* valueFont) {
  lv_obj_t* o = b.box = plain(parent);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, 12, 0);
  lv_obj_set_style_bg_color(o, C_TILE, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_border_width(o, 2, 0);
  lv_obj_set_style_border_color(o, lv_color_mix(color, C_TILE, 110), 0);
  lv_obj_set_style_clip_corner(o, true, 0);
  lv_obj_set_style_pad_all(o, 0, 0);
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(o, [](lv_event_t* e) { goPage((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED,
                      (void*)(intptr_t)page);
  b.fill = nullptr;
  auto line = [&](const lv_font_t* f, lv_color_t c) {
    lv_obj_t* l = label(o, f, c, "");
    lv_obj_set_width(l, w - 10);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    (lv_obj_set_height)(l, lv_font_get_line_height(f));  // one line each, dots when too long
    lv_label_set_recolor(l, true);
    return l;
  };
  b.title = line(&lv_font_montserrat_12, C_MUTED);
  lv_label_set_text(b.title, name);
  b.value = line(valueFont, color);
  b.sub = line(&lv_font_montserrat_12, C_MUTED);
}

/** Stack a box's lines down its middle: title, value, sub (when it has text). */
static void stackBox(RBox& b) {
  lv_obj_t* ls[3] = {b.title, b.value, b.sub};
  int h = 0, n = 0;
  for (lv_obj_t* l : ls)
    if (lv_label_get_text(l)[0]) h += lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)), n++;
  // real pixels: read back from LVGL
  int y = (lv_obj_get_height(b.box) - h) / 2;
  for (lv_obj_t* l : ls) {
    if (!lv_label_get_text(l)[0]) continue;
    (lv_obj_align)(l, LV_ALIGN_TOP_MID, 0, y);
    y += lv_font_get_line_height(lv_obj_get_style_text_font(l, 0));
  }
}

static void roundFlow(lv_obj_t* parent, RFlow& f, int x0, int y0, int len, bool down) {
  f.x0 = x0, f.y0 = y0, f.len = len, f.down = down, f.dir = 0;
  lv_obj_t* line = plain(parent);
  if (down) lv_obj_set_pos(line, x0 - 1, y0), lv_obj_set_size(line, 3, len);
  else lv_obj_set_pos(line, x0, y0 - 1), lv_obj_set_size(line, len, 3);
  lv_obj_set_style_bg_color(line, C_FAINT, 0);
  lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
  f.dot = plain(parent);
  lv_obj_set_size(f.dot, 8, 8);
  lv_obj_set_style_radius(f.dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(f.dot, LV_OPA_COVER, 0);
  lv_obj_add_flag(f.dot, LV_OBJ_FLAG_HIDDEN);
}

static void setRFlow(RFlow& f, float kw, lv_color_t c) {
  f.dir = std::isnan(kw) || fabsf(kw) < IDLE_KW ? 0 : kw > 0 ? 1 : -1;
  lv_obj_set_style_bg_color(f.dot, c, 0);
  show(f.dot, f.dir != 0);
}

static void moveRDot(RFlow& f, uint32_t ms) {
  if (!f.dir) return;
  const int along = (int)((ms / 40) % (uint32_t)(f.len + 1));  // 25 px a second
  const int p = f.dir > 0 ? along : f.len - along;
  if (f.down) lv_obj_set_pos(f.dot, f.x0 - 4, f.y0 + p - 4);
  else lv_obj_set_pos(f.dot, f.x0 + p - 4, f.y0 - 4);
}

static void roundBoxes(lv_obj_t* t) {
  nBoxes = plain(t);
  lv_obj_set_size(nBoxes, S, S);
  lv_obj_clear_flag(nBoxes, LV_OBJ_FLAG_CLICKABLE);
  // rows: 58..116 (AC, inverter), 132..230 (solar, battery, AC loads), 246..292 (DC loads)
  roundFlow(nBoxes, qAcIn, 170, 87, 20, false);
  roundFlow(nBoxes, qAcLoad, 300, 116, 16, true);
  roundFlow(nBoxes, qInvBatt, 215, 116, 16, true);
  roundFlow(nBoxes, qSolar, 104, 181, 16, false);
  roundFlow(nBoxes, qDc, C, 230, 16, true);
  roundBox(nBoxes, rAcIn, 44, 58, 126, 58, C_ACIN, "AC", P_AC, &lv_font_montserrat_20);
  roundBox(nBoxes, rInv, 190, 58, 126, 58, C_INK, "Inverter", P_AC, &lv_font_montserrat_16);
  roundBox(nBoxes, rSolar, 14, 132, 90, 98, C_SOLAR, "Solar", P_SOLAR, &lv_font_montserrat_20);
  roundBox(nBoxes, rBatt, 120, 132, 120, 98, C_BATT, "Battery", P_BATT, &lv_font_montserrat_36);
  roundBox(nBoxes, rAcLoad, 256, 132, 90, 98, C_LOAD, "AC loads", P_AC, &lv_font_montserrat_20);
  roundBox(nBoxes, rDc, 120, 246, 120, 46, C_DC, "DC loads", P_TODAY, &lv_font_montserrat_16);
  rBatt.fill = plain(rBatt.box);
  lv_obj_clear_flag(rBatt.fill, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_opa(rBatt.fill, LV_OPA_COVER, 0);
  lv_obj_set_width(rBatt.fill, 120);
  lv_obj_move_to_index(rBatt.fill, 0);
  lv_timer_create(
      [](lv_timer_t*) {
        if (lv_tick_elaps(boxesSeen) > 3000) return;
        const uint32_t ms = lv_tick_get();
        for (RFlow* f : {&qAcIn, &qAcLoad, &qInvBatt, &qSolar, &qDc}) moveRDot(*f, ms);
      },
      40, nullptr);
  lv_obj_add_flag(nBoxes, LV_OBJ_FLAG_HIDDEN);
}

static void updateBoxes(const Live& l, const Settings& s, bool ok, bool low) {
  boxesSeen = lv_tick_get();
  char b[32];
  lv_label_set_text(rAcIn.title, acInName(l, s));
  const bool acOn = ok && (l.acConnected || fabsf(l.acIn) > IDLE_KW);
  lv_label_set_text(rAcIn.value, !ok ? DASH : acOn ? power(b, sizeof b, fabsf(l.acIn)) : "0 W");
  lv_obj_set_style_text_color(rAcIn.value, acOn ? C_ACIN : C_MUTED, 0);
  lv_label_set_text(rAcIn.sub, ok && !acOn ? "Not connected" : "");
  lv_label_set_text(rInv.title, l.invName[0] ? l.invName : "Inverter / charger");
  lv_label_set_text(rInv.value, !ok ? DASH : l.sysState >= 0 ? stateName(l.sysState) : l.invName[0] ? "On" : "None");
  lv_label_set_text(rSolar.value, ok ? power(b, sizeof b, l.solar) : DASH);
  if (ok && !std::isnan(l.solarToday)) lv_label_set_text_fmt(rSolar.sub, "%.1f kWh", l.solarToday);
  else lv_label_set_text(rSolar.sub, "");
  lv_label_set_text(rAcLoad.value, ok ? power(b, sizeof b, l.acLoad) : DASH);
  if (ok && !std::isnan(l.acOutV) && l.acOutV > 50) lv_label_set_text_fmt(rAcLoad.sub, "%.0f V", l.acOutV);
  else lv_label_set_text(rAcLoad.sub, "");
  lv_label_set_text(rDc.value, !ok ? DASH : std::isnan(l.dcLoad) ? "Not measured" : power(b, sizeof b, l.dcLoad));
  lv_label_set_text(rDc.sub, "");
  // the battery: its charge fills the box from the bottom
  const lv_color_t bc = low ? C_WARN : C_BATT;
  if (ok && !std::isnan(l.soc)) lv_label_set_text_fmt(rBatt.value, "%d%%", (int)lroundf(l.soc));
  else lv_label_set_text(rBatt.value, DASH);
  lv_obj_set_style_text_color(rBatt.value, bc, 0);
  lv_obj_set_style_bg_color(rBatt.fill, lv_color_mix(bc, C_TILE, 60), 0);
  const int fh = ok && !std::isnan(l.soc) ? (int)lroundf(98 * constrain(l.soc, 0.0f, 100.0f) / 100) : 0;
  lv_obj_set_height(rBatt.fill, fh);
  lv_obj_set_y(rBatt.fill, 98 - fh);
  fmtPowerUnit(b, sizeof b, fabsf(l.battery));
  if (!ok) lv_label_set_text(rBatt.sub, "");
  else if (l.battery > IDLE_KW) lv_label_set_text_fmt(rBatt.sub, LV_SYMBOL_CHARGE " %s", b);
  else if (l.battery < -IDLE_KW) lv_label_set_text_fmt(rBatt.sub, "-%s", b);
  else lv_label_set_text(rBatt.sub, "Idle");
  for (RBox* x : {&rAcIn, &rInv, &rSolar, &rBatt, &rAcLoad, &rDc}) stackBox(*x);
  // flows: AC in -> inverter -> AC loads; inverter <-> battery; solar -> battery -> DC loads
  setRFlow(qAcIn, acOn ? l.acIn : NAN, C_ACIN);
  setRFlow(qAcLoad, ok ? l.acLoad : NAN, C_LOAD);
  setRFlow(qInvBatt, ok ? (acOn ? l.acIn : 0) - (std::isnan(l.acLoad) ? 0 : l.acLoad) : NAN, C_BATT);
  setRFlow(qSolar, ok ? l.solar : NAN, C_SOLAR);
  setRFlow(qDc, ok ? l.dcLoad : NAN, C_DC);
  for (RFlow* f : {&qAcIn, &qAcLoad, &qInvBatt, &qSolar, &qDc}) moveRDot(*f, lv_tick_get());
}

static void updateNow(const Live& l, const Settings& s, bool ok, bool low) {
  char b[32];
  const bool needSetup = net::apMode() || (!s.demo && !gxSetUp(s));
  if (needSetup) {
    if (net::apMode())
      lv_label_set_text_fmt(nSetup, "Not on Wi-Fi.\nChoose it here, or join\n#%s " AP_NAME_STR "#\non a phone", hx(C_ACCENT));
    else
      lv_label_set_text_fmt(nSetup, "Open\n#%s %s#\non your phone to finish setting up", hx(C_ACCENT), net::address().c_str());
    lv_obj_clear_flag(nSetup, LV_OBJ_FLAG_HIDDEN);
    if (net::apMode()) lv_obj_clear_flag(nSetupBtn, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(nSetupBtn, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(nBody, LV_OBJ_FLAG_HIDDEN);
    if (nBoxes) lv_obj_add_flag(nBoxes, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_add_flag(nSetup, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(nSetupBtn, LV_OBJ_FLAG_HIDDEN);
  if (nBoxes) show(nBoxes, boxesHome(s));
  show(nBody, !boxesHome(s));
  if (boxesHome(s)) {
    if (page == P_NOW) updateBoxes(l, s, ok, low);
    return;
  }
  lv_label_set_text(nAcLbl, acInName(l, s));

  // gauges: battery and tanks on the left, solar / AC input / loads on the right
  lv_arc_set_value(gLeft[0], ok && !std::isnan(l.soc) ? (int)lroundf(constrain(l.soc, 0.0f, 100.0f)) : 0);
  lv_obj_set_style_arc_color(gLeft[0], low ? C_WARN : C_BATT, LV_PART_INDICATOR);
  for (int i = 1; i < G_N; i++) {
    const bool has = ok && i - 1 < l.nTanks;
    show(gLeft[i], has);
    if (!has) continue;
    const Tank& tk = l.tanks[i - 1];
    lv_arc_set_value(gLeft[i], std::isnan(tk.level) ? 0 : (int)lroundf(constrain(tk.level, 0.0f, 100.0f)));
    lv_obj_set_style_arc_color(gLeft[i], tankColor(tk), LV_PART_INDICATOR);
  }
  const float pw[G_N] = {l.solar, l.acConnected ? fabsf(l.acIn) : 0.0f, l.house};
  const lv_color_t pc[G_N] = {C_SOLAR, C_ACIN, C_LOAD};
  for (int i = 0; i < G_N; i++) {
    const float v = ok && !std::isnan(pw[i]) ? fmaxf(0, pw[i]) : 0;
    if (v > gPeak[i]) gPeak[i] = v;
    lv_arc_set_value(gRight[i], (int)lroundf(100 * v / gPeak[i]));
    lv_obj_set_style_arc_color(gRight[i], pc[i], LV_PART_INDICATOR);
  }

  if (!ok) {
    lv_label_set_text(nSoc, BIG_DASH);
    for (lv_obj_t* o : {nSolar, nAc, nLoad}) lv_label_set_text(o, DASH);
    for (lv_obj_t* o : {nBattLine, nTanksLbl}) lv_label_set_text(o, "");
    return;
  }
  if (!std::isnan(l.soc)) lv_label_set_text_fmt(nSoc, "%d", (int)lroundf(l.soc));
  else lv_label_set_text(nSoc, BIG_DASH);
  lv_obj_set_style_text_color(nSoc, low ? C_WARN : C_BATT, 0);
  char t[24];
  fmtPowerUnit(b, sizeof b, l.battery);
  if (l.battery > IDLE_KW && duration(t, sizeof t, timeToFullMin(l))) lv_label_set_text_fmt(nBattLine, LV_SYMBOL_CHARGE " %s - full in %s", b, t);
  else if (l.battery > IDLE_KW) lv_label_set_text_fmt(nBattLine, LV_SYMBOL_CHARGE " Charging %s", b);
  else if (l.battery < -IDLE_KW && duration(t, sizeof t, l.ttgMin)) lv_label_set_text_fmt(nBattLine, "Using %s - %s left", b, t);
  else if (l.battery < -IDLE_KW) lv_label_set_text_fmt(nBattLine, "Using %s", b);
  else lv_label_set_text(nBattLine, "Idle");
  lv_obj_set_style_text_color(nBattLine, low ? C_WARN : C_BATT, 0);
  lv_obj_set_style_text_font(nBattLine, strlen(lv_label_get_text(nBattLine)) > 22 ? &lv_font_montserrat_16 : &lv_font_montserrat_18, 0);

  lv_label_set_text(nSolar, power(b, sizeof b, l.solar));
  lv_label_set_text(nAc, l.acConnected ? power(b, sizeof b, fabsf(l.acIn)) : DASH);
  lv_obj_set_style_text_color(nAc, l.acConnected ? C_ACIN : C_MUTED, 0);
  lv_label_set_text(nLoad, power(b, sizeof b, l.house));

  // the gauges' tank levels in their colours (the first word of each name), or solar today
  std::string line;
  for (int i = 0; i < l.nTanks && i < G_N - 1; i++) {
    const Tank& tk = l.tanks[i];
    std::string nm = tk.name;
    if (nm.find(' ') != std::string::npos) nm.resize(nm.find(' '));
    char one[64];
    if (std::isnan(tk.level)) snprintf(one, sizeof one, "#%s %s# -", hx(tankColor(tk)), nm.c_str());
    else snprintf(one, sizeof one, "#%s %s# %.0f%%", hx(tankColor(tk)), nm.c_str(), tk.level);
    if (!line.empty()) line += "  ";
    line += one;
  }
  if (line.empty() && !std::isnan(l.solarToday)) {
    char one[48];
    snprintf(one, sizeof one, "Solar today %.1f kWh", l.solarToday);
    line = one;
  }
  lv_label_set_recolor(nTanksLbl, true);
  lv_label_set_text(nTanksLbl, line.c_str());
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
    if (duration(d, sizeof d, timeToFullMin(l))) snprintf(eta, sizeof eta, st ? "%s - full in %s" : "%sFull in about %s", st ? st : "", d);
    else if (st) snprintf(eta, sizeof eta, "%s", st);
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

static void updatePacksPage(const Live& l, const Settings& s, bool ok) {
  const int n = ok ? std::min(l.nPacks, MAX_PACKS) : 0;
  layoutPacks(n);
  if (n == 0) {
    lv_label_set_text(pEmpty, ok ? "No batteries with their\nown BMS yet." : "No reading from\nthe GX device right now.");
    show(pEmptySub, ok);
    show(pShare, false);
    return;
  }
  char b[32], b2[24];
  for (int i = 0; i < n; i++) {
    const Pack& p = l.packs[i];
    const bool haveSoc = !std::isnan(p.soc);
    const int soc = haveSoc ? (int)lroundf(constrain(p.soc, 0.0f, 100.0f)) : 0;
    const bool low = haveSoc && p.soc <= s.lowSoc;
    const lv_color_t socC = low ? C_WARN : C_BATT;
    const bool charging = p.a > 0.3f;
    // overview
    if (n <= 2) lv_label_set_text(pName[i], p.name[0] ? p.name : "Battery");
    else lv_label_set_text_fmt(pName[i], "%d", i + 1);
    lv_obj_set_height(pFill[i], soc <= 0 ? 0 : LV_PCT(LV_MAX(4, soc)));
    lv_obj_set_style_bg_color(pFill[i], socC, 0);
    lv_obj_set_style_border_color(pBody[i], p.alarmLevel >= 2 ? C_BAD : p.alarmLevel == 1 ? C_WARN : C_FAINT, 0);
    if (haveSoc) lv_label_set_text_fmt(pSoc[i], "%d%%", soc);
    else lv_label_set_text(pSoc[i], DASH);
    lv_obj_set_style_text_color(pSoc[i], socC, 0);
    if (std::isnan(p.v)) lv_label_set_text(pV[i], DASH);
    else lv_label_set_text_fmt(pV[i], "%.2f V", p.v);
    if (std::isnan(p.a)) lv_label_set_text(pA[i], "");
    else lv_label_set_text_fmt(pA[i], "%+.1f A", p.a);
    lv_obj_set_style_text_color(pA[i], charging ? C_GOOD : C_MUTED, 0);

    // the card
    if (n <= 2) lv_label_set_text(pCardName[i], p.name[0] ? p.name : "Battery");
    else lv_label_set_text_fmt(pCardName[i], "%d. %s", i + 1, p.name[0] ? p.name : "Battery");
    lv_label_set_text(pCardSoc[i], lv_label_get_text(pSoc[i]));
    lv_obj_set_style_text_color(pCardSoc[i], socC, 0);
    lv_obj_set_width(pCardFill[i], LV_PCT(soc));
    lv_obj_set_style_bg_color(pCardFill[i], socC, 0);
    {
      char w[16] = "";
      if (!std::isnan(p.v) && !std::isnan(p.a)) power(w, sizeof w, p.v * p.a / 1000);
      char v[16], am[16] = "";
      if (std::isnan(p.v)) snprintf(v, sizeof v, "%s", DASH);
      else snprintf(v, sizeof v, "%.2f V", p.v);
      if (!std::isnan(p.a)) snprintf(am, sizeof am, "%+.1f A", p.a);
      lv_label_set_text_fmt(pPower[i], "%s   #%s %s#   %s", v, hx(charging ? C_GOOD : C_INK), am, w);
    }
    // time to go while discharging, else what it's doing
    if (!(p.a < -0.3f && duration(b2, sizeof b2, p.ttgMin))) snprintf(b2, sizeof b2, "%s", charging ? "charging" : std::isnan(p.a) ? "" : "idle");
    if (!std::isnan(p.remainAh) && !std::isnan(p.fullAh))
      lv_label_set_text_fmt(pAh[i], "%.0f of %.0f Ah%s%s", p.remainAh, p.fullAh, b2[0] ? "  -  " : "", b2);
    else if (!std::isnan(p.remainAh)) lv_label_set_text_fmt(pAh[i], "%.0f Ah%s%s", p.remainAh, b2[0] ? "  -  " : "", b2);
    else lv_label_set_text(pAh[i], b2);
    // cells
    int lo, hi;
    const bool cells = packCells(p, lo, hi);
    const float spread = cells ? p.cellV[hi] - p.cellV[lo] : NAN;
    const int mv = cells ? (int)lroundf(spread * 1000) : 0;
    const bool even = !cells || mv < 5;  // no lowest / highest worth marking
    const lv_color_t spreadC = mv > 150 ? C_BAD : mv > 50 ? C_WARN : C_GOOD;
    const int nc = std::min(p.cells, MAX_CELLS);
    int balancing = 0;
    const float window = fmaxf(0.05f, cells ? spread : 0);  // bars: the highest cell full, 50 mV below it a quarter
    for (int c = 0; c < MAX_CELLS; c++) {
      show(pCell[i][c], c < nc);
      if (c >= nc) continue;
      lv_obj_set_width(pCell[i][c], std::min(56, 236 / std::max(nc, 1)));
      const float v = p.cellV[c];
      const bool bal = p.balancing & (1u << c);
      balancing += bal;
      if (std::isnan(v)) {
        lv_label_set_text(pCellV[i][c], DASH);
        lv_obj_set_height(pCellFill[i][c], 0);
      } else {
        lv_label_set_text_fmt(pCellV[i][c], "%ld", lroundf(v * 1000));
        const float f = cells ? 1 - (p.cellV[hi] - v) / window * 0.75f : 1;
        lv_obj_set_height(pCellFill[i][c], LV_PCT((int)lroundf(100 * constrain(f, 0.1f, 1.0f))));
      }
      lv_obj_set_style_bg_color(pCellFill[i][c], bal ? C_DC : C_BATT, 0);
      const char* tag = !even && c == lo ? "low" : !even && c == hi ? "high" : bal ? "bal" : "";
      if (tag[0]) lv_label_set_text(pCellTag[i][c], tag);
      else lv_label_set_text_fmt(pCellTag[i][c], "%d", c + 1);
      lv_obj_set_style_text_color(pCellTag[i][c], tag[0] == 'b' ? C_DC : tag[0] ? (mv > 50 ? spreadC : C_INK) : C_MUTED, 0);
    }
    if (cells) lv_label_set_text_fmt(pSpread[i], balancing ? LV_SYMBOL_SHUFFLE " spread %d mV" : "spread %d mV", mv);
    else lv_label_set_text(pSpread[i], DASH);
    lv_obj_set_style_text_color(pSpread[i], cells ? spreadC : C_MUTED, 0);
    // temperatures, cycles, health
    {
      char t0[16], t1[16], t2[16];
      fmtTemp(t0, sizeof t0, p.mosC, s.celsius);
      fmtTemp(t1, sizeof t1, p.cellC[0], s.celsius);
      fmtTemp(t2, sizeof t2, p.cellC[1], s.celsius);
      const char* ink = hx(C_INK);
      if (!std::isnan(p.cellC[0]) && !std::isnan(p.cellC[1]))
        lv_label_set_text_fmt(pTemps[i], "BMS #%s %s#   cells #%s %s %s#", ink, t0, ink, t1, t2);
      else lv_label_set_text_fmt(pTemps[i], "BMS #%s %s#   cells #%s %s#", ink, t0, ink, std::isnan(p.cellC[0]) ? t2 : t1);
      char cy[12], he[12];
      if (p.cycles >= 0) snprintf(cy, sizeof cy, "%d", p.cycles);
      else snprintf(cy, sizeof cy, "%s", DASH);
      if (!std::isnan(p.soh)) snprintf(he, sizeof he, "%.0f%%", p.soh);
      else snprintf(he, sizeof he, "%s", DASH);
      lv_label_set_text_fmt(pLife[i], "#%s %s# cycles   health #%s %s#", ink, cy, ink, he);
    }
    // what the BMS says
    if (p.alarmLevel > 0) {
      lv_label_set_text_fmt(pStatus[i], LV_SYMBOL_WARNING "  %s", p.alarm[0] ? p.alarm : "BMS warning");
      lv_obj_set_style_text_color(pStatus[i], p.alarmLevel >= 2 ? C_BAD : C_WARN, 0);
    } else {
      lv_label_set_text(pStatus[i], LV_SYMBOL_OK "  No warnings");
      lv_obj_set_style_text_color(pStatus[i], C_GOOD, 0);
    }
  }
  // parallel packs: do they share the work evenly? (one pack: what its BMS says)
  if (n >= 2) {
    const PackSharing sh = packSharing(l);
    lv_label_set_text(pShare, sh.have ? sh.text : "Sharing: waiting for each pack's current");
    lv_obj_set_style_text_color(pShare, !sh.have ? C_MUTED : sh.level ? C_WARN : C_GOOD, 0);
  } else {
    lv_label_set_text(pShare, lv_label_get_text(pStatus[0]));
    lv_obj_set_style_text_color(pShare, lv_obj_get_style_text_color(pStatus[0], 0), 0);
  }
  show(pShare, true);
  const lv_font_t* f = strlen(lv_label_get_text(pShare)) > 26 ? &lv_font_montserrat_14 : &lv_font_montserrat_16;
  lv_obj_set_style_text_font(pShare, f, 0);
  (lv_obj_set_height)(pShare, f->line_height);  // one line, dots when too long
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

static void updateTanksPage(const Live& l, bool ok) {
  const int nt = ok ? std::min(l.nTanks, R_TANKS) : 0;
  int y = nt >= 5 ? 54 : nt == 4 ? 66 : 80;
  for (int i = 0; i < R_TANKS; i++) {
    show(kTank[i], i < nt);
    if (i >= nt) continue;
    const Tank& t = l.tanks[i];
    lv_obj_align(kTank[i], LV_ALIGN_TOP_MID, 0, y);
    y += 46;
    lv_label_set_text(kTankName[i], t.name);
    const lv_color_t c = tankColor(t);
    lv_obj_set_style_bg_color(kTankFill[i], c, 0);
    lv_obj_set_style_text_color(kTankPct[i], c.full == C_WARN.full ? C_WARN : C_INK, 0);
    if (std::isnan(t.level)) {
      lv_label_set_text(kTankPct[i], DASH);
      lv_obj_set_width(kTankFill[i], 0);
    } else {
      lv_label_set_text_fmt(kTankPct[i], "%.0f%%", t.level);
      lv_obj_set_width(kTankFill[i], (int)(224 * constrain(t.level, 0.0f, 100.0f) / 100));
    }
  }
  show(kNone, ok && nt == 0);
}

static void updateSensorsPage(const Live& l, const Settings& s, bool ok) {
  const int n = ok ? std::min(l.nTemps, MAX_TEMPS) : 0;
  layoutSensors(n);
  show(eNone, ok && n == 0);
  for (int i = 0; i < n; i++) {
    const TempSensor& t = l.temps[i];
    lv_label_set_text(eName[i], t.name);
    char b[24];
    fmtTemp(b, sizeof b, t.c, s.celsius);
    lv_label_set_text(eVal[i], b);
    const bool cold = t.type == 1 || t.type == 6;  // fridge, freezer
    const lv_color_t c = std::isnan(t.c) ? C_MUTED : t.c >= 35 ? C_WARN : cold || t.c <= 3 ? C_ACCENT : C_SOLAR;
    lv_obj_set_style_arc_color(eTArc[i], c, LV_PART_INDICATOR);
    lv_arc_set_value(eTArc[i], std::isnan(t.c) ? -20 : (int)lroundf(constrain(t.c, -20.0f, 50.0f)));
    const bool hum = !std::isnan(t.humidity);
    show(eHArc[i], hum);
    if (hum) lv_arc_set_value(eHArc[i], (int)lroundf(constrain(t.humidity, 0.0f, 100.0f)));
    if (hum && n == 1 && !std::isnan(t.pressure)) lv_label_set_text_fmt(eHum[i], "%.0f%%\n%.0f hPa", t.humidity, t.pressure);
    else if (hum) lv_label_set_text_fmt(eHum[i], "%.0f%%", t.humidity);
    else lv_label_set_text(eHum[i], "");
  }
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
    else if (!os.problem.empty()) lv_label_set_text_fmt(xFw, "#%s Didn't work - tap to retry#", hx(C_WARN));  // why: Connection page
    else lv_label_set_text_fmt(xFw, "#%s %s available - tap#", hx(C_GOOD), os.latest.c_str());
  } else if (os.state == ota::State::Checking) {
    lv_label_set_text(xFw, "Checking for updates...");
  } else {
    lv_label_set_text(xFw, "VicTouch " EH_VERSION);
  }
  lv_label_set_recolor(xFw, true);
}

void update() {
#ifdef GC_40
  syncSide();
#endif
  const Live l = liveGet();
  const Settings s = net::settings();
  const bool ok = fresh(l);

  // Change Wi-Fi on the screen
  if (wifiView == WV_LIST && listScanning && !net::wifiScanning()) fillList();
  if (wifiView == WV_JOIN) updateJoin();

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

  // page dots: the current one wider; the Settings one red while an update is available
  const bool updDot = ota::showDot();
  show(nUpdDot, updDot);
  const int dLo = roundLo(page), dHi = roundHi(page), nd = dHi - dLo + 1;  // only this round's dots
  int x = C - (nd * 6 + (nd - 1) * 6 + 10) / 2;
  for (int i = 0; i < PAGES; i++) {
    show(dots[i], i >= dLo && i <= dHi);
    if (i < dLo || i > dHi) continue;
    const int w = i == page ? 16 : 6;
    lv_obj_set_size(dots[i], w, 6);
    lv_obj_set_pos(dots[i], x, 314);
    lv_obj_set_style_bg_color(dots[i], i == P_SET && updDot ? lv_color_hex(0xff3b30) : i == page ? C_INK : C_FAINT, 0);
    x += w + 6;
  }

  // status line (the list pages have no room for it; on Now it sits between the gauges)
  const StatusNow stat = statusNow(l, s, true);
  lv_label_set_text(statusLbl, stat.text);
  lv_obj_set_style_text_color(statusLbl, stat.color, 0);
  lv_obj_set_style_bg_color(statusDot, stat.color, 0);
  lv_obj_set_style_max_width(statusLbl, page == P_NOW ? 170 : 250, 0);
  lv_obj_align(lv_obj_get_parent(statusLbl), LV_ALIGN_TOP_MID, 0, page == P_NOW ? 258 : 282);
  show(lv_obj_get_parent(statusLbl), !((page == P_NOW && boxesHome(s)) || page == P_CTRL || page == P_PACKS || page == P_SENS || page == P_SET || page == P_SCREEN || page == P_CONN));

  // edge ring
  const bool haveSoc = ok && !std::isnan(l.soc);
  const bool low = haveSoc && socLow(l, s);
  if (page == P_BATT) {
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
  updatePacksPage(l, s, ok);
  if (pOpen >= 0 && page != P_PACKS) openPack(-1);  // a pack's page only stays open over Batteries
#ifdef GC_SIM
  if (simOpenPack >= 0 && simOpenPack < l.nPacks) openPack(simOpenPack);
#endif
  updateSolarPage(l, ok);
  if (sDaysOpen && page != P_SOLAR) openSolarDays(false);
  if (sChgOpen && page != P_SOLAR) openChargers(false);
#ifdef GC_SIM
  if (simChargers) openChargers(true);
#endif
  updateChargers(l, ok);
#ifdef GC_SIM
  if (simSolarDays) openSolarDays(true);
#endif
  updateSolarDays(l, ok);
  if (cOpen >= 0 && page != P_SOLAR) openCharger(-1);
#ifdef GC_SIM
  if (simOpenCharger >= 0) openCharger(simOpenCharger), simOpenCharger = -1;
#endif
  updateCharger(l, s, ok);
  updateAcPage(l, s, ok);
  updateControls(l, s, ok);
  if (tanksView && page != P_SENS) showTanksView(false);  // the Sensors page opens on the temperatures
#ifdef GC_SIM
  if (simTanks) showTanksView(true);
#endif
  updateTanksPage(l, ok);
  updateSensorsPage(l, s, ok);
  updateTodayPage(l, s, ok);
  updateSettingsPage(l, s);
  updateScreenPage(s);
  updateConnection(l, s, ok);
}

}  // namespace ui

#ifdef GC_SIM
/** SIM_PACK=<n>: pack n's own page open (1 = the first). */
void simOpenPack(int n) { ui::simOpenPack = n - 1; }
void simSolarDays() { ui::simSolarDays = true; }
void simTanks() { ui::simTanks = true; }
void simChargers() { ui::simChargers = true; }
void simCharger(int n) { ui::simOpenCharger = n - 1; }
#endif
