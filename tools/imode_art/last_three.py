"""The poses of 131, 166 and 168 (no real i-mode character fits them: drawn, pixel grids; front = redraw.py) and the dog 164 (a recoloured copy
of the real i-mode dog, sheet 141, same nine poses). User 2026-12-15. Output: build/scratch/ch2/redraw/NNN_00.png (131: _00.._03)."""
import sys,glob; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, redraw as R, recolour as C
from PIL import Image
from PIL.PngImagePlugin import PngInfo
G=lambda t:[r for r in t.strip('\n').split('\n')]
front=lambda n:R.C[n][1].strip('\n').split('\n')
def over(rows,ch):
    r=list(rows)
    for y,t in ch.items(): r[y]=t+r[y][len(t):]
    return r
def from_(rows,y,t): return rows[:y]+G(t)
mir=lambda rows,y:[r if i<y else r[::-1] for i,r in enumerate(rows)]
B='.'*16
F=front(131); P131={}
P131[0,0]=F
P131[0,1]=from_(F,19,'''
..kgGGGGGstkvk..
.kgGGGGgkstkvvk.
.kGGGgkkkstkkkk.
.kkkkk.krrrk....
.......kkkkk....''')
P131[0,2]=from_(F,19,'''
...kgGGGstkkvvk.
..kgGGGkstkkkvk.
..kGGgkstkkrkk..
..kkkkrrrkkkk...
.....kkkkk......''')
P131[1,0]=G('''
......kkkkk.....
....kkHhhhHkk...
..kkkhhhhhhhHk..
.kyykhhhhhhhhk..
.koykhhhhhhhhHk.
.kyykhhhhhhhhhk.
..kkHhhhhhhhhHk.
...khhhhhhhhhhk.
...khhHhhhhHhhk.
...kHhHhhhhHhHk.
...kHhHhHhhHhHk.
...kDHhHhhHhHDk.
....kHDhHHhDHk..
...kkkHDhhDHkkk.
..kstskDHHDkstk.
..ksksGkDDkGksk.
..kstkGGGGGGktk.
...kstvvvvvvtsk.
...kkkgGGGGgkkk.
..kvkkGGGGGGsk..
..kvkkgGGGGgtk..
..kkkkkgGGGGkk..
....krrkkgGGk...
....kkkk..kkk...''')
P131[1,1]=from_(P131[1,0],19,'''
..kvkgGGGGGstk..
.kvkgGGGGGkstk..
.kkkGGGGgkkstk..
...kkkkkkrrrrk..
........kkkkkk..''')
P131[1,2]=from_(P131[1,0],19,'''
..kvktsGGGGGgk..
.kvvktskGGGGGgk.
.kkkktskkgGGGGk.
...krrrrkkkkkk..
...kkkkkk.......''')
H=G('''
.....kkkkk......
...kkhhhhHkk....
..khhhhhhkyyk...
.khhhhhhkyyoyyk.
.khhhhhhkyocoyk.
.khhDkhhkyyoyyk.
.khDGGkhhkyykhk.
.khDskkhhhkkhHk.
.kHkskwkhhhhhHk.
.kDksewthhHhhHk.
..kksssthHhhHHk.
...kksstqkhHhHk.
.....kkstkHhkHk.''')
P131[2,0]=H+G('''
....kksssskkkk..
...kGGGsstk.....
...kGGGGksstk...
....kgGGgkstk...
....kkvvsstkk...
....kGGgstkvk...
....kGGGkkgvvk..
....kGGgskgkvk..
....kGgstkkkkk..
....krrrrk......
....kkkkkk......''')
P131[2,1]=[B]+H+G('''
...kGGsssskkk...
...kGGGGksstk...
....kgGGgkstk...
....kvvvsstk....
....kGGgstkvkk..
...kstGGGkkgvvk.
..kstkkGGstkkvgk
.kstkkkkkkstkkkk
krrrk....krrrk..
kkkkk....kkkkk..''')
P131[2,2]=[B]+H+G('''
...kGGsssskkk...
...kGGGGksstk...
....kgGGgkstk...
....kvvvsstk....
....kGGgstkkk...
....kGGstGkkvvk.
...kstkstGGgkvk.
..kstkkkkstkgGk.
.krrrk..kkrrrkk.
.kkkkk....kkkk..''')
F=front(166); P166={(0,0):F}
P166[0,1]=from_(F,17,'''
.kpPkPppppPpPpk.
.kpPkppppppsstpk
kppstppppPtsuPk.
kpPukppppPuuPkk.
kPuukppppppkkk..
.kkkkPpppPPk....
....kkkkkkkk....'''); P166[0,2]=mir(P166[0,1],13)
P166[1,0]=G('''
....kkkkkkkk....
...kWWWWWWWWk...
.kkklWWWWWWlkkk.
kWWkmlWWWWlmkWWk
kWklkcCmmCcklkWk
kWkckcCCCCckckWk
klWkmWccccWmkWlk
.kkcmWWWWWWmckk.
.klWmlWWWWlmWlk.
.kWlkmmmmmmklWk.
.klWlkddddklWlk.
.kmlWkddddkWlmk.
..kkkkkttkkkkk..
...kkcCttCckk...
...kpcCccCcpk...
..kpppcCCcpppk..
.kpppPpccpPpppk.
.kppPkppppkPppk.
.kppkPppppPkppk.
kpppkppppppkpppk
kppPkppppppkPppk
kPuPkppppppkPuPk
.kkkkPppppPkkkk.
....kkkkkkkk....''')
P166[1,1]=from_(P166[1,0],19,'''
kpppkppppppkppk.
kppPkpppppPkPpk.
kPuPkppppPPkkk..
.kkkkPpppPkk....
....kkkkkkk.....'''); P166[1,2]=mir(P166[1,1],19)
H=G('''
..........kkkk..
....kkkkkkcklWk.
...kWWWWWkcCkWWk
..kWWWWWWWkckkWk
.kWWWWWWWlkCklWk
.kWWWWWWWlmkcklk
.kWlWWlWWlmkckk.
.kWlWlWlWlmkWlk.
.kWkkskkWlmklmk.
.kWkskwkWWlmkk..
.kWksestWWlmk...
.klkssstWlmk....
.klkkstkWlk.....''')
P166[2,0]=H+G('''
..kkkcsCckk.....
....kcCcppk.....
...kpcCpppPk....
...kpppPppPk....
....kppPpppk....
....kppPsspk....
....kppPtsuPk...
....kpppPuuPk...
....kppppPPppk..
....kppppppPPpk.
....kkkkkkkkkkk.''')
P166[2,1]=[B]+H+G('''
...kkcCcppkk....
...kpcCpppPk....
..kkppPpppPpk...
.ksspkpPpppPk...
.ktspkppPsspk...
..kkkpppPtsuPk..
....kppppPuuPk..
...kpppppPPpppk.
...kpppppppPPppk
...kkkkkkkkkkkkk''')
P166[2,2]=[B]+H+G('''
...kkcCcppkk....
...kpcCpppPk....
...kpppPppPk....
...kpssPppPk....
...kPtspppPk....
...kkuPppppPk...
....kpPppppPk...
....kppPpppPpk..
...kppppPpppPppk
...kkkkkkkkkkkkk''')
low={17:'...kkPppppPkPpk.',18:'....kppppppkPpk.',19:'....kpppppptsppk',20:'....kppppppkuPpk',21:'....kppppppkuuPk',22:'....kPppppPkkkk.'}
P166[0,4]=over(F,{6:'kkkk',7:'kssk',8:'kssk',9:'ktsk',10:'kttk',11:'kppk',12:'kpPk',13:'kppPkkcttckkkk..',14:'.kpppcCccCcpk...',16:'..kkpppccppkppk.',**low})
P166[1,4]=over(F,{9:'kkk',10:'kskk',11:'kssk',12:'ktspk',13:'.kkppkcttckkkk..',14:'..kppcCccCcpk...',15:'...kppcCCcpppk..',16:'...kkppccppkppk.',**low})
P166[0,3]=[B]*4+G('''
......kkkkk.....
....kkpppppk....
...kppPpppppk...
..kppPpppppPkk..
.kppPkppppppsk..
.kkkkpPpppPtsk..
.kstpcCCCCckkk..
.ktkcCssssCWkk..
..kksskkstWWlk..
..klssssWWWWlkk.
.klWtstWWWWWlck.
.kWWWWWWWWWlmCk.
.kWWWWWWWWlmkck.
.klWWWWWWllmWkk.
..klWWWWllmkWlk.
...kkllllmmklk..
.....kkkkkkkk...''')+[B]*3
F=front(168); P168={(0,0):F}
P168[0,1]=from_(F,17,'''
kwlkgGwrrwGgkkkk
kVVkgGwrrwGkwwlk
kstkgGwwwwGkVVk.
.kkkgGwkkwkstsk.
...kgGwlkkgktkk.
...kkwwlkkkkk...
....kkkkk.......'''); P168[0,2]=mir(P168[0,1],13)
P168[1,0]=G('''
.....kkkkkk.....
...kklwwwwlkk...
..klwwwwwwwwlk..
..kwwwwwwwwwwk..
.klwwwwwwwwwwlk.
.klwwwwwwwwwwlk.
.kollwwwwwwllok.
.kVvllllllllvVk.
kvVvVvllllvVvVvk
kVvVvVvVVvVvVvVk
kvVvVvVvvVvVvVvk
.kVvVvVvvVvVvVk.
..kVVvVvvVvVVk..
krkkGVVggVVGkkrk
krggggGggGggggrk
kkrrggggggggrrkk
kwkkrrggggrrkkwk
kwlkggrrrrggklwk
kVVkgggggggGkVVk
kstkggggggggktsk
.kkkgGggggGgkkk.
...kgGggggGgk...
...kkwwkkwwkk...
...kkkkkkkkkk...''')
P168[1,1]=from_(P168[1,0],17,'''
kwlkggrrrrggkwwk
kVVkggggggggkwlk
kstkggggggggkVVk
.kkkgGggggGkstsk
...kgGgggGgkktk.
...kkkkkwwwkkk..
.......kkkkk....'''); P168[1,2]=mir(P168[1,1],17)
H=G('''
....kkkkkk......
..kkwwwwwwkk....
.klwwwwwwwwlk...
.kwwwwwwwwwwk...
.kyyyywwwwwwlk..
kyyyyyyywwwlkvk.
kyYyYyyYyllkvVvk
koYoYYyYyYkvVvk.
.kkkskkYyokVvVk.
..kskwtYoskVvVk.
..ksbstsotkvVvk.
..kssssttkvVvk..
...kktttkvVvkk..''')
P168[2,0]=H+G('''
...kwwkvVvgrrk..
...kwgvVGggrk...
...kwGggkwwlk...
...kwGggkwwlk...
...krGggkwwlk...
...kwGggkVVVk...
...kwGggksstk...
...kwGgggktkk...
...klGggggGk....
...kkwwwlkkk....
....kkkkkk......''')
P168[2,1]=[B]+H+G('''
...kwwkvVvgrrk..
..kkwgvVGggrk...
.kwkwGggkwwlkk..
kwlkrGgggkwwlk..
kVVkwGggggkVVVk.
kstkwGgggggksstk
.kkkwwkGggggktk.
..kwwlkkGgggGkk.
.kwwlkk.kkkwwwk.
.kkkkk....kkkkk.''')
P168[2,2]=[B]+H+G('''
...kwwkvVvgrrk..
...kwgvVGggrk...
...kwwwGkggrk...
..kwwlkGgggGk...
..kVVkwGggggGk..
..ksskwwGggggGk.
...kkwwkkGggggk.
..kwwlkkkkkGgkk.
.kwwlk...kwwlk..
.kkkkk...kkkkk..''')
low={15:'...kggVwwVggrkwk',16:'...kgGwwwwGgkwwk',17:'...kgGwrrwGgklwk',18:'...kgGwrrwGgkVVk',19:'...kgGwwwwGgktsk',20:'...kgGwkkwGgkkk.'}
P168[0,4]=over(F,{3:'kkkk',4:'kssk',5:'kssk',6:'ktsk',7:'ktsk',8:'kVVk',9:'kwwk',10:'kwwkk',11:'kwwl',12:'kwwwV',13:'.kwwkV',14:'..kwwV',**low})
P168[1,4]=over(F,{7:'kkk',8:'kskk',9:'kssk',10:'ktsV',11:'.kVV',12:'.kwwV',13:'..kwwV',14:'...kwV',**low})
P168[0,3]=[B]*2+G('''
..kkk.....kkk...
.kwwlk...kwwlk..
.kwwwk...kwwwk..
..kwwlk.klwwk...
..kkwwwkwwwkkk..
.kgkGwwrwwGkgkk.
kggkgGwrwGgkggsk
kstkrrGwGrrkkstk
.kkvrrggggrrvkk.
.kvVkssttsskVvk.
.kvVksssssskVvk.
.kVkskksskkskVk.
..kkYssssssYkk..
..kyyYssssYyyk..
..kyyyYYYYyyyk..
..kwwyyyyyywwk..
..klwwwwwwwwlk..
...klwwwwwwlk...
....kkllllkk....
......kkkk......''')+[B]*2
def closed(rows,r):
    o=list(rows); sk=lambda t:''.join('s' if i in(5,6,9,10) else c for i,c in enumerate(t)); o[r]=sk(o[r]); o[r+2]=sk(o[r+2]); o[r+1]=''.join('k' if i in(5,6,9,10) else c for i,c in enumerate(o[r+1])); return o
