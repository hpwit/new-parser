#!/usr/bin/env python3
"""Builds Far Lantern's art file, data/lantern.wad, and lantern_wad.h for the sketch.

  ./mkwad.py            # the art file, the header, ids.txt (the #defines the script uses)
  ./mkwad.py --sheet    # also models.png: every model as the game will draw it

Lumps: COLR (colours x 5 shades, r g b), SINT (sine table), FONT (5x7, 32..95),
TEXT (every string of the game, from texts.txt), MESH (models, with the order to
draw their faces in from 54 directions), PALP and PICS (the planets' pictures).
Needs numpy, scipy and Pillow."""
import heapq, math, os, struct, sys
import numpy as np
import models

HERE = os.path.dirname(os.path.abspath(__file__))

# name, r, g, b, glow (1: a light, the same in every shade)
COLOURS = [
    ('HULL', 214, 216, 222, 0), ('HULL2', 150, 156, 170, 0), ('DARK', 56, 60, 72, 0), ('STRIPE', 232, 120, 40, 0),
    ('GLASS', 40, 70, 120, 0), ('JET', 120, 220, 255, 1), ('JETO', 255, 170, 70, 1), ('RED', 206, 62, 50, 0),
    ('RED2', 150, 44, 40, 0), ('PIRK', 104, 92, 100, 0), ('GOLD', 240, 200, 80, 0), ('YELLOW', 226, 180, 60, 0),
    ('TEAL', 60, 150, 150, 0), ('RUST', 176, 90, 60, 0), ('CREAM', 220, 214, 196, 0), ('BLUE', 70, 100, 170, 0),
    ('SLOT', 255, 220, 120, 1), ('LAMPG', 90, 230, 120, 1), ('LAMPR', 240, 70, 60, 1), ('WINDOW', 255, 230, 150, 1),
    ('WINOFF', 60, 70, 90, 0), ('SOLAR', 36, 60, 130, 0), ('ROCK1', 132, 120, 108, 0), ('ROCK2', 118, 110, 102, 0),
    ('ROCK3', 146, 128, 106, 0), ('CAN', 190, 196, 204, 0), ('PATROL', 96, 136, 214, 0), ('PATROL2', 62, 92, 164, 0),
    ('GREEN', 70, 170, 96, 0), ('VIOLET', 150, 96, 190, 0), ('BOOM1', 255, 240, 170, 1), ('BOOM2', 255, 150, 40, 1),
    ('BOOM3', 200, 60, 30, 1), ('BLACK', 0, 0, 0, 1),
]
NCOL = len(COLOURS)
IDX = {c[0]: i for i, c in enumerate(COLOURS)}
SHADES = (1.0, 0.81, 0.62, 0.44, 0.27)
UNIT = 64                 # a model's corners are in 64ths of a metre
NSECT = 54                # 6 sides of a cube x 3 x 3


def sector_of(e):
    """The sector the game takes for an eye at e in the model's space: the same sums as the script's."""
    ex, ey, ez = e
    ax, ay, az = abs(ex), abs(ey), abs(ez)
    if ax >= ay and ax >= az:
        face, major, a, b = (0 if ex > 0 else 1), ax, ey, ez
    elif ay >= az:
        face, major, a, b = (2 if ey > 0 else 3), ay, ex, ez
    else:
        face, major, a, b = (4 if ez > 0 else 5), az, ex, ey
    if major <= 0:
        return 0
    cu = min(2, int((a + major) * 3 / (2 * major)))
    cv = min(2, int((b + major) * 3 / (2 * major)))
    return face * 9 + cu * 3 + cv


