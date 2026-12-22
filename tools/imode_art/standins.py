#!/usr/bin/env python3
"""Stand-ins: i-mode STYLE sheets made from the Android art, used while no dump has the real i-mode picture (user, 2026-12-15).

  standins.py build            make them in build/scratch/ch2/standins_v2 (assets/ layout)
  standins.py list [assets]    every stand-in in the tree (read from the label inside the PNG)
  standins.py remove NAME...   delete stand-ins from assets/ (e.g. mon7_0, 129_00, or "all"): the Android art shows again

Three kinds: REAL i-mode drawings (at most recoloured; no label), RECREATIONS (compose.py: a missing character put together from i-mode
heads and bodies; PNG text "ffd-recreation", RECREATIONS.txt) and STAND-INS (made from Android art).
Labels: the PNG text chunk "ffd-standin" (the Android source and the reason), STAND-INS.txt beside the files, and mask '8' per chip in
assets/imode_chips/mc*.txt. A real sheet wins by itself: assets/imode/<build>/ is searched before the extract folders, and
build_imode_battle.py overwrites a monster it can match. build_imode_chips.py rewrites the chip sheets (run install.sh after it).
"""
import collections, glob, os, re, sys
import numpy as np
from PIL import Image
from PIL.PngImagePlugin import PngInfo
ROOT=os.path.join(os.path.dirname(os.path.abspath(__file__)),'../..'); os.chdir(ROOT); sys.path[:0]=['tools','tools/imode_art']
KEY='ffd-standin'; REC='ffd-recreation'; OUT='build/scratch/ch2/standins_v2/assets'; D='build/scratch/ch2/and/'
CH=['Chapter_1','Chapter_3','Chapter_4','Chapter_5','Postgame']; CDIR='imode_extract/sprites/characters'
def label(f):
    try: return Image.open(f).info.get(KEY)
    except Exception: return None
def standins(base):
    return [(f,label(f)) for p in('imode_battle/mon*.png',CDIR+'/*/*.png') for f in sorted(glob.glob(f'{base}/{p}')) if label(f)]
def recreations(base):
    return [(f,Image.open(f).info[REC]) for f in sorted(glob.glob(f'{base}/{CDIR}/*/*.png')) if REC in Image.open(f).info]
def save(a,path,why):
    os.makedirs(os.path.dirname(path),exist_ok=True); i=PngInfo(); i.add_text(KEY,why); Image.fromarray(np.ascontiguousarray(a)).save(path,pnginfo=i)
