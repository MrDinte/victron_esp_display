// The on-screen dashboard (LVGL). Swipe left/right (or turn the knob) between pages.
#pragma once

namespace ui {
void create();
/** Refresh values from liveGet(); call a couple of times a second. */
void update();
/** Jump to a page (0 = Now). */
void showPage(int page);
/** Turn the knob: + clockwise (next page), - anticlockwise. The 7" has no knob. */
void knob(int clicks);
/** Rebuild every page (after the colours change). */
void rebuild();
/** Choose the History range in days (1, 7 or 30); used by the PC renderer. */
void setRanges(int history);
#ifdef GC_SIM
/** PC renderer: show the on-screen Wi-Fi picker (0 off, 1 list, 2 password, 3 name, 4 joining). */
void simWifiPicker(int view, int keyPage, const char* picked, const char* typed);
#endif
}  // namespace ui
