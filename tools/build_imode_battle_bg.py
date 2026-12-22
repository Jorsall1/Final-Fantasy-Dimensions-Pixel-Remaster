#!/usr/bin/env python3
"""build_imode_battle_bg.py -- i-mode battle backdrops for the Android btlbg<N>_<P>.dat.

The i-mode battle background art is not a picture: scratchpad zip 2 holds,
per background id N, a 240-wide sheet of unique pieces ("ic" image, plus
96-byte palette swaps for the other palettes P), and zip 3 holds, per id, the
layout that assembles the 240 x 192 backdrop from those pieces. Android
btlbgN_P is a repaint of i-mode background N in palette P (grass 0, caves 2,
water 3, castle 4, airship 5 / 15, forest 8, deserts 11 / 12, arena 18, ...);
ids i-mode lacks (snow 1, 17, the vortex 19, palette 8_3) stay Android.

Layout record (zip 3 entry N, big-endian):
  +0  10 bytes header (u16 6, u16 10, u16 offset of the placement block,
      u8 1, u8 1, u8 0, u8 N)
  +10 u8 n, then n source rects (u8 x, y, w, h) in sheet pixels
  then 9 bytes (01 00 03 01 00 00 00 05 01), u8 count, then count placements:
      u8 flags, u8 rect, u8 x / 8, u8 y / 8 [, u8 transform if flags & 0x20:
      bit 0 mirror x, bit 1 mirror y]
  (The other flag bits only split the screen into quarters; drawing ignores
  them.)

Output: assets/imode_battle/btlbg<N>_<P>.png (240 x H, opaque rows only),
from the first build (Chapter 1, 3, 4, 5, Gladiator's Hall) that has both the
layout and the sheet, plus assets/imode_battle/bg_report.txt.

usage: tools/build_imode_battle_bg.py [--root DIR]   (needs Pillow)
"""
import argparse
import os
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_imode as E  # noqa: E402  (scratchpad / pack / ic decoders)

BUILDS = ['Chapter_1_(Ver_1.0.0)', 'Chapter_3_(Ver_1.3.0)', 'Chapter_4_(Ver_1.3.0)', 'Chapter_5_(Ver_1.3.0)',
          "Gladiator's_Hall_(Ver_1.7.0)"]
SHEET_ZIP, LAYOUT_ZIP = 2, 3
WIDTH, HEIGHT = 240, 192


def parse_layout(e):
    """-> (rects, placements) or None if `e` is not a well-formed layout."""
    if len(e) < 11 or e[:4] != b'\x00\x06\x00\x0a':
        return None
    n = e[10]
    o = 11 + 4 * n
    rects = [tuple(e[11 + 4 * i:15 + 4 * i]) for i in range(n)]
    if o + 10 > len(e):
        return None
    o += 9
    count = e[o]
    o += 1
    pl = []
    for _ in range(count):
        if o + 4 > len(e):
            return None
        f, r, x, y = e[o:o + 4]
        o += 4
        t = 0
        if f & 0x20:
            t = e[o]
            o += 1
        if r >= n:
            return None
        pl.append((r, x * 8, y * 8, t))
    return (rects, pl) if o == len(e) else None


def sheet_image(sub):
    """Sheet sub-pack [ic, palette swap, ...] -> {palette: RGBA image}."""
    w, h, _bpp, pal, idx = E.decode_ic(sub[0])
    out = {}
    for p, swap in enumerate(sub):
        if p and len(swap) < 3:
            continue
        cur = list(pal)
        if p:
            # Swaps are (R, G, B) triples replacing the leading entries.
            for i in range(min(len(swap) // 3, len(cur))):
                cur[i] = tuple(swap[3 * i:3 * i + 3])
        img = Image.new('RGBA', (w, h))
        img.putdata([(0, 0, 0, 0) if v == 0 else (*cur[v], 255) for v in idx])
        out[p] = img
    return out


def compose(sheet, rects, pl):
    out = Image.new('RGBA', (WIDTH, HEIGHT), (0, 0, 0, 0))
    for r, x, y, t in pl:
        rx, ry, rw, rh = rects[r]
        piece = sheet.crop((rx, ry, rx + rw, ry + rh))
        if t & 1:
            piece = piece.transpose(Image.FLIP_LEFT_RIGHT)
        if t & 2:
            piece = piece.transpose(Image.FLIP_TOP_BOTTOM)
        out.alpha_composite(piece, (x, y))
    # Keep the fully opaque rows from the top (the last 16 px piece row is
    # often half empty in the sheet).
    a = out.getchannel('A').load()
    h = 0
    while h < HEIGHT and all(a[x, h] == 255 for x in range(WIDTH)):
        h += 1
    return out.crop((0, 0, WIDTH, h)).convert('RGB') if h else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    args = ap.parse_args()
    root = os.path.abspath(args.root)
    out_dir = os.path.join(root, 'assets/imode_battle')
    os.makedirs(out_dir, exist_ok=True)
    done, report = {}, []
    for build in BUILDS:
        path = os.path.join(root, 'orig/imode', build, 'sp/Final_Fantasy_Legends.sp')
        if not os.path.exists(path):
            report.append(f'{build}: no scratchpad')
            continue
        with open(path, 'rb') as f:
            blobs = [d for _, d in E.sp_zip_blobs(f.read()[E.SP_HEADER:])]
        if len(blobs) <= LAYOUT_ZIP:
            report.append(f'{build}: no battle background packs')
            continue
        sheets = E.pack_entries(blobs[SHEET_ZIP]) or []
        layouts = E.pack_entries(blobs[LAYOUT_ZIP]) or []
        for n, (s, lay) in enumerate(zip(sheets, layouts)):
            sub = E.pack_entries(s) if s else None
            parsed = parse_layout(lay) if lay else None
            if not sub or sub[0][:2] != b'ic' or not parsed:
                if lay and not parsed:
                    report.append(f'{build} bg {n}: layout does not parse')
                continue
            for p, img in sheet_image(sub).items():
                if (n, p) in done:
                    continue
                bd = compose(img, *parsed)
                if bd is None:
                    report.append(f'{build} bg {n}_{p}: no opaque rows')
                    continue
                name = f'btlbg{n}_{p}.png'
                bd.save(os.path.join(out_dir, name))
                done[(n, p)] = build
                report.append(f'{name}: {build}, {bd.width}x{bd.height}, {len(parsed[1])} pieces')
    with open(os.path.join(out_dir, 'bg_report.txt'), 'w') as f:
        f.write(f'build_imode_battle_bg: {len(done)} backdrops\n' + '\n'.join(report) + '\n')
    print(f'build_imode_battle_bg: {len(done)} backdrops -> {out_dir}')
    return 0 if done else 1


if __name__ == '__main__':
    sys.exit(main())