def build():
    import build_imode_extra as X, pixelate as P
    num={int(re.search(r'z11_(\d+)',f).group(1)) for f in glob.glob('assets/imode/*/sp/field_sprites/z11_*.png')}
    # 1. monsters: the whole sheet at exactly half size
    have={os.path.basename(f)[:-4] for d in('assets/imode_battle','build/scratch/ch2/staged/monsters') for f in glob.glob(d+'/mon*.png') if not label(f)}
    nm=0
    for f in sorted(glob.glob('build/mon/mon*.png')):
        b=os.path.basename(f)[:-8]; a=X.load(f)
        if b in have or not (a[...,3]>127).any(): continue
        save(P.half(a,tie='dark'),f'{OUT}/imode_battle/{b}.png',f'made from Android {b}.dat; no i-mode sheet in any dump'); nm+=1
    # 2. walkers: where the i-mode cell sits in the halved 50 px cell, from the real pairs
    cells=lambda a:{(y,x):a[y*50:y*50+50,x*50:x*50+50] for y in range(6) for x in range(5) if (a[y*50:y*50+50,x*50:x*50+50,3]>127).sum()>60}
    A={tuple(map(int,re.findall(r'\d+',os.path.basename(f)))):f for f in glob.glob(D+'fldchr*.png')}; A={k:f for k,f in A.items() if len(k)==2}
    v=collections.Counter()
    for k,f in A.items():
        g=sorted(glob.glob(f'assets/imode/*/sp/field_sprites/z11_{k[0]:03d}.png')); a=X.load(f)
        if k[1] or not g or a.shape[:2]!=(300,250): continue
        r=X.load(g[0])
        if r.shape[:2]!=(144,80): continue
        for (y,x),c in list(cells(a).items())[:3]:
            h=P.half(c); t=r[y*24:y*24+24,x*16:x*16+16]; s={}
            for x0 in(3,4,5,6):
                for y1 in(24,25):
                    w=h[y1-24:y1,x0:x0+16]; m,n=w[...,3]>0,t[...,3]>127; s[x0,y1]=(m&n&(np.abs(w[...,:3].astype(int)-t[...,:3]).max(-1)<50)).sum()
            v[max(s,key=s.get)]+=1
    x0,y1=v.most_common(1)[0][0]; print('walker cell offset votes',v.most_common(4))
    nc=0; skipped=[]; full=[]; glow=[]
    # real i-mode drawings (1-to-1, at most recoloured) are no stand-ins and win
    done={tuple(map(int,os.path.basename(f)[:-4].split('_'))) for f in glob.glob('build/scratch/ch2/real_characters/assets/**/*.png',recursive=True)}
    done|={tuple(map(int,os.path.basename(f)[:-4].split('_'))) for f,_ in recreations('assets')}
    def walker(a):
        o=np.zeros((144,80,4),np.uint8); lost=tot=0
        for (y,x),c in cells(a).items():
            h=P.half(c,tie='dark'); w=32 if (y,x)==(5,0) else 16; l=x0-(w-16)//2; l0=max(l,0); q=h[y1-24:y1,l0:l+w]; o[y*24:y*24+24,x*16+l0-l:x*16+l0-l+q.shape[1]]=q; n=(h[...,3]>0).sum(); tot+=n; lost=max(lost,(n-(q[...,3]>0).sum())/n)
        return o,lost
    need={}
    for k,f in sorted(A.items()):
        real=[g for c in CH for g in glob.glob(f'assets/{CDIR}/{c}/{k[0]:03d}_{k[1]:02d}.png') if not label(g)]
        if k==(176,0): continue   # the slot machine's BAR sign: unreadable at half size
        if k[0] not in num: need[k]='no i-mode sheet in any dump'
        elif k in((9,3),(109,1)): need[k]='the i-mode sheet of this number shows another picture'
        elif k in((61,0),(61,1),(161,0),(85,0),(86,0),(92,0),(93,0),(94,0),(99,0),(99,1),(138,0),(151,0),(163,0),(199,0),(200,0),(206,0),(211,0),(212,0),(133,1),(109,2)): need[k]='REAL i-mode sheet exists in another cell layout: wire it, then remove this'
    for k,why in need.items():
        a=X.load(A[k])
        if not (a[...,3]>127).any() or (k[0],k[1]) in done: continue
        al=a[...,3]
        if ((al>0)&(al<250)).sum()>.1*(al>0).sum(): glow.append(k); continue  # light / fire: hard pixels would turn it solid
        if a.shape[:2]==(300,250):
            o,lost=walker(a)
            if lost>.08: skipped.append((k,round(float(lost),2))); continue
        else: o=P.half(a)
        c=next((c for c in reversed(CH) if not os.path.exists(f'assets/{CDIR}/{c}/{k[0]:03d}_{k[1]:02d}.png') or label(f'assets/{CDIR}/{c}/{k[0]:03d}_{k[1]:02d}.png')),None)
        if c is None: full.append(k); continue
        save(o,f'{OUT}/{CDIR}/{c}/{k[0]:03d}_{k[1]:02d}.png',f'made from Android fldchr{k[0]}_{k[1]}.dat; {why}'); nc+=1
    import shutil; os.makedirs(OUT+'/imode_chips',exist_ok=True)
    for f in glob.glob('build/scratch/ch2/staged2/style_chips/*'):
        if not re.search(r'mc(0_0|13_0)\.',f): shutil.copy(f,OUT+'/imode_chips/')   # run_tests.sh counts those two
    open(OUT+'/imode_chips/STAND-INS.txt','w').write('mc*.txt holds one character per chip, 16 per row: 8 = STAND-IN made from the Android chip; 1..7 = i-mode chips (5, 6, 7 recoloured);\n0 = Android. See tools/imode_art/standins.py.\n')
    for base in('imode_battle',CDIR):
        L=[x for x in standins(OUT) if '/'+base+'/' in x[0]]
        open(f'{OUT}/{base}/STAND-INS.txt','w').write('i-mode STYLE stand-ins made from Android art, not original i-mode art (tools/imode_art/standins.py).\nReplace with the real sheet when a dump has it.\n\n'+''.join(f'{os.path.relpath(f,f"{OUT}/{base}")}: {w}\n' for f,w in L))
    print('monsters',nm,'| characters and objects',nc,'| too wide for the i-mode cell (stay Android)',skipped,'| no free lookup slot (need the loader)',full,'| see-through (stay Android)',glow)
if __name__=='__main__':
    c=sys.argv[1] if len(sys.argv)>1 else 'list'
    if c=='build': build()
    elif c=='remove':
        for f,w in standins('assets'):
            if 'all' in sys.argv[2:] or os.path.basename(f)[:-4] in sys.argv[2:]: os.remove(f); print('removed',f)
    else:
        L=standins(sys.argv[2] if len(sys.argv)>2 else 'assets'); print('\n'.join(f'{f}: {w}' for f,w in L)); print(len(L),'stand-in sheets'); R=recreations(sys.argv[2] if len(sys.argv)>2 else 'assets'); print('\n'.join(f'{f}: {w}' for f,w in R)); print(len(R),'recreation sheets')
