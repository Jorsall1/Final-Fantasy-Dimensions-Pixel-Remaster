import glob,os,re,collections
from PIL import Image,ImageDraw
D='build/scratch/ch2/and/'
def sheet(pairs,out,cols=6,cw=300,ch=165):
    o=Image.new('RGB',(cw*cols,ch*((len(pairs)+cols-1)//cols)),(70,70,90)); d=ImageDraw.Draw(o)
    for n,(t,a,b) in enumerate(pairs):
        x,y=n%cols*cw,n//cols*ch
        A=Image.open(a).convert('RGBA'); B=Image.open(b).convert('RGBA') if b else None
        d.text((x+2,y+1),f'{t} {A.size}|{B.size if B else "-"}',fill='white')
        for j,q in enumerate((A,B)):
            if q is None: continue
            s=min((cw/2-4)/q.width,(ch-16)/q.height,3); q=q.resize((max(1,int(q.width*s)),max(1,int(q.height*s))),0); o.paste(q,(x+2+j*cw//2,y+14),q)
    o.save(out); print(out,o.size)
I=collections.defaultdict(list)
for f in sorted(glob.glob('assets/imode_extract/sprites/battle_effects/*/g*.png')): I[tuple(map(int,re.findall(r'\d+',os.path.basename(f))))].append(f)
ids=sorted({k[1] for k in I if k[0]==2})
p=[]
for i in ids:
    k=min(k for k in I if k[:2]==(2,i)); a=f'{D}efcimg2_{k[1]}_{k[2]}.dat.png'
    if os.path.exists(a): p.append((f'2_{k[1]}_{k[2]}',a,I[k][0]))
sheet(p[::2],'build/scratch/ch2/eff2.png')
q=[(f'feimg{n}_{c}',f'{D}feimg{n}_{c}.dat.png',(glob.glob(f'assets/imode_extract/sprites/field_effects/*/{n:03d}_{c:02d}.png')+[None])[0]) for n in range(7) for c in range(3) if os.path.exists(f'{D}feimg{n}_{c}.dat.png')]
q+=[(f'1_{k[1]}_{k[2]}',f'{D}efcimg1_{k[1]}_{k[2]}.dat.png',I[k][0]) for k in sorted(I) if k[0]==1 and os.path.exists(f'{D}efcimg1_{k[1]}_{k[2]}.dat.png')]
q+=[(os.path.basename(f)[:-8],f,None) for f in sorted(glob.glob(D+'fldchr*_*_*.png'))[:8]+glob.glob(D+'sysimg*')+glob.glob(D+'sys_etc*')]
q+=[(f'0_{k[1]}_{k[2]}',f'{D}efcimg0_{k[1]}_{k[2]}.dat.png',I[k][0]) for k in sorted(I) if k[0]==0][::9]
sheet(q,'build/scratch/ch2/misc.png')
