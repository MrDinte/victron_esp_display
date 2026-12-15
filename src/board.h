// The screen hardware. The boards share this interface:
//  - board.cpp: Waveshare ESP32-S3-Touch-LCD-7B: 1024x600 RGB panel, GT911 touch and the
//    on-board I2C "IO extension" chip (backlight, LCD power, touch reset, SD select).
//    Also (GC_43) the Waveshare ESP32-S3-Touch-LCD-4.3: 800x480 RGB panel, GT911 touch and a
//    CH422G I2C expander; same pins, but its backlight is only on or off (no dimming). No longer built.
//  - board_40.cpp (GC_40): LCDwiki ES3C40P: 480x320 ST7796 over SPI, FT6336U touch, PWM backlight.
//  - board_knob.cpp: Waveshare ESP32-S3-Knob-Touch-LCD-1.8 / 1.8B: 360x360 round ST77916
//    panel over QSPI, CST816 touch, rotary knob.
#pragma once

#include <cstdint>

#include "screen_size.h"

namespace board {

/** Power up the panel and touch, start the RGB driver. Returns false if the panel failed. */
bool begin();

/** Copy a block of RGB565 pixels to the screen (used by LVGL). */
void draw(int x1, int y1, int x2, int y2, const void* pixels);

/** Read one touch point. Returns false when the screen isn't being touched. */
bool touch(uint16_t* x, uint16_t* y);

/** Backlight brightness 0-100 %. 0 switches it off. Safe to call from any task. */
void setBrightness(uint8_t percent);

/** Writes the backlight's state again (the 7"'s IO extension can miss a write); nothing elsewhere. */
void refreshBacklight();

/** Knob clicks since the last call: + clockwise, - anticlockwise (always 0 on the 7"). */
int knobTurns();

/** The screen's own battery in volts, smoothed; NAN when there's no battery input (the 7"). */
float batteryVolts();

bool expanderFound();
bool touchFound();

}  // namespace board
