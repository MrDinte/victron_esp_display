// VicTouch: a Victron dashboard for the Waveshare ESP32-S3-Touch-LCD-7B and the round
// ESP32-S3-Knob-Touch-LCD-1.8 (ESP-IDF 5).
//
// Reads a Victron GX device (Cerbo GX, Venus GX, Ekrano...) over its local MQTT broker
// and shows it on the screen. Settings are changed from a phone (see net.h).

#include <algorithm>
#include <ctime>
#include <mutex>

#include "board.h"
#include "data.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "model.h"
#include "net.h"
#include "ota.h"
#include "ui.h"
#include "ui_common.h"
#include "victron.h"

static const char* TAG = "victouch";

// ---- shared live data ------------------------------------------------------
static std::mutex liveLock;
static Live liveData;

Live liveGet() {
  std::lock_guard<std::mutex> g(liveLock);
  return liveData;
}

void liveSet(const Live& v) {
  std::lock_guard<std::mutex> g(liveLock);
  liveData = v;
}

// ---- LVGL ------------------------------------------------------------------------
// Draw buffer height. Two of these sit in internal RAM, which the Wi-Fi, TLS and MQTT tasks need too:
// at 30 lines the 7" took 120 KB and the VRM link couldn't start its task ("connecting to VRM..."
// for ever, owner 2026-12-09, while the knob connected at once). Keep them to about 20 KB each.
static constexpr int BUF_LINES = board::SCREEN_W >= 1000 ? 10 : board::SCREEN_W >= 800 ? 12 : board::SCREEN_W >= 480 ? 20 : 30;

// Upside down (setting "flip"; owner, 2026-12-18: "flip screen on knob if I want charger coming out the top"):
// each block is turned 180 degrees here, its pixels reversed and its place mirrored, and touches mirrored to
// match. Works on every board, and keeps the knob's even areas even (the screens are an even size).
static volatile bool flipped = false;

static void flush(lv_disp_drv_t* drv, const lv_area_t* a, lv_color_t* px) {
  if (flipped) {
    std::reverse(px, px + (size_t)(a->x2 - a->x1 + 1) * (a->y2 - a->y1 + 1));
    board::draw(board::SCREEN_W - 1 - a->x2, board::SCREEN_H - 1 - a->y2, board::SCREEN_W - 1 - a->x1,
                board::SCREEN_H - 1 - a->y1, px);
  } else {
    board::draw(a->x1, a->y1, a->x2, a->y2, px);
  }
  lv_disp_flush_ready(drv);
}

#ifdef GC_KNOB18
// The round panel takes areas that start on an even pixel and are an even number wide and high.
static void evenArea(lv_disp_drv_t*, lv_area_t* a) {
  a->x1 &= ~1;
  a->y1 &= ~1;
  a->x2 |= 1;
  a->y2 |= 1;
}
#endif

// ---- screen dimming -------------------------------------------------------------
static volatile uint32_t lastTouchMs = 0;
static bool dimmed = false;
static bool swallow = false;  // the touch that wakes the screen shouldn't press anything

static void readTouch(lv_indev_drv_t*, lv_indev_data_t* d) {
  uint16_t x, y;
  const bool down = board::touch(&x, &y);
  if (down && flipped) x = board::SCREEN_W - 1 - x, y = board::SCREEN_H - 1 - y;
  if (down) lastTouchMs = millis();
  if (down && dimmed) swallow = true;
  if (swallow) {
    if (!down) swallow = false;
    d->state = LV_INDEV_STATE_REL;
    return;
  }
  if (down) {
    d->state = LV_INDEV_STATE_PR;
    d->point.x = x;
    d->point.y = y;
  } else {
    d->state = LV_INDEV_STATE_REL;
  }
}

