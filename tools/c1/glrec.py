#!/usr/bin/env python3
"""C1 (PHASE2.md, Milestone 207): a GLES 1.x recorder + reference rasteriser for the original's draw calls under unicorn.

GLRec hooks the gl* imports of an emu_core.Emu: the matrix stacks (glMatrixMode / LoadIdentity / LoadMatrixf / MultMatrixf /
Push / Pop / Translatef / Scalef / Rotatef / Orthof / Frustumf), the client arrays (glVertexPointer / TexCoordPointer /
ColorPointer, Enable / DisableClientState), glColor4f / 4ub, glBindTexture, the caps (GL_TEXTURE_2D, GL_BLEND, GL_SCISSOR_TEST,
GL_ALPHA_TEST, GL_FOG, GL_DEPTH_TEST), glBlendFunc, glScissor, glViewport, glTexEnvi / fv, glAlphaFunc, glFog*; the textures from
glGenTextures (unique names) + glTexImage2D / glTexSubImage2D (RGBA / RGB / LA / A / L in bytes, 4444 / 5551 / 565) and
glCompressedTexImage2D (ETC1). Each glDrawArrays becomes a primitive in window coordinates (640 x 384, y down) with its texture,
colours, blend, env mode, scissor, fog and depth state; raster() paints the frame (nearest texels, perspective-correct uv, the
GL blend factors, MODULATE / REPLACE / ADD / BLEND / DECAL, linear fog, the depth test). Unknown calls are counted (never silent).
"""
import os
import struct

import numpy as np
from unicorn.arm64_const import (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4,
                                 UC_ARM64_REG_S5, UC_ARM64_REG_SP)

SREG = (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5)
W, H = 640, 384
MODELVIEW, PROJECTION, TEXTURE = 0x1700, 0x1701, 0x1702
CAPS = {0xDE1: "tex", 0xBE2: "blend", 0xC11: "scissor", 0xBC0: "alpha", 0xB60: "fog", 0xB71: "depth"}
ARRAYS = {0x8074: "v", 0x8078: "t", 0x8076: "c"}
# (calls with no effect on the picture of a frame: counted, not modelled)
QUIET = {"glTexParameteri", "glTexParameterf", "glHint", "glShadeModel", "glClearColor", "glClearDepthf", "glDepthFunc",
         "glDepthMask", "glFlush", "glFinish", "glGetError", "glPixelStorei", "glDeleteTextures", "glFrontFace", "glCullFace",
         "glLineWidth", "glPointSize", "glNormalPointer", "glMaterialfv", "glLightfv", "glLightModelfv", "glGetIntegerv",
         "glGetString", "glColorMask", "glStencilFunc", "glStencilOp", "glDisableClientState", "glEnableClientState"}


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


def fbits(v):
    return struct.unpack("<f", struct.pack("<I", v & 0xFFFFFFFF))[0]


