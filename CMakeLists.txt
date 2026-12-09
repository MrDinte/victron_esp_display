cmake_minimum_required(VERSION 3.16.0)
# Stamp the firmware with the VicTouch version from platformio.ini (EH_VERSION),
# so the update code can tell which version a firmware slot holds.
file(READ ${CMAKE_CURRENT_LIST_DIR}/platformio.ini PIO_INI)
string(REGEX MATCH "EH_VERSION=\\\\\"([0-9.]+)" _ver "${PIO_INI}")
set(PROJECT_VER "${CMAKE_MATCH_1}")
# Which screen this build is for (platformio.ini passes -DGC_BOARD=knob18 for the round one,
# -DGC_BOARD=43 for the 4.3", -DGC_BOARD=40 for the 4" ES3C40P).
# The project name is stamped into the firmware too, and a screen refuses an update
# whose project name differs from its own, so a 7" never installs the round screen's
# firmware or the other way round.
if(NOT DEFINED GC_BOARD)
  set(GC_BOARD "7b" CACHE STRING "screen: 7b, 43, 40, knob18, or bridge (battery bridge, no screen)")
endif()
if(GC_BOARD STREQUAL "bridge")
  # the WattCycle battery bridge: an ESP32-S3 dev board (N16R8) with no screen
  set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.bridge")
  set(GC_PROJECT victouch-bridge)
elseif(GC_BOARD STREQUAL "knob18")
  set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.knob18")
  set(GC_PROJECT victouch-knob18)
elseif(GC_BOARD STREQUAL "43")
  set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")  # same chip, flash and PSRAM as the 7"
  set(GC_PROJECT victouch-43)
elseif(GC_BOARD STREQUAL "40")
  set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")  # ESP32-S3R8, 16 MB flash, like the 7"
  set(GC_PROJECT victouch-40)
else()
  set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
  set(GC_PROJECT victouch)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(${GC_PROJECT})
