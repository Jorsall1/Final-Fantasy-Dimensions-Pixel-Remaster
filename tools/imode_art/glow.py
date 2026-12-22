"""The glowing field objects in the i-mode style (user 2026-12-15: "make an i-Mode version" of the rest): half Android's size, each piece in at most
8 shades, hard pixels. i-mode draws light as solid pixels (real sheets 92, 125, 151, 154, 204): pieces that are things are solid; light, smoke and
the dome must let the map show through: three hard steps instead of a soft blur. Output: build/scratch/ch2/round6/characters (label ffd-standin)."""
import sys,collections,numpy as np
sys.path[:0]=['tools/imode_art','tools']
from PIL import Image
from PIL.PngImagePlugin import PngInfo
import bosses as B
D='build/scratch/ch2/and/'; OUT='build/scratch/ch2/round6/characters/'
A=lambda n:np.array(Image.open(D+f'fldchr{n}.dat.png').convert('RGBA')).astype(float)
# sheet: boxes in Android's pixels (x0, y0, x1, y1): mode, shades. 'solid' = alpha over the limit is opaque; 'steps' = see-through in steps
J={'172_0':[((0,0,192,64),'steps',12,.93)],
   '179_0':[((0,0,60,58),'solid',7,.5),((60,0,96,58),'solid',5,.5),((0,58,96,140),'steps',2,2)],
   '193_0':[((0,0,52,128),'solid',8,.12),((52,0,142,128),'steps',5,2),((142,0,206,128),'steps',4,2),((206,0,336,128),'steps',4,2),((336,0,512,128),'solid',8,.4)],
   '194_0':[((0,0,64,132),'steps',8,2),((64,0,244,132),'steps',5,2),((244,0,334,160),'steps',4,2),((334,0,512,160),'steps',4,2),((0,132,64,256),'steps',3,2),((64,132,150,256),'solid',8,.4)],
   **{f'198_{i}':[((0,0,32,32),'solid',7,.45),((32,0,64,32),'solid',7,.45),((64,0,96,32),'solid',7,.45)] for i in(0,1,2)},
   '201_0':[((0,0,320,256),'steps',8,2)],
   '218_0':[((0,0,258,256),'solid',7,.33),((258,0,512,256),'solid',8,.45)],
   '225_0':[((0,0,64,32),'solid',6,.5),((0,32,32,64),'steps',2,2),((32,32,64,64),'solid',5,.5),((64,0,128,64),'solid',6,.5)],
   '234_0':[((0,0,52,128),'solid',8,.5),((52,0,128,128),'steps',3,2)]}
def halve(a):
    p=a.copy(); p[...,:3]*=p[...,3:]/255; H,W=a.shape[0]//2,a.shape[1]//2; q=p[:H*2,:W*2].reshape(H,2,W,2,4).mean((1,3)); q[...,:3]/=np.maximum(q[...,3:],1e-3)/255; return q
def shades(px,w,n):
    """n shades for these pixels: k-means in Lab, weighted by how visible a pixel is"""
    L=B.lab(px); order=np.argsort(L[:,0]); C=L[order[np.linspace(0,len(L)-1,n).astype(int)]]
    for _ in range(20):
        k=((L[:,None]-C[None])**2).sum(-1).argmin(1)
        for j in range(n):
            m=k==j
            if m.any(): C[j]=(L[m]*w[m,None]).sum(0)/w[m].sum()
    k=((L[:,None]-C[None])**2).sum(-1).argmin(1); o=px.copy()
    for j in range(n):
        m=k==j
        if m.any(): o[m]=(px[m]*w[m,None]).sum(0)/w[m].sum()
    return o
def make(n):
    h=halve(A(n)); o=np.zeros(h.shape,np.uint8)
    for (x0,y0,x1,y1),mode,k,lim in J[n]:
        b=h[y0//2:(y1+1)//2,x0//2:(x1+1)//2]; al=b[...,3]/255; m=al>(lim if mode=='solid' else .1)
        if not m.any(): continue
        c=np.clip(b[m][:,:3],0,255); g=c.mean(1,keepdims=True)
        if mode=='solid': c=np.clip((c-g)*1.12+(g-g.mean())*1.15+g.mean(),0,255)          # i-mode light: clear steps, strong colour
        r=np.zeros((*b.shape[:2],4),np.uint8); r[m,:3]=shades(c,al[m]+.05,k).round(); r[m,3]=255 if mode=='solid' else np.where(al[m]>=lim,255,np.where(al[m]>.62,176,np.where(al[m]>.34,112,56))); t=o[y0//2:(y1+1)//2,x0//2:(x1+1)//2]; t[m]=r[m]
    if n=='172_0':                                         # the bowl and its flame stay crisp: each block's own colour, not the mean
        import pixelate as P
        f=A(n).astype(np.uint8); c=f[...,:3].astype(int); core=(f[...,3]>236)&((c[...,0]-c[...,2]>150)&(c[...,1]<205)|(c[...,0]>245)&(c[...,2]<90)|(c.sum(-1)<330)); e=f.copy(); e[~core]=0; q=P.half(e,n=12,tie='dark'); k=q[...,3]>0; o[k]=q[k]
    return o
if __name__=='__main__':
    for n in J:
        k,p=n.split('_'); i=PngInfo(); i.add_text('ffd-standin',f'made from Android fldchr{n}.dat in the i-mode style (light in hard steps); no i-mode sheet in any dump'); o=make(n); Image.fromarray(o).save(OUT+f'{int(k):03d}_{int(p):02d}.png',pnginfo=i); print(n,o.shape[:2],'alpha',sorted(set(o[...,3].ravel().tolist())))
    # the battle's copies (efcimg2_153_0, 154_0): the same pictures at the same places, 153 without the grey crystal at the end
    import os
    E='build/scratch/ch2/round6/effects/'; os.makedirs(E,exist_ok=True)
    for e,n in((153,'193_0'),(154,'194_0')):
        o=make(n); i=PngInfo(); i.add_text('ffd-standin',f'made from Android efcimg2_{e}_0.dat (same pieces as fldchr{n}) in the i-mode style; no i-mode picture in any dump')
        if e==153: o[:,168:]=0
        Image.fromarray(o).save(E+f'efcimg2_{e}_0.png',pnginfo=i); print('effect',e,o.shape[:2])
