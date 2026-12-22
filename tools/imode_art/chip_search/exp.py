import time; exec(open("edgesdef.py").read())
src=open('icm2.py').read().replace('\nmain()\n','\n'); exec(src)
from cand import imchips,feat
ACC='''0_3:2 0_3:45 0_3:61 12_0:217 13_0:199 13_1:68 14_1:48 15_0:213 15_0:74 15_0:75 15_0:77 15_0:88 15_0:89 16_0:105 17_0:246 17_0:90  17_1:177 17_1:183 17_1:184 17_1:187
17_1:188 17_1:192 17_1:194   19_0:89 19_1:89   24_0:194 24_2:157 25_0:51  26_1:194 26_1:198 2_0:127 31_0:121 31_0:54 32_1:93 32_1:127 32_2:136 32_2:152
33_1:16 33_1:17 33_1:18 33_1:33 33_1:34 38_2:127 3_0:89 3_0:147 3_0:148 40_0:17 45_0:12 45_0:33    59_0:230 64_0:230 6_0:132 6_0:133 6_0:151 74_0:194
9_1:89 9_1:103 9_1:119 9_1:121 9_1:122 9_1:134 9_1:139 9_1:230 9_1:246 9_1:250 9_1:253'''.split()
REJ=set('''2_1:199 2_1:200 2_1:201 2_1:202 2_1:217 2_1:234 2_1:247 2_1:248 15_0:56 15_0:73 15_0:74 15_0:75 15_0:77 15_0:88 15_0:89 24_1:157 24_1:174 2_0:144 2_0:160 32_1:71 32_1:171 32_1:99 32_1:102 49_2:0 5_1:59 30_0:16 30_0:18 30_0:22 30_0:38 30_0:5 9_1:50 9_1:125'''.split())
FREE={'mc0_3','mc1_3','mc24_2','mc25_2','mc9_1'}
TREE=(156,157,158,159,168,169,172,173,174,189,190,206,207,222,223,238,239)
FREEC={(q,c) for q in('mc13_1','mc24_0') for c in TREE}
FORCE={('mc24_2',c) for c in TREE}|{('mc9_1',c) for c in (87,88,89,90,103,104,105,106,119,120,121,122,134,135,136,137,138,150,151,152,153,154,155,228,229,230,231,232,242,244,246,248)}
REF={l.split()[1] for l in open('refused.txt') if l.startswith('chip')}; NO=REF-{'mc'+a for a in ACC}
txt={t.tobytes():x for x,t in enumerate(T)}
X=[t for t in T]; KX=list(K)
def add(t,k):
    h=t.tobytes()
    if h in txt: return txt[h]
    txt[h]=len(X); X.append(t); KX.append(k); return txt[h]
fs=sorted(glob.glob(R+'assets/imode_extract/tilesets/mobile/*/*.png')); G=[imchips(f) for f in fs]
G=np.stack([g[:256] for g in G]); FG=feat(G.reshape(-1,16,16,4)).astype(np.float32).reshape(len(fs),256,-1); blank=~(G[...,3]>127).any((2,3))
name=lambda f:f[len(R+'assets/'):]
by=collections.defaultdict(list)
for i,(s,c) in enumerate(keys): by[s].append(i)
E0=EL.copy(); start=[None]*N
for i in range(N):
    q=f'{keys[i][0]}:{keys[i][1]}'; t=np.asarray(Lv[i],np.uint8)
    if q in NO: E0[i]=EA[i]; start[i]=-1; continue
    if q in REF: t=imchips(R+f'assets/imode_chips/{keys[i][0]}.png')[keys[i][1]]
    start[i]=add(t,('live/'+keys[i][0],keys[i][1]))
twin={}
for s,l in sorted(by.items()):
    c=np.array([keys[i][1] for i in l]); d=np.sqrt(((FG[:,c]-FA[l][None])**2).mean(-1)); b=blank[:,c]; n=(~b).sum(1)
    sc=np.where(n>=.5*len(l),np.where(b,60,np.minimum(d,60)).mean(1),999); j=int(sc.argmin()); twin[s]=(j,float(sc[j]),float(cur[l].mean()))
ent=lambda f:os.path.basename(f).split('_')[0]
grp=collections.defaultdict(list)
for j,f in enumerate(fs): grp[ent(f)].append(j)
TFOK=['mc'+a for a in '0_1:175 0_1:46 0_1:62 14_1:115 18_0:48 18_0:51 18_0:70 24_0:109 24_0:214 25_0:57 38_2:108 38_2:141 38_2:214 38_2:54 57_0:151 57_0:177 63_0:109 63_0:111 63_0:123 63_0:134 63_0:136 63_0:24 63_0:34 63_0:36 63_0:5 9_0:132'.split()]
PUT={'mc24_0:194':'mc51_1:141','mc1_3:28':'mc1_1:28','mc1_3:29':'mc1_1:29','mc5_0:18':'mc30_1:18','mc5_0:39':'mc30_1:39','mc5_0:43':'mc5_1:43','mc23_2:118':'mc17_1:176','mc23_2:162':'mc5_1:184',
     'mc2_0:72':'imode_extract/tilesets/mobile/Chapter_1/entry002_pal0:2','mc17_1:183':'mc17_1:181','mc17_1:187':'mc17_1:181','mc17_1:188':'mc17_1:182','mc26_0:194':'mc51_1:141','mc51_1:45':'mc50_1:106','mc51_1:46':'mc50_1:158','mc51_1:47':'mc50_1:97'}
