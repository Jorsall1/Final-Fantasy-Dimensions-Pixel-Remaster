"""164, the wolf cub (scenario 6 map 607; user 2026-12-15: "the same model as the mother, but brown, same as the Android, and smaller"): a copy of
the real i-mode wolf, sheet 141 (only read), made smaller by taking out whole rows and columns of pixels (those that differ least from their
neighbour; the same ones in all three frames of a direction, so the walk stays steady), in the browns of Android's cub. Cells of 24 x 24."""
import sys,glob; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, recolour as C, last_three as T
from PIL import Image
SRC=sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_141.png'))[0]
RAMP=['38261a','4e3524','654630','7e583f','8c6b4d','a17d60','b8987a','d6bea0']      # Android's cub, dark to light
SIZE={0:(11,20),1:(11,20),2:(19,18)}                                                # its width and height (halved), per direction
def brown(a):
    o=a.copy(); m=a[...,3]>127; cols=sorted({tuple(int(v) for v in p[:3]) for p in a[m]},key=sum); g=[c for c in cols if sum(c)>60 and not c[0]-c[2]>90]
    for c in cols:
        w=(a[...,:3]==c).all(-1)&m
        if c in g: o[w,:3]=C.hx(RAMP[round(g.index(c)*(len(RAMP)-1)/max(1,len(g)-1))])
        elif sum(c)>60: o[w,:3]=C.hx('d9822a')
    return o
def drop(F,axis,n):
    """take n lines out of the three frames together: cheapest first, never two neighbours, never the outer two"""
    F=[f.astype(int) for f in F]; gone=[]; L=F[0].shape[axis]; prem=[f*(f[...,3:]>0) for f in F]; cost=[]
    for i in range(2,L-2):
        a=sum(np.abs(p.take(i,axis)-p.take(i-1,axis)).sum() for p in prem); b=sum(np.abs(p.take(i,axis)-p.take(i+1,axis)).sum() for p in prem); eye=sum(int((np.abs(f.take(i,axis)[...,:3]-C.hx('d9822a')).sum(-1)==0).sum()) for f in F); cost.append((min(a,b)+eye*10**6,i))
    gap=3 if n*3<L-4 else 2
    while len(gone)<n and gap>0:
        for c,i in sorted(cost):
            if len(gone)<n and all(abs(i-g)>=gap for g in gone): gone.append(i)
        gap-=1
    return [np.delete(f,gone,axis).astype(np.uint8) for f in F],sorted(gone)
def close(o):
    """the outline where a line taken out left a gap"""
    m=o[...,3]>0; c=m&(o[...,:3].astype(int).sum(-1)>60); q=o.copy()
    for y,x in zip(*np.nonzero(c)):
        for a,b in((0,1),(0,-1),(1,0),(-1,0)):
            Y,X=y+a,x+b
            if 0<=Y<24 and 0<=X<24 and not m[Y,X]: q[Y,X]=(16,16,16,255)
    return q
def build():
    a=brown(np.array(Image.open(SRC).convert('RGBA'))); o=np.zeros((72,72,4),np.uint8)
    for r in range(3):
        F=[a[r*24:r*24+24,c*24:c*24+24] for c in range(3)]; u=np.any([f[...,3]>0 for f in F],axis=0); y=np.nonzero(u.any(1))[0]; x=np.nonzero(u.any(0))[0]; F=[f[y[0]:y[-1]+1,x[0]:x[-1]+1] for f in F]
        bw=max(np.ptp(np.nonzero((f[...,3]>0).any(0))[0])+1 for f in F[:1]); bh=max(np.ptp(np.nonzero((f[...,3]>0).any(1))[0])+1 for f in F[:1]); W,H=SIZE[r]
        nx,ny=max(0,bw-W),max(0,bh-H); F,gx=drop(F,1,nx); F,gy=drop(F,0,ny); print('direction',r,'mother',bw,bh,'-> cub',bw-nx,bh-ny,'| columns out',gx,'rows out',gy)
        for c,f in enumerate(F): h,w=f.shape[:2]; y0=(24 if r<2 else 23)-h; x0=(24-w)//2; o[r*24+y0:r*24+y0+h,c*24+x0:c*24+x0+w]=f; o[r*24:r*24+24,c*24:c*24+24]=close(o[r*24:r*24+24,c*24:c*24+24])
    return o
if __name__=='__main__': T.save(build(),'164_00','the real i-mode wolf (141), a copy made smaller and brown; cells of 24 x 24')
