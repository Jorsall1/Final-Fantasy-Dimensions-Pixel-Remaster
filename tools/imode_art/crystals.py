"""Both crystal sets from i-mode's own crystal (user 2026-12-15: "I want both crystal sets to use the recolored ones that we talked about"): field 193 / 194 and
the same pieces for battle, effects 153 / 154. Crystal = i-mode field 087, doubled pixel by pixel and recoloured, as in the comparison shown to the user. Shine,
glow and outline are cut from the same crystal, the smoke is i-mode's puff (effect 2_016), each where Android has that piece; faint pieces keep see-through
steps. Run after glow.py. Output round6/characters/193_00, 194_00 and round6/effects. usage: crystals.py PICTURE"""
import sys,glob,os,shutil,numpy as np
sys.path.insert(0,'tools/imode_art')
import reuse as R
from effect_lib import S,trim,size,fit,put
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
D='build/scratch/ch2/and/'; C='build/scratch/ch2/round6/'; KEEP=C+'ours_kept_for_later/'
raw=trim(np.array(Image.open(sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_087.png'))[0]).convert('RGBA'))); BIG=np.repeat(np.repeat(raw,2,0),2,1)       # 28 x 48
def coloured(box,n): return np.array(R.recolour(Image.fromarray(BIG),Image.open(f'{D}fldchr{n}.dat.png').convert('RGBA').crop(box)))
def steps(p,cols):
    """the piece's shades, dark to light, over a short ramp of (r, g, b, a)"""
    p=p.copy(); m=p[...,3]>0; l=R.lum(p[...,:3].astype(float)); q=np.quantile(l[m],np.linspace(0,1,len(cols)+1)[1:-1]); k=np.searchsorted(q,l); 
    for j,c in enumerate(cols): p[m&(k==j)]=c
    return p
def mid(o,p,x,y,w,h): put(o,p,x+(w-p.shape[1])//2,y+(h-p.shape[0])//2)
SH=[(120,140,150,56),(170,188,196,112),(220,232,236,176)]; SM=[(176,186,186,56),(204,212,212,112),(232,238,238,176)]
def shine(o,boxes):
    g=steps(BIG,SH); n=len(boxes); W=g.shape[1]
    for j,(x,y,w,h) in enumerate(boxes): mid(o,g[:,W*j//n:W*(j+1)//n],x,y,w,h)
def glow(o,box,cols): s=BIG.copy(); m=s[...,3]>0; yy,xx=np.mgrid[:48,:28]; e=np.maximum(np.abs(xx-13.5)/14,np.abs(yy-23.5)/24); s[m]=cols[0]; s[m&(e<.8)]=cols[1]; s[m&(e<.6)]=cols[2]; mid(o,s,*box)
def smoke(o,box): fit(o,steps(trim(S('g2_016',0,0,40,36)),SM),*box)
def light():
    o=np.zeros((64,256,4),np.uint8); put(o,coloured((0,0,50,98),'193_0'),0,0); shine(o,((28,1,13,47),(41,1,13,47),(56,1,14,47))); glow(o,(73,4,28,49),[(40,120,208,56),(48,132,220,112),(56,144,232,176)]); smoke(o,(107,2,59,57)); mid(o,coloured((336,0,386,98),'193_0'),168,0,24,48); return o
def dark():
    o=np.zeros((128,256,4),np.uint8); mid(o,coloured((0,2,64,128),'194_0'),0,2,31,61); shine(o,((32,2,13,61),(54,2,14,61),(76,2,20,61),(97,2,16,61))); glow(o,(128,10,32,62),[(24,88,160,56),(28,100,176,112),(32,112,192,176)]); smoke(o,(171,2,59,57))
    e=BIG.copy(); m=np.pad(e[...,3]>0,1); e[m[:-2,1:-1]&m[2:,1:-1]&m[1:-1,:-2]&m[1:-1,2:]]=0; e[e[...,3]>0]=(72,96,128,176); mid(o,e,1,66,30,62); mid(o,coloured((64,128,130,256),'194_0'),33,65,30,63); return o
def save(o,p,t): i=PngInfo(); i.add_text('ffd-recreation',t); Image.fromarray(o).save(p,pnginfo=i)
if __name__=='__main__':
    L=light(); K=dark(); E=L.copy(); E[:,168:]=0
    for n in('characters/193_00.png','characters/194_00.png','effects/efcimg2_153_0.png','effects/efcimg2_154_0.png'):
        k=KEEP+os.path.basename(n)
        if not os.path.exists(k): shutil.copy(C+n,k)                              # the generated ones stay here
    t="i-mode's own crystal (field 087) doubled and recoloured, smoke from effect 2_016, laid out after Android "
    save(L,C+'characters/193_00.png',t+'fldchr193_0.dat'); save(K,C+'characters/194_00.png',t+'fldchr194_0.dat'); save(E,C+'effects/efcimg2_153_0.png',t+'efcimg2_153_0.dat'); save(K,C+'effects/efcimg2_154_0.png',t+'efcimg2_154_0.dat')
    f=ImageFont.load_default(20); I=Image.new('RGB',(1560,1010),(84,108,84)); d=ImageDraw.Draw(I); y=6
    for n,b in(('193',(0,0,400,124)),('194',(0,0,470,256))):
        h=0
        for j,(t,p,z) in enumerate((('Android',f'{D}fldchr{n}_0.dat.png',1.62),('ours, before',KEEP+n+'_00.png',3.24),('NEW: i-mode crystal, recoloured',f'{C}characters/{n}_00.png',3.24))):
            i=Image.open(p).convert('RGBA').crop(b if j==0 else tuple(v//2 for v in b)); q=i.resize((int(i.width*z*.66),int(i.height*z*.66)),0); d.text((10+j*518,y),f'{n}  {t}',font=f,fill=(255,230,90) if j==2 else 'white'); I.paste(q,(10+j*518,y+30),q); h=q.height
        y+=h+50
    I.crop((0,0,1560,y)).save(sys.argv[1])
