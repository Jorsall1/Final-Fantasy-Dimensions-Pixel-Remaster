from PIL import Image, ImageDraw, ImageChops, ImageFilter
im=Image.open('src/logo.jpg').convert('RGB'); print(im.size)
w=ImageChops.difference(im,Image.new('RGB',im.size,'white')).convert('L').point(lambda v:255 if v>24 else 0)
d=ImageDraw.Draw(w); d.rectangle((534,415,600,440),fill=0) if im.width<=620 else None   # (without the small TM)
b=w.getbbox(); print(b); logo=im.crop(b)
sizes=[256,128,64,48,40,32,24,20,16]; out=[]
for s in sizes:
    k=8; S=s*k; t=Image.new('RGBA',(S,S),(0,0,0,0)); m=Image.new('L',(S,S),0); ImageDraw.Draw(m).rounded_rectangle((0,0,S-1,S-1),radius=S*0.16,fill=255)
    tile=Image.new('RGB',(S,S),'white'); pad=0.05 if s>=64 else 0.02; W=int(S*(1-2*pad)); H=round(W*logo.height/logo.width)
    tile.paste(logo.resize((W,H),Image.LANCZOS),((S-W)//2,(S-H)//2)); t.paste(tile,(0,0),m); i=t.resize((s,s),Image.LANCZOS)
    if s<=48:
        a=i.getchannel('A'); i=i.convert('RGB').filter(ImageFilter.UnsharpMask(0.6,90,0)).convert('RGBA'); i.putalpha(a)
    out.append(i)
out[0].save('src/builder.ico',sizes=[(s,s) for s in sizes],append_images=out[1:],bitmap_format='png' if 0 else 'bmp')
p=Image.new('RGB',(1000,330),(32,32,40)); ImageDraw.Draw(p).rectangle((500,0,1000,330),fill=(240,240,240)); x=10
p.paste(out[0],(10,10),out[0]); p.paste(out[3],(280,10),out[3]); p.paste(out[5],(340,10),out[5]); p.paste(out[8],(390,10),out[8])
for j,(q,z) in enumerate(((3,3),(5,3),(8,3))): u=out[q].resize((out[q].width*z,)*2,Image.NEAREST); p.paste(u,(510+j*155,20),u)
p.save('/tmp/claude-1000/s/196507900121/scratchpad/icon.png')
