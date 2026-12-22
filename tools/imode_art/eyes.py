"""Character stand-ins: the eyes lost in the half size, placed by hand from the Android sheets (i-mode way: 2 px high, pupil + white)."""
import glob,os,sys; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, build_imode_extra as X, pixelate as P
from PIL import Image,ImageDraw
from PIL.PngImagePlugin import PngInfo
C='assets/imode_extract/sprites/characters/'; D='build/scratch/ch2/and/fldchr'
# chara: row, rows high, front (white, pupil, pupil, white) columns, side (pupil, white), pupil colour (None: sampled at the Android eye x, y)
E={131:(9,2,(4,5,8,9),(4,5),None),166:(9,2,(4,5,9,10),(4,5),(78,84,112)),168:(7,2,(4,5,9,10),(4,5),(48,66,158)),171:(8,2,(4,5,9,10),(4,5),(52,56,60)),129:(8,1,(5,6,8,9),None,(24,24,30))}
def head(c): m=c[...,3]>127; return np.where(m[...,None],c[...,:3],0).astype(int)[:34]
def move(a,b):
    """how far frame b's head is from frame a's (Android pixels)"""
    A,B=head(a),head(b); return min((np.abs(A[4:30,8:42]-B[4+dy:30+dy,8+dx:42+dx]).sum(),abs(dx)+abs(dy),dy,dx) for dy in range(-3,4) for dx in range(-5,6))[2:]
def isskin(v): r,g,b=[int(q) for q in v[:3]]; return r>185 and r>g>=b-5 and 20<r-b<150 and g>115
show=[]
for f in sorted(glob.glob(C+'*/*.png')):
    im=Image.open(f); w=im.info.get('ffd-standin'); k,p=map(int,os.path.basename(f)[:-4].split('_'))
    if not w or k not in E: continue
    r0,hh,fr,sd,col=E[k]; a=X.load(f'{D}{k}_{p}.dat.png'); cell=lambda y,x:a[y*50:y*50+50,x*50:x*50+50]; o=np.zeros((144,80,4),np.uint8)
    old=np.array(im.convert('RGBA')); base=X.load(f'build/scratch/ch2/standins_v2/{f}'); o=base.copy()   # always from the plain stand-in
    c0=cell(0,0); sk=[v for v in c0[12:30,16:34].reshape(-1,4) if isskin(v)]; sk=np.median(np.array(sk)[:,:3],0)
    if col is None: q=c0[19:23,20:24,:3].reshape(-1,3).astype(int); q=q[(q.sum(1)<520)]; cc=q[np.argmax(q.max(1)-q.min(1))]
    else: cc=np.array(col)
    for y,x,ref,kind in((0,0,(0,0),0),(0,1,(0,0),0),(0,2,(0,0),0),(0,4,(0,0),0),(1,4,(0,0),0),(2,0,(2,0),1),(2,1,(2,0),1),(2,2,(2,0),1)):
        if (cell(y,x)[...,3]>127).sum()<60 or (kind and sd is None): continue
        dy,dx=(0,0) if (y,x)==ref else move(cell(*ref),cell(y,x)); dy,dx=int(np.round(dy/2+.01)),int(np.round(dx/2+.01)); t=o[y*24:y*24+24,x*16:x*16+16]; r=r0+dy
        pix=[(fr[0]+dx,0),(fr[1]+dx,1),(fr[2]+dx,1),(fr[3]+dx,0)] if not kind else [(sd[0]+dx,1),(sd[1]+dx,0)]
        for c in range(min(q for q,_ in pix),max(q for q,_ in pix)+1):   # the smear goes back to skin
            for rr in range(r,r+hh+1):
                if 0<=c<16 and t[rr,c,3] and not isskin(t[rr,c]) and t[rr,c,:3].astype(int).sum()<430 and (k!=129): t[rr,c,:3]=sk
        for c,pu in pix:
            for i in range(hh):
                if not(0<=c<16) or not t[r+i,c,3]: continue
                t[r+i,c,:3]=((20,20,24) if i==0 and hh>1 and cc.sum()>150 else cc) if pu else ((255,255,255) if i==0 else (226,226,236))
    show.append((k,a,base,o))
    if '--dry' not in sys.argv: i=PngInfo(); i.add_text('ffd-standin',w); Image.fromarray(o).save(f,pnginfo=i)
S=Image.new('RGB',(1300,len(show)*130),(60,90,90)); d=ImageDraw.Draw(S)
for n,(k,a,b,o) in enumerate(show):
    y=n*130; d.text((0,y),str(k),fill='white')
    for j,(q,c,m) in enumerate(((a,50,2),(b,0,5),(o,0,5))):
        for i,(u,v) in enumerate(((0,0),(0,1),(2,0),(2,1),(0,4))):
            z=q[u*50:u*50+50,v*50:v*50+50] if c else q[u*24:u*24+24,v*16:v*16+16]; z=Image.fromarray(z).resize((z.shape[1]*m,z.shape[0]*m),0); S.paste(z,(20+j*425+i*82-(12 if c else 0),y+5+(18 if c else 0)),z)
S.save('build/scratch/ch2/eyes.png')
