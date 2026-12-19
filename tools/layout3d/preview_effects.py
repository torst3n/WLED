#!/usr/bin/env python3
"""Render the layout3d effects to animated GIFs on the real tree coordinates.

This is a Python port of the effect *math* of usermods/layout3d/fx_3d.cpp, fx_xmas.cpp, fx_calm.cpp and fx_rainbow.cpp
(not the C++ itself). Keep both in sync when changing formulas. Noise (perlin8) and the random
number generator differ from the firmware, everything else uses the same formulas and units.

Usage:  python3 preview_effects.py [--layout layouts/grosser-baum/layout3d.json]
                                   [--out /mnt/project-files/wled-3d-preview/] [effect ...]
Needs numpy and pillow.
"""
import argparse
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

# ----------------------------------------------------------------------------------------------
# layout
# ----------------------------------------------------------------------------------------------


class Tree:
    def __init__(self, path):
        d = json.load(open(path))
        xyz = np.array(d["xyz"], dtype=float).reshape(-1, 3)
        self.n = len(xyz)
        self.x, self.y, self.z = xyz[:, 0], xyz[:, 1], xyz[:, 2]
        self.h = self.y.copy()
        dx, dz = self.x - 128.0, self.z - 128.0
        ang = np.arctan2(dx, dz) % (2 * np.pi)
        self.a = np.round(ang * 256.0 / (2 * np.pi)).astype(int) & 0xFF
        rr = np.hypot(dx, dz)
        self.r = np.clip(np.round(rr * 255.0 / max(rr.max(), 1.0)), 0, 255)
        self.idx = np.arange(self.n)


# ----------------------------------------------------------------------------------------------
# helpers (match fx_common.h)
# ----------------------------------------------------------------------------------------------

def hash32(x):
    x = np.asarray(x).astype(np.uint64) & 0xFFFFFFFF
    x ^= x >> 16
    x = (x * 0x7FEB352D) & 0xFFFFFFFF
    x ^= x >> 15
    x = (x * 0x846CA68B) & 0xFFFFFFFF
    x ^= x >> 16
    return x


def clamp01(v):
    return np.clip(v, 0.0, 1.0)


def ang_diff(a, b):
    d = (np.asarray(a).astype(int) - np.asarray(b).astype(int)) & 0xFF
    return np.where(d > 128, 256 - d, d)


def to_u8(v):
    return np.clip(np.floor(np.asarray(v, dtype=float) + 0.5), 0, 255)


# gradient palettes (WLED id -> list of (pos 0..255, r, g, b)); FastLED palettes as 16 entries
GRAD = {
    31: [(0, 226, 6, 12), (94, 26, 96, 78), (132, 130, 189, 94), (255, 177, 3, 9)],   # Jul
    48: [(0, 184, 4, 0), (60, 184, 4, 0), (65, 144, 44, 2), (125, 144, 44, 2), (130, 4, 96, 2), (190, 4, 96, 2),
         (195, 7, 7, 88), (255, 7, 7, 88)],                                            # C9
    50: [(0, 1, 5, 45), (64, 0, 200, 23), (128, 0, 255, 0), (170, 0, 243, 45), (200, 0, 135, 7), (255, 1, 5, 45)],  # Aurora
}


