#!/usr/bin/env python
"""Hero sprites: every class, male and female, as little flat-shaded 3D figures
(Playmobil / Peanuts heads, Virtua Fighter facets) rendered to 4bpp sprites.

Each figure is built from low-poly boxes, frusta and spheres, posed for 3 walk
frames and turned to 5 facings (the other 3 are mirrors). It is rendered at 4x
with a z-buffer and flat shading, reduced by majority vote so the facets stay
crisp, then given a 1 px ink outline round the silhouette and where a nearer
part overlaps a farther one. Pixels are palette indices, so the game recolours
clothes, hair, skin and trim by swapping the 16-colour CLUT (Saturn VDP1
colour-bank sprites); the sprites themselves never change.

    python tools/hero_sprites.py [preview.png]
writes hero_sprites.c / hero_sprites.h.
"""
import math, sys, os
import numpy as np

W, H, SS = 24, 40, 4          # sprite size and supersampling
FOOT_X, FOOT_Y = 12, 37       # where model (0, 0, 0) lands in the sprite
PITCH = math.radians(30)      # the iso camera looks down at 30 degrees
DIRS = [0, -45, -90, -135, 180]  # S, SW, W, NW, N (yaw of the figure's front)
CLASSES = ["necromancer", "wizard", "knight", "warrior", "rogue", "mage",
           "enchanter", "healer", "ninja", "samurai", "witch"]

# CLUT slots (the game fills in the colours)
T, INK, SKD, SK, HRD, HR, CLD, CL, CLL, HTD, HT, TRIM, MTD, MT, LTH, EYE = range(16)
MAT = {  # shade ramp per material, dark -> light
    "skin": (SKD, SK, SK), "shade": (SKD, SKD, SKD), "hair": (HRD, HR, HR),
    "cloth": (CLD, CL, CLL), "clothd": (CLD, CLD, CL), "hat": (HTD, HT, HT),
    "trim": (TRIM, TRIM, TRIM), "metal": (MTD, MT, MT), "leather": (LTH, LTH, LTH),
    "eye": (EYE, EYE, EYE), "ink": (INK, INK, INK),
}
LIGHT = np.array([-0.45, 0.45, 0.77]); LIGHT /= np.linalg.norm(LIGHT)


def rot_x(p, a, piv):
    c, s = math.cos(a), math.sin(a)
    x, y, z = p[0], p[1] - piv[1], p[2] - piv[2]
    return (x, piv[1] + y * c - z * s, piv[2] + y * s + z * c)


def rot_z(p, a, piv):
    c, s = math.cos(a), math.sin(a)
    x, y = p[0] - piv[0], p[1] - piv[1]
    return (piv[0] + x * c - y * s, piv[1] + x * s + y * c, p[2])


