"""Second run of the recoloured characters (user 2026-12-15: better hair, long hair, cape): every colour of the real i-mode sheet is given its
colour by hand, shade for shade, so the i-mode shading stays. Uses recolour.py's plan; the originals are only read. Output: redraw/NNN_00.png"""
import sys; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, recolour as C, redraw as R
from PIL import Image
from PIL.PngImagePlugin import PngInfo
def T(s): return dict(p.split('=') for p in s.split())
SK={183:('e6cbb8','cdb09b','aa8a75'),189:('fec7a3','e69b69','c07763'),190:('fec7a3','e69b69','c07763'),197:('fbc8a7','eba582','c3785f'),207:('f6c4a9','f09d83','c47e69'),171:('fec7a3','e69b69','b8764c')}
RED29=T('165198=b5454d 0d4484=98373a 2b66ad=d45856 043168=682424')
# 29: hair as it is (183) or red (190); scarf; robe (from its cape and tunic); legs
S29={183:T('365c48=4a6e5a 5d8670=5d8670 749c87=749c87 96b4a3=96b4a3 b7cdc1=b7cdc1'),190:T('365c48=8e7448 5d8670=bc9e65 749c87=d3b677 96b4a3=ebcf89 b7cdc1=f3dea4')}
B29={183:T('b7cdc1=6a8f7a 96b4a3=5d806c 749c87=4e6f5c 5d8670=42604f 365c48=365741 49482b=42604f 3a3920=2c4636 8a6a50=5d806c 77554e=8e88aa a07792=5d806c 5b344e=563a4a'),
     190:T('b7cdc1=ac5348 96b4a3=a04a40 749c87=8f4038 5d8670=7e342e 365c48=702722 49482b=8a3c34 3a3920=5a1e1a 8a6a50=ac5348 77554e=a8a29a a07792=ac5348 5b344e=3f4558')}
L29={183:T('b7cdc1=8a6a80 96b4a3=7a5a70 749c87=6c4a60 5d8670=634058 365c48=4a3040 49482b=365741 3a3920=2c4636 8a6a50=4e6f5c 5b344e=563a4a 77554e=563a4a a07792=634058'),
     190:T('b7cdc1=7a8298 96b4a3=666e84 749c87=565d74 5d8670=4a5064 365c48=323745 49482b=702722 3a3920=4a1814 8a6a50=8a3c34 5b344e=3f4558')}
