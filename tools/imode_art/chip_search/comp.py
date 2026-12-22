import os,sys,glob,collections,numpy as np
from PIL import Image,ImageDraw
R='/home/you/projects/ffd-decomp/'; W=R+'build/scratch/m126/'
def load_maps():
    out=[];cur=None
    for l in open(R+'build/test/art/maps.txt'):
        p=l.split()
        if p[0]=='map':
            cur=dict(ch=int(p[1]),id=int(p[2]),w=int(p[3]),h=int(p[4]),s=[f'mc{p[5]}_{p[6]}',f'mc{p[7]}_{p[8]}'],L=[]);out.append(cur)
        elif p[0]=='L': cur['L'].append(None if p[2]=='-' else np.frombuffer(bytes.fromhex(p[2]),'>u2').reshape(cur['h'],cur['w']).astype(int))
    return out
_c={}
def sheet(kind,s):
    k=(kind,s)
    if k not in _c:
        if kind=='android': a=Image.open(R+f'build/test/art/{s}.dat.png').convert('RGBA')
        elif kind=='prop':  # live + every installed chip
            a=np.array(sheet('live',s)).copy(); t=R+f'assets/imode_chips/{s}.txt'
            if os.path.exists(t):
                m=open(t).read(); im=np.array(Image.open(R+f'assets/imode_chips/{s}.png').convert('RGBA').resize((512,512),0))
                for c in range(256):
                    if m[c]!='0': y,x=c//16*32,c%16*32; a[y:y+32,x:x+32]=im[y:y+32,x:x+32]
            a=Image.fromarray(a)
        else:
            f=W+f'live/{s}.dat.png'; a=Image.open(f if os.path.exists(f) else R+f'build/test/art/{s}.dat.png').convert('RGBA')
        _c[k]=a
    return _c[k]
def comp(m,kind,x0,y0,w,h,only=None):
    im=Image.new('RGBA',(w*32,h*32),(40,0,40,255))
    for L in m['L']:
        if L is None: continue
        for y in range(h):
            for x in range(w):
                X,Y=x0+x,y0+y
                if not(0<=X<m['w'] and 0<=Y<m['h']): continue
                v=L[Y,X]; c=v&255; b=v>>8
                if not v or b>1: continue
                a=sheet(kind,m['s'][b])
                if a.size[1]<(c//16+1)*32: continue
                t=a.crop((c%16*32,c//16*32,c%16*32+32,c//16*32+32)); im.paste(t,(x*32,y*32),t)
    return im.convert('RGB')
