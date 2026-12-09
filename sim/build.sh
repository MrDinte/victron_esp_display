#!/bin/sh
# Builds a PC program that renders the firmware's screens to PNG (needs gcc, python3 + pillow).
#   sh sim/build.sh && sh sim/render.sh                         7" screen  -> build/render
#   BOARD=knob18 sh sim/build.sh && sh sim/render_round.sh      1.8" round -> build/render_round
#   BOARD=43 sh sim/build.sh && sh sim/render43.sh              4.3"       -> build/render43
#   BOARD=40 sh sim/build.sh && sh sim/render40.sh              4" ES3C40P -> build/render40
set -e
cd "$(dirname "$0")"
LV=../.pio/libdeps/waveshare_7b/lvgl
[ -d "$LV" ] || LV=../.pio/libdeps/knob18/lvgl
BOARD=${BOARD:-7b}
mkdir -p build/app-$BOARD
VER=$(sed -n 's/.*-DEH_VERSION=\\"\([^\\]*\)\\".*/\1/p' ../platformio.ini | head -1)
FLAGS="-O1 -DGC_SIM -DLV_CONF_INCLUDE_SIMPLE -DEH_VERSION=\"$VER\" -I. -I$LV -I$LV/src -I../src"
# LVGL objects are reused between builds; a change to include/lv_conf.h rebuilds them.
CONF=$(md5sum ../include/lv_conf.h | cut -c1-8)
LVO=build/lvgl-$CONF
rm -rf $(ls -d build/lvgl* 2>/dev/null | grep -v "^$LVO\$")
mkdir -p $LVO
for f in $(find $LV/src -name '*.c'); do
  o=$LVO/$(echo "$f" | md5sum | cut -c1-12).o
  [ -f "$o" ] || gcc $FLAGS -c "$f" -o "$o"
done
for f in ../src/fonts/*.c; do gcc $FLAGS -c "$f" -o $LVO/$(basename "$f" .c).o; done
A=build/app-$BOARD
if [ "$BOARD" = knob18 ]; then
  FLAGS="$FLAGS -DGC_KNOB18"
  UI="ui_round"
  OUT=build/render_round
elif [ "$BOARD" = 40 ]; then
  FLAGS="$FLAGS -DGC_40"
  UI="ui_round"
  OUT=build/render40
elif [ "$BOARD" = 43 ]; then
  FLAGS="$FLAGS -DGC_43"
  UI="ui ui_pages ui_wifi"
  OUT=build/render43
else
  UI="ui ui_pages ui_wifi"
  OUT=build/render
fi
rm -f $A/*.o
for u in $UI ui_common victron_store; do g++ -std=c++17 $FLAGS -c ../src/$u.cpp -o $A/$u.o; done
g++ -std=c++17 $FLAGS -c sim_main.cpp -o $A/sim_main.o
g++ $LVO/*.o $A/*.o -o $OUT -lm
echo "built sim/$OUT"
