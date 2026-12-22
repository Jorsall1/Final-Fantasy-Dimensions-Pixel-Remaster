"""Character 129 (the blue Dragoon) from the real i-mode Dragoon job, sheet 040 palette 3 (user 2026-12-15: "just recolor the Dragoon that we
have"). The sheet itself is only read. Side views: poses 12, 11, 13 = Android's (2,0), (2,1), (2,2), recoloured copies. The user chose front B
(redraw.py); front() is the rejected front A (the helmet of kneeling pose 6). Output: redraw/129_00.png"""
import sys; sys.path[:0]=['tools/imode_art']
import numpy as np, redraw as R
from PIL import Image
SRC='assets/imode/chapter4_v1.3.0/sp/field_sprites/z11_040_pal3.png'; OUT='build/scratch/ch2/redraw/'
hx=lambda h:tuple(int(h[i:i+2],16) for i in(0,2,4))
BASE={'101010':'101010','2a4263':'314678','335884':'4060b5','4d78ac':'4f7fe6','6993c4':'6d9ff6','f6c4a9':'f2bd94','f09d83':'db9d69','ca7257':'a76446','f0f0f0':'f0f0f0',
 'e5d82a':'eb3551','e5b137':'ab2532','a13b03':'98bb18','662603':'679200','d94d00':'eb3551','e46c2a':'ab2532'}
M={hx(k):hx(v) for k,v in BASE.items()}
def pose(q): return np.array(Image.open(SRC).convert('RGBA'))[q//7*24:q//7*24+24,q%7*16:q%7*16+16]
def recolour(a,side=True):
    o=a.copy()
    for y in range(24):
        for x in range(16):
            if a[y,x,3]<128: continue
            c=tuple(int(v) for v in a[y,x,:3]); assert c in M,c; o[y,x,:3]=M[c]
            if side and c==hx('d94d00'):
                if y<=11: o[y,x,:3]=hx('5f5520')          # the iris
                elif x<=6: o[y,x,:3]=hx('98bb18')         # the belt's buckle, seen from the side
    return o
def front():
    k=recolour(pose(6),False); kk=pose(6); o=np.zeros((24,16,4),np.uint8)
    for y in range(10):
        for x in range(7):
            p=k[y+5,x]
            if tuple(kk[y+5,x,:3])==hx('d94d00') and p[3]: p=np.array([*hx('98bb18'),255],np.uint8)   # the crest's eyes are green here
            o[y,1+x]=p; o[y,14-x]=p
    body=R.draw(129); pal={**R.C[129][0],'k':'101010'}
    for y,r in((10,'..kdkwkddkwkdk..'),(11,'...kksssssskk...')):
        for x,c in enumerate(r):
            if c!='.': o[y,x]=[*hx(pal[c]),255]
    o[12:]=body[12:]; return o
# Front steps as the real soldier 57 does them (the head stays, one hand comes forward, the other leg goes back; step 2 = step 1 mirrored)
STEP='''
kkMmdmbbbbmdkkkk
kbmkookggkookrrk
kbmkrmbbbbmkttsk
krrkrMmnnmMksstk
kstkdmbknMrkstkk
.kkkmbbkndMkkkk.
...kmbbkkkkkk...
...kkkkkk.......'''
BACK='''
kk...kkkkkk...kk
kbkkkmbbbbmkkkbk
kmbkmbbbbbbmkbmk
kmmbmbbbbbbmbmmk
kMmbmbbbbbbmbmMk
.kdMmbbbbbbmMdk.
.kMMmmbbbbmmMMk.
..kdMmmmmmmMdk..
..kddMMmmMMddk..
..kkdddMMdddkk..
...kddddddddk...
...kkkMMMMkkk...
.kkkkdbbbbdkkkk.
kbmkdmbbbbmdkmbk
kbbmkmbbbbmkmbbk
krrrkdmmmmdkrrrk
kkMmdkmmmmkdmMkk
kbmkooooooookmbk
kbmkmmMrrMmmkmbk
krrkmMrkkrMmkrrk
kstkMrknnkrMktsk
.kkkkbMkkMbkkkk.
..kmbbmkkmbbmk..
...kkkkkkkkkk...'''
BACKSTEP='''
kkMmdkmmmmkdmkkk
kbmkooooooookrrk
kbmkmmMrrMmkttsk
krrkmMrkkrMksstk
kstkMrkkkkrkttkk
.kkkbMkkdMkkkkk.
...kmbbkkkkkk...
...kkkkkk.......'''      # (Android's sheet has one back pose only; the steps are ours, user 2026-12-15)
def grid(rows):
    pal={**R.C[129][0],'k':'101010'}; o=np.zeros((len(rows),16,4),np.uint8)
    for y,r in enumerate(rows):
        assert len(r)==16,(y,r,len(r))
        for x,c in enumerate(r):
            if c!='.': o[y,x]=[*hx(pal[c]),255]
    return o
def sheet():
    """the 80 x 144 walking sheet the game reads: row 0 front, 1 back, 2 side (stand, step, step)"""
    f=R.draw(129); s1=f.copy(); s1[16:]=grid(STEP.strip().split('\n')); s2=s1.copy(); s2[12:]=s1[12:,::-1]; s2[:12]=f[:12]
    b=grid(BACK.strip().split('\n')); b1=b.copy(); b1[16:]=grid(BACKSTEP.strip().split('\n')); b2=b1.copy(); b2[12:]=b1[12:,::-1]
    o=np.zeros((144,80,4),np.uint8)
    for (y,x),c in {(1,1):b1,(1,2):b2,(0,0):f,(0,1):s1,(0,2):s2,(1,0):grid(BACK.strip().split('\n')),(2,0):recolour(pose(12)),(2,1):recolour(pose(11)),(2,2):recolour(pose(13))}.items(): o[y*24:y*24+24,x*16:x*16+16]=c
    return o
if __name__=='__main__':
    from PIL.PngImagePlugin import PngInfo
    i=PngInfo(); i.add_text('ffd-recreation','side views: i-mode Dragoon (040) recoloured; front and back drawn in the i-mode style'); Image.fromarray(sheet()).save(OUT+'129_00.png',pnginfo=i)
