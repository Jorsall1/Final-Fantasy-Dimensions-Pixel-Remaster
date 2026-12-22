#!/usr/bin/env python3
"""(Milestone 142, PHASE2.md T25) every i-mode tileset tile of plain water with a dark band that starts or ends inside the tile (a shadow band end piece):
band on the left / right, its width at the band side, its share of dark pixels. Usage (repository root): band_ends.py"""
import glob, numpy as np
from PIL import Image
hits=[]
for p in sorted(glob.glob('assets/imode_extract/tilesets/mobile/*/entry*_pal*.png')):
    im=np.asarray(Image.open(p).convert('RGBA')).astype(float); H,W=im.shape[:2]
    for ty in range(H//16):
        for tx in range(W//16):
            t=im[ty*16:ty*16+16,tx*16:tx*16+16]
            if t[...,3].min()<128: continue
            r,g,b=t[...,0],t[...,1],t[...,2]
            if not ((b>r+20)&(g>r)).all(): continue
            l=t[...,:3]@[0.3,0.59,0.11]; md=np.median(l); d=l<md-25
            if d.mean()<0.03 or d.mean()>0.5: continue
            top,bot=d[0],d[-1]
            for name,a,z in (('topend',top,bot),('botend',bot,top)):
                # a: the end side has no dark; z: the band side dark run from col 0 (left) or to col 15 (right)
                if a.any(): continue
                for side,row in (('L',z),('R',z[::-1])):
                    n=np.argmin(row) if not row.all() else 16
                    if 2<=n<=8 and not row[n:].any(): hits.append((p.split('mobile/')[1],ty*(W//16)+tx,name,side,n,round(d.mean(),2)))
for h in hits: print(*h)
print(len(hits))
