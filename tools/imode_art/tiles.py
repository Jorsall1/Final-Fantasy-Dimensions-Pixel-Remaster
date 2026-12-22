import glob,os,re,collections,numpy as np
from PIL import Image
D='build/scratch/ch2/and/'; T=16
use=collections.defaultdict(collections.Counter); scen=collections.defaultdict(set)
for l in open('build/scratch/ch2/maps.txt'):
    t=l.split()
    if t[0]=='map': s=int(t[1]); im=[(t[5],t[6]),(t[7],t[8])]
    elif t[0]=='L' and t[2]!='-':
        for k in range(0,len(t[2]),4):
            c=int(t[2][k:k+4],16)
            if c and c>>8<2: n='_'.join(im[c>>8]); use[n][c&255]+=1; scen[n].add(s)
def chips(f,t):
    a=np.array(Image.open(f).convert('RGBA')).astype(float); H,W=a.shape[0]//t,a.shape[1]//t
    return [a[y*t:y*t+t,x*t:x*t+t] for y in range(H) for x in range(W)],W
def half(c): return c.reshape(T,2,T,2,4).mean((1,3))
lib=[];lab=[];seen=set()
for f in sorted(glob.glob('assets/imode_extract/tilesets/mobile/*/*.png')+glob.glob('assets/imode/*/sp/tilesets/*.png')):
    im=Image.open(f)
    if im.width%16 or im.height%16: continue
    cs,_=chips(f,T)
    for i,c in enumerate(cs):
        if c[...,3].max()<128: continue
        h=c.tobytes()
        if h in seen: continue
        seen.add(h); lib.append(c); lab.append((f,i))
L=np.array(lib); print(len(L),'distinct i-mode chips')
lum=L[...,:3].mean(-1)*(L[...,3]>127); al=(L[...,3]>127)
F=lum.reshape(len(L),-1); F=F-F.mean(1,keepdims=True); n=np.linalg.norm(F,axis=1); F=F/np.maximum(n,1e-6)[:,None]
mean=(L[...,:3]*al[...,None]).sum((1,2))/np.maximum(al.sum((1,2)),1)[:,None]
tot=miss=rec=recr=0; per=[]; ex=[]; sm=collections.Counter(); st=collections.Counter(); sr=collections.Counter()
for nme,u in sorted(use.items()):
    af=f'{D}mc{nme}.dat.png'
    if not os.path.exists(af): continue
    z=f'assets/imode_chips/mc{nme}.txt'; z=open(z).read().strip() if os.path.exists(z) else '0'*256
    cs,_=chips(af,32); m=r=0; mc=rc=0
    for i,c in u.items():
        if i>=len(cs) or cs[i][...,3].max()<128: continue
        tot+=1
        if z[i]!='0': continue
        m+=1; mc+=c; h=half(cs[i]); a=h[...,3]>127; l=h[...,:3].mean(-1)*a; v=l.ravel()-l.mean(); nv=np.linalg.norm(v)
        if nv<16*4: # flat chip: colour only
            mm=h[a][:,:3].mean(0); q=np.abs(mean-mm).mean(1)+1000*(n>16*6)+1000*(np.abs(al.mean((1,2))-a.mean())>.05); j=int(q.argmin()); ok=q[j]<8; sc=0
        else:
            s=F@(v/nv); iou=1-np.abs(al.reshape(len(L),-1).mean(1)-a.mean()); s=s-(np.abs(iou-1)>.15); j=int(s.argmax()); sc=s[j]; ok=sc>.85
        if ok: r+=1; rc+=c; ex.append((nme,i,c,lab[j],float(sc)))
    miss+=m; rec+=r
    if m: per.append((mc,nme,m,len(u),r,rc,sorted(scen[nme])))
print('used chips',tot,'without i-mode art',miss,'found elsewhere',rec)
for p in sorted(per,reverse=True)[:32]: print('cells %5d mc%-5s missing chips %3d of %3d used, found %3d (cells %d) scenarios %s'%p)
import json; json.dump(ex,open('build/scratch/ch2/tile_hits.json','w'))
