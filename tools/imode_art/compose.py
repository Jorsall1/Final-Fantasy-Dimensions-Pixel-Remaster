import sys,glob,os,re,numpy as np
sys.path[:0]=['tools','tools/imode_art']; import build_imode_extra as X, hybrid as H, pixelate as P
from PIL import Image,ImageDraw
AN=lambda n:X.load(f'{H.D}{n}_0.dat.png')
def IM(n): return X.load(sorted(glob.glob(f'assets/imode/*/sp/field_sprites/z11_{n:03d}.png'),key=lambda f:-Image.open(f).height)[0])
def half(ok): return ok.reshape(25,2,25,2).mean((1,3))[1:25]
def partmap(R,M,part):
    s=np.zeros_like(R); d=np.zeros_like(M)
    for y in range(3):
        for x in range(3):
            a=H.cell(M,y,x); r=np.nonzero((a[...,3]>127).any(1))[0]
            if not len(r): continue
            c=y*50+r[0]+int((r[-1]-r[0])*.56); q=slice(y*50,c) if part=='head' else slice(c,y*50+50); z=slice(x*50,x*50+50); s[q,z]=R[q,z]; d[q,z]=M[q,z]
    return H.cmap(s,d)[0]
def posmap(I,R,M,part,fall):
    v={}
    for y in range(3):
        for x in range(3):
            m,r=H.cell(M,y,x),H.cell(R,y,x)
            if (y+1)*24>I.shape[0] or (m[...,3]>127).sum()<60 or (r[...,3]>127).sum()<60: continue
            i=I[y*24:y*24+24,x*16:x*16+16]; hr=P.half(r)[1:25]; hm=np.where(m[...,3:]>127,m,0)[:50,:50].astype(float).reshape(25,2,25,2,4); w=hm[...,3:]/255; n=w.sum((1,3)); hm=((hm*w).sum((1,3))/np.maximum(n,1e-6))[1:25]; op=n[1:25,:,0]>=3
            q=slice(0,13) if part=='head' else slice(13,24); best=max((4,5),key=lambda l:((hr[q,l:l+16,3]>0)&(i[q,:,3]>127)&(np.abs(hr[q,l:l+16,:3].astype(int)-i[q,:,:3]).max(-1)<60)).sum())
            for a in range(*q.indices(24)):
                for c in range(16):
                    if i[a,c,3]>127 and op[a,c+best] and hr[a,c+best,3] and np.abs(hr[a,c+best,:3].astype(int)-i[a,c,:3]).max()<45: v.setdefault(tuple(i[a,c,:3].tolist()),[]).append(hm[a,c+best,:3])
    o={}
    for c,l in v.items():
        l=np.array(l)
        if len(l)<4: continue
        d=np.abs(l[:,None]-l[None]).sum(-1); o[c]=np.median(l[d[np.argmax((d<45).sum(1))]<45],0)
    return o
def paint(i,pm,mp):
    o=H.apply(i,mp); m=i[...,3]>127
    for c,t in pm.items():
        if sum(c)>120 and min(c)<225: o[m&(i[...,:3]==c).all(-1),:3]=t
    return o
