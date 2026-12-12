#!/usr/bin/env python3
"""Writes the game's art file, data/tram.wad, and tram_wad.h for the sketch:
the colours, the sine table, the font, the cobbles, the skyline and the
models, each model with the order to draw its faces in from 96 directions
(32 round, 3 heights of the camera).

  ./mkwad.py                 # data/tram.wad, ../tram_wad.h, mesh_ids.txt
  ./mkwad.py --sheet         # also models.png, every model drawn in its stored order
"""
import math, os, struct, sys, heapq, random
import numpy as np
import meshlib, meshes

HERE = os.path.dirname(os.path.abspath(__file__))

# ---- the palette: name, r, g, b, glows (not dimmed at night) ----
COLOURS = [
    ('cobble', 125, 120, 114, 0), ('pave', 172, 166, 156, 0), ('cobbleL', 141, 136, 129, 0), ('cobbleD', 108, 104, 99, 0),
    ('white', 241, 238, 228, 0), ('water', 70, 112, 132, 0), ('trunk', 96, 72, 54, 0), ('leaf', 216, 144, 42, 0),
    ('iron', 42, 42, 46, 0), ('lampG', 255, 233, 176, 1), ('glass', 42, 52, 64, 0), ('glassL', 64, 80, 96, 0),
    ('wall0', 216, 200, 160, 0), ('wall1', 184, 106, 74, 0), ('wall2', 232, 224, 204, 0), ('wall3', 200, 154, 90, 0),
    ('wall4', 154, 168, 154, 0), ('wall5', 168, 84, 58, 0), ('wall6', 224, 208, 168, 0), ('wall7', 138, 154, 176, 0),
    ('wall8', 200, 184, 144, 0), ('wall9', 184, 68, 58, 0), ('trim', 242, 238, 226, 0), ('slate', 74, 79, 88, 0),
    ('woodG', 31, 74, 58, 0), ('woodN', 42, 58, 90, 0), ('woodB', 106, 42, 42, 0), ('woodK', 46, 46, 50, 0),
    ('woodT', 122, 90, 42, 0), ('gold', 224, 176, 48, 0), ('stallR', 200, 48, 42, 0), ('flowP', 224, 74, 106, 0),
    ('flowY', 240, 160, 48, 0), ('leafB', 226, 184, 60, 0), ('leafC', 200, 96, 42, 0), ('leafD', 122, 150, 70, 0),
    ('rail', 184, 188, 192, 0), ('mortar', 90, 87, 84, 0), ('plaza', 152, 146, 136, 0), ('chimney', 138, 74, 58, 0),
    ('paint', 28, 87, 200, 0), ('tyre', 22, 22, 26, 0), ('rim', 240, 240, 236, 0), ('chrome', 201, 204, 210, 0),
    ('carglass', 26, 42, 56, 0), ('trimK', 27, 28, 32, 0), ('headL', 255, 244, 200, 0), ('tailL', 196, 34, 28, 0),
    ('indic', 240, 138, 28, 0), ('stripeW', 244, 244, 240, 0), ('stripeY', 240, 192, 32, 0), ('flap', 200, 32, 28, 0),
    ('rally', 250, 226, 120, 0), ('tramY', 232, 184, 32, 0), ('tramC', 244, 240, 224, 0), ('tramR', 138, 141, 146, 0),
    ('tramB', 122, 28, 28, 0), ('tramW', 28, 42, 54, 0), ('vanG', 44, 106, 74, 0), ('plate', 244, 244, 240, 0),
    ('skin', 217, 164, 124, 0), ('skin1', 232, 184, 148, 0), ('skin2', 201, 143, 98, 0), ('skin3', 138, 90, 58, 0),
    ('skin4', 100, 64, 44, 0), ('hair', 58, 42, 32, 0), ('hair1', 26, 20, 16, 0), ('hair2', 106, 58, 32, 0),
    ('hair3', 216, 176, 96, 0), ('hair4', 170, 170, 170, 0), ('top', 45, 111, 158, 0), ('low', 42, 53, 80, 0),
    ('hem', 45, 111, 158, 0), ('hat', 90, 70, 52, 0), ('scarf', 200, 48, 42, 0), ('bag', 60, 42, 34, 0),
    ('shoe', 30, 30, 34, 0), ('eye', 26, 20, 16, 0), ('c_red', 184, 68, 58, 0), ('c_mustard', 224, 176, 48, 0),
    ('c_navy', 42, 58, 90, 0), ('c_forest', 74, 90, 74, 0), ('c_grey', 138, 138, 144, 0), ('c_brown', 106, 74, 52, 0),
    ('c_cream', 232, 224, 204, 0), ('c_blue', 42, 90, 168, 0), ('c_burg', 122, 42, 58, 0), ('c_teal', 60, 130, 130, 0),
    ('c_black', 42, 42, 46, 0), ('c_camel', 200, 160, 112, 0), ('litwin', 255, 226, 160, 1), ('pool', 92, 84, 68, 1),
    ('beam', 128, 120, 98, 1), ('mGreen', 60, 230, 90, 1), ('mYellow', 255, 214, 40, 1), ('redGlow', 255, 50, 40, 1),
    ('greenL', 58, 255, 122, 1), ('amberL', 255, 176, 32, 1), ('blueGlow', 60, 110, 255, 1), ('headLit', 255, 246, 214, 1),
    ('tailLit', 232, 40, 30, 1), ('paper', 240, 236, 224, 0), ('bread', 217, 164, 74, 0), ('lightoff', 44, 44, 48, 0),
    ('rallyK', 27, 28, 32, 0), ('bar', 60, 60, 66, 0), ('barL', 60, 110, 255, 1), ('barR', 60, 110, 255, 1),
    ('tlAR', 44, 44, 48, 0), ('tlAA', 44, 44, 48, 0), ('tlAG', 44, 44, 48, 0), ('tlBR', 44, 44, 48, 0),
    ('tlBA', 44, 44, 48, 0), ('tlBG', 44, 44, 48, 0), ('mark', 60, 230, 90, 1), ('mCap', 241, 238, 228, 1),
    ('shadow', 70, 68, 66, 0), ('skyline', 150, 160, 170, 0), ('spare2', 0, 0, 0, 0), ('spare3', 0, 0, 0, 0),
]
NCOL = len(COLOURS)
assert NCOL == 120, NCOL
IDX = {c[0]: i for i, c in enumerate(COLOURS)}
NELEV = 3
# the three heights the game tells apart (it cuts at slopes of 3/13 and 3/5): low, middle, high ends
EBAND = [tuple(math.radians(a) for a in t) for t in ((2, 5, 11), (15, 22, 29), (33, 40, 50))]


