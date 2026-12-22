import glob,os,re,collections,numpy as np
from PIL import Image,ImageDraw
from multiprocessing import Pool
D='build/scratch/ch2/and/'
def A(f): return np.array(Image.open(f).convert('RGBA'))
def parts(a,minpx):
    """connected opaque components (8-neighbour) as crops"""
    m=a[...,3]>127; lab=np.zeros(m.shape,int); out=[]; n=0
    for y,x in zip(*np.nonzero(m)):
        if lab[y,x]: continue
        n+=1; st=[(y,x)]; lab[y,x]=n; pts=[]
        while st:
            p,q=st.pop(); pts.append((p,q))
            for i in(-1,0,1):
                for j in(-1,0,1):
                    r,s=p+i,q+j
                    if 0<=r<m.shape[0] and 0<=s<m.shape[1] and m[r,s] and not lab[r,s]: lab[r,s]=n; st.append((r,s))
        if len(pts)>=minpx:
            P=np.array(pts); y0,x0=P.min(0); y1,x1=P.max(0)+1; c=a[y0:y1,x0:x1].copy(); c[lab[y0:y1,x0:x1]!=n]=0; out.append(c)
    return out
def sig(c): return c[...,3]>127
lib=[]
def build():
    seen=set(); L=[]
    fs=sorted(glob.glob('assets/imode/*/sp/field_sprites/*.png')+glob.glob('assets/imode/*/sp/misc/*.png')+glob.glob('assets/imode/*/*.png')+glob.glob('assets/imode_extract/sprites/characters/*/*.png')+glob.glob('assets/imode_extract/sprites/system/*/*.png')+glob.glob('assets/imode_extract/sprites/field_effects/*/*.png'))
    for f in fs:
        if re.search(r'_pal\d+|_0[1-9]\.png$|_1\d\.png$',os.path.basename(f)) and 'system' not in f: continue
        a=A(f); W=a.shape[1]; H=a.shape[0]
        cs=[]
        if W in(48,64,80) and H in(72,144): cs=[a[y:y+24,x:x+16] for y in range(0,H,24) for x in range(0,W,16)]
        cs+=parts(a,12)
        for c in cs:
            m=c[...,3]>127
            if m.sum()<12: continue
            ys,xs=np.nonzero(m); c=c[ys.min():ys.max()+1,xs.min():xs.max()+1]; k=c.tobytes()
            if k in seen: continue
            seen.add(k); L.append((f,c))
    return L
def best(q):
    c,scales=q; r=(0,None,None,0)
    for s in scales:
        h,w=c.shape[0]/s,c.shape[1]/s
        for n,(f,b) in enumerate(lib):
            H,W=b.shape[:2]
            if abs(H-h)>max(1.5,.14*h) or abs(W-w)>max(1.5,.14*w): continue
            x=np.array(Image.fromarray(c).resize((W,H),0)); m,k=x[...,3]>127,b[...,3]>127; u=(m&k); iou=u.sum()/max((m|k).sum(),1)
            if iou<.6: continue
            p,t=x[u][:,:3].mean(1),b[u][:,:3].mean(1); cc=np.corrcoef(p,t)[0,1] if p.std()>3 and t.std()>3 else 0
            sc=.5*iou+.5*cc
            if sc>r[0]: r=(sc,n,s,iou)
    return r
if __name__=='__main__':
    lib=build(); print('i-mode pieces',len(lib))
    jobs=[];tag=[]
    for f in sorted(glob.glob(D+'fldchr*_*_*.png')):
        a=A(f); 
        for i in range(5):
            c=a[:,i*50:(i+1)*50]; 
            if (c[...,3]>127).sum()>60:
                ys,xs=np.nonzero(c[...,3]>127); jobs.append((c[ys.min():ys.max()+1,xs.min():xs.max()+1],(2,))); tag.append(('pose',os.path.basename(f)[6:-8],i))
    nums=[60,110,121,127,128,129,130,131]+list(range(164,235))
    have={int(m.group(1)) for f in glob.glob('assets/imode/*/sp/field_sprites/z11_*.png') for m in [re.search(r'z11_(\d+)',f)]}
    for k in nums:
        f=f'{D}fldchr{k}_0.dat.png'
        if k in have or not os.path.exists(f): continue
        a=A(f); ps=[a[:50,:50]] if a.shape[:2]==(300,250) else sorted(parts(a,40),key=lambda c:-c.shape[0]*c.shape[1])[:1]
        for c in ps:
            ys,xs=np.nonzero(c[...,3]>127)
            if len(ys): jobs.append((c[ys.min():ys.max()+1,xs.min():xs.max()+1],(2,))); tag.append(('field',str(k),0))
    for s in('sysimg0_0','sysimg1_0'):
        for i,c in enumerate(parts(A(f'{D}{s}.dat.png'),16)): jobs.append((c,(1,1.33,2))); tag.append(('icon',s,i))
    with Pool(6) as P: R=P.map(best,jobs,chunksize=4)
    res=collections.defaultdict(list)
    for t,j,r in zip(tag,jobs,R): res[t[0]].append((r[0],t,j[0],r))
    for k,v in res.items(): print(k,'pieces',len(v),'>=.85:',sum(x[0]>=.85 for x in v),'.75-.85:',sum(.75<=x[0]<.85 for x in v))
    print('pose top by sheet:',sorted({x[1][1] for x in res['pose'] if x[0]>=.8})[:80])
    print('field hits',[(x[1][1],round(x[0],2),os.path.basename(lib[x[3][1]][0])) for x in res['field'] if x[0]>=.75])
    L=[]
    for k in('icon','pose','field'): L+=sorted([x for x in res[k] if x[0]>=.72],key=lambda x:-x[0])[:{'icon':80,'pose':50,'field':30}[k]]
    o=Image.new('RGB',(10*150,((len(L)+9)//10)*70),(60,90,90)); d=ImageDraw.Draw(o)
    for n,(sc,t,c,r) in enumerate(L):
        x,y=n%10*150,n//10*70; d.text((x,y),f'{t[1][-7:]}.{t[2]} {sc:.2f}',fill='white')
        for j,(z,m) in enumerate(((c,1),(lib[r[1]][1],r[2]))):
            q=Image.fromarray(z); q=q.resize((max(1,int(q.width*m)),max(1,int(q.height*m))),0); q.thumbnail((70,56),0); o.paste(q,(x+j*74,y+12),q)
    o.save('build/scratch/ch2/shape.png'); print(o.size)
