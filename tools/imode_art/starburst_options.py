"""Effect 140, the dark star burst, from i-mode art only (user 2026-12-15): options to look at. Output round7/starburst_source/*.png. usage: PICTURE"""
import sys,glob,os,numpy as np
sys.path.insert(0,'tools/imode_art')
from effect_lib import S,trim,size,put,big
from PIL import Image,ImageDraw,ImageFont
import reuse as R
OUT='build/scratch/ch2/round7/starburst_source/'; os.makedirs(OUT,exist_ok=True); A=Image.open('build/scratch/ch2/and/efcimg2_140_0.dat.png').convert('RGBA')
P=[(8,10,12),(28,38,40),(84,104,104),(168,186,184),(255,255,255)]; CY,CX=66,65
def shade(a,lo=0,hi=4,inv=False):
    """the drawing's shades, dark to light, over P[lo..hi]"""
    a=a.copy(); m=a[...,3]>0; u,k=np.unique(a[m][:,:3],axis=0,return_inverse=True); q=np.argsort(np.argsort(R.lum(u.astype(float)),kind='stable')); t=q/max(1,len(u)-1); t=1-t if inv else t; c=np.array(P)[np.round(lo+t*(hi-lo)).astype(int)]; a[m,:3]=c[k.ravel()]; a[m,3]=255; return a
def centre(p): o=np.zeros((128,128,4),np.uint8); put(o,p,CX-p.shape[1]//2,CY-p.shape[0]//2); return o
W=Image.open(sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_200.png'))[0]).convert('RGBA'); w3=trim(np.array(W.crop((64,0,96,32)))); up=lambda a,z:np.repeat(np.repeat(a,z,0),z,1)
def spin(p,at,n,r0,bend=0,s=None):
    """a plume (its root at the bottom middle) set n times around the centre, root r0 from it"""
    p=size(p,*s) if s else p; h,w=p.shape[:2]; o=np.zeros((128,128,4),np.uint8); y,x=np.mgrid[:128,:128]; dy,dx=y-CY,x-CX
    for i in range(n):
        t=at+2*np.pi*i/n; d=np.hypot(dx,dy); f=np.arctan2(dx,-dy)-t-bend*d/60; f=(f+np.pi)%(2*np.pi)-np.pi; u=np.round(d*np.sin(f)+w/2-.5).astype(int); v=np.round(h-1-(d*np.cos(f)-r0)).astype(int); m=(u>=0)&(u<w)&(v>=0)&(v<h)&(np.cos(f)>0); q=np.zeros_like(o); q[m]=p[v[m],u[m]]; k=q[...,3]>0; o[k]=q[k]
    return o
def over(*L):
    o=np.zeros((128,128,4),np.uint8)
    for q in L: k=q[...,3]>0; o[k]=q[k]
    return o
pl=S('g1_001',0,0,17,47); full=np.concatenate([pl,pl[:,-2::-1]],1); small=S('g1_001',32,14,49,47); sm=np.concatenate([small,small[:,-2::-1]],1); core=S('g2_020',0,0,13,13)
dark=lambda n,s,b:spin(shade(full,0,0),.1,n,10,b,s)
V={'A: field whirl x4':centre(shade(up(w3,4))),'B: field whirl smoothed':centre(shade(size(w3,112,112)))}
V['C: light plumes in a circle']=over(dark(12,(22,48),.9),spin(shade(full,1,1),0,12,6,.9,(18,40)),spin(shade(full,2,4),.2,9,2,.9,(13,36)),centre(shade(size(core,17,17),4,4)))
V['C2: C with longer rays']=over(dark(13,(24,50),1.1),spin(shade(full,0,1),0,13,6,1.1,(19,44)),spin(shade(full,1,3),.1,11,3,1.1,(15,42)),spin(shade(full,2,4),.1,11,1,1.1,(9,34)),centre(shade(size(core,11,11),4,4)))
q=np.array(Image.open('build/scratch/ch2/and/efcimg2_101_0.dat.png').convert('RGBA')); fl=np.concatenate([np.concatenate([np.rot90(q,-3),q],1),np.concatenate([np.rot90(q,-2),np.rot90(q,-1)],1)]); y,x=np.mgrid[:240,:240]; d=np.hypot(y-119.5,x-119.5); c=shade(fl,0,3,True); s=R.lum(c[...,:3].astype(float)); lv=np.searchsorted([R.lum(np.array(v,float)) for v in P],s-1); lv=np.clip(lv+np.where(d<14,3,np.where(d<24,1,np.where(d<38,0,-1))),0,4); c[...,:3]=np.array(P,np.uint8)[lv]; c[d>44]=0
V['D: whirl of effect 101']=over(dark(14,(20,48),.9),centre(c[60:180,60:180]),centre(shade(size(core,13,13),4,4)))
g=trim(S('g2_079',0,0,32,32)); V['E: plumes over the whirl']=over(dark(14,(20,48),.9),centre(shade(size(w3,84,84),0,2)),spin(shade(sm,2,4),0,8,2,.9,(13,34)),centre(shade(size(core,17,17),4,4)))
f=ImageFont.load_default(20); I=Image.new('RGB',(1330,800),(84,108,84)); d_=ImageDraw.Draw(I); L=[('Android',A),('queued now (drawn)',Image.open('build/scratch/ch2/round7/effects_new/efcimg2_140_0.png').convert('RGBA'))]+[(n,Image.fromarray(v)) for n,v in V.items()]
for j,(n,i) in enumerate(L): i=i.resize((320,320),0 if j else 1); X,Y=6+j%4*332,6+j//4*395; d_.text((X+4,Y),n,font=f,fill=(255,230,90) if j>1 else 'white'); I.paste(i,(X,Y+30),i)
I.save(sys.argv[1]); [Image.fromarray(v).save(f'{OUT}{n.split(":")[0]}.png') for n,v in V.items()]
