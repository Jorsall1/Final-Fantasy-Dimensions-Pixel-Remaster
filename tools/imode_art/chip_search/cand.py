from comp import *
import pickle,re
M=load_maps()
use=collections.Counter()
for m in M:
    for L in m['L']:
        if L is None: continue
        v,n=np.unique(L,return_counts=True)
        for a,b in zip(v,n):
            if a and a>>8<2: use[m['s'][a>>8],int(a&255)]+=int(b)
def chips(im):
    a=np.array(im.convert('RGBA')); h=a.shape[0]//(a.shape[1]//16); t=a.shape[1]//16
    return a[:h*t].reshape(h,t,16,t,4).transpose(0,2,1,3,4).reshape(h*16,t,t,4)
def half(c): # 32->16
    f=c.astype(float).reshape(-1,16,2,16,2,4); m=(f[...,3:]>127)*1.; n=m.sum((2,4)); r=(f[...,:3]*m).sum((2,4))/np.maximum(n,1)
    return np.concatenate([r,(n>=2)*255.],-1)
def feat(c,n=8): # N,16,16,4 -> N, n*n*4  (colour premultiplied + coverage)
    k=16//n; f=c.astype(float).reshape(-1,n,k,n,k,4); m=(f[...,3:]>127)*1.; w=m.mean((2,4)); r=(f[...,:3]*m).mean((2,4))
    return np.concatenate([r,w*200],-1).reshape(len(c),-1)
def imchips(path):
    c=chips(Image.open(path)).copy(); mg=(c[...,0]>240)&(c[...,1]<20)&(c[...,2]>240); c[mg]=0; return c
def tiles():
    T=[];K=[];seen={}
    fs=sorted(glob.glob(R+'assets/imode_extract/tilesets/mobile/*/*.png'))+sorted(glob.glob(R+'assets/imode/*/sp/tilesets/*.png'))
    for f in fs:
        im=Image.open(f)
        if im.size[0]!=256: continue
        for i,t in enumerate(imchips(f)):
            h=t.tobytes()
            if h in seen or not (t[...,3]>127).any(): continue
            seen[h]=1; T.append(t); K.append((f[len(R+'assets/'):],i))
    return np.stack(T),K
def android(s): return half(chips(sheet('android',s)))
def live(s): return chips(sheet('live',s))[:,::2,::2]
if __name__=='__main__':
    T,K=tiles(); print(len(K),'i-mode tiles;',len(use),'used chips')
    FT=feat(T).astype(np.float32); n2=(FT**2).sum(1)
    keys=sorted(use); A=np.stack([android(s)[c] for s,c in keys]); FA=feat(A).astype(np.float32)
    Lv=np.stack([live(s)[c] for s,c in keys]); FL=feat(Lv)
    cur=np.sqrt(((FL-FA)**2).mean(1))
    top=[]
    for i in range(0,len(keys),1000):
        d=n2[None]-2*FA[i:i+1000]@FT.T+(FA[i:i+1000]**2).sum(1)[:,None]; j=np.argpartition(d,24,1)[:,:24]
        top+= [sorted((float(np.sqrt(max(d[r,x],0)/FT.shape[1])),int(x)) for x in j[r]) for r in range(len(j))]
    pickle.dump((keys,use,cur,top,K,T,A,Lv),open(W+'cand.pkl','wb'))
    b=np.array([t[0][0] for t in top]); print('cur err pct',np.percentile(cur,[50,75,90,95,99]),'best',np.percentile(b,[50,75,90,95,99])); print('gain>10:',(cur-b>10).sum(),'>20',(cur-b>20).sum())
    S=collections.Counter()
    for k,c,bb in zip(keys,cur,b):
        if c-bb>12: S[k[0]]+=1
    print(S.most_common(50))