def etc1(data, w, h):
    """ETC1 (OES_compressed_ETC1_RGB8_texture) -> h x w x 4 uint8."""
    tab = [(2, 8), (5, 17), (9, 29), (13, 42), (18, 60), (24, 80), (33, 106), (47, 183)]
    out = np.zeros(((h + 3) // 4 * 4, (w + 3) // 4 * 4, 4), np.uint8)
    out[..., 3] = 255
    bw = (w + 3) // 4
    for b in range(len(data) // 8):
        by, bx = divmod(b, bw)
        if by * 4 >= out.shape[0]:
            break
        hi, lo = struct.unpack(">II", data[8 * b:8 * b + 8])
        diff, flip = hi >> 1 & 1, hi & 1
        if diff:
            r1, g1, b1 = hi >> 27 & 31, hi >> 19 & 31, hi >> 11 & 31
            dr, dg, db = [(x ^ 4) - 4 for x in (hi >> 24 & 7, hi >> 16 & 7, hi >> 8 & 7)]
            c1 = [(x << 3) | (x >> 2) for x in (r1, g1, b1)]
            c2 = [((x + d) << 3) | ((x + d) >> 2) for x, d in ((r1, dr), (g1, dg), (b1, db))]
        else:
            c1 = [(x << 4) | x for x in (hi >> 28 & 15, hi >> 20 & 15, hi >> 12 & 15)]
            c2 = [(x << 4) | x for x in (hi >> 24 & 15, hi >> 16 & 15, hi >> 8 & 15)]
        t1, t2 = tab[hi >> 5 & 7], tab[hi >> 2 & 7]
        for i in range(16):
            x, y = i >> 2, i & 3
            sub = (y >= 2) if flip else (x >= 2)
            base, t = (c2, t2) if sub else (c1, t1)
            msb, lsb = lo >> (16 + i) & 1, lo >> i & 1
            m = t[lsb] * (-1 if msb else 1)
            out[by * 4 + y, bx * 4 + x, :3] = [min(255, max(0, c + m)) for c in base]
    return out[:h, :w]


def paletted(fmt, data, w, h):
    """OES_compressed_paletted_texture level 0 -> h x w x 4 uint8 (palette first, then the indices; 4-bit: high nibble first)."""
    bits = 4 if fmt <= 0x8B94 else 8
    kind = (fmt - 0x8B90) % 5  # RGB8, RGBA8, R5G6B5, RGBA4, RGB5A1
    n, es = 1 << bits, (3, 4, 2, 2, 2)[kind]
    pal = np.zeros((n, 4), np.uint8)
    raw = data[:n * es]
    for i in range(n):
        q = raw[i * es:i * es + es]
        if len(q) < es:
            break
        if kind == 0:
            pal[i] = (q[0], q[1], q[2], 255)
        elif kind == 1:
            pal[i] = tuple(q)
        else:
            v = q[0] | q[1] << 8
            if kind == 2:
                pal[i] = ((v >> 11 & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, 255)
            elif kind == 3:
                pal[i] = ((v >> 12 & 15) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17)
            else:
                pal[i] = ((v >> 11 & 31) * 255 // 31, (v >> 6 & 31) * 255 // 31, (v >> 1 & 31) * 255 // 31, (v & 1) * 255)
    idx = np.frombuffer(data[n * es:], np.uint8)
    if bits == 4:
        idx = np.stack([idx >> 4, idx & 15], -1).reshape(-1)
    idx = np.pad(idx[:w * h], (0, max(0, w * h - len(idx))))
    return pal[idx].reshape(h, w, 4)


class GLRec:
    def __init__(self, e):
        self.e = e
        self.tex = {}      # name -> h x w x 4 uint8
        self.next_name = 1000
        self.bound = 0
        self.unknown = {}
        self.calls = {}
        self.recording = False
        self.debug = bool(__import__("os").environ.get("C1_DEBUG"))
        self.reset_state()
        for name in set(e.imports.values()):
            if name.startswith("gl"):
                e.hooks[name] = self._mk(name, e.hooks.get(name))

    def reset_frame(self):
        """A new frame: its primitives (the GL state carries over, as in GL)."""
        self.prims = []
        self.windows = []
        self.texts = []  # (C1, M211: the original's text draws' boxes -- field_frame.py's text mask)
        self.clears = []

    def reset_state(self):
        I = np.eye(4, dtype=np.float64)
        self.mode = MODELVIEW
        self.stack = {MODELVIEW: [I.copy()], PROJECTION: [I.copy()], TEXTURE: [I.copy()]}
        self.caps = {"tex": False, "blend": False, "scissor": False, "alpha": False, "fog": False, "depth": False}
        self.arrays = {"v": False, "t": False, "c": False}
        self.ptr = {}
        self.color = (1.0, 1.0, 1.0, 1.0)
        self.blendf = (1, 0)
        self.scissor = (0, 0, W, H)
        self.viewport = (0, 0, W, H)
        self.env = 0x2100  # GL_MODULATE
        self.env_color = (0.0, 0.0, 0.0, 0.0)
        self.alpha_ref = (0x207, 0.0)  # GL_ALWAYS
        self.fog = {"mode": 0x2601, "start": 0.0, "end": 1.0, "density": 1.0, "color": (0, 0, 0, 0)}
        self.prims = []
        self.clears = []

    # -- argument helpers
    def f(self, i):
        return fbits(self.e.uc.reg_read(SREG[i]))

    def a(self, i):
        return self.e.arg(i)

    def stack_arg(self, k):
        sp = self.e.uc.reg_read(UC_ARM64_REG_SP)
        return struct.unpack("<Q", bytes(self.e.uc.mem_read(sp + 8 * k, 8)))[0]

    def mat(self, p):
        return np.array(struct.unpack("<16f", bytes(self.e.uc.mem_read(p, 64))), np.float64).reshape(4, 4).T

    def top(self):
        return self.stack[self.mode][-1]

    def mult(self, m):
        self.stack[self.mode][-1] = self.top() @ m

    def _mk(self, name, old):
        def h(emu):
            self.calls[name] = self.calls.get(name, 0) + 1
            r = self.on(name)
            if r is not None:
                return r
            return old(emu) if old else 0
        return h

    # -- the calls
    def on(self, n):
        a = self.a
        if n == "glGenTextures":
            for k in range(a(0)):
                self.e.w32(a(1) + 4 * k, self.next_name)
                self.next_name += 1
            return 0
        if n == "glBindTexture" or n == "_bind":
            self.bound = a(1) & 0xFFFFFFFF
            return 0
        if n in ("glTexImage2D", "glTexSubImage2D"):
            self.teximage(n)
            return 0
        if n == "glCompressedTexImage2D":
            fmt, w, h, size, p = a(2) & 0xFFFFFFFF, a(3), a(4), a(6), a(7)
            if a(1) == 0:
                if fmt == 0x8D64 and p:
                    self.tex[self.bound] = etc1(bytes(self.e.uc.mem_read(p, size)), w, h)
                elif 0x8B90 <= fmt <= 0x8B99 and p:
                    self.tex[self.bound] = paletted(fmt, bytes(self.e.uc.mem_read(p, size)), w, h)
                else:
                    self.unknown["compressed %#x" % fmt] = self.unknown.get("compressed %#x" % fmt, 0) + 1
            return 0
        if n == "glMatrixMode":
            self.mode = a(0) & 0xFFFFFFFF
        elif n == "glLoadIdentity":
            self.stack[self.mode][-1] = np.eye(4)
        elif n == "glLoadMatrixf":
            self.stack[self.mode][-1] = self.mat(a(0))
        elif n == "glMultMatrixf":
            self.mult(self.mat(a(0)))
        elif n == "glPushMatrix":
            self.stack[self.mode].append(self.top().copy())
        elif n == "glPopMatrix":
            if len(self.stack[self.mode]) > 1:
                self.stack[self.mode].pop()
        elif n == "glTranslatef":
            m = np.eye(4)
            m[:3, 3] = [self.f(0), self.f(1), self.f(2)]
            self.mult(m)
        elif n == "glScalef":
            self.mult(np.diag([self.f(0), self.f(1), self.f(2), 1.0]))
        elif n == "glRotatef":
            ang, x, y, z = np.radians(self.f(0)), self.f(1), self.f(2), self.f(3)
            v = np.array([x, y, z])
            v = v / (np.linalg.norm(v) or 1.0)
            c, s = np.cos(ang), np.sin(ang)
            K = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
            m = np.eye(4)
            m[:3, :3] = c * np.eye(3) + s * K + (1 - c) * np.outer(v, v)
            self.mult(m)
        elif n in ("glOrthof", "glFrustumf"):
            l, r, b, t, nn, ff = [self.f(i) for i in range(6)]
            m = np.zeros((4, 4))
            if n == "glOrthof":
                m[0, 0], m[1, 1], m[2, 2], m[3, 3] = 2 / (r - l), 2 / (t - b), -2 / (ff - nn), 1
                m[0, 3], m[1, 3], m[2, 3] = -(r + l) / (r - l), -(t + b) / (t - b), -(ff + nn) / (ff - nn)
            else:
                m[0, 0], m[1, 1] = 2 * nn / (r - l), 2 * nn / (t - b)
                m[0, 2], m[1, 2], m[2, 2], m[3, 2] = (r + l) / (r - l), (t + b) / (t - b), -(ff + nn) / (ff - nn), -1
                m[2, 3] = -2 * ff * nn / (ff - nn)
            self.mult(m)
        elif n in ("glEnable", "glDisable"):
            c = CAPS.get(a(0) & 0xFFFFFFFF)
            if c:
                self.caps[c] = n == "glEnable"
        elif n in ("glEnableClientState", "glDisableClientState"):
            c = ARRAYS.get(a(0) & 0xFFFFFFFF)
            if c:
                self.arrays[c] = n == "glEnableClientState"
        elif n in ("glVertexPointer", "glTexCoordPointer", "glColorPointer"):
            self.ptr[n[2].lower()] = (a(0), a(1) & 0xFFFFFFFF, a(2), a(3))
        elif n == "glColor4f":
            self.color = tuple(self.f(i) for i in range(4))
        elif n == "glColor4ub":
            self.color = tuple((a(i) & 0xFF) / 255.0 for i in range(4))
        elif n == "glBlendFunc":
            self.blendf = (a(0) & 0xFFFFFFFF, a(1) & 0xFFFFFFFF)
        elif n == "glScissor":
            self.scissor = tuple(struct.unpack("<i", struct.pack("<I", a(i) & 0xFFFFFFFF))[0] for i in range(4))
        elif n == "glViewport":
            self.viewport = tuple(struct.unpack("<i", struct.pack("<I", a(i) & 0xFFFFFFFF))[0] for i in range(4))
        elif n == "glTexEnvi":
            if a(1) & 0xFFFFFFFF == 0x2200:  # GL_TEXTURE_ENV_MODE
                self.env = a(2) & 0xFFFFFFFF
            else:
                self.unknown["glTexEnvi %#x" % (a(1) & 0xFFFFFFFF)] = 1
        elif n == "glTexEnvfv":
            if a(1) & 0xFFFFFFFF == 0x2201:  # GL_TEXTURE_ENV_COLOR
                self.env_color = struct.unpack("<4f", bytes(self.e.uc.mem_read(a(2), 16)))
        elif n == "glAlphaFunc":
            self.alpha_ref = (a(0) & 0xFFFFFFFF, self.f(0))
        elif n in ("glFogf", "glFogx", "glFogi"):
            pn = a(0) & 0xFFFFFFFF
            v = self.f(0) if n == "glFogf" else float(a(1))
            key = {0xB65: "mode", 0xB63: "start", 0xB64: "end", 0xB62: "density"}.get(pn)
            if key:
                self.fog[key] = int(v) if key == "mode" and n != "glFogf" else v
                if key == "mode":
                    self.fog["mode"] = int(self.fog["mode"])
        elif n == "glFogfv":
            if a(0) & 0xFFFFFFFF == 0xB66:
                self.fog["color"] = struct.unpack("<4f", bytes(self.e.uc.mem_read(a(1), 16)))
        elif n == "glClear":
            self.clears.append((a(0) & 0xFFFFFFFF, len(self.prims)))
        elif n == "glDrawArrays":
            if self.recording:
                self.draw(a(0) & 0xFFFFFFFF, a(1), a(2))
        elif n == "glDrawElements":
            pass  # (the Android window frames' element primitives: their rectangles come from GameClass::DrawWindow, field_frame.py)
        elif n not in QUIET:
            self.unknown[n] = self.unknown.get(n, 0) + 1
        return None

    def teximage(self, n):
        a = self.a
        if n == "glTexImage2D":
            lvl, w, h, fmt, typ, p, x0, y0 = a(1), a(3), a(4), a(6) & 0xFFFFFFFF, a(7) & 0xFFFFFFFF, self.stack_arg(0), 0, 0
        else:
            lvl, x0, y0, w, h, fmt, typ, p = a(1), a(2), a(3), a(4), a(5), a(6) & 0xFFFFFFFF, a(7) & 0xFFFFFFFF, self.stack_arg(0)
        if lvl != 0:
            return
        if n == "glTexImage2D" or self.bound not in self.tex:
            if n == "glTexImage2D":
                self.tex[self.bound] = np.zeros((h, w, 4), np.uint8)
            else:
                return
        if not p or not w or not h:
            return
        img = None
        if typ == 0x1401:
            ch = {0x1908: 4, 0x1907: 3, 0x190A: 2, 0x1906: 1, 0x1909: 1}.get(fmt)
            if ch is None:
                self.unknown["teximage fmt %#x" % fmt] = 1
                return
            raw = np.frombuffer(bytes(self.e.uc.mem_read(p, w * h * ch)), np.uint8).reshape(h, w, ch)
            img = np.zeros((h, w, 4), np.uint8)
            if ch >= 3:
                img[..., :ch] = raw
                if ch == 3:
                    img[..., 3] = 255
            elif fmt == 0x190A:
                img[..., :3] = raw[..., :1]
                img[..., 3] = raw[..., 1]
            elif fmt == 0x1906:
                img[..., :3] = 255
                img[..., 3] = raw[..., 0]
            else:
                img[..., :3] = raw[..., :1]
                img[..., 3] = 255
        elif typ in (0x8033, 0x8034, 0x8363):
            v = np.frombuffer(bytes(self.e.uc.mem_read(p, w * h * 2)), "<u2").reshape(h, w).astype(np.uint32)
            img = np.zeros((h, w, 4), np.uint8)
            if typ == 0x8033:
                for i, s in enumerate((12, 8, 4, 0)):
                    img[..., i] = (v >> s & 15) * 17
            elif typ == 0x8034:
                for i, s in enumerate((11, 6, 1)):
                    img[..., i] = (v >> s & 31) * 255 // 31
                img[..., 3] = (v & 1) * 255
            else:
                img[..., 0] = (v >> 11 & 31) * 255 // 31
                img[..., 1] = (v >> 5 & 63) * 255 // 63
                img[..., 2] = (v & 31) * 255 // 31
                img[..., 3] = 255
        else:
            self.unknown["teximage type %#x" % typ] = 1
            return
        t = self.tex[self.bound]
        hh, ww = min(h, t.shape[0] - y0), min(w, t.shape[1] - x0)
        if hh > 0 and ww > 0:
            t[y0:y0 + hh, x0:x0 + ww] = img[:hh, :ww]

    def read_array(self, key, first, count, default):
        if not self.arrays[key] or key not in self.ptr:
            return None
        size, typ, stride, p = self.ptr[key]
        es = {0x1406: 4, 0x1401: 1, 0x1402: 2, 0x140C: 4}.get(typ, 4)
        stride = stride or size * es
        raw = bytes(self.e.uc.mem_read(p + first * stride, (count - 1) * stride + size * es))
        out = []
        for i in range(count):
            q = raw[i * stride:i * stride + size * es]
            if typ == 0x1406:
                v = list(struct.unpack("<%df" % size, q))
            elif typ == 0x1401:
                v = [x / 255.0 for x in q]
            elif typ == 0x1402:
                v = list(struct.unpack("<%dh" % size, q))
            else:
                v = [x / 65536.0 for x in struct.unpack("<%di" % size, q)]
            out.append(v + default[len(v):])
        return np.array(out, np.float64)

    def draw(self, mode, first, count):
        if count <= 0:
            return
        v = self.read_array("v", first, count, [0.0, 0.0, 0.0, 1.0])
        if v is None:
            self.unknown["draw without vertices"] = self.unknown.get("draw without vertices", 0) + 1
            return
        t = self.read_array("t", first, count, [0.0, 0.0, 0.0, 1.0]) if self.caps["tex"] else None
        c = self.read_array("c", first, count, [0.0, 0.0, 0.0, 1.0])
        mv, pr = self.stack[MODELVIEW][-1], self.stack[PROJECTION][-1]
        eye = (mv @ v.T).T
        clip = (pr @ eye.T).T
        vx, vy, vw, vh = self.viewport
        wq = clip[:, 3]
        ndc = clip[:, :3] / np.where(np.abs(wq) < 1e-12, 1e-12, wq)[:, None]
        sx = vx + (ndc[:, 0] + 1) * 0.5 * vw
        sy = H - (vy + (ndc[:, 1] + 1) * 0.5 * vh)
        if t is not None:
            t = (self.stack[TEXTURE][-1] @ t.T).T
        if self.debug and len(self.prims) < 3:
            print("DBG draw mode", mode, "v", v[:4].tolist(), "\nMV", mv.round(3).tolist(), "\nPR", pr.round(4).tolist(), "vp", self.viewport)
        self.prims.append({
            "mode": mode, "x": sx, "y": sy, "z": ndc[:, 2], "w": wq, "eyez": -eye[:, 2],
            "uv": None if t is None else t[:, :2], "col": c[:, :4] if c is not None else None, "color": self.color,
            "tex": self.bound if self.caps["tex"] else None, "blend": self.blendf if self.caps["blend"] else None,
            "env": self.env, "env_color": self.env_color, "scissor": self.scissor if self.caps["scissor"] else None,
            "alpha": self.alpha_ref if self.caps["alpha"] else None, "fog": dict(self.fog) if self.caps["fog"] else None,
            "depth": self.caps["depth"],
        })


def triangles(p):
    n, m = len(p["x"]), p["mode"]
    if m == 4:  # GL_TRIANGLES
        return [(i, i + 1, i + 2) for i in range(0, n - 2, 3)]
    if m == 5:  # GL_TRIANGLE_STRIP
        return [(i, i + 1, i + 2) if i % 2 == 0 else (i + 1, i, i + 2) for i in range(n - 2)]
    if m == 6:  # GL_TRIANGLE_FAN
        return [(0, i, i + 1) for i in range(1, n - 1)]
    return []


def blend_factor(f, src, dst):
    sa, da = src[..., 3:4], dst[..., 3:4]
    return {0: 0.0, 1: 1.0, 0x302: sa, 0x303: 1 - sa, 0x300: src[..., :4], 0x301: 1 - src[..., :4], 0x306: dst[..., :4],
            0x307: 1 - dst[..., :4], 0x304: da, 0x305: 1 - da}.get(f, None)


def raster(prims, textures, clear=(0, 0, 0, 1)):
    """The reference picture (H x W x 4 float, 0..1) + the per-pixel id of the last primitive drawn there (-1: none)."""
    img = np.zeros((H, W, 4), np.float64)
    img[...] = clear
    depth = np.full((H, W), np.inf)
    owner = np.full((H, W), -1, np.int32)
    unsupported = {}
    for pid, p in enumerate(prims):
        tex = textures.get(p["tex"]) if p["tex"] is not None else None
        if p["tex"] is not None and tex is None:
            unsupported["no texture %s" % p["tex"]] = unsupported.get("no texture %s" % p["tex"], 0) + 1
            continue
        for (i0, i1, i2) in triangles(p):
            xs, ys = p["x"][[i0, i1, i2]], p["y"][[i0, i1, i2]]
            if np.any(p["w"][[i0, i1, i2]] <= 0):
                continue
            x0, x1 = max(0, int(np.floor(xs.min()))), min(W, int(np.ceil(xs.max())) + 1)
            y0, y1 = max(0, int(np.floor(ys.min()))), min(H, int(np.ceil(ys.max())) + 1)
            if p["scissor"]:
                sx, sy, sw, sh = p["scissor"]
                x0, x1 = max(x0, sx), min(x1, sx + sw)
                y0, y1 = max(y0, H - (sy + sh)), min(y1, H - sy)
            if x0 >= x1 or y0 >= y1:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
            d = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
            if abs(d) < 1e-9:
                continue
            b0 = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / d
            b1 = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / d
            b2 = 1 - b0 - b1
            # the fill rule (GL's: a pixel centre on an edge two triangles share is drawn once): an edge's own zero counts only
            # for a "top-left" edge of the triangle (sign-normalised; tools/c1/glrec.py's self-test: a split quad, no seam)
            v = [(xs[0], ys[0]), (xs[1], ys[1]), (xs[2], ys[2])]
            sg = 1.0 if d > 0 else -1.0

            def keep(bv, a, b):
                dx, dy = (v[b][0] - v[a][0]) * sg, (v[b][1] - v[a][1]) * sg
                tl = dy > 0 or (dy == 0 and dx < 0)
                return (bv > 1e-9) | ((np.abs(bv) <= 1e-9) & tl)
            inside = keep(b0, 1, 2) & keep(b1, 2, 0) & keep(b2, 0, 1)
            if not inside.any():
                continue
            iw = 1.0 / p["w"][[i0, i1, i2]]
            pw = b0 * iw[0] + b1 * iw[1] + b2 * iw[2]
            bb = [b0 * iw[0] / pw, b1 * iw[1] / pw, b2 * iw[2] / pw]
            if p["col"] is not None:
                c = sum(bb[k][..., None] * p["col"][[i0, i1, i2][k]] for k in range(3))
            else:
                c = np.broadcast_to(np.array(p["color"], np.float64), gx.shape + (4,)).copy()
            if tex is not None:
                uv = sum(bb[k][..., None] * p["uv"][[i0, i1, i2][k]] for k in range(3))
                th, tw = tex.shape[:2]
                tx = np.floor(uv[..., 0] * tw).astype(np.int64)
                ty = np.floor(uv[..., 1] * th).astype(np.int64)
                tx, ty = np.clip(tx, 0, tw - 1), np.clip(ty, 0, th - 1)
                tc = tex[ty, tx].astype(np.float64) / 255.0
                env = p["env"]
                if env == 0x1E01:  # REPLACE
                    c = tc
                elif env == 0x104:  # ADD
                    c = np.concatenate([np.minimum(1, c[..., :3] + tc[..., :3]), c[..., 3:] * tc[..., 3:]], -1)
                elif env == 0x0BE2:  # BLEND
                    ec = np.array(p["env_color"][:3])
                    c = np.concatenate([c[..., :3] * (1 - tc[..., :3]) + ec * tc[..., :3], c[..., 3:] * tc[..., 3:]], -1)
                elif env == 0x2101:  # DECAL
                    c = np.concatenate([c[..., :3] * (1 - tc[..., 3:]) + tc[..., :3] * tc[..., 3:], c[..., 3:]], -1)
                else:  # MODULATE (and anything else, counted)
                    if env != 0x2100:
                        unsupported["env %#x" % env] = unsupported.get("env %#x" % env, 0) + 1
                    c = c * tc
            if p["fog"]:
                fz = sum(bb[k] * p["eyez"][[i0, i1, i2][k]] for k in range(3))
                fg = p["fog"]
                if fg["mode"] == 0x2601:
                    fk = np.clip((fg["end"] - fz) / ((fg["end"] - fg["start"]) or 1e-9), 0, 1)
                else:
                    fk = np.clip(np.exp(-(fg["density"] * fz) ** (2 if fg["mode"] == 0x801 else 1)), 0, 1)
                c = np.concatenate([c[..., :3] * fk[..., None] + np.array(fg["color"][:3]) * (1 - fk[..., None]), c[..., 3:]], -1)
            if p["alpha"]:
                fn, ref = p["alpha"]
                keep = {0x204: c[..., 3] > ref, 0x206: c[..., 3] >= ref, 0x201: c[..., 3] < ref, 0x203: c[..., 3] <= ref,
                        0x202: c[..., 3] == ref, 0x205: c[..., 3] != ref, 0x200: np.zeros(c.shape[:2], bool)}.get(fn)
                if keep is not None:
                    inside &= keep
            if p["depth"]:
                z = sum(bb[k] * p["z"][[i0, i1, i2][k]] for k in range(3))
                inside &= z <= depth[y0:y1, x0:x1]
                depth[y0:y1, x0:x1] = np.where(inside, z, depth[y0:y1, x0:x1])
            dst = img[y0:y1, x0:x1]
            if p["blend"]:
                sf, df = blend_factor(p["blend"][0], c, dst), blend_factor(p["blend"][1], c, dst)
                if sf is None or df is None:
                    unsupported["blend %s" % (p["blend"],)] = 1
                    sf, df = c[..., 3:4], 1 - c[..., 3:4]
                out = np.clip(c * sf + dst * df, 0, 1)
            else:
                out = c
            dst[inside] = out[inside]
            owner[y0:y1, x0:x1][inside] = pid
    return img, owner, unsupported


def _selftest():
    """A quad split along its diagonal (a strip and the same quad the other way round): every pixel once, none twice."""
    for xs in ([10.0, 50.0, 10.0, 50.0], [10.0, 50.0, 10.0, 50.0][::-1]):
        ys = [10.0, 10.0, 50.0, 50.0] if xs[0] == 10.0 else [50.0, 50.0, 10.0, 10.0]
        p = {"mode": 5, "x": np.array(xs), "y": np.array(ys), "z": np.zeros(4), "w": np.ones(4), "eyez": np.zeros(4), "uv": None,
             "col": None, "color": (0.5, 0.5, 0.5, 0.5), "tex": None, "blend": (0x302, 1), "env": 0x2100, "env_color": (0, 0, 0, 0),
             "scissor": None, "alpha": None, "fog": None, "depth": False}
        img, own, _ = raster([p], {}, clear=(0, 0, 0, 1))
        vals = np.unique(np.round(img[10:50, 10:50, 0], 3))
        assert list(vals) == [0.25], vals
        assert (own >= 0).sum() == 40 * 40, (own >= 0).sum()
    return True


if __name__ == "__main__":
    print("glrec self-test:", _selftest())
