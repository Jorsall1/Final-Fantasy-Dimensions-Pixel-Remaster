"""check_shape.py <wide.ppm> <plain.ppm> -- Screen Shape 16:9 (user 2026-12-22): the middle of <wide> is <plain> (a 16:9 screen's picture) pixel for
pixel (at most 20 pixels more than 8 of 255 off: the 3D views' edges), everything around it black. Exit 1 else."""
import sys
from PIL import Image, ImageChops

a, b = (Image.open(p).convert("RGB") for p in sys.argv[1:3])
x, y = (a.width - b.width) // 2, (a.height - b.height) // 2
box = (x, y, x + b.width, y + b.height)
off = sum(ImageChops.difference(a.crop(box), b).convert("L").histogram()[9:])
seen = b.getbbox() is not None
a.paste((0, 0, 0), box)
black = a.getbbox() is None
bad = off > 20 or not black or not seen or (x == 0 and y == 0)
print("shape: %dx%d in %dx%d: %d pixels off, bars %s: %s" % (b.width, b.height, a.width, a.height, off, "black" if black else "NOT black", "FAIL" if bad else "ok"))
sys.exit(1 if bad else 0)
