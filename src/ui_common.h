// Shared look and helpers for both screen layouts (ui.cpp + ui_pages.cpp for the 7",
// ui_round.cpp for the 1.8" round knob).
#pragma once

#include <lvgl.h>

#include "compat.h"
#include "data.h"
#include "model.h"
#include "net.h"
#include "ota.h"
#include "screen_size.h"

LV_FONT_DECLARE(eh_num_76);
LV_FONT_DECLARE(eh_num_56);
LV_FONT_DECLARE(eh_icons_44);
LV_FONT_DECLARE(eh_icons_28);

// Icon glyphs in eh_icons_44 / eh_icons_28 (Font Awesome 5 Free)
#define ICON_SUN "\xEF\x86\x85"
#define ICON_HOME "\xEF\x80\x95"
#define ICON_BATT "\xEF\x89\x80"
#define ICON_BOLT "\xEF\x83\xA7"
#define ICON_PANEL "\xEF\x96\xBA"
#define ICON_PLUG "\xEF\x87\xA6"
#define ICON_COG "\xEF\x80\x93"
#define ICON_TOWER "\xEF\x94\x99"
#define ICON_BULB "\xEF\x83\xAB"
#define ICON_WATER "\xEF\x81\x83"
#define ICON_THERMO "\xEF\x8B\x89"
#define ICON_CARBATT "\xEF\x97\x9F"
#define ICON_FUEL "\xEF\x94\xAF"
#define ICON_SNOW "\xEF\x8B\x9C"
#define ICON_FIRE "\xEF\x81\xAD"
#define ICON_STATION "\xEF\x97\xA7"
#define ICON_SHIP "\xEF\x88\x9A"
#define ICON_CAR "\xEF\x86\xB9"

namespace ui {

// Current palette (set by applyPalette); new UI must use only these.
inline lv_color_t C_BG, C_TILE, C_INK, C_MUTED, C_FAINT;
inline lv_color_t C_ACCENT;  // buttons, highlights
inline lv_color_t C_SOLAR, C_ACIN, C_BATT, C_LOAD, C_DC;  // the five parts of the system
inline lv_color_t C_GOOD, C_WARN, C_BAD;

constexpr float IDLE_KW = 0.005f;  // 5 W: below this a flow counts as idle
#ifdef GC_43
// The 4.3" uses the 7" layouts scaled by 25/32 (ui_scale.h): sizes in ui.cpp / ui_pages.cpp are
// 7" pixels, and the screen is 1024 x 614 of them.
constexpr int W = board::SCREEN_W * 32 / 25, H = board::SCREEN_H * 32 / 25;
#else
constexpr int W = board::SCREEN_W, H = board::SCREEN_H;
#endif
constexpr int TOP_H = 72, BOT_H = 64;
constexpr int BODY_H = H - TOP_H - BOT_H;  // 464 on the 7"

/** Switch colours (index into PALETTE_NAMES), light or dark. Call before building the screen. */
void applyPalette(int palette, bool light = false);
/** A colour as "rrggbb" for LVGL recolour text (#rrggbb text#). */
const char* hx(lv_color_t c);

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text = "");
lv_obj_t* plain(lv_obj_t* parent);

/** Power for people: "245" + "W", or "2.45" + "kW" (the sign is dropped). */
void fmtPower(char* val, size_t vn, const char** unit, float kw);
/** "245 W" / "2.45 kW" in one string. */
void fmtPowerUnit(char* buf, size_t n, float kw);
/** "21.4 C" or "70.5 F" (the fonts have no degree sign: a small superscript o is used). */
void fmtTemp(char* buf, size_t n, float c, bool celsius);
/** "2 h 6 min"; false (nothing written) when not known. */
bool duration(char* buf, size_t n, float minutes);
/** What the AC input is called: AC (default), Shore, Grid or Generator (phone settings, or as the GX says). */
const char* acInName(const Live& l, const Settings& s);
/** The same in lower case for the middle of a sentence ("On shore power"). */
const char* acInLower(const Live& l, const Settings& s);
/** Icon glyph for a tank's fluid. */
const char* tankIcon(int fluid);
/** Battery charge low (at or below the warning level)? */
bool socLow(const Live& l, const Settings& s);
/** Fresh reading from the GX device (or demo). */
bool fresh(const Live& l);

/** The one-line status ("On shore power - charging") and its colour; `brief` for the round screen. */
struct StatusNow {
  char text[64] = "";
  lv_color_t color;
};
StatusNow statusNow(const Live& l, const Settings& s, bool brief);

/** How evenly parallel packs share the work (Batteries page). */
struct PackSharing {
  bool have = false;             // 2+ packs with current and voltage
  float share[MAX_PACKS] = {};   // % of the total current each pack carries (NAN when idle)
  float dV = NAN;                // highest - lowest pack voltage
  float dSoc = NAN;              // highest - lowest SOC
  int level = 0;                 // 0 even, 1 uneven (worth a look)
  char text[64] = "";            // "Sharing evenly" / "Uneven: 62% / 38% of the current"
};
PackSharing packSharing(const Live& l);
/** Lowest and highest cell of a pack (index, volts); false when no cells are known. */
bool packCells(const Pack& p, int& lo, int& hi);

// 7" pages in ui_pages.cpp; update functions are cheap unless `full` is set
void buildBattery(lv_obj_t* page);
void updateBattery(const Live& l, bool full);
void buildSolar(lv_obj_t* page);
void updateSolar(const Live& l, bool full);
void buildAc(lv_obj_t* page);
void updateAc(const Live& l, bool full);
void buildTanks(lv_obj_t* page);
void updateTanks(const Live& l, bool full);
void buildToday(lv_obj_t* page);
void updateToday(const Live& l, bool full);
void buildHistory(lv_obj_t* page);
void updateHistory(const Live& l, bool full);

}  // namespace ui
