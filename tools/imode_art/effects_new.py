"""The spell effects with nothing close in i-mode (user 2026-12-15: "use i-mode and recolor to match as close as possible, generate if you have to, matching
i-mode, don't just pixelate"). 96 and 101 are left: Android ships them as hard pixel art of 6..15 colours, i-mode's own format. I = built from recoloured
i-mode drawings, G = drawn new with few flat shades and i-mode's checker. Never a shrunken Android picture. Sheets are half Android's size, every piece where
Android has it; faint ones keep see-through steps. Output build/scratch/ch2/round7/effects_new. usage: effects_new.py PICTURE_PREFIX"""
import sys,glob,os,numpy as np
sys.path[:0]=['tools/imode_art']
import reuse as R
from effect_lib import S,trim,size,rot,fx,fy,put,fit,darker,D
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round7/effects_new/'; os.makedirs(OUT,exist_ok=True)
def tint(a,ramp):
    """the drawing's shades, dark to light, spread over a ramp of (r, g, b, a)"""
    a=a.copy(); m=a[...,3]>0; u,k=np.unique(a[m][:,:3],axis=0,return_inverse=True); q=np.argsort(R.lum(u.astype(float)),kind='stable'); r=np.zeros((len(u),4),np.uint8)
    for j,i in enumerate(q): r[i]=ramp[round(j*(len(ramp)-1)/max(1,len(u)-1))]
    a[m]=r[k.ravel()]; return a
def steps(v,n):
    """values 0..1 -> n shades with i-mode's checker between two of them"""
    y,x=np.mgrid[:v.shape[0],:v.shape[1]]; t=np.clip(v,0,1)*(n-1); f=t-np.floor(t); return np.clip(np.floor(t)+((f>.66)|((f>.33)&((x+y)%2==0))),0,n-1).astype(int)
W3=[(150,160,160,56),(196,206,206,112),(236,240,240,176),(255,255,255,232)]; FIRE=[(120,0,0,255),(176,16,0,255),(224,56,0,255),(248,112,0,255),(255,176,32,255),(255,240,160,255)]
star=lambda x0,y0,x1,y1:trim(np.array([Image.open(p).convert('RGBA') for p in glob.glob('assets/imode_extract/sprites/battle_effects/*/g2_040_00.png') if Image.open(p).size==(64,56)][0].crop((x0,y0,x1,y1))))
z99=lambda x0,y0,x1,y1:trim(np.array(Image.open(glob.glob('assets/imode/*/sp/field_sprites/z11_099.png')[0]).convert('RGBA').crop((x0,y0,x1,y1))))
def tiles(sh,x0,y0,x1,y1): return np.array(Image.open(glob.glob(f'assets/imode/{sh}.png')[0]).convert('RGBA').crop((x0,y0,x1,y1)))
def polar(h,w,cy,cx): y,x=np.mgrid[:h,:w]; return np.hypot(y-cy,x-cx),np.arctan2(y-cy,x-cx)
E={}
def eff(k,kind,src):
    def g(f): E[k]=(f,kind,src); return f
    return g
@eff(106,'I','2_033, 2_035')
def _(o):
    c='g2_035'; b,q,r=fx(S(c,84,1,105,27)),fx(S(c,110,1,132,27)),fx(S(c,133,1,153,21)); t=lambda a,n=0:tint(a,FIRE[:len(FIRE)-n])
    for p,x in((t(S('g2_033',0,0,30,30)),(3,5,18,16)),(t(b),(27,2,15,20)),(t(q),(52,1,11,22)),(t(q),(65,3,13,25)),(t(q,1),(82,3,12,25)),(t(r,1),(97,2,14,27)),(t(r,2),(115,1,16,28)),(t(r,3),(139,1,12,29))): fit(o,p,*x)