FAR16 = ('bench', 'fountain', 'bunting')


# ---- a model, as the art file holds it ----
class Model:
    def __init__(s, gm, name):
        s.name = name
        verts, vmap, faces = [], {}, []
        for pts, col, bias, grp, two in gm.f:
            ids = []
            for p in pts:
                q = (int(round(p[0] * 512)), int(round(p[1] * 512)), int(round(p[2] * 512)), grp)
                if q not in vmap:
                    vmap[q] = len(verts)
                    verts.append(q)
                if not ids or ids[-1] != vmap[q]:
                    ids.append(vmap[q])
            if len(ids) > 1 and ids[0] == ids[-1]:
                ids.pop()
            if len(ids) < 3:
                continue
            assert len(ids) <= 8, (name, len(ids))
            n = meshlib.newell([verts[i][:3] for i in ids])
            if np.linalg.norm(n) < .5:
                continue
            faces.append((ids, IDX[col], min(4, bias), two, n))
        s.v = np.array([v[:3] for v in verts], float)
        s.grp = [v[3] for v in verts]
        s.f = faces
        assert len(verts) <= 600 and len(faces) <= 255, (name, len(verts), len(faces))
        lo, hi = s.v.min(0), s.v.max(0)
        s.ymid = (lo[1] + hi[1]) / 2
        s.centre = np.array([0, s.ymid, 0])
        s.radius = float(np.linalg.norm(np.maximum(np.abs(lo), np.abs(hi)) - [0, s.ymid, 0]))
        s.orders = None

    # the faces as seen from eye: masks and depths on a small raster
    def raster(s, eye, N=128):
        eye = np.array(eye, float)
        f = s.centre - eye
        D = np.linalg.norm(f)
        f /= D
        r = np.cross([0, 1, 0], f)
        r /= np.linalg.norm(r)
        u = np.cross(f, r)
        p = s.v - eye
        cx, cy, cz = p @ r, p @ u, p @ f
        F = .46 * N * D / s.radius * .9
        out = {}
        ys, xs = np.mgrid[0:N, 0:N]
        for k, (ids, col, bias, two, n) in enumerate(s.f):
            if not two and np.dot(n, eye - s.v[ids[0]]) <= 0:
                continue
            if min(cz[i] for i in ids) < D * .05:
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

    def eye(s, yaw, elev, dist=4.0):
        d = dist * s.radius
        return s.centre + d * np.array([math.sin(yaw) * math.cos(elev), math.sin(elev), math.cos(yaw) * math.cos(elev)])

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
        # a pixel is wrong only if the colour differs
        col = np.array([f[1] * 8 + f[2] for f in s.f] + [-1])
        bad &= col[got] != col[truth]
        return bad.sum() / max(1, cov.sum())

    def make_orders(s, nyaw=32):
        """One order for each sector the game tells apart: nyaw round (32, or 16
        for a model only seen from afar), 3 heights. The sectors are the game's:
        32 of 11.25 degrees centred on their directions; with 16, sector j is the
        game's sectors 2j - 1 and 2j."""
        s.nyaw = nyaw
        s.orders = []
        step = 2 * math.pi / 32
        for e in range(NELEV):
            lo, mid, hi = EBAND[e]
            for k in range(nyaw):
                if nyaw == 32:
                    c, h = k * step, step / 2
                else:
                    c, h = (2 * k - .5) * step, step
                eyes = [s.eye(c, mid), s.eye(c - .7 * h, lo), s.eye(c + .7 * h, lo), s.eye(c - .7 * h, hi), s.eye(c + .7 * h, hi)]
                s.orders.append(s.order_from(eyes))

    def order_for(s, eye):
        """The stored order the game takes for an eye at this place."""
        d = np.array(eye, float) - s.centre
        k = int(round(math.atan2(d[0], d[2]) / (2 * math.pi) * 32)) % 32
        if s.nyaw == 16:
            k = ((k + 1) // 2) % 16
        t = d[1] / max(1e-9, math.hypot(d[0], d[2]))
        e = 0 if t < 3 / 13 else 1 if t < 3 / 5 else 2
        return s.orders[e * s.nyaw + k]

    def pack(s):
        b = struct.pack('<HHhHHH', len(s.v), len(s.f), int(s.ymid), int(s.radius), s.nyaw, 0)
        for (x, y, z), g in zip(s.v, s.grp):
            b += struct.pack('<hhhH', int(x), int(y), int(z), g)
        for ids, col, bias, two, n in s.f:
            nn = [int(round(c * 120)) + 128 for c in n]
            b += bytes([len(ids), col, bias | (128 if two else 0), nn[0], nn[1], nn[2], 0, 0]) + struct.pack('<8H', *(ids + [0] * (8 - len(ids))))
        for o in s.orders:
            b += bytes(o)
        return b


def build_models(verbose=True):
    out = []
    for name, fn, lods in meshes.MODELS:
        for l in range(lods):
            meshlib.LOD = l
            m = Model(fn(), '%s%d' % (name, l))
            # the plainest level of a model is only seen from afar: 16 directions round are enough
            m.make_orders(16 if (l == 2 or (lods > 1 and l == lods - 1 and name in FAR16)) else 32)
            # from anywhere round it, nearer and farther: how much goes wrong
            rnd = random.Random(1)
            w = []
            for t in range(24):
                yaw, el, dist = rnd.uniform(0, 2 * math.pi), rnd.uniform(.03, .75), rnd.choice([2.5, 4, 8])
                eye = m.eye(yaw, el, dist)
                w.append(m.wrong(m.order_for(eye), eye))
            if verbose:
                print('%-10s %3d corners %3d faces, %2d directions round, %5d bytes, wrong pixels: mean %.2f%%, worst %.1f%%' % (m.name, len(m.v), len(m.f), m.nyaw, len(m.pack()), np.mean(w) * 100, max(w) * 100))
            out.append(m)
    return out


def font_from_gt32():
    """The 5x7 font of GT 32's art file (characters 32 to 95), if it is at hand; else a blank one."""
    for p in (os.path.join(HERE, 'font5x7.bin'), os.path.join(HERE, '..', '..', 'CitySandbox', 'data', 'city.wad')):
        if os.path.exists(p):
            d = open(p, 'rb').read()
            if p.endswith('.bin'):
                return d
            n = struct.unpack_from('<H', d, 4)[0]
            for i in range(n):
                o = 8 + i * 16
                if d[o:o + 4] == b'FONT':
                    off, size = struct.unpack_from('<II', d, o + 8)
                    return d[off:off + size]
    return bytes(448)


def cobbles():
    """16 x 16 texels of four courses of four setts with their joints, then 8 x 8 setts without."""
    rnd = random.Random(5)
    fine = [0] * 256
    for row in range(4):
        for col in range(4):
            v = rnd.choice([1, 1, 2, 2, 3])
            for ty in range(4):
                for tx in range(4):
                    x = (col * 4 + tx + (2 if row % 2 else 0)) % 16
                    y = row * 4 + ty
                    fine[y * 16 + x] = 0 if (tx == 0 or ty == 0) else v
    coarse = [rnd.choice([1, 1, 2, 2, 3]) for _ in range(64)]
    return bytes(fine + coarse)


def skyline():
    """The far town against the sky, 256 columns round the horizon: roofs, gables, a few spires."""
    rnd = random.Random(12)
    h = [0] * 256
    x = 0
    while x < 256:
        w = rnd.randint(3, 7)
        base = rnd.randint(3, 7)
        kind = rnd.random()
        for i in range(w):
            if x + i < 256:
                v = base
                if kind < .5:
                    v = base + min(i, w - 1 - i)          # a gable
                elif kind > .93 and i == w // 2:
                    v = base + rnd.randint(7, 12)         # a spire
                h[x + i] = min(15, v)
        x += w
    return bytes(h)


def main():
    models = build_models()
    lumps = []
    lumps.append((b'COLR', bytes(v for c in COLOURS for v in c[1:4])))
    lumps.append((b'GLOW', bytes(c[4] for c in COLOURS)))
    lumps.append((b'SINT', b''.join(struct.pack('<h', int(round(4096 * math.sin(2 * math.pi * i / 1024)))) for i in range(1024))))
    lumps.append((b'FONT', font_from_gt32()))
    lumps.append((b'COBT', cobbles()))
    lumps.append((b'SKYL', skyline()))
    body = struct.pack('<H', len(models))
    packs = [m.pack() for m in models]
    off = 2 + 4 * len(models)
    for p in packs:
        body += struct.pack('<I', off)
        off += len(p)
    body += b''.join(packs)
    lumps.append((b'MESH', body))
    head = b'CWAD' + struct.pack('<HH', len(lumps), 0)
    off = 8 + 16 * len(lumps)
    d = b''
    for name, data in lumps:
        d += name.ljust(8, b'\0') + struct.pack('<II', off, len(data))
        off += len(data)
    wad = head + d + b''.join(l[1] for l in lumps)
    os.makedirs(os.path.join(HERE, '..', 'data'), exist_ok=True)
    open(os.path.join(HERE, '..', 'data', 'tram.wad'), 'wb').write(wad)
    with open(os.path.join(HERE, '..', 'tram_wad.h'), 'w') as f:
        f.write('// tram.wad (tools/mkwad.py), %d bytes\nstatic const uint8_t tramWad[%d] = {\n' % (len(wad), len(wad)))
        for i in range(0, len(wad), 16):
            f.write('  ' + ', '.join('0x%02x' % b for b in wad[i:i + 16]) + ',\n')
        f.write('};\n')
    with open(os.path.join(HERE, 'mesh_ids.txt'), 'w') as f:
        k = 0
        for name, fn, lods in meshes.MODELS:
            f.write('#define M_%s %d\n' % (name.upper(), k))
            k += lods
        f.write('#define M_COUNT %d\n' % k)
        f.write('// vertices in all: %d (largest model %d), faces in all: %d\n' % (sum(len(m.v) for m in models), max(len(m.v) for m in models), sum(len(m.f) for m in models)))
    print('tram.wad: %d bytes, %d models, %d corners, %d faces' % (len(wad), len(models), sum(len(m.v) for m in models), sum(len(m.f) for m in models)))
    if '--sheet' in sys.argv:
        sheet(models)


def sheet(models):
    """Every model drawn the way the game draws it: stored order, each pixel once."""
    from PIL import Image
    N = 128
    rgb = np.array([c[1:4] for c in COLOURS], float)
    sh = np.array([256, 230, 200, 169, 138]) / 256
    cols = 8
    rows = (len(models) + cols - 1) // cols
    img = np.zeros((rows * N, cols * N, 3), np.uint8)
    img[:] = (150, 165, 180)
    Lv = np.array([-.5, .8, -.35])
    Lv /= np.linalg.norm(Lv)
    for i, m in enumerate(models):
        eye = m.eye(2.5 + (i % 3) * .5, .35, 3.2)
        ras, D = m.raster(eye, N)
        got = np.full((N, N), -1)
        for k in m.order_for(eye):
            if k in ras:
                x0, y0, x1, y1, mk, d = ras[k]
                g = got[y0:y1 + 1, x0:x1 + 1]
                g[mk & (g < 0)] = k
        tile = img[(i // cols) * N:(i // cols + 1) * N, (i % cols) * N:(i % cols + 1) * N]
        for k, (ids, col, bias, two, n) in enumerate(m.f):
            d = float(np.dot(n, Lv))
            s = 0 if d > .7 else 1 if d > .4 else 2 if d > .08 else 3 if d > -.3 else 4
            tile[got == k] = np.clip(rgb[col] * sh[min(4, s + bias)], 0, 255)
    Image.fromarray(img).resize((cols * N * 2, rows * N * 2), Image.NEAREST).save(os.path.join(HERE, 'models.png'))


if __name__ == '__main__':
    main()