def compose(k,h,b):
    M,RH,RB,IH,IB=AN(k),AN(h),AN(b),IM(h),IM(b); mh,mb=partmap(RH,M,'head'),partmap(RB,M,'body'); o=np.zeros((144,80,4),np.uint8); info=[]; ph,pb=posmap(IH,RH,M,'head',mh),posmap(IB,RB,M,'body',mb)
    for y in range(6):
        for x in range(5):
            m=H.cell(M,y,x)
            if (m[...,3]>127).sum()<60: continue
            w=32 if (y,x)==(5,0) else 16; get=lambda I:I[y*24:y*24+24,x*16:x*16+w] if (y+1)*24<=I.shape[0] and x*16+w<=I.shape[1] else None
            a,c=get(IH),get(IB)
            if a is None or c is None or (a[...,3]>127).sum()<40 or (c[...,3]>127).sum()<40: info.append(((y,x),'own')); l=5 if w==16 else 0; own=P.half(m)[1:25,l:l+w]; o[y*24:y*24+24,x*16:x*16+own.shape[1]]=own; continue
            def ok(R,mp):
                r=H.cell(R,y,x); u=(r[...,3]>127)&(m[...,3]>127); g=np.zeros(u.shape,bool)
                for i,j in zip(*np.nonzero(u)):
                    t=mp.get(tuple(r[i,j,:3].tolist())); g[i,j]=t is not None and max(abs(int(p)-int(q)) for p,q in zip(t,m[i,j,:3]))<=24
                return half(g.astype(float)-((r[...,3]>127)!=(m[...,3]>127)))
            e,f=ok(RH,mh),ok(RB,mb); ih,ib=paint(a,ph,mh),paint(c,pb,mb)
            if w==16:
                E,F=e.sum(1),f.sum(1); cut=max(range(8,19),key=lambda q:E[:q].sum()+F[q:].sum()); cut=12 if x==4 else cut
                if (y,x)==(0,3) and k!=207:  # the bow: head at the bottom
                    cut=max(range(8,20),key=lambda q:F[:q].sum()+E[q:].sum()); r=np.where(np.arange(24)[:,None,None]<cut,ib,ih)
                else: r=np.where(np.arange(24)[:,None,None]<cut,ih,ib)
            else:
                E,F=e.sum(0),f.sum(0); cut,side=max(((q,s) for q in range(6,20) for s in(0,1)),key=lambda t:(E[:t[0]].sum()+F[t[0]:].sum()) if t[1]==0 else (F[:t[0]].sum()+E[t[0]:].sum())); n=np.arange(32)[None,:,None]<int(cut*32/25)+3; r=np.where(n if side==0 else ~n,ih,ib)
            info.append(((y,x),cut)); t=o[y*24:y*24+24,x*16:x*16+w]; o[y*24:y*24+24,x*16:x*16+w]=np.where(r[...,3:]>127,r,t)
    if k==197:  # the elf's ears: the tips go, the outline closes at the hair
        dark=np.array([17,17,17,255],np.uint8)
        for y in(0,1):
            for x in range(3):
                t=o[y*24:y*24+24,x*16:x*16+16]
                for a in range(5,14):
                    for s in((0,1,2),(15,14,13)):
                        t[a,s[0]]=t[a,s[1]]=0
                        if t[a,s[2],3]: t[a,s[2]]=dark
        for y in(0,1):  # the wave: the front stand with its own raised arm
            own=P.half(H.cell(M,y,4))[1:25,5:21]; f=o[0:24,0:16].copy(); f[4:17,0:5]=np.where(own[4:17,0:5,3:]>0,own[4:17,0:5],f[4:17,0:5]); o[y*24:y*24+24,64:80]=f
    if k==189:  # the ponytail: own hair pixels over the collar and back
        for x in range(3):
            own=P.half(H.cell(M,1,x))[1:25,5:21]; t=o[24:48,x*16:x*16+16]
            for a in range(12,19):
                for c in range(5,11):
                    q=own[a,c].astype(int)
                    if q[3] and q[0]>q[1]+50 and q[0]>q[2]+40 and q[1]<110: t[a,c]=own[a,c]
    print(k,'head',h,'body',b,[i for i in info if i[1]=='own']); return o
if __name__=='__main__':
    os.makedirs('build/scratch/ch2/composed',exist_ok=True); J=((183,29,75),(190,29,75),(189,50,83),(207,16,181),(197,79,79)); S=Image.new('RGB',(1300,len(J)*200),(60,90,90)); d=ImageDraw.Draw(S)
    for n,(k,h,b) in enumerate(J):
        o=compose(k,h,b); Image.fromarray(o).save(f'build/scratch/ch2/composed/{k}_{h}_{b}.png'); M=AN(k); p=0; d.text((0,n*200),f'{k}: head {h} body {b}',fill='white')
        for (y,x) in((0,0),(1,0),(2,0),(2,1),(0,3),(0,4),(1,4),(3,0),(4,0)):
            z=Image.fromarray(M[y*50:y*50+50,x*50:x*50+50]); S.paste(z,(p+10,n*200+12),z); z=Image.fromarray(o[y*24:y*24+24,x*16:x*16+16]).resize((80,120),0); S.paste(z,(p,n*200+66),z); p+=100
        z=Image.fromarray(M[250:300,0:50]); S.paste(z,(p+20,n*200+12),z); z=Image.fromarray(o[120:144,0:32]).resize((160,120),0); S.paste(z,(p,n*200+66),z)
    S.save('build/scratch/ch2/composed.png')
