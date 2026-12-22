"""Recoloured copies of real i-mode sheets for the characters no dump has (user 2026-12-15: recolour where we can). The originals are only
read. recolour(n, base): every pose of `base` in the approved colours of character n (redraw.py): each i-mode colour, per zone (head / body /
legs) and per pose row, takes the approved colour that the Android picture shows most at the same places, with light stays light."""
import sys,glob,collections; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, pixelate as P, redraw as R
from PIL import Image
hx=lambda h:np.array([int(h[i:i+2],16) for i in(0,2,4)])
def real(n):
    g=sorted(glob.glob(f'assets/imode/*/sp/field_sprites/z11_{n:03d}.png'),key=lambda p:-np.prod(Image.open(p).size)); a=np.array(Image.open(g[0]).convert('RGBA')); o=np.zeros((144,80,4),np.uint8); o[:a.shape[0],:a.shape[1]]=a[:144,:80]; return o
def android(n):
    a=np.array(Image.open(f'build/scratch/ch2/and/fldchr{n}_0.dat.png').convert('RGBA')); o={}
    for y in range(6):
        for x in range(5):
            q=a[y*50:y*50+50,x*50:x*50+50]
            if (q[...,3]>127).sum()>60: o[y,x]=P.half(q,tie='dark')
    return o
def align(t,c):
    """the halved Android pose t (25 x 25) laid over the 16 x 24 cell c"""
    m=c[...,3]>127; best=(-1,)
    for dy in range(-2,3):
        for dx in range(1,9):
            o=np.zeros((24,16,4),np.uint8); s=t[max(dy,0):max(dy,0)+24,dx:dx+16]; o[max(-dy,0):max(-dy,0)+min(s.shape[0],24-max(-dy,0)),:s.shape[1]]=s[:24-max(-dy,0)]
            k=((o[...,3]>127)&m).sum()/((o[...,3]>127)|m).sum()
            if k>best[0]: best=(k,o)
    return best[1]
ZONE=lambda y:0 if y<12 else 1 if y<19 else 2
# the approved colours (letters of redraw.py) each zone may use: head, body, legs; hair too below the head in back and side views (ponytails)
USE={183:('BbcewuonmL','gGdpPvonml','gGdpPv','Bbc'),190:('1234wioOlmn','gGdpPvoO','gGdpPv','13'),189:('1234wi','oOgGa','xXyY',''),197:('bcdwe','WLuna','yYn',''),
     207:('1234w','WYyon','WYyon',''),171:('aADgGwe','gGznNb','gGzbBu','aA')}
# the i-mode skin colours, light / middle / dark
SKIN={**{c:0 for c in('f2bc95','f2bd99','f6c4a9','fec7a3','fbc8a7','e6cbb8','fbd1b7','efbc9a','f2bd94')},**{c:1 for c in('eda486','eba582','e69b69','cdb09b','dba070','f09d83','e6a57d','db9a6b','da9a6b','d79f70','edab8d')},
      **{c:2 for c in('aa8a75','c07763','c3785f','b77456','d47e64','c47e69','a87644','ad7246','cd7761','aa774b')}}
# the hair colours of the real sheets whose sleeves reach the head in some poses: nothing else there may become hair
HAIR={29:{'165198','2b66ad','0d4484','043168'},75:set()}
def allowed(n,k,y,base=None,src=None):
    """the colours for pose k, row y"""
    if n not in USE: return None
    h,b,l,tail=USE[n]
    if n==183 and k[0]==1: b='gGdp'
    if n==197 and k==(0,3): b='WLn'
    if n==190 and k[0]==1: b='gGd'
    if n==190 and k[0]==2 and k!=(2,3): b='gGoO' if y<15 else 'gG'
    if k==(0,3): u=b+l if y<11 else h+b
    elif k[0]==5: u=h+b+l
    else: u=(h,b,l)[ZONE(y)]+(tail if k[0]>=1 and y>=12 else '')
    if base in HAIR and src not in HAIR[base]: u=''.join(c for c in u if c not in {183:'Bbce',190:'1234'}.get(n,''))+(b if ZONE(y)==0 and k[0]!=5 and n in(183,190) else '')
    C=R.C[n][0]; return {tuple(hx(C[c])) for c in u if c in C}
