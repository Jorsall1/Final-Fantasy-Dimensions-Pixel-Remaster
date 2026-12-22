"""i-mode STYLE sheets made from the Android art (not i-mode art): half size, at most 15 colours, hard alpha. The fallback for
pictures no dump has. Also the two hybrids: monster 161 (113 recoloured + its sword) and chara 197 (79 recoloured, own ears)."""
import glob,os,re,sys,collections,numpy as np
from PIL import Image
sys.path.insert(0,'tools'); import build_imode_extra as X
D='build/scratch/ch2/and/'; OUT='build/scratch/ch2/staged2'
def palette(px,n):
    """n colours: median cut, then a few k-means rounds on the distinct colours (median cut alone can lose a sheet's main colour)"""
    u,c=np.unique(px.reshape(-1,3),axis=0,return_counts=True); u=u.astype(float)
    if len(u)<=n: return u
    q=Image.fromarray(px.reshape(1,-1,3)).quantize(n,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE); pal=np.unique(np.array(q.getpalette()[:n*3],float).reshape(-1,3),axis=0)
    while len(pal)<n: d=np.abs(u[:,None]-pal[None]).sum(-1).min(1)*np.sqrt(c); pal=np.vstack([pal,u[d.argmax()]])
    for _ in range(12):
        k=np.abs(u[:,None]-pal[None]).sum(-1).argmin(1)
        for j in range(len(pal)):
            m=k==j
            if m.any(): pal[j]=(u[m]*c[m,None]).sum(0)/c[m].sum()
    return pal.round()
def half(a,ox=0,oy=0,n=15,tie='mean'):
    """2x2 blocks -> the block's majority palette colour; ties: the one nearest the block's mean ('dark': the darker one)"""
    a=np.pad(a,((oy,(a.shape[0]+oy)%2),(ox,(a.shape[1]+ox)%2),(0,0))); m=a[...,3]>127; H,W=m.shape[0]//2,m.shape[1]//2; o=np.zeros((H,W,4),np.uint8)
    if not m.any(): return o
    pal=palette(a[m][:,:3],n); idx=np.full(m.shape,-1); u,inv=np.unique(a[m][:,:3],axis=0,return_inverse=True); idx[m]=np.abs(u[:,None].astype(float)-pal[None]).sum(-1).argmin(1)[inv.ravel()]; lum=pal.sum(1)
    b=idx.reshape(H,2,W,2).transpose(0,2,1,3).reshape(H,W,4); c4=a[...,:3].reshape(H,2,W,2,3).transpose(0,2,1,3,4).reshape(H,W,4,3).astype(float)
    for y,x in zip(*np.nonzero((b>=0).sum(-1)>=2)):
        v=b[y,x]; c=collections.Counter(i for i in v if i>=0); top=max(c.values()); C=[i for i in c if c[i]==top]
        if tie=='dark': k=min(C,key=lambda i:lum[i])
        else: mean=c4[y,x][v>=0].mean(0); k=min(C,key=lambda i:np.abs(pal[i]-mean).sum())
        o[y,x,:3]=pal[k]; o[y,x,3]=255
    return o
def err(g,r):
    """share of r's opaque pixels within 40 of g, best over small shifts"""
    best=0
    for dy in(-1,0,1):
        for dx in(-1,0,1):
            s=np.roll(np.pad(g,((2,2),(2,2),(0,0))),(dy,dx),(0,1)); t=np.pad(r,((2,2),(2,2),(0,0))); h,w=min(s.shape[0],t.shape[0]),min(s.shape[1],t.shape[1]); s,t=s[:h,:w],t[:h,:w]
            u=(s[...,3]>127)|(t[...,3]>127); k=(s[...,3]>127)&(t[...,3]>127)&(np.abs(s[...,:3].astype(int)-t[...,:3]).max(-1)<=40); best=max(best,k.sum()/u.sum())
    return best