class Fig:
    """A list of triangles (3 model points, material, part id)."""
    def __init__(self):
        self.tris, self.decals, self.part = [], [], 0
        self.xf = []  # active limb rotations: (kind, angle, pivot)

    def _p(self, p):
        for kind, a, piv in self.xf:
            p = rot_x(p, a, piv) if kind == "x" else rot_z(p, a, piv)
        return p

    def tri(self, a, b, c, mat):
        self.tris.append((self._p(a), self._p(b), self._p(c), mat, self.part))

    def quad(self, a, b, c, d, mat):
        self.tri(a, b, c, mat); self.tri(a, c, d, mat)

    def new_part(self):
        self.part += 1

    def box(self, x, y0, z, hx0, hz0, y1, hx1=None, hz1=None, mat="cloth", dx=0, dz=0):
        """A frustum box from y0 to y1, centred on (x, z); top shifted by (dx, dz)."""
        self.new_part()
        hx1 = hx0 if hx1 is None else hx1; hz1 = hz0 if hz1 is None else hz1
        b = [(x - hx0, y0, z - hz0), (x + hx0, y0, z - hz0), (x + hx0, y0, z + hz0), (x - hx0, y0, z + hz0)]
        t = [(x + dx - hx1, y1, z + dz - hz1), (x + dx + hx1, y1, z + dz - hz1), (x + dx + hx1, y1, z + dz + hz1), (x + dx - hx1, y1, z + dz + hz1)]
        self.quad(b[3], b[2], b[1], b[0], mat); self.quad(t[0], t[1], t[2], t[3], mat)
        for i in range(4):
            j = (i + 1) % 4
            self.quad(b[i], b[j], t[j], t[i], mat)

    def cyl(self, x, z, y0, y1, r0, r1, n=10, mat="cloth", dx=0, dz=0, sx=1.0, sz=1.0, cap=True):
        """A cone frustum along y; r1 = 0 makes a cone. sx/sz squash it."""
        self.new_part()
        ring = lambda y, r, ox, oz: [(x + ox + r * sx * math.sin(2 * math.pi * k / n), y, z + oz + r * sz * math.cos(2 * math.pi * k / n)) for k in range(n)]
        b, t = ring(y0, r0, 0, 0), ring(y1, r1, dx, dz)
        for k in range(n):
            j = (k + 1) % n
            if r1 > 0: self.quad(b[k], b[j], t[j], t[k], mat)
            else: self.tri(b[k], b[j], t[k], mat)
        if cap:
            cb = (x, y0, z); ct = (x + dx, y1, z + dz)
            for k in range(n):
                j = (k + 1) % n
                self.tri(cb, b[j], b[k], mat)
                if r1 > 0: self.tri(ct, t[k], t[j], mat)

    def sphere(self, x, y, z, rx, ry, rz, mat="skin", nlat=6, nlon=10, keep=None, matf=None):
        """A faceted ellipsoid; keep(cx, cy, cz) drops facets (local coords), matf picks a material per facet."""
        self.new_part()
        P = lambda i, k: (math.sin(math.pi * i / nlat) * math.sin(2 * math.pi * k / nlon), math.cos(math.pi * i / nlat), math.sin(math.pi * i / nlat) * math.cos(2 * math.pi * k / nlon))
        for i in range(nlat):
            for k in range(nlon):
                q = [P(i, k), P(i, k + 1), P(i + 1, k + 1), P(i + 1, k)]
                c = [sum(v[a] for v in q) / 4 for a in range(3)]
                if keep and not keep(c[0] * rx, c[1] * ry, c[2] * rz): continue
                m = matf(c[0] * rx, c[1] * ry, c[2] * rz) if matf else mat
                pts = [(x + v[0] * rx, y + v[1] * ry, z + v[2] * rz) for v in q]
                if i == 0: self.tri(pts[0], pts[3], pts[2], m)
                elif i == nlat - 1: self.tri(pts[0], pts[3], pts[1], m)
                else: self.quad(pts[0], pts[3], pts[2], pts[1], m)

    def decal(self, x, y, z, idx):
        self.decals.append((self._p((x, y, z)), idx))


def render(fig, yaw_deg):
    a, p = math.radians(yaw_deg), PITCH
    ca, sa, cp, sp = math.cos(a), math.sin(a), math.cos(p), math.sin(p)
    def cam(v):
        x, y, z = v
        xr, zr = x * ca + z * sa, -x * sa + z * ca
        return np.array([xr, y * cp - zr * sp, zr * cp + y * sp])  # X right, Y up, Z toward the viewer
    HS, WS = H * SS, W * SS
    zb = np.full((HS, WS), -1e9); ib = np.zeros((HS, WS), np.uint8); pb = np.zeros((HS, WS), np.int32)
    ys, xs = np.mgrid[0:HS, 0:WS]; xs = xs + 0.5; ys = ys + 0.5
    for t in fig.tris:
        A, B, C = cam(t[0]), cam(t[1]), cam(t[2])
        n = np.cross(B - A, C - A); ln = np.linalg.norm(n)
        if ln < 1e-9: continue
        n /= ln
        if n[2] < 0: n = -n
        d = float(n @ LIGHT)
        ramp = MAT[t[3]]
        idx = ramp[0] if d < (-0.15 if t[3] == "skin" else 0.2) else ramp[1] if d < 0.72 else ramp[2]
        P = [((FOOT_X + v[0]) * SS, (FOOT_Y - v[1]) * SS, v[2]) for v in (A, B, C)]
        x0 = max(int(min(q[0] for q in P)), 0); x1 = min(int(max(q[0] for q in P)) + 1, WS)
        y0 = max(int(min(q[1] for q in P)), 0); y1 = min(int(max(q[1] for q in P)) + 1, HS)
        if x0 >= x1 or y0 >= y1: continue
        (ax, ay, az), (bx, by, bz), (cx, cy, cz) = P
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-9: continue
        X = xs[y0:y1, x0:x1]; Y = ys[y0:y1, x0:x1]
        w0 = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / den
        w1 = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / den
        w2 = 1 - w0 - w1
        inside = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
        z = w0 * az + w1 * bz + w2 * cz
        zs = zb[y0:y1, x0:x1]
        m = inside & (z > zs)
        zs[m] = z[m]; ib[y0:y1, x0:x1][m] = idx; pb[y0:y1, x0:x1][m] = t[4]
    # majority vote down to 1x, keeping facets crisp
    out = np.zeros((H, W), np.uint8); part = np.zeros((H, W), np.int32); dep = np.full((H, W), -1e9)
    for r in range(H):
        for c in range(W):
            bi = ib[r * SS:(r + 1) * SS, c * SS:(c + 1) * SS].ravel()
            if np.count_nonzero(bi) < SS * SS // 2: continue
            vals, cnt = np.unique(bi[bi > 0], return_counts=True)
            v = vals[np.argmax(cnt)]
            out[r, c] = v
            sel = bi == v
            part[r, c] = np.bincount(pb[r * SS:(r + 1) * SS, c * SS:(c + 1) * SS].ravel()[sel]).argmax()
            dep[r, c] = zb[r * SS:(r + 1) * SS, c * SS:(c + 1) * SS].max()
    # decals (eyes, buttons) where their point is visible
    for v, idx in fig.decals:
        q = cam(v); c, r = int(FOOT_X + q[0]), int(FOOT_Y - q[1])
        if 0 <= r < H and 0 <= c < W and out[r, c] and q[2] >= dep[r, c] - 1.2: out[r, c] = idx
    # ink: round the silhouette (outside it) and where a nearer part overlaps a farther one
    res = out.copy()
    for r in range(H):
        for c in range(W):
            nb = [(r + dr, c + dc) for dr, dc in ((1, 0), (-1, 0), (0, 1), (0, -1)) if 0 <= r + dr < H and 0 <= c + dc < W]
            if not out[r, c]:
                if any(out[q] for q in nb): res[r, c] = INK
            elif out[r, c] != EYE and any(out[q] and part[q] != part[r, c] and dep[q] > dep[r, c] + 2.2 for q in nb):
                res[r, c] = INK
    return res


