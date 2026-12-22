#!/usr/bin/env python3
"""extract_imode.py -- pull the i-mode (DoJa) pixel art out of orig/imode/ and
write it as transparent indexed PNGs in assets/imode/, for the PC port's
pixel-art override path (GL_NEAREST). Two sources per build:

1. bin/*.jar: the 4-bpp / 8-bpp indexed BMPs shipped in the jar (UI sheets).
2. sp/*.sp: the DoJa scratchpad. It holds nearly all of the game art, which the
   app downloads after install. Layout (reverse-engineered from the jar's
   bytecode, class `r` / `j`, Chapter 1 build):
     * 64-byte .sp header, then the scratchpad. The app reads it with
       Connector "scratchpad:///0;pos=P,length=L" (j.a(II)[B).
     * The downloaded resources sit back to back as single-entry ZIPs (entry
       "0", deflate). Each one is a resource pack.
     * Pack: big-endian u32 offset table. offsets[0] is the table size, entries
       run to the next offset, and empty entries are allowed. Packs nest.
     * "ic" image (r.a([BI)[B converts it to an 8-bit BMP for
       PalettedImage.createPalettedImage, transparent index 0):
         "ic", u16be width, u16be height, u8 ncolours (0 = 256),
         ncolours x (B, G, R),
         then either 0xFF (tiles stored in order) or a tile map of
         (w/8)*(h/8) entries:
           w*h >= 4096: u16be, tile = v & 0x3FFF, flipX 0x8000, flipY 0x4000
           otherwise:   u8,    tile = v & 0x3F,   flipX 0x80,   flipY 0x40
         then 8x8 tiles, 4 bpp (ncolours <= 16, high nibble first) or 8 bpp.
     * Monsters: packs of >= 20 entries, each a sub-pack [image, palette swap,
       ..., ""]. The image is a GIF89a (v1.0.0) or an "ic" (v1.3.0+). A swap is
       ncolours x (R, G, B) and replaces the leading palette entries; index 0 is
       the key colour. The online scratchpad is blank (all zero bytes).

Stdlib only (zipfile + zlib), so it runs on any Python 3.8+.

Output stays indexed: an 8-bit palette PNG (colour type 3) with a tRNS chunk
that makes palette index 0 fully transparent. Index 0 is the colour key in
every sheet (teal in btl_system, blue in icon_all, white in matrix/se_logo),
matching the DoJa convention. Pass --opaque NAME to keep a sheet opaque.

Identical jars are extracted once (scratchpads are extracted per build: each
build's downloaded content differs). Chapter 1 and Online share one jar, and
Chapters 3, 4 and 5 share another. Output layout:

    assets/imode/<build>/<sprite>.png                      jar BMP sheets
    assets/imode/<build>/sp/<category>/<name>.png         scratchpad art
        category: monsters, field_sprites, tilesets, battle_backgrounds,
                  battle_effects, misc   (see classify_pack)
        name:     z<zip>_<pack path>, e.g. z04_3_0.png; monsters m<NNN>.png and
                  field sheets z<zip>_<NNN>.png, each plus _pal<k> per palette swap
    assets/imode/manifest.json      sources, SHA-1s, sizes, bpp, shared builds

usage: tools/extract_imode.py [--src orig/imode] [--out assets/imode] [--opaque matrix.bmp ...] [--no-sp]
"""

import argparse
import hashlib
import json
import os
import re
import struct
import sys
import zipfile
import zlib

# Jar folder name -> output folder slug. Unknown folders get a slugified name.
BUILD_SLUGS = {
    "Chapter_1_(Ver_1.0.0)": "chapter1_v1.0.0",
    "Chapter_3_(Ver_1.3.0)": "chapter3_v1.3.0",
    "Chapter_4_(Ver_1.3.0)": "chapter4_v1.3.0",
    "Chapter_5_(Ver_1.3.0)": "chapter5_v1.3.0",
    "Gladiator's_Hall_(Ver_1.7.0)": "gladiators_hall_v1.7.0",
    "Online": "online",
}


