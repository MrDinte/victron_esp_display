# CLAUDE.md: project notes and memory

This file is the project's memory. Keep it up to date: anything worth remembering
between sessions goes here (on GitHub), not in local files.

## What this is

**VicTouch**: a Victron dashboard for three Waveshare ESP32-S3 screens. It reads live
data from a Victron GX device (Cerbo GX, Venus GX, Ekrano, a Raspberry Pi with Venus OS)
over its local MQTT broker and shows battery, solar, AC input (shore, grid or generator),
the inverter/charger, loads, tanks and temperatures.

- **7"**: Waveshare ESP32-S3-Touch-LCD-7B, 1024x600 RGB panel, GT911 touch. PlatformIO env `waveshare_7b`.
- **7" backlight is inverted** (fixed 0.5.2): the IO extension's PWM register (0x24, reg 0x05) is darker at higher
  duty; Waveshare's 15_LVGL_SLIDER demo writes `100 - value`, capped at 97. Before 0.5.2 the 7" was very dim
  and the brightness buttons worked backwards (owner, 2026-12-09). Waveshare's demos:
  github.com/waveshareteam/ESP32-S3-Touch-LCD-7B (examples/ESP-IDF/*/components/io_extension).
- **7" still "very dim"** (owner, 2026-12-13, on 0.5.2+): the PWM code matches Waveshare's demo exactly
  (`IO_EXTENSION_Pwm_Output(100 - slider)`, value x 255/100, capped at 97), so the likely cause is a low saved
  brightness set while the buttons worked backwards. 0.6.5: once per 7" (NVS flag `bfix`), a saved brightness under
  50 % goes to 100 %; and Brightness - / + is also on the Settings & info page (row with Sleep and Reset; not on the
  4.3"). If it's still dim at 100 %, suspect the board (another revision) and try the PWM written straight.
- **7" dark after waking** (owner, 2026-12-15, on 0.6.7: "Upon wake up 7inch screen is still very dark and brightness
  dim"). 0.6.8: the IO extension is a small MCU and a write can go unanswered (or the chip resets on the backlight's
  switch-on surge), leaving the PWM dark. Writes are now retried (`expWriteSure`), the PWM goes before the backlight pin,
  and main.cpp calls `board::refreshBacklight()` 0.5 s after each change and every 3 s while on. Note: Waveshare's
  15_LVGL_SLIDER calls the inverted PWM an active-low *LED* (GPIO6 too), so the inversion isn't proven for the backlight;
  the owner's 0.5.1 report (buttons backwards) is the evidence. If 0.6.8 is still dark, ask whether a restart fixes it
  (then it's the write) or not (then try the PWM written straight / board revision).
- **7" panel timing** (0.6.6; owner, 2026-12-14: "once woke up was unreadable ... still very flashy like the refresh
  rate is off"): before 0.6.6 `board.cpp` used a generic 1024x600 timing from the GridCheck base (21 MHz, h 24/160/160,
  v 2/23/12 = 24 Hz). Now Waveshare's 7B demo timing (`components/rgb_lcd_port`: 30.85 MHz, h pulse/back/front
  162/152/48, v 45/13/3, pclk active negative, = 34 Hz); the rest (bounce buffer 10 lines, 64 B cache lines, octal
  PSRAM 80 MHz, restart in vsync) already matched. Not confirmed on the real 7" yet. If the picture shifts or tears
  under Wi-Fi load, try a lower pclk (e.g. 25 MHz) before anything else.
  Same day the owner saw "screen burn ... or leaking coming through" (LCD image retention, which fades after hours
  off). 0.6.6 also shows black while asleep on every screen (a full-size black object on `lv_layer_top()` in
  main.cpp, deleted on wake; it also catches the waking touch): before, only the backlight went off and the
  panel kept driving the same picture all night.
- **VRM on the 7"** (owner, 2026-12-09): the same access token connects the knob at once but the 7" doesn't.
  0.5.2 showed no error, only "connecting to VRM..." for ever (on the 4" too): esp-mqtt's task couldn't get its 8 KB
  stack in internal RAM, and `esp_mqtt_client_start()`'s result wasn't checked. The LVGL draw buffers (2 x 30 lines,
  internal RAM, sized by screen width) took 120 KB on the 7" and 58 KB (+38 KB SPI DMA) on the 4", against 43 KB on the
  knob. 0.5.3: `BUF_LINES` 10 (7") / 12 (4.3") / 20 (4") / 30 (knob), and a failed start says "Not enough memory to start the link
  to VRM (N KB free)" and retries every 15 s. **Confirmed on the real 4"** (owner, 2026-12-09: "The 4 in one now
  connected to the vrm portal"); 7" not yet.
- **4"**: LCDwiki ES3C40P (sold as "es3c40p-ns", https://lcdwizard.com/boards/lcdwiki-es3c40p), 480x320.
  PlatformIO env `es3c40p` (CMake `GC_BOARD=40`, define `GC_40`, project `victouch-40`, OTA `firmware/40/ota.json`).
  Added in 0.5.0 (2026-12-09) at the owner's request; it replaced the 4.3" in 0.5.0-0.5.3; since 0.5.4 both are built. Driver `src/board_40.cpp`:
  - ST7796S over SPI2 at 40 MHz: SCLK 12, MOSI 11, CS 10, DC 46, no reset pin (EN). Init sequence from LCDwiki's
    `ST7796_Init`. MADCTL 0x28 (landscape; 0.5.0's 0x68, LCDwiki's direction 1, showed everything mirrored and
    taps missed while swipes worked: this glass is mirrored against LCDwiki's generic code). Backlight GPIO45 PWM (LEDC ch 1, timer 3), high = on.
  - FT6336U touch at I2C 0x38: SDA 16, SCL 15, RST 18, INT 17. Mapping `x = ty`, `y = 319 - tx`.
  - Battery ADC GPIO9 (ADC1_CH8) x2 divider. 16 MB QIO flash, 8 MB octal PSRAM. Native USB only.
  - First real test 2026-12-09 (0.5.0: installs, Wi-Fi setup page, swipes work, picture mirrored). If 0.5.1's
    picture is upside down use MADCTL 0xE8 and flip both touch axes; touches off: adjust the mapping in `touch()`.
  - UI: the **knob's round pages** (`ui_round.cpp`) scaled by 8/9 (`ui_scale.h` with `SCALE_NUM/DEN`), i.e. a
    320x320 square in the middle, plus 80 px tap arrows at the sides that turn the page (no knob). Fonts are
    swapped one size down (Montserrat 12/36 turned on, eh_num_68/50 made for it).
  - Preview: `BOARD=40 sh sim/build.sh && sh sim/render40.sh` (writes `docs/images/screen-40.png`).
- **4.3"** (dropped in 0.5.0, built again since 0.5.4: owner "put the 4.3in waveshare firmware back there as well",
  so there are four screens): Waveshare ESP32-S3-Touch-LCD-4.3, 800x480 RGB panel, GT911 touch, CH422G expander. PlatformIO env
  `waveshare_43` (CMake `GC_BOARD=43`, define `GC_43`, project `victouch-43`, OTA `firmware/43/ota.json`). Added
  2026-12-08 (owner has one). Same pins, flash (16 MB) and PSRAM (8 MB octal) as the 7B, so it shares
  `board.cpp` (`#ifdef GC_43`), `sdkconfig.defaults` and `partitions.csv`. Timing (from Waveshare's 4.3 demo):
  16 MHz, h/v pulse 4, back porch 8, front porch 8, pclk falling edge. CH422G: write 0x01 to I2C 0x24
  (IO0-7 outputs), then the output byte to 0x38. EXIO1 touch reset, EXIO2 backlight (**on/off only, no
  dimming**: "Dim" does nothing there, "Sleep" works), EXIO3 LCD reset, EXIO4 SD CS, EXIO5 USB select (low = USB).
  **Not yet tested on the real board.**
  - Its UI is the 7" UI (`ui.cpp`, `ui_pages.cpp`) **scaled by 25/32** by `src/ui_scale.h`: macros wrap
    every LVGL size/position call (`px()`) and swap each font for one 25/32 the size (eh_num_44,
    eh_icons_34/22 made for it). So code there works in 7" pixels; `ui::W` x `ui::H` = 1024 x 614 on
    the 4.3". Values read back from LVGL are real pixels: set them with `(lv_obj_set_pos)(...)` (name in
    brackets skips the macro). Any new LVGL size call used in those files needs a macro in `ui_scale.h`.
    The 7" renders were checked pixel-identical after adding this.
  - Preview: `BOARD=43 sh sim/build.sh && sh sim/render43.sh` (writes `docs/images/screen-43.png`).
- **Round knob**: Waveshare ESP32-S3-Knob-Touch-LCD-1.8, 360x360 round, rotary knob. PlatformIO env `knob18` (CMake var `GC_BOARD=knob18`, define `GC_KNOB18`).
  Battery (owner, 2026-12-18: "does battery on knob screen just die once unplugged", "goes down in percentage very fast"):
  no power saving yet (240 MHz always, UI loop every 5-20 ms with touch polling even asleep, Wi-Fi on, panel on with
  backlight off), and the % is from the loaded voltage only. A battery saver (DFS/light sleep while asleep, panel sleep-in,
  slower loop, idle voltage reading) was offered; owner: "Don't worry about battery I'll leave out connected". Parked.
- **Battery bridge** (0.6.0, no screen): an ESP32-S3 N16R8 dev board (the owner bought a "Lonely Binary ESP32-S3 N16R8
  Gold Edition" with an antenna) in the caravan reads the owner's **2x WattCycle 12 V 314 Ah Smart Mini** (Bluetooth only,
  2025) and sends them to the Cerbo. PlatformIO env `bridge` (CMake `GC_BOARD=bridge`, define `GC_BRIDGE`, project
  `victouch-bridge`, OTA `firmware/bridge/ota.json`, sdkconfig `sdkconfig.defaults.bridge` with NimBLE central). Hotspot
  `VicTouch-Bridge`, hostname `victouch-bridge`, BOOT held 5 s = wipe settings. Its build leaves out main.cpp, ui*, board*,
  victron.cpp, data.cpp and the fonts (src/CMakeLists.txt); `bridge.cpp` provides the `victron::` functions net.cpp/ota.cpp use.
  - `wattcycle_proto.cpp` (portable, PC test `sh tools/test_wattcycle.sh` with real captured frames, run in CI): frames
    and parsing, from qume/wattcycle_ble's PROTOCOL.md (MIT, no code copied). Service FFF0, write FFF2, notify FFF1,
    "HiLink" to FFFA after connecting. Head 0x7E or 0x1E (detected). Reads 0x8C analog every 5 s, 0x8D warnings every
    30 s, 0x92 product once. CRC = plain Modbus CRC16, high byte first in the frame.
  - `wattcycle.cpp`: NimBLE. Settings `packAddrs` (NVS `packs`) + `packCount` (`npacks`, default 2). While fewer are saved
    it scans (names XDZN*/WT*) and saves the strongest, so it sticks to the same batteries (a neighbour's could be near).
    One connection per battery; the WattCycle app can't connect meanwhile: phone page button "let go 10 min" (`/pause`).
  - `bridge.cpp`: local MQTT to the GX (same host/port/password settings as the screens; VRM not offered) and the
    community driver **dbus-mqtt-devices** (freakent, MIT, v0.9.0): Status/DBus registration, values through
    `device/<id>/Proxy`, last will = connected 0. Client id `vtbridge_<mac>` (**letters, digits, `_` only**: the driver silently
    rejects anything else; 0.6.0-0.6.1 used `vtbridge-` and hung at "waiting for dbus-mqtt-devices to answer", fixed 0.6.2). Services `b1..bn` = each battery
    ("WattCycle 1..") and `bank` (2+ packs; sums, sent only while every pack is fresh, for "Battery monitor" without a
    SmartShunt). Never sends CVL/CCL/AllowToCharge. Stale (60 s) packs are sent as nulls.
  - Paths: Soc, Soh, Dc/0/*, Capacity (= remaining Ah, like serial-battery), InstalledCapacity (full Ah), ConsumedAmphours,
    TimeToGo, History/ChargeCycles, System/* (cells min/max/ids, MOS/Pcb/Temperature1-2), Voltages/Cell1-8, Sum, Diff,
    Balances/Cell1-8, Balancing, Alarms/* (from protection bits = 2, warning bits = 1, cell spread > 0.2 V = imbalance 1),
    Bms/* raw registers. Only paths in the driver's services.yml exist, so **`docs/cerbo/install.sh`** (run over SSH on the
    GX: `wget -qO - https://mrdinte.github.io/victron_esp_display/cerbo/install.sh | sh`) installs the driver and inserts
    the extra paths after `battery:` (marker comment; idempotent; a `.before-victouch` copy is kept).
  - Screens: `Store::composePacks()` makes `Live::packs` from battery services whose DeviceName starts `vtbridge` (not
    `:bank`), or any battery with `Voltages/Cell1`. The battery-monitor name skips the single packs. Every screen has a
    **Batteries** page after Battery (owner: "a screen that shows the battery data and how full they are ... all bms data",
    "each battery on a page or scroll down"): how full each is, sharing verdict (`ui::packSharing()`: uneven when a pack
    carries >15 points more than its share at 5 A+, 0.1 V apart or 10 % SOC apart), then each battery with cells, balancing,
    temperatures, cycles, health, BMS status. 7"/4.3": one page that scrolls down (owner, 2026-12-09: "i like the first
    design ... for the larger screen im happy to scroll"). Knob/4" (0.6.1): the overview doesn't scroll; tap a battery to
    open its own page (`buildPackDetail()`, an overlay over the pages, not one the knob turns through) with V/A/W, a row of
    upright cell bars, temperatures, cycles, health, BMS status. Back, Home or a knob turn/side arrow closes it. Sim: `SIM_NOPACKS=1`, knob `SIM_PACKS=1..4`,
    `SIM_PACKALARM=1|2`, `SIM_SCROLL=<px>` (7"/4.3"), `SIM_PACK=<n>` (knob/4": pack n's page open).
  - **AC charging times** (0.7.9; owner, 2026-12-22: "control when multiplus grid charges ... certain times of days",
    "can I roll back to normal settings in future"). `charge_sched.h` (portable, `tools/test_charge.cpp` in
    `tools/test_wattcycle.sh`): `decide()` -> Off / InHours / LowBattery / NoClock (time unknown: never block) /
    OutOfHours. Settings `chgSched` `chgFrom` `chgTo` `chgMinSoc` (NVS chgon chgfrom chgto chgsoc, default off, 10:00-15:00,
    30 %); card "AC charging times" on the bridge page with a time zone select (the bridge page had none). `bridge.cpp`: only
    while on (or still stopped) it subscribes `N/<portal>/vebus/+/Dc/0/MaxChargeCurrent`, `Ac/ActiveIn/Connected`,
    `system/0/Dc/Battery/Soc`, `settings/0/Settings/SystemSetup/MaxChargeCurrent`, `Settings/Services/Bol` and sends keepalives
    (light 25 s, full 10 min). Out of hours: remembers the value (`chgNormal`) and writes `W/.../vebus/<n>/Dc/0/MaxChargeCurrent`
    0 every 10 s until it reads 0; allowed again: writes chgNormal back (10000 if unknown, as systemcalc does to lift a limit).
    `chgStopped`/`chgNormal`/instance kept in NVS namespace `vtchg` so a restart still gives it back. That path is RAM-only in
    the Multi (dbus-systemcalc-py delegates/dvcc.py comment), so a Multi restart restores the VEConfigure value. With DVCC on
    and its "Limit charge current" set, systemcalc rewrites the path every few seconds: the bridge stands back and says so.
    **Not confirmed on hardware.** Not on the screens.
  - **Design capacity** (0.7.8; owner, 2026-12-21: battery 2 showed 73.8 Ah installed / 11.9 Ah left on the Cerbo while
    battery 1 said 318.1 / 256.7 at the same cell voltage: its BMS's learnt full capacity drifted; "Just use the 314Ah design
    capacity instead"). `sizeAh()` = designAh (fallback fullAh) -> InstalledCapacity; `leftAh()` = SOC x size -> Capacity,
    ConsumedAmphours, TimeToGo, bank sums. Soc still from the BMS. Phone page shows "BMS has learnt" too.
  - **JBD BMS / Roamer** (0.7.7; owner, 2026-12-20: "add Jbd BMS support to battery bridge for roamer batteries").
    `jbd_proto.cpp` (portable, PC test `tools/test_jbd.cpp` in `tools/test_wattcycle.sh`, vector from JBD's protocol doc):
    service FF00, notify FF01, write FF02 (no response), no key. Read `DD A5 cmd 00 chk chk 77`; answer `DD cmd status len
    data chk chk 77`, chk = 0x10000 - (bytes from cmd/status to end of data). 0x03 basic (V, A signed, remaining/nominal
    10 mAh, cycles, balance bits low/high, protection bits, RSOC, FET bits, cells, NTCs in 0.1 K), 0x04 cells (mV), 0x05 name.
    Results go into the same Reading/Warnings/Product (protection bits mapped onto prot1/prot2, bit 11 -> fault bit 0,
    FET bits -> `mode`). `wattcycle.cpp`: `PackState::kind`/`Seen::kind` (`Kind::WattCycle/Jbd`); scan accepts JBD by
    FF00 in the advert or names SP<digit>/DP<digit>/JBD/xiaoxiang/Roamer; the kind is settled from the characteristics
    (FFF1/FFF2 win, else FF01/FF02); `pollJbd()`: name once, 0x03 + 0x04 every 5 s. Cerbo names `kindName()`: "Roamer n"
    (BLE name contains roamer) / "JBD n"; bank "Battery bank" unless all WattCycle. 0.7.10 (owner's nRF Connect scan, 2026-12-23: "RoamXD-250-1096"
    advertising FA00 at -98 dBm, and "SP04S034L4S200A" with FF00 + manufacturer data B85D at -85): FA00 in the advert and names
    `roam*` count as JBD; FA01/FA02 are taken as JBD's notify/write when FF01/FF02 aren't there (a guess: FA00's layout is
    unknown); an unknown battery's 16-bit characteristics are listed in the drop message (`PackState::uuids`).
    0.7.11 (owner: "Don't make it only look for wattcycle let the user choose battery type"): `packAddrs` entries can carry
    `=w`/`=j` (`wattcycle::parseWanted/joinWanted`, `PackState::chosen`); the chosen type wins in `onChr`, and chosen-JBD
    without FF01/FF02/FA01/FA02 uses the first non-0x2Axx notify + write characteristics (`gNotify/gWrite`). The seen list
    (24) keeps every named non-thermometer device (kind Unknown when not recognised; auto-pick `adoptNearby` still takes only
    recognised ones). Phone page card "Batteries": per saved battery `pa<i>`/`pt<i>` (a/w/j)/`px<i>` (remove), heard
    `padd<j>`/`paddt<j>`, typed `padda`/`paddat`, `npacks`; removing one with the count unchanged lowers the count so it isn't
    picked again by itself. The old free-text `packs` field is gone. 0.7.12 (owner: "he still cant see them"; no screenshot):
    `nearby()` sorts recognised kinds first, the card shows 24 and `lastLookAgoS()` + count. Inkbirds work, so scanning works;
    suspects: phone app connected (a connected BLE peripheral stops advertising), range (-98 dBm in the phone scan), or 0.7.11
    not installed. **This was another VicTouch user, not the owner** (owner: "this is another person using the app not me").
    His 0.7.11 page: Battery 1 a4:c1:37:14:b8:5d (= the SP04S034L4S200A JBD; its nRF manufacturer data B85D 1437 C1A4 is the
    address reversed) adopted but "Looking for it..." with no dBm = not heard since the bridge restarted (phone app connected
    or out of range); RoamXD never heard; GX "waiting for dbus-mqtt-devices to answer" = the Cerbo add-on (install.sh) missing.
    **0.7.13 Basen** (the other user found that Roamer SMART2/3 use the Basen/Tianpower protocol, not JBD; owner: "can you fix
    it now to read roamer"): `basen_proto.cpp` (portable, `tools/test_basen.cpp` in `tools/test_wattcycle.sh`, vectors from
    syssi/esphome-basen-bms docs/pdus, Apache-2.0, credited in THIRD_PARTY.md, code written from its description). Service
    FA00, notify FA01, write FA02 (no response). Frame 3A|3B 16 TYPE LEN DATA SUM16LE 0D 0A, SUM = plain byte sum of address..data;
    read = LEN 1, data 00. Little-endian. 0x2A status (int32 mA, mV, 4x int8 °C, mAh left, charge/discharge state bits with
    MOS on bit 7, warning bits, SOC), 0x2B info (design mAh, real mAh, cycles at 22), 0x24/0x25 cells mV 1-12/13-24, 0xFE
    balancing bits at 4..7. `Kind::Basen` (`=b`), `bNotify/bWrite`, `pollBasen()` (status + cells every 5 s, info + balancing
    every 30 s), scan: FA00 or name roam* without FF00 -> Basen. Phone page type "Basen (Roamer SMART2 / SMART3, RoamXD...)".
    **Not confirmed on hardware.** The JBD guess for Roamer (0.7.7) was wrong for SMART2/3; the other user's SP04S034L4S200A
    (FF00) is a JBD.
    **Not confirmed on hardware; that Roamer uses JBD is the owner's word** (Roamer's apps: "Roamer BMS", "Roamer SMART"; BLE name unknown).
  - **Bluetooth thermometers** (0.6.3, owner: "can my esp32 board also pickup Bluetooth temperature sensor and pass it to Cerbo";
    owner bought **3x Inkbird IBS-TH2**: electrics area, fridge, van/AC). `thermo_proto.cpp` (portable, PC test `tools/test_thermo.cpp`,
    run by `tools/test_wattcycle.sh`, vectors from govee-ble's and inkbird-ble's tests, MIT, no code copied):
    - Inkbird: name `tps` (IBS-TH2) / `sps` (IBS-TH) only; 9 bytes of manufacturer data whose "company id" is the temperature
      (int16 x100), humidity uint16 x100 at 2 (0/0xFFFF = temperature-only model: Humidity left out), battery at 7. The name can come
      in another packet, so `thermo.cpp` remembers it per address.
    - Govee by company id + length: 0xEC88/6 (H5072/75), 0x0001/6 (H510x, H5174/77, GV5179), 0x0001/9 (H5178 main),
      0xEC88/7 and /9 (H5074, H5051/52/71), 0x8801/9 (H5179).
    - `thermo.cpp` keeps a table of the 16 heard. The scan (now `filter_duplicates = 0`) runs every 20 s when sensors are chosen,
      every 60 s otherwise, also while paused for the app. Setting `thermometers` (NVS `gvs`) = `addr=Name=type;...` (max 6; type 0
      battery, 1 fridge, 2 generic: the driver allows 0..2). Phone page card "Bluetooth thermometers": tick heard ones, name, type, remove.
    - Services `t1..tn` (`temperature`): Temperature, Humidity, Status (1 + nulls after 5 min unheard), Alarms/LowBattery (<= 15 %),
      CustomName/TemperatureType once per registration. Since 0.6.3 the bridge sends **Status connected 0 on every MQTT connect,
      then registers 2 s later**, because the driver ignores new services for a device it already knows. `/api/live` has `thermometers`.
    - **Confirmed working** (owner, 2026-12-15: the 3 Inkbird IBS-TH2s set up on the bridge's page "are working now").
  - **README section "Bluetooth batteries: the battery bridge"** (2026-12-12, owner: "update GitHub instructions and screenshots
    ... there are no screenshots showing battery", "a separate paragraph explaining the Bluetooth steps"): pictures
    `docs/images/batteries-7b.png` and `batteries-small.png` (also on the install page, step 6), made by `sim/sheet_batteries.sh`
    after render.sh, render_round.sh and render40.sh. Redo them when the Batteries pages change.
  - **Owner's guide: `BRIDGE.md`** (status, moving the bridge from the 7" test board to the new dev board, thermometers,
    troubleshooting). Keep it up to date with this section. Status 2026-12-10: 0.6.3 published; bridge running on the 7"
    board as a test; Cerbo add-on installed; batteries on the Cerbo after 0.6.2 not confirmed yet; dev board and the 3
    Inkbirds not arrived yet. No mDNS (`victouch-bridge.local` doesn't work; offered, owner didn't answer).
  - **Not tested on hardware yet.** Unknowns: the batteries' firmware head byte, whether warning-register bits mean what
    PROTOCOL.md says, the Venus OS battery-monitor choice.

Based on the owner's GridCheck_Screen firmware (github.com/MrDinte/GridCheck_Screen):
the board drivers, the Wi-Fi/setup web page, signed OTA, the data logger and the UI
helpers come from there. The layout is inspired by the PowerDot product and
fredrikrudin/esp32-S3-ws4-caravan. **No code was copied from the caravan repo**: it is
CC BY-NC.

## Owner's standing instructions

- Store everything on GitHub, no local-only storage. Keep all notes here in CLAUDE.md.
- The owner is in Australia: **call the AC input "AC"**, not "Shore" ("we don't call it shore in
  Australia"). "AC" is the default name; Shore / Grid / Generator / "As the GX says" can be
  chosen on the phone page (System card).
- **One branch only: `main`** (owner, 2026-12-08: "just merge everything to main branch and delete
  that old branch there is only one branch"; "i never asked you to create a second test one").
  If a session is handed a `claude/...` branch, merge its work into `main` as soon as CI passes
  (a PR merged with the GitHub API) and delete that branch. Don't leave other branches lying around.
- **Merge to `main` without asking** once a change builds and CI passes (owner, 2026-12-08:
  "stop asking me to merge your changes"). A merge to `main` publishes: raise `EH_VERSION` when
  screens should be offered the update.
- Keep answers short and get on with it (owner, 2026-12-08: "stop wasting my time").
- **Every change goes on every screen** (owner, 2026-12-08: "Always code both round and 7inch and
  even the 4inch version for every change"): the knob, the 7", the 4.3" and the 4". Don't ship a feature on one screen only.
- OTA works the same way as GridCheck: signed, from GitHub Pages, **never auto-installs**. Since 0.3.2
  (owner: "make the red dot appear when updates available and auto check this") it checks at start,
  every hour, 5 min after a failed check and whenever Wi-Fi comes back. The red dot shows on the 7"
  Settings button, and on the knob's Settings shortcut (Now page) and Settings page dot.
- Several colour palettes, each in dark and light.

## Build

```
pio run -e waveshare_7b
pio run -e waveshare_43
pio run -e es3c40p
pio run -e knob18
pio run -e bridge        # WattCycle battery bridge (no screen)
```
ESP-IDF 5.3 via PlatformIO (`espressif32@6.9.0`, `framework = espidf`), LVGL 8.4.0.
A clean build of one env takes about 3-4 minutes in the cloud container.

PC preview (renders every page to PNGs with the real LVGL sources, no hardware):
```
sim/build.sh && sim/render.sh          # 7"
BOARD=40 sim/build.sh && sim/render40.sh  # 4"
sim/render_round.sh                     # knob
```

## Victron MQTT (dbus-flashmq on Venus OS)

- Broker on the GX, port 1883. Turn on: Settings → Integrations → MQTT Access (v3.54-ish:
  Settings → Services → MQTT Access; older: MQTT on LAN). Venus OS 3.50+ security profile is at
  Settings → General → Access & Security → Local network security profile (some versions:
  Settings → General → Network security profile). It must be *Weak* with the GX password, or
  *Unsecured* (MQTT user name is ignored, the password is the GX password). *Secured* is the
  default on new devices and only opens TLS port 8883, so VicTouch (plain 1883) can't connect.
  A forgotten GX password on a Cerbo without a GX Touch means a USB-stick factory reset.
- Topics: `N/<portal id>/<service>/<instance>/<path>`, payload `{"value": ...}`.
  `{"value": null}` = invalid/unknown. An empty payload = the device went away.
- **Nothing is retained.** Data flows only while a keepalive is sent to
  `R/<portal id>/keepalive` (timeout 60 s). Empty payload = full republish of everything;
  `{ "keepalive-options" : ["suppress-republish"] }` = keep alive without the republish.
  We send the light one every 25 s and a full one every 10 minutes and on connect.
- **Quiet while the screen sleeps** (0.6.4, all screens; owner: "slow mqtt polling, it's sending so many msgs a min
  and killing battery life in the knob"). The GX pushes every change of every subscribed path (hundreds a minute); there's
  no rate setting. While the backlight is off (`asleep` in main.cpp -> `victron::quiet()`), the screen unsubscribes
  everything and keeps only the TCP connection; every 4 min (`SIP_EVERY_MS`) it subscribes for 10 s (`SIP_MS`) with a
  full keepalive = one snapshot, so data.cpp's totals (gaps < 5 min bridged with the last reading) and History still work.
  Touch/knob: subscribes + full keepalive at once; the last snapshot counts as fresh for 10 s meanwhile. `ui::update()`
  isn't called while asleep either. `/api/live` is up to 4 min old while the screen sleeps. Not confirmed on the knob yet.
- Portal ID discovery: subscribe `N/+/system/0/Serial`, which flashmq publishes
  even without a keepalive. The portal ID can also be typed in the settings page.
- Useful paths are listed in `victron::TOPICS` in `src/victron_store.cpp`.
- **Through VRM (from anywhere)**, setting `link = LINK_VRM` (added 2026-12-08 at the owner's
  request: "it needs to work on separate networks, the Cerbo GX using VRM portal"):
  - Broker `mqtt<n>.victronenergy.com:8883`, TLS. n = sum of the portal ID's characters
    (lower case) % 128 (`vrmBroker()` in `net.h`). The server is checked against Victron's CA
    (`src/victron_ca.h`, `venus-ca.crt` from dbus-flashmq, MIT, valid until 2114).
  - Log-in: user = VRM email, password = `Token <VRM access token>`
    (tokens: https://vrm.victronenergy.com/access-tokens). The VRM password log-in is deprecated.
  - The portal ID is required: VRM servers refuse wide wildcards like `N/+/system/0/Serial`, so
    discovery is skipped. Topics and keepalive are the same as local.
  - GX side: online in VRM, MQTT access on (older Venus OS: VRM two-way communication).
    The security profile doesn't matter. While a keepalive runs, the GX streams to VRM, which
    uses mobile data in a van.
  - **Works** (owner, 2026-12-08, knob on 0.2.2: "its now working via vrm and different wifi"): the
    screen on a different Wi-Fi from the Cerbo, reading it through VRM.
- **Switching relays (0.3.0)**: the screen writes `W/<portal id>/<service>/<instance>/<path>` with
  `{"value": 0|1}` (`victron::write()`). Through VRM the access token needs **Full Control**
  (Monitor Only can't write). Switchable things (`Live.switches`, `compose()`):
  - GX relays `system/0/Relay/0|1/State`, only when their function is Manual (2):
    `settings/0/Settings/Relay/Function` (relay 1) and `settings/0/Settings/Relay/1/Function` (relay 2).
    Functions: 0 alarm, 1 generator, 2 manual, 3 tank pump, 4 temperature, 5 genset helper, 6
    opportunity load. If the function isn't published the relay is shown anyway.
  - Switch outputs (Venus OS 3.50+; Energy Solutions SmartSwitch, GX IO-Extender):
    `switch/<n>/SwitchableOutput/<x>/State` (RW), `/Name`, `/Settings/CustomName`, `/Settings/Type`
    (0 momentary = "Hold" button, 1 toggle, 2 dimmable = on/off only; higher types are skipped).
    `<x>` can be a word (e.g. `output_1`), so these are found by scanning the store.
  - Not confirmed: whether GX relays also appear as SwitchableOutput on newer Venus OS, and a relay
    custom-name path (relays show as "Relay 1/2").
- Bluetooth sensors (Ruuvi etc.) appear as `temperature/<n>` services: `/Temperature`, `/Humidity`,
  `/Pressure`, `/BatteryVoltage`, `/TemperatureType` (0 battery, 1 fridge, 2 generic, 3 room, 4
  outdoor, 5 water heater, 6 freezer), `/CustomName`.
- State codes (`stateName`), AC source codes (0 none, 1 grid, 2 genset, 3 shore,
  240 inverting) and tank fluid types (`fluidName`) are in `victron_store.cpp`.

## Sensors page steady (0.6.9)

Owner (2026-12-15, Inkbirds through the bridge): "every now and again the temp sensor screen shakes up and down".
`compose()` dropped a temperature sensor the moment its Temperature was null or its service vanished (the bridge
re-registers after a Wi-Fi blip), so the page went 3 gauges -> 2 -> 3. Now `Store::held` keeps a sensor seen in the
last 3 min (`TEMP_HOLD_MS`) in its place with its last reading; `Store::clock` = the last time put()/expire() got.

## Settings behind the cog (0.6.9)

Owner (2026-12-15): "hide settings page from the swipes just accessible from the settings cog".
- 7"/4.3": `SWIPE_PAGES = P_INFO`: History's tile only swipes left, Settings & info has no page dot; the cog opens
  it, a swipe right from it goes back to History.
- Knob/4": two rounds, Now..Today and Settings / This screen / Connection (`roundLo()`/`roundHi()`). The knob, the
  4"'s side arrows and swipes stay in the round you're in; only that round's dots show. The cog on Now (and
  "All settings" on Controls) opens Settings; Home leaves.

## Shortcut buttons (0.7.0)

Owner (2026-12-16): "shortcut buttons on the larger screen only like 7in and 4.3 and 4inc models ... a bar at bottom that
has Home / Battery / Solar / Sensors / Settings" (knob unchanged). 7"/4.3": `SHORTCUTS[]` in ui.cpp replaces the old
Controls/Home/Settings buttons in the bottom bar (active page highlighted, red update dot on Settings; status pill 290 px,
brief wording). 4": `sideShortcuts()` in ui_round.cpp (`#ifdef GC_40`): Home, Battery, Solar down the left, Sensors,
Settings down the right, in place of the side arrows; the round Home button is hidden there. Other pages (Controls,
Batteries, AC, Tanks, Today, History) are reached by swiping. Owner asked to see designs before release from here on
("show me design before rolling out"): render sim mock-ups and send them first.

## Solar history per charger (0.7.0)

Owner (2026-12-16): "can you get the solar history per controller on the screen?". `SolarCharger::days[SOLAR_DAYS]`
(14, [0] today) from `solarcharger/+/History/Daily/<0..13>/Yield` (14 topics in TOPICS; store raised to 540 entries).
7"/4.3": the Solar page has shorter tiles, a colour key per charger row and a "Last 14 days" chart below, a column a day
stacked by charger (`chargerColor()`: shades of C_SOLAR), the day's total on top. Knob/4": "Tap for the last 14 days" on
the Solar page opens an overlay (`buildSolarDays()`, like a pack's page; Back/Home/knob turn closes) with the chart and
each charger's 14-day total. Shown only when 2+ days are known (PV inverters have none). Sim: `SIM_MPPT=1..4`,
`SIM_SOLARDAYS=1` (knob/4"). Not confirmed on hardware.

## Tanks / Temperatures switch, Red and Neon themes (0.7.1)

Owner (2026-12-17): "add button on sensor page to switch between water and temps": `tankTempSwitch()` in ui_pages.cpp
(7"/4.3", top right, "Temperatures | Tanks") and ui_round.cpp (knob/4", in place of the title, "Temps | Tanks"); it jumps
between P_SENS and P_TANKS; the Sensors shortcut is lit on both. Owner: "make 2 more themes" -> rejected Ocean/Outback,
wanted "brighter colours or a red theme and or neon": palettes 4 Red and 5 Neon (`PALETTES` = 6).
0.7.0 on the 4": owner said "the 4in update didnt work for v7"; later "4in works" (resolved).
**0.7.4, knob/4"** (owner, 2026-12-17: "remove the duplicate sensor page off the round knob"): P_TANKS is gone; the
Sensors tile holds two views (`eTemps`, `eTanks`), the switch flips them (`showTanksView()`), and leaving the page resets
it to Temps. Sim: page name `tanks` = Sensors in the tanks view. 7"/4.3" still have two pages.

## Home page "Boxes" (0.7.2)

Owner (2026-12-17): "switch the whole thing so home page looks more like a cerbogx with the boxes"; design approved
("that design is gold"). Setting `homeStyle` (NVS `home`, 0 Gauges default, 1 Boxes; `HOME_STYLE_NAMES`), switched by
a button on the Home page (owner: "make a button to switch full dash layouts"; 7"/4.3": `layoutBtn` in the top bar,
Now page only, shows the other style's name; 4": middle round shortcut with the shuffle symbol, between
Controls and Settings), "Home: Gauges / Boxes" on Controls and "Home page" on the phone page.
**Not on the knob** (owner, 2026-12-17: "only push new design on 7in and 4.3in and 4in not the round knob"):
ui_round.cpp `HOME_BOXES` is true only with GC_40; the knob builds no boxes, no switch, no pill, no phone-page choice. 7"/4.3": `buildBoxes()` /
`updateBoxes()` in ui.cpp (containers `nowGauges` / `nowBoxes`; flow dots on an lv_timer every 40 ms, only while the
Now page was drawn in the last 3 s). Knob/4": `roundBoxes()` / `updateBoxes()` in ui_round.cpp (`nBoxes`; the Controls/
Settings shortcuts stay; status line hidden on Now in boxes style). Sim: `SIM_HOME=1`.
Bridge board (owner asked 2026-12-17): Amazon B0F6BPF2LF = DUBEUYEW ESP32-S3 DevKitC-1 N16R8 with external antenna:
fits the bridge build as is (only BOOT/GPIO0 is used); the antenna must be fitted.

## Solar charger's own page (0.7.3)

Owner (2026-12-17): "can you get any information off the mppt like temp etc?" -> design approved ("Yes release").
VE.Direct MPPTs send no temperature; `Dc/0/Temperature` (a few VE.Can models, battery sensor) is shown when present.
`SolarCharger` gained battV/battA, tempC, error (`chargerError()` in words), mpp (MppOperationMode), load/loadA,
today's maxW/maxPvV/minBattV/maxBattV, minutes in bulk/absorption/float (`History/Daily/0/TimeIn*`, assumed minutes,
not confirmed), totalKWh (`Yield/User`), trackers + `Pv/<n>/V|P`, `pvInverter` (no page). 18 more TOPICS; store 640.
7"/4.3": tap a row on Solar (chevron) -> `buildCharger()` in ui_pages.cpp, a cover over the Solar tile (`chargerClose()`
when leaving the page). Knob/4" (0.7.5; owner, 2026-12-18: "pressing the txt is very hard", "something similar to the
battery page ... like battery 1 & 2"): the Solar page's big "Chargers" button (`sHintBtn`; straight to the 14 days when
there are only PV inverters) opens `buildChargers()`, the chargers side by side like Batteries (an outline box with the
panel symbol, solar colour while making power; owner: no fill/highlight; tap -> `buildCharger()`), with a "Last 14 days" button -> `buildSolarDays()` (its charger key
rows are big buttons too). Overlays stack: chargers < 14 days < charger page; Back returns one level, knob turn closes all.
Sim: `SIM_CHARGERS=1`. Sim: `SIM_CHARGER=<n>`, `SIM_MPPTERR=<n>`, `SIM_TRACKERS=1`.
Not confirmed on hardware.

## Upside down, knob without Controls (0.7.6)

Owner (2026-12-18): "flip screen on knob if I want charger coming out the top". Setting `flip` (NVS `flip`): main.cpp
turns every flushed block 180 degrees (pixels reversed, area mirrored) and mirrors touches, so it works on every board
(not confirmed on hardware; the sim doesn't go through main.cpp's flush). The knob turns the same way. Pill "Upside
down" on the knob/4" This screen page (Wi-Fi and uptime now share the bottom line), tick box on the phone page (all).
Owner: "remove the controls tab ... I don't need relay control on this device": on the knob (`GC_KNOB18`) the enum puts
P_CTRL last and no tile is made for it (`TILES`, `HAS_CONTROLS`); Now has only the cog. The 4" keeps Controls.

## Time to full (0.6.7)

Owner (2026-12-15): "On Home Screen can you add in countdown to full estimate time based of battery size".
`timeToFullMin()` in `model.h`: (battery size x (100 - SOC) %, or the Ah used when the size isn't known; size =
`capacityAh`, else the packs' `fullAh` summed) / charge amps. Only while charging at 0.5 A+ and under 99.5 %. Rough:
the charger tapers near full. Shown on the Now page (7"/4.3" under V A W: "Full in about X"; knob/4" battery line:
"620 W - full in 33 min"), the Battery page (7" "Time to go" row, knob/4" line under the state) and `/api/live`
(`timeToFullMinutes`).

## Code map

| File | What |
|---|---|
| `src/main.cpp` | app_main, UI task (dimming, palette rebuilds), shared `Live` snapshot with mutex |
| `src/model.h` | `Live`: everything the UI shows (kW, NAN = unknown) |
| `src/victron.cpp/.h` | esp-mqtt client, keepalive, demo mode, status text |
| `src/victron_store.cpp` | portable: topic → value store, `compose()` into `Live`, `demoFill()`. Also compiled in the sim |
| `src/net.cpp/.h` | Wi-Fi, setup hotspot `VicTouch-Setup`, settings web page, NVS namespace `vt`, `/api/live` |
| `src/data.cpp/.h` | per-minute samples (24 h) and daily kWh totals on the FAT `storage` partition |
| `src/ota*.cpp/.h` | signed OTA from GitHub Pages |
| `src/ui_common.*` | palettes, colours, formatting, status line |
| `src/ui_scale.h` | scales the 7" UI for the 4.3" (x 25/32) and the knob UI for the 4" (x 8/9) |
| `src/ui.cpp` | 7" / 4.3" shell: top/bottom bars, pages, Now page, Settings page |
| `src/ui_pages.cpp` | 7" / 4.3" Controls, Battery, Solar, AC, Tanks, Sensors, Today, History |
| `src/ui_wifi.cpp` | 7" / 4.3" on-screen Wi-Fi picker (list, QWERTY keyboard, joining) |
| `src/ui_wide.h` | declarations shared by `ui.cpp`, `ui_pages.cpp`, `ui_wifi.cpp` (not the knob) |
| `src/ui_round.cpp` | knob UI, also the 4" (with side arrows) |
| `src/main_bridge.cpp`, `bridge.cpp`, `wattcycle*.cpp`, `jbd_proto.cpp`, `basen_proto.cpp`, `thermo*.cpp` | battery bridge: app_main, GX sender (dbus-mqtt-devices), Bluetooth reader (WattCycle, JBD and Basen), frame parsing, Bluetooth thermometers (Inkbird, Govee) |
| `docs/cerbo/install.sh` | GX side of the bridge: installs dbus-mqtt-devices and the extra battery paths |
| `src/board.cpp` / `board_knob.cpp` / `board_40.cpp` | display, touch, backlight drivers (from GridCheck); board.cpp also does the 4.3"; board_40 the 4" |
| `src/fonts/` | generated by `tools/make_fonts.sh` (eh_num_56/76, eh_icons_28/44) |
| `tools/sign.py` | signs a firmware image (ECDSA P-256, trailer `GCSIG001`) |
| `tools/package.sh` | builds the GitHub Pages `docs/firmware` folder |
| `docs/` | GitHub Pages: web installer (ESP Web Tools) + `firmware/**/ota.json` |

## OTA signing

- **The repository was renamed** by the owner on 2026-12-09: `victron_touch_esp32_s3` -> `victron_esp_display`.
  GitHub Pages doesn't redirect, so the old update address (in 0.4.1 and older) went 404 and those screens
  can't see updates: they need one USB install of 0.4.2+ (or the new address typed on the phone page).

- VicTouch has **its own key pair** (made 2026-12-08, session 2; it no longer shares GridCheck's,
  because the owner had no copy of the GridCheck private key). The public half is in
  `src/signing_pub.h` and `keys/signing_pub.pem`. The private key `keys/signing_key.pem` is
  gitignored and must never be committed: it lives only in the repo secret `SIGNING_KEY` and
  the owner's own backup. If it is lost, make a new pair (`tools/sign.py newkey`, see
  `tools/package.sh`) and every screen needs one USB install of a build with the new public key.
- CI signs with the repo secret `SIGNING_KEY` (the PEM text).
- The app's project name must match (`victouch` / `victouch-knob18`) and the
  version must be newer, or the update is refused. Rollback is enabled.
- OTA URLs: `https://mrdinte.github.io/victron_esp_display/firmware/ota.json` (7"),
  `.../firmware/43/ota.json` (4.3"), `.../firmware/40/ota.json` (4"), `.../firmware/knob18/ota.json` (knob) and
  `.../firmware/bridge/ota.json` (battery bridge).

## Gotchas

- **`Live` is 1.6 KB** (since 0.3.0's switches). Never put one, or a `Live()` temporary, on a small task stack:
  0.3.0-0.4.0 restarted the knob as soon as Wi-Fi came up (victron task, 6 KB stack, frame 3.9 KB), and
  every OTA to those versions rolled back ("update looping"). Use `clearLive()` and static/heap copies; the
  victron task has 8 KB. Since 0.6.0 (`Live::packs`) it is about 2.3 KB. Check frames with `-fstack-usage` (compile_commands.json in `.pio/build/<env>`).
- **The UI task has a watchdog** (0.4.2): it subscribes itself (`esp_task_wdt_add`), and `CONFIG_ESP_TASK_WDT_PANIC=y`
  with a 20 s timeout and idle tasks not watched (`sdkconfig.defaults*`). `LV_ASSERT_HANDLER` is `abort()`. Before, a hung
  UI loop sat there for good: owner (2026-12-09) "when the device goes to sleep neither the button or touching the screen
  wakes it", knob on battery at over 80 %, only plugging in USB brought it back. Cause not pinned down yet; after a
  watchdog restart the screen says "it froze (watchdog)". The knob's side "button" is a hardware power switch on the
  bottom board (the S3 can't read it). `sdkconfig.<env>` files are generated from the defaults and not committed.
- Internal RAM is tight on the 7" (RGB panel frame buffers). Big buffers go to PSRAM
  (`heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`). The MQTT store is in PSRAM.
- The eh_num_* fonts contain digits, `.`, `-`, `%`, `:`, en dash and a few letters only.
  Use Montserrat for normal text.
- The degree sign is in built-in Montserrat (0xB0).
- LVGL chart values used to be 16-bit; since 0.4.0 `LV_USE_LARGE_COORD` is 1 (all boards) because
  the 7" tileview has 10 pages side by side and 10 x 1024 px is past the 16-bit limit (8191): page 8
  and 9 drew on top of page 0. The History page still scales its values.
- LVGL recolour (`#rrggbb text#`) plus word wrap mis-measures the line: words after a coloured run
  get pushed past the label edge and vanish. End lines with `\n` right after coloured words.
- The sim keeps LVGL objects in `sim/build/lvgl-<lv_conf.h hash>`; a changed lv_conf.h rebuilds them.

## Status (session 2, 2026-12-08)

**Both firmwares build** (7": 41% flash, 15% RAM; knob: 39% flash) with no warnings in our
code. GitHub Actions builds both on every push.

**First hardware test (2026-12-08):** the owner installed 0.1.0 on the **round knob screen**
and it works with their Cerbo GX over local MQTT on the same Wi-Fi. The 7" isn't in use yet.
Later the same day the VRM connection worked too, with the screen on a different Wi-Fi from the Cerbo,
and the on-screen Wi-Fi change (0.2.2) was used to join it.

Done:
- [x] GridCheck base, MQTT client/store/demo, net/settings page, data logger
- [x] 7" UI (Now, Battery, Solar, AC, Tanks & temps, Today, History, Settings & info) + setup card with QR
- [x] Knob UI (Now, Battery, Solar, AC, Tanks & temps, Today, Settings, This screen, Connection)
- [x] CMake names `victouch` / `victouch-knob18` (0.1.0 first release; 0.2.0 adds VRM; 0.2.1 slower Change Wi-Fi, stops retrying lost Wi-Fi after 2 goes; 0.2.2 change Wi-Fi on the knob screen itself; 0.3.0 knob: Venus OS-style Now gauges, Controls page with relays, Sensors page; 0.3.1 screen sleeps (backlight off) after 10 min, both screens; 0.3.2 hourly update checks, red dot on the knob; 0.4.0 the knob's
  Controls, Sensors, Now gauges and on-screen Wi-Fi picker on the 7" and 4.3", first 4.3" release; 0.4.1 fixes the
  knob restarting once Wi-Fi came up (victron task stack overflow, see Gotchas), slower knob page turning, Venus-style
  7"/4.3" Now page, centred tank bars, update failures explained on screen; 0.4.2 UI watchdog: the knob stayed dark and dead after sleeping, battery full, see Gotchas; 0.5.0 the 4" ES3C40P replaces the 4.3", CI builds the three screens in parallel with a build cache), MicroLink/Tailscale removed
- [x] PC preview (`sim/`) with Victron scenes; screenshots checked and fixed
- [x] VRM connection mode (local or "From anywhere, through VRM"), TLS with Victron's CA; preview: `SIM_VRM=1`
- [x] `tools/package.sh`, install page `docs/index.html`, `.github/workflows/build.yml`
- [x] README, TECH_NOTES, THIRD_PARTY rewritten for VicTouch; `docs/images/screen-7b.png`, `screen-knob18.png`

## Next steps

1. Done: merged to `main` (MrDinte/victron_touch_esp32_s3#1, 2026-12-08). Pages source is GitHub Actions.
   The install page is live at https://mrdinte.github.io/victron_esp_display/ with 0.1.0 for both
   screens; both published app files were checked with `tools/sign.py verify` against the new key.
2. Everything lives on `main`. The old `claude/keen-mayer-pk0hy0` branch is fully merged; the session
   wasn't allowed to delete it, so the owner deletes it on GitHub (Branches page). Release = raise `EH_VERSION`, then merge to `main`.
3. First test on real hardware with a real GX device (the owner installed 0.1.0 on 2026-12-08). Things to watch:
   - how much mobile data the GX uses while the screen is on through VRM (VRM itself works)
   - the portal ID is found by itself (`N/+/system/0/Serial`) and data keeps flowing (keepalive)
   - the MQTT store (320 entries) is big enough for a full system: if values go missing, raise it
   - DC loads: `system/0/Dc/System/Power` only exists if the GX has a DC system measurement (a
     SmartShunt in DC-meter mode, or "Has DC system" on). Otherwise DC loads show "Not measured"
   - tank `Remaining` is in m3 (shown x1000 as litres); temperature types and tank fluid codes
   - the AC input type from `settings/0/Settings/SystemSetup/AcInput1` (only used for "As the GX says")
4. Done in 0.5.0: the 4" ES3C40P replaces the 4.3" (see the board list at the top); waiting for the owner's
   first test on the real board. Owner deferred ("lets worry about friagate later"): show
   Frigate cameras (possible as snapshots from Frigate's HTTP API `/api/<camera>/latest.jpg`, refreshed every
   second or two; needs the Frigate address and camera names).
5. **WattCycle batteries**: done in 0.6.0 as the battery bridge (see the board list at the top); waiting for the
   owner's board and first test. Original plan (owner, 2026-12-09): read the caravan's WattCycle LiFePO4 batteries
   (Bluetooth BMS). The screen is in the car, away from the caravan, so the plan is a small ESP32-S3 board in the
   caravan (owner to buy an "ESP32-S3 DevKitC-1 N16R8" or M5Stack AtomS3 Lite): it reads the batteries over BLE and
   publishes them to the Cerbo's MQTT for the community add-on dbus-mqtt-devices, so they appear in Venus OS, VRM and
   on every screen. Better if the batteries have a CAN/RS485 port (cable to the Cerbo, no board). Waiting for the
   model/count. Protocol references: github.com/frabnet/esphome-wattcycle-ble, github.com/Nutz95/WattcycleEsp32Gateway
   (fixed "HiLink" key, Modbus-like frames; check their licences before reusing code). dbus-serialbattery doesn't list
   WattCycle. BMSs usually allow one BLE connection at a time (the phone app blocks it).
6. Ideas not done yet: alarms page; switching the inverter mode from the screen (`W/` writes exist now
   for relays, but the inverter is left alone on purpose: a stray tap could turn it off); local MQTT over TLS (port 8883, for the "Secured"
   profile; the VRM link already uses TLS), pausing the VRM keepalive while the screen is dimmed
   to save the van's mobile data.
7. **KickAss inverter-charger over Bluetooth** (owner, 2026-12-11: "could you grab all data from Bluetooth for a kickass
   AC/DC multiplus"; **owner doesn't have the inverter yet**, so parked). Model **KAPSWICHG3200**: KickAss 12 V to 230 V
   3200 W pure sine inverter, 2200 W / 180 A AC charger, transfer switch, built-in Bluetooth, app **KA Charge** (same app
   as the FlexiCharge charger; app shows/sets battery type, charge mode, on/off, 32 h history), optional OLED remote
   socket. Product page: kickassproducts.com.au/products/kickass-12v-to-230v-pure-sine-wave-3200w-inverter-charger-integrated-bluetooth
   (JS page; append `.json` for the Shopify text). No public protocol found. Plan: owner captures an Android "Bluetooth
   HCI snoop log" while using KA Charge (connected, on AC and inverting, one setting changed; pull with `adb bugreport`),
   or decompile the KA Charge APK; then the battery bridge connects to it too and sends it to the Cerbo through
   dbus-mqtt-devices as an inverter/charger (AC in/out, charge current, state). Venus OS won't control it like a Victron
   Multi; leave on/off out unless the owner asks. It probably takes one BLE connection, so add it to "let go 10 min".

## What the owner has to do (tell them when the build works)

- [x] Repo secret `SIGNING_KEY` added by the owner (2026-12-08) = the whole text of the VicTouch
  private key, made in session 2. The owner keeps a backup copy; the container copy was deleted.
- [x] Settings → Pages → Source: GitHub Actions; merged to main; install page live (2026-12-08).
- On the GX: turn on MQTT. Set Local network security to Unsecured, or Weak and enter the GX password on the VicTouch phone page.
- First install over USB from the web installer page; updates then come over the air.

## Reference links

- Victron dbus-flashmq (MQTT topics, keepalive): https://github.com/victronenergy/dbus-flashmq
- Keepalive discussion: https://community.victronenergy.com/t/keepalive-cerbo-mqtt-telegraf-influx-grafana/60367
- Only system/0/Serial published (no keepalive): https://community.victronenergy.com/t/mqtt-not-publishing-on-lan-only-serial/40210 and https://communityarchive.victronenergy.com/questions/6553/mqtt-only-see-system0serial.html
- PowerDot (layout inspiration): https://energynexus.at/geraete/powerdot
- Caravan example (CC BY-NC, ideas only, no code): https://github.com/fredrikrudin/esp32-S3-ws4-caravan
- GridCheck base: https://github.com/MrDinte/GridCheck_Screen (clone it again for reference: session scratch copies don't survive)

## Tool notes

- Fonts: `npm i lv_font_conv` somewhere, then `LVGL_DIR=<.pio/libdeps/<env>/lvgl> tools/make_fonts.sh` (needs the LVGL `scripts/built_in_font` folder, i.e. after one `pio run`).
- The PlatformIO/ESP-IDF toolchain works in the cloud container (the GridCheck knob build took about 200 s from cold).
- Commit messages end with the Co-Authored-By / Claude-Session lines. No model names in repo files.

## Session 1 context dump (design details and decisions)

Everything known at the end of session 1 that the code alone doesn't make obvious.

### How the owner asked for it
- The first message asked for a Victron dashboard like their GridCheck screen, reading their
  data by turning on MQTT on the GX. It should have the same kind of OTA updates as GridCheck
  and several colour options, dark and light. Examples given: the PowerDot (energynexus.at),
  the caravan repo (4" screen) and GridCheck_Screen.
- Later: "store everything on github no local storage and keep all notes in the claude.md file for memory".
- Later: stop for now and put everything in CLAUDE.md (done), then dump the context (this section).

### Victron MQTT client (`src/victron.cpp`)
- esp-mqtt with client id `victouch-<last 3 MAC bytes>`, keepalive 30 s, buffer 2048,
  task stack 6144. Its own FreeRTOS task "victron", core 0, priority 2. The UI task runs on core 1, priority 3.
- If a password is set with no user name, the user name `victouch` is sent (the GX ignores the user name).
- On connect: subscribe `N/+/system/0/Serial`. Once the portal ID is known (from settings or
  the first Serial seen), subscribe every topic in `TOPICS` with that portal ID and send a full keepalive.
- Keepalive: light (`suppress-republish`) every 25 s, full (empty payload) every 10 min.
- Loop every 1 s: values not refreshed for 25 min are dropped (`expire`), then `compose()` → `Live`.
  `l.ok` = broker up and data received in the last 60 s. A minute sample (`data::addReading`)
  is taken every 2 s.
- The client is restarted when the GX settings change (host, port, user, password, portal, demo) or Wi-Fi comes back.
- Error texts for the user: password needed (Weak security), refused, MQTT off on the GX,
  no answer (wrong IP). If no Serial arrives within 15 s: "enter its Portal ID".
- Demo mode: `demoFill()` makes up a camper: 2 MPPTs, shore power part of the time, 3 tanks, 3 temperatures.

### Store and compose (`src/victron_store.cpp`, portable, used by the sim too)
- `Store(320)`: a flat array (in PSRAM on the ESP) of {key[72], str[30], num, ms}, linear search,
  swap-remove. The key is `<service>/<instance>/<path>`.
- `parseValue` handles strings, null, true/false and numbers in `{"value": ...}`.
- `compose()`:
  - Battery from `system/0/Dc/Battery/*` (Soc, Voltage, Current, Power, Temperature, TimeToGo).
    Consumed Ah and capacity come from the `battery/<n>` service.
  - Solar = `system/0/Dc/Pv/Power`, or the sum of the MPPTs, plus AC-coupled PV (`Ac/PvOn*`).
  - AC in = Grid + Genset phases. AC loads = Consumption phases. DC loads = `Dc/System/Power`.
  - The inverter/charger is the first `vebus`, `multi` or `inverter` service found.
  - Tanks and temperatures are listed by instance. Alarms take the worst level.
  - Units: `Live` holds power in kW and NAN = unknown.

### Settings (`src/net.h`, NVS namespace `vt`)
- Fields: ssid, pass, link (0 local, 1 VRM), vrmUser, vrmToken, host, mqttPort (1883), mqttUser, mqttPass, portalId, demo, tz (default
  Sydney), brightness 80, PIN salt/hash, acName (index into `AC_NAMES`: 0 AC (default) / 1 Shore / 2 Grid / 3 Generator / 4 as the GX says),
  lowSoc 20, celsius, palette, theme (0 dark, 1 light, 2 auto by night hours), dimAfterMin 5,
  dimLevel 10, sleepAfterMin 10 (backlight off; 0 = never; added 0.3.1), nightDim, nightStart 20:00, nightEnd 07:00, updateUrl.
- NVS keys: ssid pass link vrmuser vrmtok host port muser mpass portal demo tz bright acname lowsoc celsius palette
  theme dimafter dimlevel sleepafter nightdim nstart nend psalt phash updurl.
- On the phone page, typing `-` as the MQTT password clears it; leaving it blank keeps the old one.
  The portal ID must be hex. The setup hotspot is `VicTouch-Setup` (192.168.4.1) and the hostname is `victouch`.
- Web routes: `/` page, save, `/api/live` (JSON of `Live`, for scripts or Home Assistant),
  OTA status/check/install, firmware upload, restart. Unknown paths redirect home (captive portal).
- Page cards: Status, Wi-Fi, Victron GX device (IP, GX password, port, portal ID, user, demo, help), System
  (AC name, low SOC, C/F), Screen, Firmware, PIN.

### Look (`src/ui_common.cpp`)
- 4 palettes × dark/light: Victron (navy and Victron blue), Sunset (pink and amber), Forest (green
  and gold), Mono (black/white and cyan, best in sunlight). Each palette has colours for bg,
  tile, ink, muted, faint, accent, solar, AC in, battery, AC loads, DC loads, good, warn and bad.
- The status line has priorities: OTA → not set up → Wi-Fi → can't reach GX → GX alarm → battery
  low → on shore charging / on shore → solar charging → on battery with time left → running on solar → all quiet.
- `fmtPower`: W below 1 kW, kW above. `fmtTemp` uses the degree sign (it is in Montserrat).

### 7" UI (1024×600; `ui.cpp` + `ui_pages.cpp` + `ui_wifi.cpp`; the 4.3" uses it scaled)
- Top bar 72 px: clock/date, plus chips for solar today and the first temperature (or battery V).
  Bottom bar 64 px: status pill (max 470 px, dots when longer), 10 page dots, Controls (power icon),
  Home and Settings buttons, a red dot on Settings when an update is available.
- Pages (0.6.0): Now, Controls, Battery, Batteries, Solar, AC, Tanks, Sensors, Today, History, Settings & info.
- Now (0.4.1, Venus OS style; owner: "I dont like the home page with arrows and circle in middle use more
  venus styles"): four cards, Solar and AC input on the left, AC loads and DC loads on the right (each:
  icon, title, big value in eh_num_56, a state line, "Today X kWh"; tap opens Solar / AC / AC / Today).
  In the middle, round gauges that fill from the bottom like the knob's: left battery SOC outermost
  plus up to 3 tanks; right solar, AC in, AC loads, DC loads against the most each has shown since
  start (at least 0.4 / 1.0 / 0.6 / 0.3 kW). Centre: SOC %, battery state, "V A W", time left; the
  inverter name and state above; a tank legend (Montserrat 16) below.
- Battery: an upright battery fills with the charge (amber at or below lowSoc). Fact rows: V, A,
  W, time to go, Ah used of capacity, temperature, today in/out, today's lowest/highest SOC.
- Solar: tiles for now, today and yesterday, then a row per MPPT (name, state, PV V, W, today), up to 4.
- AC: three cards. AC input: power, connected, V, A, Hz, input limit. Inverter/charger: state, switch mode, out V/Hz. Loads: AC and DC.
- Controls (0.4.0, like the knob's): a switch tile per relay/switch output (6 max, 2 columns; momentary
  ones get a "Hold" button). Same write/6 s wait/note logic as the knob. Right: "This screen" tile with
  brightness - / + (not on the 4.3": on/off backlight), Theme, Colours, Dim, Sleep, Change Wi-Fi.
- Tanks: up to 6 tall vertical bars (temperatures moved to Sensors in 0.4.0). Waste tanks warn at ≥80 %, the others at ≤15 %; fresh water is a lighter blue than the battery.
- Sensors (0.4.0): a round gauge per temperature sensor side by side (4 max; 300/280/250/210 px):
  outer arc temperature (-20..50 °C), inner arc humidity, pressure below. Colours as on the knob.
- Wi-Fi picker (0.4.0, `ui_wifi.cpp`): full-screen overlay built last. List of networks (tick on the
  current one, "open", signal icon coloured by strength) with Look again / Type a name / Use a phone /
  Cancel on the right; then a QWERTY keyboard (abc, ABC, 123, #+= pages; password in plain text);
  then joining (spinner, Try again / Choose another / Done, closes 5 s after joining). Opened from
  the Settings & info Wi-Fi row, the Controls page, and "Choose Wi-Fi here" on the setup card. "Use a
  phone" opens the hotspot: the Now page's setup card then shows "Change Wi-Fi", the QR once the
  hotspot is up, and Close (N min). Preview: `SIM_WIFIPICK=1..4` also on the 7"/4.3".
- Today: kWh tiles for solar, from shore, AC loads and DC loads, into and out of the battery, a
  "where today's energy came from" split bar, and a note line.
- History: 1 day (lines every 10 min for solar, loads, AC in, plus SOC on the right axis), or 7/30 days of bars.
  Chart values are scaled to fit LVGL's 16-bit range.
- Settings & info: phone address, Wi-Fi, GX, System, last problem, last reading, firmware (tap to check, again to install).
  Pills: Colours (cycles), Theme, Dim, Restart. Reset all: hold for 5 s.

### Knob UI (360×360 round; `ui_round.cpp`)
- 10 pages on the knob (0.7.6, no Controls; the 4" has 11): Now, Controls (4" only), Battery, Batteries, Solar, AC input, Sensors (Temps | Tanks), Today, Settings, This
  screen, Connection. The knob turns round and round through them; swiping works too. Since 0.4.1 (owner:
  "slow down the page scrolling its way too fast") one page per turn, at most one every 350 ms
  (`KNOB_GAP_MS`); the Wi-Fi list scrolls one row per turn.
- Owner (2026-12-08): "make it look more like the venusOS with the round graphs", "settings shortcuts
  etc on page", "see sensor like bluetooth temp etc and control relays if possible".
- Now (Venus OS "Brief"-style): gauges round the edge that fill from the bottom up. Left (120°-240°):
  battery SOC outermost, then the first 2 tanks. Right (300°-60°, `LV_ARC_MODE_REVERSE`): solar,
  AC input, loads, each against the most it has shown since start (`gPeak`, at least 0.4/1.0/0.6 kW).
  Centre: SOC, battery line (one line, 16 px when long), Solar | AC | Loads values, the 2 tanks' levels
  in their gauge colours (or solar today). Top: two round shortcut buttons, Controls (power icon)
  and Settings (cog). The status line moves up to y = 258 on Now (150-170 px wide, between gauges).
  Fresh water is a lighter blue than the battery (`tankColor()`).
- Controls: a switch row per relay/switch output (6 max; momentary ones get a "Hold" button). A tap
  writes at once; the row ignores the GX's state for up to 6 s while waiting for it to follow, then
  shows a note (VRM: token needs Full Control; local: relay function must be Manual). Below: brightness
  - / +, Theme, Colours, Change Wi-Fi, All settings. Scrolls by touch.
- Sensors (like Venus OS's Environment): a round gauge per temperature sensor (4 max; 1 = big, 2 side
  by side, 3, 2x2): outer arc temperature (-20..50 °C; blue fridge/freezer/cold, amber hot), inner
  arc humidity when the sensor has it; pressure shown with a single sensor. Tanks moved to their own page.
- The edge ring shows SOC on Battery, and solar today against yesterday on Solar (hidden elsewhere).
- The status line is at y = 282 (hidden on Controls, Tanks, Sensors, Settings, This screen and Connection). Page dots are at y = 314.
- **Home button** (0.6.1, owner: "i want a back to home button on every page"): a 32 px round button with
  the house symbol at the left edge, middle height (`LV_ALIGN_LEFT_MID`, x 20: inside the Battery/Solar edge
  ring, clear of every page's content; the top clashed with page titles). Hidden on Now (`syncHome()` after
  every page change). Also on the 4" (scaled). The 7"/4.3" already have Home in the bottom bar on every page.
- Preview: `SIM_TEMPS=1..4` sensors, `SIM_NOSWITCH=1` (no relays); the sim scenes have 3 switches.
- Connection rows: Wi-Fi, Address, Internet, GX device (IP:port), MQTT (msgs/min), Data (portal, age),
  plus the last problem text.
- "Change Wi-Fi" opens the hotspot and shows a QR code for `WIFI:T:nopass;S:VicTouch-Setup;;`.
  Since 0.2.1 (owner: "it doesn't give time to join before rejoining old wifi"): the QR shows only
  once the hotspot is really up (`net::setupHotspotReady()`; the network scan first takes a few
  seconds, and a phone that scanned early found nothing and went back to its own Wi-Fi). The
  hotspot stays open while a phone is on it and closes 10 minutes after the last one leaves; the
  Close button shows the minutes left. The overlay and the phone page tell people to stay on
  the hotspot when the phone says it has no internet.
- **Change Wi-Fi on the screen itself, no phone** (0.2.2, knob only; owner: "i want to be able to change
  wifi on device no matter how clunky", "make font larger", "i dont want to use my phone"). Settings →
  Change Wi-Fi, or "Choose Wi-Fi" on the Now page while the hotspot is up. A list of nearby networks
  (22 px text; the knob scrolls it; current one ticked), then a keyboard for the password: 4 pages
  (abc, ABC, 123, #+=) of 7 big keys a row, alphabetical because a 10-key QWERTY row is too small on
  the round screen; the knob flips the page. The password shows in plain text, the end of it when
  long. Rows "Look again", "Type a name" (hidden network) and "Use a phone" (the old hotspot + QR).
  `net::joinWifi()` tries the network first and saves it only once joined; if it fails ("Wrong
  password", "Can't find that Wi-Fi") the screen goes back to the old Wi-Fi and offers Try again
  (typed text kept). The knob has no push button, so everything is tapped. Preview:
  `SIM_WIFIPICK=1..4` (`sim/render_round.sh`). The 7" and 4.3" have their own since 0.4.0.
- Saved Wi-Fi not found (owner: "if you cant find old wifi its stops trying to reconnect after 2 goes
  and allows you as much time as you want to find new wifi", 0.2.1, both screens, `net.cpp`): the
  screen tries the saved Wi-Fi twice (`STA_TRIES`), then stops and opens the setup hotspot at once.
  The real cause of phones being thrown off the hotspot was the old 2-second retry loop: every
  attempt scans all channels. It has another 2 goes every 2 minutes (`STA_RETRY_MS`), but only when
  no phone has been on the hotspot for 2 minutes, so a slow-starting router still gets picked up.

### Screen sleep (0.3.1, owner: "add screen going to sleep after 10min")
- `main.cpp` UI loop: dims after `dimAfterMin` (and overnight), then the backlight goes off after
  `sleepAfterMin` without a touch (default 10, choices `SLEEP_CHOICES` 0/5/10/15/30/60), day or
  night. A touch or a knob turn wakes it; that first touch/turn only wakes, it presses nothing.
- Set on the phone page ("Turn the screen off"), the knob's This screen page and the 7" Settings
  page (pill next to Reset). Screens updated from older versions get 10 min (NVS key missing).

### Fonts
- `eh_num_76/56`: digits . - % : en dash and a few letters. `eh_icons_44/28`: Font Awesome 5 Free solid icons:
  sun f185, home f015, bolt f0e7, battery f240, solar panel f5ba, plug f1e6, cog f013, tower f519,
  bulb f0eb, water f043, thermometer f2c9, car battery f5df, gas pump f52f, snowflake f2dc,
  fire f06d, charging station f5e7, ship f21a, car f1b9.

### Signing / OTA
- `tools/sign.py` appends an ECDSA P-256 signature with the trailer `GCSIG001`. `ota_verify.cpp` checks it
  against `src/signing_pub.h` (VicTouch's own key since session 2; it was GridCheck's before). The error text says "isn't signed with the VicTouch key".
- The OTA JSON lives at `docs/firmware/ota.json` (7") and `docs/firmware/knob18/ota.json`. It is checked at boot and
  every hour (`CHECK_EVERY_MS` in `ota.cpp`); the red dot (`ota::showDot()`) shows when an update is available. It only installs when the user taps (twice on the knob).
- Since 0.4.1 a failed update says why, on the screen and the phone page (`Status::problem`, sticky): an
  `RTC_NOINIT_ATTR` breadcrumb (step + percent) plus `esp_reset_reason()` tell "restarted while downloading
  at N% - it crashed / froze / the power dipped" and "the new version didn't start, back on the old one".
  During an install the MQTT client is paused (`victron::pause`) and the backlight is held at 20 %.

### Known loose ends noticed while writing
- `ui_pages.cpp` `updateToday` builds a std::string inline for the SOC range: fine, but
  `<string>` comes in only through `net.h`.
- `ui_common.h` declares `fmtTemp` with an old comment saying there's no degree sign; the code uses °.
- `sim/` and `tools/package.sh` still have GridCheck names and stubs.
- `TECH_NOTES.md` and `THIRD_PARTY.md` are still GridCheck's text.

## Session 2 notes (2026-12-08)

- The owner asked to start again and continue after the context dump; this session got both
  firmwares building, the sim working, layout fixes, packaging, CI and docs.
- Shore/AC input colour: it used to be grey (read as "off"). Now it has its own colour per
  palette (Victron dark `#e8709f` pink, Sunset cyan, Forest lilac, Mono grey), muted when not
  connected.
- `Live.acInType` comes from `settings/0/Settings/SystemSetup/AcInput1` (1 grid, 2 generator,
  3 shore). It is only used when the name setting is "As the GX says".
- `acInName()` gives the label ("AC"); `acInLower()` gives the in-sentence form ("On AC power",
  "From AC"; "shore"/"grid"/"generator" in lower case when chosen).
- 7" Now page: when not set up (or in hotspot mode), a full-page setup card shows a QR code: the
  Wi-Fi join code `WIFI:T:nopass;S:VicTouch-Setup;;` in hotspot mode, else the settings page URL.
- History chart: LVGL draws the secondary-axis labels outside the chart to the right, so the line
  chart is 56 px narrower. The bar-chart x labels use LVGL's own group formula
  `x = (w - block_w) * i / (n - 1)`, with `block_w = (w - (n - 1) * gap) / n`.
- Sim scenes: `day` (solar charging), `shore` (plugged in, charging), `night` (low battery,
  inverting), `bare` (battery monitor only), `error` (MQTT off), `setup`. Pin the clock with
  `SIM_TIME=$(date -u -d "2026-12-08 04:20:00" +%s)` for daytime screenshots.
- CI: `.github/workflows/build.yml`. Every push builds both screens and the sim. On `main` it also
  signs (secret `SIGNING_KEY`) and deploys `docs/` to Pages. Firmware files are not committed;
  they only exist in the Pages deployment.
