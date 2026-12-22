"""Enemies 80 (pixie, 2 colours) and 81 (chocobo) from i-mode's own sheets m080 / m081, which hold them in pieces (found 2026-12-15; before: stand-ins).
81: the second frame is the first with the legs of rows 52..71 over rows 30..49. 80: body, arms and the two wing pairs placed after Android's frames.
Output build/scratch/ch2/round7/imode_battle, label ffd-recreation (only i-mode pixels)."""
import glob,os,numpy as np
from PIL import Image
from PIL.PngImagePlugin import PngInfo
OUT='build/scratch/ch2/round7/imode_battle/'; os.makedirs(OUT,exist_ok=True)
M=lambda n:np.array(Image.open(glob.glob(f'assets/imode/*/sp/monsters/{n}.png')[0]).convert('RGBA'))
def save(n,o,t): i=PngInfo(); i.add_text('ffd-recreation',t+'; only i-mode pixels'); Image.fromarray(o).save(f'{OUT}{n}.png',pnginfo=i)
def put(o,a,x0,y0,x1,y1,x,y): p=a[y0:y1,x0:x1]; m=p[...,3]>0; o[y:y+y1-y0,x:x+x1-x0][m]=p[m]
def chocobo():
    a=M('m081'); o=np.zeros((52,80,4),np.uint8); o[:,:40]=a[:52]; o[:30,40:]=a[:30]; o[30:50,40:]=a[52:72]; save('mon81_0',o,'i-mode monster m081, its second legs put under the body')
def pixie(p):
    a=M('m080'+('_pal1' if p else '')); o=np.zeros((24,72,4),np.uint8)
    body=lambda x,y:put(o,a,10,0,24,16,x,y)
    arms=lambda x,y:(put(o,a,0,13,4,16,x+1,y+10),put(o,a,6,12,10,16,x+10,y+9))
    body(5,4); arms(5,4)
    X=24; put(o,a,0,0,5,9,X+2,3); put(o,a,5,0,10,9,X+17,3); put(o,a,0,9,3,13,X+6,15); put(o,a,3,9,6,13,X+15,15); body(X+5,3); arms(X+5,3)
    X=48; put(o,a,24,0,30,10,X+2,5); put(o,a,30,0,36,10,X+16,5); put(o,a,26,10,30,15,X+5,15); put(o,a,30,10,34,15,X+15,15); body(X+5,4); arms(X+5,4)
    save(f'mon80_{p}',o,'i-mode monster m080, its pieces placed after Android mon80')
if __name__=='__main__': chocobo(); pixie(0); pixie(1)