def sector_dir(k, da=0.0, db=0.0):
    face, cu, cv = k // 9, (k // 3) % 3, k % 3
    a, b = (cu - 1) * 2 / 3 + da, (cv - 1) * 2 / 3 + db
    sgn = 1 if face % 2 == 0 else -1
    d = [(sgn, a, b), (a, sgn, b), (a, b, sgn)][face // 2]
    d = np.array(d, float)
    return d / np.linalg.norm(d)


class Model:
    def __init__(s, geo, name, near):
        s.name, s.near = name, near
        verts, vmap, faces = [], {}, []
        for pts, col, n in geo.f:
            ids = []
            for p in pts:
                q = tuple(int(round(c * UNIT)) for c in p)
                if q not in vmap:
                    vmap[q] = len(verts)
                    verts.append(q)
                if vmap[q] not in ids:
                    ids.append(vmap[q])
            if len(ids) < 3:
                continue
            assert len(ids) <= 8, (name, len(ids))
            faces.append((ids, IDX[col], 0, False, np.array(n, float)))
        # two faces on the same corners look at each other: neither is ever seen
        seen = {}
        for k, f in enumerate(faces):
            seen.setdefault(tuple(sorted(f[0])), []).append(k)
        drop = {k for ks in seen.values() if len(ks) > 1 for k in ks}
        s.f = [f for k, f in enumerate(faces) if k not in drop]
        used = sorted({i for f in s.f for i in f[0]})
        remap = {i: k for k, i in enumerate(used)}
        s.v = np.array([verts[i] for i in used], float)
        s.f = [([remap[i] for i in ids], c, b, t, n) for ids, c, b, t, n in s.f]
        assert len(s.f) <= 255, (name, len(s.f))
        s.centre = np.zeros(3)
        s.radius = float(np.linalg.norm(s.v, axis=1).max())
        s.orders = None

    # the faces as seen from eye: masks and depths on a small raster
    def raster(s, eye, N=128):
        eye = np.array(eye, float)
        f = s.centre - eye
        D = np.linalg.norm(f)
        f /= D
        up = [0, 1, 0] if abs(f[1]) < 0.9 else [1, 0, 0]
        r = np.cross(up, f)
        r /= np.linalg.norm(r)
        u = np.cross(f, r)
        p = s.v - eye
        cx, cy, cz = p @ r, p @ u, p @ f
        F = .46 * N * max(D, s.radius * 1.2) / s.radius * .9
        out = {}
        ys, xs = np.mgrid[0:N, 0:N]
        for k, (ids, col, bias, two, n) in enumerate(s.f):
            if not two and np.dot(n, eye - s.v[ids[0]]) <= 0:
                continue
            if min(cz[i] for i in ids) < s.radius * .02:
                continue
            sx = [N / 2 + F * cx[i] / cz[i] for i in ids]
            sy = [N / 2 - F * cy[i] / cz[i] for i in ids]
            iz = [1 / cz[i] for i in ids]
            x0, x1 = max(0, int(min(sx))), min(N - 1, int(max(sx)) + 1)
            y0, y1 = max(0, int(min(sy))), min(N - 1, int(max(sy)) + 1)
            if x0 > x1 or y0 > y1:
                continue
            px, py = xs[y0:y1 + 1, x0:x1 + 1] + .5, ys[y0:y1 + 1, x0:x1 + 1] + .5
            mask = np.zeros(px.shape, bool)
            dep = np.zeros(px.shape)
            for t in range(1, len(ids) - 1):
                a, b, c = 0, t, t + 1
                area = (sx[b] - sx[a]) * (sy[c] - sy[a]) - (sx[c] - sx[a]) * (sy[b] - sy[a])
                if abs(area) < 1e-9:
                    continue
                w0 = ((sx[b] - px) * (sy[c] - py) - (sx[c] - px) * (sy[b] - py)) / area
                w1 = ((sx[c] - px) * (sy[a] - py) - (sx[a] - px) * (sy[c] - py)) / area
                w2 = 1 - w0 - w1
                ok = (w0 >= 0) & (w1 >= 0) & (w2 >= 0) & ~mask
                dep[ok] = 1 / (w0 * iz[a] + w1 * iz[b] + w2 * iz[c])[ok]
                mask |= ok
            if mask.any():
                out[k] = (x0, y0, x1, y1, mask, dep)
        return out, D

    def order_from(s, eyes):
        """Nearest first, for all of a sector's directions at once: for each pair of
        faces, how many pixels one hides of the other, summed over the eyes."""
        w = {}
        near = {}
        for eye in eyes:
            ras, D = s.raster(eye)
            ks = sorted(ras)
            eps = D * 2e-4
            for k in ks:
                v = float(ras[k][5][ras[k][4]].min()) / D
                near[k] = min(near.get(k, 1e9), v)
            for a in range(len(ks)):
                i = ks[a]
                ax0, ay0, ax1, ay1, am, ad = ras[i]
                for b in range(a + 1, len(ks)):
                    j = ks[b]
                    bx0, by0, bx1, by1, bm, bd = ras[j]
                    x0, x1, y0, y1 = max(ax0, bx0), min(ax1, bx1), max(ay0, by0), min(ay1, by1)
                    if x0 > x1 or y0 > y1:
                        continue
                    sa = (slice(y0 - ay0, y1 - ay0 + 1), slice(x0 - ax0, x1 - ax0 + 1))
                    sb = (slice(y0 - by0, y1 - by0 + 1), slice(x0 - bx0, x1 - bx0 + 1))
                    ov = am[sa] & bm[sb]
                    if not ov.any():
                        continue
                    d = ad[sa][ov] - bd[sb][ov]
                    ni, nj = int((d < -eps).sum()), int((d > eps).sum())
                    if ni != nj:
                        w[(i, j)] = w.get((i, j), 0) + ni - nj
        ks = sorted(near)
        succ = {k: [] for k in ks}
        indeg = {k: 0 for k in ks}
        inw = {k: 0 for k in ks}
        for (i, j), c in w.items():
            if c < 0:
                i, j, c = j, i, -c
            if c == 0:
                continue
            succ[i].append((j, c))
            indeg[j] += 1
            inw[j] += c
        heap = [(near[k], k) for k in ks if indeg[k] == 0]
        heapq.heapify(heap)
        left = set(ks)
        order = []
        while left:
            if not heap:
                k = min(left, key=lambda q: (inw[q], near[q]))        # a cycle: break it at its weakest
                indeg[k] = 0
            else:
                _, k = heapq.heappop(heap)
                if k not in left:
                    continue
            left.discard(k)
            order.append(k)
            for j, c in succ[k]:
                if j in left:
                    indeg[j] -= 1
                    inw[j] -= c
                    if indeg[j] <= 0:
                        heapq.heappush(heap, (near[j], j))
        rest = [k for k in range(len(s.f)) if k not in near]
        return order + rest

    def wrong(s, order, eye, N=128):
        """The share of the model's pixels that drawing in this order, each pixel once, gets wrong."""
        ras, D = s.raster(eye, N)
        best = np.full((N, N), 1e18)
        truth = np.full((N, N), -1)
        for k, (x0, y0, x1, y1, m, d) in ras.items():
            sub = best[y0:y1 + 1, x0:x1 + 1]
            t = truth[y0:y1 + 1, x0:x1 + 1]
            ok = m & (d < sub - D * 2e-4)
            sub[ok] = d[ok]
            t[ok] = k
        got = np.full((N, N), -1)
        for k in order:
            if k in ras:
                x0, y0, x1, y1, m, d = ras[k]
                g = got[y0:y1 + 1, x0:x1 + 1]
                g[m & (g < 0)] = k
        cov = truth >= 0
        bad = cov & (got != truth)
        col = np.array([f[1] for f in s.f] + [-1])
        bad &= col[got] != col[truth]
        return bad.sum() / max(1, cov.sum()), got

    def make_orders(s):
        """One order for each of the 54 sectors, good from its middle and its corners, near and far."""
        s.orders = []
        R = s.radius
        for k in range(NSECT):
            eyes = [sector_dir(k) * R * 2.2, sector_dir(k) * R * 5]
            eyes += [sector_dir(k, da, db) * R * 3.5 for da in (-.25, .25) for db in (-.25, .25)]
            if s.near:
                eyes += [sector_dir(k) * R * 1.0, sector_dir(k) * R * 0.6]
            s.orders.append(s.order_from(eyes))

    def pack(s):
        b = struct.pack('<HHHH', len(s.v), len(s.f), int(s.radius), 0)
        for x, y, z in s.v:
            b += struct.pack('<hhh', int(x), int(y), int(z))
        for ids, col, bias, two, n in s.f:
            nn = [int(round(c * 120)) + 128 for c in n]
            b += bytes([len(ids), col, bias | (128 if two else 0), nn[0], nn[1], nn[2], 0, 0]) + struct.pack('<8H', *(ids + [0] * (8 - len(ids))))
        for o in s.orders:
            assert len(o) == len(s.f)
            b += bytes(o)
        return b


def build_models(verbose=True):
    import random
    out = []
    rnd = random.Random(5)
    for name, fn, lods, near in models.MODELS:
        for lod in range(lods):
            m = Model(fn(lod), '%s%d' % (name, lod), near)
            m.make_orders()
            if verbose:
                errs = []
                for i in range(40):
                    d = np.array([rnd.gauss(0, 1) for _ in range(3)])
                    eye = d / np.linalg.norm(d) * m.radius * rnd.uniform(1.6 if not near else 0.7, 6)
                    errs.append(m.wrong(m.orders[sector_of(eye)], eye)[0])
                print('%-10s %3d corners %3d faces, radius %5.1f m, order wrong: mean %.2f%%, worst %.1f%%' % (
                    m.name, len(m.v), len(m.f), m.radius / UNIT, 100 * sum(errs) / len(errs), 100 * max(errs)))
            out.append(m)
    return out


# ---------------------------------------------------------------- the font
EXTRA = {',': [0, 0, 0, 0, 6, 4, 8], '(': [2, 4, 8, 8, 8, 4, 2], ')': [8, 4, 2, 2, 2, 4, 8], '%': [24, 25, 2, 4, 8, 19, 3],
         '>': [8, 4, 2, 1, 2, 4, 8], '<': [2, 4, 8, 16, 8, 4, 2], '=': [0, 0, 31, 0, 31, 0, 0], '?': [14, 17, 1, 2, 4, 0, 4],
         '*': [0, 4, 21, 14, 21, 4, 0], '#': [10, 10, 31, 10, 31, 10, 10], ';': [0, 12, 12, 0, 12, 4, 8], '_': [0, 0, 0, 0, 0, 0, 31],
         '&': [12, 18, 20, 8, 21, 18, 13], '"': [10, 10, 10, 0, 0, 0, 0], '[': [14, 8, 8, 8, 8, 8, 14], ']': [14, 2, 2, 2, 2, 2, 14],
         '^': [0, 4, 14, 31, 0, 0, 0], '\\': [0, 0, 31, 14, 4, 0, 0], '@': [0, 14, 14, 14, 14, 14, 0]}


def font():
    """The MaTouch games' 5x7 font (characters 32 to 95), with the signs it lacks. ^ and \\ are arrows up and down, @ a block."""
    d = bytearray(open(os.path.join(HERE, 'font5x7.bin'), 'rb').read())
    for ch, rows in EXTRA.items():
        o = (ord(ch) - 32) * 7
        if not any(d[o:o + 7]):
            d[o:o + 7] = bytes(rows)
    return bytes(d)


# ---------------------------------------------------------------- the planets
def _noise_lattice():
    return np.random.RandomState(7).rand(16, 16, 16)


def noise(lat, x, y, z):
    x, y, z = x % 16, y % 16, z % 16
    xi, yi, zi = x.astype(int), y.astype(int), z.astype(int)
    xf, yf, zf = x - xi, y - yi, z - zi
    out = 0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                wgt = (xf if dx else 1 - xf) * (yf if dy else 1 - yf) * (zf if dz else 1 - zf)
                out = out + wgt * lat[(xi + dx) % 16, (yi + dy) % 16, (zi + dz) % 16]
    return out


def planet(kind, W, H, r, ring=None, tilt=0.3, seed=0):
    """A planet lit from the upper right, as RGB with the sky left black, and its mask."""
    lat = _noise_lattice()
    cx, cy = W / 2, H / 2
    Y, X = np.mgrid[0:H, 0:W]
    nx = (X + .5 - cx) / r
    ny = -(Y + .5 - cy) / r
    rr = nx * nx + ny * ny
    disc = rr < 1
    nz = -np.sqrt(np.clip(1 - rr, 0, 1))
    L = np.array((0.62, 0.55, -0.56)); L /= np.linalg.norm(L)
    d = nx * L[0] + ny * L[1] + nz * L[2]
    bay = np.array([[0, 2], [3, 1]])[Y % 2, X % 2] / 4.0
    lv = np.clip(np.floor(np.clip(d * 1.25 + 0.12, 0, 0.999) * 5 + bay * 0.9), 0, 4).astype(int)
    shade = np.array([0.07, 0.3, 0.55, 0.8, 1.0])[lv]
    u = nx * math.cos(tilt) + ny * math.sin(tilt)
    v = -nx * math.sin(tilt) + ny * math.cos(tilt)
    o = seed * 3.7
    col = np.zeros((H, W, 3))
    if kind in ('gas', 'gasblue'):
        pal = np.array([(206, 170, 120), (176, 128, 86), (226, 200, 160), (150, 96, 70), (214, 180, 132), (188, 146, 104)], float)
        if kind == 'gasblue':
            pal = pal[:, ::-1] * np.array([0.8, 0.95, 1.0])
        w = noise(lat, u * 3 + 3 + o, v * 16 + 5, nz * 3 + 1) * 1.6
        bi = np.floor((v + 1) * 7 + w).astype(int) % len(pal)
        col = pal[bi]
        spot = ((u - 0.25) / 0.2) ** 2 + ((v + 0.3) / 0.09) ** 2 < 1
        col[spot] = pal[3] * np.array([1.3, 1.0, 0.85])
    else:
        n1 = noise(lat, u * 3.2 + 2 + o, v * 3.2 + 7, nz * 3.2 + 4) * 0.65 + noise(lat, u * 8 + 1 + o, v * 8 + 3, nz * 8) * 0.35
        n2 = noise(lat, u * 5 + 9 + o, v * 9 + 2, nz * 5 + 6)
        if kind == 'blue':
            col[:] = (30, 74, 150)
            col[n1 > 0.5] = (40, 100, 172)
            col[n1 > 0.56] = (70, 130, 80)
            col[n1 > 0.64] = (128, 140, 84)
            col[n1 > 0.72] = (150, 126, 96)
            col[np.abs(v) > 0.86 - n1 * 0.12] = (226, 232, 240)
            col[n2 > 0.66] = (236, 238, 244)
        elif kind == 'desert':
            col[:] = (196, 120, 70)
            col[n1 > 0.45] = (214, 150, 90)
            col[n1 > 0.56] = (170, 96, 60)
            col[n1 > 0.68] = (128, 76, 56)
            col[np.abs(v) > 0.93 - n1 * 0.08] = (236, 226, 214)
            col[n2 > 0.74] = (232, 200, 160)
        else:   # ice
            col[:] = (176, 206, 226)
            col[n1 > 0.46] = (214, 232, 240)
            col[n1 > 0.58] = (130, 170, 204)
            col[n1 > 0.7] = (96, 130, 176)
            col[n2 > 0.7] = (244, 248, 252)
    img = col * shade[..., None]
    if kind in ('blue', 'ice'):
        rim = (rr > 0.9) & (d > 0)
        img[rim] = img[rim] * 0.6 + np.array([80, 140, 230]) * 0.4
    out = np.zeros((H, W, 3))
    mask = np.zeros((H, W), bool)
    if ring:
        k, r0, r1, roll = ring
        dx, dy = X + .5 - cx, Y + .5 - cy
        ru = (dx * math.cos(roll) + dy * math.sin(roll)) / r
        rv = (-dx * math.sin(roll) + dy * math.cos(roll)) / (r * k)
        rho = np.hypot(ru, rv)
        band = np.floor(rho * 14).astype(int)
        on = (rho > r0) & (rho < r1) & (band % 5 != 3)
        rc = np.array([(196, 176, 140), (160, 140, 110), (214, 198, 166), (120, 104, 84), (180, 160, 128)], float)[band % 5]
        rc[(ru < -0.2) & (np.abs(rv * k) < 1) & (rv < 0.1)] *= 0.25        # the planet's shadow
        back = on & (rv < 0)
        frontr = on & (rv >= 0)
        out[back] = rc[back]
        mask |= back
    out[disc] = img[disc]
    mask |= disc
    if ring:
        out[frontr] = rc[frontr]
        mask |= frontr
    return np.clip(out, 0, 255).astype(np.uint8), mask


# name, kind, width, height, the disc's radius, rings
PLANETS = [('BLUE', 'blue', 128, 128, 62, None, 0.3, 0), ('DESERT', 'desert', 128, 128, 62, None, -0.2, 2), ('ICE', 'ice', 128, 128, 62, None, 0.5, 5),
           ('GAS', 'gasblue', 128, 128, 62, None, 0.2, 1), ('RINGED', 'gas', 216, 128, 48, (0.3, 1.32, 2.15, -0.28), -0.28, 0)]


def pictures():
    """Every planet, to one palette of 255 colours (0 is the sky showing through)."""
    from PIL import Image
    made = [planet(kind, W, H, r, ring, tilt, seed) for name, kind, W, H, r, ring, tilt, seed in PLANETS]
    strip = Image.new('RGB', (sum(m[0].shape[1] for m in made), 128))
    x = 0
    for img, mask in made:
        strip.paste(Image.fromarray(img, 'RGB'), (x, 0))
        x += img.shape[1]
    q = strip.quantize(255, method=Image.MEDIANCUT, dither=Image.NONE)
    pal = q.getpalette()[:765]
    idx = np.array(q)
    head = struct.pack('<H', len(made))
    body = b''
    off = 2 + 10 * len(made)
    x = 0
    for (name, kind, W, H, r, ring, tilt, seed), (img, mask) in zip(PLANETS, made):
        part = (idx[:, x:x + W].astype(int) + 1) * mask
        head += struct.pack('<HHHI', W, H, r, off + len(body))
        body += part.astype(np.uint8).tobytes()
        x += W
    return bytes([0, 0, 0] + pal), head + body


def texts():
    lines = open(os.path.join(HERE, 'texts.txt')).read().split('\n')
    if lines and lines[-1] == '':
        lines.pop()
    body = b''
    offs = []
    for t in lines:
        offs.append(len(body))
        body += t.encode('ascii')
    offs.append(len(body))
    return struct.pack('<H', len(lines)) + b''.join(struct.pack('<H', o) for o in offs) + body


def write_wad(lumps, name, var):
    head = b'CWAD' + struct.pack('<HH', len(lumps), 0)
    off = 8 + 16 * len(lumps)
    d = b''
    for n, data in lumps:
        d += n.ljust(8, b'\0') + struct.pack('<II', off, len(data))
        off += len(data)
    wad = head + d + b''.join(l[1] for l in lumps)
    os.makedirs(os.path.join(HERE, '..', 'data'), exist_ok=True)
    open(os.path.join(HERE, '..', 'data', name + '.wad'), 'wb').write(wad)
    with open(os.path.join(HERE, '..', name + '_wad.h'), 'w') as f:
        f.write('// %s.wad (tools/mkwad.py), %d bytes\nstatic const uint8_t %s[%d] = {\n' % (name, len(wad), var, len(wad)))
        for i in range(0, len(wad), 16):
            f.write('  ' + ', '.join('0x%02x' % b for b in wad[i:i + 16]) + ',\n')
        f.write('};\n')
    return wad


def main():
    ms = build_models()
    lumps = []
    colr = b''
    for name, r, g, b, glow in COLOURS:
        for sh in SHADES:
            k = 1.0 if glow else sh
            colr += bytes([int(r * k), int(g * k), int(b * k)])
    lumps.append((b'COLR', colr))
    lumps.append((b'SINT', b''.join(struct.pack('<h', int(round(4096 * math.sin(2 * math.pi * i / 1024)))) for i in range(1024))))
    lumps.append((b'FONT', font()))
    lumps.append((b'TEXT', texts()))
    body = struct.pack('<H', len(ms))
    packs = [m.pack() for m in ms]
    off = 2 + 4 * len(ms)
    for p in packs:
        body += struct.pack('<I', off)
        off += len(p)
    lumps.append((b'MESH', body + b''.join(packs)))
    palp, pics = pictures()
    lumps.append((b'PALP', palp))
    lumps.append((b'PICS', pics))
    wad = write_wad(lumps, 'lantern', 'lanternWad')
    with open(os.path.join(HERE, 'ids.txt'), 'w') as f:
        for i, c in enumerate(COLOURS):
            f.write('#define C_%s %d\n' % (c[0], i))
        f.write('#define NCOL %d\n' % NCOL)
        k = 0
        for name, fn, lods, near in models.MODELS:
            f.write('#define M_%s %d\n' % (name.upper(), k))
            k += lods
        for i, p in enumerate(PLANETS):
            f.write('#define P_%s %d\n' % (p[0], i))
        f.write('// corners in all: %d (largest model %d), faces in all: %d (largest %d)\n' % (
            sum(len(m.v) for m in ms), max(len(m.v) for m in ms), sum(len(m.f) for m in ms), max(len(m.f) for m in ms)))
    print('lantern.wad: %d bytes; %d models, %d corners, %d faces' % (len(wad), len(ms), sum(len(m.v) for m in ms), sum(len(m.f) for m in ms)))
    if '--sheet' in sys.argv:
        sheet(ms)


def sheet(ms):
    """Every model from three sides, drawn in its stored order, each pixel once: what the game shows."""
    from PIL import Image
    N = 128
    eyesd = [np.array(d, float) for d in ((0.5, 0.45, 0.75), (-0.8, 0.3, -0.5), (0.3, -0.6, 0.74))]
    im = Image.new('RGB', (N * 3 * 4, N * ((len(ms) + 3) // 4)), (10, 10, 16))
    L = np.array((0.55, 0.6, -0.58)); L /= np.linalg.norm(L)
    for mi, m in enumerate(ms):
        for ei, d in enumerate(eyesd):
            eye = d / np.linalg.norm(d) * m.radius * 3.0
            bad, got = m.wrong(m.orders[sector_of(eye)], eye, N)
            pic = np.zeros((N, N, 3), np.uint8) + 12
            f = -eye / np.linalg.norm(eye)
            up = [0, 1, 0] if abs(f[1]) < 0.9 else [1, 0, 0]
            r = np.cross(up, f); r /= np.linalg.norm(r)
            u = np.cross(f, r)
            lw = L[0] * r + L[1] * u + L[2] * f
            for k, (ids, col, bias, two, n) in enumerate(m.f):
                t = float(np.dot(n, lw)) * 127 * 120
                sh = 0 if t > 10200 else 1 if t > 5400 else 2 if t > 0 else 3 if t > -5400 else 4
                c = COLOURS[col]
                kk = 1.0 if c[4] else SHADES[sh]
                pic[got == k] = (int(c[1] * kk), int(c[2] * kk), int(c[3] * kk))
            im.paste(Image.fromarray(pic, 'RGB'), ((mi % 4) * N * 3 + ei * N, (mi // 4) * N))
    im.save(os.path.join(HERE, 'models.png'))


if __name__ == '__main__':
    main()
