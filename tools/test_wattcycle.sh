#!/bin/sh
# Checks the WattCycle and JBD frame and thermometer advert decoding on the PC (no hardware): sh tools/test_wattcycle.sh
set -e
cd "$(dirname "$0")/.."
mkdir -p sim/build
g++ -std=c++17 -Wall -Wextra -o sim/build/test_wattcycle tools/test_wattcycle.cpp src/wattcycle_proto.cpp
sim/build/test_wattcycle
g++ -std=c++17 -Wall -Wextra -o sim/build/test_thermo tools/test_thermo.cpp src/thermo_proto.cpp
sim/build/test_thermo
g++ -std=c++17 -Wall -Wextra -o sim/build/test_jbd tools/test_jbd.cpp src/jbd_proto.cpp
sim/build/test_jbd
g++ -std=c++17 -Wall -Wextra -o sim/build/test_basen tools/test_basen.cpp src/basen_proto.cpp
sim/build/test_basen
g++ -std=c++17 -Wall -Wextra -o sim/build/test_charge tools/test_charge.cpp
sim/build/test_charge
