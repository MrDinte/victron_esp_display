# Changelog

Updates come over the air: the red dot on Settings means a new version is ready. Tap to install; it never installs by itself.

## 0.7.13 (2026-12-25)

**Battery bridge: Roamer SMART2 / SMART3 batteries.** These use the Basen BMS protocol (Bluetooth service FA00, names
like "RoamXD-..."), not JBD's. The bridge now reads them: voltage, current, charge, Ah left, design and real capacity,
cycles, 4 temperatures, cell voltages, balancing, protections and warnings. A new battery type **Basen (Roamer SMART2 /
SMART3)** on the bridge's page; "Find out by itself" picks it too. A Roamer already set to JBD: change it to Basen or
"Find out by itself". Protocol from syssi/esphome-basen-bms (Apache-2.0). Not tried on a real Roamer yet.

## 0.7.12 (2026-12-23)

**Battery bridge:** the Batteries card lists the batteries it recognises first (in a caravan park, stronger phones and
TVs pushed weak batteries off the list), shows up to 24 devices, and says when it last looked round and how many
devices it has heard. A battery not heard yet says to close its phone app: a battery talks to one thing at a time.

## 0.7.11 (2026-12-23)

**Battery bridge: choose your batteries and their type.** The Batteries card on the bridge's page now lists every
Bluetooth device it hears (strongest first), not only the ones it recognises. Tick yours and pick the type: Find out by
itself, WattCycle, or JBD (Roamer, Xiaoxiang, Overkill...). Saved batteries can have their type changed or be taken off;
one can also be added by typing its address. A battery set to JBD is tried even when it doesn't look like one.

## 0.7.10 (2026-12-23)

