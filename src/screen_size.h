// Panel size, shared by the board driver and the UI (and the PC renderer in sim/).
#pragma once
namespace board {
#ifdef GC_KNOB18
constexpr int SCREEN_W = 360;  // Waveshare ESP32-S3-Knob-Touch-LCD-1.8: round
constexpr int SCREEN_H = 360;
#elif defined(GC_40)
constexpr int SCREEN_W = 480;  // LCDwiki ES3C40P 4.0", landscape
constexpr int SCREEN_H = 320;
#elif defined(GC_43)
constexpr int SCREEN_W = 800;  // Waveshare ESP32-S3-Touch-LCD-4.3
constexpr int SCREEN_H = 480;
#else
constexpr int SCREEN_W = 1024;  // Waveshare ESP32-S3-Touch-LCD-7B
constexpr int SCREEN_H = 600;
#endif
}  // namespace board
