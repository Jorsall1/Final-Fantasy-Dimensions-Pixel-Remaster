#!/usr/bin/env python3
"""C1 THE FRAME AGAINST THE ORIGINAL, the field (PHASE2.md, Milestone 207).

Runs tools/parity/emu_fieldtick.py on a field trace (FFD_FIELD_TRACE) and, after each listed traced tick, the ORIGINAL's
FieldClass::SceneDraw @ 0x3b0328 (the whole draw pass: DrawMainProcess -> DrawMapAll, the charas, effects, far / fore layers,
the mini map, windows, fade) on an MtxGraphics3D whose default destination is a 640 x 384 MtxView. Every GL call is recorded by
tools/c1/glrec.py (matrix stacks, client arrays, textures from the original's own uploads, blend / env / scissor / fog / depth)
and painted by its reference rasteriser -> <out>/orig_<t>.png. The draw pass changes no compared state: every writable byte
(GameClass, the lib's data, the used heap) is restored afterwards, so the run's tick comparison is the plain emu_fieldtick's.

Then (with --port <dir>: the port's frames of the same ticks -- since M208 the shot frame after traced tick t is drawn at alpha 1
(GameCore::Render), tick t's state, positions and poses alike, so it is compared with the original's draw after tick t -- ffd --android-art --size 640x384 --render-hz 30 with
FFD_C1_SHOTS=<dir>:<t,...>, field_scene.cpp) each pixel is compared: a pixel differs when any channel differs by more than TOL
(filtering / blending rounding) and no pixel within RADIUS of it in the other picture matches (sub-pixel placement); the frame
fails when more than ALLOW of its pixels differ. Regions the port draws by its own kept enhancements (the pixel font's text) are
masked by the original's own draw list: the primitives whose texture is a font sheet (--mask-font). Diff pictures: <out>/diff_<t>.png.

usage: field_frame.py <trace> <out dir> --ticks t,t,... [--port DIR] [--key CH:MAP] [--tol 48] [--radius 1] [--allow 0.002] [--canary KIND]
  KNOWN (M208, PHASE2.md "APPROVED DIFFERENCES ARE NEVER FINDINGS"): the port's c1_<t>.known regions (its approved changes) and
  tools/c1/known.txt's rows for --key are counted as known, not compared. In a frame with a perspective draw (w varies: the 3D / tilted views) a
  differing 8-connected part of at most LONE (3) pixels, or one pixel thick of at most 8, is a texel boundary of the sampling, counted apart ("lone sampling pixels").
  M211: the same in a flat frame, on the pixels of a resampled draw only (scaled or turned: resampled_area). The original's text (its glyphs
  come from the Java side, absent here) is masked like the windows: each string's box from its anchor (rec.texts).
  canary: "move" (one primitive moved 16 px) / "drop" (the largest primitive left out) / "tint" (one primitive red): must fail.
  exit 0: every frame within ALLOW (or, with --canary, at least one frame fails).
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools", "parity"))
sys.path.insert(0, HERE)
import emu_core  # noqa: E402
import emu_fieldtick as ft  # noqa: E402
from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_LR  # noqa: E402
import glrec  # noqa: E402

GROW = 8
TEXT_W, TEXT_H = 16, 24  # (the text mask, M211: the widest letter of the original's 16 px font; a line's height)
SO = os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so")
OBB = os.path.join(ROOT, "orig/android/assets/main.obb")


def arg(k, d):
    return sys.argv[sys.argv.index(k) + 1] if k in sys.argv else d


class Shooter:
    def __init__(self, out, ticks):
        self.out, self.ticks = out, ticks
        self.rec = None
        self.frames = {}  # t -> (prims, textures snapshot ids)
        self.gfx = None

    def snapshot(self, e):
        keep = []
        for lo, hi, perms in e.uc.mem_regions():
            if not perms & 2 or emu_core.STACK - 0x100000 <= lo < emu_core.STACK or lo == emu_core.RET or lo == emu_core.IMPORTS:
                continue
            if emu_core.HEAP <= lo:
                hi = min(hi, e.heap - 1)
                if hi < lo:
                    continue
            keep.append((lo, bytes(e.uc.mem_read(lo, hi - lo + 1))))
        return keep, e.heap

    def restore(self, e, snap):
        keep, heap = snap
        for lo, data in keep:
            e.uc.mem_write(lo, data)
        e.heap = heap

    def draw(self, field, t):
        e = field.e
        if self.rec is None:
            self.rec = glrec.GLRec(e)
        snap = self.snapshot(e)
        if self.gfx is None:  # (made once; its bytes are restored with the rest, it is set up again each frame)
            self.gfx, self.view = e.alloc(0x800, bytes(0x800)), e.alloc(0x800, bytes(0x800))
            snap = self.snapshot(e)
        e.uc.mem_write(self.gfx, bytes(0x800))
        e.uc.mem_write(self.view, bytes(0x800))
        e.w32(self.view, 640)
        e.w32(self.view + 4, 384)
        e.call("_ZN13MtxGraphics3DC1Ev", self.gfx)
        e.call("_ZN13MtxGraphics3D21SetDefaultDestinationEP7MtxView", self.gfx, self.view)
        # SceneDraw's head (0x3b0338..0x3b03a4): FieldClass+0xc = GameClass+0x178 * (640, 384) / GameClass+0x184 -- the
        # original's 640 x 384 (THE CAMERA, M204) with the ratio 1 and the scale 1
        import struct
        e.uc.mem_write(ft.G + 0x178, struct.pack("<2f", 1.0, 1.0))
        e.uc.mem_write(ft.G + 0x184, struct.pack("<f", 1.0))
        # MainScene::Paint @ 0x3f6a34..0x3f6aa8 before App::draw: +0x4a4 = -1, SetBlendMode(1), SetAlphaTest(false), the depth
        # test on (glDepthFunc GL_LEQUAL, a cleared buffer), SetViewPort, Set2DModeMatrix(640, 384)
        e.w32(self.gfx + 0x4A4, -1)
        self.rec.recording = True
        self.rec.reset_frame()
        e.call("_ZN13MtxGraphics3D12SetBlendModeEi", self.gfx, 1)
        e.call("_ZN13MtxGraphics3D12SetAlphaTestEb", self.gfx, 0)
        self.rec.caps["depth"] = True
        e.call("_ZN9MainScene11SetViewPortER13MtxGraphics3D", 0, self.gfx)
        e.uc.reg_write(UC_ARM64_REG_S0, struct.unpack("<I", struct.pack("<f", 640.0))[0])
        e.uc.reg_write(UC_ARM64_REG_S1, struct.unpack("<I", struct.pack("<f", 384.0))[0])
        e.call("_ZN13MtxGraphics3D15Set2DModeMatrixEff", self.gfx)
        try:
            e.call(ft.P + "9SceneDrawEP13MtxGraphics3D", ft.F, self.gfx)
            ok = e.uc.reg_read(ft.UC_ARM64_REG_PC) == emu_core.RET
        finally:
            self.rec.recording = False
        self.frames[t] = (list(self.rec.prims), ok, list(self.rec.windows) + list(self.rec.texts))
        if os.environ.get("C1_DEBUG"):
            print("DBG palette slots", field.o.palette_text(0)[:400])
        self.restore(e, snap)


def png_rgba(data):
    """The Java side's decode (Android BitmapFactory): RGBA8 bytes, width, height."""
    import io
    from PIL import Image
    k = data.find(b"\x89PNG\r\n\x1a\n")
    im = Image.open(io.BytesIO(data[k:])).convert("RGBA")
    return np.asarray(im), im.size[0], im.size[1]


