"""Which real i-mode drawings can stand in, recoloured, for the Android effects and backgrounds that have no i-mode version (NOT_CREATED.md)?
Draws Android | i-mode source | the source in Android's colours. Only copies are recoloured. usage: reuse.py OUT_PREFIX"""
import sys,glob,numpy as np
from PIL import Image,ImageDraw,ImageFont
D='build/scratch/ch2/and/'
def src(n):
    for p in sorted(glob.glob(f'assets/imode_extract/sprites/*/*/{n}.png'),key=len):
        i=Image.open(p)
        if not any('ffd' in k for k in i.info): return i.convert('RGBA')
    raise SystemExit('no '+n)
lum=lambda c:c[...,0]*.299+c[...,1]*.587+c[...,2]*.114
def recolour(i,ref):
    """the source's shades, darkest to brightest, take the reference's colours at the same rank"""
    a=np.array(i); m=a[...,3]>0; r=np.array(ref.convert('RGBA')).reshape(-1,4).astype(float); r=r[r[:,3]>70]; w=r[:,3]; o=np.argsort(lum(r[:,:3]),kind='stable'); r,w=r[o],w[o]; cw=np.cumsum(w)/w.sum()
    px=a[m][:,:3]; u,k,n=np.unique(px,axis=0,return_inverse=True,return_counts=True); k=k.ravel(); q=np.argsort(lum(u.astype(float)),kind='stable'); c=np.cumsum(n[q])/n.sum(); lo=np.concatenate([[0],c[:-1]]); new=np.zeros((len(u),3))
    for j,(a0,a1) in enumerate(zip(lo,c)):
        s=(cw>=a0)&(cw<=a1); s=s if s.any() else np.arange(len(cw))==min(np.searchsorted(cw,(a0+a1)/2),len(cw)-1); new[q[j]]=(r[s,:3]*w[s,None]).sum(0)/w[s].sum()
    a[m,:3]=new[k].round(); return Image.fromarray(a)
M=[(108,['g2_019_00'],'drops, ripples'),(136,['g2_006_00'],'claw marks'),(116,['g2_069_00','g2_070_00'],'staves, sword'),(115,['g2_075_00'],'skulls'),(109,['g2_052_00'],'fireballs'),(121,['g2_013_00'],'lightning'),(123,['g2_014_00'],'lightning'),(122,['g2_033_00'],'burst'),(110,['g2_033_00'],'burst'),(139,['g2_033_00'],'burst'),(105,['g2_016_00'],'smoke'),(142,['g2_005_00'],'darts'),(98,['g1_001_00'],'plumes'),(114,['g2_065_00','g2_067_00','g2_068_00','g2_088_00'],'heart, star, notes, triangle'),(144,['g2_056_00'],'ground cracks'),(146,['g2_056_00'],'ground cracks'),(145,['g2_028_00','g2_044_00'],'rocks'),(120,['g2_083_00'],'fan (our sheet 185)'),(107,['g2_021_00'],'bubbles'),(135,['g2_008_00'],'cuts'),(131,['g2_047_00'],'dragon head'),(132,['g2_078_00'],'ball'),(133,['g2_032_00'],'beam'),(134,['g2_061_00'],'gold bars'),(143,['g2_023_00'],'flare'),(112,['g2_009_00'],'fire trail'),(140,['g2_079_00'],'whirl'),(106,['g2_035_00'],'sparks'),(111,['g2_040_00'],'sparkles'),(127,['g2_053_00'],'wave'),(151,['g2_053_00'],'water'),(100,['g2_057_00'],'discs, ice'),(141,['g2_058_00'],'light fan'),(125,['g2_020_00','g2_067_00'],'discs, moon'),(149,['g2_051_00','g2_067_00'],'crescent'),(130,['g2_066_00'],'streaks'),(138,['g2_002_00'],'streaks'),(119,['g2_023_00'],'beam'),(124,['g2_043_00'],'sphere'),(126,['g2_077_00','g2_021_00'],'rings'),(148,['g2_060_00','g2_021_00'],'rings')]
# judged by eye, 2026-12-15. BEST: the same kind of drawing, a recolour and a new frame layout. PARTS: pieces to build from. The rest: nothing close (glow.py's way)
BEST=[108,136,109,121,122,110,139,142,135,116,114,120]
PARTS=[98,115,145,144,146,105,107,123,133,134,143,112,138,125,100]
KEEP={116,120}                                             # already in the right colours
def join(L):
    i=Image.new('RGBA',(sum(x.width+4 for x in L),max(x.height for x in L))); x=0
    for q in L: i.paste(q,(x,0)); x+=q.width+4
    return i
def fit(I,i,x,y,w,h):
    i=i.crop(i.getbbox()); z=min(w/i.width,h/i.height,5); z=int(z) if z>=1 else z; i=i.resize((max(1,int(i.width*z)),max(1,int(i.height*z))),0); I.paste(i,(int(x+(w-i.width)/2),int(y+(h-i.height)/2)),i)
def sheets(out):
    T={m[0]:m for m in M}
    for name,ids in(('best',BEST),('parts',PARTS)): sheet(f'{out}_{name}.png',[T[k] for k in ids])
def sheet(out,M):
    f=ImageFont.load_default(17); W=1600; ch=190
    for pg in(0,):
        L=M; I=Image.new('RGB',(W,30+-(-len(L)//2)*ch),(58,74,58)); d=ImageDraw.Draw(I)
        for c in(0,1):
            for j,t in enumerate(('Android','real i-mode','recoloured copy')): d.text((c*800+12+j*262,6),t,font=f,fill=(255,230,90))
        for j,(k,s,t) in enumerate(L):
            x=j%2*800; y=30+j//2*ch; d.rectangle((x+4,y,x+794,y+ch-6),fill=(86,106,86)); a=Image.open(sorted(glob.glob(f'{D}efcimg2_{k}_*.png'))[0]).convert('RGBA'); r=join([src(n) for n in s]); q=r if k in KEEP else join([recolour(src(n),a) for n in s]); d.text((x+10,y+2),f'{k}  {t}   <- {" + ".join(n[:-3] for n in s)}',font=f,fill='white')
            for n,i in enumerate((a,r,q)): fit(I,i,x+8+n*262,y+24,254,ch-34)
        I.save(out)
if __name__=='__main__': sheets(sys.argv[1])
