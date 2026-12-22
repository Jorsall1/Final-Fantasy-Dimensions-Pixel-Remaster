#!/usr/bin/env python3
"""sheet.py <label> <men sheet> <women sheet> <light|dark> : the 8 characters in one picture (officials first, then the recolours)"""
import sys, os
from PIL import Image, ImageDraw
B = 'assets/imode_extract/sprites/characters/Postgame/'; D = __import__('os').environ.get('ALLJOBS_OUT', 'build/scratch/ch2/alljobs/')  # (T150: the approved originals of chat 2026-12-20: build/scratch/alljobs/)
label, men, women, side = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
N = {0: 'Sol', 1: 'Aigis', 2: 'Dusk', 3: 'Sarah', 4: 'Nacht', 5: 'Alba', 6: 'Diana', 7: 'Glaive'}; W3 = {3, 5, 6}
off, new = ([0, 1, 2, 3], [4, 5, 6, 7]) if side == 'light' else ([4, 5, 6, 7], [0, 1, 2, 3])
rows = [(N[p], f'{B}{(women if p in W3 else men):03d}_{p:02d}.png', 'OFFICIAL') for p in off] + \
       [(N[p], f'{D}{label.lower()}/{label}_{N[p]}_{(women if p in W3 else men):03d}_{p:02d}.png', 'NEW recolour') for p in new]
z = 4; W, H = Image.open(rows[0][1]).size
TOP = 44
S = Image.new('RGB', (W * z + 170, (H * z + 8) * 8 + 10 + TOP), (30, 30, 40)); dr = ImageDraw.Draw(S)
dr.text((10, 10), label.replace('_', ' ').upper() + ('  (a Light-side job)' if side == 'light' else '  (a Darkness-side job)'), fill=(255, 255, 255))
dr.text((10, 26), 'top four: official i-mode    bottom four: new recolours', fill=(180, 180, 180))
for i, (nm, f, tag) in enumerate(rows):
    im = Image.open(f).convert('RGBA'); bg = Image.new('RGBA', im.size, (70, 110, 70, 255)); bg.alpha_composite(im)
    y = TOP + 5 + i * (H * z + 8); S.paste(bg.resize((im.size[0] * z, im.size[1] * z), Image.NEAREST).convert('RGB'), (165, y))
    dr.text((6, y + 80), nm, fill=(255, 255, 0)); dr.text((6, y + 100), tag, fill=(120, 255, 120) if tag == 'OFFICIAL' else (255, 200, 90))
S.save(f'{D}{label.lower()}_all8.png'); print(f'{D}{label.lower()}_all8.png')
