import os,re,sys,glob,struct,collections
from PIL import Image
sys.path.insert(0,os.path.expanduser('~/ffd-notes/tools/datafiles'))
import ffddump as F
d='build/scratch/obb'
rec=F.monster_recs(F.boot_sections(d)(8)); en=F.sysmsg(d,12,1)
have=set(os.path.basename(f)[3:-4] for f in glob.glob('assets/imode_battle/mon*.png'))
sheets=set(os.path.basename(f)[3:-8] for f in glob.glob('build/mon/mon*.png'))
recol=set(re.findall(r'^mon(\d+_\d+) .*recoloured',open('assets/imode_battle/report.txt').read(),re.M))
# body offsets of image s16 / palette: the pair that always names an existing sheet
cand=[]
for o in range(0,62):
    for e in ('>h',):
        ks=[(struct.unpack(e,r[1][o:o+2])[0],r[1][o+2]) for r in rec if r]
        ok=sum(f'{a}_{b}' in sheets for a,b in ks); cand.append((ok,len(set(ks)),o))
want={'Ankheg':8,'Tarantula':27,'Python':57}
W=[(r[1],want[en[i][1][0]]) for i,r in enumerate(rec) if r and en[i][1][0] in want]
ok=[(sum(struct.unpack('>h',r[o:o+2])[0]==w for r,w in W),c[0],o) for c in cand for o in [c[2]]]
ok.sort(reverse=True); print('offset (known hits, existing sheets, offset)',ok[:3],'of',len(W)); off=ok[0][2]
def mon(i): r=rec[i]; return f"{struct.unpack('>h',r[1][off:off+2])[0]}_{r[1][off+2]}"
for i,r in enumerate(rec):
    if r and en[i][1][0] in('Ankheg','Tarantula','Python'): print(en[i][1][0],mon(i))
b=open(d+'/form.bin','rb').read(); n=struct.unpack('<I',b[:4])[0]; so=list(struct.unpack(f'<{n}I',b[4:4+4*n]))+[len(b)]
enemies=collections.defaultdict(set)
for s in range(n):
    sec=b[so[s]:so[s+1]]
    if len(sec)<2: continue
    offs=[]; p=0; lim=len(sec)
    while p+2<=lim:
        o=struct.unpack('>H',sec[p:p+2])[0]
        if o: lim=min(lim,o)
        offs.append(o); p+=2
    for fid,o in enumerate(offs):
        if not o or fid==0 or o+4>len(sec): continue
        c=sec[o+3]
        for k in range(c):
            q=o+4+7*k
            if q+2>len(sec): break
            i=struct.unpack('>h',sec[q:q+2])[0]
            if 0<=i<len(rec) and rec[i]: enemies[s].add(i)
title=['Prologue','Dawn','Dragoon','Ranger','Bard','Dark Knight','Memorist','Dancer','Paladin','Ninja','Dusk','Finale 1','Finale 2','-','Ending','Gladiators']
# charas
def size(p): return Image.open(p).size
def cands(i,p):
    out=[]
    src=open('src/game/asset_override.cpp').read()
    for c in ['Chapter_1','Chapter_3','Chapter_4','Chapter_5','Postgame']: out.append(f'assets/imode_extract/sprites/characters/{c}/{i:03d}_{p:02d}.png')
    for bld in ['chapter1_v1.0.0','chapter3_v1.3.0','chapter4_v1.3.0','chapter5_v1.3.0','gladiators_hall_v1.7.0']:
        out.append(f'assets/imode/{bld}/sp/field_sprites/z11_{i:03d}'+('' if p==0 else f'_pal{p}')+'.png')
    return [f for f in out if os.path.exists(f)]
andr=set(os.path.basename(f)[6:-8] for f in glob.glob('build/chr/fldchr*.png'))
def chok(i,p):
    f=f'build/chr/fldchr{i}_{p}.dat.png'; aw,ah=size(f); A=Image.open(f).convert('RGBA').getchannel('A').getbbox()
    for c in cands(i,p):
        w,h=size(c)
        if (aw,ah)==(250,300):
            if (w,h)==(80,144) or (w in(48,64) and h==72) or (w,h)==(80,72): return True
        else:
            B=Image.open(c).convert('RGBA').getchannel('A').getbbox()
            if A and B and abs(2*(B[2]-B[0])-(A[2]-A[0]))<=4 and abs(2*(B[3]-B[1])-(A[3]-A[1]))<=4: return True
            if abs(2*w-aw)<=8 and abs(2*h-ah)<=8: return True
    return False