def recolour(n,base,poses=None,zone=ZONE):
    b=real(base); A=android(n); pal=[hx(v) for v in dict.fromkeys(R.C[n][0].values())]; PL=np.array(pal); V=collections.defaultdict(lambda:np.zeros(len(PL))); fit={}
    if (5,0) in A: A[5,2]=A.pop((5,1)) if (5,1) in A else A[5,0]; A[5,1]=A[5,0]
    cells=[k for k in A if (b[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+16,3]>127).sum()>(20 if k[0]==5 else 90) and (poses is None or k in poses)]
    for k in cells:
        c=b[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+16]; t=align(A[k],c); fit[k]=t
        for y,x in zip(*np.nonzero(c[...,3]>127)):
            if t[y,x,3]<128 or t[y,x,:3].astype(int).sum()<90: continue
            V[min(k[0],3),zone(y),tuple(c[y,x,:3])][np.abs(PL-t[y,x,:3]).sum(1).argmin()]+=1
    out=np.zeros((144,80,4),np.uint8); L=PL.sum(1)
    for k in cells:
        c=b[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+16]; o=c.copy()
        for y,x in zip(*np.nonzero(c[...,3]>127)):
            p=tuple(c[y,x,:3])
            if sum(map(int,p))<60: o[y,x,:3]=(16,16,16); continue
            i=SKIN.get('%02x%02x%02x'%p); pc=R.C[n][0]
            if i is not None and 's' in pc: o[y,x,:3]=hx(pc['stq'[i]] if 'stq'[i] in pc else pc['t']); continue
            if min(p)>225 and zone(y)==0 and k[0]!=1 and 'w' in pc: o[y,x,:3]=hx(pc['w']); continue
            v=V[min(k[0],3),zone(y),p].copy(); w=v+.5*sum(V[r,zone(y),p] for r in range(4))
            if w.sum()==0: w=1./(1+np.abs(PL-c[y,x,:3]).sum(1))
            w=w/w.max()-np.abs(L-sum(map(int,p)))/765*.9; u=allowed(n,k,y,base,'%02x%02x%02x'%p)
            if u: w=np.where([tuple(q) in u for q in PL],w,-9)
            o[y,x,:3]=PL[w.argmax()]
        out[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+16]=o
    return out,b,A,cells
def shaded(n,base,**k):
    """recolour(), with the shading of the i-mode drawing kept: colours that landed on one approved colour are spread by their brightness"""
    out,b,A,cells=recolour(n,base,**k); g=collections.defaultdict(collections.Counter)
    for c in cells:
        for y in range(24):
            for x in range(16):
                Y,X=c[0]*24+y,c[1]*16+x
                if b[Y,X,3]>127 and out[Y,X,:3].sum()>48: g[min(c[0],3),ZONE(y),tuple(out[Y,X,:3])][tuple(b[Y,X,:3])]+=1
    r=out.copy()
    for c in cells:
        for y in range(24):
            for x in range(16):
                Y,X=c[0]*24+y,c[1]*16+x
                if b[Y,X,3]<128 or out[Y,X,:3].sum()<=48: continue
                q=g[min(c[0],3),ZONE(y),tuple(out[Y,X,:3])]
                if len(q)<2 or '%02x%02x%02x'%tuple(b[Y,X,:3]) in SKIN: continue
                l=lambda p:.3*p[0]+.59*p[1]+.11*p[2]; m=sum(l(p)*v for p,v in q.items())/sum(q.values()); f=min(1.2,max(.82 if out[Y,X,:3].sum()>600 else .66,(l(b[Y,X])/max(m,1))**.75)); f=round(f*8)/8
                r[Y,X,:3]=np.clip(out[Y,X,:3].astype(float)*f,0,255).astype(np.uint8)
    return r,b,A,cells
