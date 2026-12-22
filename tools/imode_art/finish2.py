"""Filters the twin chips, makes charas 196 / 197 from i-mode sheets 1 / 79, adds style chips (a separate folder), recounts."""
import glob,os,re,sys,collections,numpy as np
from PIL import Image
sys.path.insert(0,'tools'); sys.path.insert(0,'tools/imode_art'); import build_imode_extra as X, pixelate as P
D='build/scratch/ch2/and/'; S1='build/scratch/ch2/staged/chips/mc'; S2='build/scratch/ch2/staged2/chips/mc'; A0='assets/imode_chips/mc'; ST='build/scratch/ch2/staged2/style_chips/mc'
def ch(f,t): a=X.load(f); return [a[y*t:y*t+t,x*t:x*t+t] for y in range(a.shape[0]//t) for x in range(a.shape[1]//t)]
drop=keep=0
for f in sorted(glob.glob(S2+'*.txt')):
    n=f[len(S2):-4]; z=list(open(f).read().strip()); A=ch(f'{D}mc{n}.dat.png',32); im=Image.open(S2+n+'.png').convert('RGBA'); I=ch(S2+n+'.png',16)
    for i,v in enumerate(z):
        if v!='7': continue
        h=A[i].reshape(16,2,16,2,4).astype(float).mean((1,3)); g=I[i].astype(float); a,b=h[...,3]>127,g[...,3]>127; u=a&b; iou=u.sum()/max((a|b).sum(),1)
        bl=lambda t:(t[...,:3].mean(-1)*(t[...,3]>127)).reshape(4,4,4,4).mean((1,3)).ravel(); p,q=bl(h),bl(g); c=np.corrcoef(p,q)[0,1] if p.std()>5 and q.std()>5 else (1 if abs(p.std()-q.std())<5 else 0)
        if iou<.8 or c<.5 or np.abs(h[u][:,:3].mean(0)-g[u][:,:3].mean(0)).mean()>16: z[i]='0'; drop+=1; im.paste((0,0,0,0),(i%16*16,i//16*16,i%16*16+16,i//16*16+16))
        else: keep+=1
    im.save(S2+n+'.png'); open(f,'w').write(''.join(z)+'\n')
print('twin chips kept',keep,'dropped',drop)
# 197: one colour map from 79 (98% of the pixels); ears: i-mode pixels whose Android spot is empty in 197
C='build/scratch/ch2/staged2/characters/'; i79=X.load(sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_079.png'))[0]); a0,a1=X.load(D+'fldchr79_0.dat.png'),X.load(D+'fldchr197_0.dat.png')
m=(a0[...,3]>127)&(a1[...,3]>127); e0,e1=a0.copy(),a1.copy(); e0[~m]=0; e1[~m]=0; g=X.recolour(i79,e0,e1); st=P.walker(a1)
if g.shape==st.shape:
    near=np.zeros(st.shape[:2],bool); q=st[...,3]>0
    for dy in(-1,0,1):
        for dx in(-1,0,1): near|=np.roll(q,(dy,dx),(0,1))
    g[~near]=0
Image.fromarray(g).save(C+'197_00.png'); print('197',g.shape)
# 196: which cells of chara 1 it repeats
a,b=X.load(D+'fldchr196_0.dat.png'),X.load(D+'fldchr1_0.dat.png'); i1=X.load(sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_001.png'))[0]); o=np.zeros((144,80,4),np.uint8); mp={}
for y in range(6):
    for x in range(5):
        c=a[y*50:y*50+50,x*50:x*50+50]
        if (c[...,3]>127).sum()<60: continue
        s=max((((np.abs(c.astype(int)-b[v*50:v*50+50,w*50:w*50+50]).max(-1)<12).mean(),v,w) for v in range(6) for w in range(5))); mp[(y,x)]=(round(float(s[0]),2),s[1],s[2]); o[y*24:y*24+24,x*16:x*16+16]=i1[s[1]*24:s[1]*24+24,s[2]*16:s[2]*16+16]
Image.fromarray(o).save(C+'196_00.png'); print('196 cells <- chara 1 cells',mp,i1.shape)
# style chips + count
os.makedirs(os.path.dirname(ST),exist_ok=True); R=collections.defaultdict(lambda:[0,0,0,0]); cz={}
def z(p,n):
    if (p,n) not in cz: cz[p,n]=open(p+n+'.txt').read().strip() if os.path.exists(p+n+'.txt') else None
    return cz[p,n]
emp={}; need=collections.defaultdict(set)
def empty(n,i):
    if n not in emp: emp[n]=[(c[...,3]>127).sum()==0 for c in ch(f'{D}mc{n}.dat.png',32)] if os.path.exists(f'{D}mc{n}.dat.png') else []
    return i>=len(emp[n]) or emp[n][i]
for l in open('build/scratch/ch2/maps.txt'):
    t=l.split()
    if t[0]=='map': s=int(t[1]); im=[(t[5],t[6]),(t[7],t[8])]
    elif t[0]=='L' and t[2]!='-':
        for k in range(0,len(t[2]),4):
            c=int(t[2][k:k+4],16)
            if not c or c>>8>1: continue
            n='_'.join(im[c>>8]); i=c&255
            if empty(n,i): continue
            o,w,x=z(A0,n),z(S1,n) or z(A0,n),z(S2,n) or z(S1,n) or z(A0,n); R[s][0]+=1; R[s][1]+=not o or o[i]=='0'; R[s][2]+=not w or w[i]=='0'; q=not x or x[i]=='0'; R[s][3]+=q
            if q: need[n].add(i)
T=[sum(v[j] for v in R.values()) for j in range(4)]
for s,v in sorted(R.items())+[('all',T)]: print(s,'tiles missing: at first %.1f%%, before today %.1f%%, now %.1f%%'%tuple(100*v[j]/v[0] for j in(1,2,3)))
for n,ids in need.items():
    b=next((p for p in(S2,S1,A0) if z(p,n)),None); o=Image.open(b+n+'.png').convert('RGBA') if b else Image.new('RGBA',(256,256)); t=list(z(b,n)) if b else ['0']*256; cs=ch(f'{D}mc{n}.dat.png',32)
    for i in ids: o.paste(Image.fromarray(P.half(cs[i])),(i%16*16,i//16*16)); t[i]='8'
    o.save(ST+n+'.png'); open(ST+n+'.txt','w').write(''.join(t)+'\n')
print('style chips',sum(map(len,need.values())),'in',len(need),'sheets')
