import os,subprocess,collections,random,numpy as np
from PIL import Image
from concurrent.futures import ThreadPoolExecutor
R='/home/you/projects/ffd-decomp'; os.chdir(R); O='build/scratch/ch2/sweep/'; M=collections.defaultdict(dict)
for l in open('build/scratch/ch2/maps.txt'):
    t=l.split()
    if t[0]=='map' and int(t[3])*int(t[4])>300: M[int(t[1])].setdefault((t[5],t[6],t[7],t[8]),int(t[2]))   # one map per tile sheet pair
J=[(s,m) for s in M for m in list(M[s].values())]; random.seed(1); seen=set(); K=[]
for s in sorted(M):
    for k,m in M[s].items():
        if k not in seen: seen.add(k); K.append((s,m))
def run(j):
    r=[]
    for k in('new','andr'):
        f=f'{O}q{j[0]}_{j[1]}_{k}.png'; p=subprocess.run(['nice','-n','19','build/scratch/ch2/bin/ffd_rel','--data','orig/android','--scene','field','--size','960x576','--chapter',str(j[0]),'--map',str(j[1]),'--no-encounters','--auto-quit','30','--mute','--screenshot',f]+(['--android-art'] if k=='andr' else []),capture_output=True,text=True,timeout=120,env={**os.environ,'SDL_VIDEODRIVER':'offscreen'})
        if p.returncode: return j,-1,0,0
        r.append(np.array(Image.open(f).convert('RGB')).astype(float).reshape(12,48,20,48,3).mean((1,3)))
    a,b=r; d=lambda s:np.stack([s[...,0]-s[...,1],s[...,2]-s[...,1]],-1); h=np.abs(d(a)-d(b)).mean(-1); e=np.abs(a-b).mean(-1); return j,float(np.sort(h.ravel())[-4]),float(e.max()),float((h>15).sum())
with ThreadPoolExecutor(3) as P: Q=list(P.map(run,K))
print(len(Q),'maps, one per tile sheet pair; failed',sum(q[1]<0 for q in Q),'| with 4+ blocks of a wrong tint',sum(q[1]>15 for q in Q))
for q in sorted(Q,key=lambda q:-q[1])[:16]: print('%d_%d'%q[0],[round(v) for v in q[1:]])