HY = 19.0  # head centre: a big Peanuts / Playmobil head on a short body
# default colours per class: clothes, hat/hood/cloak, trim (RGB)
COLOURS = {
    "necromancer": ((62, 54, 70), (44, 38, 50), (130, 112, 150)),
    "wizard": ((52, 74, 140), (38, 54, 104), (196, 166, 84)),
    "knight": ((70, 84, 118), (92, 70, 50), (196, 166, 84)),
    "warrior": ((126, 50, 38), (110, 80, 52), (190, 150, 70)),
    "rogue": ((78, 92, 56), (60, 74, 44), (150, 120, 70)),
    "mage": ((140, 50, 40), (100, 36, 30), (220, 150, 60)),
    "enchanter": ((104, 66, 132), (76, 50, 104), (120, 190, 200)),
    "healer": ((206, 198, 178), (226, 220, 204), (170, 60, 50)),
    "ninja": ((44, 46, 56), (34, 36, 44), (140, 40, 40)),
    "samurai": ((64, 72, 96), (130, 44, 38), (200, 170, 90)),
    "witch": ((50, 58, 50), (30, 30, 36), (120, 150, 70)),
}


def hood(f, rx, ry, rz, open_top, peak=True, low=-5.2):
    f.sphere(0, HY + 0.6, -0.5, rx + 1.2, ry + 1.2, rz + 1.1, "hat", nlat=6, nlon=12,
             keep=lambda x, y, z: y > -5.8 and not (z > 0.8 and low < y < open_top))
    if peak: f.cyl(0, -1.5, HY + 4.6, HY + 9.4, 3.2, 0, n=6, mat="hat", dz=-4.5)
    f.cyl(0, 0, 10.4, 12.6, 5.2, 4.0, n=10, mat="hat")  # cowl on the shoulders


def hair(f, sex, rx, ry, rz, long_ok=True, top=99):
    f.sphere(0, HY + 0.5, -0.4, rx + 0.5, ry + 0.5, rz + 0.5, "hair", nlat=6, nlon=12,
             keep=lambda x, y, z: -4.0 < y < top and not (z > 1.0 and y < 2.6))
    if sex and long_ok:
        f.box(0, HY - 9.0, -3.6, 4.8, 1.5, HY - 1, 5.2, 1.7, mat="hair")
        for s in (-1, 1): f.box(s * 5.9, HY - 6.5, 1.4, 1.0, 1.3, HY + 1, mat="hair")


