"""Two kinds of pictures (argument 1 = output prefix): _made*.png = every asset we made, as it will be installed; _obj / _mon = those with a comparable
real i-mode drawing, with it recoloured. By eye, 2026-12-15. Only copies are recoloured."""
import sys,glob,os,numpy as np
sys.path[:0]=['tools/imode_art']
from PIL import Image,ImageDraw,ImageFont
import reuse as R
O=sys.argv[1]; D='build/scratch/ch2/and/'; f=ImageFont.load_default(16); H=ImageFont.load_default(24); T=ImageFont.load_default(30); C2='build/scratch/ch2/'
first=lambda L:next((p for g in L for p in sorted(glob.glob(g))),None)
def obj(k,p=0): n=f'{k:03d}_{p:02d}.png'; return first([C2+'round6/characters/'+n,C2+'redraw/'+n,C2+'round4/characters/*/'+n,'assets/imode_extract/sprites/characters/*/'+n])
def mon(k,p=0): n=f'mon{k}_{p}.png'; return first([C2+f'round{r}/imode_battle/'+n for r in(7,5,4)]+['assets/imode_battle/'+n])
op=lambda p:Image.open(p).convert('RGBA')
def cut(i): return i.crop(i.getbbox())
def cell(i):
    """the first picture of a walking sheet"""
    if i.size==(80,144): i=next(q for y in range(6) for x in range(5) for q in [i.crop((x*16,y*24,x*16+16,y*24+24))] if q.getbbox())
    if i.size in((120,144),(72,72)): i=i.crop((0,0,24,24))
    return cut(i)
def fit(I,i,x,y,w,h,top=5):
    i=cut(i); z=min(w/i.width,h/i.height,top); z=int(z) if z>=1 else z; i=i.resize((max(1,int(i.width*z)),max(1,int(i.height*z))),0); I.paste(i,(int(x+(w-i.width)/2),int(y+(h-i.height)/2)),i)
