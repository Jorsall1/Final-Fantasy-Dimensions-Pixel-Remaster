"""shape_sheet.py DIR OUT.png SCENE... -- the shapes' pictures (shapes.sh) side by side, each in its own proportions, height 300."""
import glob, os, sys
from PIL import Image, ImageDraw
d, out, scenes = sys.argv[1], sys.argv[2], sys.argv[3:]
ims = []
for s in scenes:
    for p in sorted(glob.glob(f"{d}/*x*/*/{s}.png"), key=lambda p: -eval(p.split("/")[-3].replace("x", "/"))):
        i = Image.open(p).convert("RGB")
        ims.append((f"{s} {p.split('/')[-3]}", i.resize((round(300 * i.width / i.height), 300), Image.LANCZOS)))
rows, w = [[]], 0
for t, i in ims:
    if w + i.width > 1950: rows.append([]); w = 0
    rows[-1].append((t, i)); w += i.width + 6
S = Image.new("RGB", (1960, 318 * len(rows)), (90, 20, 90)); D = ImageDraw.Draw(S)
for r, row in enumerate(rows):
    x = 0
    for t, i in row: S.paste(i, (x, r * 318 + 16)); D.text((x + 2, r * 318 + 2), t, (255, 255, 255)); x += i.width + 6
S.save(out)