def install_decoders():
    """emu_ticks answers the Java side's image decodes with dummy buffers (only the sizes reach the game logic). For C1 the
    pixels are needed: LoadICPDataBuffer @ 0x37da74 (the original's channel key unpack of the carrier's pixels: the port's
    VERIFIED UnpackIcpPixels, render/icp_image.cpp) and LoadImageBuffer @ 0x37de48 (the PNG, padded to powers of two) answer
    with the real bytes; the game's state is the same (the run's emu_fieldtick mismatches stay 0)."""
    orig_hook = emu_core.Emu.hook

    def hook(self, addr, fn):
        name = {v: k for k, v in self.syms.items() if k in (ICP, IMG, BIND)}.get(addr)
        if name == BIND:  # (emu_fieldtick answers MtxTexture::Bind @ 0x37e1a0 with nothing: its glBindTexture of [this + 4])
            fn = bind
        elif name == ICP:
            fn = icp_buffer
        elif name == IMG:
            fn = image_buffer(fn)
        return orig_hook(self, addr, fn)
    emu_core.Emu.hook = hook


def bind(e):
    if BOUND[0] is not None:
        BOUND[0].bound = e.r32(e.arg(0) + 4) & 0xFFFFFFFF
    return 0


BOUND = [None]  # (the GLRec, once made)
BIND = "_ZN10MtxTexture4BindEv"
ICP, IMG = "_Z17LoadICPDataBufferR9bytearrayRi", "_Z15LoadImageBufferR9bytearrayRiS1_S1_S1_"


