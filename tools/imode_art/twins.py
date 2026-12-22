"""Android <-> Android twins: a chip / sheet without i-mode art whose Android picture has the same pixels, up to a palette swap
and a mirror, as one that has i-mode art. Writes build/scratch/ch2/staged2 (chips) and prints the sheet twins."""
import glob,os,re,collections,sys,numpy as np
from PIL import Image
D='build/scratch/ch2/and/'; OUT='build/scratch/ch2/staged2/chips'
A=lambda f:np.array(Image.open(f).convert('RGBA'))
def chips(f,t):
    a=A(f); return [a[y*t:y*t+t,x*t:x*t+t] for y in range(a.shape[0]//t) for x in range(a.shape[1]//t)]
def flips(c): return [('',c),('x',c[:,::-1]),('y',c[::-1]),('xy',c[::-1,::-1])]
def purity(src,dst):
    """share of pixels explained by a colour -> colour map src -> dst (and the map); needs enough structure"""
    m=(src[...,3]>127)&(dst[...,3]>127); s=src[m][:,:3].astype(int); d=dst[m][:,:3].astype(int)
    ks=(s[:,0]<<16)|(s[:,1]<<8)|s[:,2]; v=collections.defaultdict(list)
    u,inv=np.unique(ks,return_inverse=True); ok=0; mp={}
    for i in range(len(u)):
        q=d[inv==i]; c=np.median(q,0); ok+=(np.abs(q-c).max(1)<=12).sum(); mp[tuple(s[np.argmax(inv==i)])]=c
    return ok/max(len(s),1),len(u),mp
def lumfeat(c):
    g=c[...,:3].mean(-1)*(c[...,3]>127); g=g-g.mean(); n=np.linalg.norm(g); return (g/n).ravel() if n>1 else None
def main():
    use=collections.defaultdict(collections.Counter)
    for l in open('build/scratch/ch2/maps.txt'):
        t=l.split()
        if t[0]=='map': im=[(t[5],t[6]),(t[7],t[8])]
        elif t[0]=='L' and t[2]!='-':
            for k in range(0,len(t[2]),4):
                c=int(t[2][k:k+4],16)
                if c and c>>8<2: use['_'.join(im[c>>8])][c&255]+=1
    best=lambda n:next((p for p in (f'build/scratch/ch2/staged/chips/mc{n}',f'assets/imode_chips/mc{n}') if os.path.exists(p+'.txt')),None)
    feats=[];ref=[];miss=[];exact={}
    for f in sorted(glob.glob(D+'mc*.png')):
        n=os.path.basename(f)[2:-8]; cs=chips(f,32); b=best(n); z=open(b+'.txt').read().strip() if b else '0'*256; ic=chips(b+'.png',16) if b else None
        for i,c in enumerate(cs):
            if (c[...,3]>127).sum()<8: continue
            if z[i]!='0' and (ic[i][...,3]>127).any():
                v=lumfeat(c)
                if v is not None: feats.append(v.astype(np.float32)); ref.append((n,i,c,ic[i]))
                for fl,x in flips(c): exact.setdefault(x.tobytes(),(fl,len(ref)-1) if v is not None else None)
            elif use[n].get(i): miss.append((n,i,c,use[n][i]))
    F=np.array(feats); al=np.array([r[2][...,3]>127 for r in ref]).reshape(len(ref),-1); print('reference chips',len(ref),'missing used chips',len(miss),'cells',sum(m[3] for m in miss))
    st=collections.Counter(); cl=collections.Counter(); new=collections.defaultdict(dict)
    for n,i,c,cnt in miss:
        hit=None
        e=exact.get(c.tobytes())
        if e: hit=('same',e[0],e[1],1.,None)
        else:
            cand=[]
            for fl,x in flips(c):
                v=lumfeat(x)
                if v is None: continue
                s=F@v.astype(np.float32); s2=np.abs(s)
                for j in np.argsort(-s2)[:12]:
                    if s2[j]<.6: break
                    if (al[j]!=(x[...,3]>127).ravel()).mean()>.01: continue
                    p,nc,mp=purity(ref[j][2],x)
                    if nc>=3 and p>=.95: cand.append((p,float(s[j]),fl,int(j),mp))
            if cand: p,_,fl,j,mp=max(cand,key=lambda q:(round(q[0],2),q[1])); hit=('swap',fl,j,p,mp)
        if not hit: st['left']+=1; cl['left']+=cnt; continue
        kind,fl,j,p,mp=hit; o=ref[j][3].copy()
        if mp:
            m=o[...,3]>127; K=np.array(list(mp),float); V=np.array(list(mp.values())); q=np.abs(o[m][:,None,:3]-K[None]).sum(-1).argmin(1); o[m,:3]=V[q]
        if 'x' in fl: o=o[:,::-1]
        if 'y' in fl: o=o[::-1]
        st[kind]+=1; cl[kind]+=cnt; new[n][i]=(o,ref[j][0],ref[j][1],c)
    print('chips',dict(st),'cells',dict(cl)); os.makedirs(OUT,exist_ok=True)
    for n,d in new.items():
        b=best(n); o=Image.open(b+'.png').convert('RGBA') if b else Image.new('RGBA',(256,256)); z=list(open(b+'.txt').read().strip()) if b else ['0']*256
        for i,(q,*_) in d.items(): o.paste(Image.fromarray(q.copy()),(i%16*16,i//16*16)); z[i]='7'
        o.save(f'{OUT}/mc{n}.png'); open(f'{OUT}/mc{n}.txt','w').write(''.join(z)+'\n')
    print({n:len(d) for n,d in new.items()})
    v=[(use[n][i],n,i,q) for n,d in new.items() for i,q in d.items()]; v.sort(key=lambda t:-t[0])
    from PIL import ImageDraw
    o=Image.new('RGB',(1296,480),(90,0,90)); d=ImageDraw.Draw(o)
    for m,(c,n,i,q) in enumerate(v[:180]):
        x,y=m%18*72,m//18*48; d.text((x,y),f'{n}:{i}',fill='white')
        for j,s in enumerate((Image.fromarray(q[3]),Image.fromarray(q[0].copy()).resize((32,32),0))): o.paste(s,(x+j*34,y+12),s)
    o.save('build/scratch/ch2/twins_chips.png')
main()
