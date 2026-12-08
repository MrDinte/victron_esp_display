// The 7" / 4.3" pages beyond "Now": Controls, Battery, Solar, AC (inverter/charger and AC
// input), Tanks, Sensors, Today and History.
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
// Solar: today, yesterday, now, and each charger
// ============================================================================
static constexpr int MP_ROWS = MAX_MPPT;
static lv_obj_t *sNow, *sNowUnit, *sToday, *sYday, *sNone;
static lv_obj_t *sRow[MP_ROWS], *sName[MP_ROWS], *sState[MP_ROWS], *sPv[MP_ROWS], *sPow[MP_ROWS], *sDay[MP_ROWS];

void buildSolar(lv_obj_t* page) {
  pageTitle(page, "Solar");
  const int tw = (W - 64 - 2 * 16) / 3;
  sNow = statTile(page, 32, 56, tw, 120, "Now", &eh_num_56, C_SOLAR, "W", &sNowUnit);
  sToday = statTile(page, 32 + tw + 16, 56, tw, 120, "Today", &eh_num_56, C_SOLAR, "kWh");
  sYday = statTile(page, 32 + 2 * (tw + 16), 56, tw, 120, "Yesterday", &eh_num_56, C_INK, "kWh");

  // table of chargers: name, state, panel voltage, power, today
  lv_obj_t* head = plain(page);
  lv_obj_set_pos(head, 32, 194);
  lv_obj_set_size(head, W - 64, 30);
  static const char* H[] = {"Charger", "State", "Panels", "Power", "Today"};
  static const int X[] = {0, 380, 560, 700, 840};
  for (int i = 0; i < 5; i++) {
    lv_obj_t* h = label(head, &lv_font_montserrat_16, C_MUTED, H[i]);
    lv_obj_set_pos(h, X[i], 4);
  }
  for (int r = 0; r < MP_ROWS; r++) {
    sRow[r] = plain(page);
    lv_obj_set_pos(sRow[r], 32, 226 + r * 54);
    lv_obj_set_size(sRow[r], W - 64, 52);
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
    sName[r] = cell(X[0], 360, &lv_font_montserrat_22, C_INK);
    sState[r] = cell(X[1], 170, &lv_font_montserrat_20, C_MUTED);
    sPv[r] = cell(X[2], 130, &lv_font_montserrat_20, C_MUTED);
    sPow[r] = cell(X[3], 130, &lv_font_montserrat_22, C_SOLAR);
    sDay[r] = cell(X[4], 120, &lv_font_montserrat_22, C_INK);
  }
  sNone = label(page, &lv_font_montserrat_20, C_MUTED, "No solar chargers found on the GX device.");
  lv_obj_set_pos(sNone, 32, 240);
}

void updateSolar(const Live& l, bool) {
  const bool ok = fresh(l);
  char v[16];
  const char* u;
  fmtPower(v, sizeof v, &u, l.solar);
  lv_label_set_text(sNow, ok ? v : DASH);
  lv_label_set_text(sNowUnit, u);
  setKwh(sToday, ok ? l.solarToday : NAN);
  setKwh(sYday, ok ? l.solarYesterday : NAN);
  const int n = ok ? l.nMppt : 0;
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
  }
  if (ok && n == 0) lv_obj_clear_flag(sNone, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(sNone, LV_OBJ_FLAG_HIDDEN);
}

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

// ============================================================================
// Tanks & temperatures
// ============================================================================
static constexpr int TANK_BAR_H = 300;
static lv_obj_t *tkBox[MAX_TANKS], *tkFill[MAX_TANKS], *tkIcon[MAX_TANKS], *tkPct[MAX_TANKS], *tkName[MAX_TANKS], *tkLeft[MAX_TANKS];
static lv_obj_t* tkNone;
static int tkPlaced = -1;  // how many tanks the bars are centred for

void buildTanks(lv_obj_t* page) {
  pageTitle(page, "Tanks");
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
// Controls: relays and switch outputs on the GX device, then this screen's settings
// ============================================================================
static lv_obj_t *cRow[MAX_SWITCHES], *cName[MAX_SWITCHES], *cSw[MAX_SWITCHES], *cHold[MAX_SWITCHES], *cNone, *cNote;
static lv_obj_t *cBright, *cTheme, *cPal, *cDim, *cSleep;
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
  lv_obj_set_size(b, LV_PCT(100), 50);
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
  lv_obj_set_style_pad_row(side, 8, 0);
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
