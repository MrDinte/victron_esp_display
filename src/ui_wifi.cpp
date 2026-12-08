// Change Wi-Fi on the 7" / 4.3" screen itself, no phone needed: a list of nearby networks,
// then a keyboard for the password. The screen tries the network before saving it, so a
// typo doesn't lose the Wi-Fi it had. (The round screen has its own in ui_round.cpp.)
#include <string>
#include <vector>

#include "ui.h"
#include "ui_common.h"
#include "ui_wide.h"
#include "ui_scale.h"  // last: scales the 7" layout for the 4.3"

namespace ui {

enum { WV_OFF, WV_LIST, WV_PASS, WV_NAME, WV_JOIN };
enum { ROW_AGAIN = -1, ROW_NAME = -2, ROW_PHONE = -3 };
static int wifiView = WV_OFF, keyPage = 0;
static std::string wifiPicked, wifiTyped;  // kept when the screen is rebuilt (colours change)
static bool listScanning = false, keyNote = false;
static std::vector<net::FoundWifi> listNets;
static uint32_t joinedAt = 0;
static lv_obj_t *pickBox, *pickList, *keyBox, *keyBack, *keyText, *keys;
static lv_obj_t *joinBox, *joinSpin, *joinMsg, *joinAgain, *joinOther;

static void show(lv_obj_t* o, bool on) { on ? lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

// Keyboard: QWERTY, 4 pages (abc, ABC, 123, #+=). Every page has its special keys in the same places.
enum { K_DEL = 19, K_MODE_A = 20, K_MODE_B = 30, K_SPACE = 31, K_JOIN = 32, K_COUNT = 33 };
static const char* KB_LOWER[] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
                                 "a", "s", "d", "f", "g", "h", "j", "k", "l", LV_SYMBOL_BACKSPACE, "\n",
                                 "ABC", "z", "x", "c", "v", "b", "n", "m", ".", "-", "\n",
                                 "123", "space", "Join", ""};
static const char* KB_UPPER[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
                                 "A", "S", "D", "F", "G", "H", "J", "K", "L", LV_SYMBOL_BACKSPACE, "\n",
                                 "abc", "Z", "X", "C", "V", "B", "N", "M", ".", "-", "\n",
                                 "123", "space", "Join", ""};
static const char* KB_NUM[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
                               "@", "#", "$", "%", "&", "*", "-", "+", "=", LV_SYMBOL_BACKSPACE, "\n",
                               "abc", "(", ")", "_", "/", ":", ";", "!", "?", ",", "\n",
                               "#+=", "space", "Join", ""};
static const char* KB_SYM[] = {"[", "]", "{", "}", "<", ">", "~", "`", "^", "|", "\n",
                               "\\", "\"", "'", ".", ",", "@", "#", "$", "%", LV_SYMBOL_BACKSPACE, "\n",
                               "abc", "&", "*", "-", "+", "=", "_", "/", ":", ";", "\n",
                               "123", "space", "Join", ""};
static const char** KB_MAPS[4] = {KB_LOWER, KB_UPPER, KB_NUM, KB_SYM};
static const int MODE_A[4] = {1, 0, 0, 0}, MODE_B[4] = {2, 2, 3, 2};  // page each mode key goes to
static lv_btnmatrix_ctrl_t kbCtrl[K_COUNT];

static lv_obj_t* fullBox(lv_obj_t* scr) {
  lv_obj_t* b = plain(scr);
  lv_obj_set_size(b, W, H);
  lv_obj_set_pos(b, 0, 0);
  lv_obj_set_style_bg_color(b, C_BG, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);  // keep touches off the page underneath
  lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
  return b;
}

static lv_obj_t* bigBtn(lv_obj_t* parent, int x, int y, int w, lv_event_cb_t cb, bool filled = true, int id = 0) {
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, w, 64);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_style_radius(b, 32, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  if (filled) {
    lv_obj_set_style_bg_color(b, C_TILE, 0);
  } else {
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(b, C_FAINT, 0);
    lv_obj_set_style_border_width(b, 2, 0);
  }
  lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_t* l = label(b, &lv_font_montserrat_22, C_INK, "");
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)(intptr_t)id);
  return l;
}

