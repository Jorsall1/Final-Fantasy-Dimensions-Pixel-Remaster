"""Helpers for effects_new.py (cutting, pixel-art resizing, placing). The layouts in here are NOT used (user 2026-12-15). 23 spell effects from real i-mode effect drawings only (user 2026-12-15: "only use the recolored ones, not the generated ones"): nothing is drawn or made from
Android's art; 98, 100, 120 and 125 cannot be made that way and stay Android. Copies are cut up, recoloured after Android's sheet and placed where Android's frames are, on
sheets of half Android's size. Pieces of another size go through Scale2x (three times) and back down, so the pixels keep the size of the rest. Output build/scratch/ch2/round7/effects/efcimg2_N_P.png, label ffd-recreation. usage: effects.py [PICTURE_PREFIX]"""
import sys,glob,os,re,numpy as np
sys.path.insert(0,'tools/imode_art')
import reuse as R
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
D='build/scratch/ch2/and/'; OUT='build/scratch/ch2/round7/effects/'
S=lambda n,x0,y0,x1,y1:np.array(R.src(n+'_00').crop((x0,y0,x1,y1)))
def trim(a): y,x=np.nonzero(a[...,3]); return a[y.min():y.max()+1,x.min():x.max()+1]
def epx(a):
    p=np.pad(a,((1,1),(1,1),(0,0))); c=p[1:-1,1:-1]; u,d,l,r=p[:-2,1:-1],p[2:,1:-1],p[1:-1,:-2],p[1:-1,2:]; e=lambda x,y:(x==y).all(-1); o=np.repeat(np.repeat(a,2,0),2,1)
    for (yy,xx),(s,t,v,w) in {(0,0):(u,l,r,d),(0,1):(u,r,l,d),(1,0):(d,l,r,u),(1,1):(d,r,l,u)}.items():
        m=e(s,t)&~e(s,v)&~e(t,w); q=o[yy::2,xx::2]; q[m]=s[m]
    return o
def big(a): return epx(epx(epx(a)))
def size(a,w,h):
    if a.shape[:2]==(h,w): return a
    b=big(a); y=((np.arange(h)+.5)*b.shape[0]/h).astype(int); x=((np.arange(w)+.5)*b.shape[1]/w).astype(int); return b[y][:,x]
def thin(a,w,h):
    """smaller without losing lines: a pixel stays if any of its pixels was there, in the darkest shade"""
    H,W=a.shape[:2]; o=np.zeros((h,w,4),np.uint8)
    for y,x in zip(*np.nonzero(a[...,3])):
        Y,X=y*h//H,x*w//W
        if o[Y,X,3]==0 or R.lum(a[y,x,:3].astype(float))<R.lum(o[Y,X,:3].astype(float)): o[Y,X]=a[y,x]
    return o
def rot(a,deg): return trim(np.array(Image.fromarray(big(np.pad(a,((3,3),(3,3),(0,0))))).rotate(deg,0,expand=True))[4::8,4::8])
fx=lambda a:a[:,::-1]; fy=lambda a:a[::-1]
def put(o,p,x,y):
    H,W=o.shape[:2]; h,w=p.shape[:2]; q=p[max(0,-y):H-y,max(0,-x):W-x]; t=o[max(0,y):y+h,max(0,x):x+w]; m=q[...,3]>0; t[m]=q[m]