def brim_hat(f, r, y, crown_r, crown_h, tip=True, bend=False):
    f.cyl(0, 0, HY + y, HY + y + 0.6, r, r, n=12, mat="hat")
    if bend:
        f.cyl(0, 0, HY + y + 0.6, HY + y + 7, crown_r, 2.2, n=10, mat="hat", dz=-1.5)
        f.cyl(0, -1.5, HY + y + 7, HY + y + 12, 2.2, 0, n=8, mat="hat", dx=2.0, dz=-3.5)
    else:
        f.cyl(0, 0, HY + y + 0.6, HY + y + crown_h, crown_r, 0 if tip else crown_r * 0.7, n=10, mat="hat", dz=-2.5 if tip else 0)
    f.cyl(0, 0, HY + y + 0.6, HY + y + 1.6, crown_r + 0.15, crown_r * 0.92, n=10, mat="trim", cap=False)


def figure(cls, sex, frame):
    f = Fig()
    sw = (0, 0.5, -0.5)[frame]
    robe = cls in ("necromancer", "wizard", "mage", "enchanter", "healer", "witch")
    rx, ry, rz = (6.7, 6.3, 6.1) if sex else (7.0, 6.6, 6.4)
    for s in (-1, 1):  # stub legs swing at the hip
        f.xf = [("x", s * sw, (0, 6, 0))]
        f.box(s * 1.8, 0, 0.4, 1.5, 1.9, 2.4, mat="leather")
        f.box(s * 1.8, 2.4, 0, 1.4, 1.5, 6.4, mat="clothd")
    f.xf = []
    hips = 4.3 if sex else 3.9
    f.box(0, 6.0, 0, hips, 2.5, 12.8, 3.1 if sex else 3.5, 2.2, mat="cloth")
    f.box(0, 6.6, 0, hips + 0.1, 2.6, 7.5, mat="trim" if cls in ("rogue", "samurai") else "leather")  # an obi / sash takes the trim
    bare = cls == "warrior"
    for s in (-1, 1):  # arms swing against the legs
        f.xf = [("x", -s * sw * 0.7, (0, 12.2, 0))]
        f.box(s * 4.7, 7.6, 0, 1.2, 1.2, 12.3, mat="skin" if bare else "cloth")
        f.sphere(s * 4.7, 7.1, 0, 1.4, 1.4, 1.4, "skin", nlat=4, nlon=6)
    f.xf = []
    if robe:
        f.cyl(0, 0, 1.3, 12.6, 5.2, 3.6, n=10, mat="cloth")
        f.cyl(0, 0, 1.3, 2.2, 5.3, 5.1, n=10, mat="trim", cap=False)
    shaded = cls == "necromancer"  # his hood casts his eyes into shadow; mouth and chin stay in the light
    f.sphere(0, HY, 0, rx, ry, rz, "skin", nlat=6, nlon=12,
             matf=(lambda x, y, z: "shade" if y > -1.9 else "skin") if shaded else None)
    for s in (-1, 1):
        f.decal(s * 2.4, HY - 0.6, rz - 0.1, EYE)
        if sex: f.decal(s * 3.3, HY + 0.4, rz - 0.6, INK)  # a lash flick
    if cls == "necromancer":
        hood(f, rx, ry, rz, 0.2, low=-6.6)
        f.box(0, 1.0, -2.6, 5.0, 0.6, 12.8, 4.3, 0.6, mat="hat")
    elif cls == "mage":
        hood(f, rx, ry, rz, 2.6, peak=False)
        f.cyl(0, 0, 9.4, 12.4, 5.6, 4.3, n=10, mat="hat")
    elif cls == "rogue":
        hood(f, rx, ry, rz, 2.6)
        f.box(0, 2.0, -2.6, 4.8, 0.6, 12.8, 4.2, 0.6, mat="hat")
        f.cyl(2.0, -3.6, 7.5, 14.5, 1.3, 1.3, n=6, mat="leather", dx=1.6)
        for k in range(3): f.decal(3.0 + k * 0.8, 15.4, -3.6, TRIM)
    elif cls == "ninja":
        hood(f, rx, ry, rz, 2.4, peak=False)
        f.box(0, HY - 5.6, 3.4, 4.6, 2.6, HY - 1.3, 4.8, 2.8, mat="hat")
        f.box(1.5, HY - 7.0, -4.8, 1.0, 0.5, HY - 4.0, dx=2.5, dz=-1.5, mat="trim")
        f.xf = [("z", 0.6, (0, 10, 0))]; f.box(0, 4, -3.0, 0.45, 0.45, 19, mat="leather"); f.xf = []
    elif cls == "healer":
        hood(f, rx, ry, rz, 2.8, peak=False)
        f.cyl(0, -0.4, HY + 2.4, HY + 3.4, rx + 1.35, rx + 1.2, n=12, mat="trim", cap=False)
        f.box(4.2, 6.4, 1.2, 1.3, 1.6, 9.2, mat="leather")
        for k in range(-1, 2): f.decal(k * 0.9, 10.4, 2.6, TRIM); f.decal(0, 10.4 + k * 0.9, 2.6, TRIM)
    elif cls == "wizard":
        hair(f, sex, rx, ry, rz, top=3.0)
        brim_hat(f, 9.0, 3.4, 5.2, 14.0)
    elif cls == "witch":
        hair(f, sex, rx, ry, rz, top=3.0)
        brim_hat(f, 9.8, 3.4, 5.1, 12.0, bend=True)
    elif cls == "enchanter":
        hair(f, sex, rx, ry, rz, top=3.0)
        brim_hat(f, 10.2, 3.4, 5.2, 6.5, tip=False)
        f.box(3.8, HY + 6.5, -1.0, 0.5, 0.5, HY + 12.5, dx=2.2, dz=-1.0, mat="trim")
    elif cls == "knight":
        f.sphere(0, HY + 0.3, 0, rx + 0.9, ry + 0.9, rz + 0.9, "metal", nlat=6, nlon=12,
                 keep=lambda x, y, z: y > -4.8 and not (z > 1.4 and -2.0 < y < 0.7))
        f.box(0, HY + 6.4, -1.0, 0.6, 2.2, HY + 10.0, dz=-2.0, mat="trim")
        f.box(0, 7.4, 0.3, 4.05, 2.45, 12.6, 3.65, 2.3, mat="metal")
        f.sphere(-6.2, 9.6, 0.6, 0.9, 3.6, 3.6, "metal", nlat=4, nlon=8)
        f.decal(-7.1, 9.6, 0.6, TRIM)
    elif cls == "warrior":
        hair(f, sex, rx, ry, rz)
        f.cyl(0, 0, HY + 1.6, HY + 2.8, rx + 0.6, rx + 0.5, n=12, mat="trim", cap=False)
        f.sphere(4.8, 12.6, 0, 2.3, 1.6, 2.3, "metal", nlat=4, nlon=8)
        f.box(-6.2, 5.8, 0.6, 0.5, 2.8, 12.0, 0.5, 3.4, mat="hat")
        f.decal(-6.8, 9.4, 0.6, TRIM)
    elif cls == "samurai":
        hair(f, sex, rx, ry, rz, long_ok=False)
        f.sphere(0, HY + 7.0, -1.4 if sex else -0.6, 2.0 if sex else 1.6, 1.6, 2.0 if sex else 1.6, "hair", nlat=4, nlon=8)
        f.cyl(0, 0, 0.9, 7.6, 4.9, 4.1, n=10, mat="clothd")
        for s in (-1, 1): f.box(s * 5.1, 10.4, 0, 1.8, 2.4, 12.8, 1.6, 2.2, mat="hat")
        f.xf = [("x", -1.25, (0, 6.8, 0))]; f.box(-4.6, 6.8, 0, 0.45, 0.45, 16.8, mat="hat"); f.xf = []
    return f


