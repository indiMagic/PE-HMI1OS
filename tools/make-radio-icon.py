#!/usr/bin/env python3
"""The Radio Pod's Home icon (user/pods/radio/icon.png, 96 x 96): a dark tile like the other icons,
an orange globe with waves coming from it. Drawn 8 times larger and scaled down for smooth edges."""
import os

from PIL import Image, ImageDraw

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), '..'))
K, SIZE = 8, 96
S = SIZE * K
ORANGE = (255, 138, 0, 255)

tile = Image.new('RGB', (S, S))
td = ImageDraw.Draw(tile)
for y in range(S):
    v = int(48 - 34 * y / S)
    td.line([(0, y), (S, y)], fill=(v, v, v + 4))
art = Image.new('RGBA', (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(art)
cx, cy, r = S * 0.5, S * 0.58, S * 0.22
w = int(S * 0.035)
d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=ORANGE, width=w)            # the globe
d.ellipse([cx - r * 0.45, cy - r, cx + r * 0.45, cy + r], outline=ORANGE, width=w)
d.line([cx, cy - r, cx, cy + r], fill=ORANGE, width=w)
d.line([cx - r, cy, cx + r, cy], fill=ORANGE, width=w)
for y in (cy - r * 0.55, cy + r * 0.55):
    half = (r * r - (y - cy) ** 2) ** 0.5
    d.line([cx - half, y, cx + half, y], fill=ORANGE, width=w)
for i, rr in enumerate((r * 1.45, r * 1.85)):                                    # waves above it
    d.arc([cx - rr, cy - rr, cx + rr, cy + rr], 220, 320, fill=ORANGE, width=int(S * 0.045))
tile = tile.convert('RGBA')
tile.alpha_composite(art)
tile.convert('RGB').resize((SIZE, SIZE), Image.LANCZOS).save(os.path.join(ROOT, 'user', 'pods', 'radio', 'icon.png'))
print('radio icon written')