class BmpError(ValueError):
    pass


def slugify(name):
    return BUILD_SLUGS.get(name) or re.sub(r"[^a-z0-9.]+", "_", name.lower()).strip("_")


def parse_indexed_bmp(data):
    """Decode an uncompressed 1/4/8-bpp BMP into (width, height, bpp, palette, indices).

    palette: list of (r, g, b); indices: bytes, top-down rows, one byte per pixel.
    """
    if len(data) < 54 or data[:2] != b"BM":
        raise BmpError("not a BMP")
    pix_off, = struct.unpack_from("<I", data, 10)
    hdr_size, = struct.unpack_from("<I", data, 14)
    if hdr_size < 40:
        raise BmpError("OS/2 BMP headers not supported")
    width, height, planes, bpp, comp, _, _, _, ncolors, _ = struct.unpack_from("<iiHHIIiiII", data, 18)
    if planes != 1 or bpp not in (1, 4, 8):
        raise BmpError("not an indexed BMP (bpp=%d)" % bpp)
    if comp != 0:
        raise BmpError("compressed BMP (compression=%d) not supported" % comp)
    if width <= 0 or height == 0:
        raise BmpError("bad dimensions")
    top_down = height < 0
    height = abs(height)

    ncolors = ncolors or (1 << bpp)
    pal_off = 14 + hdr_size
    if pal_off + 4 * ncolors > pix_off:
        raise BmpError("palette overlaps pixel data")
    palette = []
    for i in range(ncolors):
        b, g, r, _ = data[pal_off + 4 * i: pal_off + 4 * i + 4]
        palette.append((r, g, b))

    stride = ((width * bpp + 31) // 32) * 4
    if pix_off + stride * height > len(data):
        raise BmpError("pixel data truncated")
    per_byte = 8 // bpp
    mask = (1 << bpp) - 1
    rows = []
    for y in range(height):
        src_y = y if top_down else height - 1 - y
        row = data[pix_off + src_y * stride: pix_off + src_y * stride + stride]
        out = bytearray(width)
        for x in range(width):
            byte = row[x // per_byte]
            shift = (per_byte - 1 - x % per_byte) * bpp
            idx = (byte >> shift) & mask
            if idx >= ncolors:
                raise BmpError("index %d outside %d-entry palette" % (idx, ncolors))
            out[x] = idx
        rows.append(bytes(out))
    return width, height, bpp, palette, b"".join(rows)


# --------------------------------------------------------------------------
# Scratchpad (.sp) art

SP_HEADER = 64


class SpError(ValueError):
    pass


def sp_zip_blobs(sp):
    """Yield (offset, data) for every CRC-valid single-entry ZIP in the scratchpad."""
    pos = 0
    while True:
        z = sp.find(b"PK\x03\x04", pos)
        if z < 0 or z + 30 > len(sp):
            return
        _, _, method, _, _, crc, csize, usize, nlen, elen = struct.unpack_from("<HHHHHIIIHH", sp, z + 4)
        start = z + 30 + nlen + elen
        body = sp[start:start + csize]
        try:
            data = zlib.decompress(body, -15) if method == 8 else (body if method == 0 else None)
        except zlib.error:
            data = None
        if data is None or len(data) != usize or (zlib.crc32(data) & 0xFFFFFFFF) != crc:
            pos = z + 4  # a "PK" inside compressed bytes, not a header
            continue
        yield z, data
        pos = start + csize


def pack_entries(b):
    """Split a big-endian offset-table pack; None if `b` is not one."""
    if len(b) < 8:
        return None
    table, = struct.unpack_from(">I", b, 0)
    if table % 4 or table < 8 or table > min(len(b), 4096):
        return None
    offs = list(struct.unpack_from(">%dI" % (table // 4), b, 0))
    if offs[0] != table or any(a > c for a, c in zip(offs, offs[1:])) or offs[-1] > len(b):
        return None
    offs.append(len(b))
    return [b[offs[i]:offs[i + 1]] for i in range(len(offs) - 1)]


def decode_ic(b):
    """Decode an "ic" image -> (width, height, bpp, palette[(r,g,b)], indices)."""
    if len(b) < 8 or b[:2] != b"ic":
        raise SpError("not an ic image")
    w, h = struct.unpack_from(">HH", b, 2)
    n = b[6] or 256
    if not w or not h or w % 8 or h % 8 or w > 2048 or h > 2048:
        raise SpError("bad ic size %dx%d" % (w, h))
    cur = 7 + 3 * n
    if cur >= len(b):
        raise SpError("ic palette truncated")
    palette = [(b[7 + 3 * i + 2], b[7 + 3 * i + 1], b[7 + 3 * i]) for i in range(n)]  # stored B, G, R
    bpp = 4 if n <= 16 else 8
    tile_bytes = bpp * 8
    tw, th = w // 8, h // 8
    wide = w * h >= 4096
    if b[cur] != 0xFF:
        map_pos, tiles = cur, cur + tw * th * (2 if wide else 1)
    else:
        map_pos, tiles = None, cur + 1
    px = bytearray(w * h)
    seq = 0
    for ty in range(th):
        for tx in range(tw):
            fx = fy = False
            if map_pos is None:
                idx, seq = seq, seq + 1
            elif wide:
                v = (b[map_pos] << 8) | b[map_pos + 1]
                map_pos += 2
                idx, fx, fy = v & 0x3FFF, bool(v & 0x8000), bool(v & 0x4000)
            else:
                v = b[map_pos]
                map_pos += 1
                idx, fx, fy = v & 0x3F, bool(v & 0x80), bool(v & 0x40)
            src = tiles + tile_bytes * idx
            if src + tile_bytes > len(b):
                raise SpError("ic tile %d outside data" % idx)
            for r in range(8):
                row = (ty * 8 + (7 - r if fy else r)) * w
                for c in range(8):
                    if bpp == 4:
                        byte = b[src + r * 4 + c // 2]
                        v = (byte >> 4) & 15 if c % 2 == 0 else byte & 15
                    else:
                        v = b[src + r * 8 + c]
                    px[row + tx * 8 + (7 - c if fx else c)] = v
    if max(px) >= n:
        raise SpError("ic index outside palette")
    return w, h, bpp, palette, bytes(px)


def decode_gif(b):
    """Minimal GIF87a/89a decoder (first frame) -> (width, height, palette, indices)."""
    if b[:6] not in (b"GIF87a", b"GIF89a"):
        raise SpError("not a GIF")
    sw, sh, flags, _, _ = struct.unpack_from("<HHBBB", b, 6)
    pos = 13
    palette = []
    if flags & 0x80:
        n = 2 << (flags & 7)
        palette = [tuple(b[pos + 3 * i:pos + 3 * i + 3]) for i in range(n)]
        pos += 3 * n
    while pos < len(b):
        tag = b[pos]
        if tag == 0x21:  # extension: skip sub-blocks
            pos += 2
            while b[pos]:
                pos += b[pos] + 1
            pos += 1
        elif tag == 0x2C:
            x, y, w, h, iflags = struct.unpack_from("<HHHHB", b, pos + 1)
            pos += 10
            if iflags & 0x80:
                n = 2 << (iflags & 7)
                palette = [tuple(b[pos + 3 * i:pos + 3 * i + 3]) for i in range(n)]
                pos += 3 * n
            min_code = b[pos]
            pos += 1
            data = bytearray()
            while b[pos]:
                data += b[pos + 1:pos + 1 + b[pos]]
                pos += b[pos] + 1
            out = _gif_lzw(bytes(data), min_code, w * h)
            if iflags & 0x40:  # interlaced -> progressive row order
                order = list(range(0, h, 8)) + list(range(4, h, 8)) + list(range(2, h, 4)) + list(range(1, h, 2))
                rows = [None] * h
                for i, r in enumerate(order):
                    rows[r] = out[i * w:(i + 1) * w]
                out = b"".join(rows)
            canvas = bytearray(sw * sh)
            for r in range(h):
                if 0 <= y + r < sh:
                    canvas[(y + r) * sw + x:(y + r) * sw + x + w] = out[r * w:(r + 1) * w][:max(0, sw - x)]
            return sw, sh, palette, bytes(canvas)
        else:
            break
    raise SpError("GIF has no image")


def _gif_lzw(data, min_code, npix):
    clear, end = 1 << min_code, (1 << min_code) + 1
    size, bits, bitpos, out = min_code + 1, 0, 0, bytearray()
    table = [bytes([i]) for i in range(clear)] + [b"", b""]
    prev = None
    nbits = len(data) * 8
    while bitpos + size <= nbits and len(out) < npix:
        code = 0
        for i in range(size):
            code |= ((data[(bitpos + i) >> 3] >> ((bitpos + i) & 7)) & 1) << i
        bitpos += size
        if code == clear:
            table = table[:clear + 2]
            size, prev = min_code + 1, None
            continue
        if code == end:
            break
        if code < len(table):
            entry = table[code]
            if prev is not None:
                table.append(prev + entry[:1])
        elif prev is not None and code == len(table):
            entry = prev + prev[:1]
            table.append(entry)
        else:
            raise SpError("bad LZW code")
        out += entry
        prev = entry
        if len(table) == (1 << size) and size < 12:
            size += 1
    if len(out) < npix:
        raise SpError("GIF data truncated")
    return bytes(out[:npix])


MONSTER_PACK_MIN = 20
FIELD_SHEETS_MIN = 8


def monster_parts(e):
    """[image, swap...] if `e` is a monster sub-pack, else None."""
    sub = pack_entries(e)
    if not sub or sub[0][:4] != b"GIF8" and sub[0][:2] != b"ic":
        return None
    swaps = [x for x in sub[1:] if x]
    if any(len(x) % 3 or len(x) > 768 for x in swaps):
        return None
    return [sub[0]] + swaps


def decode_image(b):
    """GIF or ic -> (width, height, palette, indices)."""
    if b[:4] == b"GIF8":
        return decode_gif(b)
    w, h, _, pal, idx = decode_ic(b)
    return w, h, pal, idx


def walk_ic(b, path, out):
    """Collect (path, decoded ic) for every ic image inside nested packs."""
    if b[:2] == b"ic":
        try:
            out.append((path, decode_ic(b)))
        except (SpError, IndexError) as e:
            out.append((path, e))
        return
    entries = pack_entries(b)
    for i, e in enumerate(entries or []):
        walk_ic(e, path + [i], out)


def classify_pack(images):
    """Name a zip's art category from the shapes of its images.

    Heuristic (the game's own resource tables are not decoded yet), checked
    against contact sheets of the Chapter 1 build: all 256x256 -> map tilesets;
    all 240-wide and <= 80 tall -> battle backgrounds; many 80x144
    four-direction walk sheets -> field sprites (party jobs, NPCs, objects);
    mostly small multi-frame strips -> battle effects (weapons and spells)."""
    sizes = [img[:2] for _, img in images]
    if not sizes:
        return "misc"
    if all(s == (256, 256) for s in sizes):
        return "tilesets"
    if all(s[0] == 240 and s[1] <= 80 for s in sizes):
        return "battle_backgrounds"
    if sum(1 for s in sizes if s == (80, 144)) >= 8:
        return "field_sprites"
    if len(sizes) >= 40:
        return "battle_effects"
    return "misc"


def extract_scratchpad(sp_path, outdir, report):
    """Extract every image in one .sp into outdir/sp/<category>/. Returns (written, errors, entries)."""
    with open(sp_path, "rb") as f:
        sp = f.read()[SP_HEADER:]
    written = errors = 0
    entries = []
    for zi, (zoff, data) in enumerate(sp_zip_blobs(sp)):
        top = pack_entries(data) or []
        monsters = [(i, monster_parts(e)) for i, e in enumerate(top)]
        monsters = [(i, m) for i, m in monsters if m]
        if len(monsters) >= MONSTER_PACK_MIN:
            decoded = []
            for mi, parts in monsters:
                try:
                    decoded.append((mi, parts, decode_image(parts[0])))
                except (SpError, IndexError, struct.error) as ex:
                    print("  %s z%d entry %d: %s" % (report, zi, mi, ex), file=sys.stderr)
                    errors += 1
            # Same [image, palette swaps] shape is used for the field walk
            # sheets (80x144, four directions; swaps = alternate colourings).
            field = sum(1 for _, _, img in decoded if img[:2] == (80, 144)) >= FIELD_SHEETS_MIN
            cat = "field_sprites" if field else "monsters"
            prefix = "z%02d_" % zi if field else "m"
            for mi, parts, (w, h, pal, idx) in decoded:
                fmt = "gif" if parts[0][:4] == b"GIF8" else "ic"
                variants = [(None, pal)] + [(k, [tuple(p[3 * i:3 * i + 3]) for i in range(len(p) // 3)])
                                            for k, p in enumerate(parts[1:], 1)]
                for k, vpal in variants:
                    name = "%s%03d.png" % (prefix, mi) if k is None else "%s%03d_pal%d.png" % (prefix, mi, k)
                    full = list(vpal) + list(pal[len(vpal):])
                    if max(idx) >= len(full):
                        print("  %s z%d %s: index outside palette" % (report, zi, name), file=sys.stderr)
                        errors += 1
                        continue
                    _write(outdir, cat, name, w, h, full, idx)
                    written += 1
                    entries.append({"png": "sp/%s/%s" % (cat, name), "zip": zi, "pack": [mi], "width": w,
                                    "height": h, "format": fmt if k is None else "%s+palette%d" % (fmt, k)})
            print("  %-24s sp z%-2d @%#08x %-18s %d images + palette swaps" % (report, zi, zoff + SP_HEADER, cat,
                                                                              len(decoded)))
            continue
        found = []
        walk_ic(data, [], found)
        bad = [(p, e) for p, e in found if isinstance(e, Exception)]
        good = [(p, img) for p, img in found if not isinstance(img, Exception)]
        for p, e in bad:
            print("  %s z%d %s: %s" % (report, zi, p, e), file=sys.stderr)
        errors += len(bad)
        if not good:
            continue
        cat = classify_pack(good)
        for p, (w, h, bpp, pal, idx) in good:
            name = "z%02d_%s.png" % (zi, "_".join(map(str, p)) or "0")
            _write(outdir, cat, name, w, h, pal, idx)
            written += 1
            entries.append({"png": "sp/%s/%s" % (cat, name), "zip": zi, "pack": p, "width": w, "height": h,
                            "bpp": bpp, "palette_size": len(pal), "format": "ic"})
        print("  %-24s sp z%-2d @%#08x %-18s %d images" % (report, zi, zoff + SP_HEADER, cat, len(good)))
    return written, errors, entries


def _write(outdir, cat, name, w, h, pal, idx):
    d = os.path.join(outdir, "sp", cat)
    os.makedirs(d, exist_ok=True)
    write_indexed_png(os.path.join(d, name), w, h, pal, idx, 0)


def png_chunk(tag, payload):
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)


def write_indexed_png(path, width, height, palette, indices, transparent_index):
    """8-bit palette PNG; tRNS makes `transparent_index` alpha 0 (None = opaque)."""
    raw = b"".join(b"\x00" + indices[y * width:(y + 1) * width] for y in range(height))
    chunks = [
        png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0)),
        png_chunk(b"PLTE", b"".join(bytes(c) for c in palette)),
    ]
    if transparent_index is not None:
        chunks.append(png_chunk(b"tRNS", b"\xff" * transparent_index + b"\x00"))
    chunks.append(png_chunk(b"IDAT", zlib.compress(raw, 9)))
    chunks.append(png_chunk(b"IEND", b""))
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + b"".join(chunks))
    os.replace(tmp, path)


def find_jars(src):
    jars = []
    for build in sorted(os.listdir(src)):
        bindir = os.path.join(src, build, "bin")
        if not os.path.isdir(bindir):
            continue
        for name in sorted(os.listdir(bindir)):
            if name.lower().endswith(".jar"):
                jars.append((build, os.path.join(bindir, name)))
    return jars


def main(argv):
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", default=os.path.join(root, "orig", "imode"))
    ap.add_argument("--out", default=os.path.join(root, "assets", "imode"))
    ap.add_argument("--opaque", action="append", default=[], metavar="NAME",
                    help="sprite file name to keep fully opaque (repeatable)")
    ap.add_argument("--no-sp", action="store_true", help="skip the scratchpad (.sp) art")
    args = ap.parse_args(argv)

    jars = find_jars(args.src)
    if not jars:
        print("no .jar files under %s" % args.src, file=sys.stderr)
        return 1

    # Group identical jars so each distinct build is extracted once.
    groups = {}
    for build, path in jars:
        with open(path, "rb") as f:
            digest = hashlib.sha1(f.read()).hexdigest()
        groups.setdefault(digest, []).append((build, path))

    os.makedirs(args.out, exist_ok=True)
    manifest = {"generator": "tools/extract_imode.py", "transparent_index": 0, "builds": []}
    written = errors = 0
    for digest, members in sorted(groups.items(), key=lambda kv: kv[1][0][0]):
        build, path = members[0]
        slug = slugify(build)
        outdir = os.path.join(args.out, slug)
        os.makedirs(outdir, exist_ok=True)
        entry = {"folder": slug, "jar_sha1": digest, "source": os.path.relpath(path, root),
                 "shared_with": [b for b, _ in members[1:]], "sprites": []}
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                if not info.filename.lower().endswith(".bmp"):
                    continue
                data = z.read(info)
                try:
                    w, h, bpp, pal, idx = parse_indexed_bmp(data)
                except BmpError as e:
                    print("  %s/%s: skipped: %s" % (slug, info.filename, e), file=sys.stderr)
                    errors += 1
                    continue
                key = None if info.filename in args.opaque else 0
                png_name = os.path.splitext(os.path.basename(info.filename))[0] + ".png"
                write_indexed_png(os.path.join(outdir, png_name), w, h, pal, idx, key)
                written += 1
                entry["sprites"].append({
                    "png": png_name, "bmp": info.filename, "bmp_sha1": hashlib.sha1(data).hexdigest(),
                    "width": w, "height": h, "bpp": bpp, "palette_size": len(pal),
                    "transparent_index": key,
                    "key_colour": "#%02x%02x%02x" % pal[0],
                })
                print("  %-24s %-16s %3dx%-3d %d-bpp  key %s" % (
                    slug, png_name, w, h, bpp, "none" if key is None else "#%02x%02x%02x" % pal[0]))
        manifest["builds"].append(entry)

    # Scratchpads: one per build folder (contents differ even where jars match).
    if not args.no_sp:
        manifest["scratchpads"] = []
        for build in sorted(os.listdir(args.src)):
            spdir = os.path.join(args.src, build, "sp")
            if not os.path.isdir(spdir):
                continue
            for name in sorted(os.listdir(spdir)):
                if not name.lower().endswith(".sp"):
                    continue
                sp_path = os.path.join(spdir, name)
                slug = slugify(build)
                outdir = os.path.join(args.out, slug)
                os.makedirs(outdir, exist_ok=True)
                n, bad, images = extract_scratchpad(sp_path, outdir, slug)
                written += n
                errors += bad
                with open(sp_path, "rb") as f:
                    digest = hashlib.sha1(f.read()).hexdigest()
                manifest["scratchpads"].append({"folder": slug, "source": os.path.relpath(sp_path, root),
                                                "sp_sha1": digest, "images": images})

    with open(os.path.join(args.out, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    print("wrote %d PNGs from %d distinct jars (%d jar files)%s to %s" % (
        written, len(groups), len(jars), "" if args.no_sp else " and their scratchpads",
        os.path.relpath(args.out, root)))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
