import sys; sys.path.insert(0,'tools/imode_art/chip_search'); from comp import *; import comp
W2=W+'live2/'; O=comp.sheet
def sh(k,s):
    if k!='now': return O('android' if k=='android' else 'live',s)
    if ('now',s) not in comp._c: f=W2+s+'.dat.png'; comp._c['now',s]=Image.open(f).convert('RGBA') if os.path.exists(f) else O('android',s)
    return comp._c['now',s]
comp.sheet=sh; M={(m['ch'],m['id']):m for m in load_maps()}; R=[]
for a in sys.argv[2:]:
    c,i,x,y=map(int,a.split(':')); im=Image.new('RGB',(3*648,464))
    for j,k in enumerate(('android','live','now')): im.paste(comp.comp(M[c,i],k,x-10,y-7,20,14),(j*648,16))
    ImageDraw.Draw(im).text((2,2),a+'   Android | before | now',fill=(255,255,0)); R.append(im)
S=Image.new('RGB',(1944,464*len(R)))
for j,r in enumerate(R): S.paste(r,(0,j*464))
S.save(sys.argv[1])
