"""The black barrier over Castle Avalon (fldchr 201, scenario 11's world map), drawn new in the i-mode style after Android's (user 2026-12-15): Android's outline and
how much it hides, few flat shades with i-mode's checker, mist that moves over the four frames. Output build/scratch/ch2/round7/barrier. usage: barrier.py PICTURE"""
import sys,glob,os,numpy as np
sys.path.insert(0,'tools/imode_art')
from effects_new import steps
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round7/barrier_source/'; os.makedirs(OUT,exist_ok=True); A=Image.open('build/scratch/ch2/and/fldchr201_0.dat.png').convert('RGBA'); a=np.array(A).astype(float)
COL=[(34,0,72),(58,8,104),(84,30,120),(108,64,136),(128,96,152),(150,128,172)]; AL=[244,232,216,200,192,192]
def frame(n):
    W,H=72,56; y,x=np.mgrid[:H,:W]; cx,cy=35.5,38.; up=np.hypot((x-cx)/36,(y-cy)/38.2); dn=np.hypot((x-cx)/36,(y-cy)/17.6); r=np.where(y<=cy,up,dn); m=r<=1
    t=n*np.pi/2; mist=.5+.25*np.sin(x*.19+t)*np.cos(y*.23-t*.5)+.2*np.sin(x*.11-y*.17+t)+.12*np.cos(x*.37+y*.29-t)
    v=np.clip((1-r)*1.75,0,1)**.8*(.62+.42*mist); v=np.where(r>.955,0,v); k=steps(v,6); o=np.zeros((H,W,4),np.uint8)
    for j in range(6): o[m&(k==j)]=(*COL[j],AL[j])
    g=(np.abs(up-.86)<.022)&(x<cx-5)&(y<cy-11)&(x>9); o[g&m]=(176,150,208,216)                # one line of light on the upper left
    return o
def sheet():
    o=np.zeros((128,160,4),np.uint8)
    for n,(x,y) in enumerate(((4,3),(84,3),(4,67),(84,67))): o[y:y+56,x:x+72]=frame(n)
    return o
if __name__=='__main__':
    s=sheet(); i=PngInfo(); i.add_text('ffd-standin','drawn new in the i-mode style after Android fldchr201_0.dat'); Image.fromarray(s).save(OUT+'201_00.png',pnginfo=i)
    for q in((4,3),(84,3)): c=a[q[1]*2:q[1]*2+112,q[0]*2:q[0]*2+144]; print('Android alpha: centre',c[50:70,62:82,3].mean().round(),'rim',c[2:6,60:84,3].mean().round(),'colour centre',c[50:70,62:82,:3].mean((0,1)).round(),'low',c[90:104,62:82].mean((0,1)).round(),'side',c[60:80,6:14].mean((0,1)).round())
    g=Image.open(glob.glob('assets/imode/chapter1*/sp/tilesets/z12_0.png')[0]).convert('RGBA').crop((16,0,32,16)); ac=Image.open('build/scratch/ch2/and/fldchr9_3.dat.png').convert('RGBA'); oc=Image.open('build/scratch/ch2/round6/characters/009_04.png').convert('RGBA'); old=Image.open('build/scratch/ch2/round6/characters/201_00.png').convert('RGBA'); new=Image.fromarray(s)
    f=ImageFont.load_default(22); I=Image.new('RGB',(1330,760),(60,80,60)); d=ImageDraw.Draw(I)
    def scene(c,o,z):
        t=Image.new('RGBA',(104,80)); [t.paste(g,(x,y)) for x in range(0,104,16) for y in range(0,80,16)]; u=2//(z//2) if z==4 else 2; t=t.resize((208,160),0) if z==2 else t; w,h=t.size
        t.alpha_composite(c,((w-c.width)//2,h-c.height-16*u)); t.alpha_composite(o,((w-o.width)//2,h-o.height-10*u)); return t.resize((416,320),0).convert('RGB')
    cut=lambda im,q,z:im.crop((q[0]*z,q[1]*z,(q[0]+72)*z,(q[1]+56)*z))
    for j,(t,im) in enumerate((('Android',scene(ac,cut(A,(4,3),2),2)),('ours, before',scene(oc,cut(old,(4,3),1),4)),('NEW',scene(oc,cut(new,(4,3),1),4)))): d.text((10+j*440,8),t,font=f,fill=(255,230,90)); I.paste(im,(10+j*440,40))
    d.text((10,378),'Its four frames',font=f,fill='white')
    for j,q in enumerate(((4,3),(84,3),(4,67),(84,67))): I.paste(scene(oc,cut(new,q,1),4).resize((312,240),0),(10+j*326,410))
    I.crop((0,0,1330,665)).save(sys.argv[1])
