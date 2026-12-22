import glob,os,re,sys,collections,hashlib
import numpy as np
from PIL import Image
sys.path.insert(0,'tools'); import build_imode_extra as X
D='build/scratch/ch2/and/'
I=collections.defaultdict(list)
for f in sorted(glob.glob('assets/imode_extract/sprites/battle_effects/*/g*.png')): I[tuple(map(int,re.findall(r'\d+',os.path.basename(f))))].append(f)
res=collections.defaultdict(list)
for k in sorted(I):
    a=f'{D}efcimg{k[0]}_{k[1]}_{k[2]}.dat.png'
    if k[0] not in(1,2) or not os.path.exists(a): continue
    A=X.load(a); best=0
    for f in I[k]:
        B=X.load(f); h,w=min(A.shape[0],B.shape[0]),min(A.shape[1],B.shape[1]); s,t=A[:h,:w],B[:h,:w]; m=(s[...,3]>127)|(t[...,3]>127)
        tot=((A[...,3]>127).sum()+(B[...,3]>127).sum())/2
        same=((s[...,3]>127)&(t[...,3]>127)&(np.abs(s[...,:3].astype(int)-t[...,:3]).max(-1)<=24)).sum(); sh=((s[...,3]>127)&(t[...,3]>127)).sum()
        best=max(best,(same/max(tot,1),sh/max(tot,1))[0]); bs=sh/max(tot,1)
        hs=max(locals().get('hs',0),bs) if f!=I[k][0] else bs
    res['same art' if best>.9 else 'same shape, other colours' if hs>.9 else 'redrawn'].append(k)
for c,v in res.items(): print(c,len(v),'sheets',len({x[:2] for x in v}),'effects')
allA={tuple(map(int,re.findall(r'\d+',os.path.basename(f))))[:3] for f in glob.glob(D+'efcimg2_*')}
no={k[1] for k in allA}-{k[1] for k in I if k[0]==2}; print('type-2 effects with no i-mode sheet at all:',len(no),sorted(no))
# weapons
w=[k for k in I if k[0]==0]; by=collections.defaultdict(dict)
for k in w: by[k[1]][k[2]]=hashlib.md5(X.load(I[k][-1]).tobytes()).hexdigest()
print('weapons: sheet id -> palettes / distinct looks',{i:(len(v),len(set(v.values()))) for i,v in sorted(by.items())},'total distinct',sum(len(set(v.values())) for v in by.values()))
ab=collections.Counter(int(re.findall(r'\d+',os.path.basename(f))[1]) for f in glob.glob(D+'efcimg0_*')); print('android palettes',dict(sorted(ab.items())))
d0=[];d1=[]
for k in w:
    a=f'{D}efcimg0_{k[1]}_{k[2]}.dat.png'
    if not os.path.exists(a) or (k[0],k[1],0) not in I: continue
    try: A=X.crop(X.load(a)); d0.append(X.grid_distance(X.crop(X.load(I[(0,k[1],0)][-1])),A)); d1.append(X.grid_distance(X.crop(X.load(I[k][-1])),A))
    except ValueError: pass
print('weapon colour distance to Android: base art %.1f, own i-mode palette %.1f (n=%d)'%(np.mean(d0),np.mean(d1),len(d0)))
# backgrounds
have={os.path.basename(f)[:-4] for f in glob.glob('assets/imode_battle/btlbg*.png')}
miss=[os.path.basename(f)[:-8] for f in glob.glob(D+'btlbg*') if os.path.basename(f)[:-8] not in have]
os.makedirs('build/scratch/ch2/staged/backgrounds',exist_ok=True)
for b in sorted(miss):
    n,p=map(int,re.findall(r'\d+',b)); src=f'assets/imode_battle/btlbg{n}_0.png'
    if not os.path.exists(src): print(b,'no i-mode background',n); continue
    a0,ap=X.load(f'{D}btlbg{n}_0.dat.png'),X.load(f'{D}{b}.dat.png'); r=X.recolour(X.load(src),a0,ap)
    print(b,a0.shape,ap.shape,'recoloured' if r is not None else 'shape differs')
    if r is not None: Image.fromarray(r).save(f'build/scratch/ch2/staged/backgrounds/{b}.png')
