import glob,os,re,sys,numpy as np
from PIL import Image
from multiprocessing import Pool
def A(f): return np.array(Image.open(f).convert('RGBA'))
def crop(a):
    m=a[...,3]>127
    if not m.any(): return None
    y,x=np.nonzero(m); return a[y.min():y.max()+1,x.min():x.max()+1]
have={os.path.basename(f)[:-4] for f in glob.glob('assets/imode_battle/mon*.png')}
src={os.path.basename(f)[:-8]:f for f in glob.glob('build/mon/mon*.png')+glob.glob('build/scratch/ch2/mon8/mon*.png')}
shapes={}
for n in sorted(set(src)-have,key=lambda s:[int(x) for x in re.findall(r'\d+',s)]): shapes.setdefault(n.split('_')[0],n)
for k in (60,121,127,128,129,130): shapes[f'chr{k}']=None
C=[]
seen=set()
for f in sorted(glob.glob('assets/imode/*/sp/**/*.png',recursive=True)+glob.glob('assets/imode_extract/sprites/**/*.png',recursive=True)+glob.glob('assets/imode/*/*.png')):
    if re.search(r'_pal\d+\.png$',f): continue
    c=crop(A(f))
    if c is None or c.shape[0]>200 or c.shape[1]>240: continue
    h=hash(c.tobytes())
    if h in seen: continue
    seen.add(h); C.append((f,c))
print(len(C),'distinct i-mode images;',len(shapes),'missing shapes')
def job(it):
    k,n=it; f=src[n] if n else f'build/chr/fldchr{k[3:]}_0.dat.png'; a=crop(A(f))
    if a is None: return k,n,(0,0),[]
    H,W=a.shape[0]/2,a.shape[1]/2; res=[]
    for p,c in C:
        h,w=c.shape[:2]
        if not(.75<h/H<1.33 and .75<w/W<1.33): continue
        for fl in (0,1):
            d=c[:,::-1] if fl else c
            s=np.array(Image.fromarray(a).resize((w,h),0)); x=s[...,3]>127; y=d[...,3]>127
            iou=(x&y).sum()/max((x|y).sum(),1); b=x&y
            if not b.any(): continue
            # luminance structure, robust to palette swaps
            lx=s[b][:,:3].mean(1); ly=d[b][:,:3].mean(1); cc=np.corrcoef(lx,ly)[0,1] if lx.std()>0 and ly.std()>0 else 0
            res.append((round(iou*.5+cc*.5,3),round(iou,2),round(float(cc),2),fl,p,(w,h)))
    return k,n,(int(W),int(H)),sorted(res,reverse=True)[:2]
if __name__=='__main__':
    with Pool(6) as P:
        for k,n,sz,r in sorted(P.imap_unordered(job,shapes.items()),key=lambda t:-(t[3][0][0] if t[3] else 0)):
            print(k,n,sz,' | '.join(f"{x[0]} iou{x[1]} c{x[2]} f{x[3]} {x[4].replace('assets/','')[-48:]} {x[5]}" for x in r))