def icp_buffer(e):
    ba = e.arg(0)
    data = bytes(e.uc.mem_read(e.r64(ba), e.r32(ba + 8)))
    try:
        px, w, h = png_rgba(data)
    except Exception:
        return e.alloc(64)
    flat = px.reshape(-1, 4)
    slot = [4, 4, 4]
    for p in range(4):
        if flat[0, p] < 3:
            slot[flat[0, p]] = p
    if 4 in slot:
        return e.alloc(64)
    stream = flat[:, slot].reshape(-1).tobytes()
    buf = e.alloc(w * h * 4, stream.ljust(w * h * 4, b"\0"))
    e.w32(e.arg(1), w * h * 4)
    return buf


def image_buffer(sizes):
    def fn(e):
        ba, pw_at, ph_at = e.arg(0), e.arg(3), e.arg(4)
        data = bytes(e.uc.mem_read(e.r64(ba), e.r32(ba + 8)))
        r = sizes(e)
        if not r:
            return r
        try:
            px, w, h = png_rgba(data)
        except Exception:
            return r
        pw, ph = e.r32(pw_at), e.r32(ph_at)
        out = np.zeros((ph, pw, 4), np.uint8)
        out[:h, :w] = px[:ph, :pw]
        return e.alloc(pw * ph * 4, out.tobytes())
    return fn


def compare(ref, port, tol, radius):
    """Pixels of ref with no port pixel within radius whose channels are all within tol (and the other way round)."""
    a, b = ref[..., :3].astype(np.int32), port[..., :3].astype(np.int32)
    H, W = a.shape[:2]

    def unmatched(x, y):
        ok = np.zeros((H, W), bool)
        for dy in range(-radius, radius + 1):
            for dx in range(-radius, radius + 1):
                sh = np.full_like(y, -999)
                ys, yd = slice(max(0, dy), H + min(0, dy)), slice(max(0, -dy), H + min(0, -dy))
                xs, xd = slice(max(0, dx), W + min(0, dx)), slice(max(0, -dx), W + min(0, -dx))
                sh[yd, xd] = y[ys, xs]
                ok |= np.all(np.abs(x - sh) <= tol, -1)
        return ~ok
    return unmatched(a, b) | unmatched(b, a)


KNOWN = os.path.join(HERE, "known.txt")


def _lake(im):
    """The lake's contents: water (blue over green and red) or its reeds (dark red over green and blue)."""
    r, g, b = (im[..., k].astype(int) for k in range(3))
    return ((b > g + 8) & (b >= r)) | ((r > g + 20) & (r > b) & (r < 160))


WHERE = {"lake": _lake}  # (known.txt's "only=<kind>": the row covers only pixels where BOTH pictures show that kind)


LONE = 3  # (the perspective frames and, since M211, a resampled draw' sampling: a texel boundary under nearest sampling at an oblique angle = a part of at most 3
#           pixels, or a run one pixel thick of at most 8)


