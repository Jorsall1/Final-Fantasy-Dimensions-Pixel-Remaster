#!/usr/bin/env python3
"""capture_sheet.py -- the thumbnails of capture_probe.exe as one picture. usage: capture_sheet.py <file.thumbs> <out.png> [every]"""
import struct
import sys

from PIL import Image, ImageDraw

data = open(sys.argv[1], "rb").read()
step = int(sys.argv[3]) if len(sys.argv) > 3 else 1
pics, at = [], 0
while at + 12 <= len(data):
    ms, w, h = struct.unpack_from("<3I", data, at)
    pics.append((ms, Image.frombytes("RGB", (w, h), data[at + 12:at + 12 + w * h * 4], "raw", "BGRX")))
    at += 12 + w * h * 4
pics = pics[::step]
sheet = Image.new("RGB", (6 * 324, (len(pics) + 5) // 6 * 196), (60, 60, 60))
for i, (ms, p) in enumerate(pics):
    x, y = i % 6 * 324, i // 6 * 196
    sheet.paste(p, (x, y + 14))
    ImageDraw.Draw(sheet).text((x + 2, y + 1), "%d ms" % ms, (255, 255, 0))
sheet.save(sys.argv[2])
print("%d pictures" % len(pics))
