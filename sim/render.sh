#!/bin/sh
# Renders each screen to sim/out/*.png
set -e
cd "$(dirname "$0")"
mkdir -p out
for scene in day shore night bare error setup; do ./build/render $scene now out/$scene.raw; done
for pg in controls battery batteries solar ac tanks sensors today history history7 history30 info; do ./build/render day $pg out/p-$pg.raw; done
for sc in night shore; do ./build/render $sc batteries out/$sc-batteries.raw; done
SIM_SCROLL=9999 ./build/render day batteries out/p-batteries-end.raw
SIM_NOPACKS=1 ./build/render day batteries out/p-batteries-none.raw
for pg in battery ac tanks; do ./build/render night $pg out/night-$pg.raw; ./build/render shore $pg out/shore-$pg.raw; done
./build/render bare battery out/bare-battery.raw
./build/render bare solar out/bare-solar.raw
./build/render error info out/error-info.raw
SIM_AP=1 ./build/render setup now out/setup-ap.raw
SIM_WIFIPICK=1 ./build/render day now out/wifi-list.raw
SIM_WIFIPICK=2 SIM_TYPED=hello123 ./build/render day now out/wifi-pass.raw
SIM_LIGHT=1 ./build/render day now out/light.raw
for p in 1 2 3; do SIM_PALETTE=$p ./build/render day now out/palette$p.raw; SIM_PALETTE=$p SIM_LIGHT=1 ./build/render day now out/palette$p-light.raw; done
python3 - <<'PY'
import glob, struct
from PIL import Image
for f in [g for g in glob.glob('out/*.raw') if not g.startswith(('out/round-', 'out/43-', 'out/40-'))]:
    d = open(f, 'rb').read()
    im = Image.new('RGB', (1024, 600))
    px = im.load()
    for i in range(1024 * 600):
        v = d[2 * i] | d[2 * i + 1] << 8
        px[i % 1024, i // 1024] = (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)
    im.save(f[:-4] + '.png')
print('rendered 7" screens')
PY
# README picture: Now, Controls, Sensors, Battery, History, Wi-Fi picker (half size)
python3 - <<'PY'
from PIL import Image
names = ['day', 'p-controls', 'p-sensors', 'p-battery', 'p-history', 'wifi-list']
sheet = Image.new('RGB', (2 * 512 + 12, 3 * 300 + 24), (40, 40, 40))
for i, n in enumerate(names):
    im = Image.open('out/' + n + '.png').resize((512, 300), Image.LANCZOS)
    sheet.paste(im, ((i % 2) * 524, (i // 2) * 312))
sheet.save('../docs/images/screen-7b.png')
print('wrote docs/images/screen-7b.png')
PY
