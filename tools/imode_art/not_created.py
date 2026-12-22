"""What has no i-mode version yet, neither a real one nor one of ours: writes NOT_CREATED.md beside this file and a picture (argument 1).
Counted 2026-12-15 over every Android sheet (build/scratch/ch2/and, build/mon). Remove an entry here when its version is made, then run it again."""
import sys,glob,os,numpy as np
from PIL import Image,ImageDraw,ImageFont
D='build/scratch/ch2/and/'
FIELD=[('fldchr174_0','Slot machine','Android\'s is kept: user\'s choice')]
# number: (name, group). Groups: S solid things, G glow and light, M smoke, water, full-screen textures. * = partly in i-mode
EF={96:('Tiny figure','S'),98:('Blue crest / wing','S'),100:('White discs, ice','G'),101:('Grey swirl texture','M'),105:('Smoke puffs','M'),106:('Orange sparks','G'),107:('Glass bubble','S'),108:('Green drops, ripples','M'),109:('Blue flames','G'),110:('Blue burst','G'),111:('White sparkles','G'),112:('Fire lance *','G'),114:('Star, heart, notes','S'),115:('Skull pile','S'),116:('Staves, sword *','S'),119:('White beam','G'),120:('Purple fan','S'),121:('Blue lightning','G'),122:('Yellow burst','G'),123:('White lightning','G'),124:('Grey sphere','S'),125:('Blue moons','G'),126:('White rings','G'),127:('Wave','M'),130:('Falling streaks','G'),131:('Fire dragon','G'),132:('Lava ball','S'),133:('Blue beam','G'),134:('Gold beam','G'),135:('Red cuts','G'),136:('Claw marks','G'),138:('Light streaks','G'),139:('Red sparks','G'),140:('Dark star burst','G'),141:('White fan of light','G'),142:('White darts *','G'),143:('Fire pillar','G'),144:('Ground cracks','S'),145:('Rocks','S'),146:('Glowing cracks','G'),148:('Rings, dark orb','G'),149:('Crescent','G'),150:('Cloud texture','M'),151:('Water texture','M')}
G={'S':'Solid things (best to do first)','G':'Glow, fire, lightning, light','M':'Smoke, water, full-screen textures (hardest)'}
NOTE={112:'part exists in i-mode',116:'part exists in i-mode',142:'part exists in i-mode',120:'a real i-mode purple fan exists (our field sheet 185 is built from it): try that'}
BG=[('btlbg19',3,'Whirlpool (dark, light, blue)','Android\'s is kept: user\'s choice')]
vis=lambda p:np.array(Image.open(p).convert('RGBA'))[...,3].any()
files={k:[p for p in sorted(glob.glob(f'{D}efcimg2_{k}_*.png')) if vis(p)] for k in EF}; nf=sum(map(len,files.values())); nb=sum(b[1] for b in BG)
assert all(files.values())
def md():
    sys.path.insert(0,'tools/imode_art'); import reuse as R0; left=[k for k in EF if k not in R0.BEST+R0.PARTS]
    o=['# i-mode sprites not created yet','',f'Counted 2026-12-15. No real i-mode picture was found for these, and we have not finished one. Written by tools/imode_art/not_created.py.','',f'| Kind | Not created |','|---|---|',f'| Characters | 0 |',f'| Enemies | 0 |',f'| Field objects | {len(FIELD)} (on purpose) |',f'| Spell and hit effects | 0 (27 recoloured i-mode sheets, 15 new ones; 96 and 101 are already pixel art) |',f'| Battle backgrounds | {len(BG)} ({nb} pictures) |','','The names describe the picture. Which spell uses which effect has not been checked.','','## Field objects','','| File | What | Why not |','|---|---|---|']
    o+=[f'| {a} | {b} | {c} |' for a,b,c in FIELD]+['','## Spell and hit effects (efcimg2_N)']
    left=[96,101]; NOTE.update({96:'already pixel art, stays',101:'already pixel art, stays'})
    for g,t in G.items():
        L=[k for k in left if EF[k][1]==g]; o+=['',f'### {t}: {len(L)}','','| No. | What | Android size | Files | Note |','|---|---|---|---|---|']
        for k in L: s=Image.open(files[k][0]).size; o.append(f'| {k} | {EF[k][0].rstrip(" *")} | {s[0]} x {s[1]} | {len(files[k])} | {NOTE.get(k,"")} |')
    o+=['','## Battle backgrounds','','| File | Colours | What | Now |','|---|---|---|---|']+[f'| {a} | {n} | {t} | {w} |' for a,n,t,w in BG]
    sys.path.insert(0,'tools/imode_art'); import reuse as R; T={m[0]:m for m in R.M}; rest=[k for k in EF if k not in R.BEST+R.PARTS]
    o+=['','## Recoloured i-mode sheets chosen for effects (user 2026-12-15; effects_recoloured.py): no new drawings, wired in Phase 2','',f'The same kind of drawing: {len(R.BEST)}','']+[f'- {k} {EF[k][0].rstrip(" *")}: {", ".join(n[:-3] for n in T[k][1])}' for k in R.BEST]+['',f'Related drawings: {len(R.PARTS)}','']+[f'- {k} {EF[k][0].rstrip(" *")}: {", ".join(n[:-3] for n in T[k][1])}' for k in R.PARTS]+['',f'Nothing close, made in effects_new.py, approved (96 and 101 are already pixel art in i-mode\'s format and stay): {len(rest)}','','- '+', '.join(f'{k} {EF[k][0]}' for k in rest),'','Backgrounds: 17 from i-mode 18_1 and 1 from i-mode 0_0: build/scratch/ch2/round7/backgrounds. 17 (5 colours) APPROVED by the user 2026-12-15, so it is not listed above; the 3 snowfields (1), made from i-mode map tiles: APPROVED too. 19 (whirlpool): nothing close.']
    o+=['','## Not missing, only not connected yet (Phase 2)','','- Battle background 18: the real i-mode picture is in assets (btlbg18_0, 18_1) and matches Android\'s 18 (same sky, same thorny edge).','  The game shows the grassland 0_0 instead: ImodeBattleBgStem in src/game/asset_override.cpp, `case 18`.','- Effects 153 and 154 (crystal sets): made, build/scratch/ch2/round6/effects (glow.py), half of Android\'s size.','- 108 of the 154 effects have i-mode art: 96 under the same number, 12 under another one (README.md, fourth round).','- Our finished sheets: redraw, round4, round5, round6 and staged/backgrounds in build/scratch/ch2 (PHASE2.md section 4).','','## Android on purpose','','Boot logos, title, chapter cards, story pictures (efcimg3), game over, ending, credits, the world map picture.','']
    open('tools/imode_art/NOT_CREATED.md','w').write('\n'.join(o))
