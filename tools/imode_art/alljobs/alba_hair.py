#!/usr/bin/env python3
"""User (chat 2026-12-20): Alba's hair = her official blonde (Dancer 135_05 / the Bard recolour) in Paladin and Memorist (recolours). Hair = the listed colours in the top 13
rows of each 24-px frame row; each mapped to Alba's blonde ramp (from her official Dancer), dark to light. Run after recolour.py."""
import numpy as np
from PIL import Image, PngImagePlugin
B = 'assets/imode_extract/sprites/characters/Postgame/'; D = __import__('os').environ.get('ALLJOBS_OUT', 'build/scratch/ch2/alljobs/')  # (T150: the approved originals of chat 2026-12-20: build/scratch/alljobs/)
RAMP = {'hi': (250, 217, 131), 'light': (225, 207, 120), 'mid': (195, 175, 80), 'dark': (158, 129, 63), 'deep': (93, 78, 63)}
JOBS = [  # (source, output, label, {source colour: ramp step})
    (D + 'paladin/Paladin_Alba_144_05.png', None, 'Paladin recolour, hair fixed',
     {(247, 210, 122): 'hi', (175, 183, 87): 'mid', (143, 140, 74): 'dark', (85, 102, 95): 'deep'}),
    (D + 'memorist/Memorist_Alba_143_05.png', None, 'Memorist recolour, hair fixed',
     {(224, 200, 107): 'light', (175, 183, 86): 'mid', (143, 140, 73): 'dark', (86, 102, 94): 'deep'}),
]
import os
for src, out, label, m in JOBS:
    a = np.asarray(Image.open(src).convert('RGBA')).copy()
    top = (np.arange(a.shape[0]) % 24 < 13)[:, None]
    for c, step in m.items():
        sel = (a[..., :3] == c).all(2) & (a[..., 3] > 0) & top
        a[sel, :3] = RAMP[step]
    out = out or src; os.makedirs(os.path.dirname(out), exist_ok=True)
    info = PngImagePlugin.PngInfo(); info.add_text('ffd-recreation', f'Alba: {label} (all-jobs cheat art, chat 2026-12-20)')
    Image.fromarray(a).save(out, pnginfo=info); print('fixed', out)