def resampled(p, tex):
    """(M211) A textured draw whose texels do not land 1 : 1 on whole pixels: scaled (the effects' zoom) or turned. Its edges and
    texel boundaries fall where the reference's nearest sampling and the port's GL round apart, as in the 3D planes."""
    if p["uv"] is None or tex is None or len(p["x"]) < 3:
        return False
    th, tw = tex.shape[:2]
    for (i0, i1, i2) in glrec.triangles(p)[:1]:
        ds = np.array([[p["x"][i1] - p["x"][i0], p["x"][i2] - p["x"][i0]], [p["y"][i1] - p["y"][i0], p["y"][i2] - p["y"][i0]]])
        dt = np.array([[(p["uv"][i1][0] - p["uv"][i0][0]) * tw, (p["uv"][i2][0] - p["uv"][i0][0]) * tw],
                       [(p["uv"][i1][1] - p["uv"][i0][1]) * th, (p["uv"][i2][1] - p["uv"][i0][1]) * th]])
        if abs(np.linalg.det(dt)) < 1e-9:
            return True
        m = ds @ np.linalg.inv(dt)
        return not (abs(abs(m[0, 0]) - 1) < 1e-3 and abs(abs(m[1, 1]) - 1) < 1e-3 and abs(m[0, 1]) < 1e-3 and abs(m[1, 0]) < 1e-3)
    return False


def resampled_area(prims, textures, owner):
    """The pixels a resampled draw covers (its triangles, whatever was drawn over them later: a fade or the screen filter owns them
    in the reference), grown by one pixel (its edge on the port's side)."""
    from PIL import Image as _I, ImageDraw as _D
    H, W = owner.shape
    cov = _I.new("1", (W, H), 0)
    dr = _D.Draw(cov)
    for q in prims:
        if resampled(q, textures.get(q["tex"]) if q["tex"] is not None else None):
            for (i0, i1, i2) in glrec.triangles(q):
                dr.polygon([(float(q["x"][i]), float(q["y"][i])) for i in (i0, i1, i2)], fill=1, outline=1)
    a = np.asarray(cov, bool)
    g = a.copy()
    g[1:] |= a[:-1]
    g[:-1] |= a[1:]
    g[:, 1:] |= a[:, :-1]
    g[:, :-1] |= a[:, 1:]
    return g


def small_parts(d, most):
    """The pixels of d's 8-connected parts of at most `most` pixels."""
    out = np.zeros(d.shape, bool)
    seen = np.zeros(d.shape, bool)
    H, W = d.shape
    for y0, x0 in zip(*np.nonzero(d)):
        if seen[y0, x0]:
            continue
        part, stack = [], [(y0, x0)]
        seen[y0, x0] = True
        while stack:
            y, x = stack.pop()
            part.append((y, x))
            for yy in (y - 1, y, y + 1):
                for xx in (x - 1, x, x + 1):
                    if 0 <= yy < H and 0 <= xx < W and d[yy, xx] and not seen[yy, xx]:
                        seen[yy, xx] = True
                        stack.append((yy, xx))
        ys, xs = [q[0] for q in part], [q[1] for q in part]
        thin = min(max(ys) - min(ys), max(xs) - min(xs)) == 0  # (one row or one column: a texel row's edge)
        if len(part) <= most or (thin and len(part) <= 2 * most + 2):
            for y, x in part:
                out[y, x] = True
    return out