P166[2,3]=closed(P166[0,0],9); P168[2,3]=closed(P168[0,0],8)
EXTRA={166:{'d':'717684'}}
def grid(n,rows,pal):
    assert len(rows)==24,(n,len(rows)); o=np.zeros((24,16,4),np.uint8)
    for y,r in enumerate(rows):
        assert len(r)==16,(n,y,r,len(r))
        for x,c in enumerate(r):
            if c!='.': o[y,x]=[*C.hx(pal[c]),255]
    return o
# the dancer's other three colour versions: her hair, dress, sash and flower as on Android's sheets (median at the places of each colour)
def palettes131():
    base={**R.C[131][0]}; a0=np.array(Image.open('build/scratch/ch2/and/fldchr131_0.dat.png').convert('RGBA')).astype(int); out=[base]
    for p in(1,2,3):
        a=np.array(Image.open(f'build/scratch/ch2/and/fldchr131_{p}.dat.png').convert('RGBA')).astype(int); q={}
        for k,h in base.items():
            d=np.abs(a0[...,:3]-C.hx(h)).sum(-1); d[a0[...,3]<128]=999; m=d<=max(d.min(),0)+18; q[k]='%02x%02x%02x'%tuple(int(v) for v in np.median(a[m][:,:3],0)); 
        out.append(q)
    return out
