"""The barrier over Castle Avalon (fldchr 201): i-mode's own glass ball (map tiles z13_2_2_0) shaped into Android's dome (user 2026-12-15: "a semicircle like the Android
version, but with i-mode graphics"). Every pixel is the ball's, its upper half widened, its lower half flattened, recoloured after Android's barrier.
Frames 2 and 4: the streaks inside mirrored. Output round7/barrier_source/glass_dome.png. usage: barrier_glass.py PICTURE"""
import sys,glob,numpy as np
sys.path.insert(0,'tools/imode_art')
import reuse as R; from effect_lib import trim,big
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round7/barrier_source/'; A=Image.open('build/scratch/ch2/and/fldchr201_0.dat.png').convert('RGBA')
t=np.array(Image.open(glob.glob('assets/imode/glad*/sp/tilesets/z13_2_2_0.png')[0]).convert('RGBA')); t[(t[...,0]>240)&(t[...,1]<20)&(t[...,2]>240)]=0; ball=trim(t[176:208,224:256])
COL=[(30,0,64),(56,10,100),(84,32,122),(116,76,150),(150,118,184),(188,166,216)]; W,H,CX,CY=72,56,35.5,38.
def frame(flip):
    b=ball.copy(); y,x=np.mgrid[:32,:32]; r=np.hypot(x-15.5,y-15.5); core=(r<10.5)&~((x<16)&(y<12))
    if flip: m=core&core[:,::-1]; b[m]=ball[:,::-1][m]
    g=big(b); yy,xx=np.mgrid[:H,:W]; u=(xx-CX)/36; v=np.where(yy<=CY,(yy-CY)/38.2,(yy-CY)/17.6); q=np.hypot(u,v); m=q<=1
    sx=np.clip(((u+1)*128).astype(int),0,255); sy=np.clip(((v+1)*128).astype(int),0,255); p=g[sy,sx]; o=np.zeros((H,W,4),np.uint8); l=R.lum(p[...,:3].astype(float)); s=np.unique(l[m&(p[...,3]>0)]); k=np.clip(np.searchsorted(s,l)*len(COL)//max(1,len(s)),0,len(COL)-1)
    c=np.array(COL,np.uint8)[k]; m&=p[...,3]>0; o[m,:3]=c[m]; o[m,3]=np.where(q<.66,206,np.where(q<.82,222,240))[m]; return o
def sheet():
    o=np.zeros((128,160,4),np.uint8)
    for n,(x,y) in enumerate(((4,3),(84,3),(4,67),(84,67))): o[y:y+H,x:x+W]=frame(n%2)
    return o
if __name__=='__main__':
    s=sheet(); i=PngInfo(); i.add_text('ffd-recreation',"i-mode's own glass ball (tiles z13_2_2_0) shaped into a dome after Android fldchr201_0.dat"); Image.fromarray(s).save(OUT+'glass_dome.png',pnginfo=i)
    g=Image.open(glob.glob('assets/imode/chapter1*/sp/tilesets/z12_0.png')[0]).convert('RGBA').crop((16,0,32,16)); oc=Image.open('build/scratch/ch2/round6/characters/009_04.png').convert('RGBA'); f=ImageFont.load_default(21)
    def scene(c,o,u):
        T=Image.new('RGBA',(104*u,80*u)); G=g.resize((16*u,16*u),0); [T.paste(G,(x,y)) for x in range(0,104*u,16*u) for y in range(0,80*u,16*u)]; T.alpha_composite(c,((T.width-c.width)//2,T.height-c.height-16*u)); T.alpha_composite(o,((T.width-o.width)//2,T.height-o.height-10*u)); return T.resize((416,320),0).convert('RGB')
    I=Image.new('RGB',(1330,740),(60,80,60)); d=ImageDraw.Draw(I); cut=lambda im:im.crop((4,3,76,59))
    L=[("i-mode's glass ball",Image.fromarray(ball).resize((320,320),0)),('Android',scene(Image.open('build/scratch/ch2/and/fldchr9_3.dat.png').convert('RGBA'),A.crop((8,6,152,118)),2)),('queued now (drawn)',scene(oc,cut(Image.open(OUT+'201_00.png').convert('RGBA')),1)),('NEW: dome from the glass ball',scene(oc,Image.fromarray(frame(0)),1)),('its second frame',scene(oc,Image.fromarray(frame(1)),1))]
    for j,(n,im) in enumerate(L): x,y=10+j%3*440,8+j//3*365; d.text((x,y),n,font=f,fill=(255,230,90) if 'NEW' in n else 'white'); I.paste(im,(x+(48 if j==0 else 0),y+30),im if im.mode=='RGBA' else None)
    I.save(sys.argv[1])