HAND={'mc51_1:34':'mc2_1:34','mc0_2:230':'mc0_2:182','mc0_2:224':'mc0_2:176'}; hand={}
C=[]
for i in range(N):
    s,c=keys[i]; a=set(cand[i])
    q=f'{s}:{c}'
    if q in TFOK: j=twin[s][0]; x=add(G[j,c],(name(fs[j]),c)); start[i]=x; C.append([x]); continue
    if q in PUT: f,k=PUT[q].split(':'); f=(f if '/' in f else 'imode_chips/'+f)+'.png'; x=add(imchips(R+'assets/'+f)[int(k)],(f,int(k))); start[i]=x; C.append([x]); continue
    if start[i]==-1: C.append([-1]); continue
    j,v,lv=twin[s]
    for g in grp[ent(fs[j])] if v<45 else []:
        if not blank[g,c] and not flat(G[g,c]): a.add(add(G[g,c],(name(fs[g]),c)))
    if f'{s}:{c}' in HAND:
        f,k=HAND[f'{s}:{c}'].split(':'); hand[i]=add(imchips(R+f'assets/imode_chips/{f}.png')[int(k)],(f'imode_chips/{f}.png',int(k))); a.add(hand[i])
    a.add(start[i]); C.append(sorted(a))
X=np.stack(X); EX=edges(X)
for i in range(N):
    if f'{keys[i][0]}:{keys[i][1]}' in TFOK or f'{keys[i][0]}:{keys[i][1]}' in PUT: E0[i]=EX[start[i]]
FX=feat(X).astype(np.float32); _,MX=lum(X)
dist=[{} if c==[-1] else {x:float(np.sqrt(((FX[x]-FA[i])**2).mean())) for x in c} for i,c in enumerate(C)]
own=[{x for x in C[i] if x==start[i]} for i in range(N)]
tf={}
for i in range(N):
    s,c=keys[i]; j,v,lv=twin[s]; tf[i]=txt.get(G[j,c].tobytes()) if v<45 and not blank[j,c] else None
ok=[{-1} if start[i]==-1 else {x for x in C[i] if x==start[i] or x==tf[i] or x==hand.get(i) or cov(i,MX[x])<=max(.03,cov(i,MX[start[i]])+.005)} for i in range(N)]
C=[[x for x in C[i] if x in ok[i]] for i in range(N)]
wn=np.array([sum(np.sqrt(c) for *_,c in nb[i]) for i in range(N)])
nbv=[(np.array([x[0] for x in nb[i]]),np.array([x[1] for x in nb[i]]),np.array([x[2] for x in nb[i]]),np.sqrt(np.array([x[3] for x in nb[i]],float))) if nb[i] else None for i in range(N)]
def seamw(i,Ei,E):
    if nbv[i] is None: return 0.
    b,s,t,w=nbv[i]; p,q,pa,qa=Ei[s],E[b,t],EA[i,s],EA[b,t]; o=p[...,3]*q[...,3]*pa[...,3]*qa[...,3]
    d=np.abs((p-q)-(pa-qa))[...,:3].mean(-1)*o; n=o.sum(1); return float((d.sum(1)/np.maximum(n,1)*w).sum())