**Battery bridge: more Roamer batteries.** Roamers named "RoamXD-..." that advertise the Bluetooth service FA00 are
now picked up too (seen in the owner's scan). If a battery connects but isn't one the bridge can read, the page
now lists what it offers, so it can be added. Remember to set **How many batteries** to the total (e.g. 4 with two
WattCycles and two Roamers): the bridge stops looking once it has that many.

## 0.7.9 (2026-12-22)

**Battery bridge: AC charging times.** A new card on the bridge's page: "Only charge from AC between" two times
(e.g. 10:00 until 15:00; past midnight works too), and "Charge anyway when the battery is below" a level (30 % unless
changed). Outside those hours the bridge turns the MultiPlus's charge current down to 0. AC still runs the van and
solar isn't touched. Untick and Save to go back to normal at once; switching the MultiPlus off and on also puts it
back, because the change only lives in its working memory (like DVCC's own limit). It won't work while DVCC's
"Limit charge current" is on: the page says so. Off unless you turn it on. The screens don't change.

## 0.7.8 (2026-12-21)

**Battery bridge: battery size from the design capacity.** The Cerbo now gets each battery's design size (314 Ah
for a WattCycle Smart Mini) as its installed capacity, not the figure its BMS has learnt, which can drift far off
(one battery said 73.8 Ah). Ah left = the battery's charge % of that size. The bridge's page shows both. The charge %
still comes from the battery: a battery whose gauge is off needs a full charge to put it right.

## 0.7.7 (2026-12-20)

**Battery bridge: JBD batteries (Roamer and others).** The bridge now reads batteries with a JBD
(Jiabaida / Xiaoxiang) Bluetooth BMS as well as WattCycles, and can mix the two. It finds them by itself
(names starting SP or DP and a number, JBD, xiaoxiang or Roamer, or the JBD Bluetooth service) and
reads voltage, current, charge, capacity, cycles, temperatures, each cell, balancing and the protection
alarms every 5 seconds. On the Cerbo they show as **Roamer 1** (or **JBD 1**). Like a WattCycle, a JBD
battery takes one Bluetooth connection at a time: **Let the battery app connect (10 min)** on the
bridge's page frees it for the phone app. Not tried on a real Roamer battery yet. The screens don't change.

## 0.7.6 (2026-12-18)

**Upside down**, for a knob with its cable coming out the top: the picture and touch turn round. A button on the
knob's and the 4"'s This screen page (Settings, then turn to This screen), and a tick box on the phone page for every screen.

**Knob: no Controls page.** Relays aren't switched from the knob any more; Now has only the Settings button, and the
knob turns from Now straight to Battery. Brightness, theme, colours and Wi-Fi are on Settings and This screen.
The 4" keeps its Controls page.

![The knob's Now page and This screen with Upside down](docs/images/changelog/0.7.6-knob.png)

## 0.7.5 (2026-12-18)

**Knob and 4": bigger buttons for the solar chargers.** The Solar page has a big **Chargers** button (no more tapping
small text). It opens the chargers side by side, like the Batteries page: each one a box with the solar panel symbol
(lit while it makes power), its watts, state (a fault in red) and today's kWh. Tap a charger for its own page;
**Last 14 days** is a button at the bottom, and the chargers under the 14-day chart are big buttons too.

![The knob's Solar page and its chargers, and the 4"](docs/images/changelog/0.7.5-chargers.png)

## 0.7.4 (2026-12-17)

**Knob and 4": Tanks and Temps are one page now.** They were two pages with the same "Temps | Tanks" switch, so the
knob stopped twice on what looked like the same page. Now the Sensors page opens on the temperatures and the switch
flips it to the tanks. The 7" and 4.3" are unchanged.

![The knob and the 4": one Sensors page, Temps and Tanks](docs/images/changelog/0.7.4-sensors.png)

## 0.7.3 (2026-12-16)

**Each solar charger has its own page**, on every screen: panel power, voltage and current (each input on chargers
with several), what goes into the battery, today's yield, best power and highest panel voltage, the battery's lowest
and highest voltage today, time in bulk / absorption / float as a bar, the load output, the total made since new, and
any fault in plain words ("Panel voltage too high"). A battery temperature shows too on the few chargers that send one.
- 7" and 4.3": tap a charger's row on the Solar page.
- Knob and 4": tap the Solar page, then a charger under the 14-day chart.

![A charger's page on the 7"](docs/images/changelog/0.7.3-charger-7.png)

![A charger's page on the knob, 4" and 4.3"](docs/images/changelog/0.7.3-charger-small.png)

## 0.7.2 (2026-12-16)

**A second Home page style, "Boxes"**, like the GX device's Overview, on the 7", 4.3" and 4" (the knob keeps its round gauges): AC input, inverter/charger,
solar, battery, AC loads and DC loads in boxes, with dots moving along the lines the way the power flows.
Switch with the **switch button on the Home page** (top bar on the 7" and 4.3", the middle round button at the top on
the 4"), **Home: Gauges / Boxes** on the Controls page, or "Home page" on the phone page.
The round gauges stay the default.

![The switch button on the Home page, gauges and boxes](docs/images/changelog/0.7.2-switch.png)

## 0.7.1 (2026-12-16)

**Temperatures / Tanks switch** at the top of the Sensors and Tanks pages, on every screen: one tap jumps between them.
The Sensors shortcut stays lit on both.

![Temperatures / Tanks switch](docs/images/changelog/0.7.1-tanks-temps.png)

**Two new colour themes, Red and Neon**, each in dark and light. Tap Colours on the screen (or pick on the phone page).

![Red and Neon themes](docs/images/changelog/0.7.1-themes.png)

## 0.7.0 (2026-12-16)

**Shortcut buttons** on the 7", 4.3" and 4" screens: Home, Battery, Solar, Sensors and Settings, one tap away from any page.
The 7" and 4.3" have them in the bottom bar. The 4" has them down both sides, where the arrows were. The other pages
(Controls, Batteries, AC, Tanks, Today, History) are still there: swipe to them. The knob is unchanged.

![Shortcut buttons on the 7", 4.3" and 4"](docs/images/changelog/0.7.0-shortcuts.png)

**Solar history for each charger**: the last 14 days, a column a day, split by charger (each charger has its own shade,
the same as the square by its name), with the day's total on top.
- 7" and 4.3": under the chargers on the Solar page.
- Knob and 4": tap the Solar page ("Tap for the last 14 days"). Back, Home or a knob turn closes it.

![Solar history per charger on every screen](docs/images/changelog/0.7.0-solar-history.png)

## 0.6.9 (2026-12-15)

- The Sensors page no longer jumps up and down when a Bluetooth thermometer drops out for a moment: it keeps its place
  with its last reading for 3 minutes.
- Settings is only reached from the cog (and Controls' "All settings"); it's out of the swipes and page dots.

## 0.6.8 (2026-12-15)

- 7": the backlight is checked again after waking and every few seconds, so the screen shouldn't stay dark after sleep.
- "Full in ..." on the 7" Now page no longer runs across the rings.

## 0.6.7 (2026-12-15)

- Time to full: while charging, the Now and Battery pages show about how long until the battery is full.

## 0.6.6 (2026-12-14)

- 7": the panel timing from Waveshare's own demo (steadier picture).
- Every screen shows black while asleep, so the picture can't burn in overnight.

## 0.6.5 (2026-12-13)

- 7": a brightness saved very low (while the buttons worked backwards) is reset to 100 % once.
- 7": Brightness - / + also on the Settings & info page.

## 0.6.4

- Much less MQTT traffic while the screen sleeps (a snapshot every 4 minutes): saves the knob's battery and mobile data through VRM.

## 0.6.3

- Battery bridge: Bluetooth thermometers (Inkbird IBS-TH2 and others, Govee) sent to the GX device.

## 0.6.0 - 0.6.2

- The battery bridge: an ESP32-S3 board that reads WattCycle batteries over Bluetooth and sends them to the GX device.
- A Batteries page on every screen: each battery's charge, cells, balancing, temperatures, cycles and BMS status.
- Knob and 4": a Home button on every page; tap a battery for its own page.

## 0.5.0 - 0.5.4

- The 4" LCDwiki ES3C40P screen; the 4.3" Waveshare is back as well (four screens).
- Fixes for VRM not connecting on the larger screens (memory).

## 0.4.0 - 0.4.2

- The knob's Controls, Sensors, round gauges and on-screen Wi-Fi picker on the 7" and 4.3"; first 4.3" release.
- Venus OS-style Now page on the 7"; failed updates explained on screen; a watchdog restarts a frozen screen.

## 0.3.0 - 0.3.2

- Knob: Venus OS-style gauges, Controls page with relays and switches, Sensors page.
- Screen sleep after 10 minutes; hourly update checks with a red dot.

## 0.2.0 - 0.2.2

- Connect through VRM from anywhere (a different network from the GX device).
- Change Wi-Fi on the knob itself, no phone needed.

## 0.1.0 (2026-12-08)

- First release for the 7" and the round knob.
