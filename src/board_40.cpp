// LCDwiki ES3C40P "4.0inch ESP32-S3 Display": 480x320 (landscape) IPS, ST7796S over 4-wire SPI,
// FT6336U capacitive touch on I2C, PWM backlight, Li-ion battery input.
// Pins from the vendor's schematic and wiki (lcdwiki.com/4.0inch_ESP32-S3_Display), checked
// against lcdwizard.com/boards/lcdwiki-es3c40p. The panel's start-up values are the vendor's
// ST7796_Init.txt (with its C2/A7 slip fixed, and the reset and delays it leaves out added).
//
// Not every detail could be checked without the board: if the picture is mirrored or upside
// down, change MADCTL; if touches land in the wrong place, change touch() (see the notes there).
#include <atomic>
#include <cmath>
#include <cstring>

#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char* TAG = "board";

namespace board {

// ---- pins ---------------------------------------------------------------------------
static constexpr spi_host_device_t LCD_HOST = SPI2_HOST;  // GPIO 10-13 are SPI2's own pins
static constexpr int PIN_LCD_CS = 10, PIN_LCD_MOSI = 11, PIN_LCD_CLK = 12, PIN_LCD_DC = 46;  // no reset pin: it's EN
static constexpr gpio_num_t PIN_BACKLIGHT = GPIO_NUM_45;                                    // high = on
static constexpr i2c_port_t I2C_PORT = I2C_NUM_0;
static constexpr gpio_num_t PIN_SDA = GPIO_NUM_16, PIN_SCL = GPIO_NUM_15;
static constexpr gpio_num_t PIN_TOUCH_RST = GPIO_NUM_18;  // active low (INT is GPIO 17, not used: polled)
static constexpr uint8_t TOUCH_ADDR = 0x38;               // FT6336U

// Landscape: MV + BGR. This board's glass is mirrored against LCDwiki's generic ST7796 code: their
// direction 1 (0x68, used in 0.5.0) showed everything mirrored (owner, 2026-12-09). Upright portrait
// here is MX (0x48), so landscape is MV (0x28), or MV + MX + MY (0xE8) for the other way up
// (then flip both touch axes too).
static constexpr uint8_t MADCTL = 0x28;

static constexpr size_t MAX_PIXELS = SCREEN_W * 40;  // main.cpp draws 30 lines at a time

static esp_lcd_panel_io_handle_t io = nullptr;
static SemaphoreHandle_t sent = nullptr;  // one block of pixels has gone out
static uint16_t* dmaBuf = nullptr;        // pixels byte-swapped for the panel
static bool panel_ok = false, touch_ok = false;

bool expanderFound() { return panel_ok; }  // no IO expander here; report whether the panel started
bool touchFound() { return touch_ok; }

// ---- ST7796S panel ------------------------------------------------------------------
struct InitCmd {
  uint8_t cmd, len;
  uint16_t delayMs;
  uint8_t data[14];
};
static const InitCmd INIT[] = {
    {0x01, 0, 150, {}},     // software reset: a restart or an update doesn't reset the panel (no reset pin)
    {0x11, 0, 120, {}},     // out of sleep
    {0xF0, 1, 0, {0xC3}},   // unlock the extra commands
    {0xF0, 1, 0, {0x96}},
    {0x36, 1, 0, {MADCTL}},
    {0x3A, 1, 0, {0x05}},   // 16-bit colour
    {0xB0, 1, 0, {0x80}},
    {0xB6, 2, 0, {0x00, 0x02}},
    {0xB5, 4, 0, {0x02, 0x03, 0x00, 0x04}},
    {0xB1, 2, 0, {0x80, 0x10}},
    {0xB4, 1, 0, {0x00}},
    {0xB7, 1, 0, {0xC6}},
    {0xC5, 1, 0, {0x1C}},
    {0xE4, 1, 0, {0x31}},
    {0xE8, 8, 0, {0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33}},
    {0xC2, 1, 0, {0xA7}},
    {0xE0, 14, 0, {0xF0, 0x09, 0x13, 0x12, 0x12, 0x2B, 0x3C, 0x44, 0x4B, 0x1B, 0x18, 0x17, 0x1D, 0x21}},
    {0xE1, 14, 0, {0xF0, 0x09, 0x13, 0x0C, 0x0D, 0x27, 0x3B, 0x44, 0x4D, 0x0B, 0x17, 0x17, 0x1D, 0x21}},
    {0x21, 0, 0, {}},       // colours inverted: it's an IPS panel
    {0xF0, 1, 0, {0x3C}},   // lock again
    {0xF0, 1, 0, {0x69}},
    {0x13, 0, 0, {}},       // normal display mode
    {0x29, 0, 20, {}},      // display on
};

static esp_err_t cmd(uint8_t c, const uint8_t* data, size_t len) { return esp_lcd_panel_io_tx_param(io, c, data, len); }

static bool IRAM_ATTR colorDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(sent, &woken);
  return woken == pdTRUE;
}

