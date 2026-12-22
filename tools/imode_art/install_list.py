"""Writes INSTALL_LIST.txt: every picture that goes into the game in Phase 2 step 1 (GO, with its sha1) and every one that must not (NO).
install_list.py --check: the GO files are all there and unchanged (exit 1 if not)."""
import sys,glob,os,hashlib,re
R='build/scratch/ch2/'; L='tools/imode_art/INSTALL_LIST.txt'
GO=[('characters (12)',['redraw/[0-9][0-9][0-9]_[0-9][0-9].png']),('enemies: Odin, Vata, pixie, chocobo, Arachne',['round4/imode_battle/mon131_0.png','round5/imode_battle/mon98_0.png','round7/imode_battle/*.png']),
 ('field objects: hand, fan, moogle doll',['round4/characters/*/*.png']),('statues: Dusk, Sarah',['round7/statues/*.png']),('field objects, glowing and recoloured',['round6/characters/*.png']),
 ('effects, recoloured i-mode (27)',['round7/effects_recoloured/*.png']),('effects, new (15)',['round7/effects_new/*.png']),('effects, crystals (2)',['round6/effects/*.png']),
 ('battle backgrounds',['round7/backgrounds/btlbg17_?.png','round7/backgrounds/btlbg1_?.png','staged/backgrounds/btlbg*.png']),('map tile sheets (173 recoloured tiles)',['round4/imode_chips/*.png']),
 ('all-jobs cheat: the 40 recoloured job sprites (T150, tools/imode_art/alljobs/make_all.sh)',['alljobs/*/*.png'])]
NO=[('turned down or replaced',['round4/not_used/**/*.png','round7/not_used/**/*.png','round6/ours_kept_for_later/*.png','round7/*_source/*.png','staged/backgrounds/old_*.png']),('previews',['redraw/*/*.png','round4/t?.png'])]
F=lambda G:sorted({p for g in G for p in glob.glob(R+g,recursive=True)}); H=lambda p:hashlib.sha1(open(p,'rb').read()).hexdigest()
if '--check' in sys.argv:
    bad=[(p,'missing' if not os.path.exists(p) else 'changed') for h,p in re.findall(r'^GO ([0-9a-f]{40}) (.+)$',open(L).read(),re.M) if not os.path.exists(p) or H(p)!=h]; print('bad:',bad) if bad else print('all there and unchanged'); sys.exit(bool(bad))
o=['# Phase 2 step 1: GO = goes into the game, NO = never. Written by install_list.py; check with install_list.py --check.','# Already in the game and staying: the 103 generated enemy sheets (assets/imode_battle/STAND-INS.txt) and the other stand-ins.']; n=0; seen=set()
for t,G in GO: f=F(G); assert f,t; n+=len(f); seen|=set(f); o+=['',f'## {t}: {len(f)}']+[f'GO {H(p)} {p}' for p in f]; print(len(f),t)
for t,G in NO: f=F(G); assert not seen&set(f); o+=['',f'## NOT: {t}: {len(f)}']+[f'NO {p}' for p in f]; print('NO',len(f),t)
open(L,'w').write('\n'.join(o)+'\n'); print('GO',n)
allp={p for d in('redraw','round4','round5','round6','round7') for p in glob.glob(R+d+'/**/*.png',recursive=True)}|set(glob.glob(R+'staged/backgrounds/*.png')); print('in neither list:',sorted(allp-seen-{p for _,G in NO for p in F(G)}))
