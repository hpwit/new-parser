"""The models of Far Lantern, in metres, nose (or the station's dock) to +z, y up.

Every model is made of convex parts that touch but never pass through one
another, so that one order of its faces is right from a whole range of
directions (mkwad.py works those orders out). Lights, windows and stripes are
single faces standing a few centimetres off the part they are on."""
import math
import numpy as np
from scipy.spatial import ConvexHull


class Geo:
    def __init__(s):
        s.f = []          # (corners, colour, normal)

    def convex(s, pts, col, over=None, skip=None):
        """The convex hull of pts. over: [(test(normal), colour)], the last match wins;
        skip: test(normal) for faces to leave out (hidden against another part)."""
        P = np.array(pts, float)
        hull = ConvexHull(P)
        groups = {}
        for simp, eq in zip(hull.simplices, hull.equations):
            key = tuple(np.round(eq, 5) + 0.0)
            groups.setdefault(key, set()).update(int(i) for i in simp)
        for key in sorted(groups):
            n = np.array(key[:3])
            n = n / np.linalg.norm(n)
            ids = sorted(groups[key])
            c = P[ids].mean(0)
            a = np.cross(n, [1.0, 0, 0])
            if np.linalg.norm(a) < 0.3:
                a = np.cross(n, [0, 1.0, 0])
            a = a / np.linalg.norm(a)
            b = np.cross(n, a)
            ring = [ids[k] for k in np.argsort([math.atan2((P[i] - c) @ b, (P[i] - c) @ a) for i in ids])]
            # leave out corners on a straight line
            out = []
            for k in range(len(ring)):
                p0, p1, p2 = P[ring[k - 1]], P[ring[k]], P[ring[(k + 1) % len(ring)]]
                if np.linalg.norm(np.cross(p1 - p0, p2 - p1)) > 1e-7:
                    out.append(ring[k])
            if len(out) < 3:
                continue
            if skip and skip(n):
                continue
            colour = col
            for test, c2 in over or []:
                if test(n):
                    colour = c2
            pts3 = [tuple(P[i]) for i in out]
            while len(pts3) > 8:                       # a face has 8 corners at most
                s.f.append((pts3[:8], colour, n))
                pts3 = [pts3[0]] + pts3[7:]
            s.f.append((pts3, colour, n))
        return s

    def box(s, x0, x1, y0, y1, z0, z1, col, **kw):
        return s.convex([(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)], col, **kw)

    def quad(s, pts, col, n):
        n = np.array(n, float)
        s.f.append(([tuple(p) for p in pts], col, n / np.linalg.norm(n)))
        return s

    def add(s, o, R=None, t=(0, 0, 0)):
        R = np.eye(3) if R is None else np.array(R, float)
        t = np.array(t, float)
        for pts, col, n in o.f:
            s.f.append(([tuple(np.array(p) @ R.T + t) for p in pts], col, n @ R.T))
        return s

    def mirrored(s):
        m = Geo()
        k = np.array([-1.0, 1, 1])
        for pts, col, n in s.f:
            m.f.append(([tuple(np.array(p) * k) for p in pts], col, n * k))
        return m

    def both(s, o):
        return s.add(o).add(o.mirrored())


def rz(a):
    c, sn = math.cos(a), math.sin(a)
    return [[c, -sn, 0], [sn, c, 0], [0, 0, 1]]


def hexsec(z, w, h):
    return [(-w, 0, z), (-w * 0.6, h, z), (w * 0.6, h, z), (w, 0, z), (w * 0.6, -h * 0.6, z), (-w * 0.6, -h * 0.6, z)]


def down(n): return n[1] < -0.3
def back(n): return n[2] < -0.9
def front(n): return n[2] > 0.9


