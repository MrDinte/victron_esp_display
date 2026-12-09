// The 7" pages (ui.cpp, ui_pages.cpp) are laid out for 1024x600. The 4.3" (800x480) shows the
// very same pages scaled by 25/32: included last in those two files, this header scales every
// size and position they pass to LVGL and swaps each font for one 25/32 the size.
// On the 7" it changes nothing.
// The 4" ES3C40P (GC_40, 480x320) shows the round knob's pages (ui_round.cpp, 360x360) the same
// way, scaled by 8/9 into a 320x320 square in the middle of the screen.
//
// So code in ui.cpp / ui_pages.cpp works in 7" pixels throughout ("design units"): ui::W and
// ui::H are the screen in them (1024 x 614 on the 4.3"). Values read back from LVGL
// (lv_obj_get_x, scroll positions) are real pixels: to set one back unscaled, call the function
// with its name in brackets, e.g. (lv_obj_set_pos)(obj, x, y), which skips the macro.
#pragma once

#include "ui_common.h"

namespace ui {
#if defined(GC_43) || defined(GC_40)
#ifdef GC_43
constexpr int SCALE_NUM = 25, SCALE_DEN = 32;
#else
constexpr int SCALE_NUM = 8, SCALE_DEN = 9;
#endif
/** A design size or position on this screen. LV_PCT, LV_SIZE_CONTENT and LV_RADIUS_CIRCLE pass through. */
constexpr lv_coord_t px(int v) {
  return (LV_COORD_IS_SPEC(v) || v >= 0x1FFF || v <= -0x1FFF)
             ? (lv_coord_t)v
             : (lv_coord_t)((v * SCALE_NUM + (v >= 0 ? SCALE_DEN / 2 : -SCALE_DEN / 2)) / SCALE_DEN);
}
#else
constexpr lv_coord_t px(int v) { return (lv_coord_t)v; }
#endif
}  // namespace ui

#if defined(GC_43) || defined(GC_40)
// ---- sizes and positions ----
#define lv_obj_set_size(o, w, h) (lv_obj_set_size)(o, ui::px(w), ui::px(h))
#define lv_obj_set_width(o, w) (lv_obj_set_width)(o, ui::px(w))
#define lv_obj_set_height(o, h) (lv_obj_set_height)(o, ui::px(h))
#define lv_obj_set_pos(o, x, y) (lv_obj_set_pos)(o, ui::px(x), ui::px(y))
#define lv_obj_set_x(o, x) (lv_obj_set_x)(o, ui::px(x))
#define lv_obj_set_y(o, y) (lv_obj_set_y)(o, ui::px(y))
#define lv_obj_align(o, a, x, y) (lv_obj_align)(o, a, ui::px(x), ui::px(y))
#define lv_obj_align_to(o, b, a, x, y) (lv_obj_align_to)(o, b, a, ui::px(x), ui::px(y))
#define lv_obj_set_ext_click_area(o, s) (lv_obj_set_ext_click_area)(o, ui::px(s))
#define lv_obj_scroll_by_bounded(o, x, y, a) (lv_obj_scroll_by_bounded)(o, ui::px(x), ui::px(y), a)
#define lv_qrcode_create(p, s, d, l) (lv_qrcode_create)(p, ui::px(s), d, l)
#define lv_chart_set_axis_tick(o, ax, ml, nl, mc, nc, le, ds) (lv_chart_set_axis_tick)(o, ax, ui::px(ml), ui::px(nl), mc, nc, le, ui::px(ds))
// ---- style sizes ----
#define VT_SCALED_STYLE(name, o, v, s) (name)(o, ui::px(v), s)
#define lv_obj_set_style_radius(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_radius, o, v, s)
#define lv_obj_set_style_border_width(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_border_width, o, v, s)
#define lv_obj_set_style_outline_width(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_outline_width, o, v, s)
#define lv_obj_set_style_shadow_width(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_shadow_width, o, v, s)
#define lv_obj_set_style_pad_all(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_all, o, v, s)
#define lv_obj_set_style_pad_hor(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_hor, o, v, s)
#define lv_obj_set_style_pad_ver(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_ver, o, v, s)
#define lv_obj_set_style_pad_top(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_top, o, v, s)
#define lv_obj_set_style_pad_bottom(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_bottom, o, v, s)
#define lv_obj_set_style_pad_left(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_left, o, v, s)
#define lv_obj_set_style_pad_right(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_right, o, v, s)
#define lv_obj_set_style_pad_row(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_row, o, v, s)
#define lv_obj_set_style_pad_column(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_column, o, v, s)
#define lv_obj_set_style_pad_gap(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_pad_gap, o, v, s)
#define lv_obj_set_style_line_width(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_line_width, o, v, s)
#define lv_obj_set_style_arc_width(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_arc_width, o, v, s)
#define lv_obj_set_style_max_width(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_max_width, o, v, s)
#define lv_obj_set_style_text_line_space(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_text_line_space, o, v, s)
#define lv_obj_set_style_size(o, v, s) VT_SCALED_STYLE(lv_obj_set_style_size, o, v, s)

