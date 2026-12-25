# Battery bridge: owner's guide

The bridge is a small ESP32-S3 board in the caravan. It reads the WattCycle batteries (and, since 0.7.7,
batteries with a JBD BMS, e.g. Roamer) and the Bluetooth thermometers and sends them to the Cerbo GX. From there they show in Venus OS, in VRM
(with graphs) and on every VicTouch screen.

What the screens show once the batteries come through: see the pictures in the README
([Bluetooth batteries](README.md#bluetooth-batteries-the-battery-bridge)).

Install page: https://mrdinte.github.io/victron_esp_display/ (step 6). The USB installer needs a
computer with Chrome or Edge; it doesn't work on an iPad.

## Where things stand (2026-12-10)

- Bridge firmware **0.6.3** is published (WattCycle batteries, Inkbird and Govee thermometers).
- For now it runs on the **7" screen's board** as a test, until the new dev board arrives.
- The Cerbo side is done: dbus-mqtt-devices was installed over SSH with the one-line command below.
- The 3 Inkbird IBS-TH2 thermometers work (2026-12-15).
- Still to confirm: the WattCycle batteries showing on the Cerbo (0.6.2 fixed "waiting for
  dbus-mqtt-devices to answer").

## Moving the bridge from the 7" to the new dev board

1. **Note the battery addresses**: on the 7" bridge's page, write down the two WattCycle Bluetooth
   addresses, so the new board reads the same batteries.
2. **Unplug the 7"**: a battery takes one Bluetooth connection at a time, so two bridges can't run
   at once. About a minute after it goes off, the Cerbo drops its battery devices by itself.
3. **Install the bridge on the new board**: plug it into the computer, open the install page,
   **6. WattCycle batteries**, **Install the battery bridge**. If it isn't found: hold **BOOT**, tap
   **RST**, let go, try again. If the board has two USB-C ports, try the other one.
4. **Set it up**: on your phone join the Wi-Fi **VicTouch-Bridge**. Enter the caravan Wi-Fi, the
   Cerbo's IP address (and the GX password if you use one), then under **Batteries** tick the two WattCycles (check the addresses) and Save.
5. **On the Cerbo**: the new bridge counts as a new device, so the batteries come back as
   WattCycle 1, 2 and WattCycle bank. If **WattCycle bank** was chosen under
   **Settings → System setup → Battery monitor**, choose it again. The SSH installer doesn't need
   to run again.
6. **Put the 7" back to being a screen**: plug it into the computer and use the 7" install button
   (step 1) on the same page. Every board keeps its settings in the same place and the installer
   doesn't erase them, so it should come back on your Wi-Fi and pointed at the Cerbo. If not, join
   **VicTouch-Setup** and enter them again.

After that, both boards update over the air as usual (Firmware → Check → Install on the bridge's page).

## Finding the bridge's page

There is no `.local` name. Look in the router's list of devices for **victouch-bridge** (or use an
app like Fing) and open its IP address. `http://victouch-bridge` may work on some routers.

## Bluetooth thermometers (3x Inkbird IBS-TH2: electrics, fridge, van/AC)

1. Put a battery in each. No pairing; the Inkbird app keeps working.
2. On the bridge's page, card **Bluetooth thermometers**: they show as "Inkbird IBS-TH2" with the
   temperature within about a minute (reload the page).
3. To tell which is which, warm one in your hand and watch its reading go up.
4. Tick them, name them (Electrics, Fridge, Van), set the fridge one to **Fridge**, Save.
5. They appear on the Cerbo as temperature sensors, in VRM with graphs, and on the screens'
   Sensors page, updated about every 30 seconds. Humidity shows only if your IBS-TH2s have the
   humidity sensor (it is sold with or without).

Also supported: Inkbird IBS-TH, and Govee H5072, H5074, H5075, H5100-H5105, H5174, H5177, H5179.
Up to 6 thermometers.

## Roamer SMART2 / SMART3: Basen (0.7.13)

These Roamers (Bluetooth name "RoamXD-...", service FA00) use the Basen BMS protocol, not JBD's. The bridge reads them
since 0.7.13: on the **Batteries** card tick it and set **Type** to **Basen (Roamer SMART2 / SMART3)**, or leave "Find
out by itself". One set to JBD before: change it. Close the Roamer app first (one connection at a time). Not tried on a
real one yet; the protocol comes from syssi/esphome-basen-bms.

## JBD batteries (Roamer and others, 0.7.7)

Batteries with a JBD (Jiabaida / Xiaoxiang) Bluetooth BMS are read too, mixed with WattCycles if you
like (4 batteries at most). The bridge picks them up by name (SP04S..., DP04S..., JBD..., xiaoxiang...,
Roamer..., RoamXD-...) or by the Bluetooth service FF00 (or FA00, 0.7.10), the same way as WattCycles: set **How many batteries**
to the total. Or choose them yourself (0.7.11): the **Batteries** card lists every Bluetooth device the bridge hears,
strongest first, even ones it doesn't recognise. Tick yours, set **Type** to **JBD** (or WattCycle), Save. A battery
already chosen can have its type changed, or "Stop reading this one". A battery set to JBD that doesn't have JBD's
usual connection points is tried on its first ones anyway. They show on the Cerbo as **Roamer 1** (when the battery's
Bluetooth name says Roamer) or **JBD 1**; the two together as **Battery bank**. JBD batteries have no
health figure and no BMS/board temperature, only their own temperature sensors.

**Can't see them?** (0.7.12) The card says when the bridge last looked round and how many devices it has heard;
recognised batteries are listed first. Close the Roamer app and nRF Connect first: a battery that a phone is connected
to stops showing itself to anything else. Then put the bridge within a few metres and reload the page after a minute.

Not tried on a real Roamer yet. If one doesn't show under "Heard nearby", type its Bluetooth address
(from the Roamer app, or a Bluetooth scanner app) into **Or add one by its Bluetooth address**. If it connects but says
"Not a battery the bridge knows (it has ...)", send Claude that whole line: it lists what the battery offers.

Bluetooth reach is short: at -95 dBm or weaker in a scanner app (one bar) the bridge may not hold a link.
Move the bridge closer to the batteries if they come and go.

## AC charging times (0.7.9)

On the bridge's page, card **AC charging times**: tick **Only charge from AC between**, pick the hours (and the time
zone), and **Charge anyway when the battery is below** a level as a safety net. Save. The **Now** line says what it is
doing ("AC charging stopped until 10:00", "charging allowed until 15:00 (50 A)"...).

- Outside the hours the bridge sets the MultiPlus's charge current to 0. AC still powers the van; solar charges as usual.
- **Back to normal:** untick and Save, and the old charge current goes back straight away. Switching the MultiPlus off
  and on does it too (the change only sits in its working memory). Nothing is changed in VictronConnect.
- If the bridge loses power while charging is stopped, the MultiPlus stays at 0 until the bridge is back or the
  MultiPlus is switched off and on.
- Needs the time from the internet; until it has it, charging carries on as usual.
- Doesn't work with DVCC's **Limit charge current** on (the Cerbo then sets the charge current itself); the page says so.
- Not tried on the real MultiPlus yet.

## Battery phone apps

A battery takes one Bluetooth connection at a time. While the bridge reads it, the WattCycle or
Roamer app can't connect: press **Let the battery app connect (10 min)** on the bridge's page first.

## Cerbo side (once, already done)

Over SSH on the GX (**Settings → General → Access level → Superuser**, set a root password, then
**SSH on LAN**):

```
ssh root@<GX IP address>
wget -qO - https://mrdinte.github.io/victron_esp_display/cerbo/install.sh | sh
```

Run it again after a Venus OS update if the battery cells stop showing.

## If something's wrong

- "waiting for dbus-mqtt-devices to answer": the add-on isn't running; run the SSH command again.
- "can't reach the GX device": check the Cerbo's IP address, and that MQTT access is on.
- A thermometer says "not heard yet": check its battery and move it closer to the bridge.
- Hold the bridge's **BOOT** button for 5 seconds to wipe all its settings (Wi-Fi too).