# ---------------------------------------------------------------- the Kestrel
def kestrel(lod=0):
    """The player's ship, and the traders': 20 m long, 20 m across the wings."""
    g = Geo()
    g.convex(hexsec(10, 0.35, 0.25) + hexsec(4, 2.6, 1.3) + hexsec(-8, 3.6, 1.6), 'HULL', over=[(down, 'HULL2'), (back, 'DARK')])
    w = Geo()
    w.convex([(2.78, y, 2.5) for y in (-0.3, 0.3)] + [(3.59, y, -7.2) for y in (-0.3, 0.3)] +
             [(9.5, y, -4.2) for y in (-0.12, 0.12)] + [(9.5, y, -7.8) for y in (-0.12, 0.12)], 'HULL2')
    if lod == 0:
        w.box(9.52, 10.3, -0.45, 0.45, -8.6, -2.8, 'STRIPE')
        w.box(1.0, 2.8, -0.7, 0.7, -9.8, -8.03, 'DARK', over=[(back, 'JET')])
        w.convex([(1.45, 1.5, -3.5), (1.75, 1.5, -3.5), (1.45, 1.62, -7.9), (1.75, 1.62, -7.9),
                  (2.9, 4.3, -6.6), (3.05, 4.3, -6.6), (2.9, 4.3, -8.3), (3.05, 4.3, -8.3)], 'HULL')
    g.both(w)
    if lod == 0:
        g.convex([(-0.7, 1.33, 3.9), (0.7, 1.33, 3.9), (-0.95, 1.4, 1.0), (0.95, 1.4, 1.0),
                  (-0.5, 2.0, 3.0), (0.5, 2.0, 3.0), (-0.7, 2.15, 1.2), (0.7, 2.15, 1.2)], 'GLASS')
        g.quad([(-0.5, 1.41, 0.6), (0.5, 1.41, 0.6), (0.5, 1.66, -7.9), (-0.5, 1.66, -7.9)], 'STRIPE', (0, 1, 0.03))
    return g


# ---------------------------------------------------------------- the Dart
def dart(lod=0):
    """A pirate: a narrow body on a wide delta wing."""
    g = Geo()
    g.convex(hexsec(9, 0.2, 0.15) + hexsec(1, 1.5, 0.9) + hexsec(-6, 2.3, 1.0), 'RED', over=[(down, 'RED2'), (back, 'PIRK')])
    w = Geo()
    w.convex([(1.58, y, 0.8) for y in (-0.2, 0.2)] + [(2.36, y, -6.0) for y in (-0.2, 0.2)] +
             [(8.5, y, -6.6) for y in (-0.06, 0.06)] + [(8.5, y, -8.2) for y in (-0.06, 0.06)], 'PIRK')
    if lod == 0:
        w.box(8.52, 8.9, -0.9, 0.9, -8.4, -5.5, 'RED')
    g.both(w)
    if lod == 0:
        g.box(-1.2, 1.2, -0.5, 0.6, -7.2, -6.03, 'PIRK', over=[(back, 'JETO')])
        g.convex([(-0.3, 0.62, 4.5), (0.3, 0.62, 4.5), (-0.7, 0.95, 1.2), (0.7, 0.95, 1.2),
                  (-0.25, 1.05, 3.2), (0.25, 1.05, 3.2), (-0.55, 1.5, 1.35), (0.55, 1.5, 1.35)], 'GOLD')
    return g


# ---------------------------------------------------------------- the Hauler
def hauler(lod=0):
    """A freighter: a cab, a spine, eight boxes of cargo, three engines."""
    g = Geo()
    cab = [(x, y, 13) for x in (-1.0, 1.0) for y in (-0.6, 0.9)] + [(x, y, z) for x in (-1.8, 1.8) for y in (-1.6, 1.8) for z in (11, 8)]
    g.convex(cab, 'YELLOW', over=[(lambda n: n[1] > 0.3 and n[2] > 0.3, 'GLASS'), (back, 'DARK')])
    g.box(-0.6, 0.6, -0.6, 0.6, -9, 7.98, 'DARK', skip=lambda n: abs(n[2]) > 0.9)
    cols = ['TEAL', 'RUST', 'CREAM', 'BLUE', 'RUST', 'TEAL', 'CREAM', 'BLUE']
    if lod == 0:
        k = 0
        for i in range(4):
            z1 = 7.4 - i * 4.0
            for sx in (1, -1):
                x0, x1 = (0.62, 3.2) if sx > 0 else (-3.2, -0.62)
                g.box(x0, x1, -1.5, 1.5, z1 - 3.6, z1, cols[k % 8])
                k += 1
    else:
        g.box(0.62, 3.2, -1.5, 1.5, -8.2, 7.4, 'TEAL')
        g.box(-3.2, -0.62, -1.5, 1.5, -8.2, 7.4, 'RUST')
    g.box(-2.6, 2.6, -1.9, 1.9, -12.5, -9.02, 'HULL2')
    for x in (-1.6, 0, 1.6):
        g.quad([(x - 0.6, -0.6, -12.56), (x + 0.6, -0.6, -12.56), (x + 0.6, 0.6, -12.56), (x - 0.6, 0.6, -12.56)], 'JETO', (0, 0, -1))
    return g