static bool panelBegin() {
  spi_bus_config_t bus = {};
  bus.mosi_io_num = PIN_LCD_MOSI;
  bus.miso_io_num = -1;  // the panel is write-only here
  bus.sclk_io_num = PIN_LCD_CLK;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = MAX_PIXELS * sizeof(uint16_t);
  if (spi_bus_initialize(LCD_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

  esp_lcd_panel_io_spi_config_t cfg = {};
  cfg.cs_gpio_num = PIN_LCD_CS;
  cfg.dc_gpio_num = PIN_LCD_DC;
  cfg.spi_mode = 0;
  cfg.pclk_hz = 40 * 1000 * 1000;  // 80 MHz works on some boards; 40 is safe
  cfg.trans_queue_depth = 10;
  cfg.on_color_trans_done = colorDone;
  cfg.lcd_cmd_bits = 8;
  cfg.lcd_param_bits = 8;
  if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &cfg, &io) != ESP_OK) return false;

  bool ok = true;
  for (const InitCmd& c : INIT) {
    ok = ok && cmd(c.cmd, c.len ? c.data : nullptr, c.len) == ESP_OK;
    if (c.delayMs) vTaskDelay(pdMS_TO_TICKS(c.delayMs));
  }
  return ok;
}

void draw(int x1, int y1, int x2, int y2, const void* pixels) {
  if (!panel_ok) return;
  const size_t w = x2 - x1 + 1, h = y2 - y1 + 1, n = w * h;
  if (n > MAX_PIXELS) return;  // main.cpp never sends more
  // LVGL keeps RGB565 little-endian; the panel wants the high byte first.
  const uint16_t* src = (const uint16_t*)pixels;
  for (size_t i = 0; i < n; i++) dmaBuf[i] = (uint16_t)((src[i] >> 8) | (src[i] << 8));
  const uint8_t ca[4] = {(uint8_t)(x1 >> 8), (uint8_t)x1, (uint8_t)(x2 >> 8), (uint8_t)x2};
  const uint8_t ra[4] = {(uint8_t)(y1 >> 8), (uint8_t)y1, (uint8_t)(y2 >> 8), (uint8_t)y2};
  cmd(0x2A, ca, 4);
  cmd(0x2B, ra, 4);
  esp_lcd_panel_io_tx_color(io, 0x2C, dmaBuf, n * sizeof(uint16_t));
  xSemaphoreTake(sent, pdMS_TO_TICKS(100));  // dmaBuf is reused next time
}

// ---- backlight (PWM on GPIO 45, through a MOSFET) ------------------------------------
static void backlightBegin() {
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_LOW_SPEED_MODE;
  t.duty_resolution = LEDC_TIMER_8_BIT;
  t.timer_num = LEDC_TIMER_3;
  t.freq_hz = 5000;
  t.clk_cfg = LEDC_AUTO_CLK;
  ledc_timer_config(&t);
  ledc_channel_config_t c = {};
  c.gpio_num = PIN_BACKLIGHT;
  c.speed_mode = LEDC_LOW_SPEED_MODE;
  c.channel = LEDC_CHANNEL_1;
  c.timer_sel = LEDC_TIMER_3;
  c.duty = 0;
  ledc_channel_config(&c);
}

void refreshBacklight() {}

void setBrightness(uint8_t percent) {
  if (percent > 100) percent = 100;
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, percent * 255 / 100);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

// ---- FT6336U touch ---------------------------------------------------------------------
static bool touchRead(uint8_t reg, uint8_t* buf, size_t len) {
  return i2c_master_write_read_device(I2C_PORT, TOUCH_ADDR, &reg, 1, buf, len, pdMS_TO_TICKS(20)) == ESP_OK;
}

