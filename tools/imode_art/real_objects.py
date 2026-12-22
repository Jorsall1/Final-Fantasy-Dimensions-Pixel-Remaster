"""Field objects rebuilt from real i-mode pixels (user 2026-12-15: "find the same or recolor"), over glow.py's versions: run it after glow.py.
172 brazier and 234's lamp: the same drawings on i-mode's tile sheet z13_2_0 (Gladiator's Hall). 198 orbs, 225 balls: the bubble of battle effect
g2_021, recoloured. Glow, pillar and black ball stay glow.py's. 10-pixel orbs: the 12-pixel bubble without two middle rows and columns.
Output build/scratch/ch2/round6/characters, label ffd-recreation."""
import sys,glob,numpy as np
sys.path.insert(0,'tools/imode_art')
import glow as G,reuse as R
from PIL import Image
from PIL.PngImagePlugin import PngInfo
OUT=G.OUT; A=lambda n:Image.open(f'{G.D}fldchr{n}.dat.png').convert('RGBA')
T=np.array(Image.open(glob.glob('assets/imode/glad*/sp/tilesets/z13_2_0.png')[0]).convert('RGBA')); T[(T[...,0]>240)&(T[...,1]<20)&(T[...,2]>240)]=0
def trim(a): y,x=np.nonzero(a[...,3]); return a[y.min():y.max()+1,x.min():x.max()+1]
def put(o,p,x,y): m=p[...,3]>0; o[y:y+p.shape[0],x:x+p.shape[1]][m]=p[m]
def save(n,o,t):
    k,p=map(int,n.split('_')); i=PngInfo(); i.add_text('ffd-recreation',t); Image.fromarray(o).save(f'{OUT}{k:03d}_{p:02d}.png',pnginfo=i); print(n,o.shape[:2])
def brazier():
    o=G.make('172_0')
    for f in range(3):
        c=o[:,f*32:f*32+32]; ys,xs=np.nonzero(c[...,3]==255); body=ys>=14; x0,x1,y1=xs[body].min(),xs[body].max(),ys.max()
        ring=c[c[...,3]==176]; col=np.median(ring,0).astype(np.uint8); c[c[...,3]==255]=col                         # the glow goes on behind the bowl
        p=trim(T[112:128,192+f*16:208+f*16]); put(c,p,int(round((x0+x1+1-p.shape[1])/2)),y1+1-p.shape[0])
    save('172_0',o,"i-mode's own brazier (tile sheet z13_2_0, 3 frames) on a glow made after Android fldchr172_0.dat")
def bubble(n):
    b=np.array(R.src('g2_021_00')); b=trim(b)[:12,:12]
    if n==10:                                              # the middle out, then the four flat sides back to 4 pixels
        b=np.delete(np.delete(b,(6,7),0),(6,7),1); body=b[5,5].copy()
        for q in(b[0,3:7],b[9,3:7],b[3:7,0],b[3:7,9]): q[q[:,3]==0]=body
    return b
def ball(ref,n): return np.array(R.recolour(Image.fromarray(bubble(n)),ref))
def orbs():
    for p in range(3):
        o=np.zeros((16,48,4),np.uint8)
        for c,(x,y,n) in enumerate(((2,2,12),(19,3,10),(35,3,10))): put(o,ball(A(f'198_{p}').crop((c*32,0,c*32+32,32)),n),x,y)
        save(f'198_{p}',o,f'the bubble of i-mode battle effect g2_021 in the colours of Android fldchr198_{p}.dat')
def balls():
    o=G.make('225_0')
    for x,y,b in((18,2,(32,0,64,32)),(50,2,(96,0,128,32)),(18,18,(32,32,64,64))): o[y:y+12,x:x+12]=0; put(o,ball(A('225_0').crop(b),12),x,y)
    save('225_0',o,'the bubble of i-mode battle effect g2_021 in the colours of Android fldchr225_0.dat; black ball, light and line made after Android')
def lamp():
    o=G.make('234_0'); o[18:30,15:25]=0; p=T[128:160,0:16].copy(); ys=np.nonzero((p[...,:3]==(0x94,0x7b,0x5a)).all(-1)&(p[...,3]>0))[0]; p[:ys.min()]=0; p=trim(p); put(o,p,19-p.shape[1]//2,18)
    save('234_0',o,"i-mode's own hanging lamp (tile sheet z13_2_0); pillar and lights made after Android fldchr234_0.dat")
if __name__=='__main__': brazier(); lamp(); orbs(); balls()                              # user 2026-12-15: use these; glow.py's are in round6/ours_kept_for_later