def grid(out,title,S,W=1560):
    I=Image.new('RGB',(W,7000),(58,74,58)); d=ImageDraw.Draw(I); d.text((14,10),title,font=T,fill='white'); y=56
    for h,c,ch,L in S:
        d.text((14,y),h,font=H,fill=(255,230,90)); y+=34; w=W//c
        for j,(t,i) in enumerate(L): x=j%c*w; Y=y+j//c*ch; d.rectangle((x+3,Y,x+w-3,Y+ch-6),fill=(86,106,86)); d.text((x+7,Y+1),t,font=f,fill='white'); fit(I,i,x+6,Y+21,w-12,ch-30)
        y+=-(-len(L)//c)*ch+10
    I.crop((0,0,W,y)).save(out); print(out,y)
def rows(out,title,L,ch):
    """Android | ours | real i-mode | recoloured, two per line"""
    W=1640; I=Image.new('RGB',(W,64+-(-len(L)//2)*ch),(58,74,58)); d=ImageDraw.Draw(I); d.text((10,4),title,font=H,fill='white')
    for c in(0,1):
        for j,t in enumerate(('Android','ours','real i-mode','recoloured copy')): d.text((c*820+10+j*203,38),t,font=f,fill=(255,230,90))
    for j,(t,a,o,r) in enumerate(L):
        x=j%2*820; y=62+j//2*ch; d.rectangle((x+3,y,x+816,y+ch-6),fill=(86,106,86)); d.text((x+8,y+1),t,font=f,fill='white')
        for n,i in enumerate((a,o,r,R.recolour(cut(r),a))): fit(I,i,x+6+n*203,y+22,196,ch-32,6)
    I.save(out); print(out,I.size)
def sheets():
    s=open('tools/imode_art/missing_sheets.py').read(); g={}; exec(s[:s.index('def page(')],g); NM=g['NM']; CH=g['CH']; OB=[n for n in g['OB'] if n!=(174,0)]; al=g['al']; M=g['M']; M[131]=[0]
    REAL={172,198,225,234,80,81,131,164}
    nm=lambda k:([x for p in sorted(M[k]) for x in al[k,p]] or ['Pixie' if k==80 else 'Chocobo' if k==81 else '?'])[0]
    st=lambda k:'* ' if k in REAL else ''
    ch=[(f'{"* " if n==164 else ""}{n} {t}',cell(op(obj(n)))) for n,t in CH]; ob=[(st(n[0])+f'{n[0]}'+(f'_{n[1]}' if n[1] else '')+' '+NM.get(n[0],''),cell(op(obj(*n)))) for n in OB]
    grid(O+'_made1.png','ASSETS WE MADE 1: the field      * = built from real i-mode pixels',[(f'Characters ({len(ch)}; heads, bodies and poses mostly from real i-mode people)',6,150,ch),(f'Objects ({len(ob)})',8,135,ob)])
    en=sorted(M); grid(O+'_made2.png','ASSETS WE MADE 2: enemies      * = built from real i-mode pixels',[(f'{len(en)} enemies, {sum(map(len,M.values()))} sheets with their colours (+)',6,225,[(f'{st(k) if k!=164 else ""}{k} {nm(k)}'+(f' +{len(M[k])-1}' if len(M[k])>1 else ''),op(mon(k,min(M[k])))) for k in en])])
    z=lambda n,b=None:(lambda i:i.crop(b) if b else i)(op(glob.glob(f'assets/imode/*/sp/field_sprites/z11_{n}.png')[0])); m=lambda n:op(glob.glob(f'assets/imode/*/sp/monsters/m{n:03d}.png')[0])
    def tile(ch_,n,b):
        a=np.array(op(glob.glob(f'assets/imode/{ch_}*/sp/tilesets/{n}.png')[0]).crop(b)); a[(a[...,0]>240)&(a[...,1]<20)&(a[...,2]>240)]=0; return Image.fromarray(a)
    A=lambda k,p=0:(lambda i:cut(next(q for y in range(6) for x in range(5) for q in [i.crop((x*50,y*50,x*50+50,y*50+50))] if q.getbbox())) if i.size==(250,300) else cut(i))(op(f'{D}fldchr{k}_{p}.dat.png'))
    Q=[(9,3,'Castle','009',z('009')),(109,1,'Metal door','101',z('101')),(110,0,'Dark door','109',z('109')),(96,0,'Machines','103',z('103')),(187,0,'Orb','204',z('204')),(186,0,'Coin','effect 080',R.src('g2_080_00')),(170,0,'Boss in armour','199',z('199')),(205,0,'Boss in armour','199',z('199')),(165,0,'Red bird','monster 091',m(91)),(188,0,'Mouse','monster 005',m(5)),(182,0,'Horse','monster 099',m(99)),(184,0,'Ship','139',z('139',(0,0,112,40))),(127,0,'Fire flower','effect 072',R.src('g2_072_00').crop((14,16,56,44))),(202,0,'Flowers','091',z('091')),(128,0,'Crystal ball','204',z('204',(0,0,16,16))),(222,0,'Cactuar doll','monster 031',m(31)),(223,0,'Chocobo doll','011',z('011',(0,48,16,72))),(224,0,'Moogle doll','012',z('012',(0,0,16,24))),(220,0,'White pillar','tiles 18_0',tile('chapter1','z18_0',(64,160,96,192))),(195,0,'Anchor and chain','chain 100',z('100'))]
    rows(O+'_obj.png','OBJECTS WE MADE that have a comparable real i-mode drawing',[(f'{k}_{p} {t}   <- {s}',A(k,p),cell(op(obj(k,p))),r) for k,p,t,s,r in Q],170)
    E=[(138,104),(136,104),(140,89),(148,91),(46,92),(150,92),(45,69),(141,88),(67,108),(76,90),(142,105),(51,105),(62,74),(149,115),(126,85),(130,96),(7,27),(134,38),(58,109),(153,122)]
    rows(O+'_mon.png','ENEMIES WE MADE next to the closest real i-mode monster',[(f'{k} {nm(k)}   <- monster {n}',op(f'build/mon/mon{k}_{min(M[k])}.dat.png'),op(mon(k,min(M[k]))),m(n)) for k,n in E],215)
sheets()
