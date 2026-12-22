"""Hybrids (user, 2026-12-15): a sprite without i-mode art that is nearly a relative with i-mode art takes the relative's i-mode
drawing in its own colours; only the pixels where the two Android sprites differ come from its own (pixelated) Android art."""
import glob,os,re,sys,collections,numpy as np
from PIL import Image,ImageDraw
sys.path[:0]=['tools','tools/imode_art']; import build_imode_extra as X, pixelate as P
D='build/scratch/ch2/and/fldchr'; OUT='build/scratch/ch2/hybrid'
def cell(a,y,x): return a[y*50:y*50+50,x*50:x*50+50]
def cmap(s,d):
    """colour -> colour by majority where both are opaque; and the share of pixels that follow it"""
    m=(s[...,3]>127)&(d[...,3]>127); v=collections.defaultdict(collections.Counter)
    for p,q in zip(map(tuple,s[m][:,:3].tolist()),map(tuple,d[m][:,:3].tolist())): v[p][q]+=1
    mp={k:c.most_common(1)[0][0] for k,c in v.items()}; ok=np.zeros(m.shape,bool)
    for y,x in zip(*np.nonzero(m)): ok[y,x]=max(abs(int(a)-int(b)) for a,b in zip(mp[tuple(s[y,x,:3].tolist())],d[y,x,:3].tolist()))<=24
    return mp,ok|((s[...,3]<=127)&(d[...,3]<=127)),m
def apply(im,mp):
    o=im.copy(); m=o[...,3]>127
    if not m.any() or not mp: return o
    K=np.array(list(mp),float); V=np.array(list(mp.values())); o[m,:3]=V[np.abs(o[m][:,None,:3]-K[None]).sum(-1).argmin(1)]; return o
def grow(m,n):
    for _ in range(n):
        q=m.copy(); q[1:]|=m[:-1]; q[:-1]|=m[1:]; q[:,1:]|=m[:,:-1]; q[:,:-1]|=m[:,1:]; m=q
    return m
def merge(ir,own,same,gone):
    """ir: recoloured relative; own: pixelated own art; same: half-size mask where the Android sprites agree; gone: what only the
    relative has (ears): nothing of it, nor of the i-mode outline around it, stays"""
    o=own.copy(); near=grow(gone,2); s=same&~near; o[s]=ir[s]; return o
def halfmask(ok,x0,y1,w=16):
    h=ok[:50,:50].reshape(25,2,25,2).mean((1,3))>=.75; return h[y1-24:y1,x0:x0+w]
def walker(M,R,I):
    """-> sheet 80x144, share of the opaque pixels taken from the i-mode drawing"""
    mp,okall,_=cmap(R,M); o=np.zeros((144,80,4),np.uint8); took=tot=0; H,W=I.shape[:2]
    for y in range(6):
        for x in range(5):
            m=cell(M,y,x)
            if (m[...,3]>127).sum()<60: continue
            w=32 if (y,x)==(5,0) else 16; hm=P.half(m); r=cell(R,y,x); has=(r[...,3]>127).sum()>=60 and (y+1)*24<=H and x*16+w<=W
            ir=I[y*24:y*24+24,x*16:x*16+w] if has else None
            if has and (ir[...,3]>127).sum()<40: has=False
            best=None
            for x0 in(5,4):
                l=x0-(w-16)//2
                if l<0: l=0
                own=hm[1:25,l:l+w]
                if own.shape[1]<w: own=np.pad(own,((0,0),(0,w-own.shape[1]),(0,0)))
                if not has: best=(0,own,None,None); break
                hr=P.half(r)[1:25,l:l+w]
                if hr.shape[1]<w: hr=np.pad(hr,((0,0),(0,w-hr.shape[1]),(0,0)))
                s=((hr[...,3]>0)&(ir[...,3]>127)&(np.abs(hr[...,:3].astype(int)-ir[...,:3]).max(-1)<60)).sum()
                g=P.half(r)[1:25,l:l+w][...,3]>0; g=np.pad(g,((0,0),(0,w-g.shape[1]))); gone=g&~(own[...,3]>0)
                if best is None or s>best[0]: ms=halfmask(cell(okall,y,x),l,25,w); ms=np.pad(ms,((0,0),(0,w-ms.shape[1]))); best=(s,own,ms,gone)
            _,own,ms,gone=best; c=merge(apply(ir,mp),own,ms,gone) if has else own
            o[y*24:y*24+24,x*16:x*16+w]=np.where(c[...,3:]>0,c,o[y*24:y*24+24,x*16:x*16+w]); t=(c[...,3]>0).sum(); tot+=t; took+=(ms&(c[...,3]>0)).sum() if has else 0
    return o,took/max(tot,1)
def similarity(M,R):
    u=n=0; mp,ok,m=cmap(R,M)
    for y in range(3):
        for x in range(3):
            a,b=cell(M,y,x)[...,3]>127,cell(R,y,x)[...,3]>127; e=a|b; u+=e.sum(); n+=(cell(ok,y,x)&e).sum()
    return n/max(u,1)
def main():
    os.makedirs(OUT,exist_ok=True); A={}
    for f in glob.glob(D+'*.png'):
        k=tuple(map(int,re.findall(r'\d+',os.path.basename(f))))
        if len(k)==2:
            a=X.load(f)
            if a.shape[:2]==(300,250): A[k]=a
    I={int(re.search(r'z11_(\d+)',f).group(1)):f for f in sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_*.png'),reverse=True) if '_pal' not in f}
    real={n:X.load(f) for n,f in I.items()}; real={n:v for n,v in real.items() if v.shape[0] in(72,144) and v.shape[1] in(48,64,80) and (n,0) in A}
    L=[]
    for k,M in sorted(A.items()):
        if k[0] in I: continue
        s=sorted(((similarity(M,A[n,0]),n) for n in real),reverse=True)[:3]; print(k,[(round(float(v),2),n) for v,n in s]); L.append((k,s))
    rows=[]
    for k,s in L:
        if s[0][0]<.55: continue
        o,t=walker(A[k],A[s[0][1],0],real[s[0][1]]); Image.fromarray(o).save(f'{OUT}/{k[0]:03d}_{k[1]:02d}.png'); rows.append((k,s[0],t,o)); print('hybrid',k,'from',s[0][1],'i-mode pixels %.0f%%'%(100*t))
    S=Image.new('RGB',(1300,max(1,(len(rows)+1)//2)*150),(60,90,90)); d=ImageDraw.Draw(S)
    for n,(k,s,t,o) in enumerate(rows):
        x,y=n%2*650,n//2*150; d.text((x,y),f'{k} from {s[1]} sim {s[0]:.2f}, {100*t:.0f}% i-mode | own android | relative i-mode | hybrid',fill='white')
        a=Image.fromarray(A[k]).crop((0,0,250,130)); S.paste(a,(x,y+14),a)
        for j,q in enumerate((real[s[1]],o)): q=Image.fromarray(q).crop((0,0,q.shape[1],65)); q=q.resize((q.width*2,q.height*2),0); S.paste(q,(x+260+j*180,y+14),q)
    S.save('build/scratch/ch2/hybrid.png')
if __name__=='__main__': main()
