#!/usr/bin/env python3
"""make_pack.py <exported game folder> <out.pack>: everything the finished game holds, as a list with checksums; of the files themselves only
what is NOT Android's (main.obb, res/raw/ and the title logo decoded from main.obb are listed, never packed)."""
import hashlib, os, sys, zipfile
src, out = sys.argv[1:3]
DEC = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '')
want = [l.strip() for l in open(DEC + 'tools/win/pc_files.txt') if l.strip() and not l.startswith('#')]
files = ['ffd.exe', 'SDL2.dll'] + sorted(set(want) | {'assets/override/README.txt'})
rows, packed = [], []
for f in files:
    b = open(os.path.join(src, f), 'rb').read()
    kind = 'obb' if f == 'assets/main.obb' else 'res' if f.startswith('assets/res/') else 'logo' if f == 'assets/en/TitleLogo.png' else 'pack'
    rows.append('%s %d %s %s' % (hashlib.sha256(b).hexdigest(), len(b), kind, f))
    if kind == 'pack': packed.append((f, b))
kinds = [r.split()[2] for r in rows]
assert kinds.count('obb') == 1 and kinds.count('res') == 8 and kinds.count('logo') == 1, kinds[:5]
# no Android file among the packed ones, whatever its name
import glob
android = {hashlib.sha256(open(p, 'rb').read()).hexdigest() for p in glob.glob(DEC + 'orig/android/**/*', recursive=True) if os.path.isfile(p)}
for f, b in packed: assert hashlib.sha256(b).hexdigest() not in android, 'an Android file: ' + f
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    def add(n, b):
        i = zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)); i.compress_type = zipfile.ZIP_DEFLATED; z.writestr(i, b)
    add('files.txt', ('\n'.join(rows) + '\n').encode())
    for f, b in packed: add('game/' + f, b)
print('pack: %d files listed, %d packed, %.1f MB' % (len(rows), len(packed), os.path.getsize(out) / 1e6))
