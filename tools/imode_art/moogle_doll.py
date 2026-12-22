"""The moogle doll (fldchr 224, scenario 11's doll room): our stand-in with the nose and the pom-pom in Android's colour (user 2026-12-15). Output: round4/characters/Postgame,
installed with the rest of round 4 (round4_install.sh, Phase 2)."""
import glob,numpy as np
from PIL import Image
from PIL.PngImagePlugin import PngInfo
i=Image.open(glob.glob('assets/imode_extract/sprites/characters/*/224_00.png')[0]); a=np.array(i.convert('RGBA')); P=(0xf8,0x38,0x70); K=(16,16,16,255)   # Android's pink-red
a[7,7,:3]=P                                   # the nose: one pixel, as Android's two at double size
a[1,6]=(*P,255); a[1,5]=K; a[1,7]=K; a[0,6]=K; a[0,7]=0   # the pom-pom: a small ball beside its stem
t=PngInfo(); t.add_text('ffd-standin',i.info.get('ffd-standin','')+'; nose and pom-pom added'); Image.fromarray(a).save('build/scratch/ch2/round4/characters/Postgame/224_00.png',pnginfo=t)
