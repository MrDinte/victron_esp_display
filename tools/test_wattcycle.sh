#!/bin/sh
# Checks the WattCycle frame and Govee advert decoding on the PC (no hardware): sh tools/test_wattcycle.sh
set -e
cd "$(dirname "$0")/.."
mkdir -p sim/build
g++ -std=c++17 -Wall -Wextra -o sim/build/test_wattcycle tools/test_wattcycle.cpp src/wattcycle_proto.cpp
sim/build/test_wattcycle
g++ -std=c++17 -Wall -Wextra -o sim/build/test_thermo tools/test_thermo.cpp src/thermo_proto.cpp
sim/build/test_thermo
