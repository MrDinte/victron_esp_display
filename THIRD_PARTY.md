# Third-party components

| Component | Used for | Licence |
|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) | the board's operating system, Wi-Fi, display driver, MQTT client (esp-mqtt) | Apache-2.0 |
| [LVGL](https://github.com/lvgl/lvgl) 8.4 | screen graphics and the setup QR code (downloaded at build time) | MIT |
| Montserrat font (via LVGL) | text and the large numbers in `src/fonts/eh_num_*.c` | SIL Open Font License 1.1 |
| [Font Awesome Free](https://fontawesome.com) 5 (via LVGL) | icons in `src/fonts/eh_icons_44.c` and `eh_icons_28.c` | SIL Open Font License 1.1 (fonts), CC BY 4.0 (icons) |
| [ESP Web Tools](https://github.com/esphome/esp-web-tools) 10.4.0 | the install button in `docs/` | Apache-2.0 (see `docs/vendor/esp-web-tools/LICENSE`) |
| Waveshare ESP32-S3-Knob-Touch-LCD-1.8 demo code | the round panel's (ST77916) start-up sequence and the board's pins in `src/board_knob.cpp` | from Waveshare's published example code for the board |
| Victron Energy CA certificate (`venus-ca.crt` from [dbus-flashmq](https://github.com/victronenergy/dbus-flashmq)) | checking the VRM MQTT servers, in `src/victron_ca.h` | MIT |
| [govee-ble](https://github.com/Bluetooth-Devices/govee-ble) | the Govee thermometer advert formats and the test adverts in `tools/test_thermo.cpp` (no code copied) | MIT |
| [inkbird-ble](https://github.com/Bluetooth-Devices/inkbird-ble) | the Inkbird IBS-TH2 / IBS-TH advert format and the test adverts in `tools/test_thermo.cpp` (no code copied) | MIT |
| [wattcycle_ble](https://github.com/qume/wattcycle_ble) | the WattCycle BMS protocol notes and the test frames in `tools/test_wattcycle.cpp` (no code copied) | MIT |
| [esphome-basen-bms](https://github.com/syssi/esphome-basen-bms) | the Basen BMS protocol (Roamer SMART2/3) and the test frames in `tools/test_basen.cpp`; `src/basen_proto.cpp` is written from its protocol description | Apache-2.0 |
| [GridCheck_Screen](https://github.com/MrDinte/GridCheck_Screen) | the board drivers, settings page, signed updates, data logger and PC preview this project started from | same author |

Victron's MQTT topics are documented in [dbus-flashmq](https://github.com/victronenergy/dbus-flashmq).
The layout ideas came from the PowerDot display and fredrikrudin/esp32-S3-ws4-caravan; no code
was taken from either.
