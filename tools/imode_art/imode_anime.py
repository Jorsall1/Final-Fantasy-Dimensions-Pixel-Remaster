"""Readers of the two games' battle animes and effects (the original files in orig/, nothing else):
i-mode: the scratchpad's packs z07 (animes) and z08 (effects), as class `a` (anime draw) and class `g` (effect step) of the jar read them;
Android: btlanm_sp.dat / btlefc_sp.dat, as MtxAnmData / MtxEfcData (src/game/mtx_anm.cpp, mtx_efc.cpp) read them.
Flip codes of the i-mode data: bit 0 mirrors left-right, bit 1 top-bottom, then bit 2 turns 90 degrees counter-clockwise."""
import functools, glob, os, struct, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path[:0] = [os.path.join(ROOT, "tools"), os.path.join(ROOT, "tools", "parity")]
import extract_imode as X  # noqa: E402
import obb  # noqa: E402

BUILDS = ["Gladiator", "Chapter_5", "Chapter_4", "Chapter_3", "Chapter_1"]  # the newest data first
u16 = lambda b, o: b[o] << 8 | b[o + 1]
s16 = lambda b, o: struct.unpack_from(">h", b, o)[0]
s8 = lambda v: v - 256 if v > 127 else v


@functools.lru_cache(None)
def _scratchpad(build):
    raw = open(glob.glob(os.path.join(ROOT, "orig/imode/%s*/sp/*.sp" % build))[0], "rb").read()[64:]
    return [X.pack_entries(d) or d for _, d in X.sp_zip_blobs(raw)]


def imode_entry(pack, kind, index):
    """The bytes of z0<pack> entry kind / index, from the newest build that has it."""
    for b in BUILDS:
        p = _scratchpad(b)[pack]
        e = X.pack_entries(p[kind]) if kind < len(p) and p[kind] else None
        if e and index < len(e) and e[index]:
            return e[index]
    return None


def imode_anime(kind, index):
    """-> cells [(x, y, w, h)], animes [[[(cell, x, y, flip, alpha)]]] (one list of parts per frame); a plain coloured rectangle has the
    cell (w, h, r, g, b)"""
    b = imode_entry(7, kind, index)
    return anime_of(b) if b else None


def anime_of(b):
    """the same, of one anime entry's bytes (the field's animes have the same format)"""
    o, p, q = u16(b, 0), u16(b, 2), u16(b, 4)
    k = 5 if b[o] > 1 else 4
    cells = [tuple(b[p + 1 + i * k:p + 5 + i * k]) for i in range(b[p])]
    out = []
    for i in range(b[q]):
        a = q + u16(b, q + 1 + 2 * i)
        frames = []
        for f in range(b[a]):
            at = a + u16(b, a + 3 + 2 * f)
            n, at, parts = b[at + 1], at + 2, []
            for _ in range(n):
                fl, c = b[at], b[at + 1]
                if fl & 3 == 1:  # (class a, method a(Graphics), L443: nine bytes after the flags; no flip, no alpha)
                    parts.append((tuple(b[at + 5:at + 10]), s16(b, at + 1), s16(b, at + 3), 0, 255))
                    at += 10
                    continue
                if fl & 3:
                    raise ValueError("an unknown part")
                at += 2
                xy = []
                for wide, byte in ((8, 128), (4, 64)):
                    if fl & wide: xy.append(s8(b[at]) * 8); at += 1
                    elif fl & byte: xy.append(s8(b[at])); at += 1
                    else: xy.append(s16(b, at)); at += 2
                flip = alpha = None
                if fl & 32: flip = b[at]; at += 1
                if fl & 16: alpha = b[at]; at += 1
                parts.append((c, xy[0], xy[1], flip or 0, 255 if alpha is None else alpha))
            frames.append(parts)
        out.append(frames)
    return cells, out


def imode_anime_images(kind, index):
    """The pictures (type, number) of z07 entry kind / index; None: the caller's."""
    b = imode_entry(7, kind, index)
    o = u16(b, 0)
    return [None if v == 0xffff else (v >> 13, v & 0x1fff) for v in (u16(b, o + 2 + 2 * i) for i in range(b[o + 1]))]


