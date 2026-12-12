"""Polygon meshes for the game's art file: faces of 3 to 8 corners with a
palette colour, built from boxes, tapered boxes, lathes and lofted car hulls.
Lengths are metres here (x right, y up, z forward); the art file holds them
in the game's units, 24.8 fixed point with 1 unit = 0.5 m."""
import math
import numpy as np

LOD = 0          # 0 full detail, 1 mid distance, 2 far: read by the builders


def newell(p):
    p = np.asarray(p, float)
    n = np.zeros(3)
    for i in range(len(p)):
        a, b = p[i], p[(i + 1) % len(p)]
        n += [(a[1] - b[1]) * (a[2] + b[2]), (a[2] - b[2]) * (a[0] + b[0]), (a[0] - b[0]) * (a[1] + b[1])]
    l = np.linalg.norm(n)
    return n / l if l > 1e-12 else n


class GMesh:
    def __init__(s, core=(0, .6, 0)):
        s.f = []                 # faces: [pts, colour name, shade bias, group, two-sided]
        s.core = np.array(core, float)
        s.grp = 0

    def poly(s, pts, col, bias=0, ref=None, out=None, two=False, grp=None):
        """ref: a point the face looks away from; out: a direction it looks toward."""
        pts = [tuple(float(v) for v in p) for p in pts]
        n = newell(pts)
        if np.linalg.norm(n) < 1e-9:
            return s
        c = np.mean(np.array(pts), 0)
        d = np.array(out, float) if out is not None else c - (s.core if ref is None else np.array(ref, float))
        if np.dot(n, d) < 0:
            pts = pts[::-1]
        if isinstance(col, tuple):
            col, b2 = col
            bias += b2
        s.f.append([pts, col, bias, s.grp if grp is None else grp, two])
        return s

    def add(s, o, yaw=0.0, t=(0, 0, 0)):
        c, sn = math.cos(yaw), math.sin(yaw)
        for pts, col, bias, grp, two in o.f:
            s.f.append([[(x * c + z * sn + t[0], y + t[1], -x * sn + z * c + t[2]) for x, y, z in pts], col, bias, grp, two])
        return s

    def box(s, x0, x1, y0, y1, z0, z1, col, top=None, bottom=False, bias=0):
        ref = ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)
        q = lambda p, c=col: s.poly(p, c, bias, ref=ref)
        q([(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)])
        q([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)])
        q([(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)])
        q([(x1, y0, z0), (x1, y0, z1), (x1, y1, z1), (x1, y1, z0)])
        q([(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], top or col)
        if bottom:
            q([(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)])
        return s

    def tbox(s, cx, cz, xb, xt, y0, y1, zb, zt, col, bias=0, top=None):
        b = [(cx - xb, y0, cz - zb), (cx + xb, y0, cz - zb), (cx + xb, y0, cz + zb), (cx - xb, y0, cz + zb)]
        t = [(cx - xt, y1, cz - zt), (cx + xt, y1, cz - zt), (cx + xt, y1, cz + zt), (cx - xt, y1, cz + zt)]
        ref = (cx, (y0 + y1) / 2, cz)
        for i in range(4):
            j = (i + 1) % 4
            s.poly([b[i], b[j], t[j], t[i]], col, bias, ref=ref)
        s.poly(t, top or col, bias, ref=ref)
        return s

    def lathe(s, cx, cz, prof, col, n=8, cols=None, rot=0.0, cap=None):
        """Rings round a vertical axis: prof is [(y, r), ...] from the bottom up."""
        for k in range(len(prof) - 1):
            (y0, r0), (y1, r1) = prof[k], prof[k + 1]
            c = cols[k] if cols else col
            ring = lambda y, r: [(cx + r * math.cos(rot + 2 * math.pi * i / n), y, cz + r * math.sin(rot + 2 * math.pi * i / n)) for i in range(n)]
            if abs(y1 - y0) < 1e-6:
                s.poly(ring(y0, max(r0, r1)), c, out=(0, 1, 0))          # a flat cap
                continue
            a, b = ring(y0, r0), ring(y1, r1)
            for i in range(n):
                j = (i + 1) % n
                p = [a[i], a[j], b[j], b[i]]
                if r1 == 0:
                    p = [a[i], a[j], b[i]]
                if r0 == 0:
                    p = [a[i], b[j], b[i]]
                m = np.mean(np.array(p), 0)
                s.poly(p, c, ref=(cx, m[1], cz))
        return s

    def wheel(s, x, r, z, w, side=1, n=8, tyre='tyre', rim='rim', wall=None):
        """A wheel with its axle along x; side +1: its outer face looks toward +x."""
        xi, xo = x - side * w / 2, x + side * w / 2
        ring = lambda rr, xx: [(xx, r + rr * math.cos(2 * math.pi * (i + .5) / n), z + rr * math.sin(2 * math.pi * (i + .5) / n)) for i in range(n)]
        ref = (x, r, z)
        if LOD < 2:
            a, b = ring(r, xi), ring(r, xo)
            for i in range(n):
                j = (i + 1) % n
                s.poly([a[i], a[j], b[j], b[i]], tyre, ref=ref)
        s.poly(ring(r, xo), tyre, out=(side, 0, 0))
        e = side * .014
        if LOD == 0 and wall:
            s.poly(ring(r * .80, xo + e), wall, out=(side, 0, 0))
            e += side * .014
        if LOD < 2:
            s.poly(ring(r * .58, xo + e), rim, out=(side, 0, 0))
        if LOD == 0:
            s.poly(ring(r * .22, xo + e + side * .014), 'trimK', out=(side, 0, 0))
        return s


class Car(GMesh):
    """A hull lofted through stations (z, y0, y1, y2, wb, wm, wt): sill, belt and
    deck heights, and the half-widths at each."""

    def __init__(s, st, paint='paint', cols=None, cap=None):
        super().__init__()
        s.grp = 1
        if LOD == 2:
            st = [st[0], st[len(st) // 3], st[(2 * len(st)) // 3], st[-1]]
        s.st, s.paint = st, paint
        for a, b in zip(st, st[1:]):
            ra, rb = s.ring(a), s.ring(b)
            ref = (0, (a[1] + a[3]) / 2, (a[0] + b[0]) / 2)
            biases = [1, 0, 0, 0, 1]
            cc = cols or [paint] * 5
            for k in range(5):
                s.poly([ra[k], ra[k + 1], rb[k + 1], rb[k]], cc[k], biases[k], ref=ref)
        s.zr, s.zf = st[0][0], st[-1][0]
        s.poly(s.ring(st[0]), cap or paint, out=(0, 0, -1))
        s.poly(s.ring(st[-1]), cap or paint, out=(0, 0, 1))

    @staticmethod
    def ring(t):
        z, y0, y1, y2, wb, wm, wt = t
        return [(-wb, y0, z), (-wm, y1, z), (-wt, y2, z), (wt, y2, z), (wm, y1, z), (wb, y0, z)]

    def at(s, z):
        st = s.st
        z = min(max(z, st[0][0]), st[-1][0])
        for a, b in zip(st, st[1:]):
            if a[0] <= z <= b[0]:
                t = (z - a[0]) / (b[0] - a[0]) if b[0] > a[0] else 0
                return [a[i] + (b[i] - a[i]) * t for i in range(7)]

    def sx(s, z, y):
        _, y0, y1, y2, wb, wm, wt = s.at(z)
        if y <= y1:
            return wb + (wm - wb) * (y - y0) / (y1 - y0)
        return wm + (wt - wm) * (y - y1) / max(1e-6, y2 - y1)

    def cuts(s, z0, z1):
        zs = [z0] + [t[0] for t in s.st if z0 + 1e-6 < t[0] < z1 - 1e-6] + [z1]
        return list(zip(zs, zs[1:]))

    # --- details lying on the hull, a little proud of it ---
    def side(s, z0, z1, ya, yb, col, off=.016, sides=(-1, 1), lod=0):
        if LOD > lod:
            return
        for za, zb in s.cuts(z0, z1):
            belt = s.at((za + zb) / 2)[2]
            for lo, hi in ((ya, min(yb, belt)), (max(ya, belt), yb)):
                if hi - lo < 1e-6:
                    continue
                for sg in sides:
                    s.poly([(sg * (s.sx(za, lo) + off), lo, za), (sg * (s.sx(zb, lo) + off), lo, zb),
                            (sg * (s.sx(zb, hi) + off), hi, zb), (sg * (s.sx(za, hi) + off), hi, za)], col, out=(sg, 0, 0))

    def top(s, z0, z1, x0, x1, col, off=.016, lod=0):
        if LOD > lod:
            return
        for za, zb in s.cuts(z0, z1):
            ya, yb = s.at(za)[3] + off, s.at(zb)[3] + off
            s.poly([(x0, ya, za), (x1, ya, za), (x1, yb, zb), (x0, yb, zb)], col, out=(0, 1, 0))

    def front(s, x0, x1, ya, yb, col, off=.02, lod=0):
        if LOD > lod:
            return
        z = s.zf + off
        s.poly([(x0, ya, z), (x1, ya, z), (x1, yb, z), (x0, yb, z)], col, out=(0, 0, 1))

    def rear(s, x0, x1, ya, yb, col, off=.02, lod=0):
        if LOD > lod:
            return
        z = s.zr - off
        s.poly([(x0, ya, z), (x1, ya, z), (x1, yb, z), (x0, yb, z)], col, out=(0, 0, -1))

    def disc(s, x, y, z, r, col, n=8, axis='z', sg=1, lod=0):
        if LOD > lod:
            return
        if axis == 'z':
            s.poly([(x + r * math.cos(2 * math.pi * (i + .5) / n), y + r * math.sin(2 * math.pi * (i + .5) / n), z)
                    for i in range(n)], col, out=(0, 0, sg))
        else:
            s.poly([(x, y + r * math.cos(2 * math.pi * (i + .5) / n), z + r * math.sin(2 * math.pi * (i + .5) / n))
                    for i in range(n)], col, out=(sg, 0, 0))

    def part(s, x0, x1, y0, y1, z0, z1, col, lod=0, top=None):
        if LOD > lod:
            return
        s.box(x0, x1, y0, y1, z0, z1, col, top=top)

    def cabin(s, cs, roof=None, glass='carglass', pillars=(), frame=None):
        """cs: (z, yb, yt, wl, wu) from the rear window's foot to the windscreen's."""
        roof = roof or s.paint
        # the cabin stands on the deck: a station wherever the hull has one, each foot on the deck
        zs = sorted(set([c[0] for c in cs] + [t[0] for t in s.st if cs[0][0] < t[0] < cs[-1][0]]))
        fit = []
        for z in zs:
            for a, b in zip(cs, cs[1:]):
                if a[0] <= z <= b[0]:
                    t = (z - a[0]) / (b[0] - a[0])
                    c = [a[i] + (b[i] - a[i]) * t for i in range(5)]
                    break
            h = s.at(z)
            yb2 = h[3] + .004
            fit.append((z, yb2, max(c[2], yb2 + .02), min(c[3], h[6]), min(c[4], h[6])))
        glassy = (cs[1][0], cs[-2][0])
        cs = fit
        ring = lambda t: [(-t[3], t[1], t[0]), (-t[4], t[2], t[0]), (t[4], t[2], t[0]), (t[3], t[1], t[0])]
        n = len(cs)
        for i, (a, b) in enumerate(zip(cs, cs[1:])):
            ra, rb = ring(a), ring(b)
            ref = (0, (a[1] + b[1]) / 2, (a[0] + b[0]) / 2)
            topc = glass if (b[0] <= glassy[0] + 1e-6 or a[0] >= glassy[1] - 1e-6) else roof
            s.poly([ra[0], ra[1], rb[1], rb[0]], glass, ref=ref)
            s.poly([ra[1], ra[2], rb[2], rb[1]], topc, ref=ref)
            s.poly([ra[2], ra[3], rb[3], rb[2]], glass, ref=ref)
        s.cs = cs
        if LOD < 2:
            for z0, z1 in pillars:
                a, b = s.cab_at(z0), s.cab_at(z1)
                for sg in (-1, 1):
                    s.poly([(sg * (a[3] + .014), a[1], z0), (sg * (b[3] + .014), b[1], z1),
                            (sg * (b[4] + .014), b[2], z1), (sg * (a[4] + .014), a[2], z0)], frame or roof, out=(sg, .3, 0))
        return s

    def cab_at(s, z):
        cs = s.cs
        z = min(max(z, cs[0][0]), cs[-1][0])
        for a, b in zip(cs, cs[1:]):
            if a[0] <= z <= b[0]:
                t = (z - a[0]) / (b[0] - a[0])
                return [a[i] + (b[i] - a[i]) * t for i in range(5)]

    def wheels(s, zf, zr, r=.33, w=.24, rim='rim', wall=None, inset=.07):
        """Each wheel is a thin cylinder standing proud of the hull's side, over a dark
        arch, and the foot of the tyre under the sill: nothing passes through the hull."""
        for z in (zf, zr):
            t = s.at(z)
            wm, y0 = t[5], t[1]
            for sg in (-1, 1):
                if LOD == 0:
                    s.disc(sg * (wm + .012), r, z, r + .055, 'trimK', axis='x', sg=sg)
                s.grp = 0
                if LOD < 2:
                    s.wheel(sg * (wm + .014 + inset / 2), r, z, inset, side=sg, rim=rim, wall=wall, n=8 if LOD == 0 else 6)
                    a, b = sorted((sg * (wm - w + inset), sg * (wm + .002)))
                    s.box(a, b, 0, y0 - .012, z - r * .78, z + r * .78, 'tyre')
                s.grp = 1
            if LOD == 2:
                s.grp = 0
                s.box(-wm + .04, wm - .04, 0, y0 - .012, z - r * .8, z + r * .8, 'tyre')
                s.grp = 1
        return s
