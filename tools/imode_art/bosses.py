"""Stand-in bosses with colours chosen by hand (user 2026-12-15: Vata's gloves were green): the Android picture at half size, at most 15 colours,
every small but important colour kept, then single pixels put right by hand. Output: build/scratch/ch2/round5/imode_battle (label ffd-standin)."""
import sys,collections,numpy as np
from PIL import Image
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round5/imode_battle/'
hx=lambda h:tuple(int(h[i:i+2],16) for i in(0,2,4))
def lab(c):
    c=np.asarray(c,float)/255; c=np.where(c>.04045,((c+.055)/1.055)**2.4,c/12.92); x=c@np.array([[.4124,.2126,.0193],[.3576,.7152,.1192],[.1805,.0722,.9505]])/np.array([.9505,1,1.089]); f=np.where(x>.008856,np.cbrt(x),7.787*x+16/116)
    return np.stack([116*f[...,1]-16,500*(f[...,0]-f[...,1]),200*(f[...,1]-f[...,2])],-1)
PAL={'98_0':'101010 f5e0bd cbb08a ece8d8 b4ada0 70685f a0908c 3ca050 205c38 44686c 233c42 a8485a 5c1c26 e89ca0 e0c840'}; LET={}; HAND={}      # 98 Vata: the version the user chose from a screenshot (teal collar, yellow buckle, gloves without green, no pixels by hand). a boss to rebuild with its own 15 colours; its letters; pixels by hand (row, first column, letters)
def make(n):
    a=np.array(Image.open(f'build/mon/mon{n}.dat.png').convert('RGBA')); H,W=a.shape[0]//2,a.shape[1]//2; P=[hx(h) for h in PAL[n].split()]; PL=lab(np.array(P)); m=a[...,3]>127; idx=np.full(m.shape,-1)
    u,inv=np.unique(a[m][:,:3],axis=0,return_inverse=True); d=lab(u)[:,None]-PL[None]; d=np.sqrt((d*[.8,1.25,1.25]*d).sum(-1)); idx[m]=d.argmin(1)[inv.ravel()]; L=PL[:,0]; o=np.zeros((H,W,4),np.uint8)
    for y in range(H):
        for x in range(W):
            b=idx[y*2:y*2+2,x*2:x*2+2].ravel(); b=b[b>=0]
            if len(b)<2: continue
            c=collections.Counter(b); t=max(c.values()); C=[k for k in c if c[k]==t]; mean=lab(a[y*2:y*2+2,x*2:x*2+2][m[y*2:y*2+2,x*2:x*2+2]][:,:3]).mean(0); k=min(C,key=lambda k:np.abs(PL[k]-mean).sum()-(6 if k==0 else 0)); o[y,x]=(*P[k],255)
    for y,x,t in HAND.get(n,[]):
        for i,c in enumerate(t):
            if c!='.': o[y,x+i]=(*P[LET[n].index(c)],255)
    return o
def save(o,n,why): t=PngInfo(); t.add_text('ffd-standin',why); Image.fromarray(o).save(OUT+f'mon{n}.png',pnginfo=t)
if __name__=='__main__':
    for n in PAL: save(make(n),n,f'made from Android mon{n}.dat, colours chosen by hand; no i-mode sheet in any dump')
