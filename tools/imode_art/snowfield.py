"""Battle background 1, the snowfield in its three colours, put together from i-mode's own map tiles (user 2026-12-15: "using i-mode tiles"): sky and snowy
mountains (chapter 5 z17_3_0), pines, snow banks and snow ground (chapter 1 z16_0, z16_1_0). Tiles are placed, not drawn; the three colours are Android's.
Output build/scratch/ch2/round7/backgrounds/btlbg1_P.png, label ffd-recreation. usage: snowfield.py PICTURE"""
import sys,glob,os,numpy as np
sys.path.insert(0,'tools/imode_art')
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
from reuse import lum,D
OUT='build/scratch/ch2/round7/backgrounds/'; W,H=240,184
def T(c,n,x0,y0,x1,y1):
    a=np.array(Image.open(glob.glob(f'assets/imode/{c}*/sp/tilesets/{n}.png')[0]).convert('RGBA').crop((x0,y0,x1,y1))); a[(a[...,0]>240)&(a[...,1]<20)&(a[...,2]>240)]=0; return a
far=T('chapter5','z17_3_0',48,224,96,256); cloud=T('chapter5','z17_3_0',0,224,48,240)
pine=T('chapter1','z16_1_0',0,96,32,160); pine[48:]=np.where((pine[48:,:,:3].min(-1)>215)[...,None],0,pine[48:]); round_=T('chapter1','z16_0',224,192,256,256); round_[48:]=np.where((round_[48:,:,:3].min(-1)>215)[...,None],0,round_[48:])
bank=T('chapter1','z16_0',160,48,224,80); tex,plain=T('chapter1','z16_0',240,0,256,16),T('chapter1','z16_0',64,32,80,48); ground=[tex,tex[:,::-1],tex,plain,plain]
def put(o,l,p,x,y,k):
    for yy in range(p.shape[0]):
        for xx in range(p.shape[1]):
            if p[yy,xx,3] and 0<=y+yy<H and 0<=x+xx<W: o[y+yy,x+xx]=p[yy,xx,:3]; l[y+yy,x+xx]=k
def scene():
    """picture and layer of every pixel: 0 sky and mountains, 1 trees, 2 snow"""
    o=np.zeros((H,W,3),np.uint8); l=np.zeros((H,W),np.uint8); GY=48
    for x in range(0,W,48): put(o,l,cloud,x,0,0); put(o,l,far,x,16,0)
    r=np.random.RandomState(4)
    for y in range(GY,H,16):
        for x in range(0,W,16): put(o,l,ground[r.randint(len(ground))],x,y,2)
    for x,y in((-12,2),(46,4),(164,4),(218,1),(28,2),(182,2)): put(o,l,pine,x,y-2,1)             # the far row, behind
    for x,y in((10,8),(-22,12),(196,8),(224,12),(66,-2),(144,-2)): put(o,l,pine,x,y,1)
    return o,l
def ramp(a,m,ref):
    r=ref.reshape(-1,3).astype(float); r=r[np.argsort(lum(r),kind='stable')]; u,k,n=np.unique(a[m],axis=0,return_inverse=True,return_counts=True); q=np.argsort(lum(u.astype(float)),kind='stable'); c=np.cumsum(n[q])/n.sum(); lo=np.concatenate([[0],c[:-1]]); t=np.zeros((len(u),3))
    for j in range(len(u)): s=r[int(lo[j]*(len(r)-1)):int(c[j]*(len(r)-1))+1]; t[q[j]]=s.mean(0)
    return t[k.ravel()]
def colour(o,l,p):
    A=np.array(Image.open(f'{D}btlbg1_{p}.dat.png').convert('RGB').resize((W,H),Image.BOX)); c=o.astype(float)
    if p: c[l==0]=ramp(o,l==0,A[:16]); c[l==1]=ramp(o,l==1,A[:22])
    g=lum(o.astype(float)); m=l==2; b=np.median(g[m]); row=np.stack([np.convolve(np.pad(np.median(A[:,:,i],1),12,mode='edge'),np.ones(25)/25,'valid') for i in range(3)],1)
    y=np.minimum((np.arange(H)//8)*8+4,H-1); s=np.clip(1+(g-g[m].max())/255*1.3,.8,1); yy,xx=np.mgrid[:H,:W]; y2=np.minimum(((yy+4*((yy+xx)%2))//8)*8+4,H-1); c[m]=np.clip(row[y2]*s[...,None],0,255)[m]; return c.round().astype(np.uint8)
if __name__=='__main__':
    o,l=scene(); f=ImageFont.load_default(18); I=Image.new('RGB',(1500,1130),(58,74,58)); d=ImageDraw.Draw(I)
    for p in range(3):
        r=colour(o,l,p); i=PngInfo(); i.add_text('ffd-recreation',f'i-mode map tiles (snow, pines, mountains) put together after Android btlbg1_{p}.dat'); Image.fromarray(r).save(f'{OUT}btlbg1_{p}.png',pnginfo=i)
        for q,(t,im) in enumerate((('Android',Image.open(f'{D}btlbg1_{p}.dat.png').convert('RGB').resize((480,368))),('NEW, i-mode tiles',Image.fromarray(r).resize((480,368),0)))): d.text((10+p*498,4+q*400),t,font=f,fill=(255,230,90)); I.paste(im,(8+p*498,28+q*400))
    I.crop((0,0,1500,800)).save(sys.argv[1])