static void setKeyPage(int p) {
  keyPage = p;
  lv_btnmatrix_set_map(keys, KB_MAPS[p]);
  lv_btnmatrix_set_ctrl_map(keys, kbCtrl);
}

/** What's typed so far, big; the end of it when it's too long to fit. */
static void showTyped() {
  const lv_font_t* f = &lv_font_montserrat_32;
  if (keyNote) {
    lv_obj_set_style_text_font(keyText, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(keyText, C_WARN, 0);
    lv_label_set_text(keyText, "A Wi-Fi password has at least 8 characters");
    return;
  }
  if (wifiTyped.empty()) {
    lv_obj_set_style_text_font(keyText, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(keyText, C_MUTED, 0);
    lv_label_set_text(keyText, wifiView == WV_NAME ? "Type the Wi-Fi name" : "Type the password (none? just tap Join)");
    return;
  }
  lv_obj_set_style_text_font(keyText, f, 0);
  lv_obj_set_style_text_color(keyText, C_INK, 0);
  std::string tail = wifiTyped, shown;
  for (bool cut = false;; cut = true) {
    shown = cut ? "..." + tail : tail;
    lv_point_t sz;
    lv_txt_get_size(&sz, shown.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (sz.x <= px(W - 140) || tail.size() <= 1) break;  // measured in real pixels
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

static void listTap(lv_event_t* e) {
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
    showPage(0);  // the Now page shows the QR code to join the hotspot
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
}

/** Signal strength as 1-4 bars. */
static int bars(int rssi) { return rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1; }

static void listRow(const net::FoundWifi& n, int id, bool current) {
  lv_obj_t* b = lv_btn_create(pickList);
  lv_obj_set_size(b, LV_PCT(100), 64);
  lv_obj_set_style_radius(b, 16, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_pad_hor(b, 20, 0);
  lv_obj_set_style_bg_color(b, C_TILE, 0);
  lv_obj_set_style_bg_color(b, C_FAINT, LV_STATE_PRESSED);
  lv_obj_t* l = label(b, &lv_font_montserrat_24, C_INK, n.ssid.c_str());
  lv_obj_set_width(l, 420);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
  // right: a tick on the one in use, "open" for no password, and the signal
  char right[48];
  const int s = bars(n.rssi);
  const char* sig = hx(s >= 3 ? C_INK : s == 2 ? C_MUTED : C_WARN);
  snprintf(right, sizeof right, "%s%s#%s " LV_SYMBOL_WIFI "#", current ? LV_SYMBOL_OK "   " : "", n.open ? "open   " : "", sig);
  lv_obj_t* r = label(b, &lv_font_montserrat_20, current ? C_GOOD : C_MUTED, right);
  lv_label_set_recolor(r, true);
  lv_obj_align(r, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_add_event_cb(b, listTap, LV_EVENT_CLICKED, (void*)(intptr_t)id);
}

static void fillList() {
  listScanning = net::wifiScanning();
  lv_obj_clean(pickList);
  lv_obj_scroll_to_y(pickList, 0, LV_ANIM_OFF);
  if (listScanning || (listNets = net::foundWifi()).empty()) {
    lv_obj_t* l = label(pickList, &lv_font_montserrat_24, C_MUTED, listScanning ? "Looking for Wi-Fi..." : "No Wi-Fi found. Tap Look again.");
    lv_obj_set_style_pad_ver(l, 18, 0);
    return;
  }
  const std::string cur = net::ssidInUse();
  for (size_t i = 0; i < listNets.size(); i++) listRow(listNets[i], (int)i, listNets[i].ssid == cur);
}

static void updateJoin() {
  const net::Join j = net::joinState();
  const bool trying = j == net::Join::Trying || j == net::Join::Idle;
  show(joinSpin, trying);
  show(joinAgain, j == net::Join::Failed);
  show(lv_obj_get_parent(joinOther), !trying);
  lv_obj_set_x(lv_obj_get_parent(joinOther), j == net::Join::Failed ? W / 2 + 20 : W / 2 - 140);  // centred when alone
  if (trying) {
    lv_obj_set_style_text_color(joinMsg, C_INK, 0);
    lv_label_set_text_fmt(joinMsg, "Joining %s ...", wifiPicked.c_str());
  } else if (j == net::Join::Joined) {
    lv_obj_set_style_text_color(joinMsg, C_GOOD, 0);
    lv_label_set_text_fmt(joinMsg, "Connected to %s", wifiPicked.c_str());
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
    back += v == WV_NAME ? "Hidden Wi-Fi: its name" : "Password for " + wifiPicked;
    lv_label_set_text(keyBack, back.c_str());
    showTyped();
  }
  if (v == WV_JOIN) {
    joinedAt = 0;
    updateJoin();
  }
  if (v == WV_OFF) wifiTyped.clear();
}

void wifiOpen() {
  net::scanWifi();
  wifiPicked.clear();
  wifiTyped.clear();
  keyNote = false;
  if (keys) setKeyPage(0);
  setWifiView(WV_LIST);
}

void wifiUpdate() {
  if (wifiView == WV_LIST && listScanning && !net::wifiScanning()) fillList();
  if (wifiView == WV_JOIN) updateJoin();
}

void wifiBuild(lv_obj_t* scr) {
  // the list of networks, and what else can be done on the right
  constexpr int SIDE_W = 260, LIST_W = W - 80 - SIDE_W - 24, TOP = 112;
  pickBox = fullBox(scr);
  lv_obj_t* t = label(pickBox, &lv_font_montserrat_32, C_INK, "Choose Wi-Fi");
  lv_obj_set_pos(t, 40, 22);
  lv_obj_t* sub = label(pickBox, &lv_font_montserrat_20, C_MUTED,
                        "The screen tries the new Wi-Fi first and only keeps it once it has joined.");
  lv_obj_set_pos(sub, 40, 68);
  pickList = plain(pickBox);
  lv_obj_add_flag(pickList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(pickList, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(pickList, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_size(pickList, LIST_W, H - TOP - 24);
  lv_obj_set_pos(pickList, 40, TOP);
  lv_obj_set_flex_flow(pickList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(pickList, 10, 0);
  const int sx = W - 40 - SIDE_W;
  lv_label_set_text(bigBtn(pickBox, sx, TOP, SIDE_W, listTap, true, ROW_AGAIN), LV_SYMBOL_REFRESH "  Look again");
  lv_label_set_text(bigBtn(pickBox, sx, TOP + 80, SIDE_W, listTap, true, ROW_NAME), LV_SYMBOL_EDIT "  Type a name");
  lv_label_set_text(bigBtn(pickBox, sx, TOP + 160, SIDE_W, listTap, true, ROW_PHONE), "Use a phone");
  lv_label_set_text(bigBtn(pickBox, sx, H - 24 - 64, SIDE_W, [](lv_event_t*) { setWifiView(WV_OFF); }, false), "Cancel");

  // the keyboard, for the password (or the name of a hidden network)
  keyBox = fullBox(scr);
  keyBack = label(keyBox, &lv_font_montserrat_24, C_MUTED, "");
  lv_obj_set_width(keyBack, W - 80);
  lv_label_set_long_mode(keyBack, LV_LABEL_LONG_DOT);
  lv_obj_set_style_pad_ver(keyBack, 8, 0);
  lv_obj_set_pos(keyBack, 40, 14);
  lv_obj_add_flag(keyBack, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(keyBack, 10);
  lv_obj_add_event_cb(keyBack, [](lv_event_t*) { setWifiView(WV_LIST); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* field = plain(keyBox);
  lv_obj_set_size(field, W - 80, 72);
  lv_obj_set_pos(field, 40, 68);
  lv_obj_set_style_radius(field, 14, 0);
  lv_obj_set_style_bg_color(field, C_TILE, 0);
  lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(field, C_ACCENT, 0);
  lv_obj_set_style_border_width(field, 2, 0);
  keyText = label(field, &lv_font_montserrat_32, C_INK, "");
  lv_obj_align(keyText, LV_ALIGN_LEFT_MID, 24, 0);
  for (int i = 0; i < K_COUNT; i++) kbCtrl[i] = 1 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT;
  kbCtrl[K_DEL] = 1;  // acts on press and repeats while held
  kbCtrl[K_MODE_B] = 2 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT;
  kbCtrl[K_SPACE] = 6 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT;
  kbCtrl[K_JOIN] = 2 | LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT | LV_BTNMATRIX_CTRL_CHECKED;
  keys = lv_btnmatrix_create(keyBox);
  lv_obj_set_size(keys, W - 80, H - 156 - 20);
  lv_obj_set_pos(keys, 40, 156);
  lv_obj_set_style_bg_opa(keys, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(keys, 0, 0);
  lv_obj_set_style_outline_width(keys, 0, 0);
  lv_obj_set_style_pad_all(keys, 0, 0);
  lv_obj_set_style_pad_row(keys, 10, 0);
  lv_obj_set_style_pad_column(keys, 10, 0);
  lv_obj_set_style_bg_color(keys, C_TILE, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(keys, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(keys, C_FAINT, (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(keys, C_ACCENT, (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(keys, C_INK, LV_PART_ITEMS);
  lv_obj_set_style_text_color(keys, lv_color_white(), (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_font(keys, &lv_font_montserrat_28, LV_PART_ITEMS);
  lv_obj_set_style_radius(keys, 12, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(keys, 0, LV_PART_ITEMS);
  lv_obj_set_style_border_width(keys, 0, LV_PART_ITEMS);
  lv_obj_set_style_outline_width(keys, 0, LV_PART_ITEMS);
  lv_obj_add_event_cb(keys, keyEvent, LV_EVENT_VALUE_CHANGED, nullptr);
  setKeyPage(keyPage);

  // joining, then joined or not
  joinBox = fullBox(scr);
  joinSpin = lv_spinner_create(joinBox, 1000, 60);
  lv_obj_set_size(joinSpin, 84, 84);
  lv_obj_align(joinSpin, LV_ALIGN_TOP_MID, 0, 120);
  lv_obj_set_style_arc_color(joinSpin, C_FAINT, LV_PART_MAIN);
  lv_obj_set_style_arc_color(joinSpin, C_ACCENT, LV_PART_INDICATOR);
  lv_obj_set_style_arc_width(joinSpin, 8, LV_PART_MAIN);
  lv_obj_set_style_arc_width(joinSpin, 8, LV_PART_INDICATOR);
  joinMsg = label(joinBox, &lv_font_montserrat_32, C_INK, "");
  lv_obj_set_width(joinMsg, W - 160);
  lv_obj_set_style_text_align(joinMsg, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(joinMsg, LV_LABEL_LONG_WRAP);
  lv_obj_align(joinMsg, LV_ALIGN_TOP_MID, 0, 240);
  lv_obj_t* again = bigBtn(joinBox, W / 2 - 300, 380, 280, [](lv_event_t*) { setWifiView(WV_PASS); });
  lv_label_set_text(again, "Try again");
  joinAgain = lv_obj_get_parent(again);
  joinOther = bigBtn(joinBox, W / 2 + 20, 380, 280, [](lv_event_t*) {
    if (net::joinState() == net::Join::Joined) {
      setWifiView(WV_OFF);
    } else {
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

}  // namespace ui
