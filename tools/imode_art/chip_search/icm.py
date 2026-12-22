from comp import *; import pickle,sys
keys,use,cur,top,K,T,A,Lv,EA,EL,ET,P=pickle.load(open(W+'seam.pkl','rb'))
N=len(keys); E=EL.copy(); pick={}
nb=[[] for _ in range(N)]
for (a,b,o),c in P.items():
    if a==b: continue
    s,t=(1,0) if o==0 else (3,2); nb[a].append((b,s,t,c)); nb[b].append((a,t,s,c))
def lum(c):
    f=c.astype(float).reshape(-1,8,2,8,2,4).mean((2,4)); return f[...,:3].mean(-1).reshape(len(c),-1),f[...,3].reshape(len(c),-1)>127
LA,MA=lum(A);LL,ML=lum(Lv);LT,MT=lum(T)
def corr(i,x,m):
    k=MA[i]&m
    if k.sum()<12: return 0
    a,b=LA[i][k],x[k]
    if a.std()<4 or b.std()<4: return .6
    return float(np.corrcoef(a,b)[0,1])
def cov(i,m): return (MA[i]^m).mean()
def seam(i,e):
    if not nb[i]: return 0.,0.
    b=np.array([x[0] for x in nb[i]]);s=np.array([x[1] for x in nb[i]]);t=np.array([x[2] for x in nb[i]]);w=np.sqrt(np.array([x[3] for x in nb[i]],float))
    p,q,pa,qa=e[s],E[b,t],EA[i,s],EA[b,t]; ok=(p[...,3]*q[...,3]*pa[...,3]*qa[...,3])
    d=np.abs((p-q)-(pa-qa))[...,:3].mean(-1)*ok; n=ok.sum(1); u=n>0
    if not u.any(): return 0.,0.
    r=d.sum(1)[u]/n[u]; return float((r*w[u]).sum()/w[u].sum()),float(w[u].sum())
if __name__=='__main__':
    S0=np.array([seam(i,E[i])[0] for i in range(N)]); print('seam pct',np.percentile(S0,[50,75,90,95,99,99.8]))
    for it in range(6):
        ch=0
        for i in sorted(range(N),key=lambda i:-seam(i,E[i])[0]):
            c0,w=seam(i,E[i])
            if c0<12: continue
            dc=cur[i] if i not in pick else next(d for d,x in top[i] if x==pick[i]); best=(c0+.5*dc,None)
            r0=corr(i,LL[i],ML[i]) if i not in pick else corr(i,LT[pick[i]],MT[pick[i]])
            for d,x in top[i]:
                if d>cur[i]+6 or corr(i,LT[x],MT[x])<min(.75,r0-.1) or corr(i,LT[x],MT[x])<.35 or cov(i,MT[x])>max(.12,cov(i,ML[i])): continue
                c=seam(i,ET[x])[0]+.5*d
                if c<best[0]-(5 if i not in pick else 1) : best=(c,x)
            if best[1] is not None and best[1]!=pick.get(i): pick[i]=best[1];E[i]=ET[best[1]];ch+=1
        print(it,ch,len(pick))
        if not ch: break
    S1=np.array([seam(i,E[i])[0] for i in range(N)]); print('after',np.percentile(S1,[50,75,90,95,99,99.8]))
    C=collections.Counter(keys[i][0] for i in pick); print(C.most_common(60))
    print('worst left:',[(f'{keys[i][0]}:{keys[i][1]}',round(S1[i]),use[keys[i]]) for i in np.argsort(-S1)[:80]])
    print('sources', collections.Counter(K[x][0].split('/')[0] for x in pick.values()))
    pickle.dump((pick,S0,S1),open(W+'pick.pkl','wb'))
