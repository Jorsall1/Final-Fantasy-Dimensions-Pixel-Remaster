#!/usr/bin/env bash
# PHASE2.md STEP 1: installs every GO file of INSTALL_LIST.txt into assets/ (and nothing else), keeps the label lists (STAND-INS.txt, RECREATIONS.txt) right.
#   install_all.sh            copy assets/ to the backup first, then install (a second run says "already installed")
#   install_all.sh --undo     put back every replaced file, remove every added one
#   install_all.sh --add      (Milestone 212, T150) install only the GO files not yet in assets/ (new GO lines after the first install):
#                             each goes into the backup's manifest as "added" (--undo removes it), the label lists are rewritten
#   install_all.sh --check [FOLDER]   every GO file is in assets/ (and in FOLDER/assets, the Windows export) unchanged, no NO file is
# Where each kind goes: monsters, battle backgrounds -> assets/imode_battle; field sheets -> assets/imode_extract/sprites/characters/Postgame; map chips
# (with their mask, the .txt beside them) -> assets/imode_chips; effects -> assets/imode_effects. assets/ is not committed.
set -euo pipefail
cd "$(dirname "$0")/../.."
if [[ "${1:-}" != --check ]]; then
    for s in run_tests.sh run_suites.sh battle_sweep.py event_sweep.py build_windows.sh; do
        if pgrep -f "^[^ ]*(bash|python3?) ([^ ]*/)?$s" >/dev/null; then echo "$s is running: install when it is done"; exit 1; fi
    done
fi
exec python3 - "$@" <<'PY'
import hashlib, json, os, re, shutil, sys
from PIL import Image
LIST, BACK = 'tools/imode_art/INSTALL_LIST.txt', 'build/scratch/ch2/backup_install_all'
CH = 'assets/imode_extract/sprites/characters/'
sha = lambda p: hashlib.sha1(open(p, 'rb').read()).hexdigest()
text = open(LIST).read()
GO = re.findall(r'^GO ([0-9a-f]{40}) (\S+)$', text, re.M)
NO = re.findall(r'^NO (\S+)$', text, re.M)


def dest(p):
    b = os.path.basename(p)
    if re.fullmatch(r'\d{3}_\d\d\.png', b): return CH + 'Postgame/' + b
    if re.fullmatch(r'(mon|btlbg)\d+_\d+\.png', b): return 'assets/imode_battle/' + b
    if re.fullmatch(r'mc\d+_\d+\.png', b): return 'assets/imode_chips/' + b
    if re.fullmatch(r'efcimg2_\d+_\d+(__g\d_\d{3})?\.png', b): return 'assets/imode_effects/' + b
    m = re.fullmatch(r'[A-Za-z_]+_[A-Za-z]+_(\d{3}_\d\d)\.png', b)  # (T150: the all-jobs recolours, <Job>_<Name>_<sheet>_<set>.png)
    if m and '/alljobs/' in p: return CH + 'alljobs/' + m.group(1) + '.png'
    sys.exit('no place for ' + p)


def check(folder):
    roots = ['.'] + ([folder] if folder else [])
    bad = []
    for root in roots:
        for h, p in GO:
            q = os.path.join(root, dest(p))
            if not os.path.exists(q): bad.append(q + ' missing')
            elif sha(q) != h: bad.append(q + ' is another file')
            if p.endswith('.png') and '/imode_chips/' in p:
                m, t = p[:-3] + 'txt', q[:-3] + 'txt'
                if not os.path.exists(t) or sha(t) != sha(m): bad.append(t + ' is another mask')
        wrong = {sha(p) for p in NO if os.path.exists(p)} - {h for h, _ in GO}
        for d, _, names in os.walk(os.path.join(root, 'assets')):
            if 'imode' not in d: continue
            bad += [f'{d}/{n} was turned down' for n in names if n.endswith('.png') and sha(os.path.join(d, n)) in wrong]
    print('\n'.join(bad) if bad else f'{len(GO)} files in place and unchanged, none of the {len(NO)} turned down ones: ' + ', '.join(roots))
    return 1 if bad else 0


def undo():
    if not os.path.exists(BACK + '/manifest.json'): sys.exit('not installed (no backup)')
    m = json.load(open(BACK + '/manifest.json'))
    for p in m['added']:
        if os.path.exists(p): os.remove(p)
    for p in m['replaced']: shutil.copy2(BACK + '/' + p, p)
    if os.path.isdir('assets/imode_effects') and not os.listdir('assets/imode_effects'): os.rmdir('assets/imode_effects')
    shutil.rmtree(BACK)
    print(f"restored: {len(m['replaced'])} files put back, {len(m['added'])} removed")


