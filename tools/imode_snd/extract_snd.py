#!/usr/bin/env python3
"""extract_snd.py -- T145 (Milestone 205): copies i-mode's snd.dat out of each build's scratchpad (.sp), byte for byte, into
assets/imode/<build>/snd.dat (the game reads its group 2 entry 8 -- the encounter's transition sound, an MFi file -- at start:
audio/mfi.h). Nothing is changed: the file is the scratchpad's ZIP entry as stored.

The scratchpad's first ZIP is its directory: u16 count, then the entries (13 bytes each), then the names back to back,
sorted ("bem.dat", ..., "snd.dat", "ver.txt", ...); entry i is the (i + 1)-th ZIP. snd.dat is checked by its own layout (4 group
offsets, the last = its size; group 2 entry 8 starts "melo").

  extract_snd.py            write every build's snd.dat (the same MFi bytes in all of them: printed)
  extract_snd.py --check    every build's snd.dat in assets/ is the .sp's (exit 1 if not)
"""
import hashlib, os, re, struct, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import extract_imode as E  # noqa: E402


def snd_dat(sp_path):
    sp = open(sp_path, 'rb').read()[E.SP_HEADER:]
    blobs = [b for _, b in E.sp_zip_blobs(sp)]
    names = re.findall(rb'[a-z0-9_]+\.(?:dat|bin|txt)', blobs[0])
    n, = struct.unpack_from('>H', blobs[0], 0)
    if len(names) != n or b'snd.dat' not in names:
        sys.exit('%s: the directory has %d names for %d entries' % (sp_path, len(names), n))
    d = blobs[names.index(b'snd.dat') + 1]
    g = struct.unpack_from('>4I', d, 0)
    go = g[2]
    cnt, = struct.unpack_from('>H', d, go)
    offs = struct.unpack_from('>%dI' % cnt, d, go + 2)
    if g[3] != len(d) or d[go + offs[8]:go + offs[8] + 4] != b'melo':
        sys.exit('%s: snd.dat has not the expected layout' % sp_path)
    return d, d[go + offs[8]:go + offs[9]]


def builds():
    src = os.path.join(ROOT, 'orig', 'imode')
    for b in sorted(os.listdir(src)):
        spdir = os.path.join(src, b, 'sp')
        if not os.path.isdir(spdir):
            continue
        for name in sorted(os.listdir(spdir)):
            if name.lower().endswith('.sp'):
                yield E.slugify(b), os.path.join(spdir, name)


def main():
    check = '--check' in sys.argv[1:]
    bad, mlds = 0, set()
    for slug, sp in builds():
        try:
            d, mld = snd_dat(sp)
        except IndexError:
            continue  # (the online scratchpad is blank)
        mlds.add(hashlib.md5(mld).hexdigest())
        out = os.path.join(ROOT, 'assets', 'imode', slug, 'snd.dat')
        if check:
            ok = os.path.exists(out) and open(out, 'rb').read() == d
            bad += not ok
            print('%s %s' % ('ok  ' if ok else 'FAIL', os.path.relpath(out, ROOT)))
        else:
            os.makedirs(os.path.dirname(out), exist_ok=True)
            open(out, 'wb').write(d)
            print('wrote %s (%d bytes; 2:8 = %d bytes md5 %s)' % (os.path.relpath(out, ROOT), len(d), len(mld),
                                                                   hashlib.md5(mld).hexdigest()))
    print('the encounter sound 2:8: %d distinct file(s) over the builds' % len(mlds))
    return 1 if bad or not mlds else 0


if __name__ == '__main__':
    sys.exit(main())
