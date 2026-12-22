"""The spell effects' recoloured i-mode sheets (user 2026-12-15: "use the recolored one", "don't create new drawings"): i-mode's own effect sheets, whole,
only the colours taken from Android's effect. Nothing drawn, cut, moved or resized. Output build/scratch/ch2/round7/effects_recoloured/
efcimg2_N_P__SOURCE.png (label ffd-recreation); the frames are assigned in the game's table when they are wired (Phase 2)."""
import sys,glob,os,re,numpy as np
sys.path.insert(0,'tools/imode_art')
import reuse as R
from PIL import Image
from PIL.PngImagePlugin import PngInfo
O='build/scratch/ch2/round7/effects_recoloured/'; os.makedirs(O,exist_ok=True); n=0; T={m[0]:m[1] for m in R.M}
for k in R.BEST+R.PARTS:
    for p in sorted(glob.glob(f'{R.D}efcimg2_{k}_*.png')):
        a=Image.open(p).convert('RGBA'); b=os.path.basename(p)[:-8]
        for s in T[k]:
            i=R.src(s); r=i if k in R.KEEP else R.recolour(i,a); assert r.size==i.size and (np.array(r)[...,3]==np.array(i)[...,3]).all()          # the same drawing, pixel for pixel
            t=PngInfo(); t.add_text('ffd-recreation',f'i-mode effect {s} in the colours of Android {b}.dat'); r.save(f'{O}{b}__{s[:-3]}.png',pnginfo=t); n+=1
print(len(R.BEST+R.PARTS),'effects',n,'sheets')
