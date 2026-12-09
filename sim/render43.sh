#!/bin/sh
# Renders the 4.3" screen (800x480: the 7" pages scaled by 25/32) to sim/out/43-*.png.
#   BOARD=43 sh sim/build.sh && sh sim/render43.sh
set -e
cd "$(dirname "$0")"
mkdir -p out
for scene in day shore night setup; do ./build/render43 $scene now out/43-$scene.raw; done
for pg in controls battery batteries solar ac tanks sensors today history history7 info; do ./build/render43 day $pg out/43-p-$pg.raw; done
SIM_SCROLL=9999 ./build/render43 day batteries out/43-p-batteries-end.raw
SIM_AP=1 ./build/render43 setup now out/43-setup-ap.raw
SIM_LIGHT=1 ./build/render43 day now out/43-light.raw
python3 - <<'PY'
import glob
from PIL import Image
for f in glob.glob('out/43-*.raw'):
    d = open(f, 'rb').read()
    im = Image.new('RGB', (800, 480))
    px = im.load()
    for i in range(800 * 480):
        v = d[2 * i] | d[2 * i + 1] << 8
        px[i % 800, i // 800] = (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)
    im.save(f[:-4] + '.png')
print('rendered 4.3" screens')
PY
# README picture: Now, Controls, Sensors, History
python3 - <<'PY'
from PIL import Image
names = ['43-day', '43-p-controls', '43-p-sensors', '43-p-history']
sheet = Image.new('RGB', (1600 + 16, 960 + 16), (40, 40, 40))
for i, n in enumerate(names):
    sheet.paste(Image.open('out/' + n + '.png'), ((i % 2) * 816, (i // 2) * 496))
sheet.save('../docs/images/screen-43.png', optimize=True)
print('wrote docs/images/screen-43.png')
PY