@eff(111,'I','2_040, field 99')
def _(o):
    def cross(cx,cy,n,c): 
        for k in range(1,n+1):
            q=W3[2] if k<n*.5 else W3[1] if k<n*.8 else W3[0]
            for y,x in((cy,cx-k),(cy,cx+k),(cy-k,cx),(cy+k,cx)): o[y,x]=q
        p=tint(c,W3); m=trim(p); put(o,m,cx-m.shape[1]//2,cy-m.shape[0]//2)                     # i-mode's sparkle as drawn, longer rays behind it
    s,b=z99(0,0,10,7),star(0,36,16,51); cross(12,12,11,s); cross(36,12,11,s); d,_a=polar(88,48,12,36); o[(np.abs(d-9.5)<.55)&(o[...,3]==0)]=W3[0]; cross(12,36,11,b)
    for x,y in((8,56),(22,62),(33,69)): m=trim(tint(s,W3)); put(o,m,x-m.shape[1]//2,y-m.shape[0]//2)
    for x,y in((10,78),(23,76)): o[y,x]=W3[3]; o[y,x-1]=o[y,x+1]=o[y-1,x]=o[y+1,x]=W3[1]
    for y,x in((54,35),(57,24),(67,14),(81,37),(83,19)): o[y,x]=W3[1]
@eff(119,'G','')
def _(o):
    y,x=np.mgrid[:136,:40]; w=np.where(y<45,7.6*np.sqrt(np.clip((y-2)/43,0,1)),7.6); r=np.abs(x-20)/np.maximum(w,.3); v=np.clip(1.15-np.abs(y-24)/np.where(y<24,30,100),0,1)*np.clip(1.15-r,0,1); m=(r<=1)&(y>=2)&(y<128); k=steps(v,5)
    for j,c in enumerate([(0,0,0,0)]+W3): o[m&(k==j)]=c
@eff(124,'G','')
def _(o):
    d,_=polar(80,80,39.5,39.5); y,x=np.mgrid[:80,:80]; m=d<=38; l=1-np.hypot(y-20,x-32)/62; l=np.where(d>35.5,l-.12,l); P=np.array([(64,64,68),(84,84,88),(106,106,110),(130,130,134),(156,156,160),(186,186,190)]); o[m,:3]=P[steps(l,6)][m]; o[m,3]=255
@eff(126,'G','')
def _(o):
    for cx,cy,r,c in((49,48,43,2),(50,49,42,1),(47,48,42,1),(49,47,45,0)): d,_=polar(100,100,cy,cx); m=np.abs(d-r)<.6; o[:,:100][m]=W3[c]
    d,a=polar(100,200,50,150); t=(np.degrees(a)+360)%360; q=np.where((t>130)&(t<352),np.sin(np.clip((t-130)/222,0,1)*np.pi)**.7,0); u=(45-d)/np.maximum(q*5.5,.01); m=(d<=45)&(u<=1)&(q>0); k=np.where(t>300,0,np.where(t>255,1,2)); k=np.where((u<.45)&(t<270),3,k)
    for j in range(4): o[m&(k==j)]=W3[j]
@eff(127,'I','2_053, cloud tiles')
def _(o):
    w=size(S('g2_053',0,0,23,12),46,24); y,x=np.mgrid[:24,:46]; w=w.copy(); w[((x-22)/23)**2+((y-12)/12)**2>1+.16*np.sin(x*1.3+y*2.1)]=0
    w=rot(tint(w,[(0,88,184,255),(0,128,216,255),(24,168,240,255),(112,212,248,255)]),-20); put(o,w,14,4)
    c=tiles('chapter1*/sp/tilesets/z18_1_0',82,50,156,78); k=(c[...,2].astype(int)-c[...,0]<120)&~((c[...,0]>240)&(c[...,1]<20)); c[~k]=0; c=trim(c); c=rot(size(c,54,15),-27); put(o,tint(c,[(120,196,236,255),(196,232,248,255),(255,255,255,255),(255,255,255,255)]),2,9)
@eff(130,'I','2_002')
def _(o):
    a=tint(S('g2_002',0,0,6,14),W3[:3])
    for x,y,h,p in((3,2,14,a),(11,2,22,a),(18,3,29,a),(27,3,32,fy(a)),(3,19,19,fy(a))): fit(o,p,x-(h>25),y,2+(h>25),h)
@eff(131,'I','2_047, 2_052')
def _(o):
    f1,f2=S('g2_052',0,0,34,20),S('g2_052',0,21,30,40); h=rot(S('g2_047',0,0,27,35),-38)
    fit(o,tint(f1,FIRE[:4]),34,4,122,72); fit(o,tint(h,FIRE[1:]),3,4,92,72); fit(o,tint(f2,FIRE),17,84,123,47)
@eff(132,'G','')
def _(o):
    d,a=polar(72,72,36.5,36); rr=32+1.8*np.sin(a*3+1)+1.2*np.sin(a*5); m=d<=rr; y,x=np.mgrid[:72,:72]; r=np.random.RandomState(11); n=85; py,px=r.rand(n)*72,r.rand(n)*72; b=r.rand(n)
    q=np.hypot(y[...,None]-py,(x[...,None]-px)*.85); i=q.argsort(-1); e=np.take_along_axis(q,i[...,:2],-1); gap=e[...,1]-e[...,0]                              # plates of lava with darker seams
    v=.08+(y/72)**1.5*.72+(b[i[...,0]]-.4)*.42; v=np.where(gap<1.1,v-.15,v+np.clip(gap/30,0,.16)); v=np.where(d>rr-2.2,v-.2,v)
    P=np.array([(80,0,0),(128,4,0),(176,12,0),(220,44,0),(248,100,0),(255,164,32),(255,228,112)]); o[m,:3]=P[steps(v,7)][m]; o[m,3]=255
@eff(140,'G','')
def _(o):
    d,a=polar(128,128,66,65); r=np.random.RandomState(3); s=a+np.log(np.maximum(d,1))*.95; arm=.5+.5*np.cos(s*9); j=np.repeat(r.rand(90),1); edge=40+17*j[((s*90/(2*np.pi))%90).astype(int)]
    P=np.array([(8,10,12),(28,38,40),(84,104,104),(168,186,184),(255,255,255)]); v=np.where(d<8,1,(1.12-d/44)*.55+arm*(1.05-d/50)*.6); m=d<edge; k=steps(np.where(d>40,0,v),5); o[m,:3]=P[k][m]; o[m,3]=255
@eff(141,'G','')
def _(o):
    h,w=40,56; y,x=np.mgrid[:h,:w]; d,_a=polar(h,w,19.5,19.5); dy=np.abs(y-19.5); v=np.zeros((h,w))
    inner=((x-29)/(21+0*x))**2+(dy/14.2)**2<1                                    # what the round front leaves open behind it
    cap=(d<=18)&(x<=27)&~inner; v=np.where(cap,np.clip(1.06-(x-1.5)/27,.2,1),v)
    for s_,x1,t in((0,54,2.1),(-1,46,2.0),(1,46,2.0)):                           # three rays out of the front, bending outwards
        c=19.5+s_*9*np.sqrt(np.clip((x-5)/41,0,1)); q=(x>=5)&(x<=x1)&(np.abs(y-c)<=t*np.sqrt(np.clip(1.05-(x-5)/(x1-5),0,1))+.25); v=np.where(q,np.maximum(v,np.clip(1.08-(x-5)/(x1-5)*.9,.2,1)),v)
    k=steps(v,5)
    for n_,c in enumerate(W3): o[k==n_+1]=c
@eff(148,'G','')
def _(o):
    B=[(60,84,104,56),(104,136,160,112),(152,188,208,176),(208,232,244,232)]
    for cx,cy,f in((34,32,lambda a:25+1.4*np.cos(a*5+.4)),(95,34,lambda a:26+2.6*np.cos(a*5-1.2)+1.2*np.sin(a*2))):
        d,a=polar(128,128,cy,cx); e=d-f(a)
        for w,c in((4,0),(2.6,1),(1.4,2)): o[np.abs(e)<w]=B[c]
        o[(np.abs(e)<.8)&(np.cos(a+2.2)>.6)]=B[3]
    d,a=polar(128,128,96.5,32); v=1-np.abs(d-21)/7; m=v>0; C=[(16,16,40,56),(20,20,72,112),(28,28,112,176),(52,44,152,176)]; k=steps(np.clip(v,0,1),4)
    for j in range(4): o[m&(k==j)]=C[j]
    d,a=polar(128,128,97,96); n=30; i=((a/(2*np.pi)+.5)*n); r=np.random.RandomState(5); L0,L1=13+r.rand(n)*4,22+r.rand(n)*8; H=[(208,168,120),(216,200,128),(152,200,136),(128,192,200),(128,152,216),(184,144,208),(216,144,160)]; q=i.astype(int)%n; m=(np.abs(i-np.floor(i)-.5)<.27)&(d>L0[q])&(d<L1[q])
    for y,x in zip(*np.nonzero(m)): o[y,x]=(*H[q[y,x]*len(H)//n],176 if d[y,x]<L0[q[y,x]]+7 else 112)
@eff(149,'G','')
def _(o):
    h,w=o.shape[:2]; d,_=polar(h,w,64.5,64.5); e,_=polar(h,w,64.5,92); m=(d<=63)&(np.arange(w)[None,:]<78); v=(e-60)/22; k=steps(v,5)
    for j,c in enumerate(((0,0,0,0),(148,156,164,255),(192,200,208,255),(228,234,240,255),(255,255,255,255))): o[m&(k==j)&(v>0)]=c
@eff(150,'I','cloud tiles')
def _(o):
    a=CLOUD(); g=R.lum(a[...,:3].astype(float)); g=(g-g.min())/(g.max()-g.min()); k=np.clip((g*4).astype(int),0,3)
    for j,c in enumerate(((168,180,180,40),(196,206,206,96),(228,234,234,160),(255,255,255,216))): o[k==j]=c
@eff(151,'G','')
def _(o):
    y,x=np.mgrid[:64,:64]*2*np.pi/64; u=x+.9*np.sin(y*2+x)+.35*np.sin(x*3-y*2); w=y+.8*np.sin(x*2-y)+.3*np.sin(y*4+x*3); v=.5+.27*np.sin(u+w)+.17*np.sin(u*2-w*3)+.13*np.sin(w*5+u*2)            # repeats on every side
    P=np.array([(0,32,136),(0,64,200),(8,104,240),(64,152,255),(136,200,255)]); o[...,:3]=P[np.clip((np.clip(v,0,.999)*5).astype(int),0,4)]; o[...,3]=255
def CLOUD():
    """i-mode's clouds laid over one another on a sheet that repeats"""
    o=np.zeros((128,128,4),np.uint8); o[:]=(64,88,232,255); sh='chapter1*/sp/tilesets/z18_1_0'
    for b,x,y,z in(((8,0,88,46),22,-30,1),((98,0,160,44),-34,12,1),((160,38,216,78),70,18,1),((16,50,74,78),28,30,1),((82,50,156,78),-30,62,1),((8,0,88,46),36,60,1.35),((98,0,160,44),-20,92,1),((16,50,74,78),84,-8,1)):
        p=tiles(sh,*b); k=(p[...,2].astype(int)-p[...,0]<120)&~((p[...,0]>240)&(p[...,1]<20)); p[~k]=0; p=size(p,int(p.shape[1]*z),int(p.shape[0]*z))
        for yy,xx in zip(*np.nonzero(p[...,3])):
            q=o[(y+yy)%128,(x+xx)%128]
            if R.lum(p[yy,xx,:3].astype(float))>R.lum(q[:3].astype(float)): q[:]=p[yy,xx]
    return o
def make(k):
    p=sorted(glob.glob(f'{D}efcimg2_{k}_*.png'))[0]; a=Image.open(p).convert('RGBA'); o=np.zeros((a.height//2,a.width//2,4),np.uint8); f,kind,s=E[k]; f(o)
    i=PngInfo(); i.add_text('ffd-recreation' if kind=='I' else 'ffd-standin',(f'built from i-mode drawings ({s})' if kind=='I' else 'drawn new in the i-mode style')+f' after Android efcimg2_{k}_0.dat'); Image.fromarray(o).save(f'{OUT}efcimg2_{k}_0.png',pnginfo=i); return a,o
def sheet(out,ids):
    f=ImageFont.load_default(18); W=1500; I=Image.new('RGB',(W,9000),(58,74,58)); d=ImageDraw.Draw(I); x=y=0; row=0
    for k in ids:
        a,o=make(k); bb=a.getbbox(); w,h=bb[2]-bb[0],bb[3]-bb[1]; z=min(350/w,280/h,5); b=tuple(v//2 for v in bb[:2])+((bb[2]+1)//2,(bb[3]+1)//2); b=(min(b[0],bb[0]//2),b[1],b[2],b[3])
        if x+750>W: x=0; y+=row+8; row=0
        d.text((x+8,y+4),f'{k}  Android',font=f,fill='white'); d.text((x+380,y+4),'NEW  '+('from i-mode' if E[k][1]=='I' else 'drawn, i-mode style'),font=f,fill=(255,230,90))
        q=a.crop(bb).resize((int(w*z),int(h*z)),0); I.paste(q,(x+8,y+30),q); q=Image.fromarray(o).crop(b); q=q.resize((int(q.width*2*z),int(q.height*2*z)),0); I.paste(q,(x+380,y+30),q); x+=750; row=max(row,int(h*z)+36)
    I.crop((0,0,W,y+row+6)).save(out); print(out,y+row)
if __name__=='__main__':
    L=list(E); print(len(L)); sheet(sys.argv[1]+'1.png',L[:8]); sheet(sys.argv[1]+'2.png',L[8:])