ch=collections.defaultdict(collections.Counter)
for l in open('build/scratch/ch2/charas.txt'):
    s,m,i,p=map(int,l.split())
    if f'{i}_{p}' in andr: ch[s][(i,p)]+=1
memo={}
tiles=collections.defaultdict(lambda:[0,0]); missT=collections.defaultdict(collections.Counter)
txt={}
def cov(n):
    if n not in txt:
        f=f'assets/imode_chips/mc{n}.txt'; txt[n]=open(f).read().strip() if os.path.exists(f) else '0'*256
    return txt[n]
for l in open('build/scratch/ch2/maps.txt'):
    t=l.split()
    if t[0]=='map': s=int(t[1]); im=[(t[5],t[6]),(t[7],t[8])]
    elif t[0]=='L' and t[2]!='-':
        for k in range(0,len(t[2]),4):
            c=int(t[2][k:k+4],16)
            if c==0: continue
            g=c>>8
            if g>1: continue
            nme='_'.join(im[g]); tiles[s][0]+=1
            z=cov(nme); 
            if (c&255)>=len(z) or z[c&255]=='0': tiles[s][1]+=1; missT[s][nme]+=1
print('%-12s %s'%('scenario','enemies:no-imode/all  sheets:missing/all(recol)  charas:missing/all  tile cells missing%'))
det={}
for s in range(16):
    e=enemies[s]; sh={mon(i) for i in e}; ms=sh-have; me=[i for i in e if mon(i) in ms]
    cc=ch[s]; 
    for k in cc:
        if k not in memo: memo[k]=chok(*k)
    mc=[k for k in cc if not memo[k]]
    a,bm=tiles[s]
    print('%2d %-12s  %d/%d   %d/%d (%d)   %d/%d (npcs %d/%d)  %.1f%%'%(s,title[s],len(me),len(e),len(ms),len(sh),len(sh&recol),len(mc),len(cc),sum(cc[k] for k in mc),sum(cc.values()),100*bm/max(a,1)))
    det[s]=(sorted({en[i][1][0]+'='+mon(i) for i in me}),sorted(mc),missT[s].most_common(5))
for s in (1,2,3): print(s,det[s])
other=set().union(*({mon(i) for i in enemies[s]} for s in range(16) if s not in(1,2)))
print('missing only in Dragoon:',sorted(({mon(i) for i in enemies[2]|enemies[1]}-have)-other))

im=lambda s:{k for k in ch[s] if not memo[k]}
print('missing sprites per scenario:',{title[s]:sorted(im(s)) for s in range(16) if s in(0,1,2,3)})
print('chara sheets missing that appear ONLY in Dawn/Dragoon:',sorted((im(1)|im(2))-set().union(*(im(s) for s in range(16) if s not in(1,2)))))
print('Dragoon enemies missing:',det[2][0]); print('Dawn enemies missing:',det[1][0])
for s in range(16): print(title[s],[x for x in det[s][0]][:60] if s in (7,9,10,11,12) else '')
print('--- corrected (monster sheets only)')
for s in range(16):
    sh={mon(i) for i in enemies[s] if int(mon(i).split('_')[0])<512}; e=[i for i in enemies[s] if int(mon(i).split('_')[0])<512]
    if sh: print(s,title[s],'missing',len(sh-have),'of',len(sh),'sheets;',sum(mon(i) not in have for i in e),'of',len(e),'enemies')
from PIL import ImageDraw
L=[(en_,'build/mon/mon%s.dat.png'%k if os.path.exists('build/mon/mon%s.dat.png'%k) else 'build/mon/mon0_0.dat.png') for en_,k in (x.split('=') for x in det[2][0]) if int(k.split('_')[0])<512]
L+=[('chr %d_%d x%d'%(a,b,ch[2][(a,b)]),f'build/chr/fldchr{a}_{b}.dat.png') for a,b in det[2][1]]
o=Image.new('RGB',(7*215,3*240),(90,90,90)); dr=ImageDraw.Draw(o)
for i,(n,f) in enumerate(L):
    a=Image.open(f).convert('RGBA'); full=a.size; a=a.crop(a.getchannel('A').getbbox() or (0,0,1,1)); a.thumbnail((205,215)); x,y=i%7*215,i//7*240
    o.paste(a,(x+3,y+16),a); dr.text((x+3,y+2),f'{n} {full}',fill='white')
o.save('build/scratch/ch2/dragoon_missing.png')