M75={183:T('565b97=5d806c 414584=4e6f5c 323678=365741 1f215a=233b2b 443633=3f2836 554441=563a4a 705f5a=6c4a60 867b64=b4b0cc'),190:T('565b97=ac5348 414584=a04a40 323678=702722 1f215a=3e1210 443633=323745 554441=3f4558 705f5a=4a5064 867b64=d2cec4')}
H50=T('c45f38=b5454d db7c4c=d45856 6f3030=682424 a14431=98373a 3f3f64=3c3a30')
B50=T('3f3f64=3c4422 486480=5e6234 be9a79=c0a872 e4ca98=dcc690 fcf0b9=f0dca8 604b45=7a5016 c45f38=5e6234 db7c4c=6e7240 a14431=c0a872 6f3030=8a7848')
P50=T('c45f38=4a4650 db7c4c=57535e a14431=3a3740 6f3030=292424 3f3f64=292424 486480=3a3740 be9a79=b07a24 e4ca98=c98c30 fcf0b9=d89a3c 604b45=7a5016')
R190=T('3f3f64=7a2c26 486480=9a463d be9a79=7e342e e4ca98=9a463d fcf0b9=b05448 604b45=521511 6f3030=521511 c45f38=8a3c34 a14431=702722 db7c4c=9a463d')
H79=T('257761=a08826 389e83=c9b13c 57c19b=e6d684 145143=5c4a14')
B79=T('d2ce87=dad4d2 efeeb6=f8f4ee b3a96f=b8b2b4 827949=9a9496 443c2c=48311f b745f5=e88a20 257761=705e13 389e83=8d7a1f 57c19b=a89028 145143=48311f')
P79=T('257761=705e13 389e83=8d7a1f 57c19b=a89028 145143=4c3e10 d2ce87=dad4d2 efeeb6=f8f4ee b3a96f=8d7a1f 827949=6a4a30 443c2c=48311f b745f5=e88a20')
M76=T('c74b8f=406795 1a414c=213e61 518aaa=5685bb 71a9bc=6da5e4 35677a=406795 821d48=33557f cb9b4d=e0a262 ffebd5=ffefb2 f8c991=ffd694 82582b=a87848')
M16=T('335884=406795 173252=213e61 6993c4=6da5e4 4d78ac=5685bb')
H17=T('468c81=a4b2af 377c72=8a9895 1f544d=66747a 0e322e=404c54')
B17=T('468c81=c8b878 377c72=b4a45f 1f544d=93824a 0e322e=6c5c34 10184e=263c26 1e2976=3c5c38 3c4586=55784e afafaf=c8b878 827d76=8c7a46 504f4f=5d4f2c e6e6e6=f0f0f0')
P17=T('468c81=93824a 377c72=6a4424 1f544d=5a381e 0e322e=3c2614 10184e=333a5e 1e2976=4a5084 3c4586=5c639c afafaf=93824a 827d76=6c5c34 504f4f=4a3c22')
def table(n,b,k,y,x):
    up=k==(0,3); lie=k[0]==5; back=k[0]==1; m={}
    if b==29:
        m={**(RED29 if n==190 else {}),'45705a':'365741' if n==183 else '702722'}; top=12 if back else 14
        keep={'45705a':m['45705a']}; m.update(B29[n]); m.update(L29[n] if (y<5 if up else (x>22 if lie else y>=20)) else B29[n] if (y>=top or up or lie) else {**B29[n],**S29[n]}); m.update(keep)
        if y<11 and x<10 and not up and not back and not lie: m['49482b']='49482b' if n==183 else '3c3a30'
    elif b==75: m=M75[n]
    elif b==50:
        if n==190:
            sash=k[0]==1 and y==16 or k[0]==2 and y in(14,15) and x<=9
            if up: m={**R190,**(H50 if y>=13 else {}),**T('604b45=4a5064 be9a79=666e84')}
            elif y<11+(k[0]==2 and k[1]>0): m=H50
            elif y>=17 and (k[0]==2 or 4<=x<=11): m={**R190,**T('604b45=4a5064 be9a79=7a8298')}
            elif k[0]==2 and y>=16: m=R190
            else: m={**R190,**T('6f3030=323745 c45f38=4a5064 a14431=3f4558 db7c4c=565d74')}
            if sash: m={**m,'3f3f64':'d2cec4'}
        else: m={**B50,**H50} if y<12 else P50 if y>=18 or (y>=16 and 4<=x<=11) else B50
    elif b==79:
        m={**B79,**H79} if (y>=9 if up else y<14) else P79 if (y<6 if up else y>=19) else B79
        if up and y<9 and (x<=4 or x>=9): m={**P79,**T('d2ce87=6a4a30 efeeb6=7e5a3c b3a96f=5c4028 827949=6a4a30')}
        if k[0]==2 and 13<=y<19: m={**m,'443c2c':'546dbd'}
    elif b==76:
        m=M76
        if k[0]==0 and y>=12: m={**M76,**T('1a414c=e0a262 35677a=ffd694 518aaa=ffd694 71a9bc=ffefb2 821d48=e0a262')}
    elif b==16: m=M16
    elif b==17: m={**B17,**H17} if (y>=13 if up else y<12) else P17 if (y<6 if up else y>=20) else B17
    return m
def paint(n,b,k):
    a=C.real(b); w=32 if k==(5,0) else 16; c=a[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+w].copy(); o=c.copy()
    for y,x in zip(*np.nonzero(c[...,3]>127)):
        h='%02x%02x%02x'%tuple(c[y,x,:3])
        if h=='101010': continue
        if h in C.SKIN: o[y,x,:3]=C.hx(SK[n][C.SKIN[h]]); continue
        if min(c[y,x,:3])>225 and y<12 and k[0]!=1: o[y,x,:3]=(240,240,240); continue
        m=table(n,b,k,y,x); o[y,x,:3]=C.hx(m.get(h,h))
    return o
