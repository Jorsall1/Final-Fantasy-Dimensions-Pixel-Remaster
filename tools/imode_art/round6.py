"""Round 6 (user 2026-12-15): field sheets that still showed Android art and have a real i-mode drawing in another colour. The i-mode sheet is
only read; each of its colours is moved the way Android moves the same colour from its first palette to the wanted one. Output:
build/scratch/ch2/round6/characters/KKK_PP.png. Also the pickaxe (177), drawn (no i-mode picture). The slot machine (174) stays Android's (user)."""
import sys,glob,collections,numpy as np
sys.path[:0]=['tools/imode_art']
from PIL import Image
from PIL.PngImagePlugin import PngInfo
import bosses as B
D='build/scratch/ch2/and/'; OUT='build/scratch/ch2/round6/characters/'; A=lambda f:np.array(Image.open(f).convert('RGBA'))
LIST=[(10,2),(12,1),(12,2),(86,1),(86,2),(86,3),(99,1),(148,1),(154,1)]
def real(k): return A(sorted(glob.glob(f'assets/imode/*/sp/field_sprites/z11_{k:03d}.png'),key=lambda p:-np.prod(Image.open(p).size))[0])
def recolour(k,p):
    a0,ap,r=A(D+f'fldchr{k}_0.dat.png'),A(D+f'fldchr{k}_{p}.dat.png'),real(k); assert a0.shape==ap.shape,(a0.shape,ap.shape); m=(a0[...,3]>200)&(ap[...,3]>200); pair=collections.defaultdict(collections.Counter)
    for x,y in zip(map(tuple,a0[m][:,:3]),map(tuple,ap[m][:,:3])): pair[x][y]+=1
    K=np.array(list(pair)); V=np.array([max(c,key=c.get) for c in pair.values()]); N=np.array([sum(c.values()) for c in pair.values()]); KL,VL=B.lab(K),B.lab(V); o=r.copy()
    for c in {tuple(int(v) for v in q[:3]) for q in r[r[...,3]>0]}:
        if sum(c)<60: continue
        d=np.sqrt(((KL-B.lab(np.array(c)))**2).sum(-1)); w=np.exp(-(d-d.min())/3)*np.sqrt(N); t=(V*w[:,None]).sum(0)/w.sum(); s=(K*w[:,None]).sum(0)/w.sum(); n=np.clip(t+(np.array(c)-s)*.5,0,255).round().astype(np.uint8); o[(r[...,:3]==c).all(-1)&(r[...,3]>0),:3]=n
    return o
PICK='''
............kk.
.kk........kbbk
kDsk......kbBck
kDlk.....kbBck.
kDlk....kbBck..
kDllk..kbBck...
kDllkkkbBck....
.kDllsgBck.....
.kDllssgkk.....
..kDlsSsk......
.kbkssslllkk...
kbBckDllllllkk.
kbck.kkDDllllsk
.kk....kkkkkkk.'''
BAR='''
.kkkkkkkkkkkkkk.
kkwwwwwwwwwwwwkk
kwwkkkkkkkkkkwwk
kskkkkkkkkkkkksk
kskwwkkkwkkwwksk
kskwkwkwkwkwkwsk
kskwkwkwkwkwkwsk
kskwwkkwwwkwwksk
kskwkwkwkwkwkwsk
kskwkwkwkwkwkwsk
kskwwkkwkwkwkwsk
kskkkkkkkkkkkksk
kwwkkkkkkkkkkwwk
kkwwwwwwwwwwwwkk
.kkkkkkkkkkkkkk.'''
P3=dict(k='101010',w='f4f4f4',s='6c6c6c')
P2=dict(k='101010',b='815f44',B='b08458',c='514138',D='50646a',l='9bafaf',s='758585',S='d0dede',g='5a6a6a')
def drawn(t,pal,y0,x0):
    o=np.zeros((150,125,4),np.uint8); R=t.strip('\n').split('\n')      # half of Android's 250 x 300 sheet, at Android's place
    for y,r in enumerate(R):
        assert len(r)==len(R[0]),(y,r,len(r))
        for x,c in enumerate(r):
            if c!='.': o[y0+y,x0+x]=(*B.hx(pal[c]),255)
    return o
def save(o,n,key,why): i=PngInfo(); i.add_text(key,why); Image.fromarray(o).save(OUT+n+'.png',pnginfo=i)
if __name__=='__main__':
    for k,p in LIST: save(recolour(k,p),f'{k:03d}_{p:02d}','ffd-recreation',f'recoloured copy of real i-mode {k}')
    save(drawn(PICK,P2,1,1),'177_00','ffd-recreation','pickaxe, drawn (no i-mode picture)'); c=np.zeros((144,80,4),np.uint8); c[5:20,:16]=drawn(BAR,P3,0,0)[:15,:16]; save(c,'176_00','ffd-recreation','BAR, a symbol of the slot machine, drawn (no i-mode picture)'); print('written',len(LIST)+2)
