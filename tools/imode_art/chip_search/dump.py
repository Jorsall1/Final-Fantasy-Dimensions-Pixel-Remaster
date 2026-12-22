import pickle,sys,os,glob,collections
from cand import imchips,W
R='/home/you/projects/ffd-decomp/'
D=pickle.load(open(W+'exp.pkl','rb'));k=D['keys'];lab,st,KX,X=D['lab'],D['start'],D['KX'],D['X']
G={}
for f in sorted(glob.glob(R+'assets/imode_chips/mc*.png'))+sorted(glob.glob(R+'assets/imode_extract/tilesets/mobile/*/*.png')):
    for c,t in enumerate(imchips(f)[:256]): G.setdefault(t.tobytes(),[]).append((f[len(R+'assets/'):],c))
rows=[]
for i,q in enumerate(k):
    n=f'{q[0]}:{q[1]}'
    if lab[i]<0 or (lab[i]==st[i] and n not in D['REF']) or not (X[lab[i]][...,3]>127).any(): continue
    rows.append((q,G.get(X[lab[i]].tobytes())or[KX[lab[i]]]))
left=list(range(len(rows))); src={}
while left:
    c=collections.Counter(f for r in left for f in {a[0] for a in rows[r][1]}); f=max(c,key=lambda f:(c[f]+(5 if 'imode_chips' in f else 0),f))
    for r in list(left):
        o=[a for a in rows[r][1] if a[0]==f]
        if o: own=[a for a in o if a[1]==rows[r][0][1]]; src[r]=(own or o)[0]; left.remove(r)
T=R+'tools/imode_art/chip_table.txt'; h=[l for l in open(T) if l[0]=='#']
with open(T,'w') as w:
    w.writelines(h)
    for r,(q,_) in sorted(enumerate(rows),key=lambda a:(tuple(int(x) for x in a[1][0][0][2:].split('_')),a[1][0][1])): w.write(f'{q[0]} {q[1]} {src[r][0]} {src[r][1]}\n')
print(len(rows))
