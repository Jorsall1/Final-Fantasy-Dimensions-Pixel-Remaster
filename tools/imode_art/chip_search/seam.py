# candidates = the installed chip, i-mode tilesets, every installed chip of other sheets; seam score from the maps
from cand import *
keys,_,cur,top,K,T,A,Lv=pickle.load(open(W+'cand.pkl','rb'))
use=_
T2=[];K2=[]
seen={t.tobytes() for t in T}
for f in sorted(glob.glob(R+'assets/imode_chips/mc*.png')):
    s=os.path.basename(f)[:-4]; m=open(f[:-3]+'txt').read()
    for i,t in enumerate(imchips(f)):
        if m[i]=='0' or t.tobytes() in seen or not (t[...,3]>127).any(): continue
        seen.add(t.tobytes()); T2.append(t); K2.append((f'imode_chips/{s}.png',i))
T=np.concatenate([T,np.stack(T2)]); K=K+K2; print(len(K))
FT=feat(T).astype(np.float32); n2=(FT**2).sum(1); FA=feat(A).astype(np.float32); D=FT.shape[1]
top=[]
for i in range(0,len(keys),1000):
    d=n2[None]-2*FA[i:i+1000]@FT.T+(FA[i:i+1000]**2).sum(1)[:,None]; j=np.argpartition(d,16,1)[:,:16]
    top+=[sorted((float(np.sqrt(max(d[r,x],0)/D)),int(x)) for x in j[r]) for r in range(len(j))]
# edge means: side (L,R,T,B) x 4 pieces x rgb, over the outer 4 pixels
def edges(c):
    c=c.astype(float); m=(c[...,3:]>127)*1.; r=c[...,:3]*m; o=[]
    for s in range(4):
        sl=[(slice(None),slice(None),slice(0,4)),(slice(None),slice(None),slice(12,16)),(slice(None),slice(0,4)),(slice(None),slice(12,16))][s]
        x,w=r[sl],m[sl]
        if s>1: x,w=x.swapaxes(1,2),w.swapaxes(1,2)
        n=len(c); x=x.reshape(n,4,4,4,3).sum((2,3)); w=w.reshape(n,4,4,4,1).sum((2,3)); o.append(np.concatenate([x/np.maximum(w,1),(w>=12)*1.],-1))
    return np.stack(o,1)  # n,4,4,4
EA,EL,ET=edges(A),edges(Lv),edges(T)
idx={k:i for i,k in enumerate(keys)}
P=collections.Counter()
for m in load_maps():
    for L in m['L']:
        if L is None: continue
        for (a,b,o) in ((L[:,:-1],L[:,1:],0),(L[:-1],L[1:],1)):
            ok=(a>0)&(b>0)&(a<512)&(b<512); v,n=np.unique(a[ok]*512+b[ok],return_counts=True)
            for x,c in zip(v,n):
                p,q=divmod(int(x),512); P[idx[m['s'][p>>8],p&255],idx[m['s'][q>>8],q&255],o]+=int(c)
print(len(P),'pairs')
pickle.dump((keys,use,cur,top,K,T,A,Lv,EA,EL,ET,P),open(W+'seam.pkl','wb'))