def sheet(n,P,pal):
    pal={**pal,**EXTRA.get(n,{}),'k':'101010'}; o=np.zeros((144,80,4),np.uint8)
    for (y,x),r in P.items(): o[y*24:y*24+24,x*16:x*16+16]=grid((n,y,x),r,pal)
    return o
def dog():
    a=np.array(Image.open(sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_141.png'))[0]).convert('RGBA')); o=a.copy(); m=a[...,3]>127; cols=sorted({tuple(p[:3]) for p in a[m]},key=lambda c:sum(map(int,c)))
    ramp=['3a2416','4e3220','6b4a2e','876340','a47c54','c09a6e','d8bb90','efdcb8']; g=[c for c in cols if sum(map(int,c))>60 and not(int(c[0])-int(c[2])>90)]
    for i,c in enumerate(g): o[(a[...,:3]==c).all(-1)&m,:3]=C.hx(ramp[round(i*(len(ramp)-1)/max(1,len(g)-1))])
    return o,len(g)
def save(o,n,why): i=PngInfo(); i.add_text('ffd-recreation',why); Image.fromarray(o).save(R.OUT+n+'.png',pnginfo=i)
if __name__=='__main__':
    for i,q in enumerate(palettes131()): save(sheet(131,P131,q),f'131_{i:02d}','drawn in the i-mode style (no i-mode sheet in any dump)')
    for n,P in((166,P166),(168,P168)): save(sheet(n,P,R.C[n][0]),f'{n}_00','drawn in the i-mode style (no i-mode sheet in any dump)')
    print('drawn',{131:len(P131),166:len(P166),168:len(P168)})
