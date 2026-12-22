"""Every chip of the atlases the game builds (ffd --dump-chip-atlases DIR) against the Android chip: a chip whose local colours are wrong
keeps its i-mode drawing with the Android colours of the same spots (mask '5'); one whose drawing differs becomes a stand-in ('8').
usage: fix_atlas.py DIR   (writes assets/imode_chips; mc0_0 and mc13_0 are counted by run_tests.sh and are left alone)"""
import collections,glob,os,sys,numpy as np
from PIL import Image
sys.path[:0]=['tools','tools/imode_art']; import build_imode_extra as X, pixelate as P
def blocks(s,n): m=(s[...,3]>127)*1.; w=m.reshape(4,n,4,n).sum((1,3)); return (s[...,:3].astype(float)*m[...,None]).reshape(4,n,4,n,3).sum((1,3))/np.maximum(w,1)[...,None],w/(n*n)
def judge(p,q):
    a,wa=blocks(p,8); b,wb=blocks(q,4); k=(wa>.2)&(wb>.2)
    if not k.any(): return 99,99,0
    e=np.abs(a-b).mean(-1)[k]; m,o=p[...,3]>127,q[...,3]>127
    h=p.reshape(16,2,16,2,4).astype(float).mean((1,3)); u=(h[...,3]>127)&o; x,y=h[u][:,:3].mean(1),q[u][:,:3].astype(float).mean(1)
    c=1. if x.std()<6 or y.std()<6 else float(np.corrcoef(x,y)[0,1]); iou=u.sum()/max(((h[...,3]>127)|o).sum(),1); return e.mean(),e.max(),min(c,1 if iou>.7 else 0)
def hue(p,q):
    """mean distance of the blocks' colour differences (r-g, b-g): the tint, whatever the brightness"""
    a,wa=blocks(p,8); b,wb=blocks(q,4); k=(wa>.2)&(wb>.2)
    if not k.any(): return 0
    d=lambda s:np.stack([s[...,0]-s[...,1],s[...,2]-s[...,1]],-1); return float(np.abs(d(a)-d(b)).mean(-1)[k].mean())
def recolour(p,q):
    h=p.reshape(16,2,16,2,4).astype(float); m=(h[...,3]>127)*1.; h=(h[...,:3]*m[...,None]).sum((1,3))/np.maximum(m.sum((1,3)),1)[...,None]; has=m.sum((1,3))>=2; o=q.copy()
    for c in {tuple(v) for v in q[q[...,3]>127][:,:3].tolist()}:
        s=(q[...,:3]==c).all(-1)&(q[...,3]>127); t=s&has
        if t.any(): o[s,:3]=np.median(h[t],0).round()
    # the i-mode drawing keeps its own light and dark: only tint and overall brightness come from Android
    m=q[...,3]>127; u=m&has
    if u.sum()>8:
        lq=q[...,:3].astype(float).mean(-1); lo=o[...,:3].astype(float).mean(-1); la=h.mean(-1); k=min(1.,la[u].std()/max(lq[u].std(),1e-6)) if lq[u].std()>3 else 1.
        want=la[u].mean()+(lq-lq[u].mean())*k; o[m,:3]=np.clip(o[m][:,:3]*np.clip(np.clip(want[m],0,255)/np.maximum(lo[m],4),.65,1.45)[:,None],0,255).round()
    return o
def main():
    st=collections.Counter(); kind=collections.Counter(); use=collections.defaultdict(collections.Counter); per=collections.Counter()
    for l in open('build/scratch/ch2/maps.txt'):
        t=l.split()
        if t[0]=='map': im=[(t[5],t[6]),(t[7],t[8])]
        elif t[0]=='L' and t[2]!='-':
            for k in range(0,len(t[2]),4):
                c=int(t[2][k:k+4],16)
                if c and c>>8<2: use['_'.join(im[c>>8])][c&255]+=1
    cells=0
    for f in sorted(glob.glob(sys.argv[1]+'/mc*.png')):
        n=os.path.basename(f).split('.')[0]
        if n in('mc0_0','mc13_0'): continue
        a=X.load(f'build/scratch/ch2/and/{n}.dat.png'); g=X.load(f); b=f'assets/imode_chips/{n}'
        z=list(open(b+'.txt').read().strip()) if os.path.exists(b+'.txt') else ['0']*256; i=X.load(b+'.png') if os.path.exists(b+'.png') else np.zeros((256,256,4),np.uint8); dirty=False
        # '1' = read off the i-mode game's own map picture: genuine, never touched; its tint against Android is the sheet's normal one.
        # A sheet without such a palette in many tinted chips is recoloured as a whole, or neighbours would not match.
        hs=[];gen=[];cnt=0
        for k in range(min(256,a.shape[0]//32*16)):
            y,x=k//16,k%16; p=a[y*32:y*32+32,x*32:x*32+32]
            if (p[...,3]>127).sum()>=8 and use[n[2:]][k]:
                h=hue(p,g[y*32:y*32+32:2,x*32:x*32+32:2]); cnt+=1
                if z[k]=='1': gen.append(h)
                elif z[k]!='8': hs.append(h)
        genuine=len(gen)>=.15*max(cnt,1); base=float(np.median(gen)) if gen else 0
        whole=not genuine and hs and np.mean(np.array(hs)>9)>.1; lim=max(30,base*2+15) if genuine else (2.5 if whole else 14); kind[('genuine palette','whole sheet','single chips')[0 if genuine else 1 if whole else 2]]+=1
        for k in range(min(256,a.shape[0]//32*16)):
            y,x=k//16,k%16; p=a[y*32:y*32+32,x*32:x*32+32]; q=g[y*32:y*32+32:2,x*32:x*32+32:2]
            if (p[...,3]>127).sum()<8 or z[k]=='8' or np.array_equal(p,g[y*32:y*32+32,x*32:x*32+32]): continue
            st['checked']+=1; e,mx,c=judge(p,q); flat=(p[...,3]>127).all() and p[...,:3].mean(-1).std()<12
            real=z[k] in '01234'   # an original i-mode tile stays unless it is clearly wrong
            t=hue(p,q); tint=t>lim
            if z[k]=='1' or (genuine and real):   # genuine: only a tile that is another picture in other colours (a misread one)
                if not(t>base*2+20 and e>30 and c<.3): st['kept real']+=1; continue
            if real and not tint and (genuine or (e<=24 and mx<=80 and not(flat and e>18))): st['kept real']+=1; continue
            if not real and not tint and e<=13 and mx<=45 and not(flat and e>6): continue
            r=recolour(p,q); e2,m2,c2=judge(p,r)
            if (c>=.3 and e2<=18 and m2<=60 and not(flat and e2>6)) or (real and e<=24 and mx<=80 and e2<=20): z[k]='5'; st['recoloured']+=1
            else: r=P.half(p); z[k]='8'; st['stand-in']+=1
            i[y*16:y*16+16,x*16:x*16+16]=r; dirty=True; per[n]+=1; cells+=use[n[2:]][k]
        if dirty: Image.fromarray(i).save(b+'.png'); open(b+'.txt','w').write(''.join(z)+'\n')
    print(dict(st),dict(kind),'| placed cells changed',cells,'of',sum(sum(u.values()) for u in use.values()),'| sheets',per.most_common(14))
main()