def _fastled(cols):
    return [(i * 255 // 15, *c) for i, c in enumerate(cols)] + []


GRAD[0] = GRAD[6] = _fastled([(0x55, 0, 0xAB), (0x84, 0, 0x7C), (0xB5, 0, 0x4B), (0xE5, 0, 0x1B), (0xE8, 0x17, 0), (0xB8, 0x47, 0),
                              (0xAB, 0x77, 0), (0xAB, 0xAB, 0), (0xAB, 0x55, 0), (0xDD, 0x22, 0), (0xF2, 0, 0x0E), (0xC2, 0, 0x3E),
                              (0x8F, 0, 0x71), (0x5F, 0, 0xA1), (0x2F, 0, 0xD0), (0, 0x07, 0xF9)])
GRAD[7] = _fastled([(0, 0, 255), (0, 0, 139), (0, 0, 139), (0, 0, 139), (0, 0, 139), (0, 0, 139), (0, 0, 139), (0, 0, 139),
                    (0, 0, 255), (0, 0, 139), (135, 206, 235), (135, 206, 235), (173, 216, 230), (255, 255, 255),
                    (173, 216, 230), (135, 206, 235)])
GRAD[9] = _fastled([(25, 25, 112), (0, 0, 139), (25, 25, 112), (0, 0, 128), (0, 0, 139), (0, 0, 205), (46, 139, 87), (0, 128, 128),
                    (95, 158, 160), (0, 0, 255), (0, 139, 139), (100, 149, 237), (127, 255, 212), (46, 139, 87), (0, 255, 255),
                    (135, 206, 250)])
GRAD[10] = _fastled([(0, 100, 0), (0, 100, 0), (85, 107, 47), (0, 100, 0), (0, 100, 0), (34, 139, 34), (107, 142, 35), (34, 139, 34),
                     (0, 128, 0), (46, 139, 87), (50, 205, 50), (34, 139, 34), (144, 238, 144), (34, 139, 34), (0, 100, 0), (0, 128, 0)])


def _hsv(h):
    h = h % 1.0
    i = int(h * 6)
    f = h * 6 - i
    q, t = 1 - f, f
    return [(1, t, 0), (q, 1, 0), (0, 1, t), (0, q, 1), (t, 0, 1), (1, 0, q)][i % 6]


GRAD[11] = _fastled([tuple(int(255 * c) for c in _hsv(i / 16)) for i in range(16)])

_PAL_CACHE = {}


def palette_table(pid):
    if pid not in _PAL_CACHE:
        g = GRAD[pid]
        pos = [p[0] for p in g]
        tab = np.zeros((256, 3))
        for c in range(3):
            tab[:, c] = np.interp(np.arange(256), pos + [256], [p[c + 1] for p in g] + [g[0][c + 1]])
        _PAL_CACHE[pid] = tab / 255.0
    return _PAL_CACHE[pid]


def pal_col(pid, idx, bri=255):
    """Palette colour (n,3) floats 0..1 for index array (wraps like uint8) scaled by bri/255."""
    tab = palette_table(pid)
    idx = np.asarray(idx).astype(np.int64) & 0xFF
    return tab[idx] * (np.asarray(bri, dtype=float) / 255.0)[..., None]


def col(r, g, b):
    return np.array([r, g, b], dtype=float) / 255.0


COOL_WHITE, WARM_WHITE, GOLD = col(205, 225, 255), col(255, 200, 120), col(255, 165, 30)


def scaled(c, b):
    return np.asarray(c)[None, :] * (to_u8(np.asarray(b) * 255.0) / 255.0)[:, None]


# 3D gradient noise standing in for perlin8 (0..255, centred on 128, lattice 256 units)
_rng_perm = np.random.default_rng(12345)
_PERM = np.concatenate([_rng_perm.permutation(256)] * 2)
_GRADS = np.array([(1, 1, 0), (-1, 1, 0), (1, -1, 0), (-1, -1, 0), (1, 0, 1), (-1, 0, 1), (1, 0, -1), (-1, 0, -1),
                   (0, 1, 1), (0, -1, 1), (0, 1, -1), (0, -1, -1)], dtype=float)


def perlin8(x, y, z):
    x, y, z = (np.asarray(v, dtype=float) / 256.0 for v in (x, y, z))
    xi, yi, zi = np.floor(x).astype(int), np.floor(y).astype(int), np.floor(z).astype(int)
    xf, yf, zf = x - xi, y - yi, z - zi
    xi, yi, zi = xi & 255, yi & 255, zi & 255
    fade = lambda t: t * t * t * (t * (t * 6 - 15) + 10)
    u, v, w = fade(xf), fade(yf), fade(zf)

    def g(ix, iy, iz, dx, dy, dz):
        h = _PERM[_PERM[_PERM[ix & 255] + (iy & 255)] + (iz & 255)] % 12
        gr = _GRADS[h]
        return gr[..., 0] * dx + gr[..., 1] * dy + gr[..., 2] * dz

    n = 0
    for cx in (0, 1):
        for cy in (0, 1):
            for cz in (0, 1):
                wgt = (u if cx else 1 - u) * (v if cy else 1 - v) * (w if cz else 1 - w)
                n = n + wgt * g(xi + cx, yi + cy, zi + cz, xf - cx, yf - cy, zf - cz)
    return np.clip(np.floor(128 + n * 150), 0, 255)


# ----------------------------------------------------------------------------------------------
# effects
# ----------------------------------------------------------------------------------------------

class Fx:
    name = ""
    defaults = {}
    seconds = 3.0      # GIF length
    warmup = 0.0       # simulated seconds before recording (real time, not scaled)
    fps = None         # GIF frame rate override (default: render_effect argument)
    sheet_at = None    # second of the contact sheet frame (default: middle)

    def __init__(self, tree, rng, **over):
        self.tree, self.rng = tree, rng
        self.p = dict(self.defaults)
        self.p.update(over)
        self.t = 0.0
        self.dt = 0.0
        self.call = 0
        self.init()

    def init(self):
        pass

    def frame(self, real_dt):
        self.dt = real_dt * (self.p["sx"] + 1) / 128.0
        self.t += self.dt
        out = self.render()
        self.call += 1
        return out

    def rand_disc(self, radius):
        a, r = self.rng.uniform(0, 2 * np.pi), radius * math.sqrt(self.rng.uniform())
        return r * math.sin(a), r * math.cos(a)


class Planes(Fx):
    name = "3D Ebenen"
    defaults = dict(sx=90, ix=60, c1=40, o1=0, o2=0, o3=0, pal=6)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        w = 4.0 + p["ix"] * 0.3
        pos = 127.5 + 120 * math.sin(t * 0.6)
        ca, sa = math.cos(t * 0.8), math.sin(t * 0.8)
        if p["o3"]:
            coord = (T.x - 128) * ca + (T.z - 128) * sa
            d = coord
        elif p["o1"]:
            coord = T.x
            d = coord - pos
        elif p["o2"]:
            coord = T.z
            d = coord - pos
        else:
            coord = T.h
            d = coord - pos
        a = clamp01(1 - np.abs(d) / w)
        idx = np.trunc(t * p["c1"] * 0.3 + coord * 0.5).astype(int)
        return pal_col(p["pal"], idx, to_u8(a * a * 255)) * (a > 0)[:, None]


class Sphere(Fx):
    name = "3D Kugel"
    defaults = dict(sx=80, ix=100, c1=60, pal=11)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        cx, cy, cz = 128 + 45 * math.sin(t * 0.7), 120 + 80 * math.sin(t * 1.1 + 1), 128 + 45 * math.cos(t * 0.9)
        R = (25 + p["ix"] * 0.35) * (1 + 0.3 * math.sin(t * 2))
        w = 6 + p["c1"] * 0.12
        dist = np.sqrt((T.x - cx) ** 2 + (T.y - cy) ** 2 + (T.z - cz) ** 2)
        a = clamp01(1 - np.abs(dist - R) / w)
        return pal_col(p["pal"], np.trunc(t * 15 + dist), to_u8(a * a * 255)) * (a > 0)[:, None]


class FairyDust(Fx):
    name = "3D Feenstaub"
    defaults = dict(sx=90, ix=128, c1=64, o1=0, pal=31)
    seconds = 4.0

    def init(self):
        self.buf = np.zeros((self.tree.n, 3))

    def render(self):
        T, p, t = self.tree, self.p, self.t
        interval = 2.0 + p["ix"] * 0.0625
        band = 4.0 + p["c1"] * 0.1
        dist = np.hypot(T.x - 128, T.z - 128)
        surf = 127.5 * (1 + np.sin(dist / interval + t * 3.0))
        lit = np.abs(T.h - surf) <= band
        hue = int(t * 12) & 0xFF
        c = pal_col(p["pal"], (hue + (T.x.astype(int) * 3 + T.z.astype(int) * 7) // 9) & 0xFF)
        if p["o1"]:
            self.buf = self.buf * (1 - 40 / 256.0)
            self.buf[lit] = c[lit]
            return self.buf.copy()
        return c * lit[:, None]


class Rain(Fx):
    name = "3D Regen"
    defaults = dict(sx=110, ix=140, c1=120, pal=9)
    MAXN, TAIL = 24, 50.0

    def init(self):
        n = self.MAXN
        self.y, self.v = np.zeros(n), np.zeros(n)
        self.x, self.z = np.zeros(n), np.zeros(n)
        self.hue, self.on = np.zeros(n, int), np.zeros(n, bool)

    def render(self):
        T, p = self.tree, self.p
        active = 4 + p["ix"] * 20 // 255
        rh = 10.0 + p["c1"] * 0.05
        for k in range(active):
            if self.on[k] and self.y[k] > -self.TAIL:
                self.y[k] -= self.v[k] * self.dt
                continue
            dx, dz = self.rand_disc(85)
            self.x[k], self.z[k] = int(dx), int(dz)
            self.y[k] = self.rng.uniform(0, 300) if (self.call == 0 and not self.on[k]) else 255 + self.rng.uniform(0, 80)
            self.v[k] = self.rng.uniform(150, 250)
            self.hue[k] = self.rng.integers(0, 256)
            self.on[k] = True
        best = np.zeros(T.n)
        hue = np.zeros(T.n, int)
        for k in range(active):
            dx, dz = T.x - 128 - self.x[k], T.z - 128 - self.z[k]
            dh2 = dx * dx + dz * dz
            dy = T.h - self.y[k]
            ok = (dh2 < rh * rh) & (dy >= -rh) & (dy <= self.TAIL)
            b = np.where(dy <= 0, 1.0, 1 - dy / self.TAIL)
            b = b * b * (1 - dh2 / (rh * rh))
            upd = ok & (b > best)
            best = np.where(upd, b, best)
            hue = np.where(upd, self.hue[k] + (T.h.astype(int) >> 2), hue)
        return pal_col(p["pal"], hue, to_u8(best * 255)) * (best > 0.02)[:, None]


class Fog(Fx):
    name = "3D Nebel"
    defaults = dict(sx=60, ix=128, c1=64, pal=7)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        sc16 = 24 + p["c1"] // 4
        nx = np.floor(T.x * sc16 / 16)
        ny = np.floor(T.y * sc16 / 16) - int(t * 30)
        nz = np.floor(T.z * sc16 / 16) + int(t * 60)
        v = perlin8(nx, ny, nz)
        thr = 90.0 + p["ix"] * 0.25
        b = (v - thr) * 4.0
        return pal_col(p["pal"], v.astype(int) + int(t * 8), to_u8(b)) * (b > 0)[:, None]


class Aurora(Fx):
    name = "3D Polarlicht"
    defaults = dict(sx=50, ix=230, c1=64, pal=50)
    seconds = 4.0

    def render(self):
        T, p, t = self.tree, self.p, self.t
        c = 2 + p["c1"] // 64
        n1 = perlin8(T.x * c, T.z * c, int(t * 40))
        cv = clamp01((n1 - 100) / 80.0)
        n3 = perlin8(T.x * 2, T.z * 2, int(t * 30) + 9000)
        hc = 140 + (n3 - 128) * 0.7
        env = clamp01(1 - np.abs(T.h - hc) / 110.0)
        ray = perlin8(T.x * 12, T.z * 12, int(t * 80))
        b = cv * env * (0.5 + 0.5 * ray / 255.0) * (p["ix"] / 255.0)
        idx = (T.h // 2 + n3 // 4).astype(int) + int(t * 3)
        return pal_col(p["pal"], idx, to_u8(b * 255)) * ((cv > 0) & (env > 0))[:, None]


class Stars(Fx):
    name = "3D Sternenhimmel"
    defaults = dict(sx=70, ix=200, c1=64, pal=7)
    seconds = 4.0

    def render(self):
        T, p, t = self.tree, self.p, self.t
        hs = hash32(T.idx + 77)
        active = (hs & 0xFF) < p["ix"]
        star = (((hs >> 24) & 0x0F) < p["c1"] // 16) & (((hs >> 28) & 0x03) == 0)
        rate = 0.12 + ((hs >> 8) & 0xFF) * (0.35 / 255.0)
        phase = (t * rate * np.where(star, 0.6, 1.0) + ((hs >> 16) & 0xFF) / 255.0) % 1.0
        tri = 1 - np.abs(2 * phase - 1)
        b = np.where(star, tri * tri, tri ** 4)
        idx = ((hs >> 16) & 0xFF).astype(int)
        normal = pal_col(p["pal"], idx, to_u8(b * 200))
        sc = pal_col(p["pal"], idx, to_u8(b * 255))
        sc = sc + (np.ones(3)[None, :] - sc) * (150 / 255.0)
        out = np.where(star[:, None], sc, normal)
        return out * active[:, None]


class Fireworks(Fx):
    name = "3D Feuerwerk"
    defaults = dict(sx=128, ix=128, c1=128, pal=0)
    seconds = 6.0
    RISE, LIFE = 170.0, 2.2

    def init(self):
        self.r = [dict(phase=0, x=0, y=0, z=0, tgt=0, age=0, R=0, hue=0) for _ in range(4)]
        self.next_at = 0.3

    def render(self):
        T, p, t = self.tree, self.p, self.t
        if t >= self.next_at:
            for r in self.r:
                if r["phase"] == 0:
                    dx, dz = self.rand_disc(35)
                    r.update(x=128 + dx, z=128 + dz, y=0.0, tgt=self.rng.uniform(120, 215), age=0.0,
                             R=35 + p["c1"] * 0.25, hue=int(self.rng.integers(0, 256)), phase=1)
                    break
            self.next_at = t + self.rng.uniform(0.4, 1.6) * (3.2 - p["ix"] * (2.4 / 255))
        for r in self.r:
            if r["phase"] == 1:
                r["y"] += self.RISE * self.dt
                if r["y"] >= r["tgt"]:
                    r.update(phase=2, age=0.0)
            elif r["phase"] == 2:
                r["age"] += self.dt
                if r["age"] > self.LIFE:
                    r["phase"] = 0
        flick = int(t * 14)
        out = np.zeros((T.n, 3))
        spark = np.where((hash32(T.idx * 131 + flick) & 0xFF) > 70, 1.0, 0.15)
        for r in self.r:
            if r["phase"] == 1:
                dx, dz, dy = T.x - r["x"], T.z - r["z"], r["y"] - T.y
                ok = (dx * dx + dz * dz < 81) & (dy > -4) & (dy < 35)
                b = clamp01(1 - np.maximum(dy, 0) / 35.0)
                out += ok[:, None] * np.stack([b * 255, b * 190, b * 90], 1) / 255.0
            elif r["phase"] == 2:
                life = 1 - r["age"] / self.LIFE
                cy = r["tgt"] - 30 * r["age"] ** 2
                Rt = r["R"] * (1 - math.exp(-r["age"] * 4))
                dist = np.sqrt((T.x - r["x"]) ** 2 + (T.y - cy) ** 2 + (T.z - r["z"]) ** 2)
                w = 7 + 6 * life
                a = clamp01(1 - np.abs(dist - Rt) / w)
                b = a * life * math.sqrt(life) * spark
                out += pal_col(p["pal"], r["hue"] + np.trunc(dist * 1.5), to_u8(b * 255)) * (a > 0)[:, None]
        return np.clip(out, 0, 1)


# ---- Christmas -------------------------------------------------------------------------------

class Snowfall(Fx):
    name = "Xmas Schneefall"
    defaults = dict(sx=110, ix=200, c1=110, o1=1)
    seconds = 5.0
    MAXN = 40

    def init(self):
        n = self.MAXN
        self.f = np.zeros((n, 5))  # x y z v ph
        self.cover, self.hold = 0.0, 0.0

    def render(self):
        T, p, t = self.tree, self.p, self.t
        active = 8 + p["ix"] * (self.MAXN - 8) // 255
        rad = 8.0 + p["c1"] * 0.05
        for k in range(active):
            f = self.f[k]
            if self.call == 0 or f[3] <= 0:
                dx, dz = self.rand_disc(88)
                f[0], f[2] = 128 + dx, 128 + dz
                f[1] = self.rng.uniform(0, 300) if (f[3] <= 0 and self.call == 0) else 255 + self.rng.uniform(0, 60)
                f[3], f[4] = self.rng.uniform(25, 55), self.rng.uniform(0, 6.28)
            f[1] -= f[3] * self.dt
            f[0] += 10 * math.sin(t * 1.3 + f[4]) * self.dt
            if f[1] < -15:
                f[3] = 0
        if p["o1"]:
            if self.cover >= 70:
                self.hold += self.dt
                if self.hold > 2.5:
                    self.cover = self.hold = 0.0
            else:
                self.cover += 2.5 * self.dt
        else:
            self.cover = self.hold = 0.0
        best = np.zeros(T.n)
        for k in range(active):
            f = self.f[k]
            d2 = (T.x - f[0]) ** 2 + (T.y - f[1]) ** 2 + (T.z - f[2]) ** 2
            b = np.where(d2 < rad * rad, 1 - np.sqrt(d2) / rad, 0.0)
            best = np.maximum(best, b)
        if p["o1"] and self.cover > 0:
            c = clamp01((self.cover - T.h) / 10.0)
            g = np.where((hash32(T.idx * 7 + int(t * 12)) & 0x0F) == 0, 1.0, 0.55)
            best = np.maximum(best, c * g)
        return scaled(COOL_WHITE, best) * (best > 0.02)[:, None]


class CandyCane(Fx):
    name = "Xmas Zuckerstange"
    defaults = dict(sx=90, ix=64, c1=128, o1=0)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        n2 = 2.0 * (1 + p["ix"] // 32)
        twist = p["c1"] * (3.0 / 255.0)
        s = (T.a / 256.0 + T.h / 255.0 * twist - t * 0.12) * n2
        odd = (np.floor(s).astype(int) & 1) == 1
        return np.where(odd[:, None], col(255, 255, 255), col(255, 0, 0))


class Baubles(Fx):
    name = "Xmas Christbaumkugeln"
    defaults = dict(sx=100, ix=128, c1=128, pal=48)
    seconds = 5.0
    MAXN = 12

    def init(self):
        self.b = [dict(on=False, x=0, y=0, z=0, age=0, life=1, R=0, hue=0) for _ in range(self.MAXN)]

    def render(self):
        T, p = self.tree, self.p
        active = 2 + p["ix"] * (self.MAXN - 2) // 255
        for k in range(active):
            b = self.b[k]
            if b["on"]:
                b["age"] += self.dt
                if b["age"] < b["life"]:
                    continue
                b["on"] = False
            if self.call != 0 and self.rng.uniform() > self.dt * 3.3:
                continue
            i = int(self.rng.integers(0, T.n))
            b.update(x=T.x[i], y=T.y[i], z=T.z[i], age=0.0, life=self.rng.uniform(2.5, 5.0),
                     R=10 + p["c1"] * 0.05 + self.rng.uniform(0, 6), hue=int(self.rng.integers(0, 256)), on=True)
            if self.call == 0:
                b["age"] = self.rng.uniform(0, b["life"] * 0.6)
        best, hue = np.zeros(T.n), np.zeros(T.n, int)
        for k in range(active):
            b = self.b[k]
            if not b["on"]:
                continue
            q = b["age"] / b["life"]
            R = b["R"] * math.sqrt(min(1.0, q / 0.3))
            fade = 1.0 if q < 0.7 else min(1.0, max(0.0, (1 - q) / 0.3))
            d2 = (T.x - b["x"]) ** 2 + (T.y - b["y"]) ** 2 + (T.z - b["z"]) ** 2
            inside = d2 < R * R
            v = (1 - 0.6 * np.sqrt(d2) / max(R, 1e-6)) * fade
            upd = inside & (v > best)
            best = np.where(upd, v, best)
            hue = np.where(upd, b["hue"] + np.trunc(np.sqrt(d2) * 2.0).astype(int), hue)
        bg = col(0, 10, 2)
        lit = pal_col(p["pal"], hue, to_u8(best * 255))
        return np.clip(bg + lit * (best > 0.02)[:, None], 0, 1)


class BethlehemStar(Fx):
    name = "Xmas Stern von Bethlehem"
    defaults = dict(sx=100, ix=140, c1=80)
    seconds = 6.0
    TOP = 224.0

    def init(self):
        self.rays = [dict(born=-k * 0.8, life=self.rng.uniform(1.8, 3.2), a=int(self.rng.integers(0, 256))) for k in range(4)]
        self.star = dict(on=False, next_at=1.5)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        for r in self.rays:
            if t - r["born"] > r["life"]:
                r.update(born=t, life=self.rng.uniform(1.8, 3.2), a=int(self.rng.integers(0, 256)))
        st = self.star
        if not st["on"] and t >= st["next_at"]:
            a1 = self.rng.uniform(0, 2 * np.pi)
            a2 = a1 + self.rng.uniform(2.4, 3.9)
            s = np.array([128 + 110 * math.cos(a1), self.rng.uniform(215, 255), 128 + 110 * math.sin(a1)])
            e = np.array([128 + 100 * math.cos(a2), self.rng.uniform(60, 130), 128 + 100 * math.sin(a2)])
            d = e - s
            ln = np.linalg.norm(d)
            st.update(on=True, s=s, d=d / ln, len=ln, u=0.0, dur=1.4)
        head = None
        if st["on"]:
            st["u"] += self.dt / st["dur"]
            if st["u"] >= 1.0:
                st["on"] = False
                st["next_at"] = t + self.rng.uniform(0.6, 1.4) * (16 - p["ix"] * (13 / 255))
            head = st["s"] + st["d"] * st["len"] * st["u"]
        rest = scaled(col(20, 30, 90), np.full(T.n, p["c1"] / 255.0))
        out = rest.copy()
        pulse = 0.65 + 0.35 * math.sin(t * 2.4)
        flick = int(t * 10)
        gold_mix = int(128 + 127 * math.sin(t * 1.1)) / 255.0
        topc = WARM_WHITE * (1 - gold_mix) + GOLD * gold_mix
        top = T.h >= self.TOP
        b_top = pulse * (0.85 + 0.15 * (hash32(T.idx + flick * 31) & 0xFF) / 255.0)
        for r in self.rays:
            q = (t - r["born"]) / r["life"]
            if q < 0 or q > 1:
                continue
            L = 150.0 * min(1.0, q * 2)
            d = self.TOP - T.h
            da = ang_diff(T.a, r["a"])
            ok = (L >= 1) & (d <= L) & (da < 10) & ~top
            if L >= 1:
                b = math.sin(math.pi * q) * (1 - d / L) * (1 - da / 10.0)
                out = out + ok[:, None] * scaled(col(255, 200, 100), np.clip(b, 0, 1))
        if head is not None:
            v = np.stack([T.x, T.y, T.z], 1) - head
            along = -(v @ st["d"])
            perp2 = (v * v).sum(1) - along ** 2
            ok = (along > -8) & (along < 80) & (perp2 < 144)
            a = np.clip(np.where(along < 0, 1.0, 1 - along / 80.0), 0, 1)
            b = a * np.sqrt(a) * (1 - np.sqrt(np.maximum(perp2, 0)) / 12.0)
            out = out + ok[:, None] * scaled(COOL_WHITE, np.clip(b, 0, 1)) * (~top)[:, None]
        out[top] = scaled(topc, b_top)[top]
        return np.clip(out, 0, 1)


class Garland(Fx):
    name = "Xmas Goldgirlande"
    defaults = dict(sx=80, ix=60, c1=100, c2=110)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        nb = 1 + p["c1"] // 86
        wd = 6.0 + p["ix"] * 0.25
        u = T.a + T.h * 1.5
        best = np.zeros(T.n)
        for b in range(nb):
            c = t * 40 + b * 256.0 / nb
            d = np.abs(np.mod(u - c + 128 + 4096, 256) - 128)
            v = np.where(d < wd, 1 - d / wd, 0.0)
            best = np.maximum(best, v * np.sqrt(v))
        out = scaled(GOLD, best) * (best > 0)[:, None]
        glit = (hash32(T.idx * 7 + int(t * 20)) & 0xFF) < p["c2"]
        mix = 200 / 255.0
        tinted = out * (1 - mix) + col(255, 235, 170) * mix
        return np.where((glit & (best > 0))[:, None], tinted, out)


class Lighthouse(Fx):
    name = "Xmas Leuchtturm"
    defaults = dict(sx=90, ix=90, c1=40, o1=0, pal=10)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        theta = t * 42.0
        wid = 6.0 + p["ix"] / 6.0
        out = pal_col(p["pal"], T.h.astype(int), p["c1"])
        d = np.abs(np.mod(T.a - theta + 128 + 4096, 256) - 128)
        if p["o1"]:
            d = np.minimum(d, np.abs(np.mod(T.a - theta + 256 + 4096, 256) - 128))
        v = np.where(d < wid, 1 - d / wid, 0.0)
        return np.clip(out + scaled(WARM_WHITE, v * v) * (d < wid)[:, None], 0, 1)


class Candle(Fx):
    name = "Xmas Kerzenschein"
    defaults = dict(sx=100, ix=100, c1=110)

    def render(self):
        T, p, t = self.tree, self.p, self.t
        G, F = p["ix"] / 255.0, p["c1"] / 255.0
        n = clamp01((perlin8(T.idx * 53, int(t * 400), 0) - 64) / 128.0)
        g = 0.5 + 0.5 * np.sin(T.x / 255.0 * 2 * np.pi * 1.2 - t * 1.5)
        b = clamp01((1 - F * (1 - n) * (1 + 2 * G * g)) * (1 - 0.4 * G * g))
        c = np.stack([np.full(T.n, 255.0), to_u8(100 + 50 * n), to_u8(15 + 20 * n)], 1) / 255.0
        return c * (to_u8(b * 255) / 255.0)[:, None]


class SnowGlobe(Fx):
    name = "Xmas Schneekugel"
    defaults = dict(sx=100, ix=160, c1=100)
    seconds = 12.0
    MAXN, SETTLE, REST = 48, 6.0, 2.0
    sheet_at = 4.0

    def render(self):
        T, p, t = self.tree, self.p, self.t
        npart = 10 + p["ix"] * (self.MAXN - 10) // 255
        Tw = 5.0 + p["c1"] / 25.0
        Tc = Tw + self.SETTLE + self.REST
        cyc = int(t / Tc)
        tau = t - cyc * Tc
        k = np.arange(npart)
        hs = hash32(k * 977 + cyc * 131 + 17)
        y0 = 20 + (hs & 0xFF) * (200.0 / 255.0)
        rmax = np.maximum(10.0, 80.0 * np.power(1 - y0 / 255.0, 0.8))
        r = rmax * np.sqrt(((hs >> 8) & 0xFF) / 255.0)
        a0 = ((hs >> 16) & 0xFF) * (2 * np.pi / 256)
        w = 2.0 * (30.0 / (r + 10.0) + 0.5)
        floor_y = 5.0 + ((hs >> 24) & 0xFF) * (25.0 / 255.0)
        yw = y0 + 20 * np.sin(tau * 0.9 + k)
        if tau < Tw:
            ang, y = a0 + w * tau, yw
        else:
            ts = min(tau - Tw, self.SETTLE)
            yw_end = y0 + 20 * np.sin(Tw * 0.9 + k)
            ang = a0 + w * Tw + w * 2.0 * (1 - math.exp(-ts / 2.0))
            y = np.maximum(yw_end - 14.0 * ts * ts, floor_y)
        px, pz = 128 + r * np.sin(ang), 128 + r * np.cos(ang)
        rad = 13.0
        best = np.zeros(T.n)
        for i in range(npart):
            d2 = (T.x - px[i]) ** 2 + (T.y - y[i]) ** 2 + (T.z - pz[i]) ** 2
            best = np.maximum(best, np.where(d2 < rad * rad, 1 - np.sqrt(d2) / rad, 0.0))
        return scaled(COOL_WHITE, best) * (best > 0.02)[:, None]


class Decorate(Fx):
    name = "Xmas Baum schmuecken"
    defaults = dict(sx=110, ix=96, c1=128, pal=48)
    seconds = 16.0
    sheet_at = 9.0

    def render(self):
        T, p, t = self.tree, self.p, self.t
        nr = 6 + p["ix"] // 16
        dring, sweep, ttw, tclr, tblank = 1.2, 0.8, 4.0, 1.2, 0.5
        tadd = nr * dring
        tc = tadd + ttw + tclr + tblank
        tau = math.fmod(t, tc)
        k = (T.h.astype(int) * nr) >> 8
        prog = clamp01((tau - k * dring) / sweep)
        an = T.a.astype(float)
        visible = (prog > 0) & ~((an >= prog * 256) & (prog < 1))
        c = pal_col(p["pal"], (k * 255) // nr)
        head = (prog < 1) & (an > prog * 256 - 24)
        c = np.where(head[:, None], c * (1 - 200 / 255.0) + 200 / 255.0, c)
        if tau >= tadd + ttw:
            c = c * (1 - clamp01((tau - tadd - ttw) / tclr))
        elif tau >= tadd:
            tw = (hash32(T.idx * 13 + int(t * 10)) & 0xFF) < p["c1"] // 4
            c = np.where(tw[:, None], 1.0, c)
        return c * visible[:, None]


# ---- calm effects (fx_calm.cpp) ----------------------------------------------------------------
CALM_WARM, CALM_COOL, CALM_INDIGO = col(255, 190, 110), col(205, 225, 255), col(40, 45, 210)
CALM_AMBER, CALM_GOLD = col(255, 140, 20), col(255, 185, 45)
NIGHT_PERIOD, NIGHT_CYCLES = 40.0, 90


def u8f(v):
    return (np.asarray(v).astype(np.int64) & 0xFF) / 255.0


def bump(x):
    return np.sin(np.pi * clamp01(x)) ** 2


class CalmGlow(Fx):
    name = "Ruhig Warmes Gluehen"
    defaults = dict(sx=127, ix=100, pal=31, o1=0)
    seconds, fps = 8.0, 10

    def render(self):
        T, p, t = self.tree, self.p, self.t
        nx = np.floor(T.x * 40 / 16)
        ny = np.floor(T.y * 40 / 16) - int(t * 8)
        nz = np.floor(T.z * 40 / 16) + int(t * 5)
        v = perlin8(nx, ny, nz)
        n = clamp01(0.5 + (v - 128) / 130.0)
        b = 1 - p["ix"] / 255.0 * (1 - n)
        if p["o1"]:
            idx = np.floor(np.mod(T.h * 0.6 + (v - 128) * 0.5 + t, 256)).astype(int)
            return pal_col(p["pal"], idx, to_u8(b * 255))
        return scaled(CALM_WARM, b)


class CalmFairy(Fx):
    name = "Ruhig Lichterkette"
    defaults = dict(sx=127, ix=77, pal=48, o1=0)
    seconds, fps = 8.0, 10

    def render(self):
        T, p, t = self.tree, self.p, self.t
        hs = hash32(T.idx.astype(np.uint64) * 2654435761 + 11)
        rate = (500 + ((hs >> 8) % 400)) / 3600.0
        x = (t * rate + ((hs >> 20) & 0xFF) / 256.0) % 1.0
        b = 1 - p["ix"] / 255.0 * (0.5 - 0.5 * np.cos(2 * np.pi * x))
        if p["o1"]:
            return scaled(CALM_WARM, b)
        return pal_col(p["pal"], (hs & 0xFF).astype(int), to_u8(b * 255))


class CalmGradient(Fx):
    name = "Ruhig Farbverlauf"
    defaults = dict(sx=127, ix=64, pal=31)
    seconds, fps = 8.0, 10

    def render(self):
        T, p, t = self.tree, self.p, self.t
        s = 0.25 + p["ix"] / 85.33
        idx = np.floor(np.mod(T.h * s - t * 256.0 * 32.0 / 3600.0, 256)).astype(int)
        return pal_col(p["pal"], idx)


class CalmRotate(Fx):
    name = "Ruhig Sanfte Drehung"
    defaults = dict(sx=127, ix=64, pal=6)
    seconds, fps = 8.0, 10

    def render(self):
        T, p, t = self.tree, self.p, self.t
        u = np.mod(T.a + T.h * p["ix"] / 255.0 - t * 256.0 * 72.0 / 3600.0, 256)
        f = np.where(u < 128, u * 2, (256 - u) * 2)
        return pal_col(p["pal"], np.floor(np.minimum(f, 255)).astype(int))


class CalmWinter(Fx):
    name = "Ruhig Winternacht"
    defaults = dict(sx=127, ix=128, c1=90)
    seconds, fps = 8.0, 10

    def render(self):
        T, p, t = self.tree, self.p, self.t
        amount = p["ix"] / 255.0
        base = scaled(CALM_INDIGO, np.full(T.n, p["c1"] / 255.0))
        u = t + (hash32(T.idx.astype(np.uint64) * 31 + 7) & 0xFFFF) * (NIGHT_PERIOD / 65536.0)
        cf = np.floor(u / NIGHT_PERIOD)
        tau = u - cf * NIGHT_PERIOD
        hs = hash32(hash32(T.idx.astype(np.uint64) + 1) + (cf.astype(np.uint64) % NIGHT_CYCLES) * 977)
        D = 3.0 + 3.0 * u8f(hs >> 16)
        st = u8f(hs >> 8) * (NIGHT_PERIOD - D)
        on = (u8f(hs) < amount) & (tau >= st) & (tau < st + D)
        k = np.where(on, bump((tau - st) / D), 0.0)[:, None]
        return base * (1 - k) + CALM_COOL[None, :] * k


class CalmFireflies(Fx):
    name = "Ruhig Gluehwuermchen"
    defaults = dict(sx=127, ix=230)
    seconds, fps = 8.0, 10

    def render(self):
        T, p, t = self.tree, self.p, self.t
        cf = math.floor(t / NIGHT_PERIOD)
        tau = t - cf * NIGHT_PERIOD
        cyc = int(cf) % NIGHT_CYCLES
        base = CALM_AMBER * 0.2
        hs = hash32(hash32(T.idx.astype(np.uint64) + 101) + cyc * 977)
        D = 4.0 + 4.0 * u8f(hs >> 16)
        v = perlin8(np.floor(T.x * 40 / 16), np.floor(T.y * 40 / 16), np.floor(T.z * 40 / 16))
        nn = clamp01((v - 70.0) / 116.0)
        st = nn * (NIGHT_PERIOD - 20.0) + u8f(hs >> 8) * 12.0
        on = (u8f(hs) < p["ix"] / 255.0) & (tau >= st) & (tau < st + D)
        k = np.where(on, bump((tau - st) / D), 0.0)[:, None]
        return base[None, :] * (1 - k) + CALM_GOLD[None, :] * k


# ---- rainbow effects and candy stick (fx_rainbow.cpp) -------------------------------------------
def rainbow(hue, bri=1.0):
    """True HSV rainbow, hue 0..256 (wraps), same maths as fx_rainbow.cpp."""
    x = np.mod(hue, 256.0) * (6.0 / 256.0)
    r = np.clip(np.abs(x - 3.0) - 1.0, 0, 1)
    g = np.clip(2.0 - np.abs(x - 2.0), 0, 1)
    b = np.clip(2.0 - np.abs(x - 4.0), 0, 1)
    return np.stack([r, g, b], axis=-1) * np.asarray(bri, dtype=float)[..., None]


def rb_col(p, hue, bri=1.0):
    hue = np.broadcast_to(np.asarray(hue, dtype=float), np.shape(hue))
    bri = np.broadcast_to(np.asarray(bri, dtype=float), hue.shape)
    if p["o1"]:
        return pal_col(p["pal"], np.floor(np.mod(hue, 256.0)).astype(int), to_u8(bri * 255))
    return rainbow(hue, bri)


def sstep(e0, e1, x):
    u = clamp01((x - e0) / (e1 - e0))
    return u * u * (3 - 2 * u)


class RbRise(Fx):
    name = "Regenbogen Aufsteigend"
    defaults = dict(sx=127, ix=128, pal=11, o1=0)
    seconds, fps = 5.0, 15

    def render(self):
        T, p, t = self.tree, self.p, self.t
        s = (0.5 + p["ix"] / 128.0) * 256.0 / 255.0
        return rb_col(p, T.h * s - t * 256.0 * 300.0 / 3600.0)


class RbSpiral(Fx):
    name = "Regenbogen Spirale"
    defaults = dict(sx=127, ix=85, c1=0, pal=11, o1=0)
    seconds, fps = 5.0, 15

    def render(self):
        T, p, t = self.tree, self.p, self.t
        turns = p["ix"] * 3.0 / 255.0
        reps = 1 + p["c1"] // 52
        return rb_col(p, T.a * reps + T.h * (turns * 256.0 / 255.0) - t * 256.0 * 240.0 / 3600.0)


class RbSpheres(Fx):
    name = "Regenbogen Kugelwellen"
    defaults = dict(sx=127, ix=128, pal=11, o1=0)
    seconds, fps = 5.0, 15

    def render(self):
        T, p, t = self.tree, self.p, self.t
        k = 256.0 / (40.0 + p["ix"] * 0.5)
        cx = 128 + 35 * math.sin(2 * math.pi * t / 60.0)
        cz = 128 + 35 * math.cos(2 * math.pi * t / 90.0)
        cy = 110 + 50 * math.sin(2 * math.pi * t / 72.0)
        d = np.sqrt((T.x - cx) ** 2 + (T.y - cy) ** 2 + (T.z - cz) ** 2)
        return rb_col(p, d * k - t * 256.0 * 480.0 / 3600.0)


class RbPlane(Fx):
    name = "Regenbogen Drehscheibe"
    defaults = dict(sx=127, ix=128, pal=11, o1=0)
    seconds, fps = 5.0, 15

    def render(self):
        T, p, t = self.tree, self.p, self.t
        k = 256.0 / (80.0 + p["ix"])
        th = 2 * math.pi * t / 30.0
        tilt = 0.5 * math.sin(2 * math.pi * t / 80.0)
        u = (T.x - 128) * math.cos(th) + (T.z - 128) * math.sin(th) + (T.h - 128) * tilt
        return rb_col(p, u * k - t * 256.0 * 60.0 / 3600.0)


class RbSparkle(Fx):
    name = "Regenbogen Funkeln"
    defaults = dict(sx=127, ix=128, c1=60, pal=11, o1=0)
    seconds, fps = 5.0, 15

    def render(self):
        T, p, t = self.tree, self.p, self.t
        P_, CYC = 4.0, 900
        dens = p["ix"] * 0.6 / 255.0
        base = rb_col(p, T.h * 0.8 - t * 256.0 * 60.0 / 3600.0, p["c1"] / 255.0)
        u = t + (hash32(T.idx.astype(np.uint64) * 31 + 5) & 0xFFFF) * (P_ / 65536.0)
        cf = np.floor(u / P_)
        tau = u - cf * P_
        hs = hash32(hash32(T.idx.astype(np.uint64) + 3) + (cf.astype(np.uint64) % CYC) * 977)
        st = ((hs >> 8) & 0xFF) / 255.0 * (P_ - 0.6)
        w = tau - st
        on = (((hs & 0xFF) / 255.0) < dens) & (w >= 0) & (w < 0.6)
        env = np.where(w < 0.08, w / 0.08, (1 - (w - 0.08) / 0.52) ** 2)
        k = np.where(on, np.clip(env, 0, 1), 0.0)[:, None]
        sp = rb_col(dict(p, o1=p["o1"]), ((hs >> 16) & 0xFF).astype(float))
        return base * (1 - k) + sp * k


class CandyStick(Fx):
    name = "Xmas Candy Stick"
    defaults = dict(sx=127, ix=102, c1=128, c2=128, o1=0)
    seconds, fps = 5.0, 15

    def render(self):
        T, p, t = self.tree, self.p, self.t
        red, white = col(225, 0, 15), col(255, 255, 255)
        pin = red * (110 / 255.0)
        N = 1 + (p["ix"] * 6) // 256
        w = 0.5 * (0.2 + p["c1"] * 0.4 / 255.0)
        turns = p["c2"] * 6.0 / 255.0
        e, pinC, pinW = 0.025, w + 0.07, 0.022
        ph = T.a / 256.0 + T.h * (turns / 255.0) - t * 240.0 / 3600.0
        f = (ph * N) % 1.0
        d = np.abs(f - 0.5)
        kr = 1 - sstep(w - e, w + e, d)
        kp = np.where(f < 0.5, 0.0, 1 - sstep(pinW - e * 0.6, pinW + e * 0.6, np.abs(d - pinC)))
        c = white[None, :] * (1 - kr[:, None]) + red[None, :] * kr[:, None]
        c = c * (1 - kp[:, None]) + pin[None, :] * kp[:, None]
        s = 0.5 + 0.5 * np.sin(2 * np.pi * (T.h * 1.5 / 255.0 - t * 600.0 / 3600.0))
        sh = (s ** 4 * 0.45 * np.clip(kr + kp, 0, 1))[:, None]
        return c * (1 - sh) + white[None, :] * sh


EFFECTS = [Planes, Sphere, FairyDust, Rain, Fog, Aurora, Stars, Fireworks,
           Snowfall, CandyCane, Baubles, BethlehemStar, Garland, Lighthouse, Candle, SnowGlobe, Decorate,
           CalmGlow, CalmFairy, CalmGradient, CalmRotate, CalmWinter, CalmFireflies,
           RbRise, RbSpiral, RbSpheres, RbPlane, RbSparkle, CandyStick]


def slug(name):
    return name.lower().replace(" ", "-")


# ----------------------------------------------------------------------------------------------
# rendering
# ----------------------------------------------------------------------------------------------
W, H = 300, 420


def project(tree):
    px = 22 + tree.x * (W - 44) / 255.0
    py = H - 24 - tree.y * (H - 60) / 255.0
    return px, py


def draw_frame(tree, colors, size=(W, H), glow=True):
    img = Image.new("RGB", (W, H), (0, 0, 0))
    dr = ImageDraw.Draw(img, "RGBA")
    px, py = project(tree)
    order = np.argsort(tree.z)      # far (small z) first
    c8 = (np.clip(colors, 0, 1) ** 0.8 * 255).astype(int)
    for i in order:
        s = 2.2 + 1.4 * tree.z[i] / 255.0
        c = c8[i]
        if c.max() < 12:
            dr.ellipse([px[i] - 1.2, py[i] - 1.2, px[i] + 1.2, py[i] + 1.2], fill=(26, 26, 30, 255))
            continue
        if glow:
            dr.ellipse([px[i] - s * 2.4, py[i] - s * 2.4, px[i] + s * 2.4, py[i] + s * 2.4], fill=(c[0], c[1], c[2], 55))
        dr.ellipse([px[i] - s, py[i] - s, px[i] + s, py[i] + s], fill=(c[0], c[1], c[2], 255))
    return img


def render_effect(tree, cls, out_dir, fps=15, sim_hz=30, seed=7):
    fx = cls(tree, np.random.default_rng(seed))
    fps = fx.fps or fps
    frames, sheet = [], None
    total = int(fx.seconds * fps)
    sheet_frame = int((fx.sheet_at if fx.sheet_at is not None else fx.seconds * 0.5) * fps)
    steps = sim_hz // fps
    for f in range(total):
        for _ in range(steps):
            colors = fx.frame(1.0 / sim_hz)
        img = draw_frame(tree, colors)
        frames.append(img)
        if f == sheet_frame:
            sheet = img
    path = out_dir / (slug(fx.name) + ".gif")
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=int(1000 / fps), loop=0, optimize=True)
    print("wrote", path, "(%d frames)" % len(frames))
    return fx.name, sheet


def contact_sheet(items, path, cols=6):
    try:
        font = ImageFont.load_default(size=15)
    except TypeError:
        font = ImageFont.load_default()
    rows = (len(items) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * W, rows * H), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    for i, (name, img) in enumerate(items):
        x, y = (i % cols) * W, (i // cols) * H
        sheet.paste(img, (x, y))
        dr.text((x + 8, y + 6), name, fill=(220, 220, 220), font=font)
    sheet.save(path)
    print("wrote", path)


def main():
    here = Path(__file__).resolve().parents[2]
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("effects", nargs="*", help="effect names (default: all), e.g. 3d-feenstaub")
    ap.add_argument("--layout", default=str(here / "layouts/grosser-baum/layout3d.json"))
    ap.add_argument("--out", default="/mnt/project-files/wled-3d-preview/")
    args = ap.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    tree = Tree(args.layout)
    chosen = [c for c in EFFECTS if not args.effects or slug(c.name) in args.effects]
    items = [render_effect(tree, c, out) for c in chosen]
    if not args.effects:
        contact_sheet(items, out / "contact-sheet.png")


if __name__ == "__main__":
    main()
