import glob,re,os,sys,struct,collections,numpy as np
from PIL import Image,ImageDraw,ImageFont
D='build/scratch/ch2/and/'; T=ImageFont.load_default(32); H=ImageFont.load_default(24); f=ImageFont.load_default(16); W=1560; OUT='/tmp/claude-1000/s/896288895163/scratchpad/'
CH=[(129,'Dragoon'),(131,'Dancer (4 colours)'),(164,'Wolf cub'),(166,'Cocytus'),(167,'Shango'),(168,'Imperio'),(171,'Azhar'),(183,'Jinnai, no cape'),(189,'Tobikage, plain'),(190,'Tobikage, ninja'),(197,'Mysidia boy'),(207,'Sarah, coronation')]; C={n for n,_ in CH}
st={}
for p in glob.glob('assets/imode_extract/sprites/characters/*/*.png'):
    w=Image.open(p).info.get('ffd-standin'); n=tuple(map(int,os.path.basename(p)[:-4].split('_')))
    if w and n[0] not in C and 'REAL' not in w and n[0] not in(173,185): st[n]=1
for n in((172,0),(174,0),(176,0),(177,0),(179,0),(193,0),(194,0),(198,0),(198,1),(198,2),(201,0),(218,0),(225,0),(234,0)): st[n]=1
NM={9:'Castle',60:'Tower',96:'Statues/fires',109:'Metal door',110:'Dark door',121:'Egg',127:'Fire flower',128:'Crystal ball',130:'Wreck',165:'Red bird',170:'Bosses (dark)',172:'Brazier',174:'Slot machine',175:'Slot: 7',176:'Slot: BAR',177:'Pickaxe',178:'Cards',179:'Joystick',182:'Horse',184:'Ship/airship',186:'Coin',187:'Orb',188:'Mouse',191:'Pipe',192:'Floating isle',193:'Crystal',194:'Dark crystal',195:'Anchor',198:'Orbs',201:'Dome',202:'Flowers',203:'Small icons',205:'Bosses (dark)',208:'Tiara',218:'Portal',219:'Ship deck',220:'White pillar',221:'Jukebox',222:'Cactuar doll',223:'Chocobo doll',224:'Moogle doll',225:'Game balls',226:'Sol doll',227:'Aigis doll',228:'Dusk doll',229:'Sarah doll',230:'Nacht doll',231:'Alba doll',232:'Diana doll',233:'Glaive doll',234:'Pillar, lamp'}
OB=sorted(st); print('objects',len(OB),[k for k,_ in OB if k not in NM])
def first(n):
    i=Image.open(D+f'fldchr{n[0]}_{n[1]}.dat.png').convert('RGBA')
    if i.size==(250,300): i=next(q for y in range(6) for x in range(5) for q in [i.crop((x*50,y*50,x*50+50,y*50+50))] if q.getbbox())
    return i.crop(i.getbbox())
sys.path.insert(0,os.path.expanduser('~/ffd-notes/tools/datafiles')); import ffddump as F
d0='build/scratch/obb'; rec=F.monster_recs(F.boot_sections(d0)(8)); en=F.sysmsg(d0,12,1); want={'Ankheg':8,'Tarantula':27,'Python':57}; V=[(r[1],want[en[i][1][0]]) for i,r in enumerate(rec) if r and en[i][1][0] in want]; off=max(range(62),key=lambda o:sum(struct.unpack('>h',r[o:o+2])[0]==w for r,w in V)); al=collections.defaultdict(list)
for i,r in enumerate(rec):
    if r: al[struct.unpack('>h',r[1][off:off+2])[0],r[1][off+2]].append(en[i][1][0])
M=collections.defaultdict(list)
for p in glob.glob('assets/imode_battle/mon*.png'):
    if 'ffd-standin' in Image.open(p).info: k=tuple(map(int,os.path.basename(p)[3:-4].split('_'))); M[k[0]].append(k[1])
M.pop(131,None); EN=sorted(M); print('enemies',len(EN),'sheets',sum(map(len,M.values())))
found={95,97,99,94,102,147,103,104,113,117,118,128,129,137,152}; EF=[k for k in range(94,155) if k not in found and any(np.array(Image.open(p).convert('RGBA'))[...,3].any() for p in glob.glob(D+f'efcimg2_{k}_*.png'))]
def page(fn,title,S):
    I=Image.new('RGB',(W,6000),(58,74,58)); d=ImageDraw.Draw(I); d.text((14,10),title,font=T,fill='white'); y=58
    for h,cols,ch,L in S:
        d.text((14,y),h,font=H,fill=(255,230,90)); y+=36; w=W//cols
        for j,(t,i) in enumerate(L):
            x=j%cols*w; Y=y+j//cols*ch; d.rectangle((x+4,Y,x+w-4,Y+ch-7),fill=(86,106,86)); d.text((x+9,Y+2),t,font=f,fill='white'); z=min((w-18)/i.width,(ch-36)/i.height,4); z=int(z) if z>=1 else z; i=i.resize((max(1,int(i.width*z)),max(1,int(i.height*z))),0); I.paste(i,(int(x+(w-i.width)/2),int(Y+24+(ch-36-i.height)/2)),i)
        y+=-(-len(L)//cols)*ch+12
    I=I.crop((0,0,W,y)); I.save(OUT+fn); print(fn,I.size)
page('miss1.png','NO i-MODE ORIGINAL FOUND  1: field sprites (shown: Android)',[(f'Characters ({len(CH)})',6,190,[(f'{n} {t}',first((n,0))) for n,t in CH]),(f'Objects ({len(OB)})',8,150,[(f'{n[0]}'+(f'_{n[1]}' if n[1] else '')+' '+NM.get(n[0],''),first(n)) for n in OB])])
page('miss2.png','NO i-MODE ORIGINAL FOUND  2: enemies (shown: Android)',[(f'{len(EN)} enemies, {sum(map(len,M.values()))} sheets with their colour versions',6,250,[((lambda a:f'{k} '+(a[0] if a else '?')+(f'  +{len(M[k])-1}' if len(M[k])>1 else ''))([x for p in sorted(M[k]) for x in al[k,p]]),(lambda i:i.crop(i.getbbox()))(Image.open(f'build/mon/mon{k}_{min(M[k])}.dat.png').convert('RGBA'))) for k in EN])])
page('miss3.png','NO i-MODE ORIGINAL FOUND  3: spell effects and battle backgrounds (shown: Android)',[(f'Spell and hit effects ({len(EF)})',12,125,[(str(k),(lambda i:i.crop(i.getbbox()))(Image.open(sorted(p for p in glob.glob(D+f"efcimg2_{k}_*.png") if np.array(Image.open(p).convert("RGBA"))[...,3].any())[0]).convert('RGBA'))) for k in EF]),('Battle backgrounds (3)',4,250,[(b,Image.open(D+b+'.dat.png').convert('RGBA')) for b in('btlbg1_0','btlbg1_1','btlbg1_2',*[f'btlbg17_{i}' for i in range(5)],'btlbg19_0','btlbg19_1','btlbg19_2')])])