def imode_effect(kind, index):
    """-> (frames, [layer]); a layer: kind, pack, entry, views [(frame, anime id or None: hidden)], places [(frame, anchor, x, y)]"""
    b = imode_entry(8, kind, index)
    if not b:
        return None
    V, P = u16(b, 2), u16(b, 4)
    o, layers = 11, []
    for _ in range(b[10]):
        f, ident = b[o], u16(b, o + 1)
        o += 3 + 2 * bool(f & 128) + 2 * bool(f & 64)
        keys = []
        for _ in range(2):
            keys.append([(b[o + 1 + 2 * j], b[o + 2 + 2 * j]) for j in range(b[o])])
            o += 1 + 2 * b[o]
        views = []
        for t, v in keys[0]:
            at = V + 2 + u16(b, V + 2 + 2 * v)
            views.append((t, None if b[at] & 3 == 1 or f & 3 != 1 else b[at + 2]))
        places = []
        for t, v in keys[1]:
            at = P + 2 + u16(b, P + 2 + 2 * v)
            places.append((t, b[at], s16(b, at + 1), s16(b, at + 3)))
        layers.append(dict(kind=f & 3, pack=ident >> 13, entry=ident & 0x1fff, views=views, places=places))
    return u16(b, 0), layers


def at_time(keys, t):
    r = None
    for k in keys:
        if k[0] <= t:
            r = k
    return r


@functools.lru_cache(None)
def android_obb():
    return obb.Obb(os.path.join(ROOT, "orig/android/assets/main.obb"))


@functools.lru_cache(None)
def android_pack(name):
    b = android_obb().read(name)
    u = lambda o: struct.unpack_from("<I", b, o)[0]
    out, n = [], u(0)
    for t in range(n):
        s, e0 = u(4 + 4 * t), u(8 + 4 * t) if t + 1 < n else len(b)
        off = [u(s + 4 + 4 * i) for i in range(u(s))] + [e0 - s]
        out.append([bytes(b[s + off[i]:s + off[i + 1]]) for i in range(len(off) - 1)])
    return out


def android_anime(kind, index):
    """-> images [(type, id)], cells [(image, x, y, w, h)], animes [[(ticks, [(cell, x, y, flip, rotation)])]]"""
    b = android_pack("btlanm_sp.dat")[kind][index]
    if not b:
        return None
    u = struct.unpack_from
    o = u("<6i", b)
    na, nc, ni = u("<ihh", b, o[0])
    images = [u("<2h", b, o[0] + 8 + 4 * i) for i in range(ni)]
    cells = [u("<5h", b, o[1] + 10 * i) for i in range(nc)]
    animes = []
    for i in range(na):
        nf, first = u("<2i", b, o[2] + 16 * i)
        frames = []
        for f in range(nf):
            d, n, fp = u("<hhi", b, o[4] + 8 * (first + f))
            parts = [u("<6hIf", b, o[5] + 20 * (fp + q)) for q in range(n)]
            frames.append((d, [(p[0], p[1], p[2], p[5], p[7]) for p in parts]))
        animes.append(frames)
    return images, cells, animes


class AndroidEffect:
    """btlefc_sp.dat kind / index: its layers (skip, kind, pack, entry, tracks, first track, child, -) and their keys at a tick
    (without the blend between two keys)."""

    def __init__(self, kind, index):
        self.b = android_pack("btlefc_sp.dat")[kind][index]
        self.o = struct.unpack_from("<24i", self.b)
        self.ticks, n = struct.unpack_from("<2i", self.b, self.o[0])
        self.layers = [struct.unpack_from("<8h", self.b, self.o[1] + 16 * i) for i in range(n)]

    def _track(self, rec, t):
        u = struct.unpack_from
        for k in range(rec[3]):
            a, b, c = u("<3h", self.b, self.o[4] + 6 * (rec[4] + k))
            if t < a: break
            if b > a and not (c >= 1 and t > c): t = (t - a) % (b - a) + a
        val = None
        for k in range(rec[1]):
            f, _, v = u("<3h", self.b, self.o[3] + 6 * (rec[2] + k))
            if f <= t: val = v
        return val

    def at(self, layer, t):
        """-> None (hidden) or (anime id, x, y, rotation)"""
        u, L, out = struct.unpack_from, self.layers[layer], [None, 0.0, 0.0, 0.0]
        for tr in (0, 2, 6):
            if tr >= L[4]: continue
            v = self._track(u("<5h", self.b, self.o[2] + 10 * (L[5] + tr)), t)
            if v is None: continue
            if tr == 0:
                w = u("<i6h", self.b, self.o[8] + 16 * v)
                if w[0] == 1: out[0] = w[2]
            elif tr == 2: out[1:3] = u("<2f", self.b, self.o[14] + 12 * v)
            else: out[3] = u("<f", self.b, self.o[16] + 4 * v)[0]
        return None if out[0] is None else tuple(out)