static void touchBegin() {
  i2c_config_t c = {};
  c.mode = I2C_MODE_MASTER;
  c.sda_io_num = PIN_SDA;
  c.scl_io_num = PIN_SCL;
  c.sda_pullup_en = GPIO_PULLUP_ENABLE;
  c.scl_pullup_en = GPIO_PULLUP_ENABLE;
  c.master.clk_speed = 400000;
  if (i2c_param_config(I2C_PORT, &c) != ESP_OK || i2c_driver_install(I2C_PORT, I2C_MODE_MASTER, 0, 0, 0) != ESP_OK) return;
  gpio_config_t g = {};
  g.pin_bit_mask = 1ULL << PIN_TOUCH_RST;
  g.mode = GPIO_MODE_OUTPUT;
  gpio_config(&g);
  gpio_set_level(PIN_TOUCH_RST, 0);
  vTaskDelay(pdMS_TO_TICKS(10));
  gpio_set_level(PIN_TOUCH_RST, 1);
  vTaskDelay(pdMS_TO_TICKS(300));  // the FT6336U takes up to 300 ms to start
  uint8_t id = 0;
  for (int i = 0; i < 3 && !touch_ok; i++) {
    touch_ok = touchRead(0xA8, &id, 1);  // vendor id
    if (!touch_ok) vTaskDelay(pdMS_TO_TICKS(50));
  }
  ESP_LOGI(TAG, "touch: %s (vendor id 0x%02x)", touch_ok ? "found" : "not answering", id);
}

bool touch(uint16_t* x, uint16_t* y) {
  uint8_t d[5];  // 0x02 touch count, 0x03-0x06 first point
  if (!touchRead(0x02, d, sizeof d)) return false;
  const int n = d[0] & 0x0F;
  if (n == 0 || n > 2) return false;
  // The touch panel reports portrait coordinates (320 wide, 480 high). The picture is turned
  // with MADCTL 0x28 (MV): landscape x = touch y, landscape y = 319 - touch x. (On 0.5.0's 0x68 the
  // picture was mirrored top to bottom against this, so taps missed the buttons but swipes worked.)
  const int tx = ((d[1] & 0x0F) << 8) | d[2], ty = ((d[3] & 0x0F) << 8) | d[4];
  int lx = ty, ly = (SCREEN_H - 1) - tx;
  lx = lx < 0 ? 0 : lx >= SCREEN_W ? SCREEN_W - 1 : lx;
  ly = ly < 0 ? 0 : ly >= SCREEN_H ? SCREEN_H - 1 : ly;
  *x = (uint16_t)lx;
  *y = (uint16_t)ly;
  return true;
}

int knobTurns() { return 0; }  // no knob

// ---- battery (GPIO 9 = ADC1 channel 8, through a 100k/100k divider) ----------------------
static adc_oneshot_unit_handle_t adc = nullptr;
static adc_cali_handle_t adcCali = nullptr;
static float battV = NAN;

static void batteryBegin() {
  adc_oneshot_unit_init_cfg_t u = {};
  u.unit_id = ADC_UNIT_1;
  if (adc_oneshot_new_unit(&u, &adc) != ESP_OK) {
    adc = nullptr;
    return;
  }
  adc_oneshot_chan_cfg_t c = {};
  c.atten = ADC_ATTEN_DB_12;
  c.bitwidth = ADC_BITWIDTH_12;
  adc_oneshot_config_channel(adc, ADC_CHANNEL_8, &c);
  adc_cali_curve_fitting_config_t k = {};
  k.unit_id = ADC_UNIT_1;
  k.atten = ADC_ATTEN_DB_12;
  k.bitwidth = ADC_BITWIDTH_12;
  if (adc_cali_create_scheme_curve_fitting(&k, &adcCali) != ESP_OK) adcCali = nullptr;
}

float batteryVolts() {
  if (!adc) return NAN;
  int raw = 0, mv = 0;
  if (adc_oneshot_read(adc, ADC_CHANNEL_8, &raw) != ESP_OK) return battV;
  if (adcCali) adc_cali_raw_to_voltage(adcCali, raw, &mv);
  else mv = raw * 3300 / 4095;
  const float v = mv * 2 / 1000.0f;                          // undo the divider
  if (v < 2.5f) return battV = NAN;                          // no battery plugged in
  battV = std::isnan(battV) ? v : battV * 0.9f + v * 0.1f;  // smooth out the ADC noise
  return battV;
}

// ---- start-up ---------------------------------------------------------------------------
bool begin() {
  backlightBegin();
  setBrightness(0);
  sent = xSemaphoreCreateBinary();
  dmaBuf = (uint16_t*)heap_caps_malloc(MAX_PIXELS * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  panel_ok = dmaBuf && sent && panelBegin();
  ESP_LOGI(TAG, "panel: %s", panel_ok ? "started" : "FAILED");
  touchBegin();
  batteryBegin();
  return panel_ok;
}

}  // namespace board