# ---------------------------------------------------------------- the station
def station(lod=0):
    """A wheel 256 m across: the hub with its dock to +z, four spokes, a ring of sixteen rooms."""
    g = Geo()

    def octa(z, ap):
        r = ap / math.cos(math.pi / 8)
        return [(r * math.cos(math.pi / 8 + k * math.pi / 4), r * math.sin(math.pi / 8 + k * math.pi / 4), z) for k in range(8)]
    if lod == 0:
        g.convex(octa(30, 27) + octa(22, 34) + octa(-22, 34) + octa(-30, 26), 'HULL', over=[(front, 'HULL2'), (back, 'DARK')])
        g.quad([(-18, -5, 30.5), (18, -5, 30.5), (18, 5, 30.5), (-18, 5, 30.5)], 'SLOT', (0, 0, 1))
        g.quad([(-25, -1.5, 30.5), (-22, -1.5, 30.5), (-22, 1.5, 30.5), (-25, 1.5, 30.5)], 'LAMPG', (0, 0, 1))
        g.quad([(22, -1.5, 30.5), (25, -1.5, 30.5), (25, 1.5, 30.5), (22, 1.5, 30.5)], 'LAMPR', (0, 0, 1))
    else:
        g.convex(octa(30, 34) + octa(-30, 34), 'HULL', over=[(front, 'SLOT'), (back, 'DARK')])
    N = 16
    h = math.tan(math.pi / N)
    r0, r1, d = 106.0, 128.0, 12.0
    for i in range(N):
        seg = Geo()
        seg.convex([(sx * r * h, r, z) for sx in (-1, 1) for r in (r0, r1) for z in (-d, d)], 'HULL' if i % 2 == 0 else 'HULL2',
                   skip=lambda n: abs(n[0]) > 0.9)
        if lod == 0:
            lit = 'WINDOW' if i % 3 else 'WINOFF'
            seg.quad([(-6, 113, d + 0.5), (6, 113, d + 0.5), (6, 119, d + 0.5), (-6, 119, d + 0.5)], lit, (0, 0, 1))
        g.add(seg, rz(i * 2 * math.pi / N))
    for i in range(4):
        sp = Geo().box(-4, 4, 34.3, 105.7, -4, 4, 'HULL2', skip=lambda n: abs(n[1]) > 0.9)
        g.add(sp, rz(math.pi / 4 + i * math.pi / 2))
    if lod == 0:
        g.box(-2, 2, -2, 2, -62, -30.3, 'DARK', skip=front)
        pan = Geo().box(2.3, 72, -0.5, 0.5, -60, -42, 'SOLAR')
        g.both(pan)
    return g


# ---------------------------------------------------------------- rocks and cargo
def rock(seed):
    import random
    rnd = random.Random(seed)
    t = (1 + 5 ** 0.5) / 2
    v = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    pts = [tuple(np.array(p) / np.linalg.norm(p) * rnd.uniform(0.72, 1.0)) for p in v]
    g = Geo()
    g.convex(pts, 'ROCK1', over=[(lambda n: (int(n[0] * 7 + n[1] * 13 + n[2] * 5 + 40) % 3) == 1, 'ROCK2'),
                                 (lambda n: (int(n[0] * 7 + n[1] * 13 + n[2] * 5 + 40) % 3) == 2, 'ROCK3')])
    return g


def canister():
    """A drum of cargo, 3 m long, tumbling where its ship or its rock went up."""
    ring = lambda z: [(math.cos(k * math.pi / 3), math.sin(k * math.pi / 3), z) for k in range(6)]
    g = Geo()
    g.convex(ring(1.5) + ring(-1.5), 'CAN', over=[(lambda n: abs(n[2]) > 0.9, 'STRIPE')])
    return g


# name, maker, levels of detail, eyes close by (the player flies inside the station's ring)
MODELS = [('kestrel', kestrel, 2, False), ('dart', dart, 2, False), ('hauler', hauler, 2, False), ('station', station, 2, True),
          ('rock_a', lambda lod=0: rock(3), 1, False), ('rock_b', lambda lod=0: rock(8), 1, False), ('can', lambda lod=0: canister(), 1, False)]
