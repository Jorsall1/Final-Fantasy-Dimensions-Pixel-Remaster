"""Odin (mon131) and the Sworddancer (mon161) from real i-mode drawings (2026-12-15). Output: build/scratch/ch2/round4/imode_battle.
131: i-mode 93 (the summoned Odin: rider, spear, sword and pommel are separate pieces) with the sword in his hand, at the places the
Android sheets 93 and 131 give. Only i-mode pixels. 161: i-mode 113 (Nereid) in the Android 161's colours; what 113 does not have
(the sword, the hand that holds it, the bare arm) comes from the Android picture at i-mode size. Label: "ffd-recreation"."""
import sys,os,collections; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, pixelate as P
from PIL import Image
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round4/imode_battle/'
L=lambda f:np.array(Image.open(f).convert('RGBA'))
def comps(a):
    m=a[...,3]>127; lab=np.zeros(m.shape,int); n=0
    for y,x in zip(*np.nonzero(m)):
        if lab[y,x]: continue
        n+=1; st=[(y,x)]; lab[y,x]=n
        while st:
            q=st.pop()
            for dy in(-1,0,1):
                for dx in(-1,0,1):
                    r=(q[0]+dy,q[1]+dx)
                    if 0<=r[0]<m.shape[0] and 0<=r[1]<m.shape[1] and m[r] and not lab[r]: lab[r]=n; st.append(r)
    return lab,n
def put(o,a,mask,dy,dx):
    for y,x in zip(*np.nonzero(mask)):
        Y,X=y+dy,x+dx
        if 0<=Y<o.shape[0] and 0<=X<o.shape[1]: o[Y,X]=a[y,x]
def save(a,n,why): i=PngInfo(); i.add_text('ffd-recreation',why); Image.fromarray(a).save(OUT+n,pnginfo=i)
def odin():
    out={}
    for nm,f,k in(('android','build/mon/mon93_0.dat.png',2),('imode','assets/imode_battle/mon93_0.png',1)):
        a=L(f); m=a[...,3]>127; yy,xx=np.indices(m.shape); body=m&(yy<65*k); sword=m&(yy>=80*k)&(xx<69.5*k); pom=m&(yy>=80*k)&(xx>=69.5*k)
        for order in('sword under','sword over'):
            o=np.zeros((72*k,88*k,4),np.uint8); S=[(sword,-65*k,-35*k),(pom,-65*k,-35*k)]; B=[(body,3*k,10*k)]
            for q in(S+B if order=='sword under' else B+S): put(o,a,*q)
            out[nm,order]=o
    ref=L('build/mon/mon131_0.dat.png').astype(int); e={}
    for order in('sword under','sword over'):
        o=out['android',order].astype(int); e[order]=((np.abs(o[...,:3]-ref[...,:3]).max(-1)>12)&(ref[...,3]>127)|((o[...,3]>127)!=(ref[...,3]>127))).sum()
    b=min(e,key=e.get); print('Odin: Android pixels that differ from the real 131, per order',e,'of',(ref[...,3]>127).sum(),'->',b)
    save(out['imode',b],'mon131_0.png','i-mode monster 93 (Odin) with its own sword in his hand, placed as Android mon131_0.dat; only i-mode pixels'); return out['android',b],out['imode',b]
def dancer():
    A,B=L('build/mon/mon113_0.dat.png'),L('build/mon/mon161_0.dat.png'); i=L('assets/imode_battle/mon113_0.png'); hA,hB=P.half(A),P.half(B,tie='dark'); H,W=hB.shape[:2]
    best=(0,)
    for dy in range(-6,7):
        for dx in range(-4,W-i.shape[1]+5):
            o=np.zeros((H,W,4),np.uint8); put(o,i,i[...,3]>127,dy,dx); s=((np.abs(o[...,:3].astype(int)-hA[...,:3]).max(-1)<48)&(o[...,3]>127)&(hA[...,3]>127)).sum()
            if s>best[0]: best=(s,o,dy,dx)
    _,o,dy,dx=best
    # the same drawing: where the two Android sheets have the same outline and shading order
    a,b=A.astype(int),B.astype(int); ma,mb=A[...,3]>127,B[...,3]>127; votes=collections.defaultdict(collections.Counter)
    same=np.zeros((H,W)); 
    pa=collections.defaultdict(collections.Counter)
    for y,x in zip(*np.nonzero(ma&mb)): pa[tuple(A[y,x,:3])][tuple(B[y,x,:3])]+=1
    ok=np.zeros(ma.shape,bool)
    for y,x in zip(*np.nonzero(ma&mb)):
        c=pa[tuple(A[y,x,:3])]; ok[y,x]=c[tuple(B[y,x,:3])]>=.12*sum(c.values())
    ok|=(~ma&~mb); f=ok.reshape(H,2,W,2).mean((1,3)); f=sum(np.roll(np.roll(np.pad(f,2,mode='edge'),u,0),v,1) for u in(-1,0,1) for v in(-1,0,1))[2:-2,2:-2]/9
    new=f<.62; m=o[...,3]>127
    for y,x in zip(*np.nonzero(m&~new&(hB[...,3]>127))): votes[tuple(o[y,x,:3])][tuple(hB[y,x,:3])]+=1
    r=np.zeros_like(o); use=np.zeros((H,W),int)
    glob={k:c.most_common(1)[0][0] for k,c in votes.items()}
    for y in range(H):
        for x in range(W):
            if new[y,x]: 
                if hB[y,x,3]>127: r[y,x]=hB[y,x]; use[y,x]=2
            elif m[y,x]:
                k=tuple(o[y,x,:3]); loc=collections.Counter()
                for v in range(max(0,y-5),min(H,y+6)):
                    for u in range(max(0,x-5),min(W,x+6)):
                        if not new[v,u] and m[v,u] and tuple(o[v,u,:3])==k and hB[v,u,3]>127: loc[tuple(hB[v,u,:3])]+=1
                r[y,x,:3]=loc.most_common(1)[0][0] if loc and loc.most_common(1)[0][1]>=3 else glob.get(k,k); r[y,x,3]=255; use[y,x]=1
            elif hB[y,x,3]>127 and f[y,x]<.8: r[y,x]=hB[y,x]; use[y,x]=2
    # by hand: 113 wears long gloves. The sword arm comes whole from Android; on the other arm only what is skin or gold there.
    r[:15,29:]=hB[:15,29:]; use[:15,29:]=np.where(hB[:15,29:,3]>127,2,0)
    light=lambda c:int(c[0])>165 and int(c[0])>int(c[2])+25
    for y in range(15,38):
        for x in range(9,32):
            if hB[y,x,3]>127 and r[y,x,3]>127 and light(hB[y,x])!=light(r[y,x]): r[y,x]=hB[y,x]; use[y,x]=2
    print('Sworddancer: 113 placed at',dy,dx,'| i-mode drawing',int((use==1).sum()),'px, from Android',int((use==2).sum()),'px | colours',len(np.unique(r[r[...,3]>127][:,:3],axis=0)))
    save(r,'../not_used/mon161_0.png','i-mode monster 113 (Nereid) in the colours of Android mon161_0.dat; the sword arm and bare arm made from Android'); return hA,o,r,use
if __name__=='__main__':
    os.makedirs(OUT,exist_ok=True); odin(); dancer()
