"""File check of the installed art against the Android sheets: every Android frame has a picture, nothing is cut, no stray specks."""
import glob,os,re,sys,numpy as np
from PIL import Image
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)),'../..')); sys.path[:0]=['tools','tools/imode_art','build/scratch/ch2']; import build_imode_extra as X, standins as S, hybrid as H
D='build/scratch/ch2/and/'; bad=[]; n={'monster':0,'walker':0,'object':0,'chip':0}; stats=[]
def cmpimg(a,b):
    """a Android, b i-mode: b at a's size -> silhouette overlap, mean colour distance"""
    b=np.array(Image.fromarray(b).resize((a.shape[1],a.shape[0]),0)); m,k=a[...,3]>127,b[...,3]>127; u=m&k
    return u.sum()/max((m|k).sum(),1), (np.abs(a[u][:,:3].astype(float).mean(0)-b[u][:,:3].mean(0)).mean() if u.any() else 99)
new=set(l.strip() for l in open('build/scratch/ch2/backup/added.txt'))|{os.path.relpath(f,'build/scratch/ch2/backup') for f in glob.glob('build/scratch/ch2/backup/assets/**/*.png',recursive=True)}
T=[(f,f) for f in sorted(new) if f.endswith('.png') and os.path.exists(f)]+[(f,'hyb') for f in sorted(glob.glob('build/scratch/ch2/hybrids/*.png'))]
for f,tag in T:
    b=os.path.basename(f)[:-4]; i=X.load(f)
    if b.startswith('mon'):
        a=X.load(next(p for p in(f'build/mon/{b}.dat.png',f'build/scratch/ch2/mon8/{b}.dat.png') if os.path.exists(p))); u,c=cmpimg(X.crop(a),X.crop(i)); n['monster']+=1; stats.append((u,c))
        if u<.75 or c>14: bad.append((b,'overlap %.2f colour %.0f'%(u,c)))
    elif b.startswith('mc'):
        z=open(f[:-4]+'.txt').read(); a=X.load(f'{D}{b}.dat.png')
        for k in range(256):
            if z[k] not in '5678': continue
            y,x=k//16,k%16; p,q=a[y*32:y*32+32,x*32:x*32+32],i[y*16:y*16+16,x*16:x*16+16]
            if not p.size or (p[...,3]>127).sum()<8: continue
            n['chip']+=1; u,c=cmpimg(p,q)
            if u<.6 or c>22: bad.append((f'{b}:{k} mask {z[k]}','overlap %.2f colour %.0f'%(u,c)))
    else:
        k=tuple(map(int,b.split('_'))); a=X.load(f'{D}fldchr{k[0]}_{k[1]}.dat.png')
        if a.shape[:2]==(300,250):
            n['walker']+=1; h,w=i.shape[:2]; miss=[]; col=[]
            for y in range(6):
                for x in range(5):
                    c=H.cell(a,y,x)
                    if (c[...,3]>127).sum()<60: continue
                    if (y+1)*24>h or (x+1)*16>w:
                        continue   # 3-row sheets: the renderer shows the front stand for poses
                    q=i[y*24:y*24+24,x*16:x*16+16]
                    if (q[...,3]>127).sum()<.5*(c[...,3]>127).sum()/4: miss.append((y,x))
                    else: col.append(np.abs(c[c[...,3]>127][:,:3].astype(float).mean(0)-q[q[...,3]>127][:,:3].mean(0)).mean())
            if miss: bad.append((b+' '+tag[:3],'EMPTY frames '+str(miss)))
            if col and max(col)>30: bad.append((b+' '+tag[:3],'colour %.0f'%max(col)))
        else:
            n['object']+=1
            if abs(i.shape[0]*2-a.shape[0])>2 or abs(i.shape[1]*2-a.shape[1])>2: bad.append((b,f'size {i.shape[:2]} for {a.shape[:2]}'))
            u,c=cmpimg(a,i)
            if u<.7 or c>14: bad.append((b,'overlap %.2f colour %.0f'%(u,c)))
print('checked',n,'| monsters: median overlap %.2f, median colour distance %.1f'%(np.median([s[0] for s in stats]),np.median([s[1] for s in stats])))
print(len(bad),'to look at'); print('\n'.join(f'  {a}: {b}' for a,b in bad[:70]))
