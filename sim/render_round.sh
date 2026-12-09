#!/bin/sh
# Renders the round 1.8" knob screen's pages to sim/out/round-*.png, masked to the round panel.
#   BOARD=knob18 sh sim/build.sh && sh sim/render_round.sh
set -e
cd "$(dirname "$0")"
mkdir -p out
for pg in now controls battery batteries solar ac tanks sensors today settings screen connection; do ./build/render_round day $pg out/round-$pg.raw; done
for pg in now battery batteries ac; do ./build/render_round night $pg out/round-night-$pg.raw; ./build/render_round shore $pg out/round-shore-$pg.raw; done
./build/render_round error connection out/round-error-connection.raw
SIM_LIGHT=1 ./build/render_round day now out/round-light.raw
SIM_PALETTE=1 ./build/render_round day now out/round-sunset.raw
SIM_AP=1 ./build/render_round setup now out/round-setup.raw
SIM_HOTSPOT=1 ./build/render_round day settings out/round-hotspot.raw
for n in 1 2 4; do SIM_TEMPS=$n ./build/render_round day sensors out/round-sensors-$n.raw; done
SIM_NOSWITCH=1 ./build/render_round day controls out/round-controls-none.raw
# Batteries: each pack's own page (tap a battery), light, none, 1 and 4 packs, a BMS alarm
SIM_PACK=1 ./build/render_round day batteries out/round-batteries-card.raw
SIM_PACK=2 ./build/render_round day batteries out/round-batteries-cells.raw
SIM_PACK=4 SIM_PACKS=4 SIM_PACKALARM=2 ./build/render_round night batteries out/round-batteries-alarm.raw
SIM_LIGHT=1 ./build/render_round day batteries out/round-batteries-light.raw
SIM_NOPACKS=1 ./build/render_round day batteries out/round-batteries-none.raw
SIM_PACKS=1 ./build/render_round day batteries out/round-batteries-1.raw
SIM_PACKS=4 SIM_PACKALARM=2 ./build/render_round night batteries out/round-batteries-4.raw
# Change Wi-Fi on the screen: list, password keyboard (letters, 123), joining, wrong password
SIM_WIFIPICK=1 ./build/render_round day settings out/round-wifi-list.raw
SIM_WIFIPICK=2 SIM_TYPED=sunny-day-42 ./build/render_round day settings out/round-wifi-pass.raw
SIM_WIFIPICK=2 SIM_KEYPAGE=2 ./build/render_round day settings out/round-wifi-num.raw
SIM_WIFIPICK=4 SIM_JOIN=1 ./build/render_round day settings out/round-wifi-join.raw
SIM_WIFIPICK=4 SIM_JOIN=3 ./build/render_round day settings out/round-wifi-fail.raw
python3 - <<'PY'
import glob
from PIL import Image, ImageDraw
for f in glob.glob('out/round-*.raw'):
    d = open(f, 'rb').read()
    im = Image.new('RGB', (360, 360))
    px = im.load()
    for i in range(360 * 360):
        v = d[2 * i] | d[2 * i + 1] << 8
        px[i % 360, i // 360] = (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)
    # the panel is round: show it in a dark bezel
    out = Image.new('RGB', (400, 400), (20, 20, 24))
    mask = Image.new('L', (360, 360), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, 359, 359), fill=255)
    out.paste(im, (20, 20), mask)
    out.save(f[:-4] + '.png')
print('rendered', len(glob.glob('out/round-*.png')), 'round screens')
PY
# README picture: the twelve pages, three rows of four
python3 - <<'PY'
import os
from PIL import Image
os.makedirs('../docs/images', exist_ok=True)
names = ['now', 'controls', 'battery', 'batteries', 'solar', 'ac', 'tanks', 'sensors', 'today', 'settings', 'screen', 'connection']
sheet = Image.new('RGB', (1600, 1200), (20, 20, 24))
for i, n in enumerate(names):
    sheet.paste(Image.open('out/round-%s.png' % n), (400 * (i % 4), 400 * (i // 4)))
sheet.save('../docs/images/screen-knob18.png', optimize=True)
print('wrote docs/images/screen-knob18.png')
PY
