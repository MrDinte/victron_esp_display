// The 7" layout (1024x600; the 4.3" uses it scaled): a top bar (clock, solar today, a
// temperature or battery voltage), ten pages you swipe between, and a bottom bar (status,
// page dots, Controls, Home and Settings).
//   0 Now        power flow: solar, AC in, AC loads, DC loads around the battery, with gauges
//   1 Controls   relays and switch outputs, and this screen's settings
//   2 Battery    3 Solar    4 AC (inverter/charger and AC input)    5 Tanks    6 Sensors
//   7 Today      8 History  9 Settings & info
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

enum { P_NOW, P_CTRL, P_BATT, P_SOLAR, P_AC, P_TANKS, P_SENS, P_TODAY, P_HIST, P_INFO, PAGES };

// ---- widgets ---------------------------------------------------------------
static lv_obj_t *clockLbl, *dateLbl, *chipSolar, *chipAside;
static lv_obj_t *statusPill, *statusDot, *statusLbl, *hintLbl, *homeIcon, *ctlIcon, *setBtn, *setIcon, *updDot;
static lv_obj_t* dots[PAGES];
static lv_obj_t* tiles;

struct Node {
  lv_obj_t *gauge, *badge, *icon, *label, *value, *unit, *sub;
  float peak;  // the most it has shown since start: the gauge goes round to that
};
static Node nSolar, nAcIn, nAcLoad, nDcLoad;
static lv_obj_t *hubRing, *hubPct, *hubPctUnit, *hubPower, *hubState, *invLine;
// first-time setup: how to reach the phone page, with a QR code
static lv_obj_t *setupBox, *setupCard, *setupQr, *setupTitle, *setupSteps, *setupPick, *setupClose;

struct Link {
  lv_point_t pts[2];   // 7" pixels, for the moving dots
  lv_point_t line[2];  // the same in real pixels, for the line
  lv_obj_t *lineObj, *dot[3];
  int dir = 0;            // +1 node -> hub, -1 hub -> node, 0 idle
  uint32_t periodMs = 0;
};
static Link lSolar, lAcIn, lAcLoad, lDcLoad;

