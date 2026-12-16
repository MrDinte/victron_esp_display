// The 7" / 4.3" pages beyond "Now": Controls, Battery, Batteries (each pack's BMS), Solar, AC
// (inverter/charger and AC input), Tanks, Sensors, Today and History.
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "ui_common.h"
#include "ui_wide.h"
#include "victron.h"
#include "ui_scale.h"  // last: scales the 7" layout for the 4.3"

namespace ui {

static const char* DASH = "\xE2\x80\x93";  // en dash: only in the eh_num_* fonts

// ---- shared bits -----------------------------------------------------------
static lv_obj_t* pageTitle(lv_obj_t* page, const char* text) {
  lv_obj_t* t = label(page, &lv_font_montserrat_28, C_INK, text);
  lv_obj_set_pos(t, 32, 8);
  return t;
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

/** A tile with a small caption and a big value + unit. Returns the value label. */
static lv_obj_t* statTile(lv_obj_t* parent, int x, int y, int w, int h, const char* caption, const lv_font_t* font, lv_color_t color,
                          const char* unit, lv_obj_t** unitOut = nullptr, lv_obj_t** capOut = nullptr) {
  lv_obj_t* t = tile(parent, x, y, w, h);
  lv_obj_t* c = label(t, &lv_font_montserrat_18, C_MUTED, caption);
  if (capOut) *capOut = c;
  lv_obj_t* row = plain(t);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_align(row, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t* v = label(row, font, color, DASH);
  lv_obj_t* u = label(row, &lv_font_montserrat_20, C_MUTED, unit);
  lv_obj_set_style_pad_bottom(u, font == &eh_num_56 ? 8 : 4, 0);
  if (unitOut) *unitOut = u;
  return v;
}

/** kWh with sensible decimals: 0.42, 3.15, 12.4, 135 */
static void setKwh(lv_obj_t* l, float v) {
  if (std::isnan(v)) lv_label_set_text(l, DASH);
  else lv_label_set_text_fmt(l, v < 10 ? "%.2f" : v < 100 ? "%.1f" : "%.0f", v);
}

/** "Name ........ value" row in a column; returns the value label. */
static lv_obj_t* factRow(lv_obj_t* col, const char* name, int h, bool line = true) {
  lv_obj_t* r = plain(col);
  lv_obj_set_size(r, LV_PCT(100), h);
  lv_obj_set_style_border_side(r, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_color(r, C_FAINT, 0);
  lv_obj_set_style_border_width(r, line ? 1 : 0, 0);
  lv_obj_t* k = label(r, &lv_font_montserrat_20, C_MUTED, name);
  lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* v = label(r, &lv_font_montserrat_22, C_INK, "-");
  lv_label_set_recolor(v, true);
  lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_user_data(r, k);  // so a caption can change
  return v;
}

/** Segmented range switch, e.g. "7 days | 30 days". */
struct Seg {
  lv_obj_t* obj;
  int value;
  const int* values;
  bool changed = true;
};

static constexpr lv_style_selector_t ITEMS_CHECKED = (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_CHECKED;

static void segEvent(lv_event_t* e) {
  Seg* s = (Seg*)lv_event_get_user_data(e);
  const uint16_t i = lv_btnmatrix_get_selected_btn(s->obj);
  if (i == LV_BTNMATRIX_BTN_NONE) return;
  s->value = s->values[i];
  s->changed = true;
}

static void makeSeg(lv_obj_t* page, Seg& s, const char** map, const int* values, int initial) {
  s.values = values;
  s.value = values[initial];
  s.obj = lv_btnmatrix_create(page);
  lv_btnmatrix_set_map(s.obj, map);
  lv_btnmatrix_set_btn_ctrl_all(s.obj, LV_BTNMATRIX_CTRL_CHECKABLE);
  lv_btnmatrix_set_one_checked(s.obj, true);
  lv_btnmatrix_set_btn_ctrl(s.obj, initial, LV_BTNMATRIX_CTRL_CHECKED);
  int n = 0;
  while (map[n][0]) n++;
  lv_obj_set_size(s.obj, 130 * n, 52);
  lv_obj_align(s.obj, LV_ALIGN_TOP_RIGHT, -28, 4);
  lv_obj_set_style_bg_color(s.obj, C_TILE, 0);
  lv_obj_set_style_border_width(s.obj, 0, 0);
  lv_obj_set_style_radius(s.obj, 26, 0);
  lv_obj_set_style_pad_all(s.obj, 4, 0);
  lv_obj_set_style_pad_gap(s.obj, 4, 0);
  lv_obj_set_style_bg_opa(s.obj, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(s.obj, 0, LV_PART_ITEMS);
  lv_obj_set_style_radius(s.obj, 22, LV_PART_ITEMS);
  lv_obj_set_style_text_color(s.obj, C_MUTED, LV_PART_ITEMS);
  lv_obj_set_style_text_font(s.obj, &lv_font_montserrat_18, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(s.obj, LV_OPA_COVER, ITEMS_CHECKED);
  lv_obj_set_style_bg_color(s.obj, C_INK, ITEMS_CHECKED);
  lv_obj_set_style_text_color(s.obj, C_BG, ITEMS_CHECKED);
  lv_obj_add_event_cb(s.obj, segEvent, LV_EVENT_VALUE_CHANGED, &s);
}

static void dayLabel(char* buf, size_t n, uint32_t daysAgo, int total) {
  const time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  t.tm_mday -= daysAgo;
  t.tm_hour = 12;
  mktime(&t);
  if (daysAgo == 0) snprintf(buf, n, "Today");
  else if (total <= 7) strftime(buf, n, "%a", &t);
  else snprintf(buf, n, "%d/%d", t.tm_mday, t.tm_mon + 1);
}

/** Bar/line chart; y-axis labels are value / ydiv printed with yfmt. */
struct ChartBox {
  lv_obj_t* chart;
  lv_obj_t* xlabels[30];
  int nx = 0;
  float ydiv = 1;
  const char* yfmt = "%.0f";
};

static void chartDrawEvent(lv_event_t* e) {
  auto* box = (ChartBox*)lv_event_get_user_data(e);
  lv_obj_draw_part_dsc_t* d = lv_event_get_draw_part_dsc(e);
  if (d->part == LV_PART_TICKS && d->id == LV_CHART_AXIS_PRIMARY_Y && d->text) lv_snprintf(d->text, d->text_length, box->yfmt, d->value / box->ydiv);
  if (d->part == LV_PART_TICKS && d->id == LV_CHART_AXIS_SECONDARY_Y && d->text) lv_snprintf(d->text, d->text_length, "%d%%", (int)d->value);
}

static void makeChart(lv_obj_t* page, ChartBox& b, lv_chart_type_t type, int x, int y, int w, int h, int xLabels) {
  b.chart = lv_chart_create(page);
  lv_obj_set_pos(b.chart, x + 90, y);  // y-axis labels are drawn in the 90 px to the left
  lv_obj_set_size(b.chart, w - 90, h);
  lv_chart_set_type(b.chart, type);
  lv_chart_set_div_line_count(b.chart, 5, 0);
  lv_obj_set_style_bg_opa(b.chart, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(b.chart, 0, 0);
  lv_obj_set_style_line_color(b.chart, C_FAINT, 0);
  lv_obj_set_style_pad_all(b.chart, 0, 0);
  lv_obj_set_style_pad_column(b.chart, type == LV_CHART_TYPE_BAR ? 4 : 0, 0);
  lv_obj_set_style_text_color(b.chart, C_MUTED, LV_PART_TICKS);
  lv_obj_set_style_text_font(b.chart, &lv_font_montserrat_16, LV_PART_TICKS);
  lv_obj_set_style_line_color(b.chart, C_FAINT, LV_PART_TICKS);
  lv_chart_set_axis_tick(b.chart, LV_CHART_AXIS_PRIMARY_Y, 0, 0, 6, 1, true, 90);
  lv_obj_set_style_radius(b.chart, 3, LV_PART_ITEMS);
  lv_obj_set_style_size(b.chart, 0, LV_PART_INDICATOR);  // no point markers on lines
  lv_obj_set_style_line_width(b.chart, 3, LV_PART_ITEMS);
  lv_obj_add_event_cb(b.chart, chartDrawEvent, LV_EVENT_DRAW_PART_BEGIN, &b);
  b.nx = xLabels;
  for (int i = 0; i < xLabels; i++) {
    b.xlabels[i] = label(page, &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_set_style_text_align(b.xlabels[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(b.xlabels[i], 80);
  }
}

/** Labels under the chart: one per point of a bar chart (centred on its group of bars, the way
 *  LVGL places them), or spread evenly under a line chart. */
static void placeXLabels(ChartBox& b, int count, const char* const* texts) {
  // real pixels here: read back from LVGL, and set with (lv_obj_set_pos), which isn't scaled
  const lv_coord_t x0 = lv_obj_get_x(b.chart), w = lv_obj_get_width(b.chart) - lv_obj_get_style_pad_right(b.chart, 0);
  const lv_coord_t y = lv_obj_get_y(b.chart) + lv_obj_get_height(b.chart) + px(6);
  const bool bars = lv_chart_get_type(b.chart) == LV_CHART_TYPE_BAR && count > 1;
  const int gap = lv_obj_get_style_pad_column(b.chart, LV_PART_MAIN);
  const int blockW = bars ? (w - (count - 1) * gap) / count : 0;
  for (int i = 0; i < b.nx; i++) {
    if (i >= count || !texts[i] || !texts[i][0]) {
      lv_obj_add_flag(b.xlabels[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(b.xlabels[i], LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(b.xlabels[i], texts[i]);
    const int cx = bars ? (w - blockW) * i / (count - 1) + blockW / 2 : (int)((i + 0.5f) * w / count);
    (lv_obj_set_pos)(b.xlabels[i], x0 + cx - px(40), y);
  }
}

static int niceMax(float v, const int* steps, int n) {
  for (int i = 0; i < n; i++)
    if (steps[i] >= v) return steps[i];
  return steps[n - 1];
}

// ============================================================================
// Battery: an upright battery that fills with the charge, and the details
// ============================================================================
static constexpr int BATT_W = 170, BATT_H = 290, BATT_CAP_W = 70, BATT_CAP_H = 20, BATT_BORDER = 8, BATT_PAD = 8;
static constexpr int BATT_INNER_H = BATT_H - 2 * (BATT_BORDER + BATT_PAD);
static lv_obj_t *bBody, *bCap, *bFill, *bBolt, *bPct, *bState, *bName;
static lv_obj_t *bV, *bA, *bW, *bTtg, *bUsed, *bTemp, *bToday, *bRange;

void buildBattery(lv_obj_t* page) {
  const int bx = 64, by = (BODY_H - BATT_H - BATT_CAP_H) / 2 + BATT_CAP_H;
  bCap = plain(page);
  lv_obj_set_size(bCap, BATT_CAP_W, BATT_CAP_H + 10);
  lv_obj_set_pos(bCap, bx + (BATT_W - BATT_CAP_W) / 2, by - BATT_CAP_H);
  lv_obj_set_style_radius(bCap, 8, 0);
  lv_obj_set_style_bg_color(bCap, C_FAINT, 0);
  lv_obj_set_style_bg_opa(bCap, LV_OPA_COVER, 0);

  bBody = plain(page);
  lv_obj_set_size(bBody, BATT_W, BATT_H);
  lv_obj_set_pos(bBody, bx, by);
  lv_obj_set_style_radius(bBody, 28, 0);
  lv_obj_set_style_bg_color(bBody, C_BG, 0);
  lv_obj_set_style_bg_opa(bBody, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(bBody, C_FAINT, 0);
  lv_obj_set_style_border_width(bBody, BATT_BORDER, 0);
  lv_obj_set_style_pad_all(bBody, BATT_PAD, 0);

  bFill = plain(bBody);
  lv_obj_set_size(bFill, LV_PCT(100), 0);
  lv_obj_align(bFill, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_radius(bFill, 14, 0);
  lv_obj_set_style_bg_color(bFill, C_BATT, 0);
  lv_obj_set_style_bg_opa(bFill, LV_OPA_COVER, 0);

  bBolt = label(bBody, &eh_icons_44, C_BG, ICON_BOLT);
  lv_obj_center(bBolt);
  lv_obj_add_flag(bBolt, LV_OBJ_FLAG_HIDDEN);

  const int tx = bx + BATT_W + 26;
  bName = label(page, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(bName, 220);
  lv_label_set_long_mode(bName, LV_LABEL_LONG_DOT);
  lv_obj_set_pos(bName, tx + 4, BODY_H / 2 - 104);
  lv_obj_t* row = plain(page);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  bPct = label(row, &eh_num_76, C_INK, DASH);
  lv_obj_t* u = label(row, &lv_font_montserrat_28, C_MUTED, "%");
  lv_obj_set_style_pad_bottom(u, 12, 0);
  lv_obj_set_pos(row, tx, BODY_H / 2 - 78);
  bState = label(page, &lv_font_montserrat_20, C_BATT, "");
  lv_obj_set_width(bState, 220);
  lv_label_set_long_mode(bState, LV_LABEL_LONG_WRAP);
  lv_obj_set_pos(bState, tx + 4, BODY_H / 2 + 14);

  lv_obj_t* col = plain(page);
  lv_obj_set_pos(col, 500, 12);
  lv_obj_set_size(col, W - 500 - 40, BODY_H - 24);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  bV = factRow(col, "Voltage", 55);
  bA = factRow(col, "Current", 55);
  bW = factRow(col, "Power", 55);
  bTtg = factRow(col, "Time to go", 55);
  bUsed = factRow(col, "Used since full", 55);
  bTemp = factRow(col, "Temperature", 55);
  bToday = factRow(col, "Today in / out", 55);
  bRange = factRow(col, "Today lowest / highest", 55, false);
}

void updateBattery(const Live& l, bool) {
  const Settings s = net::settings();
  char b[48];
  lv_label_set_text(bName, l.battName);
  if (!fresh(l) || std::isnan(l.soc)) {
    lv_label_set_text(bPct, DASH);
    lv_obj_set_height(bFill, 0);
    lv_obj_add_flag(bBolt, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(bState, fresh(l) ? "No battery monitor" : "");
    for (lv_obj_t* f : {bV, bA, bW, bTtg, bUsed, bTemp, bToday, bRange}) lv_label_set_text(f, "-");
    if (!fresh(l)) return;
  } else {
    const int soc = (int)lroundf(l.soc);
    const bool low = socLow(l, s);
    lv_label_set_text_fmt(bPct, "%d", soc);
    const int fillH = soc <= 0 ? 0 : std::max(10, BATT_INNER_H * std::min(soc, 100) / 100);
    lv_obj_set_height(bFill, fillH);
    lv_obj_set_style_bg_color(bFill, low ? C_WARN : C_BATT, 0);
    lv_obj_set_style_border_color(bBody, low ? lv_color_mix(C_WARN, C_FAINT, 110) : C_FAINT, 0);
    lv_obj_set_style_bg_color(bCap, low ? lv_color_mix(C_WARN, C_FAINT, 110) : C_FAINT, 0);
    if (l.battery > IDLE_KW) {
      lv_obj_clear_flag(bBolt, LV_OBJ_FLAG_HIDDEN);
      const bool inside = fillH >= 80;
      lv_obj_set_style_text_color(bBolt, inside ? C_BG : (low ? C_WARN : C_BATT), 0);
      lv_obj_align_to(bBolt, bFill, inside ? LV_ALIGN_CENTER : LV_ALIGN_OUT_TOP_MID, 0, inside ? 0 : -10);
    } else {
      lv_obj_add_flag(bBolt, LV_OBJ_FLAG_HIDDEN);
    }
    fmtPowerUnit(b, sizeof b, l.battery);
    const char* st = l.sysState >= 3 && l.sysState <= 7 ? stateName(l.sysState) : nullptr;  // Bulk, Absorption, Float...
    if (l.battery > IDLE_KW) lv_label_set_text_fmt(bState, "Charging%s%s\n%s", st ? " - " : "", st ? st : "", b);
    else if (l.battery < -IDLE_KW) lv_label_set_text_fmt(bState, "Discharging\n%s", b);
    else lv_label_set_text(bState, soc >= 99 ? "Full" : "Idle");
    lv_obj_set_style_text_color(bState, low ? C_WARN : C_BATT, 0);
  }
  if (!std::isnan(l.battV)) lv_label_set_text_fmt(bV, "%.2f V", l.battV);
  if (!std::isnan(l.battA)) lv_label_set_text_fmt(bA, "%+.1f A", l.battA);
  fmtPowerUnit(b, sizeof b, l.battery);
  lv_label_set_text_fmt(bW, "%s%s", l.battery < -IDLE_KW ? "-" : "", b);
  char t[24];
  if (l.battery < -IDLE_KW && duration(t, sizeof t, l.ttgMin)) lv_label_set_text(bTtg, t);
  else if (l.battery > IDLE_KW && duration(t, sizeof t, timeToFullMin(l))) lv_label_set_text_fmt(bTtg, "full in about %s", t);
  else lv_label_set_text(bTtg, l.battery > IDLE_KW ? "charging" : "-");
  if (!std::isnan(l.consumedAh)) {
    if (!std::isnan(l.capacityAh) && l.capacityAh > 0) lv_label_set_text_fmt(bUsed, "%.1f Ah  #%s of %.0f Ah#", fabsf(l.consumedAh), hx(C_MUTED), l.capacityAh);
    else lv_label_set_text_fmt(bUsed, "%.1f Ah", fabsf(l.consumedAh));
  }
  fmtTemp(t, sizeof t, l.battTemp, s.celsius);
  lv_label_set_text(bTemp, t);
  const DayRecord d = data::today();
  if (d.date) {
    lv_label_set_text_fmt(bToday, "%.2f / %.2f kWh", d.chg, d.dis);
    if (d.socMax >= 0) lv_label_set_text_fmt(bRange, "%.0f%% / %.0f%%", d.socMin, d.socMax);
  }
}

// ============================================================================
// Solar: now, today, yesterday, each charger, and the last 14 days stacked by charger
// (owner, 2026-12-16: "can you get the solar history per controller on the screen?")
// ============================================================================
static constexpr int MP_ROWS = MAX_MPPT;
static lv_obj_t *sNow, *sNowUnit, *sToday, *sYday, *sNone, *sHead;
static lv_obj_t *sRow[MP_ROWS], *sKey[MP_ROWS], *sName[MP_ROWS], *sState[MP_ROWS], *sPv[MP_ROWS], *sPow[MP_ROWS], *sDay[MP_ROWS], *sMore[MP_ROWS];
static void chargerOpen(int i);
static void buildCharger(lv_obj_t* page);
static void updateCharger(const Live& l);
// the chart: a column a day, a block per charger
static lv_obj_t *sChart, *sChartTitle, *sChartTotal, *sSeg[SOLAR_DAYS][MP_ROWS], *sVal[SOLAR_DAYS], *sDayName[SOLAR_DAYS];
static int sLayout = -1;

/** Each charger's colour in the chart (and the key in its row): shades of the solar colour. */
static lv_color_t chargerColor(int i) {
  switch (i) {
    case 0: return C_SOLAR;
    case 1: return lv_color_mix(C_SOLAR, C_BG, 150);
    case 2: return lv_color_mix(lv_color_white(), C_SOLAR, 120);
    default: return lv_color_mix(C_SOLAR, C_BG, 90);
  }
}

/** A short tile: caption on the left, value on the right. Returns the value label. */
static lv_obj_t* lineTile(lv_obj_t* page, int x, int y, int w, const char* caption, lv_color_t color, const char* unit,
                          lv_obj_t** unitOut = nullptr) {
  lv_obj_t* t = tile(page, x, y, w, 76);
  lv_obj_set_style_pad_ver(t, 0, 0);
  lv_obj_align(label(t, &lv_font_montserrat_18, C_MUTED, caption), LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* row = plain(t);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_align(row, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_t* v = label(row, &eh_num_56, color, DASH);
  lv_obj_t* u = label(row, &lv_font_montserrat_20, C_MUTED, unit);
  lv_obj_set_style_pad_bottom(u, 8, 0);
  if (unitOut) *unitOut = u;
  return v;
}

void buildSolar(lv_obj_t* page) {
  pageTitle(page, "Solar");
  const int tw = (W - 64 - 2 * 16) / 3;
  sNow = lineTile(page, 32, 52, tw, "Now", C_SOLAR, "W", &sNowUnit);
  sToday = lineTile(page, 32 + tw + 16, 52, tw, "Today", C_SOLAR, "kWh");
  sYday = lineTile(page, 32 + 2 * (tw + 16), 52, tw, "Yesterday", C_INK, "kWh");

  // table of chargers: name, state, panel voltage, power, today
  sHead = plain(page);
  lv_obj_set_pos(sHead, 32, 138);
  lv_obj_set_size(sHead, W - 64, 28);
  static const char* H[] = {"Charger", "State", "Panels", "Power", "Today"};
  static const int X[] = {0, 380, 560, 700, 820};
  for (int i = 0; i < 5; i++) lv_obj_set_pos(label(sHead, &lv_font_montserrat_16, C_MUTED, H[i]), X[i] + (i == 0 ? 26 : 0), 4);
  for (int r = 0; r < MP_ROWS; r++) {
    sRow[r] = plain(page);
    lv_obj_set_size(sRow[r], W - 64, 42);
    lv_obj_set_style_border_side(sRow[r], LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(sRow[r], C_FAINT, 0);
    lv_obj_set_style_border_width(sRow[r], 1, 0);
    auto cell = [&](int x, int w, const lv_font_t* f, lv_color_t c) {
      lv_obj_t* l = label(sRow[r], f, c, "-");
      lv_obj_set_width(l, w);
      lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
      lv_obj_align(l, LV_ALIGN_LEFT_MID, x, 0);
      return l;
    };
    sKey[r] = plain(sRow[r]);  // its colour in the chart
    lv_obj_set_size(sKey[r], 14, 14);
    lv_obj_set_style_radius(sKey[r], 3, 0);
    lv_obj_set_style_bg_opa(sKey[r], LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(sKey[r], chargerColor(r), 0);
    lv_obj_align(sKey[r], LV_ALIGN_LEFT_MID, 2, 0);
    sName[r] = cell(X[0] + 26, 334, &lv_font_montserrat_22, C_INK);
    sState[r] = cell(X[1], 170, &lv_font_montserrat_20, C_MUTED);
    sPv[r] = cell(X[2], 130, &lv_font_montserrat_20, C_MUTED);
    sPow[r] = cell(X[3], 130, &lv_font_montserrat_22, C_SOLAR);
    sDay[r] = cell(X[4], 110, &lv_font_montserrat_22, C_INK);
    // tap a charger for its own page
    sMore[r] = label(sRow[r], &lv_font_montserrat_18, C_MUTED, LV_SYMBOL_RIGHT);
    lv_obj_align(sMore[r], LV_ALIGN_RIGHT_MID, -4, 0);
    lv_obj_add_flag(sRow[r], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(sRow[r], C_TILE, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(sRow[r], LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(sRow[r], [](lv_event_t* e) { chargerOpen((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED,
                        (void*)(intptr_t)r);
  }
  sNone = label(page, &lv_font_montserrat_20, C_MUTED, "No solar chargers found on the GX device.");
  lv_obj_set_pos(sNone, 32, 190);

  // the last 14 days: placed under the rows in layoutSolar()
  sChart = plain(page);
  sChartTitle = label(sChart, &lv_font_montserrat_18, C_INK, "Last 14 days");
  lv_obj_set_pos(sChartTitle, 0, 0);
  sChartTotal = label(sChart, &lv_font_montserrat_16, C_MUTED, "");
  lv_label_set_recolor(sChartTotal, true);
  lv_obj_align(sChartTotal, LV_ALIGN_TOP_RIGHT, 0, 2);
  for (int d = 0; d < SOLAR_DAYS; d++) {
    for (int i = 0; i < MP_ROWS; i++) {
      lv_obj_t* g = sSeg[d][i] = plain(sChart);
      lv_obj_set_style_radius(g, 3, 0);
      lv_obj_set_style_bg_opa(g, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(g, chargerColor(i), 0);
    }
    sVal[d] = label(sChart, &lv_font_montserrat_14, C_MUTED, "");
    lv_obj_set_style_text_align(sVal[d], LV_TEXT_ALIGN_CENTER, 0);
    sDayName[d] = label(sChart, &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_set_style_text_align(sDayName[d], LV_TEXT_ALIGN_CENTER, 0);
  }
  buildCharger(page);  // last: it covers the page while open
}

// chart geometry, in 7" pixels: set by layoutSolar() for the number of chargers
static int sChartH = 0;
static constexpr int SC_TITLE = 30, SC_DAYS = 24, SC_VAL = 18;  // title line, day names, a value over its bar
static constexpr int SC_PITCH = (1024 - 64) / SOLAR_DAYS;      // a day's column

static void layoutSolar(int n) {
  if (n == sLayout) return;
  sLayout = n;
  const int rowH = n <= 2 ? 44 : 36;
  for (int r = 0; r < MP_ROWS; r++) {
    lv_obj_set_pos(sRow[r], 32, 168 + r * rowH);
    lv_obj_set_height(sRow[r], rowH - 2);
  }
  const int y = 168 + (n ? n : 1) * rowH + 14;
  lv_obj_set_pos(sChart, 32, y);
  sChartH = BODY_H - 12 - y;
  lv_obj_set_size(sChart, W - 64, sChartH);
  for (int d = 0; d < SOLAR_DAYS; d++) {
    const int x = (SOLAR_DAYS - 1 - d) * SC_PITCH;  // today on the right
    lv_obj_set_width(sVal[d], SC_PITCH);
    lv_obj_set_width(sDayName[d], SC_PITCH);
    lv_obj_set_pos(sDayName[d], x, sChartH - SC_DAYS + 4);
  }
}

void updateSolar(const Live& l, bool) {
  updateCharger(l);
  const bool ok = fresh(l);
  char v[16];
  const char* u;
  fmtPower(v, sizeof v, &u, l.solar);
  lv_label_set_text(sNow, ok ? v : DASH);
  lv_label_set_text(sNowUnit, u);
  setKwh(sToday, ok ? l.solarToday : NAN);
  setKwh(sYday, ok ? l.solarYesterday : NAN);
  const int n = ok ? l.nMppt : 0;
  layoutSolar(n);
  for (int r = 0; r < MP_ROWS; r++) {
    if (r >= n) {
      lv_obj_add_flag(sRow[r], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(sRow[r], LV_OBJ_FLAG_HIDDEN);
    const SolarCharger& c = l.mppt[r];
    lv_label_set_text(sName[r], c.name);
    lv_label_set_text(sState[r], c.state >= 0 ? stateName(c.state) : "-");
    if (!std::isnan(c.pvV)) lv_label_set_text_fmt(sPv[r], "%.1f V", c.pvV);
    else lv_label_set_text(sPv[r], "-");
    char b[20];
    fmtPowerUnit(b, sizeof b, c.kw);
    lv_label_set_text(sPow[r], std::isnan(c.kw) ? "-" : b);
    if (!std::isnan(c.todayKWh)) lv_label_set_text_fmt(sDay[r], "%.2f kWh", c.todayKWh);
    else lv_label_set_text(sDay[r], "-");
    c.pvInverter ? lv_obj_add_flag(sMore[r], LV_OBJ_FLAG_HIDDEN) : lv_obj_clear_flag(sMore[r], LV_OBJ_FLAG_HIDDEN);
    c.pvInverter ? lv_obj_clear_flag(sRow[r], LV_OBJ_FLAG_CLICKABLE) : lv_obj_add_flag(sRow[r], LV_OBJ_FLAG_CLICKABLE);
  }
  if (ok && n == 0) lv_obj_clear_flag(sNone, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(sNone, LV_OBJ_FLAG_HIDDEN);

  // the chart: only when a charger tells its history
  float day[SOLAR_DAYS], peak = 0, total = 0;
  int known = 0;
  for (int d = 0; d < SOLAR_DAYS; d++) {
    day[d] = NAN;
    for (int i = 0; i < n; i++)
      if (!std::isnan(l.mppt[i].days[d])) day[d] = (std::isnan(day[d]) ? 0 : day[d]) + l.mppt[i].days[d];
    if (!std::isnan(day[d])) peak = fmaxf(peak, day[d]), total += day[d], known++;
  }
  if (known < 2) {
    lv_obj_add_flag(sChart, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_clear_flag(sChart, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text_fmt(sChartTotal, "#%s %.1f kWh# in %d days  -  about #%s %.1f kWh# a day", hx(C_INK), total, known, hx(C_INK),
                        total / known);
  const int barTop = SC_TITLE + SC_VAL, barH = sChartH - barTop - SC_DAYS, barW = SC_PITCH - 22;
  peak = fmaxf(peak, 0.1f);
  for (int d = 0; d < SOLAR_DAYS; d++) {
    const int x = (SOLAR_DAYS - 1 - d) * SC_PITCH;
    char name[24];
    dayLabel(name, sizeof name, d, 7);
    lv_label_set_text(sDayName[d], name);
    lv_obj_set_style_text_color(sDayName[d], d == 0 ? C_INK : C_MUTED, 0);
    int y = barTop + barH;  // stack from the bottom up
    for (int i = 0; i < MP_ROWS; i++) {
      const float k = i < n ? l.mppt[i].days[d] : NAN;
      const int h = std::isnan(k) ? 0 : (int)lroundf(k / peak * barH);
      if (h < 2) {
        lv_obj_add_flag(sSeg[d][i], LV_OBJ_FLAG_HIDDEN);
        continue;
      }
      lv_obj_clear_flag(sSeg[d][i], LV_OBJ_FLAG_HIDDEN);
      y -= h;
      lv_obj_set_pos(sSeg[d][i], x + (SC_PITCH - barW) / 2, y);
      lv_obj_set_size(sSeg[d][i], barW, h - 2);  // a thin gap between chargers
    }
    if (std::isnan(day[d])) lv_label_set_text(sVal[d], "");
    else lv_label_set_text_fmt(sVal[d], day[d] < 10 ? "%.1f" : "%.0f", day[d]);
    lv_obj_set_pos(sVal[d], x, y - SC_VAL);
  }
}

// ---- a charger's own page (owner, 2026-12-17: "can you get any information off the mppt like temp etc?") ----
// It covers the Solar page while open; Back, or leaving the page, closes it.
static lv_obj_t *cdPage, *cdName, *cdState;
static lv_obj_t *cdPv, *cdPvU, *cdPvLine, *cdBat, *cdBatLine, *cdDay, *cdDayLine;
static lv_obj_t *cdStageKey, *cdStage[3], *cdLoad, *cdTotal, *cdStatus;
static int cdOpen = -1;

static void chargerOpen(int i) {
  cdOpen = i;
  if (!cdPage) return;
  i >= 0 ? lv_obj_clear_flag(cdPage, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(cdPage, LV_OBJ_FLAG_HIDDEN);
}

void chargerClose() {
  if (cdOpen >= 0) chargerOpen(-1);
}

/** A tile with a caption, a big value + unit and a line or two under it. */
static lv_obj_t* cdTile(lv_obj_t* p, int x, int y, int w, int h, const char* caption, lv_color_t color, const char* unit,
                        lv_obj_t** unitOut, lv_obj_t** lineOut) {
  lv_obj_t* t = tile(p, x, y, w, h);
  label(t, &lv_font_montserrat_18, C_MUTED, caption);
  lv_obj_t* row = plain(t);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_set_pos(row, 0, 28);
  lv_obj_t* v = label(row, &eh_num_56, color, DASH);
  lv_obj_t* u = label(row, &lv_font_montserrat_20, C_MUTED, unit);
  lv_obj_set_style_pad_bottom(u, 8, 0);
  if (unitOut) *unitOut = u;
  *lineOut = label(t, &lv_font_montserrat_18, C_INK, "");
  lv_label_set_recolor(*lineOut, true);
  lv_obj_set_width(*lineOut, w - 32);
  lv_obj_align(*lineOut, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  return v;
}

/** A small tile: caption, and a value under it. */
static lv_obj_t* cdSmall(lv_obj_t* p, int x, int y, int w, int h, const char* caption) {
  lv_obj_t* t = tile(p, x, y, w, h);
  label(t, &lv_font_montserrat_18, C_MUTED, caption);
  lv_obj_t* v = label(t, &lv_font_montserrat_24, C_INK, DASH);
  lv_obj_set_width(v, w - 32);
  lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
  lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  return v;
}

static lv_color_t stageColor(int k) { return k == 0 ? C_SOLAR : k == 1 ? C_ACCENT : C_GOOD; }

static void buildCharger(lv_obj_t* page) {
  cdPage = plain(page);
  lv_obj_set_size(cdPage, W, BODY_H);
  lv_obj_set_style_bg_color(cdPage, C_BG, 0);
  lv_obj_set_style_bg_opa(cdPage, LV_OPA_COVER, 0);
  lv_obj_add_flag(cdPage, LV_OBJ_FLAG_CLICKABLE);  // taps stop here
  // Back to the Solar page, the charger's name, its state
  lv_obj_t* back = lv_btn_create(cdPage);
  lv_obj_set_size(back, 140, 48);
  lv_obj_set_pos(back, 32, 6);
  lv_obj_set_style_radius(back, 24, 0);
  lv_obj_set_style_bg_color(back, C_TILE, 0);
  lv_obj_set_style_bg_color(back, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(back, 0, 0);
  lv_obj_center(label(back, &lv_font_montserrat_20, C_INK, LV_SYMBOL_LEFT "  Solar"));
  lv_obj_add_event_cb(back, [](lv_event_t*) { chargerOpen(-1); }, LV_EVENT_CLICKED, nullptr);
  cdName = label(cdPage, &lv_font_montserrat_28, C_INK, "");
  lv_obj_set_width(cdName, 440);
  lv_label_set_long_mode(cdName, LV_LABEL_LONG_DOT);
  lv_obj_set_pos(cdName, 192, 14);
  cdState = label(cdPage, &lv_font_montserrat_20, C_MUTED, "");
  lv_label_set_recolor(cdState, true);
  lv_obj_align(cdState, LV_ALIGN_TOP_RIGHT, -32, 20);

  const int tw = (W - 64 - 2 * 16) / 3, y1 = 70, h1 = 172;
  cdPv = cdTile(cdPage, 32, y1, tw, h1, "Panels", C_SOLAR, "W", &cdPvU, &cdPvLine);
  cdBat = cdTile(cdPage, 32 + tw + 16, y1, tw, h1, "Into the battery", C_BATT, "A", nullptr, &cdBatLine);
  cdDay = cdTile(cdPage, 32 + 2 * (tw + 16), y1, tw, h1, "Made today", C_SOLAR, "kWh", nullptr, &cdDayLine);

  // how long it spent in each charge stage today, as one bar
  lv_obj_t* st = tile(cdPage, 32, y1 + h1 + 14, W - 64, 92);
  label(st, &lv_font_montserrat_18, C_MUTED, "Charge stages today");
  cdStageKey = label(st, &lv_font_montserrat_18, C_INK, "");
  lv_label_set_recolor(cdStageKey, true);
  lv_obj_align(cdStageKey, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_t* bar = plain(st);
  lv_obj_set_size(bar, W - 64 - 32, 18);
  lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_style_radius(bar, 9, 0);
  lv_obj_set_style_clip_corner(bar, true, 0);
  lv_obj_set_style_bg_color(bar, C_FAINT, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  for (int k = 0; k < 3; k++) {
    cdStage[k] = plain(bar);
    lv_obj_set_size(cdStage[k], 0, LV_PCT(100));
    lv_obj_set_style_bg_color(cdStage[k], stageColor(k), 0);
    lv_obj_set_style_bg_opa(cdStage[k], LV_OPA_COVER, 0);
  }

  const int y3 = y1 + h1 + 14 + 92 + 14, h3 = BODY_H - 12 - y3;
  cdLoad = cdSmall(cdPage, 32, y3, tw, h3, "Load output");
  cdTotal = cdSmall(cdPage, 32 + tw + 16, y3, tw, h3, "Made since new");
  cdStatus = cdSmall(cdPage, 32 + 2 * (tw + 16), y3, tw, h3, "Problems");
  chargerOpen(-1);
}

/** Minutes as "3 h 06" or "45 min". */
static void fmtMinutes(char* b, size_t n, float m) {
  if (std::isnan(m)) snprintf(b, n, "-");
  else if (m < 60) snprintf(b, n, "%d min", (int)m);
  else snprintf(b, n, "%d h %02d", (int)m / 60, (int)m % 60);
}

static void updateCharger(const Live& l) {
  if (cdOpen < 0) return;
  const bool ok = fresh(l);
  if (cdOpen >= l.nMppt || l.mppt[cdOpen].pvInverter) {
    if (ok) chargerOpen(-1);
    return;
  }
  const SolarCharger& c = l.mppt[cdOpen];
  char b[96], v[16];
  const char* u;
  lv_label_set_text(cdName, c.name);
  static const char* const MPP[] = {"off", "limited", "tracking the panels"};
  if (c.state >= 0 && c.mpp >= 0 && c.mpp <= 2)
    lv_label_set_text_fmt(cdState, "#%s %s#  -  %s", hx(C_SOLAR), stateName(c.state), MPP[c.mpp]);
  else lv_label_set_text_fmt(cdState, "#%s %s#", hx(C_SOLAR), c.state >= 0 ? stateName(c.state) : "");

  // panels: power, voltage, current (or each input on a charger with several)
  fmtPower(v, sizeof v, &u, c.kw);
  lv_label_set_text(cdPv, ok && !std::isnan(c.kw) ? v : DASH);
  lv_label_set_text(cdPvU, u);
  if (c.trackers > 1) {
    b[0] = 0;
    for (int k = 0; k < c.trackers && k < 2; k++)
      snprintf(b + strlen(b), sizeof b - strlen(b), "%s%d:  %.1f V  %.0f W", k ? "\n" : "", k + 1, c.trkV[k], c.trkW[k]);
    lv_label_set_text(cdPvLine, b);
  } else if (!std::isnan(c.pvV) && c.pvV > 5 && !std::isnan(c.kw)) {
    lv_label_set_text_fmt(cdPvLine, "%.1f V  -  %.1f A", c.pvV, c.kw * 1000 / c.pvV);
  } else {
    lv_label_set_text(cdPvLine, std::isnan(c.pvV) ? "" : (snprintf(b, sizeof b, "%.1f V", c.pvV), b));
  }

  // into the battery: amps, volts, the day's range and the battery temperature when it has a sensor
  if (ok && !std::isnan(c.battA)) lv_label_set_text_fmt(cdBat, "%.1f", c.battA);
  else lv_label_set_text(cdBat, DASH);
  b[0] = 0;
  if (!std::isnan(c.battV)) snprintf(b, sizeof b, "%.2f V now", c.battV);
  if (!std::isnan(c.tempC)) {
    char t[16];
    fmtTemp(t, sizeof t, c.tempC, net::settings().celsius);
    snprintf(b + strlen(b), sizeof b - strlen(b), "%sbattery %s", b[0] ? "  -  " : "", t);
  }
  if (!std::isnan(c.minBattV) && !std::isnan(c.maxBattV))
    snprintf(b + strlen(b), sizeof b - strlen(b), "%sToday %.2f - %.2f V", b[0] ? "\n" : "", c.minBattV, c.maxBattV);
  lv_label_set_text(cdBatLine, b);

  // today: yield, the best power and the highest panel voltage
  setKwh(cdDay, c.todayKWh);
  b[0] = 0;
  if (!std::isnan(c.maxW)) snprintf(b, sizeof b, "Best %.0f W", c.maxW);
  if (!std::isnan(c.maxPvV)) snprintf(b + strlen(b), sizeof b - strlen(b), "%sPanels up to %.1f V", b[0] ? "\n" : "", c.maxPvV);
  lv_label_set_text(cdDayLine, b);

  // stages: bulk, absorption, float
  const float m[3] = {c.minBulk, c.minAbs, c.minFloat};
  float sum = 0;
  for (float x : m) if (!std::isnan(x)) sum += x;
  static const char* const NAME[] = {"Bulk", "Absorption", "Float"};
  b[0] = 0;
  for (int k = 0; k < 3; k++) {
    char t[16];
    fmtMinutes(t, sizeof t, m[k]);
    snprintf(b + strlen(b), sizeof b - strlen(b), "%s#%s " LV_SYMBOL_STOP "# %s %s", k ? "     " : "", hx(stageColor(k)), NAME[k], t);
    (lv_obj_set_width)(cdStage[k], 0);
  }
  lv_label_set_text(cdStageKey, sum > 0 ? b : "Not sent by this charger");
  if (sum > 0) {
    const lv_coord_t full = lv_obj_get_content_width(lv_obj_get_parent(cdStage[0]));  // real pixels
    for (int k = 0; k < 3; k++) (lv_obj_set_width)(cdStage[k], std::isnan(m[k]) ? 0 : (lv_coord_t)lroundf(full * m[k] / sum));
  }

  // load output, made since new, problems
  if (c.load < 0) lv_label_set_text(cdLoad, "None on this charger");
  else if (c.load == 0) lv_label_set_text(cdLoad, "Off");
  else if (!std::isnan(c.loadA)) lv_label_set_text_fmt(cdLoad, "On  -  %.1f A", c.loadA);
  else lv_label_set_text(cdLoad, "On");
  lv_obj_set_style_text_color(cdLoad, c.load == 1 ? C_GOOD : C_INK, 0);
  if (std::isnan(c.totalKWh)) lv_label_set_text(cdTotal, DASH);
  else lv_label_set_text_fmt(cdTotal, "%.0f kWh", c.totalKWh);
  const char* err = chargerError(c.error);
  lv_label_set_text(cdStatus, c.error < 0 ? DASH : err[0] ? err : "None");
  lv_obj_set_style_text_color(cdStatus, err[0] ? C_BAD : C_GOOD, 0);
}

#ifdef GC_SIM  // SIM_CHARGER=<n>: charger n's own page open (1 = the first)
void simCharger(int n) { chargerOpen(n - 1); }
#endif

// ============================================================================
// AC: the AC input (shore / grid / generator), the inverter/charger, AC loads
// ============================================================================
static lv_obj_t *aInTitle, *aInPow, *aInPowU, *aInState, *aInV, *aInA, *aInHz, *aInLim;
static lv_obj_t *aInvProduct, *aInvState, *aInvMode, *aOutV;
static lv_obj_t *aLoadPow, *aLoadPowU, *aDcPow, *aDcPowU;

static lv_obj_t* card(lv_obj_t* page, int x, int w, const char* icon, lv_color_t color, const char* title, lv_obj_t** titleOut) {
  lv_obj_t* t = tile(page, x, 16, w, BODY_H - 32);
  lv_obj_set_flex_flow(t, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(t, 2, 0);
  lv_obj_t* head = plain(t);
  lv_obj_set_size(head, LV_PCT(100), 40);
  lv_obj_t* ic = label(head, &eh_icons_28, color, icon);
  lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* tl = label(head, &lv_font_montserrat_22, C_INK, title);
  lv_obj_set_width(tl, w - 90);
  lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
  lv_obj_align(tl, LV_ALIGN_LEFT_MID, 44, 0);
  if (titleOut) *titleOut = tl;
  return t;
}

static lv_obj_t* bigIn(lv_obj_t* parent, lv_color_t color, lv_obj_t** unitOut) {
  lv_obj_t* row = plain(parent);
  lv_obj_set_size(row, LV_SIZE_CONTENT, 80);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_t* v = label(row, &eh_num_56, color, DASH);
  *unitOut = label(row, &lv_font_montserrat_22, C_MUTED, "W");
  lv_obj_set_style_pad_bottom(*unitOut, 8, 0);
  return v;
}

void buildAc(lv_obj_t* page) {
  const int cw = (W - 48 - 2 * 16) / 3;
  lv_obj_t* c1 = card(page, 24, cw, ICON_PLUG, C_ACIN, "AC", &aInTitle);
  aInPow = bigIn(c1, C_ACIN, &aInPowU);
  aInState = factRow(c1, "Status", 44);
  aInV = factRow(c1, "Voltage", 44);
  aInA = factRow(c1, "Current", 44);
  aInHz = factRow(c1, "Frequency", 44);
  aInLim = factRow(c1, "Input limit", 44, false);

  lv_obj_t* c2 = card(page, 24 + cw + 16, cw, ICON_STATION, C_BATT, "Inverter/charger", nullptr);
  lv_obj_t* st = plain(c2);
  lv_obj_set_size(st, LV_PCT(100), 80);
  aInvProduct = label(st, &lv_font_montserrat_16, C_MUTED, "");
  lv_obj_set_width(aInvProduct, LV_PCT(100));
  lv_label_set_long_mode(aInvProduct, LV_LABEL_LONG_DOT);
  lv_obj_align(aInvProduct, LV_ALIGN_TOP_LEFT, 0, 4);
  aInvState = label(st, &lv_font_montserrat_32, C_BATT, "-");
  lv_obj_align(aInvState, LV_ALIGN_BOTTOM_LEFT, 0, -6);
  aInvMode = factRow(c2, "Switch", 44);
  aOutV = factRow(c2, "Output", 44, false);

  lv_obj_t* c3 = card(page, 24 + 2 * (cw + 16), cw, ICON_HOME, C_LOAD, "AC loads", nullptr);
  aLoadPow = bigIn(c3, C_LOAD, &aLoadPowU);
  lv_obj_t* gap = plain(c3);
  lv_obj_set_size(gap, LV_PCT(100), 40);
  lv_obj_t* head = plain(c3);
  lv_obj_set_size(head, LV_PCT(100), 40);
  lv_obj_t* ic = label(head, &eh_icons_28, C_DC, ICON_BULB);
  lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* tl = label(head, &lv_font_montserrat_22, C_INK, "DC loads");
  lv_obj_align(tl, LV_ALIGN_LEFT_MID, 44, 0);
  aDcPow = bigIn(c3, C_DC, &aDcPowU);
}

static void setBig(lv_obj_t* v, lv_obj_t* u, float kw, bool ok) {
  char b[16];
  const char* unit;
  fmtPower(b, sizeof b, &unit, kw);
  lv_label_set_text(v, ok && !std::isnan(kw) ? b : DASH);
  lv_label_set_text(u, unit);
}

void updateAc(const Live& l, bool) {
  const Settings s = net::settings();
  const bool ok = fresh(l);
  lv_label_set_text(aInTitle, acInName(l, s));
  setBig(aInPow, aInPowU, fabsf(l.acIn), ok);
  lv_obj_set_style_text_color(aInPow, l.acConnected ? C_ACIN : C_MUTED, 0);
  setBig(aLoadPow, aLoadPowU, l.acLoad, ok);
  setBig(aDcPow, aDcPowU, l.dcLoad, ok);
  auto num = [](lv_obj_t* o, float v, const char* fmt) {
    if (std::isnan(v)) lv_label_set_text(o, "-");
    else lv_label_set_text_fmt(o, fmt, v);
  };
  if (!ok) {
    for (lv_obj_t* o : {aInState, aInV, aInA, aInHz, aInLim, aInvState, aInvMode, aOutV}) lv_label_set_text(o, "-");
    return;
  }
  if (l.acConnected) lv_label_set_text_fmt(aInState, "#%s Connected#", hx(C_GOOD));
  else lv_label_set_text(aInState, "Not connected");
  num(aInV, l.acConnected ? l.acInV : NAN, "%.0f V");
  num(aInA, l.acConnected ? l.acInA : NAN, "%.1f A");
  num(aInHz, l.acConnected ? l.acInHz : NAN, "%.1f Hz");
  num(aInLim, l.acInLimit, "%.1f A");
  lv_label_set_text(aInvProduct, l.invName);
  lv_label_set_text(aInvState, l.sysState >= 0 ? stateName(l.sysState) : "-");
  static const char* const MODES[] = {"-", "Charger only", "Inverter only", "On", "Off"};
  lv_label_set_text(aInvMode, l.invMode >= 1 && l.invMode <= 4 ? MODES[l.invMode] : "-");
  if (std::isnan(l.acOutV)) lv_label_set_text(aOutV, "-");
  else if (std::isnan(l.acOutHz)) lv_label_set_text_fmt(aOutV, "%.0f V", l.acOutV);
  else lv_label_set_text_fmt(aOutV, "%.0f V  %.1f Hz", l.acOutV, l.acOutHz);
}

/** "Temperatures | Tanks" at the top right of both pages (owner, 2026-12-17: "add button on sensor page to switch
 *  between water and temps"): a tap jumps to the other page. */
static void tankTempSwitch(lv_obj_t* page, bool tanks) {
  static const char* MAP[] = {"Temperatures", "Tanks", ""};
  lv_obj_t* m = lv_btnmatrix_create(page);
  lv_btnmatrix_set_map(m, MAP);
  lv_btnmatrix_set_btn_ctrl_all(m, LV_BTNMATRIX_CTRL_CHECKABLE);
  lv_btnmatrix_set_one_checked(m, true);
  lv_btnmatrix_set_btn_ctrl(m, tanks ? 1 : 0, LV_BTNMATRIX_CTRL_CHECKED);
  lv_obj_set_size(m, 330, 52);
  lv_obj_align(m, LV_ALIGN_TOP_RIGHT, -28, 4);
  lv_obj_set_style_bg_color(m, C_TILE, 0);
  lv_obj_set_style_border_width(m, 0, 0);
  lv_obj_set_style_radius(m, 26, 0);
  lv_obj_set_style_pad_all(m, 4, 0);
  lv_obj_set_style_pad_gap(m, 4, 0);
  lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
  lv_obj_set_style_radius(m, 22, LV_PART_ITEMS);
  lv_obj_set_style_text_color(m, C_MUTED, LV_PART_ITEMS);
  lv_obj_set_style_text_font(m, &lv_font_montserrat_18, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, ITEMS_CHECKED);
  lv_obj_set_style_bg_color(m, C_INK, ITEMS_CHECKED);
  lv_obj_set_style_text_color(m, C_BG, ITEMS_CHECKED);
  lv_obj_add_event_cb(
      m,
      [](lv_event_t* e) {
        lv_obj_t* o = lv_event_get_target(e);
        const uint16_t i = lv_btnmatrix_get_selected_btn(o);
        if (i == LV_BTNMATRIX_BTN_NONE) return;
        const bool wantTanks = i == 1;
        lv_btnmatrix_set_btn_ctrl(o, (bool)(intptr_t)lv_event_get_user_data(e) ? 1 : 0, LV_BTNMATRIX_CTRL_CHECKED);  // stays as it was
        showTanks(wantTanks);
      },
      LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)tanks);
}

// ============================================================================
// Tanks & temperatures
// ============================================================================
static constexpr int TANK_BAR_H = 300;
static lv_obj_t *tkBox[MAX_TANKS], *tkFill[MAX_TANKS], *tkIcon[MAX_TANKS], *tkPct[MAX_TANKS], *tkName[MAX_TANKS], *tkLeft[MAX_TANKS];
static lv_obj_t* tkNone;
static int tkPlaced = -1;  // how many tanks the bars are centred for

void buildTanks(lv_obj_t* page) {
  pageTitle(page, "Tanks");
  tankTempSwitch(page, true);
  tkPlaced = -1;
  const int cw = (W - 64) / MAX_TANKS;
  for (int i = 0; i < MAX_TANKS; i++) {
    tkBox[i] = plain(page);
    lv_obj_set_pos(tkBox[i], 32 + i * cw, 56);
    lv_obj_set_size(tkBox[i], cw, TANK_BAR_H + 50);
    // the tank: a rounded bar that fills from the bottom
    lv_obj_t* bar = plain(tkBox[i]);
    lv_obj_set_size(bar, 64, TANK_BAR_H);
    lv_obj_align(bar, LV_ALIGN_TOP_LEFT, 8, 6);
    lv_obj_set_style_radius(bar, 14, 0);
    lv_obj_set_style_bg_color(bar, C_TILE, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_clip_corner(bar, true, 0);
    tkFill[i] = plain(bar);
    lv_obj_set_size(tkFill[i], LV_PCT(100), 0);
    lv_obj_align(tkFill[i], LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(tkFill[i], C_ACCENT, 0);
    lv_obj_set_style_bg_opa(tkFill[i], LV_OPA_COVER, 0);
    tkIcon[i] = label(tkBox[i], &eh_icons_28, C_MUTED, ICON_WATER);
    lv_obj_set_pos(tkIcon[i], 84, 8);
    tkPct[i] = label(tkBox[i], &lv_font_montserrat_28, C_INK, "-");
    lv_obj_set_pos(tkPct[i], 84, TANK_BAR_H - 50);
    tkLeft[i] = label(tkBox[i], &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_set_pos(tkLeft[i], 84, TANK_BAR_H - 14);
    tkName[i] = label(tkBox[i], &lv_font_montserrat_18, C_INK, "");
    lv_obj_set_width(tkName[i], cw - 12);
    lv_label_set_long_mode(tkName[i], LV_LABEL_LONG_DOT);
    lv_obj_set_pos(tkName[i], 8, TANK_BAR_H + 16);
  }
  tkNone = label(page, &lv_font_montserrat_20, C_MUTED, "No tank sensors found on the GX device.");
  lv_obj_set_pos(tkNone, 32, 120);
}

void updateTanks(const Live& l, bool) {
  const bool ok = fresh(l);
  const int nt = ok ? std::min(l.nTanks, MAX_TANKS) : 0;
  // centre the bars on the page: each column is a bar plus its numbers on the right
  if (nt != tkPlaced) {
    tkPlaced = nt;
    const int cw = (W - 64) / MAX_TANKS, colW = 150;
    const int x0 = (W - (nt - 1) * cw - colW) / 2;
    for (int i = 0; i < nt; i++) lv_obj_set_x(tkBox[i], x0 + i * cw);
  }
  for (int i = 0; i < MAX_TANKS; i++) {
    if (i >= nt) {
      lv_obj_add_flag(tkBox[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(tkBox[i], LV_OBJ_FLAG_HIDDEN);
    const Tank& t = l.tanks[i];
    lv_label_set_text(tkName[i], t.name);
    lv_label_set_text(tkIcon[i], tankIcon(t.fluid));
    // waste tanks warn when full, the others when nearly empty
    const bool waste = t.fluid == 2 || t.fluid == 5;
    const bool warn = !std::isnan(t.level) && (waste ? t.level >= 80 : t.level <= 15);
    // fresh water: a lighter blue than the battery's (as on the round screen)
    const lv_color_t c = warn ? C_WARN : waste ? C_MUTED : t.fluid == 1 ? lv_color_mix(lv_color_white(), C_ACCENT, 110) : C_SOLAR;
    lv_obj_set_style_bg_color(tkFill[i], c, 0);
    lv_obj_set_style_text_color(tkIcon[i], c, 0);
    if (std::isnan(t.level)) {
      lv_obj_set_height(tkFill[i], 0);
      lv_label_set_text(tkPct[i], "-");
      lv_label_set_text(tkLeft[i], "no reading");
    } else {
      lv_obj_set_height(tkFill[i], (int)(TANK_BAR_H * constrain(t.level, 0.0f, 100.0f) / 100));
      lv_label_set_text_fmt(tkPct[i], "%.0f%%", t.level);
      if (!std::isnan(t.remaining) && t.remaining >= 0) lv_label_set_text_fmt(tkLeft[i], "%.0f L left", t.remaining * 1000);
      else lv_label_set_text(tkLeft[i], "");
    }
    lv_obj_set_style_text_color(tkPct[i], warn ? C_WARN : C_INK, 0);
  }
  if (ok && nt == 0) lv_obj_clear_flag(tkNone, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(tkNone, LV_OBJ_FLAG_HIDDEN);
}

static void show(lv_obj_t* o, bool on) { on ? lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

// ============================================================================
// Sensors: a round gauge per temperature sensor, like Venus OS's Environment page.
// Outer arc: temperature (-20..50 C); inner arc: humidity, when the sensor has it.
// ============================================================================
static lv_obj_t *eBox[MAX_TEMPS], *eTArc[MAX_TEMPS], *eHArc[MAX_TEMPS], *eName[MAX_TEMPS], *eVal[MAX_TEMPS], *eHum[MAX_TEMPS],
    *eUnder[MAX_TEMPS], *eNone;
static int eLayout = -1;

void buildSensors(lv_obj_t* page) {
  pageTitle(page, "Sensors");
  tankTempSwitch(page, false);
  for (int i = 0; i < MAX_TEMPS; i++) {
    lv_obj_t* b = eBox[i] = plain(page);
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
    lv_obj_set_size(col, LV_PCT(64), LV_SIZE_CONTENT);
    lv_obj_center(col);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    eName[i] = label(col, &lv_font_montserrat_20, C_MUTED, "");
    lv_obj_set_width(eName[i], LV_PCT(100));
    lv_obj_set_style_text_align(eName[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(eName[i], LV_LABEL_LONG_DOT);
    eVal[i] = label(col, &lv_font_montserrat_40, C_INK, DASH);
    eHum[i] = label(col, &lv_font_montserrat_20, C_ACCENT, "");
    // under the gauge: air pressure (Ruuvi)
    eUnder[i] = label(b, &lv_font_montserrat_18, C_MUTED, "");
    lv_obj_set_width(eUnder[i], LV_PCT(100));
    lv_obj_set_style_text_align(eUnder[i], LV_TEXT_ALIGN_CENTER, 0);
  }
  eNone = label(page, &lv_font_montserrat_20, C_MUTED,
                "No temperature sensors on the GX device.\nBluetooth ones (Ruuvi and others) show here once the GX device has found them.");
  lv_obj_set_width(eNone, W - 64);
  lv_label_set_long_mode(eNone, LV_LABEL_LONG_WRAP);
  lv_obj_set_pos(eNone, 32, 120);
  eLayout = -1;
}

/** Size and place the gauges for n sensors, side by side. */
static void layoutSensors(int n) {
  if (n == eLayout) return;
  eLayout = n;
  static const int D[MAX_TEMPS + 1] = {0, 300, 280, 250, 210};
  const int d = D[n], cy = 60 + (BODY_H - 60 - 30) / 2;
  const int w1 = d >= 280 ? 18 : 14, w2 = w1 - 4;
  const lv_font_t* nameF = d >= 250 ? &lv_font_montserrat_20 : &lv_font_montserrat_18;
  const lv_font_t* valF = n == 1 ? &lv_font_montserrat_48 : n <= 3 ? &lv_font_montserrat_40 : &lv_font_montserrat_32;
  for (int i = 0; i < MAX_TEMPS; i++) {
    show(eBox[i], i < n);
    if (i >= n) continue;
    const int cx = W * (2 * i + 1) / (2 * n);
    lv_obj_set_size(eBox[i], d, d + 34);
    lv_obj_set_pos(eBox[i], cx - d / 2, cy - d / 2);
    lv_obj_set_size(eTArc[i], d, d);
    lv_obj_align(eTArc[i], LV_ALIGN_TOP_MID, 0, 0);
    const int dh = d - 2 * (w1 + 6);
    lv_obj_set_size(eHArc[i], dh, dh);
    lv_obj_align(eHArc[i], LV_ALIGN_TOP_MID, 0, w1 + 6);
    lv_obj_set_style_arc_width(eTArc[i], w1, LV_PART_MAIN);
    lv_obj_set_style_arc_width(eTArc[i], w1, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(eHArc[i], w2, LV_PART_MAIN);
    lv_obj_set_style_arc_width(eHArc[i], w2, LV_PART_INDICATOR);
    lv_obj_align(lv_obj_get_parent(eName[i]), LV_ALIGN_TOP_MID, 0, d / 2 - 52);
    lv_obj_set_style_text_font(eName[i], nameF, 0);
    (lv_obj_set_height)(eName[i], lv_font_get_line_height(nameF));  // one line, dots when too long (real pixels)
    lv_obj_set_style_text_font(eVal[i], valF, 0);
    lv_obj_set_style_text_font(eHum[i], nameF, 0);
    lv_obj_align(eUnder[i], LV_ALIGN_BOTTOM_MID, 0, 0);
  }
}

void updateSensors(const Live& l, const Settings& s) {
  const bool ok = fresh(l);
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
    if (hum) {
      lv_arc_set_value(eHArc[i], (int)lroundf(constrain(t.humidity, 0.0f, 100.0f)));
      lv_label_set_text_fmt(eHum[i], "%.0f%% humidity", t.humidity);
    } else {
      lv_label_set_text(eHum[i], "");
    }
    if (!std::isnan(t.pressure)) lv_label_set_text_fmt(eUnder[i], "%.0f hPa", t.pressure);
    else lv_label_set_text(eUnder[i], "");
  }
}

// ============================================================================
// Batteries: each battery with its own BMS (WattCycle, through the VicTouch battery bridge).
// It scrolls down: the bank first (how full each pack is, and whether the parallel packs share
// the work evenly), then a section per pack: how full, V / A / W, cells, temperatures, BMS.
// ============================================================================
static constexpr int PK_W = W - 64, PK_IN = PK_W - 32;      // a section, and inside its padding
static constexpr int PK_COL = 440, PK_RX = PK_IN - PK_COL;  // a section's two columns
static constexpr int PK_BAT_W = 300, PK_BAT_H = 92, PK_BAT_B = 6, PK_BAT_P = 6, PK_CAP_W = 16, PK_CAP_H = 40;
static constexpr int PK_BAT_IN = PK_BAT_W - 2 * (PK_BAT_B + PK_BAT_P);
static constexpr int PK_CELL_W = 54, PK_TRACK_W = 30, PK_TRACK_H = 110, PK_ROW = 38;
static constexpr int PK_SUM_H = 150, PK_SEC_H = 420;

struct PackUi {
  lv_obj_t *sCol, *sName, *sPct, *sFill, *sSub;  // in the summary at the top
  lv_obj_t *box, *name, *bms, *body, *cap, *fill, *bolt, *pct, *state;
  lv_obj_t *v, *a, *w, *ah, *ttg, *tBms, *tCells, *cyc, *spread;
  lv_obj_t *cell[MAX_CELLS], *track[MAX_CELLS], *cellFill[MAX_CELLS], *mv[MAX_CELLS], *tag[MAX_CELLS], *bal[MAX_CELLS];
};
static PackUi pk[MAX_PACKS];
static lv_obj_t *pkScroll, *pkTotal, *pkSum, *pkShare, *pkShareInfo, *pkNone;

static void buildPackSection(PackUi& u) {
  u.box = tile(pkScroll, 0, 0, PK_W, PK_SEC_H);
  u.name = label(u.box, &lv_font_montserrat_24, C_INK, "");
  lv_obj_set_width(u.name, PK_COL);
  lv_label_set_long_mode(u.name, LV_LABEL_LONG_DOT);
  u.bms = label(u.box, &lv_font_montserrat_20, C_GOOD, "");
  lv_obj_set_width(u.bms, PK_COL + 40);
  lv_obj_set_style_text_align(u.bms, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(u.bms, LV_LABEL_LONG_DOT);
  lv_obj_align(u.bms, LV_ALIGN_TOP_RIGHT, 0, 2);

  // how full: a battery on its side that fills from the left
  constexpr int by = 48;
  u.cap = plain(u.box);
  lv_obj_set_size(u.cap, PK_CAP_W + 10, PK_CAP_H);
  lv_obj_set_pos(u.cap, PK_BAT_W - 10, by + (PK_BAT_H - PK_CAP_H) / 2);
  lv_obj_set_style_radius(u.cap, 6, 0);
  lv_obj_set_style_bg_color(u.cap, C_FAINT, 0);
  lv_obj_set_style_bg_opa(u.cap, LV_OPA_COVER, 0);
  u.body = plain(u.box);
  lv_obj_set_size(u.body, PK_BAT_W, PK_BAT_H);
  lv_obj_set_pos(u.body, 0, by);
  lv_obj_set_style_radius(u.body, 20, 0);
  lv_obj_set_style_bg_color(u.body, C_BG, 0);
  lv_obj_set_style_bg_opa(u.body, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(u.body, C_FAINT, 0);
  lv_obj_set_style_border_width(u.body, PK_BAT_B, 0);
  lv_obj_set_style_pad_all(u.body, PK_BAT_P, 0);
  u.fill = plain(u.body);
  lv_obj_set_size(u.fill, 0, LV_PCT(100));
  lv_obj_align(u.fill, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_style_radius(u.fill, 10, 0);
  lv_obj_set_style_bg_color(u.fill, C_BATT, 0);
  lv_obj_set_style_bg_opa(u.fill, LV_OPA_COVER, 0);
  u.bolt = label(u.body, &eh_icons_28, C_BG, ICON_BOLT);
  lv_obj_add_flag(u.bolt, LV_OBJ_FLAG_HIDDEN);
  lv_obj_t* row = plain(u.box);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(row, 4, 0);
  lv_obj_set_pos(row, PK_BAT_W + PK_CAP_W + 18, by + 12);
  u.pct = label(row, &eh_num_56, C_INK, DASH);
  lv_obj_t* pu = label(row, &lv_font_montserrat_24, C_MUTED, "%");
  lv_obj_set_style_pad_bottom(pu, 8, 0);
  u.state = label(u.box, &lv_font_montserrat_20, C_BATT, "");
  lv_obj_set_width(u.state, PK_COL);
  lv_label_set_long_mode(u.state, LV_LABEL_LONG_DOT);
  lv_obj_set_pos(u.state, 0, by + PK_BAT_H + 12);

  lv_obj_t* col = plain(u.box);
  lv_obj_set_pos(col, 0, by + PK_BAT_H + 44);
  lv_obj_set_size(col, PK_COL, 5 * PK_ROW);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  u.v = factRow(col, "Voltage", PK_ROW);
  u.a = factRow(col, "Current", PK_ROW);
  u.w = factRow(col, "Power", PK_ROW);
  u.ah = factRow(col, "Remaining", PK_ROW);
  u.ttg = factRow(col, "Time to go", PK_ROW, false);

  // the cells: a bar each, scaled so the differences show; lowest and highest marked
  lv_obj_t* cc = label(u.box, &lv_font_montserrat_18, C_MUTED, "Cells (mV)");
  lv_obj_set_pos(cc, PK_RX, by);
  u.spread = label(u.box, &lv_font_montserrat_18, C_MUTED, "");
  lv_label_set_recolor(u.spread, true);
  lv_obj_align(u.spread, LV_ALIGN_TOP_RIGHT, 0, by);
  lv_obj_t* cells = plain(u.box);
  lv_obj_set_pos(cells, PK_RX, by + 30);
  lv_obj_set_size(cells, PK_COL, 184);
  lv_obj_set_flex_flow(cells, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(cells, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  for (int c = 0; c < MAX_CELLS; c++) {
    lv_obj_t* k = u.cell[c] = plain(cells);
    lv_obj_set_size(k, PK_CELL_W, 184);
    u.bal[c] = label(k, &lv_font_montserrat_16, C_SOLAR, LV_SYMBOL_SHUFFLE);
    lv_obj_align(u.bal[c], LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t* t = u.track[c] = plain(k);
    lv_obj_set_size(t, PK_TRACK_W, PK_TRACK_H);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 22);
    lv_obj_set_style_radius(t, 8, 0);
    lv_obj_set_style_bg_color(t, C_BG, 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_clip_corner(t, true, 0);
    lv_obj_set_style_border_color(t, C_INK, 0);
    lv_obj_set_style_border_post(t, true, 0);  // the outline (lowest / highest) over the fill
    u.cellFill[c] = plain(t);
    lv_obj_set_size(u.cellFill[c], LV_PCT(100), 0);
    lv_obj_align(u.cellFill[c], LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(u.cellFill[c], C_BATT, 0);
    lv_obj_set_style_bg_opa(u.cellFill[c], LV_OPA_COVER, 0);
    u.mv[c] = label(k, &lv_font_montserrat_18, C_INK, "-");
    lv_obj_align(u.mv[c], LV_ALIGN_TOP_MID, 0, 22 + PK_TRACK_H + 6);
    u.tag[c] = label(k, &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_align(u.tag[c], LV_ALIGN_TOP_MID, 0, 22 + PK_TRACK_H + 30);
  }

  lv_obj_t* col2 = plain(u.box);
  lv_obj_set_pos(col2, PK_RX, by + 30 + 184 + 4);
  lv_obj_set_size(col2, PK_COL, 3 * PK_ROW);
  lv_obj_set_flex_flow(col2, LV_FLEX_FLOW_COLUMN);
  u.tBms = factRow(col2, "BMS temperature", PK_ROW);
  u.tCells = factRow(col2, "Cell temperatures", PK_ROW);
  u.cyc = factRow(col2, "Cycles / health", PK_ROW, false);
}

void buildBatteries(lv_obj_t* page) {
  pkScroll = plain(page);
  lv_obj_set_size(pkScroll, W, BODY_H);
  lv_obj_add_flag(pkScroll, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(pkScroll, LV_DIR_VER);  // sideways swipes still turn the page
  lv_obj_set_scrollbar_mode(pkScroll, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_bg_color(pkScroll, C_FAINT, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(pkScroll, LV_OPA_COVER, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(pkScroll, 3, LV_PART_SCROLLBAR);
  (lv_obj_set_style_width)(pkScroll, px(6), LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_right(pkScroll, 10, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_hor(pkScroll, 32, 0);
  lv_obj_set_style_pad_top(pkScroll, 8, 0);
  lv_obj_set_style_pad_bottom(pkScroll, 20, 0);
  lv_obj_set_style_pad_row(pkScroll, 14, 0);
  lv_obj_set_flex_flow(pkScroll, LV_FLEX_FLOW_COLUMN);

  lv_obj_t* head = plain(pkScroll);
  lv_obj_set_size(head, PK_W, 40);
  label(head, &lv_font_montserrat_28, C_INK, "Batteries");
  pkTotal = label(head, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_align(pkTotal, LV_ALIGN_RIGHT_MID, 0, 0);

  // the bank: each pack's charge side by side, and how evenly they share the work
  pkSum = tile(pkScroll, 0, 0, PK_W, PK_SUM_H);
  lv_obj_t* row = plain(pkSum);
  lv_obj_set_size(row, PK_IN, 80);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, 32, 0);
  for (PackUi& u : pk) {
    u.sCol = plain(row);
    lv_obj_set_size(u.sCol, 100, 80);
    lv_obj_set_flex_grow(u.sCol, 1);
    u.sName = label(u.sCol, &lv_font_montserrat_18, C_MUTED, "");
    lv_obj_set_width(u.sName, LV_PCT(70));
    lv_label_set_long_mode(u.sName, LV_LABEL_LONG_DOT);
    u.sPct = label(u.sCol, &lv_font_montserrat_22, C_INK, "");
    lv_obj_align(u.sPct, LV_ALIGN_TOP_RIGHT, 0, -2);
    lv_obj_t* bar = plain(u.sCol);
    lv_obj_set_size(bar, LV_PCT(100), 24);
    lv_obj_set_pos(bar, 0, 28);
    lv_obj_set_style_radius(bar, 8, 0);
    lv_obj_set_style_bg_color(bar, C_BG, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_clip_corner(bar, true, 0);
    u.sFill = plain(bar);
    lv_obj_set_size(u.sFill, 0, LV_PCT(100));
    lv_obj_set_style_radius(u.sFill, 8, 0);
    lv_obj_set_style_bg_color(u.sFill, C_BATT, 0);
    lv_obj_set_style_bg_opa(u.sFill, LV_OPA_COVER, 0);
    u.sSub = label(u.sCol, &lv_font_montserrat_16, C_MUTED, "");
    lv_obj_align(u.sSub, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  }
  pkShare = label(pkSum, &lv_font_montserrat_20, C_GOOD, "");
  lv_obj_align(pkShare, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  pkShareInfo = label(pkSum, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_align(pkShareInfo, LV_ALIGN_BOTTOM_RIGHT, 0, 0);

  for (PackUi& u : pk) buildPackSection(u);

  // no batteries with a BMS of their own
  pkNone = plain(page);
  lv_obj_set_size(pkNone, W - 160, LV_SIZE_CONTENT);
  lv_obj_align(pkNone, LV_ALIGN_CENTER, 0, 10);
  lv_obj_set_flex_flow(pkNone, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(pkNone, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(pkNone, 14, 0);
  label(pkNone, &lv_font_montserrat_24, C_INK, "No batteries with their own BMS yet.");
  lv_obj_t* why = label(pkNone, &lv_font_montserrat_20, C_MUTED,
                        "WattCycle batteries show here once the VicTouch battery bridge\nis sending them to the GX device.");
  lv_obj_set_width(why, W - 160);
  lv_obj_set_style_text_align(why, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(why, LV_LABEL_LONG_WRAP);
  lv_obj_add_flag(pkNone, LV_OBJ_FLAG_HIDDEN);
}

static void setPackCells(PackUi& u, const Pack& p) {
  int lo, hi;
  const bool any = packCells(p, lo, hi);
  const int n = std::min(p.cells, MAX_CELLS);
  // bars from 30 mV under the lowest cell to 10 mV over the highest, so small differences show
  const float base = any ? p.cellV[lo] - 0.03f : 0, span = any ? p.cellV[hi] + 0.01f - base : 1;
  const bool marks = any && n > 1 && hi != lo;
  int balancing = 0;
  for (int c = 0; c < MAX_CELLS; c++) {
    show(u.cell[c], c < n);
    if (c >= n) continue;
    const float cv = p.cellV[c];
    const bool bal = p.balancing & (1u << c);
    balancing += bal;
    show(u.bal[c], bal);
    const bool mark = marks && (c == lo || c == hi);
    if (std::isnan(cv)) {
      lv_obj_set_height(u.cellFill[c], 0);
      lv_label_set_text(u.mv[c], "-");
    } else {
      lv_obj_set_height(u.cellFill[c], (int)lroundf(PK_TRACK_H * constrain((cv - base) / span, 0.04f, 1.0f)));
      lv_label_set_text_fmt(u.mv[c], "%ld", lroundf(cv * 1000));
    }
    lv_obj_set_style_border_width(u.track[c], mark ? 2 : 0, 0);
    if (mark) lv_label_set_text(u.tag[c], c == lo ? "low" : "high");
    else lv_label_set_text_fmt(u.tag[c], "%d", c + 1);
    lv_obj_set_style_text_color(u.tag[c], mark ? C_INK : C_MUTED, 0);
  }
  char b[96] = "";
  if (any && n > 1) {
    const long mv = lroundf((p.cellV[hi] - p.cellV[lo]) * 1000);
    snprintf(b, sizeof b, "Spread #%s %ld mV#", hx(mv > 50 ? C_WARN : C_INK), mv);
  }
  if (balancing) {
    const size_t k = strlen(b);
    snprintf(b + k, sizeof b - k, "%s#%s " LV_SYMBOL_SHUFFLE " balancing#", k ? "    " : "", hx(C_SOLAR));
  }
  lv_label_set_text(u.spread, b);
}

static void setPack(PackUi& u, const Pack& p, const Settings& s) {
  char b[48], t[24];
  lv_label_set_text(u.name, p.name[0] ? p.name : "Battery");
  if (p.alarmLevel > 0) {
    lv_label_set_text_fmt(u.bms, LV_SYMBOL_WARNING "  BMS: %s", p.alarm[0] ? p.alarm : "warning");
    lv_obj_set_style_text_color(u.bms, p.alarmLevel >= 2 ? C_BAD : C_WARN, 0);
  } else {
    lv_label_set_text(u.bms, LV_SYMBOL_OK "  No warnings");
    lv_obj_set_style_text_color(u.bms, C_GOOD, 0);
  }

  // how full
  const bool low = !std::isnan(p.soc) && p.soc <= s.lowSoc;
  const lv_color_t bc = low ? C_WARN : C_BATT;
  const lv_color_t edge = low ? lv_color_mix(C_WARN, C_FAINT, 110) : C_FAINT;
  const int soc = std::isnan(p.soc) ? 0 : (int)lroundf(constrain(p.soc, 0.0f, 100.0f));
  const int fw = soc <= 0 ? 0 : std::max(16, PK_BAT_IN * soc / 100);
  lv_obj_set_width(u.fill, fw);
  lv_obj_set_style_bg_color(u.fill, bc, 0);
  lv_obj_set_style_border_color(u.body, edge, 0);
  lv_obj_set_style_bg_color(u.cap, edge, 0);
  if (std::isnan(p.soc)) lv_label_set_text(u.pct, DASH);
  else lv_label_set_text_fmt(u.pct, "%d", soc);
  lv_obj_set_style_text_color(u.pct, low ? C_WARN : C_INK, 0);
  const bool charging = p.a > 0.3f, discharging = p.a < -0.3f;  // false when NAN
  if (charging) {
    show(u.bolt, true);
    const bool inside = fw >= 60;
    lv_obj_set_style_text_color(u.bolt, inside ? C_BG : bc, 0);
    lv_obj_align_to(u.bolt, u.fill, inside ? LV_ALIGN_CENTER : LV_ALIGN_OUT_RIGHT_MID, inside ? 0 : 12, 0);
  } else {
    show(u.bolt, false);
  }
  lv_label_set_text(u.state, charging ? "Charging" : discharging ? "Discharging" : std::isnan(p.a) ? "" : soc >= 99 ? "Full" : "Idle");
  lv_obj_set_style_text_color(u.state, bc, 0);

  // the numbers
  if (std::isnan(p.v)) lv_label_set_text(u.v, "-");
  else lv_label_set_text_fmt(u.v, "%.2f V", p.v);
  if (std::isnan(p.a)) lv_label_set_text(u.a, "-");
  else lv_label_set_text_fmt(u.a, "%+.1f A", p.a);
  lv_obj_set_style_text_color(u.a, charging ? C_GOOD : discharging ? C_ACIN : C_INK, 0);
  if (std::isnan(p.v) || std::isnan(p.a)) {
    lv_label_set_text(u.w, "-");
  } else {
    const float kw = p.v * p.a / 1000;
    fmtPowerUnit(b, sizeof b, kw);
    lv_label_set_text_fmt(u.w, "%s%s", discharging ? "-" : "", b);
  }
  if (std::isnan(p.remainAh)) lv_label_set_text(u.ah, "-");
  else if (std::isnan(p.fullAh) || p.fullAh <= 0) lv_label_set_text_fmt(u.ah, "%.0f Ah", p.remainAh);
  else lv_label_set_text_fmt(u.ah, "%.0f Ah  #%s of %.0f Ah#", p.remainAh, hx(C_MUTED), p.fullAh);
  if (discharging && duration(t, sizeof t, p.ttgMin)) lv_label_set_text(u.ttg, t);
  else lv_label_set_text(u.ttg, charging ? "charging" : "-");

  // temperatures, cycles and health
  fmtTemp(t, sizeof t, p.mosC, s.celsius);
  lv_label_set_text(u.tBms, t);
  b[0] = 0;
  for (float c : p.cellC) {
    if (std::isnan(c)) continue;
    fmtTemp(t, sizeof t, c, s.celsius);
    const size_t k = strlen(b);
    snprintf(b + k, sizeof b - k, "%s%s", k ? "  /  " : "", t);
  }
  lv_label_set_text(u.tCells, b[0] ? b : "-");
  if (p.cycles >= 0 && !std::isnan(p.soh)) lv_label_set_text_fmt(u.cyc, "%d  /  %.0f%%", p.cycles, p.soh);
  else if (p.cycles >= 0) lv_label_set_text_fmt(u.cyc, "%d  /  -", p.cycles);
  else if (!std::isnan(p.soh)) lv_label_set_text_fmt(u.cyc, "-  /  %.0f%%", p.soh);
  else lv_label_set_text(u.cyc, "-");
  setPackCells(u, p);
}

void updateBatteries(const Live& l, const Settings& s) {
  const bool ok = fresh(l);
  const int n = ok ? std::min(l.nPacks, MAX_PACKS) : 0;
  show(pkNone, ok && n == 0);
  show(pkSum, n > 0);
  lv_obj_set_height(pkSum, n > 1 ? PK_SUM_H : PK_SUM_H - 34);  // one pack: no sharing line
  float full = 0;
  bool fullKnown = n > 0;
  for (int i = 0; i < MAX_PACKS; i++) {
    PackUi& u = pk[i];
    show(u.box, i < n);
    show(u.sCol, i < n);
    if (i >= n) continue;
    const Pack& p = l.packs[i];
    setPack(u, p, s);
    if (std::isnan(p.fullAh)) fullKnown = false;
    else full += p.fullAh;
    // the summary
    lv_label_set_text(u.sName, p.name[0] ? p.name : "Battery");
    const bool low = !std::isnan(p.soc) && p.soc <= s.lowSoc;
    if (std::isnan(p.soc)) {
      lv_label_set_text(u.sPct, "-");
      lv_obj_set_width(u.sFill, 0);
    } else {
      const int soc = (int)lroundf(constrain(p.soc, 0.0f, 100.0f));
      lv_label_set_text_fmt(u.sPct, "%d%%", soc);
      lv_obj_set_width(u.sFill, LV_PCT(soc));
    }
    lv_obj_set_style_bg_color(u.sFill, low ? C_WARN : C_BATT, 0);
    lv_obj_set_style_text_color(u.sPct, low ? C_WARN : C_INK, 0);
    if (!std::isnan(p.v) && !std::isnan(p.a)) lv_label_set_text_fmt(u.sSub, "%.2f V   %+.1f A", p.v, p.a);
    else if (!std::isnan(p.v)) lv_label_set_text_fmt(u.sSub, "%.2f V", p.v);
    else lv_label_set_text(u.sSub, "");
  }
  if (n == 0) lv_label_set_text(pkTotal, "");
  else if (fullKnown) lv_label_set_text_fmt(pkTotal, n > 1 ? "%d in parallel,  %.0f Ah" : "%d battery,  %.0f Ah", n, full);
  else lv_label_set_text_fmt(pkTotal, n > 1 ? "%d in parallel" : "%d battery", n);

  // do the parallel packs share the work evenly?
  const PackSharing sh = packSharing(l);
  if (n < 2) {
    lv_label_set_text(pkShare, "");
    lv_label_set_text(pkShareInfo, "");
  } else if (!sh.have) {
    lv_label_set_text(pkShare, "Waiting for each battery's current");
    lv_obj_set_style_text_color(pkShare, C_MUTED, 0);
    lv_label_set_text(pkShareInfo, "");
  } else {
    lv_label_set_text_fmt(pkShare, "%s  %s", sh.level ? LV_SYMBOL_WARNING : LV_SYMBOL_OK, sh.text);
    lv_obj_set_style_text_color(pkShare, sh.level ? C_WARN : C_GOOD, 0);
    char b[64];
    if (std::isnan(sh.dSoc)) snprintf(b, sizeof b, "%.2f V apart", sh.dV);
    else snprintf(b, sizeof b, "%.2f V apart,  %.0f%% apart in charge", sh.dV, sh.dSoc);
    lv_label_set_text(pkShareInfo, b);
  }
#ifdef GC_SIM  // SIM_SCROLL=<px>: the preview shows the page scrolled down
  if (getenv("SIM_SCROLL")) {
    lv_obj_update_layout(pkScroll);
    (lv_obj_scroll_to_y)(pkScroll, px(atoi(getenv("SIM_SCROLL"))), LV_ANIM_OFF);
  }
#endif
}

// ============================================================================
// Controls: relays and switch outputs on the GX device, then this screen's settings
// ============================================================================
static lv_obj_t *cRow[MAX_SWITCHES], *cName[MAX_SWITCHES], *cSw[MAX_SWITCHES], *cHold[MAX_SWITCHES], *cNone, *cNote;
static lv_obj_t *cBright, *cTheme, *cPal, *cHome, *cDim, *cSleep;
static char cPath[MAX_SWITCHES][72];
static int cWant[MAX_SWITCHES];
static uint32_t cAt[MAX_SWITCHES];  // when it was switched; 0 = not waiting for the GX device

static void switchTap(lv_event_t* e) {
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  lv_obj_t* sw = lv_event_get_target(e);
  const bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
  if (victron::write(cPath[i], on ? 1 : 0)) {
    cWant[i] = on ? 1 : 0;
    cAt[i] = lv_tick_get() | 1;
    lv_label_set_text(cNote, "");
  } else {
    on ? lv_obj_clear_state(sw, LV_STATE_CHECKED) : lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_label_set_text(cNote, "Not connected to the GX device");
  }
}

static void holdEvent(lv_event_t* e) {
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) {
    lv_label_set_text(cNote, victron::write(cPath[i], 1) ? "" : "Not connected to the GX device");
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    victron::write(cPath[i], 0);
  }
}

static lv_obj_t* ctlPill(lv_obj_t* parent, lv_event_cb_t cb) {
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, LV_PCT(100), 46);
  lv_obj_set_style_bg_color(b, C_BG, 0);
  lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 25, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_t* l = label(b, &lv_font_montserrat_20, C_INK, "");
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  return l;
}

#ifndef GC_43  // the 4.3" backlight is only on or off
static void brightnessStep(int d) {
  const int b = net::settings().brightness;
  net::setBrightness((uint8_t)LV_MAX(5, LV_MIN(100, (b / 10 + d) * 10)));
}
#endif

void buildControls(lv_obj_t* page) {
  pageTitle(page, "Controls");
  // the GX device's switches: two columns of three
  for (int i = 0; i < MAX_SWITCHES; i++) {
    lv_obj_t* r = cRow[i] = tile(page, 32 + (i % 2) * 316, 56 + (i / 2) * 88, 300, 76);
    lv_obj_set_style_pad_hor(r, 18, 0);
    lv_obj_set_style_pad_ver(r, 0, 0);
    cName[i] = label(r, &lv_font_montserrat_22, C_INK, "");
    lv_obj_set_width(cName[i], 170);
    lv_label_set_long_mode(cName[i], LV_LABEL_LONG_DOT);
    lv_obj_align(cName[i], LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* sw = cSw[i] = lv_switch_create(r);
    lv_obj_set_size(sw, 80, 42);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(sw, C_FAINT, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, C_GOOD, (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
    lv_obj_add_event_cb(sw, switchTap, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)i);
    lv_obj_t* h = cHold[i] = lv_btn_create(r);
    lv_obj_set_size(h, 96, 46);
    lv_obj_align(h, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_radius(h, 23, 0);
    lv_obj_set_style_shadow_width(h, 0, 0);
    lv_obj_set_style_bg_color(h, C_FAINT, 0);
    lv_obj_set_style_bg_color(h, C_GOOD, LV_STATE_PRESSED);
    lv_obj_t* hl = label(h, &lv_font_montserrat_20, C_INK, "Hold");
    lv_obj_center(hl);
    lv_obj_add_event_cb(h, holdEvent, LV_EVENT_ALL, (void*)(intptr_t)i);
    lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
  }
  cNone = label(page, &lv_font_montserrat_20, C_MUTED,
                "Nothing to switch yet.\n\nOn the GX device, set a relay's function to Manual\n(Settings, Relay), or add a switch output such as\na SmartSwitch or GX IO-Extender.");
  lv_obj_set_pos(cNone, 32, 64);
  cNote = label(page, &lv_font_montserrat_18, C_WARN, "");
  lv_obj_set_width(cNote, 616);
  lv_label_set_long_mode(cNote, LV_LABEL_LONG_WRAP);
  lv_obj_set_pos(cNote, 32, 326);

  // this screen
  lv_obj_t* side = tile(page, W - 32 - 316, 8, 316, BODY_H - 24);
  lv_obj_set_flex_flow(side, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(side, 6, 0);
  label(side, &lv_font_montserrat_18, C_MUTED, "This screen");
#ifndef GC_43  // the 4.3" backlight is only on or off
  lv_obj_t* br = plain(side);
  lv_obj_set_size(br, LV_PCT(100), 50);
  auto step = [&](const char* sym, lv_align_t al, lv_event_cb_t cb) {
    lv_obj_t* b = lv_btn_create(br);
    lv_obj_set_size(b, 64, 50);
    lv_obj_align(b, al, 0, 0);
    lv_obj_set_style_bg_color(b, C_BG, 0);
    lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 25, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = label(b, &lv_font_montserrat_22, C_INK, sym);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  };
  step(LV_SYMBOL_MINUS, LV_ALIGN_LEFT_MID, [](lv_event_t*) { brightnessStep(-1); });
  step(LV_SYMBOL_PLUS, LV_ALIGN_RIGHT_MID, [](lv_event_t*) { brightnessStep(+1); });
  cBright = label(br, &lv_font_montserrat_20, C_INK, "");
  lv_obj_align(cBright, LV_ALIGN_CENTER, 0, 0);
#else
  cBright = nullptr;
#endif
  cTheme = ctlPill(side, [](lv_event_t*) { net::setTheme((uint8_t)((net::settings().theme + 1) % 3)); });
  cPal = ctlPill(side, [](lv_event_t*) { net::setPalette((uint8_t)((net::settings().palette + 1) % PALETTES)); });
  cHome = ctlPill(side, [](lv_event_t*) { net::setHomeStyle((uint8_t)((net::settings().homeStyle + 1) % HOME_STYLES)); });
  cDim = ctlPill(side, [](lv_event_t*) {
    const uint8_t cur = net::settings().dimAfterMin;
    int i = 0;
    while (i < 5 && DIM_CHOICES[i] != cur) i++;
    net::setDimAfter(DIM_CHOICES[(i + 1) % 5]);
  });
  cSleep = ctlPill(side, [](lv_event_t*) {
    const uint8_t cur = net::settings().sleepAfterMin;
    int i = 0;
    while (i < 6 && SLEEP_CHOICES[i] != cur) i++;
    net::setSleepAfter(SLEEP_CHOICES[(i + 1) % 6]);
  });
  lv_label_set_text(ctlPill(side, [](lv_event_t*) { wifiOpen(); }), LV_SYMBOL_WIFI "  Change Wi-Fi");
}

void updateControls(const Live& l, const Settings& s) {
  const int n = fresh(l) ? l.nSwitches : 0;
  for (int i = 0; i < MAX_SWITCHES; i++) {
    show(cRow[i], i < n);
    if (i >= n) continue;
    const Switch& w = l.switches[i];
    if (strcmp(cPath[i], w.path)) {  // a different switch in this row now
      snprintf(cPath[i], sizeof cPath[i], "%s", w.path);
      cAt[i] = 0;
    }
    lv_label_set_text(cName[i], w.name);
    show(cSw[i], !w.momentary);
    show(cHold[i], w.momentary);
    // after a tap, wait up to 6 s for the GX device to follow before showing its state again
    if (cAt[i]) {
      if (w.state == cWant[i]) {
        cAt[i] = 0;
      } else if (lv_tick_elaps(cAt[i]) > 6000) {
        cAt[i] = 0;
        lv_label_set_text(cNote, s.link == LINK_VRM ? "The GX device didn't switch it. Through VRM the access token needs Full Control."
                                                    : "The GX device didn't switch it. Is the relay's function set to Manual?");
      }
    }
    if (!cAt[i]) w.state == 1 ? lv_obj_add_state(cSw[i], LV_STATE_CHECKED) : lv_obj_clear_state(cSw[i], LV_STATE_CHECKED);
  }
  show(cNone, n == 0);
  if (cBright) lv_label_set_text_fmt(cBright, "Brightness %d%%", s.brightness);
  lv_label_set_text_fmt(cTheme, "Theme: %s", THEME_NAMES[s.theme % 3]);
  lv_label_set_text_fmt(cPal, "Colours: %s", PALETTE_NAMES[s.palette % PALETTES]);
  lv_label_set_text_fmt(cHome, "Home: %s", HOME_STYLE_NAMES[s.homeStyle % HOME_STYLES]);
  if (s.dimAfterMin) lv_label_set_text_fmt(cDim, "Dim after %u min", s.dimAfterMin);
  else lv_label_set_text(cDim, "Never dims");
  if (s.sleepAfterMin) lv_label_set_text_fmt(cSleep, "Sleep after %u min", s.sleepAfterMin);
  else lv_label_set_text(cSleep, "Never sleeps");
}

// ============================================================================
// Today: energy in and out so far today (counted by the screen)
// ============================================================================
static lv_obj_t *tSolar, *tAcIn, *tAcInCap, *tAcLoad, *tDcLoad, *tChg, *tDis, *tSplit, *tNote;
static lv_obj_t *tBarSolar, *tBarAc, *tBarBatt;

void buildToday(lv_obj_t* page) {
  pageTitle(page, "Today");
  const int tw = (W - 64 - 3 * 16) / 4;
  auto x = [&](int i) { return 32 + i * (tw + 16); };
  tSolar = statTile(page, x(0), 56, tw, 120, "Solar made", &eh_num_56, C_SOLAR, "kWh");
  tAcIn = statTile(page, x(1), 56, tw, 120, "From AC", &eh_num_56, C_ACIN, "kWh", nullptr, &tAcInCap);
  tAcLoad = statTile(page, x(2), 56, tw, 120, "AC loads", &eh_num_56, C_LOAD, "kWh");
  tDcLoad = statTile(page, x(3), 56, tw, 120, "DC loads", &eh_num_56, C_DC, "kWh");
  tChg = statTile(page, x(0), 192, tw, 100, "Into battery", &lv_font_montserrat_40, C_BATT, "kWh");
  tDis = statTile(page, x(1), 192, tw, 100, "Out of battery", &lv_font_montserrat_40, C_BATT, "kWh");

  // where today's energy came from: one bar, solar vs AC input vs battery
  lv_obj_t* t = tile(page, x(2), 192, 2 * tw + 16, 100);
  label(t, &lv_font_montserrat_18, C_MUTED, "Where today's energy came from");
  lv_obj_t* bar = plain(t);
  lv_obj_set_size(bar, LV_PCT(100), 18);
  lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, 0, -24);
  lv_obj_set_style_radius(bar, 9, 0);
  lv_obj_set_style_clip_corner(bar, true, 0);
  lv_obj_set_style_bg_color(bar, C_FAINT, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  for (auto* p : {&tBarSolar, &tBarAc, &tBarBatt}) {
    *p = plain(bar);
    lv_obj_set_height(*p, LV_PCT(100));
    lv_obj_set_style_bg_opa(*p, LV_OPA_COVER, 0);
  }
  lv_obj_set_style_bg_color(tBarSolar, C_SOLAR, 0);
  lv_obj_set_style_bg_color(tBarAc, C_ACIN, 0);
  lv_obj_set_style_bg_color(tBarBatt, C_BATT, 0);
  tSplit = label(t, &lv_font_montserrat_16, C_MUTED, "");
  lv_label_set_recolor(tSplit, true);
  lv_obj_align(tSplit, LV_ALIGN_BOTTOM_LEFT, 0, 4);

  tNote = label(page, &lv_font_montserrat_18, C_MUTED, "");
  lv_obj_set_width(tNote, W - 64);
  lv_label_set_long_mode(tNote, LV_LABEL_LONG_WRAP);
  lv_label_set_recolor(tNote, true);
  lv_obj_set_pos(tNote, 32, 312);
}

void updateToday(const Live& l, bool) {
  const Settings s = net::settings();
  const DayRecord d = data::today();
  lv_label_set_text_fmt(tAcInCap, "From %s", acInLower(l, s));
  if (!d.date) {
    for (lv_obj_t* o : {tSolar, tAcIn, tAcLoad, tDcLoad}) lv_label_set_text(o, DASH);
    for (lv_obj_t* o : {tChg, tDis}) lv_label_set_text(o, "-");
    lv_label_set_text(tSplit, "");
    lv_label_set_text(tNote, "Waiting for the clock to be set (needs internet).");
    return;
  }
  // the chargers' own count is better for solar when there is one
  const float solar = fresh(l) && !std::isnan(l.solarToday) ? l.solarToday : d.solar;
  setKwh(tSolar, solar);
  setKwh(tAcIn, d.acIn);
  setKwh(tAcLoad, d.acLoad);
  setKwh(tDcLoad, d.dcLoad);
  lv_label_set_text_fmt(tChg, "%.2f", d.chg);
  lv_label_set_text_fmt(tDis, "%.2f", d.dis);
  const float total = solar + d.acIn + d.dis;
  const int ws = total > 0.01f ? (int)lroundf(solar / total * 100) : 0;
  const int wa = total > 0.01f ? (int)lroundf(d.acIn / total * 100) : 0;
  const int wb = total > 0.01f ? std::max(0, 100 - ws - wa) : 0;
  lv_obj_set_width(tBarSolar, LV_PCT(ws));
  lv_obj_set_width(tBarAc, LV_PCT(wa));
  lv_obj_set_width(tBarBatt, LV_PCT(wb));
  lv_label_set_text_fmt(tSplit, "#%s Solar %d%%#    #%s %s %d%%#    #%s Battery %d%%#", hx(C_SOLAR), ws, hx(C_ACIN), acInName(l, s), wa, hx(C_BATT), wb);
  char y[64] = "";
  if (fresh(l) && !std::isnan(l.solarYesterday)) snprintf(y, sizeof y, "Yesterday the panels made %.2f kWh.  ", l.solarYesterday);
  const float used = d.house();
  lv_label_set_text_fmt(tNote, "%sAltogether %.2f kWh used today%s", y, used,
                        d.socMax >= 0 ? (std::string("; battery between ") + std::to_string((int)lroundf(d.socMin)) + "% and " +
                                         std::to_string((int)lroundf(d.socMax)) + "%.").c_str()
                                      : ".");
}

// ============================================================================
// History: 1 day of power, or 7 / 30 days of daily energy
// ============================================================================
static Seg hRange;
static const char* H_MAP[] = {"1 day", "7 days", "30 days", ""};
static const int H_VALUES[] = {1, 7, 30};
static ChartBox hLine, hBars;
static lv_chart_series_t *hlSolar, *hlLoad, *hlAcIn, *hlSoc, *hbSolar, *hbLoad, *hbAcIn;
static lv_obj_t *hTitle, *hLegend;
static constexpr int H_POINTS = 144;  // 10-minute buckets

void buildHistory(lv_obj_t* page) {
  hTitle = pageTitle(page, "Last 24 hours");
  makeSeg(page, hRange, H_MAP, H_VALUES, 0);
  makeChart(page, hLine, LV_CHART_TYPE_LINE, 24, 78, W - 56, 290, 9);
  lv_chart_set_point_count(hLine.chart, H_POINTS);
  lv_chart_set_axis_tick(hLine.chart, LV_CHART_AXIS_SECONDARY_Y, 0, 0, 3, 1, true, 50);
  lv_chart_set_range(hLine.chart, LV_CHART_AXIS_SECONDARY_Y, 0, 100);
  lv_obj_set_width(hLine.chart, W - 56 - 90 - 56);
  hlSolar = lv_chart_add_series(hLine.chart, C_SOLAR, LV_CHART_AXIS_PRIMARY_Y);
  hlLoad = lv_chart_add_series(hLine.chart, C_LOAD, LV_CHART_AXIS_PRIMARY_Y);
  hlAcIn = lv_chart_add_series(hLine.chart, C_ACIN, LV_CHART_AXIS_PRIMARY_Y);
  hlSoc = lv_chart_add_series(hLine.chart, C_BATT, LV_CHART_AXIS_SECONDARY_Y);

  makeChart(page, hBars, LV_CHART_TYPE_BAR, 24, 78, W - 56, 290, 30);
  hBars.ydiv = 100;
  hBars.yfmt = "%.1f kWh";
  hbSolar = lv_chart_add_series(hBars.chart, C_SOLAR, LV_CHART_AXIS_PRIMARY_Y);
  hbLoad = lv_chart_add_series(hBars.chart, C_LOAD, LV_CHART_AXIS_PRIMARY_Y);
  hbAcIn = lv_chart_add_series(hBars.chart, C_ACIN, LV_CHART_AXIS_PRIMARY_Y);

  hLegend = label(page, &lv_font_montserrat_18, C_MUTED, "");
  lv_label_set_recolor(hLegend, true);
  lv_obj_set_pos(hLegend, 32, BODY_H - 34);
}

void updateHistory(const Live& l, bool full) {
  if (!full && !hRange.changed) return;
  hRange.changed = false;
  const Settings s = net::settings();
  const char* acName = acInName(l, s);
  const char* acLower = acInLower(l, s);
  const int n = hRange.value;
  const bool day = n == 1;
  lv_obj_add_flag(day ? hBars.chart : hLine.chart, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(day ? hLine.chart : hBars.chart, LV_OBJ_FLAG_HIDDEN);
  for (int i = 0; i < hBars.nx; i++) lv_obj_add_flag(hBars.xlabels[i], LV_OBJ_FLAG_HIDDEN);
  for (int i = 0; i < hLine.nx; i++) lv_obj_add_flag(hLine.xlabels[i], LV_OBJ_FLAG_HIDDEN);

  if (day) {
    lv_label_set_text(hTitle, "Last 24 hours");
    static MinuteSample* m = (MinuteSample*)malloc(sizeof(MinuteSample) * 24 * 60);  // ~35 KB: goes to PSRAM
    const int cnt = m ? data::minutes(m, 24 * 60) : 0;
    const uint32_t now = (uint32_t)time(nullptr), start = now - 24 * 3600;
    static float sv[H_POINTS], hv[H_POINTS], gv[H_POINTS], cv[H_POINTS];
    static int k[H_POINTS];
    for (int i = 0; i < H_POINTS; i++) sv[i] = hv[i] = gv[i] = cv[i] = 0, k[i] = 0;
    float hi = 0.1f, lo = 0;
    for (int i = 0; i < cnt; i++) {
      if (m[i].t < start) continue;
      const int b = std::min(H_POINTS - 1, (int)((m[i].t - start) / 600));
      sv[b] += m[i].solar, hv[b] += m[i].house, gv[b] += m[i].acIn, cv[b] += m[i].soc, k[b]++;
    }
    for (int i = 0; i < H_POINTS; i++) {
      if (!k[i]) continue;
      sv[i] /= k[i], hv[i] /= k[i], gv[i] /= k[i], cv[i] /= k[i];
      hi = fmaxf(hi, fmaxf(sv[i], fmaxf(hv[i], gv[i])));
      lo = fminf(lo, gv[i]);
    }
    // the axis in W for small systems, kW for big ones; values are kept in W (or 10 W) to fit the chart
    static const int stepsW[] = {100, 200, 300, 500, 800, 1000, 1500, 2000, 3000, 4000, 5000, 8000, 10000, 15000, 20000, 30000};
    const int top = niceMax(hi * 1000, stepsW, 16);
    const int bottom = lo < -0.01f ? -niceMax(-lo * 1000, stepsW, 16) : 0;
    const float scale = top > 30000 ? 0.1f : 1.0f;  // stay inside the chart's 16-bit values
    hLine.ydiv = top >= 2000 ? 1000 * scale : scale;
    hLine.yfmt = top >= 2000 ? "%.1f kW" : "%.0f W";
    for (int i = 0; i < H_POINTS; i++) {
      if (!k[i]) {
        hlSolar->y_points[i] = hlLoad->y_points[i] = hlAcIn->y_points[i] = hlSoc->y_points[i] = LV_CHART_POINT_NONE;
        continue;
      }
      hlSolar->y_points[i] = (lv_coord_t)lroundf(sv[i] * 1000 * scale);
      hlLoad->y_points[i] = (lv_coord_t)lroundf(hv[i] * 1000 * scale);
      hlAcIn->y_points[i] = (lv_coord_t)lroundf(gv[i] * 1000 * scale);
      hlSoc->y_points[i] = (lv_coord_t)lroundf(cv[i]);
    }
    lv_chart_set_range(hLine.chart, LV_CHART_AXIS_PRIMARY_Y, (lv_coord_t)(bottom * scale), (lv_coord_t)(top * scale));
    const int lines = bottom < 0 ? 7 : 6;
    lv_chart_set_axis_tick(hLine.chart, LV_CHART_AXIS_PRIMARY_Y, 0, 0, lines, 1, true, 90);
    lv_chart_set_div_line_count(hLine.chart, lines, 0);
    lv_chart_refresh(hLine.chart);
    static char lab[9][12];
    const char* texts[9];
    for (int i = 0; i < 9; i++) {
      const time_t t = start + i * 3 * 3600;
      struct tm tm;
      localtime_r(&t, &tm);
      strftime(lab[i], sizeof lab[i], "%l %p", &tm);
      texts[i] = lab[i][0] == ' ' ? lab[i] + 1 : lab[i];
    }
    placeXLabels(hLine, 8, texts);
    if (cnt)
      lv_label_set_text_fmt(hLegend, "#%s " LV_SYMBOL_STOP "# Solar     #%s " LV_SYMBOL_STOP "# Loads     #%s " LV_SYMBOL_STOP "# %s     #%s " LV_SYMBOL_STOP "# Battery %%",
                            hx(C_SOLAR), hx(C_LOAD), hx(C_ACIN), acName, hx(C_BATT));
    else
      lv_label_set_text(hLegend, "Collecting data... the graph fills in as readings come in.");
    return;
  }

  lv_label_set_text_fmt(hTitle, "Last %d days", n);
  static DayRecord d[30];
  data::days(d, n);
  float peak = 0.1f, solar = 0, used = 0, acIn = 0;
  for (int i = 0; i < n; i++) {
    if (!d[i].date) continue;
    peak = fmaxf(peak, fmaxf(d[i].solar, fmaxf(d[i].house(), d[i].acIn)));
    solar += d[i].solar, used += d[i].house(), acIn += d[i].acIn;
  }
  // in hundredths of a kWh so small days still show
  static const int steps[] = {10, 20, 50, 100, 200, 300, 500, 1000, 2000, 3000, 5000, 10000, 20000, 30000};
  const int top = niceMax(peak * 100, steps, 14);
  hBars.yfmt = top >= 1000 ? "%.0f kWh" : "%.1f kWh";
  lv_chart_set_point_count(hBars.chart, n);
  lv_chart_set_range(hBars.chart, LV_CHART_AXIS_PRIMARY_Y, 0, top);
  lv_chart_set_axis_tick(hBars.chart, LV_CHART_AXIS_PRIMARY_Y, 0, 0, 6, 1, true, 90);
  lv_chart_set_div_line_count(hBars.chart, 6, 0);
  lv_obj_set_style_pad_column(hBars.chart, n <= 7 ? 30 : 3, 0);
  static char labels[30][24];
  const char* texts[30];
  for (int i = 0; i < n; i++) {
    hbSolar->y_points[i] = d[i].date ? (lv_coord_t)lroundf(d[i].solar * 100) : LV_CHART_POINT_NONE;
    hbLoad->y_points[i] = d[i].date ? (lv_coord_t)lroundf(d[i].house() * 100) : LV_CHART_POINT_NONE;
    hbAcIn->y_points[i] = d[i].date ? (lv_coord_t)lroundf(d[i].acIn * 100) : LV_CHART_POINT_NONE;
    const int ago = n - 1 - i;
    if (n <= 7 || ago % 5 == 0) dayLabel(labels[i], sizeof labels[i], ago, n);
    else labels[i][0] = 0;
    texts[i] = labels[i];
  }
  lv_chart_refresh(hBars.chart);
  placeXLabels(hBars, n, texts);
  lv_label_set_text_fmt(hLegend,
                        "#%s " LV_SYMBOL_STOP "# Solar #%s %.1f kWh#     #%s " LV_SYMBOL_STOP "# Loads #%s %.1f kWh#     #%s " LV_SYMBOL_STOP "# From %s #%s %.1f kWh#",
                        hx(C_SOLAR), hx(C_INK), solar, hx(C_LOAD), hx(C_INK), used, hx(C_ACIN), acLower, hx(C_INK), acIn);
}

void setRanges(int history) {
  for (int i = 0; i < 3; i++)
    if (hRange.values[i] == history) {
      lv_btnmatrix_set_btn_ctrl(hRange.obj, i, LV_BTNMATRIX_CTRL_CHECKED);
      hRange.value = history;
      hRange.changed = true;
    }
}

}  // namespace ui

#ifdef GC_SIM
void simCharger(int n) { ui::simCharger(n); }
#endif
