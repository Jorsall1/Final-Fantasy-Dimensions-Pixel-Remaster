"""Enemy 7_0 (Arachne, our stand-in): only her raised left hand, purple -> shadowed skin as Android's (user 2026-12-15). Output round7/imode_battle. usage: PICTURE"""
import sys,numpy as np
from PIL import Image,ImageDraw,ImageFont
from PIL.PngImagePlugin import PngInfo
S='assets/imode_battle/mon7_0.png'; A='build/mon/mon7_0.dat.png'; src=Image.open(S); o=np.array(src.convert('RGBA')); b=o.copy(); a=np.array(Image.open(A).convert('RGBA')).astype(int)
C=np.array([(0x63,0x4f,0x4e),(0x7c,0x5c,0x5c),(0x95,0x6a,0x6a)]); n=0
for y in range(12,23):
    for x in range(48,56):
        h='%02x%02x%02x'%tuple(o[y,x,:3])
        if o[y,x,3] and h in('60264e','c88999','956a6a'):
            q=a[2*y:2*y+2,2*x:2*x+2].reshape(-1,4); q=q[(q[:,3]>0)&(q[:,:3].sum(1)>150)]; m=np.median(q[:,:3],0) if len(q) else C[0]; b[y,x,:3]=C[np.abs(C-m).sum(1).argmin()]; n+=(b[y,x]!=o[y,x]).any()
i=PngInfo(); i.add_text('ffd-standin',src.info['ffd-standin']+'; the left hand recoloured by hand'); Image.fromarray(b).save('build/scratch/ch2/round7/imode_battle/mon7_0.png',pnginfo=i); d=(b!=o).any(-1); ys,xs=np.nonzero(d); print('pixels changed',n,'inside',xs.min(),ys.min(),xs.max(),ys.max(),'shape same',(b[...,3]==o[...,3]).all())
f=ImageFont.load_default(24); I=Image.new('RGB',(1500,900),(84,108,84)); D=ImageDraw.Draw(I)
for j,(t,p,z) in enumerate((('Android',Image.open(A).convert('RGBA'),3.4),('before',Image.fromarray(o),6.8),('NEW',Image.fromarray(b),6.8))):
    q=p.resize((int(p.width*z),int(p.height*z)),0); D.text((10+j*500,8),t,font=f,fill=(255,230,90) if t=='NEW' else 'white'); I.paste(q,(10+j*500,44),q); c=p.crop((84,0,116,50)) if j==0 else p.crop((42,0,58,25)); c=c.resize((280,437),0); I.paste(c,(100+j*500,445),c)
I.save(sys.argv[1])
