import glob,os,re,collections,json,numpy as np
from PIL import Image,ImageDraw
D='build/scratch/ch2/and/'
A=lambda f:np.array(Image.open(f).convert('RGBA'))
def crop(c):
    m=c[...,3]>127
    if m.sum()<12: return None
    y,x=np.nonzero(m); return c[y.min():y.max()+1,x.min():x.max()+1]
def score(c,b):
    H,W=b.shape[:2]
    if abs(H-c.shape[0]/2)>5 or abs(W-c.shape[1]/2)>5: return -1
    x=np.array(Image.fromarray(c).resize((W,H),0)); m,k=x[...,3]>127,b[...,3]>127; u=m&k
    if u.sum()<10: return -1
    e=np.abs(x[u][:,:3].astype(float)-b[u][:,:3]).mean()
    return (u.sum()/(m|k).sum())-e/120
def sheets(k,p):
    out=[]
    for f in sorted(glob.glob(f'assets/imode/*/sp/field_sprites/z11_{k:03d}'+(f'_pal{p}' if p else '')+'.png')+glob.glob(f'assets/imode_extract/sprites/characters/*/{k:03d}_{p:02d}.png')): out.append((f,A(f)))
    return sorted(out,key=lambda t:-t[1].shape[0]*t[1].shape[1])
# the battle's own calibration: the 5x6 Android sheet's cells vs the i-mode 5x6 cells
vote=[collections.Counter() for _ in range(5)]; res={}; nosheet=[]; small=[]
for f in sorted(glob.glob(D+'fldchr*_*_*.png')):
    k,p,_=map(int,re.findall(r'\d+',os.path.basename(f))[:3]); a=A(f); S=sheets(k,p) or sheets(k,0)
    if not S: nosheet.append((k,p)); continue
    g,b=S[0]
    if b.shape[:2]!=(144,80): small.append((k,p,b.shape[:2])); continue
    r=[]
    for i in range(5):
        c=crop(a[:,i*50:i*50+50])
        if c is None: r.append(None); continue
        q=[(score(c,d),y*5+x) for y in range(6) for x in range(5) for d in [crop(b[y*24:y*24+24,x*16:x*16+16])] if d is not None]
        s,j=max(q) if q else (-1,-1); r.append((round(float(s),2),j)); vote[i][j]+=s>.4
    res[(k,p)]=(g,r)
print('sheets',len(res)+len(nosheet)+len(small),'with 80x144 i-mode sheet',len(res),'no i-mode sheet',nosheet,'\nsmaller i-mode sheet',small)
for i in range(5): print('pose',i,'votes (cell: count)',vote[i].most_common(5))
ks=sorted(res)[:12]+sorted(res)[40:46]
o=Image.new('RGB',(2*640,9*104),(60,90,90)); d=ImageDraw.Draw(o); cell=[v.most_common(1)[0][0] for v in vote]
for n,k in enumerate(ks):
    x,y=n%2*640,n//2*104; a=Image.open(f'{D}fldchr{k[0]}_{k[1]}_1.dat.png').convert('RGBA'); o.paste(a,(x,y+30),a); b=Image.fromarray(A(res[k][0])); d.text((x,y),f'{k} {res[k][1]}',fill='white')
    for i,j in enumerate(cell): q=b.crop((j%5*16,j//5*24,j%5*16+16,j//5*24+24)).resize((32,48),0); o.paste(q,(x+270+i*50,y+30),q)
o.save('build/scratch/ch2/poses.png')
# icons: Android 16 px cells of sysimg0 vs i-mode icon_all 8 px cells
a=A(D+'sysimg0_0.dat.png'); b=A('assets/imode/gladiators_hall_v1.7.0/icon_all.png'); print('icon_all',b.shape)
for s in(8,):
    R=[]
    for y in range(0,10):
        for x in range(16):
            c=a[y*16:y*16+16,x*16:x*16+16]
            if (c[...,3]>127).sum()<20: continue
            h=c.reshape(8,2,8,2,4).astype(float).mean((1,3)); best=[]
            for v in range(b.shape[0]//8):
                for w in range(b.shape[1]//8):
                    t=b[v*8:v*8+8,w*8:w*8+8].astype(float); m,n=h[...,3]>127,t[...,3]>127
                    if n.sum()<4: continue
                    u=m&n; 
                    if u.sum()<4: continue
                    best.append((u.sum()/(m|n).sum()-np.abs(h[u][:,:3]-t[u][:,:3]).mean()/150,v*26+w))
            z=max(best) if best else (0,-1); R.append((y*16+x,z[1],round(float(z[0]),2)))
    print('icons',[r for r in R])