BACK171='''
.....kkkkkk.....
...kkaaAaaAkk...
..kAaaaAaaaaAk..
.kAaaAAaaaAaaAk.
.kAaAaaaAAaaaAk.
.kDAaaaaaaaaADk.
.kkDggggggggDkk.
..kDaaAaaAaaDk..
..kAaaAaaAaaAk..
..kAaAAaaAAaAk..
..kAAaAaaAaAAk..
..kDAAAAAAAADk..
.kgkDADAADADkgk.
kgggkDDDDDDkgggk
kggggGGGGGGggggk
kgGgggGggGgggGgk
kgGgggGggGgggGgk
kgGgggGggGgggGgk
kGGggGGggGGggGGk
kGzGgGzGGzGgGzGk
kzzGGzzGGzzGGzzk
.kkkzzkkkkzzkkk.
...kkBBkkBBkk...
....kkkkkkkk....'''.strip().split('\n')
# 207's hair is up (user 2026-12-15): a bun high on the back, a lock on each side, the neck bare. No real i-mode character has it: drawn.
P207=dict(zip('1234stqwWYymno',('406795','213e61','6da5e4','5685bb','f6c4a9','f09d83','c47e69','f0f0f0','ffffff','ffefb2','ffd694','e0a262','a87848','ff9f7e')))
BUN_BACK='''
......kkkk......
....kk3333kk....
...k43333334k...
..k4333443334k..
..k3343333433k..
.k433433334334k.
.k443433334344k.
.k434143341434k.
k43411144111434k
k43112111121134k
k43k12222221k34k
k34kq122221qk43k
.k41kk2ss2kk14k.
..k1kWssssWk1k..
...kkYWWWWYkk...
..kYYyYYYYyYYk..
.kYYnyYYYYynYYk.
.kYYkyYYYYykYYk.
.kYykyYYYYykyYk.
.kWykyoYYoykyWk.
.kWWkoYooYokWWk.
.kkWkyYYYYykWkk.
...kkyyYYyykk...
....kkkkkkkk....'''.strip().split('\n')
BUN_STEP=dict(zip(range(18,24),('.kYykyYYYYyyWWk.','.kWykyoYYoyssWk.','.kWWkoYooYotsWk.','.kkWkyYYYYykkkk.','...kkyyYYyyk....','....kkkkkkkk....')))
# side: the face and the front lock are the real 16's (the approved front's head), the bun and the dress drawn
BUN_HEAD='''
......kkkk......
....kk4333kkk...
..kk13333433kkk.
.k1433433334433k
.k43443333k4333k
.k311q4343k3334k
.k42tq43341k441k
k41ksk243411k11k
k42kskw134412kk.
k12ks2sq23421k..
.k2kssst2421k...
..k1kst132k2k...
..k1kkst2k2k....'''.strip().split('\n')
BUN_BODY={(2,0):'''
....kWssWYkk....
...koWWWYYYk....
...kYYoYYYYyk...
...kmyyYYYYyk...
....kmYmYYYyk...
....kYYmWWYyk...
....kYYmsWWyk...
....koYYstWWyk..
....kYoYnnWWyyk.
....kyYYYnyyyyk.
....kkkkkkkkkkk.''',(2,1):'''
...kWssWYYkkk...
..koWWWYYYYyk...
..kkYoYYmYYYyk..
.kssmyyYmYYYyk..
.ktsWkmYmWWYyk..
..kkWkYYmsWWyk..
....kYoYYstWWyk.
...kyYYoYYnWWyyk
...kyyYYYYYyyyyk
....kkkkkkkkkkk.''',(2,2):'''
...kWssWYYkkk...
...koWWWYYYyk...
...kYoYYYYYyk...
...kmyYWYYYyk...
...kssWWYYYyk...
...ktsWYYYYyk...
....kmWYYYYyyk..
...kyYnoYYoYyykk
...kyyYnYYYYyyyk
....kkkkkkkkkkk.'''}
# her front steps, on the approved front: one hand comes forward
STEP207={16:'.kYYyYYooYYyYYk.',17:'.kYykyYYYYyyWWk.',18:'.kWWkmyyyymssWk.',19:'.kWskyYYYYytsWk.',20:'.kWtsYYooYYkkkk.',21:'.knkYYoYYoYYk...',22:'..kkyYYYYYYyk...',23:'....kkkkkkkk....'}
# the boy's two waves, over the approved front: the hand and arm drawn after Android's
_low={16:'...kWWunnuWWWk..',17:'...kWWuaauWLWk..',18:'...kLWunnuWkWWk.',19:'...kkuunnuukLLk.',20:'....kkyyyyktsk..'}
WAVE197={(0,4):{6:'.kkkdctcddcdck..',7:'ksstkbsbcdbcdk..',8:'ksssktstbcqbdk..',9:'ktssksssqbtbck..',10:'.ktsqkksskkqbk..',11:'.kLLkwksskwsqk..',12:'.kWWLsessesqk...',
  13:'.kLWWtsssstk....',14:'..kWWktqqtkk....',15:'..kLWunnnnuWk...',**_low},
 (1,4):{8:'kkkdbtstbcqbdk..',9:'kstkbsssqbtbck..',10:'kssskkksskkqbk..',11:'.ktskwksskwsqk..',12:'..kLLsessesqk...',13:'..kWWtsssstk....',14:'..kLWWtqqtkk....',**_low}}
