"""The barrier over Castle Avalon (fldchr 201) from i-mode's own glass ball (map tiles z13_2_2_0, Gladiator's Hall), doubled and recoloured after Android (user 2026-12-15:
"Glass ball x2"). It fills one 80 x 64 cell of the sheet. Frames 2 and 4: the light streaks inside mirrored, so that they flicker. Output round7/barrier."""
import sys,glob,os,numpy as np
sys.path.insert(0,'tools/imode_art')
import reuse as R; from effect_lib import trim
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round7/barrier_source/'; A=Image.open('build/scratch/ch2/and/fldchr201_0.dat.png').convert('RGBA')
t=np.array(Image.open(glob.glob('assets/imode/glad*/sp/tilesets/z13_2_2_0.png')[0]).convert('RGBA')); t[(t[...,0]>240)&(t[...,1]<20)&(t[...,2]>240)]=0; ball=trim(t[176:208,224:256])
def frame(flip,a_in=None,a_out=236):
    b=ball.copy(); y,x=np.mgrid[:32,:32]; r=np.hypot(x-15.5,y-15.5); core=(r<10.5)&~((x<16)&(y<12))
    if flip: m=core&core[:,::-1]; b[m]=ball[:,::-1][m]
    q=np.array(R.recolour(Image.fromarray(b),A.crop((4,2,156,120)))); m=q[...,3]>0
    if a_in: q[m,3]=np.where(r<10.5,a_in,np.where(r<13,(a_in+a_out)//2,a_out))[m]
    return np.repeat(np.repeat(q,2,0),2,1)
def sheet(a_in):
    o=np.zeros((128,160,4),np.uint8)
    for n,(x,y) in enumerate(((8,0),(88,0),(8,64),(88,64))): o[y:y+64,x:x+64]=frame(n%2,a_in)
    return o
if __name__=='__main__':
    g=Image.open(glob.glob('assets/imode/chapter1*/sp/tilesets/z12_0.png')[0]).convert('RGBA').crop((16,0,32,16)); ac=Image.open('build/scratch/ch2/and/fldchr9_3.dat.png').convert('RGBA').resize((32,32),Image.BOX); oc=Image.open('build/scratch/ch2/round6/characters/009_04.png').convert('RGBA'); f=ImageFont.load_default(21)
    def scene(c,o,z=4,dy=0):
        T=Image.new('RGBA',(104,88)); [T.paste(g,(x,y)) for x in range(0,104,16) for y in range(0,88,16)]; T.alpha_composite(c,((104-c.width)//2,88-c.height-20)); T.alpha_composite(o,((104-o.width)//2,88-o.height-8-dy)); return T.resize((104*z,88*z),0).convert('RGB')
    I=Image.new('RGB',(1330,790),(60,80,60)); d=ImageDraw.Draw(I); solid=Image.fromarray(frame(0)); L=[('Glass ball x2, as in the picture (solid)',scene(oc,solid)),('1: castle just visible',scene(oc,Image.fromarray(frame(0,208)))),('2: castle easier to see',scene(oc,Image.fromarray(frame(0,168))))]
    for j,(n,i) in enumerate(L): d.text((10+j*440,8),n,font=f,fill=(255,230,90)); I.paste(i,(10+j*440,38))
    d.text((10,402),'Android, for comparison',font=f,fill='white'); an=A.crop((8,6,152,118)); T=Image.new('RGBA',(208,176)); gg=g.resize((32,32),0); [T.paste(gg,(x,y)) for x in range(0,208,32) for y in range(0,176,32)]; c2=Image.open('build/scratch/ch2/and/fldchr9_3.dat.png').convert('RGBA'); T.alpha_composite(c2,(72,176-64-40)); T.alpha_composite(an,(32,176-112-24)); I.paste(T.resize((416,352)).convert('RGB'),(10,432))
    d.text((450,402),'Its frames (1): the light inside flickers',font=f,fill='white')
    for j in range(2): I.paste(scene(oc,Image.fromarray(frame(j,208))),(450+j*440,432))
    I.save(sys.argv[1])
    for n,a in((1,208),(2,168)): i=PngInfo(); i.add_text('ffd-recreation',"i-mode's own glass ball (tiles z13_2_2_0) doubled and recoloured after Android fldchr201_0.dat"); Image.fromarray(sheet(a)).save(f'{OUT}ball_{n}.png',pnginfo=i)