static void uiTask(void*) {
  lv_init();
  const size_t px = board::SCREEN_W * BUF_LINES;
  // Draw buffers in internal RAM: drawing there is fast and keeps PSRAM free for the screen refresh.
  auto* b1 = (lv_color_t*)heap_caps_malloc(px * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  auto* b2 = (lv_color_t*)heap_caps_malloc(px * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!b1) b1 = (lv_color_t*)heap_caps_malloc(px * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
  if (!b2) b2 = (lv_color_t*)heap_caps_malloc(px * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
  static lv_disp_draw_buf_t buf;
  lv_disp_draw_buf_init(&buf, b1, b2, px);

  static lv_disp_drv_t disp;
  lv_disp_drv_init(&disp);
  disp.hor_res = board::SCREEN_W;
  disp.ver_res = board::SCREEN_H;
  disp.flush_cb = flush;
  disp.draw_buf = &buf;
#ifdef GC_KNOB18
  disp.rounder_cb = evenArea;
#endif
  lv_disp_drv_register(&disp);

  static lv_indev_drv_t indev;
  lv_indev_drv_init(&indev);
  indev.type = LV_INDEV_TYPE_POINTER;
  indev.read_cb = readTouch;
  lv_indev_drv_register(&indev);

  int palette = net::settings().palette;
  bool light = themeIsLight(net::settings());
  ui::applyPalette(palette, light);
  ui::create();
  lv_refr_now(nullptr);
  lastTouchMs = millis();
  int shownBrightness = -1;

  // If this task ever hangs, restart instead of sitting there with a dark, dead screen (the
  // knob did that while asleep: touch and the knob both go through this loop). The next start
  // says "it froze (watchdog)" on the screen.
  esp_task_wdt_add(nullptr);

  uint32_t lastUi = 0;
  for (;;) {
    esp_task_wdt_reset();
    const uint32_t wait = lv_timer_handler();
    // Turning the knob changes page; like a touch, it also wakes a dimmed screen (that first turn only wakes it).
    if (const int turns = board::knobTurns()) {
      if (!dimmed) ui::knob(turns);
      lastTouchMs = millis();
      dimmed = false;
    }
    if (millis() - lastUi > 500) {
      lastUi = millis();
      const Settings s = net::settings();
      const bool wantLight = themeIsLight(s);
      if (s.palette != palette || wantLight != light) {  // colours or theme changed (or Auto switched day/night)
        palette = s.palette;
        light = wantLight;
        ui::applyPalette(palette, light);
        ui::rebuild();
      }

      // Full brightness after a touch; dim after the timeout, and overnight; off after the sleep timeout.
      bool night = false;
      const time_t now = time(nullptr);
      if (s.nightDim && now > 1700000000) {
        struct tm t;
        localtime_r(&now, &t);
        const int m = t.tm_hour * 60 + t.tm_min;
        night = s.nightStart < s.nightEnd ? (m >= s.nightStart && m < s.nightEnd) : (m >= s.nightStart || m < s.nightEnd);
      }
      const uint32_t idleMs = millis() - lastTouchMs;
      const uint32_t awakeMs = (s.dimAfterMin ? s.dimAfterMin : 1) * 60000UL;  // at night a touch wakes it for the timeout (or 1 min)
      // Asleep: backlight off after the sleep timeout (day or night). A touch or the knob wakes it.
      const bool asleep = s.sleepAfterMin > 0 && idleMs > s.sleepAfterMin * 60000UL;
      dimmed = asleep || (idleMs > awakeMs && (night || s.dimAfterMin > 0));
      int want = asleep ? 0 : dimmed ? s.dimLevel : s.brightness;
      // Asleep: nothing to draw, and the GX's stream is turned off (a snapshot every 4 minutes
      // instead): hundreds of messages a minute kept the radio busy and flattened the knob's battery.
      victron::quiet(asleep);
      // Asleep: show black, not only the backlight off. An LCD driven with the same picture for hours keeps
      // a ghost of it ("screen burn", "leaking coming through" on the 7", owner 2026-12-14). Gone on wake.
      static lv_obj_t* blank = nullptr;
      if (asleep && !blank) {
        blank = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(blank);
        lv_obj_set_size(blank, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(blank, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(blank, LV_OPA_COVER, 0);
        lv_obj_add_flag(blank, LV_OBJ_FLAG_CLICKABLE);  // the waking touch lands here, not on a button
      } else if (!asleep && blank) {
        lv_obj_del(blank);
        blank = nullptr;
      }
      if (s.flip != flipped) {  // turned round: draw everything again the new way
        flipped = s.flip;
        lv_obj_invalidate(lv_scr_act());
        lv_obj_invalidate(lv_layer_top());
      }
      if (!asleep) ui::update();
      // While an update downloads and writes, keep the backlight low: Wi-Fi at full speed plus
      // flash writes draw the most current, and a weak supply dips and restarts the screen.
      const ota::State os = ota::status().state;
      if ((os == ota::State::Downloading || os == ota::State::Writing) && want > 20) want = 20;
      // The 7"'s backlight chip can miss a write (it stayed dark after waking): write it again half a
      // second after every change, then every 3 s while it's on.
      static uint32_t lastBacklight = 0;
      if (want != shownBrightness) {
        board::setBrightness((uint8_t)want);
        shownBrightness = want;
        lastBacklight = millis() - 2500;
      } else if (want > 0 && millis() - lastBacklight > 3000) {
        board::refreshBacklight();
        lastBacklight = millis();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(std::max<uint32_t>(5, std::min<uint32_t>(wait, 20))));
  }
}

// ---- entry point -----------------------------------------------------------------
extern "C" void app_main(void) {
  ESP_LOGI(TAG, "VicTouch " EH_VERSION " starting");
  board::begin();
  board::setBrightness(0);
  net::begin();
  data::begin();
  ota::begin();
  board::setBrightness(0);  // net::begin applies the saved brightness; wait for the first frame
  ESP_LOGI(TAG, "free: internal %u KB, PSRAM %u KB", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  xTaskCreatePinnedToCore(uiTask, "ui", 12288, nullptr, 3, nullptr, 1);
  victron::begin();  // its own task: a slow or unreachable GX never freezes the screen
}
