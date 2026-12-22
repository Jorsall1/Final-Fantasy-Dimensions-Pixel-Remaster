"""The statues of Dusk (228) and Sarah (229), heads redrawn by hand (user 2026-12-15: Sarah's eyes were off, Dusk's head looked off); the bases stay.
Output build/scratch/ch2/round7/statues, label ffd-standin. usage: statues_fix.py PICTURE"""
import sys,os,numpy as np
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round7/statues/'; os.makedirs(OUT,exist_ok=True); SRC='assets/imode_extract/sprites/characters/Postgame/'
DUSK=('''
..cc...bbbb.....
.cnnc.bkmmkb....
.cnlcbkmMMmkb...
..ccbkmmMMmmkb..
...qbkmmmmmmkb..
.qQqbkkmmmmkjb..
..q.bjkmmmmkjb..
....bbjkmmkjbb..
....bnbjkkjbnnb.
....bibbjjbbirb.
..aehbnnnnnbbhc.
..ahhgbwwwbghia.
..ahiiihiiihea..
''',{'b':'101610','c':'281c1c','j':'ad9722','k':'c4ad50','l':'bfd174','m':'e6d98c','n':'f3ebe3','i':'73726d','e':'4a4847','h':'656565','g':'5c5854','a':'000000','q':'2f7d1a','Q':'8fd020','r':'efb48c','w':'5a3a2a','M':'f6ecb4'})
SARAH=('''
......bbbb......
.....bkkkkb.....
....bkkkkkkb....
....bkgnkkkb....
...bgkknnkkgb...
...bgodnndogb...
...bgndnndngb...
....bdnnnndb....
....bmiooimb....
...bnommmmonb...
..aelboffoblea..
''',{'a':'000000','b':'101010','d':'1f3349','e':'4b4b4b','f':'823c26','g':'335884','i':'c0601a','k':'5f8abc','l':'bd8e79','m':'f39360','n':'f0cdb2','o':'f0f0f0','c':'212121'})
def build(k,g,keep):
    """rows of g over the statue's own picture; rows below stay"""
    o=np.array(Image.open(f'{SRC}{k}_00.png').convert('RGBA')); R=g[0].strip('\n').split('\n'); P={c:tuple(int(v[i:i+2],16) for i in(0,2,4))+(255,) for c,v in g[1].items()}
    for y,r in enumerate(R):
        r=r.ljust(16,'.')[:16]; o[y,:16]=0
        for x,c in enumerate(r):
            if c!='.': o[y,x]=P[c]
    i=PngInfo(); i.add_text('ffd-standin',f'made from Android fldchr{k}_0.dat, the head redrawn by hand; no i-mode sheet in any dump'); Image.fromarray(o).save(f'{OUT}{k}_00.png',pnginfo=i); return Image.fromarray(o)
if __name__=='__main__':
    f=ImageFont.load_default(20); I=Image.new('RGB',(1500,460),(84,108,84)); d=ImageDraw.Draw(I); x=12
    for k,n,g in((228,'Dusk',DUSK),(229,'Sarah',SARAH)):
        new=build(k,g,0); a=Image.open(f'build/scratch/ch2/and/fldchr{k}_0.dat.png').convert('RGBA'); s=Image.open(f'{SRC}{k}_00.png').convert('RGBA')
        for t,i,z in((f'{n}: Android',a,7),('before',s.crop((0,0,16,16)),14),('NEW',new.crop((0,0,16,16)),14)): q=i.resize((i.width*z,i.height*z),0); d.text((x,8),t,font=f,fill=(255,230,90) if t=='NEW' else 'white'); I.paste(q,(x,40),q); e=i.resize((i.width*z//7*2,i.height*z//7*2),0); I.paste(e,(x+80,300),e); x+=246
    I.crop((0,0,1500,380)).save(sys.argv[1])