HEAD = {
    'STAND-INS.txt': 'i-mode STYLE stand-ins made from Android art, not original i-mode art (tools/imode_art).\nReplace with the real sheet when a dump has it.\n\n',
    'RECREATIONS.txt': 'RECREATIONS: made from real i-mode drawings (recoloured, put together) or drawn in their style. Not original i-mode sheets.\n'
                       'Replace with the real sheet when a dump has it. (tools/imode_art)\n\n'}


def labels(folder, files):
    """The two lists of `folder`: one line per installed file, from the label inside the picture."""
    for name, key in (('STAND-INS.txt', 'ffd-standin'), ('RECREATIONS.txt', 'ffd-recreation')):
        path = folder + name
        old = open(path).read() if os.path.exists(path) else HEAD[name]
        rel = {os.path.relpath(f, folder) for f in files}
        lines = [l for l in old.rstrip('\n').split('\n') if l.split(':')[0] not in rel]
        lines += [f'{os.path.relpath(f, folder)}: {Image.open(f).info[key]}' for f in sorted(files) if key in Image.open(f).info]
        if len(lines) > 3 or os.path.exists(path): open(path, 'w').write('\n'.join(lines) + '\n')


def install():
    if os.path.exists(BACK): sys.exit(f'already installed (backup in {BACK}; --undo takes it back)')
    for h, p in GO:
        if not os.path.exists(p) or sha(p) != h: sys.exit(f'{p}: missing or changed (take it from the backup archive, PHASE2.md STEP 1)')
    jobs = [(p, dest(p)) for _, p in GO]
    jobs += [(p[:-3] + 'txt', q[:-3] + 'txt') for p, q in jobs if '/imode_chips/' in p]
    lists = [d + n for d in ('assets/imode_battle/', CH, 'assets/imode_effects/') for n in HEAD]
    touched = [q for _, q in jobs] + lists
    assert len(touched) == len(set(touched))
    tmp = BACK + '.tmp'
    shutil.rmtree(tmp, ignore_errors=True)
    shutil.copytree('assets', tmp + '/assets', symlinks=True)
    json.dump({'added': [q for q in touched if not os.path.exists(q)], 'replaced': [q for q in touched if os.path.exists(q)]}, open(tmp + '/manifest.json', 'w'), indent=0)
    os.rename(tmp, BACK)
    os.makedirs('assets/imode_effects', exist_ok=True)
    for p, q in jobs: shutil.copyfile(p, q)
    by = {}
    for _, q in jobs:
        if q.endswith('.png') and '/imode_chips/' not in q: by.setdefault(CH if q.startswith(CH) else os.path.dirname(q) + '/', []).append(q)
    for folder, files in by.items(): labels(folder, files)
    m = json.load(open(BACK + '/manifest.json'))
    print(f"installed {len(GO)} pictures ({len(m['added'])} files new, {len(m['replaced'])} replaced; backup of assets/ in {BACK})")


def add():
    if not os.path.exists(BACK + '/manifest.json'): sys.exit('not installed yet: run install_all.sh first')
    new = [(p, dest(p)) for h, p in GO if not os.path.exists(dest(p))]
    for h, p in GO:
        if not os.path.exists(p) or sha(p) != h: sys.exit(f'{p}: missing or changed')
    m = json.load(open(BACK + '/manifest.json'))
    for p, q in new:
        os.makedirs(os.path.dirname(q), exist_ok=True)
        shutil.copyfile(p, q)
        m['added'].append(q)
    json.dump(m, open(BACK + '/manifest.json', 'w'), indent=0)
    by = {}
    for _, q in new:
        if q.endswith('.png') and '/imode_chips/' not in q: by.setdefault(CH if q.startswith(CH) else os.path.dirname(q) + '/', []).append(q)
    for folder, files in by.items(): labels(folder, files)
    print(f'added {len(new)} pictures')


a = sys.argv[1:]
if a[:1] == ['--add']:
    add()
    sys.exit(check(None))
if a[:1] == ['--check']: sys.exit(check(a[1] if len(a) > 1 else None))
if a[:1] == ['--undo']: undo()
elif a: sys.exit('usage: install_all.sh [--undo | --add | --check [FOLDER]]')
else:
    install()
    sys.exit(check(None))
PY