def bun(k):
    if k[0]==1:
        r=list(BUN_BACK)
        if k[1]:
            for y,q in BUN_STEP.items(): r[y]=q
        if k[1]==2: r[16:]=[q[::-1] for q in r[16:]]
    else: r=(['.'*16] if k[1] else [])+BUN_HEAD+BUN_BODY[k].strip().split('\n')
    return grid(207,r,P207)
def grid(n,rows,pal=None):
    pal={**(pal or R.C[n][0]),'k':'101010'}; o=np.zeros((24,16,4),np.uint8); assert len(rows)==24,len(rows)
    for y,r in enumerate(rows):
        assert len(r)==16,(y,r)
        for x,c in enumerate(r):
            if c!='.': o[y,x]=[*C.hx(pal[c]),255]
    return o
def rgb(h): return [*C.hx(h),255]
def strands(c,ramp,bottom):
    """a head seen from behind: light on the crown, darker strands towards the tips (the real sheets 50, 53 and 181 do it so)"""
    o=c.copy(); H=[tuple(C.hx(h)) for h in ramp]; m=np.array([[tuple(p[:3]) in H and p[3]>127 for p in r] for r in c]); m[bottom+1:]=False
    for y,x in zip(*np.nonzero(m)):
        xs=np.nonzero(m[y])[0]; e=min(x-xs.min(),xs.max()-x); d=bottom-y; t=2
        if e==0 or d<=1: t=0
        elif d<=3: t=0 if x%3==1 else 1
        elif d<=6: t=1 if x%3==1 or e==1 else 2
        elif e==1 and d<9: t=1
        if y<=3 and e>=2 and x%4 in(1,2): t=2
        o[y,x,:3]=H[t]
    return o
def specks(c):
    """pixels that touch the figure only by a corner go"""
    o=c.copy(); m=c[...,3]>127; seen=np.zeros(m.shape,bool)
    for y,x in zip(*np.nonzero(m)):
        if seen[y,x]: continue
        st=[(y,x)]; seen[y,x]=True; P=[]
        while st:
            q=st.pop(); P.append(q)
            for a,b in((0,1),(0,-1),(1,0),(-1,0)):
                r=(q[0]+a,q[1]+b)
                if 0<=r[0]<24 and 0<=r[1]<16 and m[r] and not seen[r]: seen[r]=True; st.append(r)
        if len(P)<5:
            for q in P: o[q]=0
    return o