static lv_obj_t *iAddr, *iWifi, *iGx, *iSys, *iErr, *iUpd, *iVer, *resetLbl, *restartLbl, *palLbl, *themeLbl, *dimLbl, *sleepLbl;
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
  lv_obj_set_style_max_width(statusLbl, 470, 0);  // stops short of the page dots

  // page dots: tap one to jump to that page
  for (int i = 0; i < PAGES; i++) {
    dots[i] = lv_obj_create(bot);
    lv_obj_remove_style_all(dots[i]);
    lv_obj_set_size(dots[i], 14, 5);
    lv_obj_set_style_radius(dots[i], 3, 0);
    lv_obj_set_style_bg_opa(dots[i], LV_OPA_COVER, 0);
    lv_obj_align(dots[i], LV_ALIGN_RIGHT_MID, -(24 + 3 * 64 + 2 * 12 + 24) - (PAGES - 1 - i) * 20, -4);
    lv_obj_add_flag(dots[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(dots[i], 14);
    lv_obj_add_event_cb(dots[i], goPage, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  }

  // Controls, Home and Settings buttons, on every page
  auto navBtn = [&](lv_obj_t** icon, const char* sym, int page, int x) {
    lv_obj_t* b = lv_btn_create(bot);
    lv_obj_set_size(b, 64, 46);
    lv_obj_set_style_bg_color(b, C_TILE, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 23, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_ext_click_area(b, 8);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, x, -4);
    *icon = label(b, &lv_font_montserrat_22, C_MUTED, sym);
    lv_obj_center(*icon);
    lv_obj_add_event_cb(b, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)page);
    return b;
  };
  setBtn = navBtn(&setIcon, LV_SYMBOL_SETTINGS, P_INFO, -24);
  navBtn(&homeIcon, LV_SYMBOL_HOME, P_NOW, -24 - 64 - 12);
  navBtn(&ctlIcon, LV_SYMBOL_POWER, P_CTRL, -24 - 2 * (64 + 12));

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
  lv_obj_align(hintLbl, LV_ALIGN_RIGHT_MID, -24 - 3 * 64 - 2 * 12 - 18, -4);
}

// ---- Now: four parts around the battery, with moving dots -------------------
static constexpr int HUB_X = W / 2, HUB_Y = BODY_H / 2, HUB_R = 84, RING_D = 2 * HUB_R + 28;
static constexpr int BADGE_R = 50, GAUGE_D = 2 * BADGE_R + 18, NODE_DX = HUB_X - 250, NODE_DY = 135;

static void dotAnim(void* var, int32_t v) {
  Link* k = (Link*)lv_obj_get_user_data((lv_obj_t*)var);
  for (int i = 0; i < 3; i++) {
    if (k->dot[i] != var) continue;
    int t = (v + i * 333) % 1000;
    if (k->dir < 0) t = 999 - t;
    const int x = k->pts[0].x + (k->pts[1].x - k->pts[0].x) * t / 1000;
    const int y = k->pts[0].y + (k->pts[1].y - k->pts[0].y) * t / 1000;
    lv_obj_set_pos(k->dot[i], x - 5, y - 5);
  }
}

static void buildLink(lv_obj_t* parent, Link& k, int nx, int ny, lv_color_t color) {
  const float dx = HUB_X - nx, dy = HUB_Y - ny, len = sqrtf(dx * dx + dy * dy);
  const float ux = dx / len, uy = dy / len;
  k.pts[0] = {(lv_coord_t)(nx + ux * (GAUGE_D / 2 + 8)), (lv_coord_t)(ny + uy * (GAUGE_D / 2 + 8))};
  k.pts[1] = {(lv_coord_t)(HUB_X - ux * (RING_D / 2 + 10)), (lv_coord_t)(HUB_Y - uy * (RING_D / 2 + 10))};
  k.dir = 0;
  k.periodMs = 0;
  for (int i = 0; i < 2; i++) k.line[i] = {px(k.pts[i].x), px(k.pts[i].y)};
  k.lineObj = lv_line_create(parent);
  lv_line_set_points(k.lineObj, k.line, 2);
  lv_obj_set_style_line_width(k.lineObj, 4, 0);
  lv_obj_set_style_line_color(k.lineObj, C_FAINT, 0);
  lv_obj_set_style_line_rounded(k.lineObj, true, 0);
  for (int i = 0; i < 3; i++) {
    k.dot[i] = lv_obj_create(parent);
    lv_obj_remove_style_all(k.dot[i]);
    lv_obj_set_size(k.dot[i], 10, 10);
    lv_obj_set_style_radius(k.dot[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(k.dot[i], color, 0);
    lv_obj_set_style_bg_opa(k.dot[i], LV_OPA_COVER, 0);
    lv_obj_set_user_data(k.dot[i], &k);
    lv_obj_add_flag(k.dot[i], LV_OBJ_FLAG_HIDDEN);
  }
}

static void setLink(Link& k, float kw, bool intoHub) {
  const int dir = fabsf(kw) > IDLE_KW ? (intoHub ? 1 : -1) : 0;
  // faster dots for more power, but calm: ~4.5 s at a trickle down to ~1.2 s at a few kW
  uint32_t period = (uint32_t)constrain(4500.0f / (0.6f + fabsf(kw) * 1.2f), 1200.0f, 6000.0f);
  period = period / 100 * 100;
  if (dir == k.dir && (dir == 0 || period == k.periodMs)) return;
  k.dir = dir;
  k.periodMs = period;
  for (int i = 0; i < 3; i++) {
    lv_anim_del(k.dot[i], dotAnim);
    if (dir == 0) {
      lv_obj_add_flag(k.dot[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(k.dot[i], LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, k.dot[i]);
    lv_anim_set_exec_cb(&a, dotAnim);
    lv_anim_set_values(&a, 0, 999);
    lv_anim_set_time(&a, period);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
  }
}

// One part of the system, with a gauge round it (like Venus OS's round graphs). Tapping its
// icon or its numbers opens its page.
static void buildNode(lv_obj_t* parent, Node& n, int cx, int cy, bool textLeft, lv_color_t color, const char* icon, const char* name, int page) {
  n.gauge = lv_arc_create(parent);
  lv_obj_set_size(n.gauge, GAUGE_D, GAUGE_D);
  lv_obj_set_pos(n.gauge, cx - GAUGE_D / 2, cy - GAUGE_D / 2);
  lv_arc_set_rotation(n.gauge, 270);
  lv_arc_set_bg_angles(n.gauge, 0, 360);
  lv_arc_set_range(n.gauge, 0, 100);
  lv_obj_remove_style(n.gauge, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(n.gauge, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(n.gauge, 6, LV_PART_MAIN);
  lv_obj_set_style_arc_width(n.gauge, 6, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(n.gauge, C_FAINT, LV_PART_MAIN);
  lv_obj_set_style_arc_color(n.gauge, color, LV_PART_INDICATOR);
  lv_arc_set_value(n.gauge, 0);

  n.badge = lv_obj_create(parent);
  lv_obj_remove_style_all(n.badge);
  lv_obj_set_size(n.badge, BADGE_R * 2, BADGE_R * 2);
  lv_obj_set_pos(n.badge, cx - BADGE_R, cy - BADGE_R);
  lv_obj_set_style_radius(n.badge, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(n.badge, lv_color_mix(color, C_BG, 40), 0);
  lv_obj_set_style_bg_color(n.badge, lv_color_mix(color, C_BG, 90), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(n.badge, LV_OPA_COVER, 0);
  lv_obj_add_flag(n.badge, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(n.badge, 10);
  lv_obj_add_event_cb(n.badge, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)page);
  n.icon = label(n.badge, &eh_icons_44, color, icon);
  lv_obj_center(n.icon);

  lv_obj_t* box = plain(parent);
  const int bw = 186;
  lv_obj_set_size(box, bw, 140);
  const int bx = textLeft ? cx - GAUGE_D / 2 - 8 - bw : cx + GAUGE_D / 2 + 8;
  lv_obj_set_pos(box, bx, cy - 70);
  lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(box, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)page);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, textLeft ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START,
                        textLeft ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START);
  n.label = label(box, &lv_font_montserrat_20, C_MUTED, name);
  lv_obj_t* row = plain(box);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 6, 0);
  n.value = label(row, &eh_num_56, color, "\xE2\x80\x93");
  n.unit = label(row, &lv_font_montserrat_22, C_MUTED, "W");
  lv_obj_set_style_pad_bottom(n.unit, 8, 0);
  n.sub = label(box, &lv_font_montserrat_18, C_MUTED, "");
  lv_label_set_long_mode(n.sub, LV_LABEL_LONG_DOT);
  lv_obj_set_style_max_width(n.sub, bw, 0);
}

static void buildNow(lv_obj_t* page) {
  const int lx = HUB_X - NODE_DX, rx = HUB_X + NODE_DX, ty = HUB_Y - NODE_DY, by = HUB_Y + NODE_DY;
  // links first so badges draw on top of the line ends
  buildLink(page, lSolar, lx, ty, C_SOLAR);
  buildLink(page, lAcIn, lx, by, C_ACIN);
  buildLink(page, lAcLoad, rx, ty, C_LOAD);
  buildLink(page, lDcLoad, rx, by, C_DC);

  // the battery in the middle: charge ring, % and power; tap for the Battery page
  lv_obj_t* hub = lv_obj_create(page);
  lv_obj_remove_style_all(hub);
  lv_obj_set_size(hub, HUB_R * 2, HUB_R * 2);
  lv_obj_set_pos(hub, HUB_X - HUB_R, HUB_Y - HUB_R);
  lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(hub, C_TILE, 0);
  lv_obj_set_style_bg_color(hub, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);
  lv_obj_add_flag(hub, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(hub, goPage, LV_EVENT_CLICKED, (void*)(intptr_t)P_BATT);
  lv_obj_t* cap = label(hub, &lv_font_montserrat_18, C_MUTED, "Battery");
  lv_obj_align(cap, LV_ALIGN_TOP_MID, 0, 26);
  lv_obj_t* row = plain(hub);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 4, 0);
  hubPct = label(row, &eh_num_56, C_BATT, "\xE2\x80\x93");
  hubPctUnit = label(row, &lv_font_montserrat_22, C_MUTED, "%");
  lv_obj_set_style_pad_bottom(hubPctUnit, 8, 0);
  lv_obj_align(row, LV_ALIGN_CENTER, 0, 2);
  hubPower = label(hub, &lv_font_montserrat_18, C_INK, "");
  lv_obj_align(hubPower, LV_ALIGN_BOTTOM_MID, 0, -26);

  hubRing = lv_arc_create(page);
  lv_obj_set_size(hubRing, RING_D, RING_D);
  lv_obj_set_pos(hubRing, HUB_X - RING_D / 2, HUB_Y - RING_D / 2);
  lv_arc_set_rotation(hubRing, 270);
  lv_arc_set_bg_angles(hubRing, 0, 360);
  lv_arc_set_range(hubRing, 0, 100);
  lv_obj_remove_style(hubRing, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(hubRing, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(hubRing, 8, LV_PART_MAIN);
  lv_obj_set_style_arc_width(hubRing, 8, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(hubRing, C_FAINT, LV_PART_MAIN);
  lv_obj_set_style_arc_color(hubRing, C_BATT, LV_PART_INDICATOR);
  lv_arc_set_value(hubRing, 0);

  // under the battery: what it's doing; above: the inverter/charger
  hubState = label(page, &lv_font_montserrat_20, C_MUTED, "");
  lv_obj_set_width(hubState, 420);
  lv_obj_set_style_text_align(hubState, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_recolor(hubState, true);
  lv_obj_align(hubState, LV_ALIGN_TOP_MID, 0, HUB_Y + RING_D / 2 + 14);
  invLine = label(page, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(invLine, 420);
  lv_obj_set_style_text_align(invLine, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_recolor(invLine, true);
  lv_label_set_long_mode(invLine, LV_LABEL_LONG_DOT);
  lv_obj_align(invLine, LV_ALIGN_TOP_MID, 0, HUB_Y - RING_D / 2 - 34);

  buildNode(page, nSolar, lx, ty, true, C_SOLAR, ICON_SUN, "Solar", P_SOLAR);
  buildNode(page, nAcIn, lx, by, true, C_ACIN, ICON_PLUG, "AC", P_AC);
  buildNode(page, nAcLoad, rx, ty, false, C_LOAD, ICON_HOME, "AC loads", P_AC);
  buildNode(page, nDcLoad, rx, by, false, C_DC, ICON_BULB, "DC loads", P_TODAY);

  // covers the whole page; taps don't reach the page underneath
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

/** floor: the gauge's full scale until the power has been higher (kW) */
static void setNode(Node& n, float kw, float floor) {
  n.peak = fmaxf(fmaxf(n.peak, floor), std::isnan(kw) ? 0 : fabsf(kw));
  lv_arc_set_value(n.gauge, std::isnan(kw) ? 0 : (int)lroundf(100 * fabsf(kw) / n.peak));
  char v[16];
  const char* u;
  fmtPower(v, sizeof v, &u, kw);
  lv_label_set_text(n.value, std::isnan(kw) ? "\xE2\x80\x93" : v);
  lv_label_set_text(n.unit, u);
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
    const lv_dir_t dir = i == 0 ? (lv_dir_t)LV_DIR_RIGHT : i == PAGES - 1 ? (lv_dir_t)LV_DIR_LEFT : (lv_dir_t)(LV_DIR_LEFT | LV_DIR_RIGHT);
    t[i] = lv_tileview_add_tile(tiles, i, 0, dir);
    lv_obj_set_scrollbar_mode(t[i], LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(t[i], LV_OBJ_FLAG_SCROLLABLE);
  }
  buildNow(t[P_NOW]);
  buildControls(t[P_CTRL]);
  buildBattery(t[P_BATT]);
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
  lv_label_set_text(iErr, l.error[0] ? l.error : "none");
  if (l.updatedMs) lv_label_set_text_fmt(iUpd, "%lu s ago", (unsigned long)((millis() - l.updatedMs) / 1000));
  else lv_label_set_text(iUpd, "never");
  lv_label_set_text_fmt(palLbl, "Colours: %s", PALETTE_NAMES[s.palette % PALETTES]);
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
  for (int i = 0; i < PAGES; i++) lv_obj_set_style_bg_color(dots[i], i == page ? C_INK : C_FAINT, 0);

  // Pages with charts redraw when shown, when the history changes, and every minute.
  static int lastPage = -1;
  static uint32_t lastData = 0, lastFull = 0;
  const bool full = forceFull || page != lastPage || data::version() != lastData || millis() - lastFull > 60000;
  forceFull = false;
  if (full) lastPage = page, lastData = data::version(), lastFull = millis();
  wifiUpdate();
  switch (page) {
    case P_CTRL: updateControls(l, s); break;
    case P_SENS: updateSensors(l, s); break;
    case P_BATT: updateBattery(l, full); break;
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
  lv_obj_align(hintLbl, LV_ALIGN_RIGHT_MID, -24 - 3 * 64 - 2 * 12 - 18, -4);
  for (int i = 0; i < PAGES; i++) {
    if (online || s.demo) lv_obj_clear_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
  }
  lv_obj_set_style_text_color(homeIcon, page == P_NOW ? C_INK : C_MUTED, 0);
  lv_obj_set_style_text_color(ctlIcon, page == P_CTRL ? C_INK : C_MUTED, 0);
  lv_obj_set_style_text_color(setIcon, page == P_INFO ? C_INK : C_MUTED, 0);
  if (ota::showDot()) lv_obj_clear_flag(updDot, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(updDot, LV_OBJ_FLAG_HIDDEN);

  // status line
  {
    const StatusNow st = statusNow(l, s, false);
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
  updateSetup(s);
  lv_label_set_text(nAcIn.label, acInName(l, s));
  if (!ok) {
    for (Node* n : {&nSolar, &nAcIn, &nAcLoad, &nDcLoad}) {
      lv_label_set_text(n->value, "\xE2\x80\x93");
      lv_label_set_text(n->sub, "");
      lv_arc_set_value(n->gauge, 0);
    }
    lv_label_set_text(hubPct, "\xE2\x80\x93");
    lv_label_set_text(hubPower, "");
    lv_label_set_text(hubState, "");
    lv_label_set_text(invLine, "");
    lv_arc_set_value(hubRing, 0);
    for (Link* k : {&lSolar, &lAcIn, &lAcLoad, &lDcLoad}) setLink(*k, 0, true);
    return;
  }
  setNode(nSolar, l.solar, 0.4f);
  setNode(nAcIn, l.acConnected || fabsf(l.acIn) > IDLE_KW ? fabsf(l.acIn) : 0, 1.0f);
  lv_obj_set_style_text_color(nAcIn.value, l.acConnected || fabsf(l.acIn) > IDLE_KW ? C_ACIN : C_MUTED, 0);
  setNode(nAcLoad, l.acLoad, 0.6f);
  setNode(nDcLoad, l.dcLoad, 0.3f);

  // solar: charger state (first MPPT), or "Not generating"
  if (l.solar > IDLE_KW) {
    if (l.nMppt && l.mppt[0].state >= 0) lv_label_set_text_fmt(nSolar.sub, "%s", stateName(l.mppt[0].state));
    else lv_label_set_text(nSolar.sub, "Generating");
  } else {
    lv_label_set_text(nSolar.sub, "Not generating");
  }
  if (!l.acConnected && fabsf(l.acIn) <= IDLE_KW) lv_label_set_text(nAcIn.sub, "Not connected");
  else if (!std::isnan(l.acInV)) lv_label_set_text_fmt(nAcIn.sub, "%.0f V  %.1f A", l.acInV, std::isnan(l.acInA) ? 0.0f : l.acInA);
  else lv_label_set_text(nAcIn.sub, l.acIn < -IDLE_KW ? "Feeding back" : "Connected");
  if (!std::isnan(l.acOutV) && l.acOutV > 50) lv_label_set_text_fmt(nAcLoad.sub, "%.0f V  %.0f Hz", l.acOutV, std::isnan(l.acOutHz) ? 0.0f : l.acOutHz);
  else lv_label_set_text(nAcLoad.sub, l.acLoad > IDLE_KW ? "In use" : "Off");
  if (std::isnan(l.dcLoad)) lv_label_set_text(nDcLoad.sub, "Not measured");
  else lv_label_set_text(nDcLoad.sub, l.dcLoad > IDLE_KW ? "In use" : "Idle");

  // battery hub
  const bool low = socLow(l, s);
  const lv_color_t bc = low ? C_WARN : C_BATT;
  if (!std::isnan(l.soc)) {
    lv_label_set_text_fmt(hubPct, "%d", (int)lroundf(l.soc));
    lv_arc_set_value(hubRing, (int)lroundf(l.soc));
  } else {
    lv_label_set_text(hubPct, "\xE2\x80\x93");
    lv_arc_set_value(hubRing, 0);
  }
  lv_obj_set_style_text_color(hubPct, bc, 0);
  lv_obj_set_style_arc_color(hubRing, bc, LV_PART_INDICATOR);
  fmtPowerUnit(buf, sizeof buf, l.battery);
  lv_label_set_text_fmt(hubPower, "%s%s", l.battery > IDLE_KW ? "+" : l.battery < -IDLE_KW ? "-" : "", buf);
  {
    char extra[48] = "";
    char t[24];
    if (l.battery < -IDLE_KW && duration(t, sizeof t, l.ttgMin)) snprintf(extra, sizeof extra, "\n%s left", t);
    const char* what = l.battery > IDLE_KW ? "Charging" : l.battery < -IDLE_KW ? "Discharging" : "Idle";
    if (!std::isnan(l.battV))
      lv_label_set_text_fmt(hubState, "#%s %s#  %.2f V  %+.1f A%s", hx(bc), what, l.battV, std::isnan(l.battA) ? 0.0f : l.battA, extra);
    else
      lv_label_set_text_fmt(hubState, "#%s %s#%s", hx(bc), what, extra);
  }
  if (l.invName[0] || l.sysState >= 0)
    lv_label_set_text_fmt(invLine, "%s  #%s %s#", l.invName[0] ? l.invName : "System", hx(C_INK), stateName(l.sysState));
  else
    lv_label_set_text(invLine, "");

  setLink(lSolar, l.solar, true);
  setLink(lAcIn, l.acIn, l.acIn > 0);
  setLink(lAcLoad, l.acLoad, false);
  setLink(lDcLoad, std::isnan(l.dcLoad) ? 0 : l.dcLoad, false);
}

}  // namespace ui
