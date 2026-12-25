# VicTouch: a Victron dashboard for ESP32-S3 screens

A touch-screen dashboard for a Victron system: a campervan, caravan, boat, or an
off-grid or home system. It runs on four ESP32-S3 screens:

- **7"**: [ESP32-S3-Touch-LCD-7B](https://www.waveshare.com/esp32-s3-touch-lcd-7b.htm) (1024×600, touch)
- **4.3"**: [ESP32-S3-Touch-LCD-4.3](https://www.waveshare.com/esp32-s3-touch-lcd-4.3.htm) (800×480, touch; the 7" pages, scaled. Its backlight can't be dimmed, only switched off)
- **4"**: [LCDwiki ES3C40P](https://lcdwizard.com/boards/lcdwiki-es3c40p) (480×320 ST7796 SPI, touch; sold as "es3c40p-ns". The round screen's pages, with arrows at the sides to turn them)
- **Round knob**: [ESP32-S3-Knob-Touch-LCD-1.8](https://www.waveshare.com/esp32-s3-knob-touch-lcd-1.8.htm) (360×360, touch and a rotary knob; also the black-case 1.8B)

It reads your **GX device** (Cerbo GX, Ekrano GX, Venus GX, or a Raspberry Pi running
Venus OS) over **MQTT**, in one of two ways:

- **On the same network:** straight from the GX device over your local Wi-Fi. No cloud and no VRM account needed.
- **From anywhere, through VRM:** through Victron's VRM MQTT servers, so the screen can be at home
  while the GX device is in the van or boat. Needs a VRM account and a VRM access token.

![7-inch screen](docs/images/screen-7b.png)

![4.3-inch screen](docs/images/screen-43.png)

![4-inch screen](docs/images/screen-40.png)

![Round knob screen](docs/images/screen-knob18.png)

What's new in each version: [CHANGELOG.md](CHANGELOG.md).

## What it shows

- **Shortcut buttons** (7", 4.3" and 4"): Home, Battery, Solar, Sensors and Settings from any page
- **Now**: battery charge and power, solar, AC input, AC loads and DC loads, as round gauges like Venus OS,
  or (7", 4.3" and 4") as **boxes with moving flow dots like the GX device's Overview** (one tap on the switch button on the Home page)
- **Controls**: switch the GX device's relays (when their function is Manual) and switch outputs
  such as a SmartSwitch or GX IO-Extender, plus brightness, theme, colours, dimming and Wi-Fi
- **Battery**: charge, voltage, current, power, time to go, Ah used, temperature, today's in/out and lowest/highest charge
- **Batteries**: each battery with its own BMS (WattCycle Bluetooth batteries through the
  [battery bridge](#bluetooth-batteries-the-battery-bridge)): how full each one is, whether parallel batteries
  share the work evenly, and per battery the cell voltages, balancing, temperatures, cycles, health and BMS warnings
- **Solar**: now, today and yesterday, each solar charger (state, panel voltage, power, today's yield), and the
  last 14 days split by charger (on the knob and the 4": tap the Solar page), and a page per charger: panels, battery,
  today's best, charge stages, load output, total made and faults
- **AC**: the AC input (voltage, current, frequency, input limit), the inverter/charger (state, switch, output) and loads
- **Tanks**: fresh/grey/black water, fuel, LPG
- **Sensors**: a round gauge per temperature sensor (Bluetooth ones such as Ruuvi too), with humidity and air pressure
- **Today** (all screens) and **History** (7" and 4.3"): energy in and out today, the last 24 hours, and 7 or 30 days
- **Settings**: colours, theme, dimming, firmware updates, and changing Wi-Fi on the screen itself
  (a list of networks and a keyboard, no phone needed)

The AC input is called **AC** on the screen. On the phone settings page you can call it
Shore, Grid or Generator instead, or use whatever the GX device says.

**Colours:** six palettes (Victron, Sunset, Forest, Mono, Red, Neon), each in dark and light, plus an
**Auto** theme that goes dark overnight. Change them on the screen or from your phone.

## Install

1. **Turn on MQTT on the GX device:** **Settings → Integrations → MQTT access** → on.
   On older Venus OS it's **Settings → Services → MQTT on LAN**.
   - On Venus OS 3.50 and later, also check **Settings → General → Access & Security → Local
     network security profile**. Choose **Weak** and enter the GX password on VicTouch's settings
     page, or **Unsecured**. **Secured** (the default on newer GX devices) doesn't work: it only
     opens the encrypted port 8883.
   - Note the GX device's IP address (Settings → Ethernet or Wi-Fi), and give it a fixed
     address in your router.
   - **Not on the same network?** Choose **From anywhere, through VRM** on the phone page instead.
     Enter your VRM email, a VRM access token (make one at
     [vrm.victronenergy.com/access-tokens](https://vrm.victronenergy.com/access-tokens)) and the
     Portal ID (on the GX: Settings → VRM online portal). The GX device must be online in VRM with
     MQTT access on. It then streams its live data to VRM while the screen is on, which uses
     mobile data in a van or boat.
2. **Install the firmware over USB** from the install page:
   **https://mrdinte.github.io/victron_esp_display/** (use Chrome or Edge on a computer).
3. **Set it up from your phone:**
   - Join the Wi-Fi **VicTouch-Setup** (the screens show a QR code for it). The settings page
     opens; if not, go to http://192.168.4.1.
   - Choose your Wi-Fi, enter the GX device's IP address and Save. The screen finds the
     GX device by itself.
   - No GX device to hand? Tick **Show demo data instead**.

The settings page is also at the screen's address on your network (shown on the screen),
with a JSON feed at `/api/live` for scripts or Home Assistant.

## Bluetooth batteries: the battery bridge

WattCycle batteries, and batteries with a JBD Bluetooth BMS (Xiaoxiang and many more) or a Basen one (Roamer SMART2/3), only talk
Bluetooth, and the Cerbo can't read them. The **battery bridge** is a
small ESP32-S3 board (no screen) that sits near the batteries, reads their BMS over Bluetooth and
passes everything to the GX device. From then on the batteries are on the Cerbo, in VRM (with graphs)
and on every VicTouch screen, which gets a **Batteries** page with each battery, its charge and its cells.

**7" and 4.3"**: both batteries at the top, then each battery's cells, temperatures, cycles and health (scroll down):

![Batteries page on the 7-inch screen](docs/images/batteries-7b.png)

**Round knob and 4"**: how full each battery is; tap one for its own page with its cells (middle):

![Batteries page on the round knob and the 4-inch screen](docs/images/batteries-small.png)

The cells are the upright bars: the lowest and highest are marked, and the one the BMS is balancing
gets the balancing symbol. Under the batteries, the screen says whether they **share the work evenly**
(parallel batteries that drift apart in voltage, charge or current are flagged).

### Setting it up

You need an **ESP32-S3 dev board with 16 MB flash and 8 MB PSRAM** ("N16R8", about $15-25; one
with an external antenna reaches further), a USB cable, and a computer with Chrome or Edge.

1. **Get the Cerbo ready (once).** MQTT on, as in [Install](#install) step 1. Then add the free
   community add-on **dbus-mqtt-devices**, which lets the bridge create battery devices on the Cerbo:
   - On the GX: **Settings → General → Access level → Superuser**, set a root password, and turn
     on **SSH on LAN**.
   - From a computer on the same network:
     ```bash
     ssh root@<GX IP address>
     ```
     ```bash
     wget -qO - https://mrdinte.github.io/victron_esp_display/cerbo/install.sh | sh
     ```
   - Run the second line again after a Venus OS update if the battery cells stop showing.
2. **Install the bridge firmware** over USB from
   **https://mrdinte.github.io/victron_esp_display/**, step **6. WattCycle batteries** (tick **Erase device** the first time). If the board
   isn't found: hold **BOOT**, tap **RST**, let go and try again (or try the board's other USB port).
3. **Set it up from your phone.** Join the Wi-Fi **VicTouch-Bridge**. Enter your Wi-Fi, the GX
   device's IP address (and the GX password if you use one) and how many batteries you have. Save.
4. **The bridge finds the batteries by itself.** It picks the nearest WattCycle, JBD or Basen (Roamer) batteries and
   remembers them, so a neighbour's batteries are never read by mistake. Or choose them yourself on the
   bridge's page: it lists every Bluetooth device it hears; tick yours and pick the type (WattCycle, JBD or Basen).
5. **On the Cerbo** they appear as **WattCycle 1**, **WattCycle 2** and **WattCycle bank** (the
   two together). Without a SmartShunt, choose **WattCycle bank** under **Settings → System setup →
   Battery monitor** to use it for the system's charge level.
6. **On the screens** the **Batteries** page (after Battery) fills in by itself: nothing to set up.

Good to know:

- **AC charging times** (bridge's page): charge from AC only between set hours, with a low-battery safety net. The
  bridge turns the MultiPlus's charge current down to 0 outside them; untick to go back to normal.
- **JBD and Basen batteries** (Roamer etc.) show on the Cerbo as **Roamer 1** / **JBD 1** / **Basen 1**, mixed with WattCycles
  if you have both, and **Battery bank** for them together.
- **The battery's phone app** (WattCycle, Roamer) can't connect while the bridge is reading it (a battery
  takes one Bluetooth connection at a time). Press **Let the battery app connect (10 min)** on the
  bridge's page first.
- **Bluetooth thermometers** (Inkbird IBS-TH/IBS-TH2, Govee H5072/H5074/H5075/H5100-H5105/H5174/H5177/H5179):
  the bridge passes these on too, up to 6. Tick them on the bridge's page, name them and Save; they
  show on the Cerbo, in VRM and on the screens' Sensors page.
- The bridge only reports. It never tells the chargers how to charge the batteries.
- Its own page is at its address on your network (the router lists it as **victouch-bridge**). It updates over the air like the screens.
- Hold **BOOT** for 5 seconds to wipe its settings.
- The battery bridge is new and still being tested on real batteries. More detail and troubleshooting: [BRIDGE.md](BRIDGE.md).

## Updates

After the first USB install, updates come over Wi-Fi. The screen checks at start-up and
every hour; when a new version is out, a red dot appears on the settings button. It
**never installs by itself**: tap Firmware on the Settings page (or Install on the phone
page) to update. Every update is signed, and the screen refuses anything not signed with
the project's key. If a new version fails to start, the screen rolls back to the old one.

## Building

- PlatformIO with ESP-IDF 5.3 and LVGL 8.4:
  ```bash
  pio run -e waveshare_7b
  ```
  ```bash
  pio run -e waveshare_43
  ```
  ```bash
  pio run -e es3c40p
  ```
  ```bash
  pio run -e knob18
  ```
  ```bash
  pio run -e bridge
  ```
  (the WattCycle battery bridge: an ESP32-S3 N16R8 dev board with no screen that reads WattCycle batteries
  over Bluetooth and adds them to the GX device through dbus-mqtt-devices; GX side: `docs/cerbo/install.sh`)
- **PC preview** (renders every page to `sim/out/*.png` with the real UI code, no hardware):
  ```bash
  sh sim/build.sh && sh sim/render.sh
  ```
  ```bash
  BOARD=40 sh sim/build.sh && sh sim/render40.sh
  ```
  ```bash
  BOARD=knob18 sh sim/build.sh && sh sim/render_round.sh
  ```
- **Releases:** raise `EH_VERSION` in `platformio.ini` and push to `main`. GitHub Actions
  builds all screens, signs them with the `SIGNING_KEY` secret and publishes `docs/`
  (install page, firmware, `ota.json`) to GitHub Pages. To do it by hand:
  ```bash
  sh tools/package.sh
  ```

Project notes for development are in [CLAUDE.md](CLAUDE.md). Technical notes are in
[TECH_NOTES.md](TECH_NOTES.md), and third-party licences in [THIRD_PARTY.md](THIRD_PARTY.md).

VicTouch is not made by or affiliated with Victron Energy. Victron, Cerbo GX and VRM are
their trademarks.