# The ponytail of 189 and 190 (user 2026-12-15: no tube, and it moves in the walk): a hair tie, then a drop that swings, as Android's.
# (row, first column, pixels): T tie, 1 2 3 4 the hair, k outline; side views: rows from the top of the head
TAIL={(1,0):[(8,6,'3TT3'),(9,6,'4224'),(10,6,'4224'),(11,6,'4214'),(12,6,'4134'),(13,7,'44')],
      (1,1):[(8,6,'3TT3'),(9,6,'4224'),(10,7,'4224'),(11,7,'4224'),(12,8,'4214'),(13,9,'434'),(14,10,'4')],
      (2,0):[(7,11,'Tk'),(8,11,'21k'),(9,11,'421k'),(10,11,'k21k'),(11,12,'31k'),(12,12,'k3k'),(13,13,'k')],
      (2,1):[(7,11,'Tkk'),(8,11,'221k'),(9,11,'k421k'),(10,12,'k421k'),(11,13,'k3k'),(12,14,'k')],
      (2,2):[(7,11,'Tk'),(8,11,'22k'),(9,11,'k21k'),(10,12,'421k'),(11,12,'k31k'),(12,13,'k3k'),(13,14,'k')]}
SCARF={1:[(10,4,'kOooooOk'),(11,3,'kOooooooOk'),(12,3,'kOOOooOOOk')],2:[(10,2,'kOooooooOk'),(11,2,'koooooOOOk'),(12,3,'kOoooOOk')]}
def ponytail(c,n,k):
    pal={'1':'b5454d','2':'d45856','3':'98373a','4':'682424','k':'101010','T':'a09a50' if n==189 else 'bc9e65','O':'bc9e65','o':'ebcf89'}; dy=1 if k[0]==2 and k[1] else 0
    if n==183: pal={'1':'2b66ad','2':'3a78c2','3':'165198','4':'0d4484','k':'101010','T':'165198','O':'749c87','o':'b7cdc1'}
    L=list(SCARF[k[0]]) if n in(183,190) else []
    if k==(1,2): L+=[(y,16-x-len(t),t[::-1]) for y,x,t in TAIL[1,1]]
    else: L+=TAIL[k]
    for y,x,t in L:
        for i,q in enumerate(t):
            if 0<=x+i<16: c[y+dy,x+i]=rgb(pal[q])
