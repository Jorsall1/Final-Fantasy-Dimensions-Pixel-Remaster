#!/usr/bin/env python3
"""Per-sprite fixes the user asked for in chat (2026-12-20), run after recolour.py and alba_hair.py.
- Sarah's Magus: the crescent moon AND the eyes yellow like every other Magus. The source (Alba's official 146_05) draws the moon's main colour
  as (217,191,14), Diana / the men's officials as (216,208,1): the moon pixels (the source's (217,191,14) in the top 13 rows of each
  24-px frame row) get the shared (216,208,1); its dark shade (174,132,20) is already the official one."""
import numpy as np
from PIL import Image, PngImagePlugin
B = 'assets/imode_extract/sprites/characters/Postgame/'; D = __import__('os').environ.get('ALLJOBS_OUT', 'build/scratch/ch2/alljobs/')  # (T150: the approved originals of chat 2026-12-20: build/scratch/alljobs/)
src = np.asarray(Image.open(B + '146_05.png').convert('RGBA'))
out_path = D + 'magus/Magus_Sarah_146_03.png'
out = np.asarray(Image.open(out_path).convert('RGBA')).copy()
top = (np.arange(src.shape[0]) % 24 < 13)[:, None]
dia = np.asarray(Image.open(B + '146_06.png').convert('RGBA'))
# the moon AND the eyes (user: "Also fix the eyes for Sarah Magus"): every pixel Diana's official Magus draws in the shared yellow
moon = (((src[..., :3] == (217, 191, 14)).all(2) & top) | (dia[..., :3] == (216, 208, 1)).all(2)) & (src[..., 3] > 0)
out[moon, :3] = (216, 208, 1)
info = PngImagePlugin.PngInfo(); info.add_text('ffd-recreation', 'Magus: Sarah = sheet 146 colour 5 recoloured (all-jobs cheat), the moon in the shared Magus yellow')
Image.fromarray(out).save(out_path, pnginfo=info); print('Sarah Magus moon:', int(moon.sum()), 'pixels set to the shared yellow')
