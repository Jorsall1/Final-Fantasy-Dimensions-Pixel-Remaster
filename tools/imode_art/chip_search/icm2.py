from icm import *
from cand import feat
def canon(c):  # the drawing without its colours
    v=c[...,0].astype(int)<<16|c[...,1].astype(int)<<8|c[...,2]; v=np.where(c[...,3]>127,v,-1).ravel(); _,f,inv=np.unique(v,return_index=True,return_inverse=True)
    r=np.empty(len(f),int); r[np.argsort(f)]=np.arange(len(f)); return r[inv].astype(np.uint8).tobytes()+bytes([len(f)])
def flat(c): return len(np.unique(c.reshape(-1,4),axis=0))<3
CT=[canon(t) for t in T]; CL=[canon(np.asarray(t,np.uint8)) for t in Lv]
byc=collections.defaultdict(list)
for x,h in enumerate(CT): byc[h].append(x)
inst={(k[0],k[1]):x for x,k in enumerate(K)}
# Android twins: same index in other palettes of the sheet, and any chip with the same light/dark picture
f=A.astype(np.float32); m=(f[...,3]>127); l=f[...,:3].mean(-1)*m; z=l.reshape(N,-1); z=z-z.mean(1)[:,None]; sd=np.sqrt((z**2).sum(1)); Z=z/np.maximum(sd,1e-3)[:,None]; mk=m.reshape(N,-1).astype(np.float32)
maskof={s:open(R+f'assets/imode_chips/{s}.txt').read() for s in {k[0] for k in keys} if os.path.exists(R+f'assets/imode_chips/{s}.txt')}
liv_android=np.array([np.abs(Lv[i].astype(float)-A[i])[...,:3].mean()<1 for i in range(N)])
cand=[None]*N
for a in range(0,N,1500):
    s=Z[a:a+1500]@Z.T; dm=(mk[a:a+1500]@(1-mk.T)+(1-mk[a:a+1500])@mk.T)/256
    for r in range(len(s)):
        i=a+r; D={CL[i]}
        if sd[i]>25:
            for j in np.nonzero((s[r]>.93)&(dm[r]<.04))[0]: D.add(CL[j])
        c=set()
        for h in D: c.update(byc.get(h,())[:400])
        cand[i]=[x for x in c if not flat(T[x])]
FA=feat(A).astype(np.float32); FT=feat(T).astype(np.float32)
print('candidates per chip',np.percentile([len(c) for c in cand],[10,50,90,99]))
def main():
    pick={}; E[:]=EL; S0=np.array([seam(i,E[i])[0] for i in range(N)]); cu=cur.copy(); cd=cur.copy()
    ds=[np.sqrt(((FT[c]-FA[i])**2).mean(1)) if c else [] for i,c in enumerate(cand)]
    for it in range(8):
        ch=0
        for i in sorted(range(N),key=lambda i:-seam(i,E[i])[0]):
            c0,w=seam(i,E[i]); gen=maskof.get(keys[i][0],'0'*256)[keys[i][1]] in '12' 
            if c0<(17 if gen else 14) and i not in pick: continue
            if liv_android[i] : lim=1e9
            else: lim=cur[i]+(0 if gen else 3)
            base=c0+.5*cd[i]; best=(base,None)
            for x,d in zip(cand[i],ds[i]):
                if d>lim or cov(i,MT[x])>max(.03,cov(i,ML[i])+.005): continue
                c=seam(i,ET[x])[0]+.5*d
                if c<best[0]-((9 if gen else 6) if i not in pick else .5): best=(c,x,d)
            if best[1] is not None and best[1]!=pick.get(i): pick[i]=best[1];E[i]=ET[best[1]];cd[i]=best[2];ch+=1
        print(it,ch,len(pick),flush=True)
        if not ch: break
    # undo what does not help at the end
    S1=np.array([seam(i,E[i])[0] for i in range(N)]); print('after',np.percentile(S1,[50,75,90,95,99,99.8]),'before',np.percentile(S0,[50,75,90,95,99,99.8]))
    print(collections.Counter(keys[i][0] for i in pick).most_common(40)); print('android now replaced',[keys[i] for i in pick if liv_android[i]])
    print('worst left:',[(f'{keys[i][0]}:{keys[i][1]}',round(S1[i]),use[keys[i]],maskof[keys[i][0]][keys[i][1]]) for i in np.argsort(-S1)[:60]])
    print(collections.Counter(K[x][0].split('/')[0] for x in pick.values())); pickle.dump((pick,S0,S1),open(W+'pick2.pkl','wb'))
main()
