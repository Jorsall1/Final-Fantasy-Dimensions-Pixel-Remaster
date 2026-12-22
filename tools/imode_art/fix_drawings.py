"""Chips that show another picture than Android's (read off an i-mode map whose objects stand elsewhere): the drawing is taken from the
i-mode tileset of the same number (its own palette, else recoloured), else from a sibling palette, else a stand-in (mask 8).
usage: fix_drawings.py ATLAS_DIR [--dry]"""
import collections,glob,os,re,sys,numpy as np
from PIL import Image,ImageDraw
sys.path[:0]=['tools','tools/imode_art']; import build_imode_extra as X, pixelate as P
BG=np.array([90.,90,90])
def low(s,n):
    m=(s[...,3]>127)*1.; w=m.reshape(n,s.shape[0]//n,n,-1).mean((1,3)); c=(s[...,:3]*m[...,None]).reshape(n,s.shape[0]//n,n,s.shape[1]//n,3).mean((1,3)); return c+(1-w)[...,None]*BG,w
def drawing(p,q):
    """0 = same picture .. 1.4 = unrelated; small for flat pairs. Coarse (4 x 4) so that another leaf or grass pattern does not count."""
    a,wa=low(p,4); b,wb=low(q,4); a=a-a.mean((0,1)); b=b-b.mean((0,1)); sa,sb=np.sqrt((a**2).mean()),np.sqrt((b**2).mean()); s=max(sa,sb)
    d=np.sqrt(((a-b)**2).mean())/max(s,1e-6); return float(d*min(1,s/15)),float(np.abs(wa-wb).max())
def flaw(p,q):
    """plain ground in Android, but a strip of something else (water, a black corner) in q"""
    if not (p[...,3]>127).all(): return False
    a,_=low(p,8); b,_=low(q,8); sa=np.abs(a-a.mean((0,1))).mean(-1).max(); sb=np.abs(b-np.median(b.reshape(-1,3),0)).mean(-1).max(); return sa<14 and sb>max(38,2.5*sa)
def wrong(p,q): d,w=drawing(p,q); return d>.85 or w>.45 or flaw(p,q)
def sheet_map(src,cur,z):
    """tileset in another palette -> this sheet's palette: colour -> colour over the chips with the same drawing in both"""
    v=collections.defaultdict(collections.Counter); good=0
    for k in range(256):
        if z[k] not in '1234': continue
        y,x=k//16,k%16; s,c=src[y*16:y*16+16,x*16:x*16+16],cur[y*16:y*16+16,x*16:x*16+16]; m=(s[...,3]>127)&(c[...,3]>127)
        if m.sum()<120: continue
        w=collections.defaultdict(collections.Counter)
        for a,b in zip(map(tuple,s[m][:,:3].tolist()),map(tuple,c[m][:,:3].tolist())): w[a][b]+=1
        if sum(q.most_common(1)[0][1] for q in w.values())<.95*m.sum() or len(w)<3: continue
        good+=1
        for a,q in w.items(): v[a].update(q)
    return ({a:q.most_common(1)[0][0] for a,q in v.items()},good)
def apply_map(src,mp):
    o=src.copy(); m=o[...,3]>127; u,inv=np.unique(o[m][:,:3],axis=0,return_inverse=True); K=np.array(list(mp),float); V=np.array(list(mp.values()))
    d=np.abs(u[:,None].astype(float)-K[None]).sum(-1); j=d.argmin(1); o[m,:3]=V[j][inv.ravel()]; return o,d.min(1)[inv.ravel()].mean()
def tone(an,cur,z):
    """Android -> this sheet's i-mode tones, fitted on the blocks of its i-mode chips (for stand-ins among them)"""
    A=[];B=[]
    for k in range(min(256,an.shape[0]//32*16)):
        if z[k] not in '123': continue
        y,x=k//16,k%16; p,c=an[y*32:y*32+32,x*32:x*32+32],cur[y*16:y*16+16,x*16:x*16+16]
        if (p[...,3]>127).all() and (c[...,3]>127).all() and not wrong(p,c): A.append(p[...,:3].reshape(-1,3).mean(0)); B.append(c[...,:3].reshape(-1,3).mean(0))
    if len(A)<25: return None
    A,B=np.array(A),np.array(B); f=lambda c:np.c_[c,np.ones(len(c))]; M,*_=np.linalg.lstsq(np.r_[f(A),np.eye(4)[:3]*40],np.r_[B,np.eye(3)*40],rcond=None); return lambda c:np.clip(f(c)@M,0,255)
def main():
    use=collections.defaultdict(collections.Counter)
    for l in open('build/scratch/ch2/maps.txt'):
        t=l.split()
        if t[0]=='map': im=[(t[5],t[6]),(t[7],t[8])]
        elif t[0]=='L' and t[2]!='-':
            for k in range(0,len(t[2]),4):
                c=int(t[2][k:k+4],16)
                if c and c>>8<2: use['_'.join(im[c>>8])][c&255]+=1
    import fix_atlas_lib as F
    st=collections.Counter(); per=collections.Counter(); show=[]; cell=0
    for f in sorted(glob.glob(sys.argv[1]+'/mc*.png')):
        n=os.path.basename(f).split('.')[0]; N,Pn=map(int,n[2:].split('_'))
        if n in('mc0_0','mc13_0'): continue
        a=X.load(f'build/scratch/ch2/and/{n}.dat.png'); g=X.load(f); b=f'assets/imode_chips/{n}'
        z=list(open(b+'.txt').read().strip()) if os.path.exists(b+'.txt') else ['0']*256; i=X.load(b+'.png') if os.path.exists(b+'.png') else np.zeros((256,256,4),np.uint8); dirty=False
        src=[]   # (kind, sheet): its own palette; another palette translated into this sheet's colours
        for e in sorted(glob.glob(f'assets/imode_extract/tilesets/mobile/*/entry{N:03d}_pal*.png')):
            q=X.load(e)
            if q.shape[0]<256 or q.shape[1]!=256: continue
            if int(re.search(r'pal(\d+)',e).group(1))==Pn: src.append((0,q)); continue
            mp,good=sheet_map(q,i,z)
            if good>=8:
                q,miss=apply_map(q,mp)
                if miss<12: src.append((1,q)); continue
            src.append((2,X.load(e)))
        src.sort(key=lambda t:t[0]); src=[s for s in src if s[0]<2] or src; to=tone(a,i,z)
        def tint(c):
            if to is None: return c
            c=c.copy(); m=c[...,3]>127; c[m,:3]=to(c[m][:,:3].astype(float)).round() if m.any() else c[m,:3]; return c
        for k in range(min(256,a.shape[0]//32*16)):
            y,x=k//16,k%16; p=a[y*32:y*32+32,x*32:x*32+32]; q=g[y*32:y*32+32:2,x*32:x*32+32:2]
            if (p[...,3]>127).sum()<8 or z[k]=='8' or np.array_equal(p,g[y*32:y*32+32,x*32:x*32+32]): continue
            st['checked']+=1
            bad=wrong(p,q); d0,w0=drawing(p,q); new=None; best=9 if bad else d0-.2   # or the tileset's own chip is clearly nearer
            for own,t in src:
                r=t[y*16:y*16+16,x*16:x*16+16]
                if (r[...,3]>127).sum()<4: continue
                r=r.copy(); r[P.half(p)[...,3]==0]=0   # the Android cut-out (the i-mode sheets keep black there)
                c=r if own<2 else tint(F.recolour(p,r)); d,w=drawing(p,c)
                if d<best and not wrong(p,c): best=d; new=(c,'25'[own>0],('tileset','tileset, own colours from another palette','tileset recoloured')[own])
                if own==0 and new: break
            if new is None and not (bad and (d0>1.05 or w0>.45 or flaw(p,q))): continue
            if new is None: new=(tint(P.half(p)),'8','stand-in')
            st[new[2]]+=1; per[n]+=1; cell+=use[n[2:]][k]; z[k]=new[1]; i[y*16:y*16+16,x*16:x*16+16]=new[0]; dirty=True
            if use[n[2:]][k]: show.append((use[n[2:]][k],n,k,p,q,new))
        if dirty and '--dry' not in sys.argv: Image.fromarray(i).save(b+'.png'); open(b+'.txt','w').write(''.join(z)+'\n')
    print(dict(st),'| placed cells',cell,'| sheets',per.most_common(16)); show.sort(key=lambda t:-t[0])
    o=Image.new('RGB',(1300,11*62),(200,0,200)); d=ImageDraw.Draw(o)
    for m,(c,n,k,p,q,new) in enumerate(show[::max(1,len(show)//121)][:121]):
        X0,Y0=m%11*118,m//11*62; d.text((X0,Y0),f'{n[2:]}:{k} {new[1]} x{c}',fill='white')
        for j,v in enumerate((p,q,new[0])): t=Image.fromarray(v).resize((36,36),0); o.paste(t,(X0+j*38,Y0+13),t)
    o.save('build/scratch/ch2/drawings.png')
main()
