"""Second pass over the stand-in chips: each 2x2 block takes the palette colour nearest its mean (no outline bias on scenery); recoloured
chips (5..7) whose colour is off become stand-ins (8). Writes into build/scratch/ch2/standins_v2 and assets/."""
import glob,os,sys,numpy as np
from PIL import Image
sys.path[:0]=['tools','tools/imode_art']; import build_imode_extra as X
import pixelate as P
half=P.half
ch=lambda a,y,x,t:a[y*t:y*t+t,x*t:x*t+t]
fixed=turned=0
for f in sorted(glob.glob('assets/imode_chips/mc*.txt')):
    n=os.path.basename(f)[:-4]
    if n in('mc0_0','mc13_0'): continue
    z=list(open(f).read().strip()); a=X.load(f'build/scratch/ch2/and/{n}.dat.png'); i=X.load(f[:-4]+'.png'); dirty=False
    for k,v in enumerate(z):
        if v not in '5678': continue
        y,x=k//16,k%16; p=ch(a,y,x,32)
        if not p.size or (p[...,3]>127).sum()<8: continue
        if v!='8':
            q=ch(i,y,x,16); u=np.abs(p[p[...,3]>127][:,:3].astype(float).mean(0)-q[q[...,3]>127][:,:3].mean(0)).mean() if (q[...,3]>127).any() else 99
            g=lambda s,n:(s.astype(float)[...,:3]*(s[...,3:]>127)).reshape(4,n,4,n,3).mean((1,3))   # 4 x 4 blocks: local colour
            e=np.abs(g(p,8)-g(q,4)).mean(-1); flat=p[p[...,3]>127][:,:3].mean(-1).std()<12 and (p[...,3]>127).all()   # flat ground must join its neighbours without a seam
            if u<=22 and e.mean()<=12 and e.max()<=40 and not (flat and (u>2 or n.startswith('mc50_'))): continue
            z[k]='8'; turned+=1
        g=half(p); m=g[...,3]>0; c=p.astype(float); w=(c[...,3]>127)*1.; b=(c[...,:3]*w[...,None]).reshape(16,2,16,2,3).sum((1,3))/np.maximum(w.reshape(16,2,16,2).sum((1,3)),1)[...,None]
        if m.any() and np.abs(b[m].mean(0)-g[m][:,:3].mean(0)).mean()>10: g[m,:3]=b[m].round()   # one-pixel poles: the blocks' blended colour
        i[y*16:y*16+16,x*16:x*16+16]=g; fixed+=1; dirty=True
    if dirty:
        for d in('assets/imode_chips/','build/scratch/ch2/standins_v2/assets/imode_chips/'):
            if d.startswith('build') or True: Image.fromarray(i).save(d+n+'.png'); open(d+n+'.txt','w').write(''.join(z)+'\n')
print('stand-in chips redone',fixed,'| recoloured chips turned into stand-ins',turned)
