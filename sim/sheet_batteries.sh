#!/bin/sh
# README pictures of the Batteries pages (needs the renders from render.sh, render_round.sh and render40.sh):
#   docs/images/batteries-7b.png     7" (and 4.3"): the page, and scrolled down to the second battery
#   docs/images/batteries-small.png  knob: the overview and a battery's own page (tap it); 4": the overview
set -e
cd "$(dirname "$0")"
python3 - <<'PY'
from PIL import Image
bg = (20, 20, 24)
a, b = Image.open('out/p-batteries.png'), Image.open('out/p-batteries-end.png')
sheet = Image.new('RGB', (2 * 512 + 12, 300), bg)
sheet.paste(a.resize((512, 300), Image.LANCZOS), (0, 0))
sheet.paste(b.resize((512, 300), Image.LANCZOS), (524, 0))
sheet.save('../docs/images/batteries-7b.png', optimize=True)
k1, k2, f = Image.open('out/round-batteries.png'), Image.open('out/round-batteries-cells.png'), Image.open('out/40-p-batteries.png')
sheet = Image.new('RGB', (400 + 400 + 480 + 24, 400), bg)
sheet.paste(k1, (0, 0))
sheet.paste(k2, (412, 0))
sheet.paste(f, (824, 40))
sheet.save('../docs/images/batteries-small.png', optimize=True)
print('wrote docs/images/batteries-7b.png and batteries-small.png')
PY
