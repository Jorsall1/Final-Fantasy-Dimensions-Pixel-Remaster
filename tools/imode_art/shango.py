"""167 Shango around the side view the user found (2026-12-15, build/scratch/art/found/shango_side.webp; source not known yet, design and
size fit an i-mode sheet). Pose (2,0) = that figure pixel for pixel, without the soft shadow below it, its black outline in the i-mode
sheets' 101010. The other poses are drawn in its colours and style. Replaces shango_front.py's versions (kept as redraw/run2/167_dark.png)."""
import sys; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, redraw as R, last_three as T, shango_front as dark
from PIL import Image
G=T.G; B='.'*16
PAL={'k':'101010','a':'dee784','b':'b5bd5a','c':'f7ffb5','d':'de84ce','e':'bd6b5a','f':'a57318','g':'e7a56b','h':'a55a94','i':'9c9c4a','j':'6b6b31','l':'7b4239','m':'8c1829','n':'105a6b','o':'188494','p':'ffd68c','r':'734a00','s':'4a2921','w':'bd4252','B':'6b3963'}
SIDE=G('''
.....kkkkkk.....
...kkacibcakk...
..kaibbbbbacak..
.kacbaccabiicik.
.kbbaccabiajcbk.
kbaiddbbajacbjk.
kbbdkkdbcajjjk..
kdkklekdacbbk...
.kklcgekdcadhk..
..kggekdaahkkk..
..kwwmkhdhknk...
.knmmhkkkkoonk..
.kbkhkrboonabk..
..kfkfrsaaakkk..
..kffffrkleeklk.
...kfffrkgpgkek.
...kaskkmmgekpk.
....kffkggmkegk.
....kfakppgkgek.
.....klsepekek..
.....konkkkklk..
.....kkBhhk.k...
....kddhkdk.....
....kkkkkkk.....''')
F=G('''
.....kkkkkk.....
...kkbaccabkk...
..kibacccabbik..
..kbbaciicabbk..
.kibbaccccabbik.
.kibbbaiiabbbik.
.kjibbaccabbijk.
.kdjibbaabbijdk.
.kddhddaaddhddk.
.kdhkkkddkkkhdk.
.khdkckeekckdhk.
.kdkeggeeggekdk.
..kkmwkwwkwmkk..
kkkkgckggkcgkkkk
kaonkeggggeknoak
kcaokkrffrkkoack
kkkkkffffffkkkkk
kegkfffaafffkgek
kpgkrffffffrkgpk
kmmkkrffffrkkmmk
kppgksjaajskgppk
.kkkkonkknokkkk.
...khddkkddhk...
...kkkkkkkkkk...''')
P={(0,0):F,(2,0):SIDE}
P[0,1]=T.from_(F,18,'''
kpgkrffffffkkkkk
kmmkkrffffrkmmek
kppgksjaajskpppk
.kkkkonksskkppk.
...khddkkhhkk...
...kkkkkkkk.....'''); P[0,2]=T.mir(P[0,1],13)
P[1,0]=G('''
.....kkkkkk.....
...kkbaccabkk...
..kibaccccabik..
..kbbaccccabbk..
.kibbaciicabbik.
.kibbbaccabbbik.
.kjibbbaabbbijk.
.kdjibgppgbijdk.
.khdjigppgijdhk.
.kdhdjeggejdhdk.
..khdkleelkdhk..
..kkkleggelkkk..
kkkkegppppgekkkk
kaokgppppppgkoak
kcokgppgpppgkock
kkkegpgppgpgekkk
kegkgpgppgpgkgek
kpgkegpgpgpekgpk
kmmkegpgpggekmmk
kppkkegpgpekkppk
.kkksjegpejskkk.
...konkllknok...
...khddkkddhk...
...kkkkkkkkkk...''')
P[1,1]=T.from_(P[1,0],18,'''
kmmkegpgpggkkkkk
kppkkegpgpekmmek
.kkksjegpejkpppk
...konkllkkkkkk.
...khddkkhhkk...
...kkkkkkkk.....'''); P[1,2]=T.mir(P[1,1],12)
legs='''
..konkk..kkonk..
.kddhk....khdhk.
kdddhk....kdddk.
kkkkkk....kkkkk.'''
P[2,1]=[B]+SIDE[:13]+G('''
..kffffrkeeekkk.
.kkffffrkkgpeklk
kmmkafskkkkmmkek
kpgkkffjikkgppkk
kppkfaijjikkppgk
.kkkepkkkkepkkkk'''+legs)
P[2,2]=[B]+SIDE[:13]+G('''
..kffffrkekkkek.
..kfffkggekkegk.
...kfkmmekkkegk.
...kkppgkijkgpk.
...kapgkjijkegk.
..kepkkkkepkkkk.'''+legs)
low={17:'...kfff',18:'...krff',19:'....kr',20:'....ks',21:'....kon'}
P[0,4]=T.over(F,{4:'kkk',5:'kppk',6:'kppk',7:'kpgk',8:'kmmk',9:'kegk',10:'kegk',11:'kcak',12:'kaok',13:'konk',14:'..kok',15:'...kk',16:'....k',**low})
P[1,4]=T.over(F,{8:'kkk',9:'kpkk',10:'kppk',11:'kpgk',12:'kmmk',13:'kegk',14:'.kcak',15:'..kak',16:'...kk',**low})
P[2,3]=list(F); P[2,3][10]='.khdkkkeekkkdhk.'
M=str.maketrans(dict(a='a',b='i',c='b',O='p',P='g',Q='e',f='d',o='h',m='f',d='r',l='o',e='p',j='g',h='B'))
P[0,3]=[r.translate(M) for r in dark.P[0,3]]
if __name__=='__main__':
    # the user's choice (2026-12-15): front, back, waves, eyes closed and upside down = the dark version (shango_front.py); the sides = the found sprite
    d=T.sheet(167,dark.P,{**dark.PAL,'X':'88453b','Y':'6a3630'}); q=T.sheet(167,{k:v for k,v in dark.P.items() if k[0]==1 and k[1]<3 or k==(0,3)},dark.DARK); m=q[...,3]>0; d[m]=q[m]
    n=T.sheet(167,P,PAL); o=d.copy()
    for x in range(3): o[48:72,x*16:x*16+16]=n[48:72,x*16:x*16+16]
    T.save(o,'167_00','side view: a Shango sprite the user found (source unknown); other poses drawn around it in the i-mode style')
    a=np.array(Image.open('build/scratch/art/found/shango_side.webp').convert('RGBA'))[0:48:2,0:30:2]; s=o[48:72,:15]; m=s[...,3]>0; same=all(tuple(a[y,x,:3])==tuple(s[y,x,:3]) or tuple(a[y,x,:3])==(0,0,0) and tuple(s[y,x,:3])==(16,16,16) for y,x in zip(*np.nonzero(m)))
    print('Shango',len(P),'poses; figure equals the found sprite:',same,'| pixels left out (shadow):',int(((a[...,3]>0)&~m).sum()))
