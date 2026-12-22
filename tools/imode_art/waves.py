"""The recreations' waving poses and faces (after compose.py): body and arm from ONE i-mode wave cell, the head from the front stand."""
import sys; sys.path[:0]=['tools','tools/imode_art']
import numpy as np, build_imode_extra as X, compose as C, hybrid as H
from PIL import Image,ImageDraw
C16=lambda I,y,x:I[y*24:y*24+24,x*16:x*16+16].copy()
def skin(c): r,g,b=[int(v) for v in c[:3]]; return r>165 and r>g>b and 25<r-b<135 and g-b<75
def shift(a,dy,dx):
    o=np.zeros_like(a); h,w=a.shape[:2]; o[max(dy,0):h+min(dy,0),max(dx,0):w+min(dx,0)]=a[max(-dy,0):h+min(-dy,0),max(-dx,0):w+min(-dx,0)]; return o
def arm(stand,wave):
    """-> offset of the wave's body against the stand, and the pixels that are the raised arm (left side)"""
    best=max(((((shift(stand,dy,dx)[...,:3]==wave[...,:3]).all(-1)&(wave[...,3]>127)&(shift(stand,dy,dx)[...,3]>127)).sum(),dy,dx) for dy in(-1,0,1) for dx in(-2,-1,0,1,2,3))); s=shift(stand,best[1],best[2])
    m=(wave[...,3]>127)&~((s[...,:3]==wave[...,:3]).all(-1)&(s[...,3]>127)); m[:,8:]=False; m[18:]=False; return best[1],best[2],m
def faces(o,k,h):
    """skin, eye whites and pupils keep the i-mode colours"""
    I=C.IM(h)
    for y in range(3):
        for x in range(5):
            if (y+1)*24>I.shape[0] or (x+1)*16>I.shape[1]: continue
            a,t=C16(I,y,x),o[y*24:y*24+24,x*16:x*16+16]
            for r in range(5,15):
                for c in range(16):
                    if a[r,c,3]>127 and t[r,c,3] and (skin(a[r,c]) or (min(a[r,c,:3])>200) ) and not (h==50 and a[r,c,0]-int(a[r,c,2])>120): t[r,c]=a[r,c]
    return o
def build(k,h,b):
    o=C.compose(k,h,b); o=faces(o,k,h) if k!=183 or True else o
    if k==197:
        for y in(0,):
            for x in range(3):
                t=o[:24,x*16:x*16+16]; e=C16(C.IM(79),0,x)
                for r in range(10,15):
                    for c in range(4,12):
                        if e[r,c,3]>127 and e[r,c,2]>=e[r,c,0] and max(e[r,c,:3])>60 and t[r,c,3]: t[r,c]=e[r,c]   # the eyes' colour
    stand=o[:24,:16].copy()
    if k in(183,190):
        IB=C.IM(75); M,R=C.AN(k),C.AN(75); mp=C.partmap(R,M,'body'); pm=C.posmap(IB,R,M,'body',mp)
        for y in(0,1):
            w=C16(IB,y,4); dy,dx,m=arm(C16(IB,0,0),w); body=C.paint(w,pm,mp); head=shift(stand,dy,dx); cut=13+dy; c=np.zeros_like(w)
            c[cut:]=body[cut:]; hm=head[:cut,:,3]>0; c[:cut][hm]=head[:cut][hm]; a=m.copy()
            for r,q in zip(*np.nonzero(a)):
                v=body[r,q].copy()
                if skin(w[r,q]): v=w[r,q]
                c[r,q]=v
            o[y*24:y*24+24,64:80]=c; print(k,'wave',y,'offset',dy,dx,'arm pixels',int(m.sum()))
    if k==197:
        D=C.IM(75)
        for y in(0,1):
            w=C16(D,y,4); dy,dx,m=arm(C16(D,0,0),w); c=shift(stand,0,1 if y else 0); c2=c.copy(); down=3
            c2[14:19,0:4]=0   # the hanging arm on that side is the raised one now
            for r,q in zip(*np.nonzero(m)):
                v=w[r,q].copy()
                if not skin(v): L=v[:3].astype(int).mean(); v[:3]=(17,17,17) if L<38 else (190,184,186) if L<62 else (239,233,231)
                if r+down<24: c2[r+down,q]=v
            o[y*24:y*24+24,64:80]=c2; print(k,'wave',y,'offset',dy,dx,'arm pixels',int(m.sum()))
    if k==207:   # body 181's long hair over the dress: the dress goes on there
        for y in range(3):
            for x in range(4):
                t=o[y*24:y*24+24,x*16:x*16+16]
                for r in range(15,23):
                    for c in range(16):
                        if t[r,c,3] and int(t[r,c,2])>int(t[r,c,0])+8: t[r,c,:3]=(250,226,160) if r%3 else (236,200,130)
    return o
if __name__=='__main__':
    J=((183,29,75),(190,29,75),(189,50,83),(207,16,181),(197,79,79)); S=Image.new('RGB',(1300,5*250),(60,90,90)); d=ImageDraw.Draw(S)
    for n,(k,h,b) in enumerate(J):
        o=build(k,h,b); Image.fromarray(o).save(f'build/scratch/ch2/hybrids/{k}_00.png'); M=C.AN(k); d.text((0,n*250),str(k),fill='white')
        for i,(y,x) in enumerate(((0,0),(1,0),(2,0),(2,1),(0,3),(0,4),(1,4))):
            z=Image.fromarray(M[y*50:y*50+50,x*50:x*50+50]).resize((75,75),0); S.paste(z,(i*180+30,n*250+6),z); z=Image.fromarray(o[y*24:y*24+24,x*16:x*16+16]).resize((112,168),0); S.paste(z,(i*180+10,n*250+78),z)
    S.save('build/scratch/ch2/waves2.png')