FRONT=[(0,1),(0,2),(0,4),(1,4),(2,3)]
def cell(a,k): return a[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+16]
def step(front,base,rec,k,rows=range(24)):
    """the approved front with only what the real sheet changes between its front (0,0) and pose k"""
    o=front.copy(); a,b,r=cell(base,(0,0)),cell(base,k),cell(rec,k)
    for y in rows:
        for x in range(16):
            if (a[y,x]!=b[y,x]).any(): o[y,x]=r[y,x] if b[y,x,3]>127 else 0
    return tidy(o)
def tidy(o):
    '''no loose pixels: pieces of fewer than 6 pixels go'''
    m=o[...,3]>127; lab=np.zeros(m.shape,int); n=0
    for y,x in zip(*np.nonzero(m)):
        if lab[y,x]: continue
        n+=1; st=[(y,x)]; lab[y,x]=n; P=[]
        while st:
            q=st.pop(); P.append(q)
            for a in(-1,0,1):
                for b in(-1,0,1):
                    r=(q[0]+a,q[1]+b)
                    if 0<=r[0]<24 and 0<=r[1]<16 and m[r] and not lab[r]: lab[r]=n; st.append(r)
        if len(P)<6:
            for q in P: o[q]=0
    return o
# number: front steps and waves after, closed eyes after, everything else after
PLAN={183:(75,29,29),189:(50,None,50),190:(75,50,50),197:(79,79,79),207:(76,16,76),171:(17,17,17)}
def outline(c):
    """a black edge where a colour touches the see-through part after something was taken away"""
    o=c.copy(); m=c[...,3]>127
    for y,x in zip(*np.nonzero(m)):
        if c[y,x,:3].astype(int).sum()>60 and any(not(0<=y+a<24 and 0<=x+b<16) or not m[y+a,x+b] for a,b in((0,1),(0,-1))): o[y,x,:3]=16
    return o
def build(n):
    f=R.draw(n); st,ey,al=PLAN[n]; need=list(android(n)); need+=[(5,2)] if (5,1) in need else []; o=np.zeros((144,80,4),np.uint8); S={b:shaded(n,b) for b in{st,ey,al}-{None}}; src={}
    for k in need:
        if k==(0,0): c=f; w='front'
        elif k in FRONT:
            b=ey if k==(2,3) else st; B=S[b][1]
            if (cell(B,k)[...,3]>127).sum()<90: b=al; B=S[b][1]
            if (cell(B,k)[...,3]>127).sum()<90: src[k]='MISSING'; continue
            c=step(f,B,S[b][0],k,range(6,12) if k==(2,3) else range(12,24) if k in((0,1),(0,2)) else range(24)); w=b
        else:
            if (cell(S[al][1],k)[...,3]>127).sum()<(20 if k[0]==5 else 60): src[k]='MISSING'; continue
            c=cell(S[al][0],k).copy(); w=al
            if n==197 and k[0]==1:                    # human ears
                c[7:13,:2]=0; c[7:13,14:]=0; c=outline(c)
            if n==189:                                 # his ponytail
                P=[(y,x) for y in range(8,15) for x in(7,8)] if k[0]==1 else [(8,12),(9,12),(9,13),(10,13),(11,13),(12,13)]
                for y,x in P: c[y,x]=[0xd4,0x58,0x56,255] if (y+x)%3 else [0xb5,0x45,0x4d,255]
                for y,x in P:
                    for d in(-1,1):
                        if 0<=x+d<16 and (y,x+d) not in P: c[y,x+d]=[0x68,0x24,0x24,255] if k[0]==1 else [16,16,16,255]
            if n==171 and k[0] in(1,2):               # the turban's gold band
                for x in range(16):
                    if c[6,x,3]>127 and c[6,x,:3].astype(int).sum()>60 and abs(int(c[6,x,0])-int(c[6,x,2]))<40: c[6,x,:3]=(0xb4,0xa4,0x5f)
        o[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+16]=c; src[k]=w
    return o,src
if __name__=='__main__':
    for n in PLAN: o,s=build(n); Image.fromarray(o).save(R.OUT+f'{n}_00.png'); print(n,len(s),'poses; missing',[k for k,v in s.items() if v=='MISSING'])