def known_mask(shape, side, key, t, ref=None, port=None):
    """(mask, names): the port's own known regions for this frame (side file: "tag x0 y0 x1 y1 vw vh" in a vw x vh view) and
    known.txt's rows "<chapter:map> <ticks|*> x0 y0 x1 y1 <name> [only=<kind>] ..." for this key and tick (screen pixels of
    640 x 384; only=<kind>: just the pixels where both pictures show that kind, WHERE, and its 2-px edge where one does)."""
    H, W = shape
    m = np.zeros(shape, bool)
    names = set()
    rows = []
    if os.path.exists(side):
        for ln in open(side):
            f = ln.split()
            if len(f) == 7:
                sx, sy = W / float(f[5]), H / float(f[6])
                rows.append((f[0], float(f[1]) * sx, float(f[2]) * sy, float(f[3]) * sx, float(f[4]) * sy, None))
    if key and os.path.exists(KNOWN):
        for ln in open(KNOWN):
            f = ln.split("#")[0].split()
            if len(f) >= 7 and f[0] == key and (f[1] == "*" or t in [int(x) for x in f[1].split(",")]):
                only = [x[5:] for x in f[7:] if x.startswith("only=")]
                rows.append((f[6], float(f[2]), float(f[3]), float(f[4]), float(f[5]), only[0] if only else None))
    for (nm, x0, y0, x1, y1, only) in rows:
        a, b = max(0, int(np.floor(y0))), min(H, int(np.ceil(y1)))
        c, d = max(0, int(np.floor(x0))), min(W, int(np.ceil(x1)))
        if a < b and c < d:
            r = np.zeros(shape, bool)
            r[a:b, c:d] = True
            if only:
                a_, b_ = WHERE[only](ref), WHERE[only](port)
                both = a_ & b_
                near = both.copy()  # (its edge: within 2 px of a pixel both show, one picture showing it -- the highlight over the shore)
                for _ in range(2):
                    p_ = np.pad(near, 1)
                    near = near | p_[:-2, 1:-1] | p_[2:, 1:-1] | p_[1:-1, :-2] | p_[1:-1, 2:]
                r &= both | (near & (a_ | b_))
            m |= r
            names.add(nm)
    return m, names


