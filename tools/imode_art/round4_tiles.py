"""Stand-in chips whose drawing exists in an i-mode tileset in other colours (2026-12-15): the i-mode tile in the Android chip's colours.
round4_tiles.py: candidates from build/scratch/art/search_2026-12-15/tile_candidates.txt -> build/scratch/ch2/round4/tiles.pkl + a sheet to
look at. round4_tiles.py write: the chips kept (REJECT = by eye) into build/scratch/ch2/round4/imode_chips (mask 7, as twins.py)."""
import sys,glob,os,re,pickle,collections,numpy as np
from PIL import Image,ImageDraw
D='build/scratch/ch2/and/'; O='build/scratch/ch2/round4/'
A=lambda f:np.array(Image.open(f).convert('RGBA'))
def half(c):
    p=c.astype(float).reshape(16,2,16,2,4); w=p[...,3:]/255; s=w.sum((1,3)); o=np.zeros((16,16,4)); o[...,:3]=(p[...,:3]*w).sum((1,3))/np.maximum(s,1e-3); o[...,3]=np.where(s[...,0]>=2,255,0); return o
def recolour(i,h):
    """i-mode tile i -> the colours of h; returns the picture and how much of h's contrast the result explains"""
    m=(i[...,3]>127); k=m&(h[...,3]>127)
    if k.sum()<20: return np.zeros((16,16,4),np.uint8),-1.,0.
    r=np.zeros((16,16,4),np.uint8); cols,inv=np.unique(i[...,:3].reshape(-1,3),axis=0,return_inverse=True); inv=inv.reshape(16,16)
    for c in range(len(cols)):
        q=k&(inv==c)
        if q.any(): r[m&(inv==c),:3]=np.median(h[q][:,:3],0).round()
        else: r[m&(inv==c),:3]=h[k][np.abs(h[k][:,:3].mean(1)-cols[c].mean()).argmin(),:3]
    r[m,3]=255; e=np.abs(r[k][:,:3]-h[k][:,:3]).mean(); t=np.abs(h[k][:,:3]-h[k][:,:3].mean(0)).mean(); return r,1-e/max(t,1e-6),(m==(h[...,3]>127)).mean()
def cand():
    out=[]
    for l in open('build/scratch/art/search_2026-12-15/tile_candidates.txt'):
        if l[0]=='#': continue
        n,c,u,d,s,f,t=l.split(); c,u,t=int(c),int(u),int(t); a=A(glob.glob(D+n+'.*')[0]); h=half(a[c//16*32:c//16*32+32,c%16*32:c%16*32+32]); b=A(f); i=b[t//16*16:t//16*16+16,t%16*16:t%16*16+16]
        best=max((recolour(x,h)+(x,) for x in(i,i[:,::-1],i[::-1],i[::-1,::-1])),key=lambda z:z[1]); out.append((n,c,u,float(d),h.astype(np.uint8),best[3],best[0],best[1],best[2],f,t))
    return out
def sheet(C,fn,cols=9):
    im=Image.new('RGB',(cols*210,-(-len(C)//cols)*80),(80,80,100)); d=ImageDraw.Draw(im)
    for q,c in enumerate(C):
        x,y=q%cols*210,q//cols*80; d.text((x+1,y),f'#{c[0]}:{c[1]} d{c[3]:.2f} e{c[7]:.2f} x{c[2]}',fill='white')
        for j,t in enumerate((c[4],c[5],c[6])): t=Image.fromarray(t).resize((64,64),0); im.paste(t,(x+j*67,y+13),t)
    im.save(fn)
# only the same shading, not the same drawing (looked at one by one, 2026-12-15)
REJECT={k if k.startswith('mc') else 'mc'+k for k in """23_0:244 17_0:248 23_0:196 23_0:197 23_0:195 38_3:138 38_3:140 39_0:53 39_0:52 50_2:53 50_2:52 50_1:53 50_1:52
5_2:7 5_1:7 5_2:6 5_1:6 5_2:18 5_2:3 30_1:7 54_1:54 64_1:54 78_1:54 26_0:118 26_1:118 7_0:151 42_0:151 38_3:194 38_3:192 38_3:176 31_0:166 23_2:19
23_1:205 57_0:181 23_1:181 23_2:181 23_0:245 23_0:243 23_1:183 17_1:246 27_1:250 27_0:250 38_3:185 10_0:195 10_0:210 77_2:202 4_0:20 67_0:149 55_0:234
2_2:137 2_2:138 23_0:229 23_0:227 26_0:153 26_1:153 78_1:200 38_3:139 65_2:17 55_0:17 23_2:86 64_0:38 35_0:38 10_0:38 59_0:38 48_0:38 54_1:38 64_1:38
78_1:38 23_1:182 38_3:183 32_0:61 32_2:61 61_1:224 17_1:90 38_3:188 2_2:113 31_0:92 26_1:136 55_0:138 42_0:80""".split()}
def write():
    C=pickle.load(open(O+'tiles.pkl','rb')); K=[c for c in C if f'{c[0]}:{c[1]}' not in REJECT and not c[0].startswith('mc53_')]; by=collections.defaultdict(list)
    bad=REJECT-{f'{c[0]}:{c[1]}' for c in C}; assert not bad,bad
    for c in K: by[c[0]].append(c)
    os.makedirs(O+'imode_chips',exist_ok=True)
    for n,L in by.items():
        a=A(f'assets/imode_chips/{n}.png'); z=list(open(f'assets/imode_chips/{n}.txt').read())
        for c in L: i=c[1]; assert z[i] in '87',(n,i,z[i]); z[i]='7'; a[i//16*16:i//16*16+16,i%16*16:i%16*16+16]=c[6]
        Image.fromarray(a).save(O+f'imode_chips/{n}.png'); open(O+f'imode_chips/{n}.txt','w').write(''.join(z))
    print('kept',len(K),'chips,',sum(c[2] for c in K),'map squares, sheets',len(by),'| rejected',len(C)-len(K))
if __name__=='__main__' and sys.argv[1:]==['write']: write()
elif __name__=='__main__':
    os.makedirs(O,exist_ok=True); C=sorted(cand(),key=lambda c:-(c[3]+c[7])); pickle.dump(C,open(O+'tiles.pkl','wb')); print(len(C),'explained quantiles',np.round(np.quantile([c[7] for c in C],(.1,.25,.5,.75,.9)),2))
    sheet(C[:140],O+'t1.png'); sheet(C[140:],O+'t2.png')