W1=np.maximum(wn,1)
AC=[]
A32=None
for i in range(N):
    q=np.array(sheet('android',keys[i][0]).crop((keys[i][1]%16*32,keys[i][1]//16*32,keys[i][1]%16*32+32,keys[i][1]//16*32+32))).reshape(-1,4); q=q[q[:,3]>127][:,:3]
    AC.append(np.unique(np.concatenate([q>>3<<3,A[i].reshape(-1,4)[A[i].reshape(-1,4)[:,3]>127][:,:3].astype(np.uint8)>>3<<3]),axis=0).astype(np.float32)+4)
XC=[]
for t in X:
    q=t.reshape(-1,4); q=q[q[:,3]>127][:,:3]; u,n=np.unique(q,axis=0,return_counts=True); XC.append((u.astype(np.float32),n/max(n.sum(),1)))
def pal(i,x):
    u,n=XC[x]
    if not len(u) or not len(AC[i]): return 0.
    d=np.sqrt(((u[:,None]-AC[i][None])**2).mean(-1)).min(1); return float((d*n).sum()+60*n[d>38].sum())
PAL=[{} if C[i]==[-1] else {x:pal(i,x) for x in C[i]} for i in range(N)]
def data(i,x):
    if x==-1: return 0.
    pen=0 if x==start[i] else 2. if x in(tf[i],hand.get(i)) else (14. if gens[i] and keys[i][0] not in FREE and keys[i] not in FREEC else 5.) if x not in genx else (6. if gens[i] else 2.5)
    return W1[i]*(.3*dist[i][x]+PW*PAL[i][x]+pen)
genx={txt[G[g,c].tobytes()] for g in range(len(fs)) for c in range(256) if G[g,c].tobytes() in txt}
gens=[start[i] in genx or maskof.get(keys[i][0],'0'*256)[keys[i][1]]=='1' for i in range(N)]
lab=list(start); E=E0.copy()
s0=np.array([seamw(i,E0[i],E0)/W1[i] for i in range(N)]); fr=0
for i in range(N):
    if start[i]==-1: continue
    if keys[i][0][2:]+':'+str(keys[i][1]) in REJ or keys[i]==('mc9_1',139): C[i]=[start[i]]; continue
    if keys[i] in FORCE and tf[i] is not None: C[i]=[tf[i]]; lab[i]=tf[i]; E[i]=EX[tf[i]]; continue
    if len(C[i])<2 or i in hand or keys[i][0] in FREE or keys[i] in FREEC: continue
    if (gens[i] and s0[i]<17 and PAL[i][start[i]]<30) or (not gens[i] and s0[i]<10 and PAL[i][start[i]]<15): C[i]=[start[i]]; fr+=1
print('frozen',fr)
def icm(I,n=3,only=None):
    for _ in range(n):
        ch=0
        for i in I:
            if len(C[i])<2: continue
            xs=C[i] if only is None else [x for x in C[i] if x in only[i]]
            v=[(seamw(i,EX[x],E)+data(i,x),x) for x in xs]; b=min(v)
            c=next(a for a,x in v if x==lab[i])
            if b[0]<c-1e-6: lab[i]=b[1]; E[i]=EX[b[1]]; ch+=1
        if not ch: break
def energy(I):  # of the chips I and their pairs (all within one sheet group)
    return sum(seamw(i,E[i],E)+data(i,lab[i]) for i in I)
srcs=collections.defaultdict(lambda: collections.defaultdict(dict))  # sheet -> file -> i -> x
byfile=collections.defaultdict(dict)
for x,k in enumerate(KX): pass
for g,f in enumerate(fs):
    pass
t0=time.time(); PW=1.0
def sweep():
    acc=0
    for s,l in sorted(by.items()):
        opts=collections.defaultdict(dict)
        for i in l:
            for x in C[i]:
                if x==-1: continue
                for g in (gfile.get(x,())): opts[g][i]=x
        order=sorted(opts,key=lambda g:-len(opts[g])*1000+sum(dist[i][x] for i,x in opts[g].items()))[:40]
        nbs=set(l)
        for i in l:
            if nbv[i] is not None: nbs.update(nbv[i][0].tolist())
        nbs=list(nbs)
        for g in order:
            o=opts[g]
            if len(o)<2: continue
            e0=energy(nbs); sv=[(i,lab[i]) for i in l]
            for i,x in o.items(): lab[i]=x; E[i]=EX[x]
            on={i:{sv_i,o.get(i,sv_i)} for i,sv_i in sv}
            icm([i for i in o],3,on)
            if energy(nbs)>e0-1e-3:
                for i,x in sv: lab[i]=x; E[i]=E0[i] if x==-1 else EX[x]
            else: acc+=1
        icm(l,2)
    return acc
gfile=collections.defaultdict(list); idx=txt
for g in range(len(fs)):
    for c in range(256):
        if not blank[g,c]:
            x=txt.get(G[g,c].tobytes())
            if x is not None and len(gfile[x])<60: gfile[x].append('G'+name(fs[g]))
for x,k in enumerate(KX):
    pass
for f in sorted(glob.glob(R+'assets/imode_chips/mc*.png')):
    for t in imchips(f):
        x=txt.get(t.tobytes())
        if x is not None and 'I'+name(f) not in gfile[x] and len(gfile[x])<90: gfile[x].append('I'+name(f))
S0=np.array([seamw(i,EL[i],EL)/W1[i] for i in range(N)]); print('prep',time.time()-t0,flush=True)
for r in range(3):
    a=sweep(); print('round',r,'group moves',a,'changed',sum(lab[i]!=start[i] for i in range(N)),round(time.time()-t0),flush=True)
    if not a: break
S1=np.array([seamw(i,E[i],E)/W1[i] for i in range(N)])
print('before',np.percentile(S0,[50,75,90,95,99,99.8]),'after',np.percentile(S1,[50,75,90,95,99,99.8]))
changed=[i for i in range(N) if lab[i]!=start[i]]
print('twin',sum(lab[i]==tf[i] for i in changed),'of',len(changed)); print(collections.Counter(keys[i][0] for i in changed).most_common(70))
pickle.dump(dict(keys=keys,lab=lab,start=start,tf=tf,X=X,KX=KX,S0=S0,S1=S1,NO=NO,REF=REF,twin={s:(name(fs[j]),v,l) for s,(j,v,l) in twin.items()}),open(W+'exp.pkl','wb'))