def main():
    trace, out = sys.argv[1], sys.argv[2]
    ticks = [int(x) for x in arg("--ticks", "").split(",") if x]
    port = arg("--port", None)
    tol, radius, allow = int(arg("--tol", "48")), int(arg("--radius", "1")), float(arg("--allow", "0.002"))
    canary = arg("--canary", None)
    key = arg("--key", None)
    os.makedirs(out, exist_ok=True)
    LAG = int(os.environ.get("C1_LAG", "0"))  # (M208: the port's shot is drawn at alpha 1 = tick t itself; C1_LAG for experiments)
    sh = Shooter(out, {t - LAG for t in ticks})
    old_state = ft.Field.state

    def state(self, t):
        if t in sh.ticks and t not in sh.frames:
            sh.draw(self, t)
        return old_state(self, t)
    ft.Field.state = state
    # (Milestone 210, T148: THE DRAW'S WORDS THE TICK READS) On a device SceneDraw runs after every tick and its writes stay. Its
    # head (0x3b0390) stores the lib's (1.0, 1.125) @ 0x6f3c0 at FieldClass+0x14 / +0x18, and no tick code writes them; the
    # tick's MoveMainProcess @ 0x3b462c..0x3b4640 copies +0x14 into the view scale +0xdbb8..+0xdbc0 (the 3D view: +0x18 by
    # @ 0x43c090), which FieldClass::MoveEffect(int*) @ 0x3c7a54 multiplies the anchors that follow a chara by.
    # emu_fieldtick never draws and this tool restores every byte after its draws, so its ticks read 0 there: every
    # chara-following anchor collapsed onto the view's centre (9:450's leaves: M208's "falling" leaves were this). Before each
    # tick the two words hold what every frame on a device leaves.
    import struct as _st
    with open(SO, "rb") as _f:
        _f.seek(0x6F3C0)
        head = _f.read(8)
    old_tick = ft.Field.tick

    def tick(self):
        if not os.environ.get("C1_NO_DRAW_WORDS"):  # (debug: the ticks as emu_fieldtick runs them alone)
            self.e.uc.mem_write(ft.F + 0x14, head)
        return old_tick(self)
    ft.Field.tick = tick
    install_decoders()
    old_init = ft.Field.__init__

    def init(self, *a):
        old_init(self, *a)
        if os.environ.get("C1_DEBUG"):
            from unicorn import UC_HOOK_CODE
            a = self.e.syms["_ZN10MtxTexture22LoadTextureFromICPFileEPKcP14MtxFileManager"]
            self.e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, sz, _: print("DBG ICP file", self.e.cstr(self.e.arg(1))), begin=a, end=a)
        # GameClass::isFileExist @ (MtxFileManager::IsFileExist): the emulator's file manager answers 0 for every name, so
        # LoadChipImage @ 0x3bb5e0 would take palette 0's sheet; the phone's answer is main.obb's (a palette's mc<i>_<p>.dat)
        import obb as obbmod
        pack = obbmod.Obb(OBB)

        def exists(u):
            try:
                return int(pack.read(u.cstr(u.arg(1))) is not None)
            except Exception:
                return 0
        self.e.hook(self.e.syms["_ZN9GameClass11isFileExistEPKc"], exists)
        # The Android windows (GameClass::DrawWindow / DrawWindowFrame: the frames CLAUDE.md's menu rules replace with i-mode's
        # box): their rectangles (x, y, w, h in the 640 x 384 screen), observed at the call
        from unicorn import UC_HOOK_CODE
        e = self.e
        for nm in ("_ZN9GameClass10DrawWindowEP13MtxGraphics3Diiiii",):
            ad = e.syms[nm]

            def seen(uc, addr, size, _):
                if sh.rec and sh.rec.recording:
                    x, y, w, h = [glrec.s32(e.arg(i)) for i in (2, 3, 4, 5)]
                    sh.rec.windows.append((x, y, x + w, y + h))
            e.uc.hook_add(UC_HOOK_CODE, seen, begin=ad, end=ad)
        # The text (M211): the original's glyphs come from the Java side (MtxFont::CreateUniCharGlyph's bitmaps), which the emulator
        # does not have, so its strings draw nothing here; the port draws them with its pixel font (CLAUDE.md: a kept enhancement,
        # its places by the verified code, its room by the TEXT ROOM checks). Each string the original draws is masked: from its
        # anchor point (flags: 1 left / 2 h-centre / 4 right, 8 top / 0x10 v-centre / 0x20 bottom; 0 = left top) TEXT_W px per
        # letter wide and TEXT_H high, grown by GROW like the windows. Without it the ending's credits (14:14xx) and the coin
        # window's words (7:39x: a script window, not DrawWindow) failed on letters alone.
        for nm, ai in (("_ZN9GameClass10DrawStringEP13MtxGraphics3DPKciii", 2), ("_ZN9GameClass10DrawStringEPKciii", 1),
                       ("_ZN13MtxGraphics3D10DrawStringEPKciii", 1), ("_ZN13MtxGraphics3D11DrawStringREPKciiii", 1)):
            if nm not in e.syms:
                continue

            def said(uc, addr, size, _, ai=ai):
                if not (sh.rec and sh.rec.recording) or os.environ.get("C1_NO_TEXT_MASK"):  # (canary: no text mask)
                    return
                try:
                    txt = e.cstr(e.arg(ai))
                except Exception:
                    txt = ""
                n = len(txt.encode("latin-1", "replace").decode("utf-8", "replace")) if isinstance(txt, str) else len(txt)
                x, y, fl = [glrec.s32(e.arg(ai + k)) for k in (1, 2, 3)]
                if os.environ.get("C1_TEXTS"):
                    print("DBG text %r at %d,%d flags %#x lr=%#x scissor %s %s" % (txt, x, y, fl, e.uc.reg_read(UC_ARM64_REG_LR),
                          sh.rec.caps["scissor"], sh.rec.scissor))
                if n <= 0:
                    return
                w = n * TEXT_W
                x0 = x - w // 2 if fl & 2 else x - w if fl & 4 else x
                y0 = y - TEXT_H // 2 if fl & 0x10 else y - TEXT_H if fl & 0x20 else y
                # (a sentence's lines -- FieldClass::DrawSentence @ 0x3c6f58..0x3c75e8 -- are wrapped by the port with its pixel
                # font's widths, CLAUDE.md's live wrapping rule: a word may go one line lower, so the mask reaches one line on)
                more = 0x14 if 0x3c6f58 <= e.uc.reg_read(UC_ARM64_REG_LR) < 0x3c75e8 else 0
                sh.rec.texts.append((x0, y0, x0 + w, y0 + TEXT_H + more))
            e.uc.hook_add(UC_HOOK_CODE, said, begin=e.syms[nm], end=e.syms[nm])
            e.uc.ctl_remove_cache(e.syms[nm], e.syms[nm] + 4)  # (a block translated before the hook would skip it)
        if os.environ.get("C1_EFCPOS"):  # (debug: MtxEfcData::Draw's position vector, flag)
            import struct as _st
            def efc(uc, addr, size, _):
                if sh.rec and sh.rec.recording:
                    x, y, z = _st.unpack("<3f", bytes(uc.mem_read(e.arg(4), 12)))
                    print("DBG efcdraw pos=(%.1f, %.1f, %.1f) matrix=%x" % (x, y, z, e.arg(5)))
            e.uc.hook_add(UC_HOOK_CODE, efc, begin=0x36c5a4, end=0x36c5a4)
        sh.rec = BOUND[0] = glrec.GLRec(self.e)  # (before the first map load: the map's textures are uploaded there)
    ft.Field.__init__ = init
    sys.argv = [sys.argv[0], SO, OBB, trace]
    try:
        ft.main()
    except SystemExit as x:
        if x.code not in (0, None):
            print("c1: emu_fieldtick exited %s" % x.code)
    from PIL import Image
    bad = 0
    print("c1: GL calls %s" % ", ".join("%s %d" % kv for kv in sorted(sh.rec.calls.items())) if sh.rec else "c1: no frame drawn")
    if sh.rec and sh.rec.unknown:
        print("c1: UNMODELLED %s" % sh.rec.unknown)
    if os.environ.get("C1_DUMP_TEX") and sh.rec:
        for name, tx in sh.rec.tex.items():
            Image.fromarray(tx).save(os.path.join(out, "tex_%d.png" % name))
    for t in ticks:
        if t - LAG not in sh.frames:
            print("c1: tick %d: not reached" % t)
            bad += 1
            continue
        prims, ok, windows = sh.frames[t - LAG]
        if canary and prims:
            big = max(range(len(prims)), key=lambda i: np.ptp(prims[i]["x"]) * np.ptp(prims[i]["y"]) if len(prims[i]["x"]) else 0)
            if canary == "drop":
                prims = prims[:big] + prims[big + 1:]
            else:  # (the draw that owns the most pixels of the picture)
                _, own, _ = glrec.raster(prims, sh.rec.tex)
                k = int(np.argmax(np.bincount(own[own >= 0].ravel(), minlength=len(prims))))
                p = dict(prims[k])
                if canary == "move":
                    p["x"] = p["x"] + 16
                else:
                    p["color"], p["col"] = (1.0, 0.0, 0.0, 1.0), None
                prims = prims[:k] + [p] + prims[k + 1:]
        if os.environ.get("C1_DEBUG"):
            import collections
            cc = collections.Counter((p["tex"], tuple(round(x, 3) for x in p["color"]), hex(p["env"]), p["blend"], p["col"] is not None) for p in prims)
            for k, v in cc.most_common(12):
                print("DBG combo", v, k, sh.rec.tex[k[0]].shape if k[0] in sh.rec.tex else None)
        img, owner, uns = glrec.raster(prims, sh.rec.tex)
        ref = (np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8)
        if os.environ.get("C1_PROBE"):
            for xy in os.environ["C1_PROBE"].split(";"):
                x, y = map(int, xy.split(","))
                k = owner[y, x]
                q = prims[k] if k >= 0 else None
                print("DBG pixel", (x, y), "prim", k, None if q is None else (q["tex"], q["mode"], q["color"], q["blend"], q["depth"],
                      (round(q["x"].min()), round(q["y"].min()), round(q["x"].max()), round(q["y"].max())), q["fog"] is not None,
                      sh.rec.tex[q["tex"]].shape if q["tex"] in sh.rec.tex else None), ref[y, x])
            for i, q in enumerate(prims if os.environ.get("C1_ALLPRIMS") else prims[:12]):
                print("DBG prim", i, q["tex"], q["mode"], len(q["x"]), (round(q["x"].min()), round(q["y"].min()), round(q["x"].max()), round(q["y"].max())), q["depth"], q["fog"] is not None, np.round(q["z"], 3).tolist()[:4],
                      None if q["uv"] is None else np.round(q["uv"], 4).tolist()[:4])
        Image.fromarray(ref[..., :3]).save(os.path.join(out, "orig_%06d.png" % t))
        line = "c1: tick %d: %d draws%s%s" % (t, len(prims), "" if ok else " (SceneDraw did not return)",
                                             (" unsupported %s" % uns) if uns else "")
        if port:
            pp = os.path.join(port, "c1_%06d.png" % t)
            if not os.path.exists(pp):
                print(line + ": no port frame")
                bad += 1
                continue
            pim = np.asarray(Image.open(pp).convert("RGB"))
            if pim.shape[:2] != ref.shape[:2]:
                pim = np.asarray(Image.open(pp).convert("RGB").resize((ref.shape[1], ref.shape[0]), Image.NEAREST))
            d = compare(ref, pim, tol, radius)
            # the windows: the original's Android frames (glDrawElements) are the port's i-mode boxes with the pixel font (CLAUDE.md
            # MENUS = I-MODE, kept enhancements): masked, grown by GROW px (the i-mode frame at its own size), counted
            mask = np.zeros(d.shape, bool)
            for (x0, y0, x1, y1) in windows:
                mask[max(0, int(y0) - GROW):max(0, int(y1) + GROW), max(0, int(x0) - GROW):max(0, int(x1) + GROW)] = True
            d &= ~mask
            # the user-approved differences (PHASE2.md "APPROVED DIFFERENCES ARE NEVER FINDINGS", M208): the regions the port names
            # beside its frame (c1_<t>.known: its approved changes, e.g. T2's fitted sky) and the rows of tools/c1/known.txt for this
            # run's --key; their pixels are counted as known, every other pixel still compared
            kn, names = known_mask(d.shape, os.path.join(port, "c1_%06d.known" % t), key, t, ref[..., :3], pim)
            known_px = int((d & kn).sum())
            d &= ~kn
            iso_px = 0
            # (the frame has a perspective plane: a draw whose w varies over its vertices -- the 3D / tilted views)
            isolated_ok = any(len(q["w"]) and np.ptp(q["w"]) > 1e-3 for q in prims)
            if isolated_ok:  # (3D views: a part of at most LONE pixels = a texel boundary of the perspective planes' sampling)
                iso = small_parts(d, LONE)
                iso_px = int(iso.sum())
                d &= ~iso
            elif not os.environ.get("C1_NO_RESAMPLE"):  # (M211: the same rule on the pixels of a RESAMPLED draw -- scaled or turned:
                # the fire, the sparkles, the holes; canary C1_NO_RESAMPLE=1)
                rs = resampled_area(prims, sh.rec.tex, owner)
                if rs.any():
                    iso = small_parts(d, LONE) & rs
                    iso_px = int(iso.sum())
                    d &= ~iso
                    isolated_ok = True
            share = d.mean()
            vis = pim.copy()
            vis[d] = (255, 0, 255)
            Image.fromarray(np.concatenate([ref[..., :3], pim, vis], 0)).save(os.path.join(out, "diff_%06d.png" % t))
            line += ": %d pixels differ (%.3f%%)%s" % (d.sum(), 100 * share, " (windows masked %s, %d px)" % (windows, mask.sum()) if windows else "")
            if names:
                line += " (known: %s, %d px)" % (" ".join(sorted(names)), known_px)
            if isolated_ok:
                line += " (lone sampling pixels %d)" % iso_px
            if d.any():
                ys, xs = np.nonzero(d)
                line += " box %d,%d-%d,%d" % (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
            if share > allow or not ok:
                bad += 1
                line += " FAIL"
        print(line)
    print("c1 field: %d frames, %d failing" % (len(ticks), bad))
    if canary:
        sys.exit(0 if bad else 1)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