DEMO = {T: (0, 0, 0), INK: (26, 22, 24), SKD: (196, 150, 118), SK: (234, 198, 162), HRD: (78, 50, 28), HR: (112, 74, 40),
        CLD: (40, 54, 104), CL: (58, 78, 150), CLL: (92, 114, 180), HTD: (30, 42, 86), HT: (44, 60, 120), TRIM: (196, 166, 84),
        MTD: (104, 108, 120), MT: (176, 182, 192), LTH: (104, 72, 46), EYE: (30, 26, 30)}


def all_frames():
    """frames[cls][sex][dir][frame] -> HxW index array"""
    return [[[[render(figure(c, s, fr), DIRS[d]) for fr in range(3)] for d in range(5)] for s in range(2)] for c in CLASSES]


def preview(frames, path, zoom=4):
    from PIL import Image
    rows = len(CLASSES) * 2
    img = Image.new("RGB", (W * 15 * zoom, H * rows * zoom), (120, 128, 96))
    for ci, c in enumerate(frames):
        for s in range(2):
            for d in range(5):
                for fr in range(3):
                    a = c[s][d][fr]
                    rgb = np.zeros((H, W, 3), np.uint8)
                    cl, ht, tr = COLOURS[CLASSES[ci]]
                    pal = dict(DEMO); dk = lambda c, k: tuple(v * k // 100 for v in c)
                    pal.update({CLD: dk(cl, 70), CL: cl, CLL: tuple(v + (255 - v) // 5 for v in cl), HTD: dk(ht, 72), HT: ht, TRIM: tr})
                    for i, col in pal.items(): rgb[a == i] = col
                    tile = Image.fromarray(rgb).resize((W * zoom, H * zoom), Image.NEAREST)
                    mask = Image.fromarray(((a > 0) * 255).astype(np.uint8)).resize((W * zoom, H * zoom), Image.NEAREST)
                    img.paste(tile, ((d * 3 + fr) * W * zoom, (ci * 2 + s) * H * zoom), mask)
    img.save(path)


def write_c(frames, root):
    n = len(CLASSES) * 2 * 5 * 3
    with open(os.path.join(root, "hero_sprites.h"), "w", newline="\n") as h:
        h.write("// Generated by tools/hero_sprites.py: do not edit.\n#pragma once\n#include <stdint.h>\n\n")
        h.write("// Every class, male and female: 5 facings (S, SW, W, NW, N; the east side is\n// mirrored) x 3 walk frames (stand, left step, right step). 4bpp, %dx%d,\n" % (W, H))
        h.write("// index 0 see-through; the other 15 are CLUT slots the game colours.\n")
        h.write("#define HERO_SPR_W %d\n#define HERO_SPR_H %d\n#define HERO_SPR_FOOT_X %d\n#define HERO_SPR_FOOT_Y %d\n" % (W, H, FOOT_X, FOOT_Y))
        h.write("#define HERO_SPR_BYTES %d\n#define HERO_SPR_FACINGS 5\n#define HERO_SPR_STEPS 3\n#define HERO_SPR_CLASSES %d\n" % (W * H // 2, len(CLASSES)))
        h.write("enum { HS_INK = 1, HS_SKIN_DK, HS_SKIN, HS_HAIR_DK, HS_HAIR, HS_CLOTH_DK, HS_CLOTH, HS_CLOTH_LT,\n       HS_HAT_DK, HS_HAT, HS_TRIM, HS_METAL_DK, HS_METAL, HS_LEATHER, HS_EYE };\n")
        h.write("// default clothes / hat / trim colours per class (0x00BBGGRR, a COLORREF)\nextern const uint32_t hero_class_colours[HERO_SPR_CLASSES][3];\n")
        h.write("// [class][sex][facing][step]\nextern const uint8_t hero_sprites[HERO_SPR_CLASSES][2][HERO_SPR_FACINGS][HERO_SPR_STEPS][HERO_SPR_BYTES];\n")
    with open(os.path.join(root, "hero_sprites.c"), "w", newline="\n") as o:
        o.write("// Generated by tools/hero_sprites.py: do not edit. %d frames, %d bytes.\n#include \"hero_sprites.h\"\n\n" % (n, n * W * H // 2))
        o.write("const uint32_t hero_class_colours[HERO_SPR_CLASSES][3] = {\n")
        for c in CLASSES: o.write("    { " + ", ".join("0x%06x" % (b << 16 | g << 8 | r) for r, g, b in COLOURS[c]) + " }, // %s\n" % c)
        o.write("};\n\n")
        o.write("const uint8_t hero_sprites[HERO_SPR_CLASSES][2][HERO_SPR_FACINGS][HERO_SPR_STEPS][HERO_SPR_BYTES] = {\n")
        for ci, c in enumerate(frames):
            o.write(" { // %s\n" % CLASSES[ci])
            for s in range(2):
                o.write("  {\n")
                for d in range(5):
                    o.write("   {\n")
                    for fr in range(3):
                        flat = c[s][d][fr].ravel()
                        b = [(int(flat[i]) << 4) | int(flat[i + 1]) for i in range(0, len(flat), 2)]
                        o.write("    {" + ",".join("0x%02x" % v for v in b) + "},\n")
                    o.write("   },\n")
                o.write("  },\n")
            o.write(" },\n")
        o.write("};\n")
    print("%d frames, %d bytes" % (n, n * W * H // 2))


if __name__ == "__main__":
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    frames = all_frames()
    write_c(frames, root)
    if len(sys.argv) > 1: preview(frames, sys.argv[1])