def fit(o,p,x,y,w,h,keep=False):
    """piece p into the box; keep = its own proportions, centred. Within 2 pixels it stays as drawn"""
    p=trim(p); H,W=p.shape[:2]
    if abs(W-w)<=2 and abs(H-h)<=2: nw,nh=W,H
    elif keep: z=min(w/W,h/H); nw,nh=max(1,round(W*z)),max(1,round(H*z))
    else: nw,nh=w,h
    put(o,size(p,nw,nh),x+(w-nw)//2,y+(h-nh)//2)
def only(a,k):
    """the k darkest shades left"""
    c=sorted({tuple(v) for v in a[a[...,3]>0][:,:3].tolist()},key=lambda v:R.lum(np.array(v,float)))[:k]; o=a.copy(); o[~np.array([[tuple(v[:3].tolist()) in c for v in r] for r in a])]=0; return o
def darker(a,n):
    """every shade n steps down its own ramp"""
    c=sorted({tuple(v) for v in a[a[...,3]>0][:,:3].tolist()},key=lambda v:R.lum(np.array(v,float))); o=a.copy()
    for y,x in zip(*np.nonzero(a[...,3])): o[y,x,:3]=c[max(0,c.index(tuple(a[y,x,:3].tolist()))-n)]
    return o
def mirror(h): return np.concatenate([fy(h),h])                               # a half ball of i-mode -> the whole one
E={}
def eff(k,src): return lambda f:E.__setitem__(k,(f,src))
# --- recolours
@eff(108,'2_019')
def _(o):
    c='g2_019'; lens=S(c,0,0,8,3); fit(o,S(c,0,7,7,21),1,2,7,20); fit(o,S(c,21,12,33,21),9,5,14,10); fit(o,S(c,21,0,33,11),25,3,13,12); fit(o,S(c,9,0,20,11),42,3,12,12)
    fit(o,S(c,8,12,20,21),9,19,13,9); fit(o,lens,27,18,10,4); fit(o,S(c,9,5,20,11),41,17,14,5)
    fit(o,S(c,9,5,20,11),1,36,54,8)                                             # the wide ring: i-mode's own ripple, wider
@eff(136,'2_006')
def _(o):
    c='g2_006'; a,b,k,d,e=S(c,0,0,20,13),S(c,20,0,44,21),S(c,0,20,21,33),S(c,26,21,44,44),S(c,0,33,22,44)
    fit(o,a,0,3,16,11); fit(o,a,20,4,17,15); fit(o,b,42,3,22,25); fit(o,d,68,1,17,22); fit(o,d,1,21,14,23); fit(o,k,19,28,11,15); fit(o,k,37,32,16,15); fit(o,e,68,29,15,6); fit(o,S(c,11,36,22,44),61,41,7,6)
@eff(109,'2_052')
def _(o):
    c='g2_052'; f1,f2,f3=S(c,0,0,34,20),S(c,0,21,30,40),S(c,52,37,78,59); A,C,Z=S(c,24,39,51,60),S(c,0,40,23,60),S(c,59,0,80,16)
    fit(o,fx(f1),5,2,54,28); fit(o,fy(fx(f1)),5,33,55,30); fit(o,fx(f2),7,65,53,30); fit(o,A,65,1,31,30); fit(o,np.rot90(A),99,3,33,33); fit(o,C,67,43,34,33); fit(o,np.rot90(C),106,43,36,35); fit(o,Z,138,4,37,34)
def bolt(o,pieces,x,y,w,h):
    t=np.zeros((96,110,4),np.uint8)
    for p,dx,dy in pieces: put(t,p,dx,dy)
    t=trim(t); H=len(t)
    for y_ in range(7):                                                          # the ends run to a point, as Android's
        for q in(y_,H-1-y_):
            v=np.nonzero(t[q,:,3])[0]; c=(v.min()+v.max())/2; e=(v.max()-v.min()+1)/2*(y_+1)/8; t[q,np.abs(np.arange(t.shape[1])-c)>max(e,.6)]=0
    fit(o,t,x,y,w,h)
@eff(121,'2_013')
def _(o):
    c='g2_013'; bolt(o,[(S(c,32,0,74,48),32,0),(S(c,0,0,31,48),31,48)],2,2,51,155); bolt(o,[(S(c,16,48,31,96),16,0),(S(c,0,48,16,96),15,48)],59,1,27,158); bolt(o,[(S(c,42,48,60,96),42,0),(S(c,32,48,42,96),47,48)],91,0,18,158)
    ring,ball=mirror(S(c,0,128,33,143)),mirror(S(c,34,128,61,143)); fit(o,darker(ring,2),114,1,28,28); fit(o,ring,114,33,28,28); fit(o,ball,114,65,28,28); fit(o,darker(ring,2),2,163,60,17)
def burst(o):
    c='g2_033'; F=[S(c,0,0,30,30),S(c,31,0,62,31),S(c,62,0,96,33),S(c,0,31,34,66),S(c,35,32,71,66),S(c,72,33,111,71)]
    for p,b in zip(F,((1,5,54,51),(56,3,56,54),(113,3,55,53),(173,5,47,52),(228,7,45,50),(290,8,46,46))): fit(o,p,*b)
    h=S('g2_058',0,0,42,5); fit(o,h,0,67,230,9)
E[122]=E[110]=(burst,'2_033, 2_058')
@eff(139,'2_003')
def _(o):
    c='g2_003'; a,b,z=S(c,0,0,10,11),S(c,11,0,25,15),S(c,25,0,40,16)
    for j,p in enumerate((darker(a,1),a,b,darker(b,1),z,darker(z,2))): fit(o,p,j*16+2,1,13,13)
@eff(142,'2_005')
def _(o):
    c='g2_005'; s=S(c,28,20,52,23); fit(o,S(c,0,0,45,8),1,3,44,9); fit(o,S(c,0,9,33,20),1,18,27,11); fit(o,fx(S(c,0,20,30,31)),32,19,24,11); fit(o,s,1,33,29,5); fit(o,darker(s,1),1,42,20,3); fit(o,darker(s,1),28,43,13,2)
@eff(135,'2_008, 2_003')
def _(o):
    s=S('g2_008',0,0,24,14); c='g2_003'; a,b,z=S(c,0,0,10,11),S(c,11,0,25,15),S(c,25,0,40,16)
    for deg,b4 in((0,(1,1,28,14)),(14,(33,3,21,17)),(14,(1,18,21,19)),(26,(27,25,18,22)),(36,(1,44,12,25)),(48,(17,45,6,23))): fit(o,rot(s,deg) if deg else s,*b4)
    fit(o,fx(rot(s,48)),49,24,5,24); t=darker(s,2); fit(o,fx(rot(t,36)),29,53,9,16); fit(o,fx(rot(t,0)),45,53,7,6)
    fit(o,b,0,75,22,27); m=o[75:102,0:22]; fit(o,a,5,82,13,13); fit(o,b,24,75,22,27); fit(o,darker(b,1),48,75,22,27); fit(o,z,0,106,22,27); fit(o,darker(z,2),24,106,22,27)
@eff(116,'2_069, 2_070')
def _(o): fit(o,rot(S('g2_069',0,0,31,31),45),2,2,12,45,True); fit(o,S('g2_069',32,0,44,45),19,2,11,45,True); fit(o,S('g2_070',31,0,45,46),34,2,11,44,True)
@eff(114,'2_065, 2_067, 2_068, 2_088')
def _(o):
    def flat(a,out,light=True):                                                  # Android tints these white: one light shade, the outline darker or gone
        a=a.copy(); c=sorted({tuple(v) for v in a[a[...,3]>0][:,:3].tolist()},key=lambda v:R.lum(np.array(v,float))); e=(a[...,:3]==c[0]).all(-1)&(a[...,3]>0); m=a[...,3]>0; a[m]=(188,188,188,255)
        if out: a[e]=(104,104,104,255)
        elif light: a[e]=0
        return trim(a)
    fit(o,flat(S('g2_067',0,0,16,17),1),2,2,20,20); fit(o,flat(S('g2_065',37,0,49,13),1),25,1,21,21); fit(o,flat(S('g2_068',18,0,30,17),0),51,1,19,22); fit(o,flat(S('g2_088',0,0,24,20),0,False),0,24,23,20); fit(o,flat(S('g2_068',0,1,18,17),0),25,26,23,21)
# --- built from pieces
@eff(115,'2_075')
def _(o):
    c='g2_075'; a,b,l,r,s=S(c,10,32,20,44),S(c,20,32,32,44),S(c,0,32,10,41),S(c,32,32,40,40),S(c,39,32,45,37)
    for p,x,y in((a,19,1),(b,25,2),(l,12,6),(b,17,8),(a,29,8),(l,5,13),(a,12,14),(b,21,13),(r,34,14),(fx(l),33,19),(b,8,18),(a,27,19),(b,16,19),(s,3,23),(fx(s),40,24),(s,23,26)): put(o,p,x,y)
@eff(145,'2_028, 2_044')
def _(o):
    a,b,t=S('g2_028',0,0,8,15),S('g2_028',8,0,16,8),S('g2_028',8,8,16,15); u=S('g2_044',0,0,12,18); fit(o,fx(rot(a,62)),5,5,29,16); fit(o,rot(a,-18),43,1,19,45); fit(o,a,8,28,26,40); fit(o,t,42,52,11,7)
@eff(107,'2_021')
def _(o):
    import real_objects as O
    fit(o,O.bubble(12),1,1,22,22)
@eff(143,'2_023')
def _(o): fit(o,S('g2_023',16,0,21,18),3,1,10,54)
@eff(112,'2_058')
def _(o): h=S('g2_058',0,20,60,29); h[:5,:30]=0; fit(o,np.concatenate([h,fy(h)[1:]]),1,1,61,22); fit(o,S('g2_058',0,0,42,5),20,26,41,5)
@eff(138,'2_002')
def _(o):
    a,t=S('g2_002',0,0,6,14),S('g2_002',39,44,43,60)
    for x,y,h,p in((3,2,14,a),(11,3,21,a),(18,4,28,a),(27,4,31,fy(a)),(3,19,19,fy(t))): fit(o,p,x-(h>25),y,2+(h>25),h)
@eff(144,'2_056')
def _(o):
    c='g2_056'; a,b,z=S(c,30,8,56,33),S(c,0,33,63,62),S(c,0,62,69,99)
    for p,(x,y,w,h) in((a,(7,5,18,7)),(a,(8,21,24,9)),(a,(7,36,28,10)),(b,(45,35,43,12)),(b,(43,13,61,15)),(b,(13,51,68,18)),(z,(13,76,68,18)),(z,(11,98,69,19))):
        p=trim(p); p=thin(p,p.shape[1],h) if h<p.shape[0] else p; p=thin(p,w,h) if w<p.shape[1] else size(p,w,h); put(o,p,x,y)
@eff(146,'2_056, 2_023')
def _(o): fit(o,S('g2_056',0,62,69,99),8,4,151,95); fit(o,S('g2_023',16,0,21,18),162,14,12,36)
@eff(105,'2_016')
def _(o):
    c='g2_016'; a,r,z=S(c,0,0,40,36),S(c,0,38,36,73),S(c,39,34,73,71)
    m=a.copy(); R0=size(trim(r),40,36); k=R0[...,3]>0; m[k]=darker(R0,1)[k]
    for j,p in enumerate((a,m,S(c,40,0,74,33),r,z)): fit(o,p,j*64+2,1,61,54)
@eff(123,'2_014')
def _(o):
    c='g2_014'; A=S(c,0,0,15,32); B=S(c,18,0,32,32); C=S(c,33,0,47,32); fit(o,rot(A,-12),14,5,20,34); fit(o,rot(B,14),5,30,24,42); fit(o,rot(C,80),20,58,44,17); fit(o,rot(B,-16),56,17,18,50)
def beam(o,bx):
    fit(o,S('g2_020',0,0,13,13),*bx); b=size(trim(S('g2_032',11,0,18,24)),14,48); put(o,b[:18],49,0); o[18:116,49:63]=b[30:31]; put(o,fy(b[:18]),49,116)
E[133]=(lambda o:beam(o,(3,3,34,34)),'2_020, 2_032'); E[134]=(lambda o:beam(o,(6,6,28,28)),'2_020, 2_032')
def make(k):
    F=[]
    for p in sorted(glob.glob(f'{D}efcimg2_{k}_*.png')):
        a=Image.open(p).convert('RGBA'); o=np.zeros((a.height//2,a.width//2,4),np.uint8); f,s=E[k]; f(o); 
        if k==146: m=o[...,3]>0; m[:,158:]=False; o[m,:3]=255-o[m,:3]                                # the middle of the crack glows: shades the other way round
        if k in(114,116): r=o
        else: r=np.array(R.recolour(Image.fromarray(o),a))
        n=os.path.basename(p)[:-8]; i=PngInfo(); i.add_text('ffd-recreation',f'real i-mode effects {s} recoloured and laid out after Android {n}.dat'); Image.fromarray(r).save(f'{OUT}{n}.png',pnginfo=i); F.append((a,r))
    return F
def sheet(out,ids,done):
    f=ImageFont.load_default(18); W=1640; I=Image.new('RGB',(W,9000),(58,74,58)); d=ImageDraw.Draw(I); y=6
    for x,t in((10,'Android'),(830,'NEW, from i-mode drawings')): d.text((x,y),t,font=f,fill=(255,230,90))
    y=32
    for k in ids:
        a,r=done[k][0]; bb=a.getbbox(); z=min(790/bb[2],330/bb[3],4); d.text((10,y),str(k),font=f,fill='white'); h=int(bb[3]*z)
        q=a.crop((0,0,bb[2],bb[3])).resize((int(bb[2]*z),h),0); I.paste(q,(10,y+22),q); q=Image.fromarray(r).crop((0,0,(bb[2]+1)//2,(bb[3]+1)//2)); q=q.resize((int(q.width*2*z),int(q.height*2*z)),0); I.paste(q,(830,y+22),q); y+=h+32; d.line((0,y-5,W,y-5),fill=(40,52,40))
    I.crop((0,0,W,y)).save(out); print(out,y)
if __name__=='__main__':
    done={k:make(k) for k in E}; print(len(done))
    if len(sys.argv)>1:
        L=[k for k in R.BEST if k in done]; P=[k for k in R.PARTS if k in done]
        for n,ids in enumerate((L[:6],L[6:],P[:8],P[8:])): sheet(f'{sys.argv[1]}{n+1}.png',ids,done)
