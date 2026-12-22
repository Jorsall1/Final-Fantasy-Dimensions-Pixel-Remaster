import sys,os,glob,json,collections,numpy as np
sys.argv=['x']; import io,contextlib
with contextlib.redirect_stdout(io.StringIO()): exec(open('build/scratch/ch2/tiles.py').read())
from PIL import ImageDraw
sib=collections.defaultdict(list)
for f in glob.glob(D+'mc*.png'):
    k,p=map(int,re.findall(r'\d+',os.path.basename(f))); sib[k].append(p)
def zz(n): 
    f=f'assets/imode_chips/mc{n}.txt'; return open(f).read().strip() if os.path.exists(f) else None
cache={}
def ac(n):
    if n not in cache: cache[n]=chips(f'{D}mc{n}.dat.png',32)[0]
    return cache[n]
icache={}
def ic(n):
    if n not in icache: icache[n]=chips(f'assets/imode_chips/mc{n}.png',16)[0]
    return icache[n]
hits={(n,i):(lb,sc) for n,i,c,lb,sc in ex}
made=collections.Counter(); cells=collections.Counter(); left=collections.Counter(); new=collections.defaultdict(dict); pv=[]
for nme,u in use.items():
    if not os.path.exists(f'{D}mc{nme}.dat.png'): continue
    k,p=map(int,nme.split('_')); z=zz(nme) or '0'*256
    for i,c in u.items():
        A=ac(nme)
        if i>=len(A) or A[i][...,3].max()<128 or z[i]!='0': continue
        got=None
        for q in sorted(sib[k]):
            if q==p: continue
            zq=zz(f'{k}_{q}'); B=ac(f'{k}_{q}')
            if not zq or zq[i]=='0' or i>=len(B): continue
            a,b=A[i],B[i]; ma,mb=a[...,3]>127,b[...,3]>127
            if (ma!=mb).mean()>.01: continue
            # every colour of b must map to one colour of a (a true palette swap)
            votes=collections.defaultdict(collections.Counter)
            for s,t in zip(map(tuple,b[mb&ma][:,:3].astype(int).tolist()),map(tuple,a[mb&ma][:,:3].astype(int).tolist())): votes[s][t]+=1
            n=sum(sum(v.values()) for v in votes.values()); w=sum(v.most_common(1)[0][1] for v in votes.values())
            if n==0 or w/n<.97: continue
            S=np.array(list(votes),float); R=np.array([v.most_common(1)[0][0] for v in votes.values()],float)
            o=ic(f'{k}_{q}')[i].copy(); m=o[...,3]>127
            if not m.any(): continue
            j=np.abs(o[m][:,None,:3]-S[None]).sum(-1).argmin(1); o[m,:3]=R[j]; got=('swap',f'{k}_{q}',o); break
        if not got and (nme,i) in hits and hits[(nme,i)][1]>=.93:
            (f,j),sc=hits[(nme,i)]; o=chips(f,16)[0][j].copy(); h=half(A[i])
            mm=(h[h[...,3]>127][:,:3].mean(0)-o[o[...,3]>127][:,:3].mean(0))
            if np.abs(mm).mean()<14: got=('content %.2f'%sc,os.path.basename(os.path.dirname(f))+'/'+os.path.basename(f),o)
        if got: made[got[0][:4]]+=1; cells[got[0][:4]]+=c; new[nme][i]=got; pv.append((c,nme,i,A[i],got))
        else: left[nme]+=c; made['left']+=1; cells['left']+=c
print(dict(made),dict(cells),'all cells',sum(sum(u.values()) for u in use.values())); print('left by sheet',left.most_common(16))
os.makedirs('build/scratch/ch2/staged/chips',exist_ok=True)
for n,d in new.items():
    f=f'assets/imode_chips/mc{n}.png'; o=Image.open(f).convert('RGBA') if os.path.exists(f) else Image.new('RGBA',(256,256))
    z=list(zz(n) or '0'*256)
    for i,g in d.items(): o.paste(Image.fromarray(g[2].astype(np.uint8)),(i%16*16,i//16*16)); z[i]='5' if g[0]=='swap' else '6'
    o.save(f'build/scratch/ch2/staged/chips/mc{n}.png'); open(f'build/scratch/ch2/staged/chips/mc{n}.txt','w').write(''.join(z)+'\n')
print('sheets',len(new),{n:len(d) for n,d in new.items()})
for kind in('swap','cont'):
    q=[x for x in sorted(pv,key=lambda x:-x[0]) if x[4][0].startswith(kind)][:180]; o=Image.new('RGB',(18*72,10*48),(90,0,90)); d=ImageDraw.Draw(o)
    for m,(c,n,i,a,g) in enumerate(q):
        x,y=m%18*72,m//18*48
        for j,s in enumerate((Image.fromarray(a.astype(np.uint8)),Image.fromarray(g[2].astype(np.uint8)).resize((32,32),0))): o.paste(s,(x+j*34,y+12),s)
        d.text((x,y),f'{n}:{i}',fill='white')
    o.save(f'build/scratch/ch2/chips_{kind}.png')
