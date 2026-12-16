// The 7" and 4.3" screens' Controls, Sensors and Batteries pages (ui_pages.cpp) and their on-screen
// Wi-Fi picker (ui_wifi.cpp). The round screen has its own versions in ui_round.cpp.
#pragma once

#include <lvgl.h>

#include "model.h"
#include "net.h"

namespace ui {

// Controls: GX relays and switch outputs, then this screen's settings
void buildControls(lv_obj_t* page);
void updateControls(const Live& l, const Settings& s);
// Sensors: a round gauge per temperature sensor (Bluetooth ones like Ruuvi too)
void buildSensors(lv_obj_t* page);
/** Tanks or Sensors: the switch at the top of both pages. */
void showTanks(bool tanks);
void updateSensors(const Live& l, const Settings& s);
// Batteries: each battery with its own BMS (WattCycle): how full, how evenly the parallel
// packs share the work, cell voltages and the BMS readings. Scrolls down, a section per pack.
void buildBatteries(lv_obj_t* page);
void updateBatteries(const Live& l, const Settings& s);

/** Close a solar charger's own page (it covers the Solar page while open). */
void chargerClose();
#ifdef GC_SIM
void simCharger(int n);
#endif

// Change Wi-Fi on the screen: a list of networks, a keyboard for the password, then joining.
// It covers the whole screen; build it last so it sits on top.
void wifiBuild(lv_obj_t* scr);
void wifiOpen();
void wifiUpdate();

}  // namespace ui