def walker(a):
    """5 x 6 cells of 50 px -> 80 x 144 (16 x 24 cells), bottom centred as the i-mode sheets"""
    o=np.zeros((144,80,4),np.uint8)
    for r in range(6):
        for c in range(5):
            q=half(a[r*50:r*50+50,c*50:c*50+50]); m=q[...,3]>0
            if not m.any(): continue
            o[r*24:r*24+24,c*16:c*16+16]=q[0:24,4:20] if False else fit(q)
    return o
def fit(q):
    y,x=np.nonzero(q[...,3]); cx=12; x0=max(0,min(9,cx-8+0)); y1=min(25,max(24,y.max()+1)); return q[y1-24:y1,x0:x0+16]
def main():
    os.makedirs(OUT+'/style_monsters',exist_ok=True); os.makedirs(OUT+'/style_characters',exist_ok=True); os.makedirs(OUT+'/monsters',exist_ok=True); os.makedirs(OUT+'/characters',exist_ok=True)
    # check against real pairs
    e=[]
    for f in sorted(glob.glob('assets/imode_battle/mon*_0.png')):
        s='build/mon/'+os.path.basename(f)[:-4]+'.dat.png'
        if os.path.exists(s): e.append((round(err(max((half(X.crop(X.load(s)),a,b) for a in(0,1) for b in(0,1)),key=lambda g:err(g,X.load(f))),X.load(f)),2),os.path.basename(f)))
    v=[x for x,_ in e]; print('real pairs',len(v),'pixels equal to the i-mode original (within 40): median %.2f, 10%% %.2f, 90%% %.2f'%(np.median(v),np.quantile(v,.1),np.quantile(v,.9)))
    have={os.path.basename(f)[:-4] for d in('assets/imode_battle','build/scratch/ch2/staged/monsters') for f in glob.glob(d+'/mon*.png')}
    n=0
    for f in sorted(glob.glob('build/mon/mon*.png')):
        b=os.path.basename(f)[:-8]; a=X.load(f)
        if b in have or not (a[...,3]>127).any(): continue
        Image.fromarray(half(X.crop(a))).save(f'{OUT}/style_monsters/{b}.png'); n+=1
    print('style monsters',n)
    # 161 = 113 + sword
    a,r=X.load('build/mon/mon161_0.dat.png'),X.load('build/mon/mon113_0.dat.png'); A,R=X.crop(a),X.crop(r); g=half(A)
    Image.fromarray(g).save(f'{OUT}/style_monsters/mon161_0.png')
    num={int(re.search(r'z11_(\d+)',f).group(1)) for f in glob.glob('assets/imode/*/sp/field_sprites/z11_*.png')}
    n=0
    for f in sorted(glob.glob(D+'fldchr*.png')):
        k=tuple(map(int,re.findall(r'\d+',os.path.basename(f))))
        if len(k)!=2 or k[0] in num: continue
        a=X.load(f)
        if not (a[...,3]>127).any(): continue
        Image.fromarray(walker(a) if a.shape[:2]==(300,250) else half(a)).save(f'{OUT}/style_characters/{k[0]:03d}_{k[1]:02d}.png'); n+=1
    print('style characters',n)
    # 197: 79's i-mode sheet, colours from Android 79 -> 197 cell by cell; ears (opaque in 79 only) removed
    s79,s197=X.load(D+'fldchr79_0.dat.png'),X.load(D+'fldchr197_0.dat.png'); m=(s79[...,3]>127)&(s197[...,3]>127)
    votes=collections.defaultdict(collections.Counter)
    for p,q in zip(map(tuple,s79[m][:,:3].tolist()),map(tuple,s197[m][:,:3].tolist())): votes[p][q]+=1
    print('197 from 79: pixels following one colour map %.2f'%(sum(c.most_common(1)[0][1] for c in votes.values())/m.sum()))
if __name__=='__main__': main()
