// The 7" layout (1024x600; the 4.3" uses it scaled): a top bar (clock, solar today, a
// temperature or battery voltage), eleven pages you swipe between, and a bottom bar (status,
// page dots, Controls, Home and Settings).
//   0 Now        power flow: solar, AC in, AC loads, DC loads around the battery, with gauges
//   1 Controls   relays and switch outputs, and this screen's settings
//   2 Battery    3 Batteries (each pack's BMS: cells, sharing)    4 Solar
//   5 AC (inverter/charger and AC input)    6 Tanks    7 Sensors
//   8 Today      9 History  10 Settings & info
#include "ui.h"

#include <strings.h>
#include <time.h>

#include "ui_common.h"
#include "ui_wide.h"
#include "victron.h"
#include "ui_scale.h"  // last: scales the 7" layout for the 4.3"

#ifndef EH_VERSION
#define EH_VERSION "0.0.0"
#endif

namespace ui {

enum { P_NOW, P_CTRL, P_BATT, P_PACKS, P_SOLAR, P_AC, P_TANKS, P_SENS, P_TODAY, P_HIST, P_INFO, PAGES };
static constexpr int SWIPE_PAGES = P_INFO;  // swiping stops at History; Settings & info is behind the cog

// ---- widgets ---------------------------------------------------------------
static lv_obj_t *clockLbl, *dateLbl, *chipSolar, *chipAside;
static lv_obj_t *layoutBtn, *layoutLbl;  // Home page only: switch between the gauges and the boxes
static lv_obj_t *statusPill, *statusDot, *statusLbl, *hintLbl, *setBtn, *updDot;

// Shortcut bar along the bottom (owner, 2026-12-16: "a bar at bottom that has Home / Battery / Solar /
// Sensors / Settings"). Controls is a swipe right from Home.
struct Shortcut {
  const char* icon;
  const char* name;
  int page;
};
static const Shortcut SHORTCUTS[] = {
    {ICON_HOME, "Home", P_NOW}, {ICON_BATT, "Battery", P_BATT}, {ICON_SUN, "Solar", P_SOLAR},
    {ICON_THERMO, "Sensors", P_SENS}, {ICON_COG, "Settings", P_INFO}};
static constexpr int N_SHORT = 5, SB_W = 84, SB_H = 56, SB_GAP = 6;
static constexpr int SB_ALL = N_SHORT * SB_W + (N_SHORT - 1) * SB_GAP;  // 444 px, at the right
static lv_obj_t *sbBtn[N_SHORT], *sbIcon[N_SHORT], *sbName[N_SHORT];
static lv_obj_t* dots[PAGES];
static lv_obj_t* tiles;

// Now: one card per part of the system, on either side of the round gauge
struct Card {
  lv_obj_t *box, *icon, *title, *value, *unit, *sub, *today;
};
static Card cSolar, cAcIn, cAcLoad, cDcLoad;
static constexpr int MAX_LEFT = 4, MAX_RIGHT = 4;  // battery + 3 tanks; solar, AC in, AC loads, DC loads
static lv_obj_t *gLeft[MAX_LEFT], *gRight[MAX_RIGHT];
static float gPeak[MAX_RIGHT];
static lv_obj_t *nPct, *nPctUnit, *nState, *nFacts, *nLeft, *nInv, *nTanks;
// first-time setup: how to reach the phone page, with a QR code
static lv_obj_t *setupBox, *setupCard, *setupQr, *setupTitle, *setupSteps, *setupPick, *setupClose;

static lv_obj_t *iAddr, *iWifi, *iGx, *iSys, *iErr, *iUpd, *iVer, *resetLbl, *restartLbl, *palLbl, *themeLbl, *dimLbl, *sleepLbl;
static lv_obj_t* brightLbl = nullptr;  // Settings page brightness (not on the 4.3")
static void stepBrightness(int d) {
  const int b = net::settings().brightness;
  net::setBrightness((uint8_t)LV_MAX(5, LV_MIN(100, (b / 10 + d) * 10)));
}
static uint32_t restartAskedAt = 0, installAskedAt = 0;
static bool forceFull = true;

// ---- helpers ---------------------------------------------------------------
static void goPage(lv_event_t* e) { showPage((int)(intptr_t)lv_event_get_user_data(e)); }

static lv_obj_t* chip(lv_obj_t* parent) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_style_bg_color(c, C_TILE, 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(c, 22, 0);
  lv_obj_set_style_pad_hor(c, 18, 0);
  lv_obj_set_height(c, 44);
  lv_obj_set_width(c, LV_SIZE_CONTENT);
  lv_obj_t* l = label(c, &lv_font_montserrat_20, C_INK);
  lv_obj_center(l);
  lv_label_set_recolor(l, true);
  return l;
}

static void buildBars(lv_obj_t* scr) {
  lv_obj_t* top = plain(scr);
  lv_obj_set_size(top, W, TOP_H);
  lv_obj_set_pos(top, 0, 0);
  clockLbl = label(top, &lv_font_montserrat_32, C_INK, "--:--");
  lv_obj_align(clockLbl, LV_ALIGN_LEFT_MID, 32, 0);
  dateLbl = label(top, &lv_font_montserrat_20, C_MUTED);
  lv_obj_align_to(dateLbl, clockLbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 16, -3);

  lv_obj_t* row = plain(top);
  lv_obj_set_size(row, LV_SIZE_CONTENT, 44);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, 10, 0);
  lv_obj_align(row, LV_ALIGN_RIGHT_MID, -28, 0);
  // Home page only: switch the whole Home page between the round gauges and the boxes
  layoutBtn = lv_btn_create(row);
  lv_obj_set_size(layoutBtn, LV_SIZE_CONTENT, 44);
  lv_obj_set_style_pad_hor(layoutBtn, 18, 0);
  lv_obj_set_style_radius(layoutBtn, 22, 0);
  lv_obj_set_style_bg_color(layoutBtn, C_TILE, 0);
  lv_obj_set_style_bg_color(layoutBtn, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(layoutBtn, 0, 0);
  layoutLbl = label(layoutBtn, &lv_font_montserrat_20, C_ACCENT, "");
  lv_obj_center(layoutLbl);
  lv_obj_add_event_cb(layoutBtn, [](lv_event_t*) {
    net::setHomeStyle((uint8_t)((net::settings().homeStyle + 1) % HOME_STYLES));
    update();
  }, LV_EVENT_CLICKED, nullptr);
  chipSolar = chip(row);
  chipAside = chip(row);

  lv_obj_t* bot = plain(scr);
  lv_obj_set_size(bot, W, BOT_H);
  lv_obj_set_pos(bot, 0, H - BOT_H);
  statusPill = lv_obj_create(bot);
  lv_obj_remove_style_all(statusPill);
  lv_obj_set_style_radius(statusPill, 22, 0);
  lv_obj_set_style_bg_opa(statusPill, LV_OPA_20, 0);
  lv_obj_set_style_pad_hor(statusPill, 18, 0);
  lv_obj_set_size(statusPill, LV_SIZE_CONTENT, 44);
  lv_obj_set_flex_flow(statusPill, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(statusPill, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(statusPill, 10, 0);
  lv_obj_align(statusPill, LV_ALIGN_LEFT_MID, 24, -4);
  statusDot = lv_obj_create(statusPill);
  lv_obj_remove_style_all(statusDot);
  lv_obj_set_size(statusDot, 12, 12);
  lv_obj_set_style_radius(statusDot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(statusDot, LV_OPA_COVER, 0);
  statusLbl = label(statusPill, &lv_font_montserrat_20, C_MUTED, "Starting...");
  lv_label_set_long_mode(statusLbl, LV_LABEL_LONG_DOT);
  lv_obj_set_style_max_width(statusLbl, 290, 0);  // stops short of the page dots

  // page dots: tap one to jump to that page (they fit in 194 px between the status pill and the buttons).
  // Settings & info has none: it's only reached with the cog (owner, 2026-12-15: "hide settings page from
  // the swipes just accessible from the settings cog").
  constexpr int DOT_STEP = 14;
  for (int i = 0; i < SWIPE_PAGES; i++) {
    dots[i] = lv_obj_create(bot);
    lv_obj_remove_style_all(dots[i]);
    lv_obj_set_size(dots[i], 10, 5);
    lv_obj_set_style_radius(dots[i], 3, 0);
    lv_obj_set_style_bg_opa(dots[i], LV_OPA_COVER, 0);
    lv_obj_align(dots[i], LV_ALIGN_RIGHT_MID, -(24 + SB_ALL + 20) - (SWIPE_PAGES - 1 - i) * DOT_STEP, -4);
    lv_obj_add_flag(dots[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(dots[i], 14);
    lv_obj_add_event_cb(dots[i], goPage, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  }

  // the shortcut bar: icon over name, the current page's lit up
  for (int i = 0; i < N_SHORT; i++) {
    lv_obj_t* b = sbBtn[i] = lv_btn_create(bot);
    lv_obj_set_size(b, SB_W, SB_H);
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, -24 - (N_SHORT - 1 - i) * (SB_W + SB_GAP), -2);
    sbIcon[i] = label(b, &eh_icons_28, C_MUTED, SHORTCUTS[i].icon);
    lv_obj_align(sbIcon[i], LV_ALIGN_TOP_MID, 0, 5);
    sbName[i] = label(b, &lv_font_montserrat_14, C_MUTED, SHORTCUTS[i].name);
    lv_obj_align(sbName[i], LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_add_event_cb(b, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)SHORTCUTS[i].page);
  }
  setBtn = sbBtn[N_SHORT - 1];

  // red dot on the Settings button while a newer firmware version is available
  lv_obj_add_flag(setBtn, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  updDot = lv_obj_create(setBtn);
  lv_obj_remove_style_all(updDot);
  lv_obj_set_size(updDot, 14, 14);
  lv_obj_set_style_radius(updDot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(updDot, lv_color_hex(0xff3b30), 0);
  lv_obj_set_style_bg_opa(updDot, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(updDot, C_BG, 0);
  lv_obj_set_style_border_width(updDot, 2, 0);
  lv_obj_align(updDot, LV_ALIGN_TOP_RIGHT, 6, -6);
  lv_obj_clear_flag(updDot, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(updDot, LV_OBJ_FLAG_HIDDEN);

  // only shown while the screen isn't on Wi-Fi yet: how to reach the setup page
  hintLbl = label(bot, &lv_font_montserrat_18, C_MUTED);
  lv_obj_align(hintLbl, LV_ALIGN_RIGHT_MID, -24 - SB_ALL - 18, -4);
}

// ---- Now: like Venus OS's Brief page -------------------------------------------
// A round gauge in the middle: the battery and the tanks fill the left side from the bottom
// up; solar, AC in, AC loads and DC loads fill the right side, each against the most it has
// shown since start. The battery charge sits in the middle, and a card for each part on the
// sides (tap one for its page).
static constexpr int GX = W / 2, GY = BODY_H / 2 - 6, GD = 420, ARC_W = 14, ARC_STEP = 22;
static constexpr int CARD_W = 252, CARD_GAP = 14, CARD_H = (BODY_H - 12 - 8 - CARD_GAP) / 2;

static lv_obj_t* gaugeArc(lv_obj_t* parent, int ring, bool left) {
  const int d = GD - 2 * ring * ARC_STEP;
  lv_obj_t* a = lv_arc_create(parent);
  lv_obj_set_size(a, d, d);
  lv_obj_set_pos(a, GX - d / 2, GY - d / 2);
  lv_obj_remove_style(a, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_pad_all(a, 0, 0);
  lv_arc_set_range(a, 0, 100);
  if (left) {
    lv_arc_set_bg_angles(a, 125, 235);  // lower left up to upper left
  } else {
    lv_arc_set_bg_angles(a, 305, 55);  // upper right down to lower right, filled from the bottom
    lv_arc_set_mode(a, LV_ARC_MODE_REVERSE);
  }
  lv_obj_set_style_arc_width(a, ARC_W, LV_PART_MAIN);
  lv_obj_set_style_arc_width(a, ARC_W, LV_PART_INDICATOR);
  lv_arc_set_value(a, 0);
  return a;
}

static void arcColor(lv_obj_t* a, lv_color_t c) {
  lv_obj_set_style_arc_color(a, c, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, lv_color_mix(c, C_BG, 46), LV_PART_MAIN);  // a dim track in the same colour
}

static lv_color_t tankCol(const Tank& t) {
  const bool waste = t.fluid == 2 || t.fluid == 5;
  const bool warn = !std::isnan(t.level) && (waste ? t.level >= 80 : t.level <= 15);
  // fresh water: a lighter blue than the battery's
  return warn ? C_WARN : waste ? C_MUTED : t.fluid == 1 ? lv_color_mix(lv_color_white(), C_ACCENT, 110) : C_SOLAR;
}

static lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h) {
  lv_obj_t* o = plain(parent);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, C_TILE, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, 16, 0);
  lv_obj_set_style_pad_all(o, 16, 0);
  return o;
}

static void buildCard(lv_obj_t* parent, Card& c, int x, int y, lv_color_t color, const char* icon, const char* name, int page) {
  c.box = tile(parent, x, y, CARD_W, CARD_H);
  lv_obj_set_style_bg_color(c.box, C_FAINT, LV_STATE_PRESSED);
  lv_obj_add_flag(c.box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(c.box, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)page);
  c.icon = label(c.box, &eh_icons_28, color, icon);
  lv_obj_align(c.icon, LV_ALIGN_TOP_LEFT, 0, 0);
  c.title = label(c.box, &lv_font_montserrat_20, C_MUTED, name);
  lv_obj_set_width(c.title, CARD_W - 40 - 50);
  lv_label_set_long_mode(c.title, LV_LABEL_LONG_DOT);
  lv_obj_align(c.title, LV_ALIGN_TOP_LEFT, 42, 3);
  lv_obj_t* row = plain(c.box);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_align(row, LV_ALIGN_LEFT_MID, 0, -4);
  c.value = label(row, &eh_num_56, color, "\xE2\x80\x93");
  c.unit = label(row, &lv_font_montserrat_22, C_MUTED, "W");
  lv_obj_set_style_pad_bottom(c.unit, 8, 0);
  c.sub = label(c.box, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(c.sub, CARD_W - 40);
  lv_label_set_long_mode(c.sub, LV_LABEL_LONG_DOT);
  lv_obj_align(c.sub, LV_ALIGN_BOTTOM_LEFT, 0, -30);
  c.today = label(c.box, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(c.today, CARD_W - 40);
  lv_label_set_long_mode(c.today, LV_LABEL_LONG_DOT);
  lv_label_set_recolor(c.today, true);
  lv_obj_align(c.today, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

static lv_obj_t *nowGauges, *nowBoxes;  // the two Home page styles (Settings: homeStyle)
static void buildBoxes(lv_obj_t* page);

static void buildNow(lv_obj_t* tilePage) {
  nowGauges = plain(tilePage);
  lv_obj_set_size(nowGauges, W, BODY_H);
  lv_obj_clear_flag(nowGauges, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* page = nowGauges;
  // the round gauge: the battery outermost on the left, then the tanks; solar, AC in and the loads on the right
  for (int i = 0; i < MAX_LEFT; i++) gLeft[i] = gaugeArc(page, i, true);
  for (int i = 0; i < MAX_RIGHT; i++) gRight[i] = gaugeArc(page, i, false), gPeak[i] = 0;
  arcColor(gLeft[0], C_BATT);
  arcColor(gRight[0], C_SOLAR);
  arcColor(gRight[1], C_ACIN);
  arcColor(gRight[2], C_LOAD);
  arcColor(gRight[3], C_DC);

  // the battery in the middle; tap for the Battery page
  constexpr int IN = GD - 2 * (MAX_LEFT - 1) * ARC_STEP - 2 * ARC_W - 16;  // inside the innermost ring
  lv_obj_t* mid = plain(page);
  lv_obj_set_size(mid, IN, IN);
  lv_obj_set_pos(mid, GX - IN / 2, GY - IN / 2);
  lv_obj_set_style_radius(mid, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(mid, C_TILE, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(mid, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_add_flag(mid, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(mid, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)P_BATT);
  lv_obj_t* row = plain(mid);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 4, 0);
  lv_obj_align(row, LV_ALIGN_CENTER, 0, -34);
  nPct = label(row, &eh_num_76, C_BATT, "\xE2\x80\x93");
  nPctUnit = label(row, &lv_font_montserrat_28, C_MUTED, "%");
  lv_obj_set_style_pad_bottom(nPctUnit, 12, 0);
  auto line = [&](const lv_font_t* f, lv_color_t c, int y) {
    lv_obj_t* l = label(mid, f, c, "");
    lv_obj_set_width(l, IN - 20);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_label_set_recolor(l, true);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, y);
    return l;
  };
  nState = line(&lv_font_montserrat_24, C_BATT, 30);
  nFacts = line(&lv_font_montserrat_18, C_INK, 62);
  nLeft = line(&lv_font_montserrat_18, C_MUTED, 88);
  lv_obj_set_width(nLeft, 220);  // the rings curve in this low down: "Full in 2 h 20 min" ran across them
  lv_obj_align(nLeft, LV_ALIGN_CENTER, 0, 88);

  // above the gauge: the inverter/charger; below it: the tanks' levels (tap for the Tanks page)
  nInv = label(page, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(nInv, 300);
  lv_obj_set_style_text_align(nInv, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(nInv, LV_LABEL_LONG_DOT);
  lv_label_set_recolor(nInv, true);
  lv_obj_align(nInv, LV_ALIGN_TOP_MID, 0, GY - GD / 2 + 4);
  nTanks = label(page, &lv_font_montserrat_16, C_MUTED, "");
  lv_obj_set_width(nTanks, W - 2 * (24 + CARD_W + 16));
  lv_obj_set_style_text_align(nTanks, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(nTanks, LV_LABEL_LONG_DOT);
  lv_label_set_recolor(nTanks, true);
  lv_obj_align(nTanks, LV_ALIGN_TOP_MID, 0, GY + GD / 2 - 26);
  lv_obj_add_flag(nTanks, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(nTanks, 12);
  lv_obj_add_event_cb(nTanks, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)P_TANKS);

  // the cards: where power comes from on the left, where it goes on the right
  const int y0 = 12, y1 = 12 + CARD_H + CARD_GAP, xr = W - 24 - CARD_W;
  buildCard(page, cSolar, 24, y0, C_SOLAR, ICON_SUN, "Solar", P_SOLAR);
  buildCard(page, cAcIn, 24, y1, C_ACIN, ICON_PLUG, "AC", P_AC);
  buildCard(page, cAcLoad, xr, y0, C_LOAD, ICON_HOME, "AC loads", P_AC);
  buildCard(page, cDcLoad, xr, y1, C_DC, ICON_BULB, "DC loads", P_TODAY);


  nowBoxes = plain(tilePage);
  lv_obj_set_size(nowBoxes, W, BODY_H);
  lv_obj_clear_flag(nowBoxes, LV_OBJ_FLAG_CLICKABLE);
  buildBoxes(nowBoxes);
  lv_obj_add_flag(nowBoxes, LV_OBJ_FLAG_HIDDEN);

  // covers the whole page; taps don't reach the page underneath
  page = tilePage;
  setupBox = plain(page);
  lv_obj_set_size(setupBox, W, BODY_H);
  lv_obj_set_style_bg_color(setupBox, C_BG, 0);
  lv_obj_set_style_bg_opa(setupBox, LV_OPA_COVER, 0);
  lv_obj_add_flag(setupBox, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* box = plain(setupBox);
  lv_obj_set_size(box, 860, 430);
  lv_obj_align(box, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_style_bg_color(box, C_TILE, 0);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(box, 24, 0);
  lv_obj_set_style_pad_all(box, 32, 0);
  // the QR code is always black on white so any phone camera reads it
  lv_obj_t* card = setupCard = plain(box);
  lv_obj_set_size(card, 236, 236);
  lv_obj_align(card, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_style_radius(card, 16, 0);
  lv_obj_set_style_bg_color(card, lv_color_white(), 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  setupQr = lv_qrcode_create(card, 208, lv_color_black(), lv_color_white());
  lv_obj_center(setupQr);
  setupTitle = label(box, &lv_font_montserrat_28, C_INK, "");
  lv_obj_set_pos(setupTitle, 268, 0);
  setupSteps = label(box, &lv_font_montserrat_20, C_MUTED, "");
  lv_obj_set_width(setupSteps, 860 - 64 - 268);
  lv_label_set_long_mode(setupSteps, LV_LABEL_LONG_WRAP);
  lv_label_set_recolor(setupSteps, true);
  lv_obj_set_style_text_line_space(setupSteps, 6, 0);
  lv_obj_set_pos(setupSteps, 268, 52);
  // pick the Wi-Fi on this screen instead; close a hotspot opened by hand
  auto btn = [&](lv_obj_t** lbl, int x, int w, lv_event_cb_t cb) {
    lv_obj_t* b = lv_btn_create(box);
    lv_obj_set_size(b, w, 56);
    lv_obj_align(b, LV_ALIGN_BOTTOM_LEFT, x, 0);
    lv_obj_set_style_bg_color(b, C_BG, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 28, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    *lbl = label(b, &lv_font_montserrat_20, C_INK, "");
    lv_obj_center(*lbl);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  };
  btn(&setupPick, 268, 250, [](lv_event_t*) { wifiOpen(); });
  lv_label_set_text(setupPick, LV_SYMBOL_WIFI "  Choose Wi-Fi here");
  btn(&setupClose, 268 + 250 + 12, 166, [](lv_event_t*) { net::closeSetupHotspot(); });
  lv_obj_add_flag(setupBox, LV_OBJ_FLAG_HIDDEN);
}

/** Before setup (or with no Wi-Fi): show how to reach the phone page, with a QR code for it. */
static void updateSetup(const Settings& s) {
  const bool ap = net::apMode();
  if (!ap && (s.demo || gxSetUp(s))) {
    lv_obj_add_flag(setupBox, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_clear_flag(setupBox, LV_OBJ_FLAG_HIDDEN);
  static std::string shown;
  const std::string addr = net::address();
  const std::string code = ap ? std::string("WIFI:T:nopass;S:" AP_NAME_STR ";;") : addr;
  if (code != shown) {
    shown = code;
    lv_qrcode_update(setupQr, code.c_str(), code.size());
  }
  const char* ink = hx(C_INK);
  // the hotspot QR code only once the hotspot is really up: a phone that scans too early
  // finds no network and goes back to its own Wi-Fi
  const bool ready = !ap || !net::setupHotspotByHand() || net::setupHotspotReady();
  ready ? lv_obj_clear_flag(setupCard, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(setupCard, LV_OBJ_FLAG_HIDDEN);
  ap ? lv_obj_clear_flag(lv_obj_get_parent(setupPick), LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(lv_obj_get_parent(setupPick), LV_OBJ_FLAG_HIDDEN);
  const bool byHand = net::setupHotspotByHand();
  byHand ? lv_obj_clear_flag(lv_obj_get_parent(setupClose), LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(lv_obj_get_parent(setupClose), LV_OBJ_FLAG_HIDDEN);
  if (byHand) {
    if (ready) lv_label_set_text_fmt(setupClose, "Close  (%d min)", net::setupHotspotMinutesLeft());
    else lv_label_set_text(setupClose, "Cancel");
    lv_label_set_text(setupTitle, "Change Wi-Fi");
    if (!ready) {
      lv_label_set_text(setupSteps, "Starting the hotspot...\nThe code shows when it's ready to join.");
      return;
    }
    lv_label_set_text_fmt(setupSteps,
                          "1.  On your phone, join the Wi-Fi #%s " AP_NAME_STR "#\n"
                          "     or scan the code. No internet? Stay on it.\n"
                          "2.  The settings page opens. If not, go to #%s 192.168.4.1#\n"
                          "3.  Pick the new Wi-Fi and Save.",
                          ink, ink);
  } else if (ap) {
    lv_label_set_text(setupTitle, "Set up VicTouch");
    lv_label_set_text_fmt(setupSteps,
                          "1.  On your phone, join the Wi-Fi #%s " AP_NAME_STR "#\n"
                          "     or scan the code.\n"
                          "2.  The settings page opens. If not, go to #%s 192.168.4.1#\n"
                          "3.  Pick your Wi-Fi, enter your GX device's IP address (or your VRM details) and Save.\n"
                          "No GX device? Tick #%s Show demo data instead.#",
                          ink, ink, ink);
  } else {
    lv_label_set_text(setupTitle, "Almost there");
    lv_label_set_text_fmt(setupSteps,
                          "1.  On a phone on the same Wi-Fi, scan the code\n"
                          "     or open #%s %s#\n"
                          "2.  Enter the GX device's IP address, or choose VRM to connect from anywhere.\n"
                          "3.  On the GX, turn on MQTT: Settings, Integrations, MQTT access.",
                          ink, addr.c_str());
  }
}

static void setCard(Card& c, float kw) {
  char v[16];
  const char* u;
  fmtPower(v, sizeof v, &u, kw);
  lv_label_set_text(c.value, std::isnan(kw) ? "\xE2\x80\x93" : v);
  lv_label_set_text(c.unit, u);
}

/** One of the right-hand gauges: kW against the most seen since start (at least `floor`). */
static void setGauge(int i, float kw, float floor) {
  gPeak[i] = fmaxf(fmaxf(gPeak[i], floor), std::isnan(kw) ? 0 : fabsf(kw));
  lv_arc_set_value(gRight[i], std::isnan(kw) ? 0 : (int)lroundf(100 * fabsf(kw) / gPeak[i]));
}

static void setToday(Card& c, float kwh) {
  if (std::isnan(kwh) || kwh < 0) lv_label_set_text(c.today, "");
  else lv_label_set_text_fmt(c.today, "Today  #%s %.2f kWh#", hx(C_INK), kwh);
}



// ---- Home page, "Boxes" style: like the GX device's Overview (owner, 2026-12-17: "a new dashboard so we can switch
// the whole thing so home page looks more like a cerbogx with the boxes"). Where power comes from on the left (AC,
// solar), the inverter/charger and the battery in the middle, where it goes on the right (AC loads, DC loads), joined
// by lines with dots that run the way the power flows. Tap a box for its page.
struct Box {
  lv_obj_t *box, *icon, *title, *value, *unit, *state, *l1, *l2, *fill;
};
static Box bxAcIn, bxSolar, bxInv, bxBatt, bxAcLoad, bxDcLoad;
struct Flow {
  int x0, y0, len;  // where the line starts, its length
  bool down;        // vertical (else across)
  lv_obj_t* dot[3];
  int dir;          // +1 along, -1 back, 0 still
};
static Flow fAcIn, fAcLoad, fInvBatt, fSolar, fDc;
static uint32_t boxesSeen = 0;  // dots only move while the page is being updated (not while the screen sleeps)

static constexpr int BX_L = 24, BX_C = 356, BX_R = 764, BX_SW = 236, BX_CW = 312;  // columns: x and widths
static constexpr int BX_T = 12, BX_TH = 196, BX_B = 254, BX_BH = 198;              // rows: y and heights

static void buildBox(lv_obj_t* parent, Box& b, int x, int y, int w, int h, lv_color_t color, const char* icon, const char* name,
                     int page, bool bigText = false) {
  b.box = tile(parent, x, y, w, h);
  lv_obj_set_style_border_width(b.box, 2, 0);
  lv_obj_set_style_border_color(b.box, lv_color_mix(color, C_TILE, 110), 0);
  lv_obj_set_style_clip_corner(b.box, true, 0);
  lv_obj_set_style_bg_color(b.box, C_FAINT, LV_STATE_PRESSED);
  lv_obj_add_flag(b.box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(b.box, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)page);
  b.fill = nullptr;
  b.icon = label(b.box, &eh_icons_28, color, icon);
  lv_obj_align(b.icon, LV_ALIGN_TOP_LEFT, 0, 0);
  b.title = label(b.box, &lv_font_montserrat_20, C_MUTED, name);
  lv_obj_set_width(b.title, w - 32 - 42);
  lv_label_set_long_mode(b.title, LV_LABEL_LONG_DOT);
  lv_obj_align(b.title, LV_ALIGN_TOP_LEFT, 42, 3);
  if (bigText) {  // the inverter/charger: its state in words
    b.value = label(b.box, &lv_font_montserrat_32, C_INK, "\xE2\x80\x93");
    lv_obj_set_width(b.value, w - 32);
    lv_label_set_long_mode(b.value, LV_LABEL_LONG_DOT);
    lv_obj_align(b.value, LV_ALIGN_LEFT_MID, 0, -6);
    b.unit = nullptr;
  } else {
    lv_obj_t* row = plain(b.box);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(row, LV_ALIGN_LEFT_MID, 0, -6);
    b.value = label(row, &eh_num_56, color, "\xE2\x80\x93");
    b.unit = label(row, &lv_font_montserrat_22, C_MUTED, "W");
    lv_obj_set_style_pad_bottom(b.unit, 8, 0);
  }
  b.state = nullptr;
  b.l1 = label(b.box, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(b.l1, w - 32);
  lv_label_set_long_mode(b.l1, LV_LABEL_LONG_DOT);
  lv_label_set_recolor(b.l1, true);
  lv_obj_align(b.l1, LV_ALIGN_BOTTOM_LEFT, 0, -26);
  b.l2 = label(b.box, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(b.l2, w - 32);
  lv_label_set_long_mode(b.l2, LV_LABEL_LONG_DOT);
  lv_label_set_recolor(b.l2, true);
  lv_obj_align(b.l2, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

static void buildFlow(lv_obj_t* parent, Flow& f, int x0, int y0, int len, bool down) {
  f.x0 = x0, f.y0 = y0, f.len = len, f.down = down, f.dir = 0;
  lv_obj_t* line = plain(parent);
  lv_obj_clear_flag(line, LV_OBJ_FLAG_CLICKABLE);
  if (down) lv_obj_set_pos(line, x0 - 2, y0), lv_obj_set_size(line, 4, len);
  else lv_obj_set_pos(line, x0, y0 - 2), lv_obj_set_size(line, len, 4);
  lv_obj_set_style_bg_color(line, C_FAINT, 0);
  lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
  for (lv_obj_t*& d : f.dot) {
    d = plain(parent);
    lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(d, 12, 12);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
  }
}

/** Dots on a line: shown and coloured when power flows (kW > 0 along, < 0 back), hidden when idle. */
static void setFlow(Flow& f, float kw, lv_color_t c) {
  f.dir = std::isnan(kw) || fabsf(kw) < IDLE_KW ? 0 : kw > 0 ? 1 : -1;
  for (lv_obj_t* d : f.dot) {
    lv_obj_set_style_bg_color(d, c, 0);
    f.dir ? lv_obj_clear_flag(d, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
  }
}

static void moveDots(Flow& f, uint32_t ms) {
  if (!f.dir) return;
  for (int i = 0; i < 3; i++) {
    const int along = (int)((ms / 25 + (uint32_t)(i * f.len / 3)) % (uint32_t)f.len);  // 40 px a second
    const int p = f.dir > 0 ? along : f.len - along;
    if (f.down) lv_obj_set_pos(f.dot[i], f.x0 - 6, f.y0 + p - 6);
    else lv_obj_set_pos(f.dot[i], f.x0 + p - 6, f.y0 - 6);
  }
}

static void buildBoxes(lv_obj_t* page) {
  // the lines first, under the boxes
  const int yT = BX_T + BX_TH / 2, yB = BX_B + BX_BH / 2, cx = BX_C + BX_CW / 2;
  buildFlow(page, fAcIn, BX_L + BX_SW, yT, BX_C - BX_L - BX_SW, false);
  buildFlow(page, fAcLoad, BX_C + BX_CW, yT, BX_R - BX_C - BX_CW, false);
  buildFlow(page, fInvBatt, cx, BX_T + BX_TH, BX_B - BX_T - BX_TH, true);
  buildFlow(page, fSolar, BX_L + BX_SW, yB, BX_C - BX_L - BX_SW, false);
  buildFlow(page, fDc, BX_C + BX_CW, yB, BX_R - BX_C - BX_CW, false);
  buildBox(page, bxAcIn, BX_L, BX_T, BX_SW, BX_TH, C_ACIN, ICON_PLUG, "AC", P_AC);
  buildBox(page, bxSolar, BX_L, BX_B, BX_SW, BX_BH, C_SOLAR, ICON_SUN, "Solar", P_SOLAR);
  buildBox(page, bxInv, BX_C, BX_T, BX_CW, BX_TH, C_ACCENT, ICON_BOLT, "Inverter / charger", P_AC, true);
  buildBox(page, bxBatt, BX_C, BX_B, BX_CW, BX_BH, C_BATT, ICON_BATT, "Battery", P_BATT);
  buildBox(page, bxAcLoad, BX_R, BX_T, BX_SW, BX_TH, C_LOAD, ICON_HOME, "AC loads", P_AC);
  buildBox(page, bxDcLoad, BX_R, BX_B, BX_SW, BX_BH, C_DC, ICON_BULB, "DC loads", P_TODAY);
  // the battery fills from the bottom with its charge, behind its numbers
  bxBatt.fill = plain(bxBatt.box);
  lv_obj_clear_flag(bxBatt.fill, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(bxBatt.fill, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_style_bg_opa(bxBatt.fill, LV_OPA_COVER, 0);
  lv_obj_move_to_index(bxBatt.fill, 0);
  bxBatt.state = label(bxBatt.box, &lv_font_montserrat_22, C_BATT, "");
  lv_obj_align(bxBatt.state, LV_ALIGN_TOP_RIGHT, 0, 1);
  lv_timer_create(
      [](lv_timer_t*) {
        if (lv_tick_elaps(boxesSeen) > 3000) return;
        const uint32_t ms = lv_tick_get();
        for (Flow* f : {&fAcIn, &fAcLoad, &fInvBatt, &fSolar, &fDc}) moveDots(*f, ms);
      },
      40, nullptr);
}

static void boxPower(Box& b, float kw) {
  char v[16];
  const char* u;
  fmtPower(v, sizeof v, &u, kw);
  lv_label_set_text(b.value, std::isnan(kw) ? "\xE2\x80\x93" : v);
  if (b.unit) lv_label_set_text(b.unit, u);
}

static const char* invModeName(int m) {
  switch (m) {
    case 1: return "Charger only";
    case 2: return "Inverter only";
    case 3: return "On";
    case 4: return "Off";
    default: return "";
  }
}

static void updateBoxes(const Live& l, const Settings& s, bool ok) {
  boxesSeen = lv_tick_get();
  lv_label_set_text(bxAcIn.title, acInName(l, s));
  if (!ok) {
    for (Box* b : {&bxAcIn, &bxSolar, &bxInv, &bxBatt, &bxAcLoad, &bxDcLoad}) {
      lv_label_set_text(b->value, "\xE2\x80\x93");
      lv_label_set_text(b->l1, "");
      lv_label_set_text(b->l2, "");
    }
    lv_label_set_text(bxBatt.state, "");
    lv_obj_set_height(bxBatt.fill, 0);
    for (Flow* f : {&fAcIn, &fAcLoad, &fInvBatt, &fSolar, &fDc}) setFlow(*f, NAN, C_FAINT);
    return;
  }
  const DayRecord d = data::today();
  const char* ink = hx(C_INK);
  // AC input
  const bool acOn = l.acConnected || fabsf(l.acIn) > IDLE_KW;
  boxPower(bxAcIn, acOn ? fabsf(l.acIn) : 0);
  lv_obj_set_style_text_color(bxAcIn.value, acOn ? C_ACIN : C_MUTED, 0);
  if (!acOn) lv_label_set_text(bxAcIn.l1, "Not connected");
  else if (!std::isnan(l.acInV))
    lv_label_set_text_fmt(bxAcIn.l1, "%.0f V  %.1f A  %.0f Hz", l.acInV, std::isnan(l.acInA) ? 0.0f : l.acInA, std::isnan(l.acInHz) ? 0.0f : l.acInHz);
  else lv_label_set_text(bxAcIn.l1, "Connected");
  if (!std::isnan(l.acInLimit) && acOn) lv_label_set_text_fmt(bxAcIn.l2, "Limit  #%s %.0f A#", ink, l.acInLimit);
  else if (d.date) lv_label_set_text_fmt(bxAcIn.l2, "Today  #%s %.2f kWh#", ink, d.acIn);
  else lv_label_set_text(bxAcIn.l2, "");
  // solar
  boxPower(bxSolar, l.solar);
  if (l.solar > IDLE_KW && l.nMppt && l.mppt[0].state >= 0)
    lv_label_set_text_fmt(bxSolar.l1, l.nMppt > 1 ? "%s - %d chargers" : "%s", stateName(l.mppt[0].state), l.nMppt);
  else lv_label_set_text(bxSolar.l1, l.solar > IDLE_KW ? "Generating" : "Not generating");
  const float sToday = d.date ? d.solar : l.solarToday;
  if (!std::isnan(sToday)) lv_label_set_text_fmt(bxSolar.l2, "Today  #%s %.2f kWh#", ink, sToday);
  else lv_label_set_text(bxSolar.l2, "");
  // the inverter/charger
  lv_label_set_text(bxInv.title, l.invName[0] ? l.invName : "Inverter / charger");
  lv_label_set_text(bxInv.value, l.sysState >= 0 ? stateName(l.sysState) : l.invName[0] ? "On" : "Not found");
  if (l.invMode >= 1) lv_label_set_text_fmt(bxInv.l1, "Mode  #%s %s#", ink, invModeName(l.invMode));
  else lv_label_set_text(bxInv.l1, "");
  if (!std::isnan(l.acOutV) && l.acOutV > 50)
    lv_label_set_text_fmt(bxInv.l2, "Out  #%s %.0f V  %.0f Hz#", ink, l.acOutV, std::isnan(l.acOutHz) ? 0.0f : l.acOutHz);
  else lv_label_set_text(bxInv.l2, "");
  // the battery
  const bool low = socLow(l, s);
  const lv_color_t bc = low ? C_WARN : C_BATT;
  if (!std::isnan(l.soc)) lv_label_set_text_fmt(bxBatt.value, "%d", (int)lroundf(l.soc));
  else lv_label_set_text(bxBatt.value, "\xE2\x80\x93");
  lv_label_set_text(bxBatt.unit, "%");
  lv_obj_set_style_text_color(bxBatt.value, bc, 0);
  lv_obj_set_style_text_color(bxBatt.icon, bc, 0);
  lv_obj_set_style_bg_color(bxBatt.fill, lv_color_mix(bc, C_TILE, 60), 0);
  const int fh = std::isnan(l.soc) ? 0 : (int)lroundf(BX_BH * constrain(l.soc, 0.0f, 100.0f) / 100);
  lv_obj_set_size(bxBatt.fill, BX_CW, fh);
  lv_obj_set_pos(bxBatt.fill, -16, BX_BH - 16 - fh);  // from the box's edge, past its padding
  lv_label_set_text(bxBatt.state, l.battery > IDLE_KW ? "Charging" : l.battery < -IDLE_KW ? "Discharging" : "Idle");
  lv_obj_set_style_text_color(bxBatt.state, bc, 0);
  {
    char p[24];
    fmtPowerUnit(p, sizeof p, fabsf(l.battery));
    if (!std::isnan(l.battV)) lv_label_set_text_fmt(bxBatt.l1, "#%s %.2f V   %+.1f A   %s#", ink, l.battV, std::isnan(l.battA) ? 0.0f : l.battA, p);
    else lv_label_set_text_fmt(bxBatt.l1, "#%s %s#", ink, p);
    char t[24];
    const float tf = timeToFullMin(l);
    if (l.battery < -IDLE_KW && duration(t, sizeof t, l.ttgMin)) lv_label_set_text_fmt(bxBatt.l2, "#%s %s left#", ink, t);
    else if (duration(t, sizeof t, tf)) lv_label_set_text_fmt(bxBatt.l2, "#%s Full in %s#", ink, t);
    else lv_label_set_text(bxBatt.l2, "");
  }
  // the loads
  boxPower(bxAcLoad, l.acLoad);
  if (!std::isnan(l.acOutV) && l.acOutV > 50) lv_label_set_text_fmt(bxAcLoad.l1, "%.0f V  %.0f Hz", l.acOutV, std::isnan(l.acOutHz) ? 0.0f : l.acOutHz);
  else lv_label_set_text(bxAcLoad.l1, l.acLoad > IDLE_KW ? "In use" : "Off");
  if (d.date) lv_label_set_text_fmt(bxAcLoad.l2, "Today  #%s %.2f kWh#", ink, d.acLoad);
  else lv_label_set_text(bxAcLoad.l2, "");
  boxPower(bxDcLoad, l.dcLoad);
  lv_label_set_text(bxDcLoad.l1, std::isnan(l.dcLoad) ? "Not measured" : l.dcLoad > IDLE_KW ? "In use" : "Idle");
  if (d.date && !std::isnan(l.dcLoad)) lv_label_set_text_fmt(bxDcLoad.l2, "Today  #%s %.2f kWh#", ink, d.dcLoad);
  else lv_label_set_text(bxDcLoad.l2, "");
  // the flows: AC in -> inverter -> AC loads; inverter <-> battery; solar -> battery -> DC loads
  setFlow(fAcIn, acOn ? l.acIn : 0, C_ACIN);
  setFlow(fAcLoad, l.acLoad, C_LOAD);
  setFlow(fInvBatt, (acOn ? l.acIn : 0) - (std::isnan(l.acLoad) ? 0 : l.acLoad), C_BATT);
  setFlow(fSolar, l.solar, C_SOLAR);
  setFlow(fDc, l.dcLoad, C_DC);
  for (Flow* f : {&fAcIn, &fAcLoad, &fInvBatt, &fSolar, &fDc}) moveDots(*f, lv_tick_get());
}

// ---- Settings & info page --------------------------------------------------------
static lv_obj_t* infoRow(lv_obj_t* parent, const char* name) {
  lv_obj_t* row = plain(parent);
  lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_ver(row, 7, 0);
  lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_color(row, C_FAINT, 0);
  lv_obj_set_style_border_width(row, 1, 0);
  lv_obj_t* k = label(row, &lv_font_montserrat_20, C_MUTED, name);
  lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* v = label(row, &lv_font_montserrat_22, C_INK, "-");
  lv_obj_set_width(v, 600);
  lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
  lv_label_set_recolor(v, true);
  lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
  return v;
}

static void resetEvent(lv_event_t* e) {
  static uint32_t pressedAt = 0;
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) {
    pressedAt = millis();
  } else if (code == LV_EVENT_PRESSING && pressedAt) {
    const uint32_t held = millis() - pressedAt;
    if (held >= 5000) {
      lv_label_set_text(resetLbl, "Clearing settings...");
      lv_refr_now(nullptr);
      net::factoryReset();
    } else {
      lv_label_set_text_fmt(resetLbl, "Keep holding... %lu", (unsigned long)(5 - held / 1000));
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    pressedAt = 0;
    lv_label_set_text(resetLbl, "Reset all settings (hold 5 s)");
  }
}

// Restart: tap, then tap again within 6 s to confirm.
static void restartTap(lv_event_t*) {
  if (restartAskedAt && millis() - restartAskedAt < 6000) {
    lv_label_set_text(restartLbl, "Restarting...");
    lv_refr_now(nullptr);
    net::restart();
  } else {
    restartAskedAt = millis() | 1;
    lv_label_set_text(restartLbl, "Tap again to restart");
  }
}

// Firmware row: when a newer version is online, tap it, then tap again to install.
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

static void buildInfo(lv_obj_t* page) {
  lv_obj_t* col = plain(page);
  lv_obj_set_size(col, W - 120, BODY_H - 20);
  lv_obj_align(col, LV_ALIGN_TOP_MID, 0, 6);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_t* t = label(col, &lv_font_montserrat_28, C_INK, "Settings & info");
  lv_obj_set_style_pad_bottom(t, 6, 0);
  iAddr = infoRow(col, "Change settings on your phone");
  iWifi = infoRow(col, "Wi-Fi");
  lv_obj_t* wifiRow = lv_obj_get_parent(iWifi);
  lv_obj_add_flag(wifiRow, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(wifiRow, C_TILE, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(wifiRow, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_add_event_cb(wifiRow, [](lv_event_t*) { wifiOpen(); }, LV_EVENT_CLICKED, nullptr);
  iGx = infoRow(col, "GX device");
  iSys = infoRow(col, "System");
  iErr = infoRow(col, "Last problem");
  iUpd = infoRow(col, "Last reading");
  iVer = infoRow(col, "Firmware");
  lv_label_set_text(iVer, "VicTouch " EH_VERSION);
  lv_obj_t* verRow = lv_obj_get_parent(iVer);
  lv_obj_add_flag(verRow, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(verRow, C_TILE, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(verRow, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_add_event_cb(verRow, firmwareTap, LV_EVENT_CLICKED, nullptr);

  // quick screen settings: tap to step through the choices
  lv_obj_t* row = plain(col);
  lv_obj_set_size(row, LV_PCT(100), 76);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 14, 0);
  auto pill = [&](lv_obj_t** lbl, lv_event_cb_t cb, int w) {
    lv_obj_t* b = lv_btn_create(row);
    lv_obj_set_size(b, w, 56);
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 28, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    *lbl = label(b, &lv_font_montserrat_20, C_INK, "");
    lv_obj_center(*lbl);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    return b;
  };
  pill(&palLbl, [](lv_event_t*) { net::setPalette((uint8_t)((net::settings().palette + 1) % PALETTES)); }, 230);
  pill(&themeLbl, [](lv_event_t*) { net::setTheme((uint8_t)((net::settings().theme + 1) % 3)); }, 180);
  pill(&dimLbl, [](lv_event_t*) {
    const uint8_t cur = net::settings().dimAfterMin;
    int i = 0;
    while (i < 5 && DIM_CHOICES[i] != cur) i++;
    net::setDimAfter(DIM_CHOICES[(i + 1) % 5]);
  }, 210);
  pill(&restartLbl, restartTap, 236);
  lv_label_set_text(restartLbl, LV_SYMBOL_REFRESH "  Restart");

  // Reset all settings: smaller, on its own row, and needs a 5 s hold
  lv_obj_t* row2 = plain(col);
  lv_obj_set_size(row2, LV_PCT(100), 52);
  lv_obj_t* resetBtn = lv_btn_create(row2);
  lv_obj_set_size(resetBtn, 330, 42);
  lv_obj_set_style_bg_opa(resetBtn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(resetBtn, C_FAINT, 0);
  lv_obj_set_style_border_width(resetBtn, 1, 0);
  lv_obj_set_style_radius(resetBtn, 21, 0);
  lv_obj_set_style_shadow_width(resetBtn, 0, 0);
  lv_obj_align(resetBtn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_obj_t* sleepBtn = lv_btn_create(row2);
  lv_obj_set_size(sleepBtn, 236, 42);
  lv_obj_align(sleepBtn, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_style_bg_color(sleepBtn, C_TILE, 0);
  lv_obj_set_style_bg_color(sleepBtn, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_radius(sleepBtn, 21, 0);
  lv_obj_set_style_shadow_width(sleepBtn, 0, 0);
  sleepLbl = label(sleepBtn, &lv_font_montserrat_18, C_INK, "");
  lv_obj_center(sleepLbl);
  lv_obj_add_event_cb(sleepBtn, [](lv_event_t*) {
    const uint8_t cur = net::settings().sleepAfterMin;
    int i = 0;
    while (i < 6 && SLEEP_CHOICES[i] != cur) i++;
    net::setSleepAfter(SLEEP_CHOICES[(i + 1) % 6]);
  }, LV_EVENT_CLICKED, nullptr);
#ifndef GC_43  // the 4.3" backlight is only on or off
  // Brightness - / + (also on the Controls page): between Sleep and Reset
  lv_obj_t* br = plain(row2);
  lv_obj_set_size(br, 300, 42);
  lv_obj_align(br, LV_ALIGN_BOTTOM_LEFT, 236 + 24, 0);
  auto step = [&](const char* sym, lv_align_t al, lv_event_cb_t cb) {
    lv_obj_t* b = lv_btn_create(br);
    lv_obj_set_size(b, 56, 42);
    lv_obj_align(b, al, 0, 0);
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 21, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_center(label(b, &lv_font_montserrat_20, C_INK, sym));
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  };
  step(LV_SYMBOL_MINUS, LV_ALIGN_LEFT_MID, [](lv_event_t*) { stepBrightness(-1); });
  step(LV_SYMBOL_PLUS, LV_ALIGN_RIGHT_MID, [](lv_event_t*) { stepBrightness(+1); });
  brightLbl = label(br, &lv_font_montserrat_18, C_INK, "");
  lv_obj_center(brightLbl);
#endif
  resetLbl = label(resetBtn, &lv_font_montserrat_18, C_WARN, "Reset all settings (hold 5 s)");
  lv_obj_center(resetLbl);
  lv_obj_add_event_cb(resetBtn, resetEvent, LV_EVENT_ALL, nullptr);
}

// ---- build -----------------------------------------------------------------
void create() {
  lv_obj_t* scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C_BG, 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  buildBars(scr);
  tiles = lv_tileview_create(scr);
  lv_obj_set_size(tiles, W, BODY_H);
  lv_obj_set_pos(tiles, 0, TOP_H);
  lv_obj_set_style_bg_opa(tiles, LV_OPA_TRANSP, 0);
  lv_obj_set_scrollbar_mode(tiles, LV_SCROLLBAR_MODE_OFF);
  lv_obj_t* t[PAGES];
  for (int i = 0; i < PAGES; i++) {
    // no swiping on from History into Settings & info (a swipe back from it goes to History)
    const lv_dir_t dir = i == 0 ? (lv_dir_t)LV_DIR_RIGHT : i >= SWIPE_PAGES - 1 ? (lv_dir_t)LV_DIR_LEFT : (lv_dir_t)(LV_DIR_LEFT | LV_DIR_RIGHT);
    t[i] = lv_tileview_add_tile(tiles, i, 0, dir);
    lv_obj_set_scrollbar_mode(t[i], LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(t[i], LV_OBJ_FLAG_SCROLLABLE);
  }
  buildNow(t[P_NOW]);
  buildControls(t[P_CTRL]);
  buildBattery(t[P_BATT]);
  buildBatteries(t[P_PACKS]);
  buildSolar(t[P_SOLAR]);
  buildAc(t[P_AC]);
  buildTanks(t[P_TANKS]);
  buildSensors(t[P_SENS]);
  buildToday(t[P_TODAY]);
  buildHistory(t[P_HIST]);
  buildInfo(t[P_INFO]);
  wifiBuild(scr);  // last: it covers everything while it's open
  update();
}

static int currentPage() {  // scroll positions are real pixels
  return constrain((int)((lv_obj_get_scroll_x(tiles) + board::SCREEN_W / 2) / board::SCREEN_W), 0, PAGES - 1);
}

void rebuild() {
  const int page = currentPage();
  lv_obj_clean(lv_scr_act());
  create();
  showPage(page);
  forceFull = true;
}

void showPage(int page) { lv_obj_set_tile_id(tiles, page, 0, LV_ANIM_OFF); }
void showTanks(bool tanks) { showPage(tanks ? P_TANKS : P_SENS); }
void knob(int) {}  // no knob on the 7"

// ---- update ----------------------------------------------------------------
static void setStatus(const char* text, lv_color_t color) {
  lv_label_set_text(statusLbl, text);
  lv_obj_set_style_text_color(statusLbl, color, 0);
  lv_obj_set_style_bg_color(statusDot, color, 0);
  lv_obj_set_style_bg_color(statusPill, color, 0);
}

static void updateInfo(const Live& l, const Settings& s) {
  const std::string addr = net::address();
  lv_label_set_text(iAddr, addr.length() ? addr.c_str() : "-");
  if (net::connected()) lv_label_set_text_fmt(iWifi, "%s  #%s - tap to change#", net::ssidInUse().c_str(), hx(C_MUTED));
  else lv_label_set_text_fmt(iWifi, "%s  #%s - tap to choose#", net::apMode() ? "not connected, setup hotspot is on" : "connecting...", hx(C_MUTED));
  if (s.demo) lv_label_set_text(iGx, "Demo data (simulated)");
  else if (gxSetUp(s)) {
    const char* gx = s.link == LINK_VRM ? "VRM" : s.host.c_str();
    if (l.portal[0] && fresh(l)) lv_label_set_text_fmt(iGx, "%s  -  %s  #%s (ID %s)#", gx, victron::status().c_str(), hx(C_MUTED), l.portal);
    else lv_label_set_text_fmt(iGx, "%s  -  %s", gx, victron::status().c_str());
  }
  else lv_label_set_text(iGx, "not set up yet - use your phone");
  if (fresh(l) && (l.invName[0] || l.battName[0]))
    lv_label_set_text_fmt(iSys, "%s%s%s", l.invName, l.invName[0] && l.battName[0] ? ", " : "", l.battName);
  else lv_label_set_text(iSys, "-");
  const std::string otaProblem = ota::status().problem;
  lv_label_set_text(iErr, l.error[0] ? l.error : otaProblem.empty() ? "none" : otaProblem.c_str());
  if (l.updatedMs) lv_label_set_text_fmt(iUpd, "%lu s ago", (unsigned long)((millis() - l.updatedMs) / 1000));
  else lv_label_set_text(iUpd, "never");
  lv_label_set_text_fmt(palLbl, "Colours: %s", PALETTE_NAMES[s.palette % PALETTES]);
  if (brightLbl) lv_label_set_text_fmt(brightLbl, "Brightness %u%%", s.brightness);
  lv_label_set_text_fmt(themeLbl, "Theme: %s", THEME_NAMES[s.theme % 3]);
  if (restartAskedAt && millis() - restartAskedAt >= 6000) {
    restartAskedAt = 0;
    lv_label_set_text(restartLbl, LV_SYMBOL_REFRESH "  Restart");
  }
  if (s.dimAfterMin) lv_label_set_text_fmt(dimLbl, "Dim after %u min", s.dimAfterMin);
  else lv_label_set_text(dimLbl, "Never dims");
  if (s.sleepAfterMin) lv_label_set_text_fmt(sleepLbl, "Sleep after %u min", s.sleepAfterMin);
  else lv_label_set_text(sleepLbl, "Never sleeps");

  // firmware updates
  const ota::Status os = ota::status();
  const bool installing = os.state == ota::State::Downloading || os.state == ota::State::Writing;
  if (installing) {
    if (os.percent == 0 && os.message.length()) lv_label_set_text(iVer, os.message.c_str());
    else lv_label_set_text_fmt(iVer, "Installing update... %d%%", os.percent);
    lv_obj_set_style_text_color(iVer, C_MUTED, 0);
  } else if (os.state == ota::State::Done) {
    lv_label_set_text(iVer, "Update installed - restarting");
    lv_obj_set_style_text_color(iVer, C_GOOD, 0);
  } else if (ota::updateAvailable()) {
    if (installAskedAt && millis() - installAskedAt < 8000) lv_label_set_text_fmt(iVer, "Tap again to install %s", os.latest.c_str());
    else lv_label_set_text_fmt(iVer, "%s  -  %s available, tap to install", EH_VERSION, os.latest.c_str());
    lv_obj_set_style_text_color(iVer, C_GOOD, 0);
  } else {
    if (os.state == ota::State::Failed) lv_label_set_text(iVer, os.message.c_str());
    else if (os.state == ota::State::Checking) lv_label_set_text(iVer, "VicTouch " EH_VERSION "  -  checking for updates...");
    else if (os.latest.length()) lv_label_set_text(iVer, "VicTouch " EH_VERSION "  -  up to date (tap to check)");
    else lv_label_set_text(iVer, "VicTouch " EH_VERSION "  -  tap to check for updates");
    lv_obj_set_style_text_color(iVer, os.state == ota::State::Failed ? C_WARN : C_INK, 0);
  }
}

void update() {
  const Live l = liveGet();
  const Settings s = net::settings();
  const bool ok = fresh(l);
  char buf[96];

  // clock
  time_t now = time(nullptr);
  if (now > 1700000000) {
    struct tm t;
    localtime_r(&now, &t);
    strftime(buf, sizeof buf, "%l:%M %p", &t);
    lv_label_set_text(clockLbl, buf[0] == ' ' ? buf + 1 : buf);
    strftime(buf, sizeof buf, "%a %e %b", &t);
    lv_label_set_text(dateLbl, buf);
  } else {
    lv_label_set_text(clockLbl, "--:--");
    lv_label_set_text(dateLbl, net::connected() ? "setting clock..." : "");
  }
  lv_obj_align_to(dateLbl, clockLbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 16, -3);

  // page dots
  const int page = currentPage();
  for (int i = 0; i < SWIPE_PAGES; i++) lv_obj_set_style_bg_color(dots[i], i == page ? C_INK : C_FAINT, 0);

  // Pages with charts redraw when shown, when the history changes, and every minute.
  static int lastPage = -1;
  static uint32_t lastData = 0, lastFull = 0;
  const bool full = forceFull || page != lastPage || data::version() != lastData || millis() - lastFull > 60000;
  forceFull = false;
  if (full) lastPage = page, lastData = data::version(), lastFull = millis();
  wifiUpdate();
  if (page != P_SOLAR) chargerClose();  // a charger's page only stays open over Solar
  switch (page) {
    case P_CTRL: updateControls(l, s); break;
    case P_SENS: updateSensors(l, s); break;
    case P_BATT: updateBattery(l, full); break;
    case P_PACKS: updateBatteries(l, s); break;
    case P_SOLAR: updateSolar(l, full); break;
    case P_AC: updateAc(l, full); break;
    case P_TANKS: updateTanks(l, full); break;
    case P_TODAY: updateToday(l, full); break;
    case P_HIST: updateHistory(l, full); break;
    case P_INFO: updateInfo(l, s); break;
    default: break;
  }

  // where to change settings
  const bool online = net::connected();
  lv_label_set_text(hintLbl, online ? "" : net::address().c_str());
  lv_obj_align(hintLbl, LV_ALIGN_RIGHT_MID, -24 - SB_ALL - 18, -4);
  for (int i = 0; i < SWIPE_PAGES; i++) {
    if (online || s.demo) lv_obj_clear_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
  }
  for (int i = 0; i < N_SHORT; i++) {
    const bool on = page == SHORTCUTS[i].page || (SHORTCUTS[i].page == P_SENS && page == P_TANKS);
    lv_obj_set_style_bg_color(sbBtn[i], on ? C_FAINT : C_TILE, 0);
    lv_obj_set_style_text_color(sbIcon[i], on ? C_ACCENT : C_MUTED, 0);
    lv_obj_set_style_text_color(sbName[i], on ? C_INK : C_MUTED, 0);
  }
  if (ota::showDot()) lv_obj_clear_flag(updDot, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(updDot, LV_OBJ_FLAG_HIDDEN);

  // status line
  {
    const StatusNow st = statusNow(l, s, true);  // the short wording: the shortcut bar takes half the width
    setStatus(st.text, st.color);
  }

  // top chips: solar today, and a temperature (or the battery voltage)
  if (!ok || std::isnan(l.solarToday)) lv_label_set_text(chipSolar, "Solar today  -");
  else lv_label_set_text_fmt(chipSolar, "Solar today  #%s %.2f kWh#", hx(C_SOLAR), l.solarToday);
  if (ok && l.nTemps > 0) {
    char tt[16];
    fmtTemp(tt, sizeof tt, l.temps[0].c, s.celsius);
    lv_label_set_text_fmt(chipAside, "%s  #%s %s#", l.temps[0].name, hx(C_INK), tt);
  } else if (ok && !std::isnan(l.battV)) {
    lv_label_set_text_fmt(chipAside, "Battery  #%s %.2f V#", hx(C_BATT), l.battV);
  } else {
    lv_label_set_text(chipAside, "Battery  -");
  }

  // ---- Now page
  if (page == P_NOW) lv_obj_clear_flag(layoutBtn, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(layoutBtn, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text_fmt(layoutLbl, LV_SYMBOL_SHUFFLE "  %s", HOME_STYLE_NAMES[(s.homeStyle + 1) % HOME_STYLES]);
  updateSetup(s);
  if (s.homeStyle == 1) {
    lv_obj_add_flag(nowGauges, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(nowBoxes, LV_OBJ_FLAG_HIDDEN);
    if (page == P_NOW) updateBoxes(l, s, ok);
    return;
  }
  lv_obj_clear_flag(nowGauges, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(nowBoxes, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(cAcIn.title, acInName(l, s));
  if (!ok) {
    for (Card* c : {&cSolar, &cAcIn, &cAcLoad, &cDcLoad}) {
      lv_label_set_text(c->value, "\xE2\x80\x93");
      lv_label_set_text(c->sub, "");
      lv_label_set_text(c->today, "");
    }
    for (lv_obj_t* a : gLeft) lv_arc_set_value(a, 0);
    for (lv_obj_t* a : gRight) lv_arc_set_value(a, 0);
    for (int i = 1; i < MAX_LEFT; i++) lv_obj_add_flag(gLeft[i], LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(nPct, "\xE2\x80\x93");
    for (lv_obj_t* o : {nState, nFacts, nLeft, nInv, nTanks}) lv_label_set_text(o, "");
    return;
  }
  const bool acOn = l.acConnected || fabsf(l.acIn) > IDLE_KW;
  setCard(cSolar, l.solar);
  setCard(cAcIn, acOn ? fabsf(l.acIn) : 0);
  lv_obj_set_style_text_color(cAcIn.value, acOn ? C_ACIN : C_MUTED, 0);
  setCard(cAcLoad, l.acLoad);
  setCard(cDcLoad, l.dcLoad);
  setGauge(0, l.solar, 0.4f);
  setGauge(1, acOn ? l.acIn : 0, 1.0f);
  setGauge(2, l.acLoad, 0.6f);
  setGauge(3, l.dcLoad, 0.3f);
  // no DC measurement: no DC gauge
  std::isnan(l.dcLoad) ? lv_obj_add_flag(gRight[3], LV_OBJ_FLAG_HIDDEN) : lv_obj_clear_flag(gRight[3], LV_OBJ_FLAG_HIDDEN);

  // solar: charger state (first MPPT), or "Not generating"
  if (l.solar > IDLE_KW) {
    if (l.nMppt && l.mppt[0].state >= 0) lv_label_set_text_fmt(cSolar.sub, "%s", stateName(l.mppt[0].state));
    else lv_label_set_text(cSolar.sub, "Generating");
  } else {
    lv_label_set_text(cSolar.sub, "Not generating");
  }
  if (!acOn) lv_label_set_text(cAcIn.sub, "Not connected");
  else if (!std::isnan(l.acInV)) lv_label_set_text_fmt(cAcIn.sub, "%.0f V  %.1f A", l.acInV, std::isnan(l.acInA) ? 0.0f : l.acInA);
  else lv_label_set_text(cAcIn.sub, l.acIn < -IDLE_KW ? "Feeding back" : "Connected");
  if (!std::isnan(l.acOutV) && l.acOutV > 50) lv_label_set_text_fmt(cAcLoad.sub, "%.0f V  %.0f Hz", l.acOutV, std::isnan(l.acOutHz) ? 0.0f : l.acOutHz);
  else lv_label_set_text(cAcLoad.sub, l.acLoad > IDLE_KW ? "In use" : "Off");
  if (std::isnan(l.dcLoad)) lv_label_set_text(cDcLoad.sub, "Not measured");
  else lv_label_set_text(cDcLoad.sub, l.dcLoad > IDLE_KW ? "In use" : "Idle");
  {
    const DayRecord d = data::today();
    setToday(cSolar, d.date ? d.solar : l.solarToday);
    setToday(cAcIn, d.date ? d.acIn : NAN);
    setToday(cAcLoad, d.date ? d.acLoad : NAN);
    setToday(cDcLoad, d.date && !std::isnan(l.dcLoad) ? d.dcLoad : NAN);
  }

  // the battery: outermost gauge on the left, and the middle
  const bool low = socLow(l, s);
  const lv_color_t bc = low ? C_WARN : C_BATT;
  arcColor(gLeft[0], bc);
  if (!std::isnan(l.soc)) {
    lv_label_set_text_fmt(nPct, "%d", (int)lroundf(l.soc));
    lv_arc_set_value(gLeft[0], (int)lroundf(constrain(l.soc, 0.0f, 100.0f)));
  } else {
    lv_label_set_text(nPct, "\xE2\x80\x93");
    lv_arc_set_value(gLeft[0], 0);
  }
  lv_obj_set_style_text_color(nPct, bc, 0);
  const char* what = l.battery > IDLE_KW ? "Charging" : l.battery < -IDLE_KW ? "Discharging" : "Idle";
  lv_label_set_text(nState, what);
  lv_obj_set_style_text_color(nState, bc, 0);
  {
    char p[24];
    fmtPowerUnit(p, sizeof p, fabsf(l.battery));
    if (!std::isnan(l.battV))
      lv_label_set_text_fmt(nFacts, "%.2f V  %+.1f A  %s", l.battV, std::isnan(l.battA) ? 0.0f : l.battA, p);
    else
      lv_label_set_text(nFacts, p);
    char t[24];
    if (l.battery < -IDLE_KW && duration(t, sizeof t, l.ttgMin)) lv_label_set_text_fmt(nLeft, "%s left", t);
    else if (l.battery > IDLE_KW && duration(t, sizeof t, timeToFullMin(l))) lv_label_set_text_fmt(nLeft, "Full in %s", t);
    else lv_label_set_text(nLeft, "");
  }
  if (l.invName[0] || l.sysState >= 0)
    lv_label_set_text_fmt(nInv, "%s  #%s %s#", l.invName[0] ? l.invName : "System", hx(C_INK), stateName(l.sysState));
  else
    lv_label_set_text(nInv, "");

  // the tanks: the next gauges in on the left, and their levels under the gauge
  std::string tl;
  for (int i = 1; i < MAX_LEFT; i++) {
    const int k = i - 1;
    if (k >= l.nTanks) {
      lv_obj_add_flag(gLeft[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(gLeft[i], LV_OBJ_FLAG_HIDDEN);
    const Tank& tk = l.tanks[k];
    arcColor(gLeft[i], tankCol(tk));
    lv_arc_set_value(gLeft[i], std::isnan(tk.level) ? 0 : (int)lroundf(constrain(tk.level, 0.0f, 100.0f)));
    char b[64];
    if (std::isnan(tk.level)) snprintf(b, sizeof b, "%s%s -", tl.empty() ? "" : "    ", tk.name);
    else snprintf(b, sizeof b, "%s%s #%s %.0f%%#", tl.empty() ? "" : "    ", tk.name, hx(tankCol(tk)), tk.level);
    tl += b;
  }
  lv_label_set_text(nTanks, tl.c_str());
}

}  // namespace ui