// ---- fonts: each one scaled the same (or the nearest built-in size) ----
LV_FONT_DECLARE(eh_num_44);
LV_FONT_DECLARE(eh_num_68);
LV_FONT_DECLARE(eh_num_50);
LV_FONT_DECLARE(eh_icons_34);
LV_FONT_DECLARE(eh_icons_22);
namespace ui::f43 {
#ifdef GC_43  // 25/32 (Montserrat 12 isn't built, so 16 and 18 both become 14)
inline const lv_font_t& m14 = lv_font_montserrat_14;
inline const lv_font_t& m16 = lv_font_montserrat_14;
inline const lv_font_t& m18 = lv_font_montserrat_14;
inline const lv_font_t& m20 = lv_font_montserrat_16;
inline const lv_font_t& m22 = lv_font_montserrat_18;
inline const lv_font_t& m24 = lv_font_montserrat_18;
inline const lv_font_t& m28 = lv_font_montserrat_22;
inline const lv_font_t& m32 = lv_font_montserrat_24;
inline const lv_font_t& m40 = lv_font_montserrat_32;
inline const lv_font_t& m48 = lv_font_montserrat_40;
inline const lv_font_t& n76 = eh_num_56;
inline const lv_font_t& n56 = eh_num_44;
#else  // GC_40: 8/9
inline const lv_font_t& m14 = lv_font_montserrat_12;
inline const lv_font_t& m16 = lv_font_montserrat_14;
inline const lv_font_t& m18 = lv_font_montserrat_16;
inline const lv_font_t& m20 = lv_font_montserrat_18;
inline const lv_font_t& m22 = lv_font_montserrat_20;
inline const lv_font_t& m24 = lv_font_montserrat_22;
inline const lv_font_t& m28 = lv_font_montserrat_24;
inline const lv_font_t& m32 = lv_font_montserrat_28;
inline const lv_font_t& m40 = lv_font_montserrat_36;
inline const lv_font_t& m48 = lv_font_montserrat_40;
inline const lv_font_t& n76 = eh_num_68;
inline const lv_font_t& n56 = eh_num_50;
#endif
inline const lv_font_t& i44 = eh_icons_34;
inline const lv_font_t& i28 = eh_icons_22;
}  // namespace ui::f43
#define lv_font_montserrat_14 ui::f43::m14
#define lv_font_montserrat_16 ui::f43::m16
#define lv_font_montserrat_18 ui::f43::m18
#define lv_font_montserrat_20 ui::f43::m20
#define lv_font_montserrat_22 ui::f43::m22
#define lv_font_montserrat_24 ui::f43::m24
#define lv_font_montserrat_28 ui::f43::m28
#define lv_font_montserrat_32 ui::f43::m32
#define lv_font_montserrat_40 ui::f43::m40
#define lv_font_montserrat_48 ui::f43::m48
#define eh_num_76 ui::f43::n76
#define eh_num_56 ui::f43::n56
#define eh_icons_44 ui::f43::i44
#define eh_icons_28 ui::f43::i28
#endif
