"""The portal (fldchr 218): i-mode's own field whirl (z11_200, frames 3 and 2) enlarged four times, pixel by pixel, and recoloured after Android's two pictures (user
2026-12-15: "queue both of these two A"). Each is centred where Android's is. Run after glow.py. Output round6/characters/218_00.png. usage: portal.py PICTURE"""
import sys,glob,os,shutil,numpy as np
sys.path.insert(0,'tools/imode_art')
import reuse as R; from effect_lib import trim
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
C='build/scratch/ch2/round6/'; A=Image.open('build/scratch/ch2/and/fldchr218_0.dat.png').convert('RGBA'); W=Image.open(sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_200.png'))[0]).convert('RGBA')
o=np.zeros((128,256,4),np.uint8)
for src,ref,cx,cy in(((64,0,96,32),(0,0,242,244),60.5,60.5),((32,0,64,32),(262,6,508,252),192.25,64.25)):
    p=trim(np.array(W.crop(src))); p=np.repeat(np.repeat(p,4,0),4,1); p=np.array(R.recolour(Image.fromarray(p),A.crop(ref))); h,w=p.shape[:2]; y,x=round(cy-h/2),round(cx-w/2); m=p[...,3]>0; o[y:y+h,x:x+w][m]=p[m]; print(w,h,'at',x,y)
k=C+'ours_kept_for_later/218_00.png'
if not os.path.exists(k): shutil.copy(C+'characters/218_00.png',k)
i=PngInfo(); i.add_text('ffd-recreation',"i-mode's own field whirl (z11_200) enlarged four times and recoloured after Android fldchr218_0.dat"); Image.fromarray(o).save(C+'characters/218_00.png',pnginfo=i)
f=ImageFont.load_default(22); I=Image.new('RGB',(1060,640),(84,108,84)); d=ImageDraw.Draw(I)
for j,(t,m) in enumerate((('Android',A),('Queued: i-mode field whirl',Image.fromarray(o).resize((512,256),0)))): d.text((10+j*530,8),t,font=f,fill=(255,230,90) if j else 'white'); I.paste(m,(10+j*530,44),m)
I.crop((0,0,1060,310)).save(sys.argv[1])
