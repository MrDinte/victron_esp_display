#!/bin/sh
# Renders the 4" ES3C40P screen (480x320: the round pages scaled by 8/9, arrows at the sides)
# to sim/out/40-*.png.
#   BOARD=40 sh sim/build.sh && sh sim/render40.sh
set -e
cd "$(dirname "$0")"
mkdir -p out
rm -f out/40-*.raw
for scene in day shore night setup; do ./build/render40 $scene now out/40-$scene.raw; done
for pg in controls battery batteries solar ac tanks sensors today settings screen connection; do ./build/render40 day $pg out/40-p-$pg.raw; done
SIM_AP=1 ./build/render40 setup now out/40-setup-ap.raw
SIM_LIGHT=1 ./build/render40 day now out/40-light.raw
SIM_SCROLL=262 ./build/render40 day batteries out/40-batteries-card.raw
SIM_NOPACKS=1 ./build/render40 day batteries out/40-batteries-none.raw
SIM_WIFIPICK=2 SIM_TYPED=sunny-day-42 ./build/render40 day settings out/40-wifi-pass.raw
python3 - <<'PY'
import glob
from PIL import Image
for f in glob.glob('out/40-*.raw'):
    d = open(f, 'rb').read()
    im = Image.new('RGB', (480, 320))
    px = im.load()
    for i in range(480 * 320):
        v = d[2 * i] | d[2 * i + 1] << 8
        px[i % 480, i // 480] = (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)
    im.save(f[:-4] + '.png')
print('rendered 4" screens')
PY
# README picture: Now, Controls, Sensors, Today
python3 - <<'PY'
from PIL import Image
names = ['40-day', '40-p-controls', '40-p-sensors', '40-p-today']
sheet = Image.new('RGB', (960 + 16, 640 + 16), (40, 40, 40))
for i, n in enumerate(names):
    sheet.paste(Image.open('out/' + n + '.png'), ((i % 2) * 496, (i // 2) * 336))
sheet.save('../docs/images/screen-40.png', optimize=True)
print('wrote docs/images/screen-40.png')
PY
