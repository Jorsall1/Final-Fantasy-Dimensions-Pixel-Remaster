"""Drafts of battle backgrounds 17 (from i-mode 18_1) and 1 (from i-mode 0_0), copies recoloured row band by row band with Android's colours.
Output build/scratch/ch2/round7/backgrounds, label ffd-recreation. usage: bg_drafts.py PICTURE"""
import sys,glob,os,numpy as np
sys.path.insert(0,'tools/imode_art')
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
from reuse import lum,D
B=lambda n:Image.open(glob.glob(f'assets/**/{n}.png',recursive=True)[0]).convert('RGB')
OUT='build/scratch/ch2/round7/backgrounds/'; os.makedirs(OUT,exist_ok=True)
def ramp(a,m,ref):
    """shades of a[m] -> ref's colours at the same rank, smoothed so one shade stays one colour"""
    r=ref.reshape(-1,3).astype(float); r=r[np.argsort(lum(r),kind='stable')]; u,k,n=np.unique(a[m],axis=0,return_inverse=True,return_counts=True); q=np.argsort(lum(u.astype(float)),kind='stable'); c=np.cumsum(n[q])/n.sum(); lo=np.concatenate([[0],c[:-1]]); t=np.zeros((len(u),3))
    for j in range(len(u)): s=r[int(lo[j]*(len(r)-1)):int(c[j]*(len(r)-1))+1]; t[q[j]]=s.mean(0)
    return t[k.ravel()]
def rocky(p):
    g=np.array(B('btlbg18_1')); c=np.array(B('btlbg18_0')).astype(int); A=np.array(Image.open(f'{D}btlbg17_{p}.dat.png').convert('RGB').resize((240,184),Image.BOX)); o=g.copy()
    sky=np.zeros(g.shape[:2],bool)                                                     # the sky: from the top, down to the first bright ground pixel of each column
    for x in range(240):
        y=0
        while y<100 and not(lum(g[y,x].astype(float))>150 and y>20): y+=1
        sky[:y,x]=True
    grass=(c[...,1]>c[...,0]+25)&(c[...,1]>c[...,2]+25)&~sky
    f=g.astype(float); ys=np.nonzero(~sky&~grass)
    for y in range(184):                                                               # tufts of grass: the row's own stones copied over them
        b=np.nonzero(grass[y])[0]; ok=np.nonzero(~sky[y]&~grass[y])[0]
        for x in b:
            for s in(32,-32,64,-64,96,-96,128,-128):
                if 0<=x+s<240 and not grass[y,x+s] and not sky[y,x+s]: f[y,x]=g[y,x+s]; break
            else:
                if len(ok): f[y,x]=g[y,ok[x%len(ok)]]
    g=f.astype(np.uint8); o[sky]=ramp(g,sky,A[:18])
    L=lum(f); base=np.array([np.median(L[y][~sky[y]]) if (~sky[y]).any() else 0 for y in range(184)]); row=np.array([A[y].mean(0) for y in range(184)]); row=np.stack([np.convolve(np.pad(row[:,i],8,mode='edge'),np.ones(17)/17,'valid') for i in range(3)],1)
    k=np.clip((L-base[:,None])/90,-.75,.4); q=np.round(k*8)/8; step=(np.arange(184)//6)*6; col=row[np.minimum(step+3,183)][:,None,:]; gr=np.clip(col*(1+q[...,None]*.75),0,255); o[~sky]=gr[~sky]; return o
def snow(p):
    g=np.array(B('btlbg0_0')); A=np.array(Image.open(f'{D}btlbg1_{p}.dat.png').convert('RGB').resize((240,184),Image.BOX)); o=g.copy()
    for (y0,y1),(r0,r1) in(((0,40),(0,14)),((40,72),(4,26)),((72,184),(30,184))): m=np.zeros(g.shape[:2],bool); m[y0:y1]=True; o[m]=ramp(g,m,A[r0:r1])
    return o
R=[('btlbg17_%d'%p,rocky(p),'btlbg18_1') for p in range(5)]                   # background 1: snowfield.py
I=Image.new('RGB',(1600,-(-len(R)//2)*300),(58,74,58)); d=ImageDraw.Draw(I); f=ImageFont.load_default(17)
for j,(n,o,s) in enumerate(R):
    i=PngInfo(); i.add_text('ffd-recreation',f'i-mode background {s} recoloured after Android {n}.dat'); Image.fromarray(o).save(f'{OUT}{n}.png',pnginfo=i)
    x=j%2*800; y=j//2*300; d.text((x+8,y+3),f'{n}: Android',font=f,fill='white'); d.text((x+404,y+3),f'draft from i-mode {s}',font=f,fill=(255,230,90)); I.paste(Image.open(f'{D}{n}.dat.png').convert('RGB').resize((388,270)),(x+6,y+25)); I.paste(Image.fromarray(o).resize((388,270),0),(x+402,y+25))
I.save(sys.argv[1])