def build(n):
    f=R.draw(n); st,ey,al=C.PLAN[n]; need=list(C.android(n)); o=np.zeros((144,80,4),np.uint8)
    if (5,1) in need: need=[k for k in need if k!=(5,1)]+[(5,2)]
    for k in need:
        if k==(0,0): c=f
        elif k in C.FRONT:
            b=ey if k==(2,3) else st
            if (C.cell(C.real(b),k)[...,3]>127).sum()<90: b=al
            rec=C.real(b).copy(); rec[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+16]=paint(n,b,k); c=C.step(f,C.real(b),rec,k,range(6,12) if k==(2,3) else range(12,24) if k in((0,1),(0,2)) else range(24))
        else:
            c=paint(n,al,k)
            if n==197 and k[0]==1:
                c[7:13,:2]=0; c[7:13,14:]=0; c=C.outline(c); c=strands(c,('a08826','c9b13c','e6d684'),12)
            if n==197 and k[0]==2:                     # a human head: the real i-mode boy 52 (79 is an elf), with a small round ear
                h=C.cell(C.real(52),k).copy(); t=2 if k[1]==0 else 3; H=T('90404d=c9b13c b25b68=e6d684 652836=a08826 3d1829=5c4a14')
                for y,x in zip(*np.nonzero(h[...,3]>127)):
                    q='%02x%02x%02x'%tuple(h[y,x,:3])
                    if q in C.SKIN: h[y,x,:3]=C.hx(SK[n][C.SKIN[q]])
                    elif q in H: h[y,x,:3]=C.hx(H[q])
                h[t+9,5,:3]=C.hx('48311f'); h[t+8,9]=rgb('fbc8a7'); h[t+9,9]=rgb('eba582'); c[t+6:t+11]=h[t+6:t+11]      # the smooth crown of 79, the human face and ear below it
            if n==207 and k[0] in(1,2): c=bun(k)
            if n==183 and k[0] in(1,2):                # the robe of 75 under the head and scarf of 29 (29 wears a cape, he does not)
                b=paint(n,75,k); cut=12 if k[0]==1 else 13+(k[1]>0); c[cut:]=b[cut:]
                if k[0]==1:
                    for x in range(4,12):
                        if c[16,x,3]>127: c[16,x]=rgb('b4b0cc' if x%5 else '9a94b4')
            if n in(189,190) and k[0] in(1,2) or n==183 and k[0]==1: ponytail(c,n,k)
            if n==171 and k[0]==1:
                r=list(BACK171)
                if k[1]:                              # the hem sways
                    r[17],r[18],r[19],r[20]='kgGgggGggGgggGgk','kGGgggGGggGggGGk','kGzGggGzGGzGgGzk','kzzGGGzzGGzzGGzk'
                    r[21],r[22],r[23]='.kkkzzzzkkzzkkk.','..kkkkkkkBBBk...','........kkkkk...'
                if k[1]==2: r[17:]=[q[::-1] for q in r[17:]]
                c=grid(n,r)
            if n==171 and k[0]==2:                     # the turban over the side view's head
                top=np.nonzero((c[...,3]>127).any(1))[0][0]; t=f[:7]; xs=np.nonzero((c[top+4:top+6,:,3]>127).any(0))[0]; dx=int(round((xs.min()+xs.max())/2-7.5))
                c[top:top+7]=0
                for y in range(7):
                    for x in range(16):
                        if t[y,x,3]>127 and 0<=x+dx<16: c[top+y,x+dx]=t[y,x]
                A=R.C[171][0]
                for y in range(top+7,top+14):              # the veil behind the face
                    for j,l in enumerate('AaAaD'):
                        x=9+dx+j
                        if x<15: c[y,x]=rgb('101010') if y==top+13 else rgb(A[l])
                    if 14+dx<16: c[y,14+dx]=rgb('101010')
                sk=[tuple(C.hx(h)) for h in SK[171]]; w=[0,0,0,0,1,1,1,1] if k[1] else [0]*8
                for i,y in enumerate(range(top+14,min(top+22,23))):   # the cape hangs behind him and swings out in the steps
                    e=min(15,13+dx+w[i]); e=e if k[1]!=2 else min(15,e+(i>5))
                    for x in range(10+dx+(i<2),e+1):
                        if tuple(c[y,x,:3]) in sk and c[y,x,3]>127: continue
                        c[y,x]=rgb('101010') if x==e else rgb(('b4a45f','c8b878','93824a','807140')[(x-10-dx+(i>4))%4])
                for x in range(10+dx,min(16,15+dx)): c[min(top+22,23),x]=rgb('101010')
        if n==207 and k in((0,1),(0,2)):
            c=f.copy(); g=grid(207,['.'*16]*16+[STEP207[y] for y in range(16,24)],P207); c[16:]=g[16:] if k==(0,1) else g[16:,::-1]
        if n==197 and k in WAVE197:
            r=R.C[197][1].strip('\n').split('\n')
            for y,q in WAVE197[k].items(): r[y]=q
            c=grid(197,r)
        if k==(2,3) and n in(171,190,197):                 # closed eyes on the approved face
            c=f.copy(); r={171:8,190:7,197:10}[n]; sk=rgb(SK[n][0])
            for x in(5,6,9,10): c[r,x]=sk; c[r+2,x]=sk; c[r+1,x]=rgb('101010')
        if k in((0,4),(1,4)) and n in(183,190):        # only the arm changes, never the face
            h=f.copy(); h[:,:5]=c[:,:5]; h[12:,5:6]=c[12:,5:6]; c=h
        if n==207 and k==(2,3):
            c=f.copy()
            for x in(5,6,8,9): c[8,x]=rgb(SK[207][0])
            for x in(5,6,9,10): c[9,x]=rgb(SK[207][0]); c[10,x]=rgb('101010')
            c[9,8]=rgb(SK[207][0])
        if k!=(0,0) and c.shape[1]==16: c=specks(c)
        o[k[0]*24:k[0]*24+24,k[1]*16:k[1]*16+c.shape[1]]=c
    return o
if __name__=='__main__':
    for n in C.PLAN:
        i=PngInfo(); i.add_text('ffd-recreation',f'recoloured copy of real i-mode characters {C.PLAN[n]}; front drawn in the i-mode style'); Image.fromarray(build(n)).save(R.OUT+f'{n}_00.png',pnginfo=i)
    print('written',list(C.PLAN))