def pic(out):
    W=1560; T,H,f=(ImageFont.load_default(s) for s in(32,24,16)); I=Image.new('RGB',(W,5000),(58,74,58)); d=ImageDraw.Draw(I); d.text((14,10),'STILL ANDROID',font=T,fill='white'); y=58
    sys.path.insert(0,'tools/imode_art'); import reuse as U; rest=[k for k in EF if k not in U.BEST+U.PARTS]; e=lambda L:[(f'{k} {EF[k][0].rstrip(" *")}',files[k][0]) for k in L]
    tiles=[]
    for n in(59,60): q=Image.open(D+'mc0_0.dat.png').convert('RGBA').crop((n%16*32,n//16*32,n%16*32+32,n//16*32+32)); t=f'build/scratch/ch2/tile_{n}.png'; q.save(t); tiles.append((f'Map tile {n}',t))
    S=[('Effects that stay: already pixel art in the i-mode format (2)',8,150,e([96,101])),('Battle background 19, whirlpool (kept Android on purpose)',4,255,[(f'btlbg19_{i}',f'{D}btlbg19_{i}.dat.png') for i in range(3)]),('Slot machine (kept Android on purpose) and the last 2 map tiles',6,170,[(b,D+a+'.dat.png') for a,b,_ in FIELD]+tiles)]
    for h,c,ch,L in S:
        d.text((14,y),h,font=H,fill=(255,230,90)); y+=36; w=W//c
        for j,(t,p) in enumerate(L):
            x=j%c*w; Y=y+j//c*ch; d.rectangle((x+4,Y,x+w-4,Y+ch-7),fill=(86,106,86)); d.text((x+9,Y+2),t,font=f,fill='white'); i=Image.open(p).convert('RGBA'); i=i.crop(i.getbbox()); z=min((w-18)/i.width,(ch-36)/i.height,4); z=int(z) if z>=1 else z; i=i.resize((max(1,int(i.width*z)),max(1,int(i.height*z))),0); I.paste(i,(int(x+(w-i.width)/2),int(Y+24+(ch-36-i.height)/2)),i)
        y+=-(-len(L)//c)*ch+12
    I.crop((0,0,W,y)).save(out)
md(); print(len(EF),nf,nb); pic(sys.argv[1])
