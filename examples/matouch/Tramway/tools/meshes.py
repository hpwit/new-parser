"""The game's models: the hot hatch (also the city cars and the police car),
the van, the tram, the scooter with its rider, the people, and the street's
furniture. Each is built three times, for the three levels of detail."""
import math
import meshlib
from meshlib import GMesh, Car


def L():
    return meshlib.LOD


# ------------------------------------------------------------------ vehicles
def hatch():
    st = [(-1.85, .40, .74, .92, .74, .84, .78),
          (-1.75, .30, .76, .94, .78, .86, .80),
          (-.60, .26, .74, .92, .80, .87, .80),
          (.60, .26, .72, .88, .80, .87, .78),
          (1.55, .28, .68, .78, .78, .85, .72),
          (1.88, .34, .60, .68, .72, .78, .66)]
    c = Car(st)
    c.cabin([(-1.82, .92, .96, .78, .74), (-1.52, .92, 1.38, .78, .62), (-.05, .90, 1.38, .78, .62),
             (.62, .86, .88, .78, .74)], pillars=[(-.78, -.66), (-1.52, -1.38), (-.10, -.02)])
    c.side(-1.80, 1.83, .27, .40, 'trimK', lod=1)                            # the sills
    c.part(-.62, .62, 1.38, 1.42, -1.78, -1.46, 'trimK', lod=1)             # the roof spoiler
    c.part(-.84, .84, .28, .40, 1.885, 1.99, 'trimK', lod=1)                 # bumpers
    c.part(-.82, .82, .30, .42, -1.96, -1.855, 'trimK', lod=1)
    c.front(-.46, .46, .50, .62, 'trimK')
    for sg in (-1, 1):
        c.front(sg * .61 - .13, sg * .61 + .13, .48, .62, 'headL', lod=1)
        c.rear(sg * .62 - .15, sg * .62 + .15, .66, .80, 'tailL', lod=2)
        c.rear(sg * .62 - .15, sg * .62 + .15, .80, .86, 'indic')
        c.part(sg * .94 - .05, sg * .94 + .05, .90, .97, .48, .56, 'trimK')         # mirrors
        c.part(sg * .78 - .08, sg * .78 + .08, .10, .27, -1.58, -1.54, 'flap')      # mud flaps
        for x in (.18, .44):                                                        # the rally lamps
            c.disc(sg * x, .52, 2.00, .095, 'rally')
            c.disc(sg * x, .52, 1.99, .115, 'rallyK')
    c.rear(-.22, .22, .52, .62, 'plate', lod=1)
    c.side(-1.70, 1.70, .46, .54, 'stripeW', lod=1)
    c.side(-1.70, 1.70, .56, .59, 'stripeY')
    c.side(-.70, -.68, .42, .74, 'trimK')
    c.side(.50, .52, .42, .72, 'trimK')
    c.part(-.02, .02, 1.38, 1.80, -.30, -.26, 'trimK')                       # the aerial
    # the police car's light bar: hidden on the other cars
    c.part(-.46, .46, 1.38, 1.44, -.62, -.42, 'bar', lod=1)
    c.part(-.44, -.06, 1.44, 1.56, -.60, -.44, 'barL', lod=1)
    c.part(.06, .44, 1.44, 1.56, -.60, -.44, 'barR', lod=1)
    c.wheels(1.22, -1.18, r=.30, w=.22)
    return c


def van():
    st = [(-2.30, .40, 1.10, 1.24, .88, .94, .92),
          (-2.20, .32, 1.10, 1.26, .92, .96, .94),
          (1.20, .32, 1.10, 1.26, .92, .96, .94),
          (2.05, .34, 1.00, 1.10, .90, .94, .86),
          (2.30, .42, .84, .92, .84, .88, .78)]
    c = Car(st)
    c.cabin([(-2.26, 1.26, 1.30, .92, .90), (-2.16, 1.26, 2.02, .92, .86), (.95, 1.26, 2.02, .92, .86),
             (1.80, 1.14, 1.18, .88, .84)], pillars=[(-2.16, .30), (.86, .95)])
    c.side(-2.25, 2.25, .33, .46, 'trimK', lod=1)
    c.side(-2.0, .2, .62, 1.10, 'vanG', lod=1)
    c.side(-1.7, -.1, .80, .92, 'stripeW', off=.03)
    c.part(-.92, .92, .32, .46, 2.305, 2.40, 'trimK', lod=1)
    c.part(-.92, .92, .32, .46, -2.40, -2.305, 'trimK', lod=1)
    c.front(-.40, .40, .56, .70, 'trimK')
    for sg in (-1, 1):
        c.front(sg * .64 - .13, sg * .64 + .13, .56, .70, 'headL', lod=1)
        c.rear(sg * .80 - .07, sg * .80 + .07, .56, 1.0, 'tailL', lod=2)
        c.part(sg * 1.03 - .05, sg * 1.03 + .05, 1.28, 1.44, 1.30, 1.38, 'trimK')
    c.rear(-.3, .3, .46, .56, 'plate', lod=1)
    c.rear(-.80, .80, 1.34, 1.92, 'carglass', lod=1)
    c.side(.84, .86, .46, 1.10, 'trimK')
    c.side(-.60, -.58, .46, 1.10, 'trimK')
    c.wheels(1.45, -1.40, r=.33, w=.22, rim='chrome')
    return c


def tram():
    """One car of the tram, 8.2 m long: the game couples two."""
    st = [(-4.10, .50, 1.40, 2.55, .86, .98, .90),
          (-3.75, .36, 1.40, 2.60, 1.08, 1.18, 1.10),
          (3.75, .36, 1.40, 2.60, 1.08, 1.18, 1.10),
          (4.10, .50, 1.40, 2.55, .86, .98, .90)]
    c = Car(st, cols=['tramY', 'tramC', 'tramR', 'tramC', 'tramY'], cap='tramC')
    for sg, f in ((1, c.front), (-1, c.rear)):
        f(-.86, .86, .50, 1.40, 'tramY', off=.012, lod=2)
    c.side(-3.9, 3.9, 1.36, 1.44, 'tramB', lod=1)
    c.side(-3.7, 3.7, .12, .40, 'trimK', lod=1)                       # the skirts over the bogies
    for i in range(6):
        z0 = -3.45 + i * 1.18
        door = i in (1, 4)
        if L() < 2:
            c.side(z0, z0 + .96, .50 if door else 1.52, 2.42, 'trimK' if door else 'tramW', off=.03)
            if door and L() == 0:
                c.side(z0 + .10, z0 + .86, 1.50, 2.36, 'tramW', off=.045)
    if L() == 2:
        c.side(-3.45, 3.45, 1.52, 2.42, 'tramW', lod=2, off=.03)
    for sg, lamp in ((1, 'headL'), (-1, 'tailL')):
        f = c.front if sg > 0 else c.rear
        f(-.78, .78, 1.52, 2.40, 'tramW', lod=1)
        f(-.44, .44, 2.42, 2.52, 'trimK')
        for sx in (-.62, .62):
            f(sx - .12, sx + .12, .72, .90, lamp, lod=1)
    if L() < 2:
        c.part(-.90, .90, 2.605, 2.80, -3.4, 3.4, 'tramR', lod=1)
        c.part(-.04, .04, 2.80, 3.48, -.60, -.52, 'iron')             # the pantograph
        c.part(-.55, .55, 3.48, 3.54, -.66, -.46, 'iron')
    for z in (-2.6, 2.6):
        c.grp = 0
        c.box(-1.0, 1.0, 0, .34, z - .9, z + .9, 'trimK')
        c.grp = 1
    return c


def scooter():
    m = GMesh(core=(0, .7, 0))
    lod = L()
    if lod < 2:
        for z in (.62, -.55):
            m.wheel(.0, .20, z, .12, side=1, rim='chrome', n=8 if lod == 0 else 6)
            m.poly([(-.065, .20 + .2 * math.cos(2 * math.pi * (i + .5) / 8), z + .2 * math.sin(2 * math.pi * (i + .5) / 8)) for i in range(8)], 'tyre', out=(-1, 0, 0))
        m.tbox(0, .52, .10, .07, .42, .98, .05, .04, 'paint')           # the leg shield
        m.box(-.14, .14, .40, .46, -.30, .47, 'paint', bias=1)
        m.tbox(0, -.50, .17, .15, .42, .62, .34, .30, 'paint')          # the tail
    else:
        m.box(-.14, .14, .0, .62, -.75, .75, 'paint')
    if lod == 0:
        m.box(-.15, .15, .62, .70, -.72, -.14, 'c_brown')
        m.box(-.30, .30, .98, 1.02, .46, .52, 'chrome')
        m.box(-.05, .05, .86, .96, .55, .58, 'headL')
        m.box(-.04, .04, .50, .56, -.86, -.84, 'tailL')
    if lod < 2:
        for sg in (-1, 1):                                              # the rider
            m.box(sg * .16 - .07, sg * .16 + .07, .47, .70, .05, .22, 'low')
            if lod == 0:
                m.box(sg * .16 - .07, sg * .16 + .07, .705, .83, -.235, .22, 'low')
                m.box(sg * .27 - .05, sg * .27 + .05, 1.00, 1.30, -.20, .44, 'top', bias=1)
    m.tbox(0, -.36, .17, .22, .70, 1.34, .11, .12, 'top')
    m.box(-.10, .10, 1.38, 1.62, -.44, -.24, 'skin')
    if lod < 2:
        m.box(-.118, .118, 1.48, 1.68, -.47, -.21, 'rim')               # a helmet
    if lod == 0:
        m.poly([(-.09, 1.50, -.20), (.09, 1.50, -.20), (.09, 1.60, -.20), (-.09, 1.60, -.20)], 'trimK', out=(0, 0, 1))
    return m


# -------------------------------------------------------------------- people
def person(woman=False):
    """Slots: skin, hair, top (coat or jacket), low (trousers or tights), hem (the
    coat's skirt), hat, scarf, bag. The game hides the slots a person does not
    wear and gives the others their colours. Groups 2 and 3 swing as they walk."""
    m = GMesh(core=(0, 1.0, 0))
    lod = L()
    hw = .15 if woman else .17
    sw = .20 if woman else .235
    for sg, g in ((-1, 2), (1, 3)):                                # legs and shoes
        m.grp = g
        x0, x1 = sorted((sg * .02, sg * (hw + .01)))
        if lod < 2:
            m.box(x0, x1, .09, .895 if not woman else .955, -.085, .085, 'low')
            if lod == 0:
                m.box(x0 - .005, x1 + .005, 0, .09, -.10, .17, 'shoe')
    if lod == 2:
        m.grp = 0
        m.box(-hw, hw, 0, .88, -.085, .085, 'low')
    m.grp = 0
    if woman:
        m.tbox(0, 0, hw + .12, hw + .03, .50, .96, .17, .12, 'top', bias=1)       # a skirt or the coat's skirt
    else:
        m.tbox(0, 0, hw + .07, sw + .01, .46, .90, .135, .13, 'hem')
    m.tbox(0, 0, hw + .02, sw, .90 if not woman else .96, 1.44, .11, .12, 'top')
    if lod == 0:
        m.poly([(-.02, .90, .125), (.02, .90, .125), (.02, 1.36, .125), (-.02, 1.36, .125)], 'top', bias=3, out=(0, 0, 1))
    for sg, g in ((-1, 3), (1, 2)):                                # arms swing against the legs
        m.grp = g
        x0, x1 = sorted((sg * (sw + .005), sg * (sw + .10)))
        if lod < 2:
            m.box(x0, x1, .90, 1.42, -.06, .06, 'top', bias=1)
            if lod == 0:
                m.box(x0 + .008, x1 - .008, .80, .90, -.052, .052, 'skin')
    m.grp = 0
    if lod == 0:
        m.box(-.055, .055, 1.44, 1.49, -.05, .05, 'skin')
    m.box(-.098, .098, 1.49, 1.73, -.10, .10, 'skin')
    if lod == 0:
        for sx in (-.045, .045):
            m.poly([(sx - .02, 1.61, .103), (sx + .02, 1.61, .103), (sx + .02, 1.65, .103), (sx - .02, 1.65, .103)], 'eye', out=(0, 0, 1))
    # hair: a cap of it, and the back of the head (long on a woman)
    m.box(-.106, .106, 1.69, 1.765, -.108, .104, 'hair')
    if lod < 2:
        m.box(-.106, .106, 1.34 if woman else 1.56, 1.69, -.122, -.102, 'hair')
    # what some wear: a hat, a scarf, a bag
    if lod < 2:
        if woman:
            m.box(-.112, .112, 1.66, 1.80, -.114, .108, 'hat')                     # a woolly hat
        else:
            m.lathe(0, 0, [(1.70, .21), (1.715, .21)], 'hat', n=8)                # a hat with a brim
            m.box(-.114, .114, 1.716, 1.83, -.116, .112, 'hat')
        m.box(-.125, .125, 1.445, 1.488, -.125, .135, 'scarf')
    if lod == 0:
        m.box(.02, .10, 1.10, 1.44, .135, .155, 'scarf')
        if woman:
            m.grp = 3
            m.box(-sw - .17, -sw - .03, .44, .80, -.10, .10, 'bag')                # a shopping bag
            m.grp = 0
        else:
            m.grp = 3
            m.box(-sw - .13, -sw - .04, .40, .78, -.20, .20, 'bag')                # a case
            m.grp = 0
    return m


# ------------------------------------------------------- the street's furniture
def tree():
    m = GMesh(core=(0, 3, 0))
    lod = L()
    h, r = 5.0, 1.25
    m.lathe(0, 0, [(0, .22), (h * .42, .14)], 'trunk', n=6 if lod == 0 else 4)
    if lod == 0:
        m.lathe(0, 0, [(h * .34, r * .45), (h * .50, r), (h * .72, r * .94), (h * .90, r * .55), (h, 0)], 'leaf', n=8,
                cols=[('leaf', 2), ('leaf', 1), 'leaf', 'leaf'])
    elif lod == 1:
        m.lathe(0, 0, [(h * .34, r * .5), (h * .55, r), (h * .85, r * .6), (h, 0)], 'leaf', n=6, cols=[('leaf', 2), ('leaf', 1), 'leaf'])
    else:
        m.lathe(0, 0, [(h * .36, r * .8), (h * .7, r * .8), (h, 0)], 'leaf', n=4, cols=[('leaf', 1), 'leaf'], rot=math.pi / 4)
    return m


def lamp():
    m = GMesh(core=(0, 2, 0))
    lod = L()
    m.lathe(0, 0, [(0, .12), (.5, .07), (3.9, .05)], 'iron', n=6 if lod == 0 else 4)
    if lod < 2:
        m.lathe(0, 0, [(3.9, .07), (4.0, .20), (4.34, .16), (4.5, 0)], 'lampG', n=6 if lod == 0 else 4, cols=['iron', 'lampG', 'iron'])
    else:
        m.box(-.15, .15, 3.9, 4.4, -.15, .15, 'lampG')
    return m


def traffic_light():
    """On a corner: the lamps on the faces looking -x (slots tlAR, tlAA, tlAG) and -z (tlBR, tlBA, tlBG)."""
    m = GMesh(core=(0, 3, 0))
    m.lathe(0, 0, [(0, .09), (2.6, .07)], 'iron', n=4, rot=math.pi / 4)
    m.box(-.22, .22, 2.6, 3.6, -.22, .22, 'trimK')
    for k, (a, b) in enumerate((('tlAR', 'tlBR'), ('tlAA', 'tlBA'), ('tlAG', 'tlBG'))):
        y = 3.28 - k * .30
        m.poly([(-.23, y, -.12), (-.23, y, .12), (-.23, y + .22, .12), (-.23, y + .22, -.12)], a, out=(-1, 0, 0))
        m.poly([(-.12, y, -.23), (.12, y, -.23), (.12, y + .22, -.23), (-.12, y + .22, -.23)], b, out=(0, 0, -1))
    return m


def stall():
    """A market stall: a counter of crates under a striped canopy."""
    m = GMesh(core=(0, 1, 0))
    lod = L()
    m.box(-.8, .8, 0, 1.0, -1.5, 1.5, 'c_brown')
    if lod < 2:
        for k, c in enumerate(('flowY', 'stallR', 'leafD', 'gold', 'stallR')):
            m.box(-.7, .7, 1.0, 1.22, -1.4 + k * .58, -.9 + k * .58, c)
    if lod == 0:
        for dz in (-1.5, 1.5):
            m.box(-.82, -.76, 0, 2.5, dz - .03, dz + .03, 'iron')
            m.box(.76, .82, 0, 2.3, dz - .03, dz + .03, 'iron')
    n = 6 if lod < 2 else 2
    for k in range(n):
        z0, z1 = -1.7 + k * 3.4 / n, -1.7 + (k + 1) * 3.4 / n
        m.poly([(-1.0, 2.6, z0), (-1.0, 2.6, z1), (1.2, 2.2, z1), (1.2, 2.2, z0)], 'stallR' if k % 2 else 'trim', two=True, out=(0, 1, 0))
    return m


def table_set():
    m = GMesh(core=(0, .5, 0))
    lod = L()
    m.lathe(0, 0, [(.70, .05), (.72, .42), (.76, .42), (.76, 0)], 'trim', n=8 if lod == 0 else 6)
    m.lathe(0, 0, [(0, .05), (.70, .05)], 'iron', n=4)
    if lod < 2:
        for dx, dz in ((.75, 0), (-.75, 0)):
            m.box(dx - .2, dx + .2, .0, .47, dz - .2, dz + .2, 'c_brown')
            x = dx + (.16 if dx > 0 else -.20)
            m.box(x, x + .04, .47, .88, dz - .2, dz + .2, 'c_brown')
    return m


def bench():
    m = GMesh(core=(0, .4, 0))
    m.box(-.9, .9, .40, .47, -.25, .25, 'woodG')
    m.box(-.9, .9, .47, .90, .22, .28, 'woodG')
    if L() == 0:
        for dx in (-.75, .75):
            m.box(dx - .04, dx + .04, 0, .40, -.22, .22, 'iron')
    return m


def fountain():
    m = GMesh(core=(0, 1, 0))
    n = 8 if L() < 2 else 6
    m.lathe(0, 0, [(0, 3.2), (.7, 3.2), (.7, 2.7), (.45, 2.7)], 'pave', n=n, cols=[('pave', 1), 'pave', ('pave', 2)])
    m.lathe(0, 0, [(.45, 2.7), (.45, 0)], 'water', n=n)
    m.lathe(0, 0, [(.45, .5), (3.2, .35), (3.4, 1.2), (3.7, 1.2), (4.4, .3), (5.6, 0)], 'wall4', n=n,
            cols=[('wall4', 1), 'wall4', ('wall4', 1), 'wall4', ('wall4', 1)])
    return m


def tram_stop():
    m = GMesh(core=(0, 1.5, 0))
    lod = L()
    m.box(-.9, .9, 2.5, 2.62, -2.2, 2.2, 'woodG')
    if lod < 2:
        for dz in (-2.1, 2.1):
            m.box(.78, .86, 0, 2.5, dz - .04, dz + .04, 'iron')
        m.poly([(.84, .3, -2.1), (.84, .3, 2.1), (.84, 2.3, 2.1), (.84, 2.3, -2.1)], 'glassL', two=True, out=(-1, 0, 0))
    if lod == 0:
        m.box(.3, .7, .40, .47, -1.5, 1.5, 'woodT')
        m.box(-.9, -.82, 2.0, 2.5, -2.2, -1.6, 'tramY')
        m.box(-.86, -.80, 0, 2.5, -2.2, -2.12, 'iron')
    return m


def bunting(span=5.3):
    """Pennants on a line across the street, from house to house (along x)."""
    m = GMesh(core=(0, 0, 0))
    n = 12 if L() == 0 else 6
    cols = ['stallR', 'stripeY', 'c_blue', 'trim']
    for k in range(n):
        x = -span + k * 2 * span / n
        w = 2 * span / n
        y = 8.6 - 1.0 * math.sin(math.pi * (k + .5) / n)
        m.poly([(x + w * .15, y, 0), (x + w * .85, y, 0), (x + w * .5, y - .8, 0)], cols[k % 4], two=True, out=(0, 0, -1))
    return m


def wire_poles(span=4.3):
    """Two poles either side of a tramway and the span wire between them (along x)."""
    m = GMesh(core=(0, 3, 0))
    for sg in (-1, 1):
        m.lathe(sg * span, 0, [(0, .12), (7.0, .08)], 'woodG', n=4, rot=math.pi / 4)
    m.box(-span, span, 6.6, 6.68, -.04, .04, 'iron')
    return m


def belfry():
    """The cloth hall and its belfry on the great square: seen from all over the town."""
    m = GMesh(core=(0, 10, 0))
    lod = L()
    W, D, H = 12.0, 7.0, 8.0
    T = 5.0
    for sg in (-1, 1):
        x0, x1 = sorted((sg * (T + .02), sg * W))
        m.box(x0, x1, 0, H, -D, D, 'wall0')
        m.poly([(x0, H, -D), (x1, H, -D), (x1, H + 4.5, 0), (x0, H + 4.5, 0)], 'slate', out=(0, 1, -1))
        m.poly([(x0, H, D), (x1, H, D), (x1, H + 4.5, 0), (x0, H + 4.5, 0)], 'slate', out=(0, 1, 1))
        m.poly([(sg * W, H, -D), (sg * W, H, D), (sg * W, H + 4.5, 0)], 'wall0', out=(sg, 0, 0))
    if lod < 2:
        for face in (-1, 1):
            z = face * (D + .03)
            for k in range(6):
                u = -11.6 + k * 4.0
                if abs(u + 1.5) > 6.4:
                    m.poly([(u, 0, z), (u + 3.0, 0, z), (u + 3.0, 2.4, z), (u + 1.5, 3.1, z), (u, 2.4, z)], 'iron', out=(0, 0, face))
                    if lod == 0:
                        m.poly([(u + .6, 4.4, z), (u + 2.4, 4.4, z), (u + 2.4, 6.6, z), (u + .6, 6.6, z)], 'glass', out=(0, 0, face))
    # the tower, its clock, the lantern and the spire
    m.box(-T, T, 0, 27, -T, T, 'wall6')
    m.box(-T - .5, T + .5, 27, 28, -T - .5, T + .5, 'trim')
    m.box(-3.6, 3.6, 28, 34, -3.6, 3.6, 'wall6')
    m.lathe(0, 0, [(34, 4.8), (38, 2.2), (47, 0)], 'slate', n=4, rot=math.pi / 4)
    if lod < 2:
        for ax, sg in (('z', -1), ('z', 1), ('x', -1), ('x', 1)):
            k = sg * (T + .04)
            ring = [(2.5 * math.cos(2 * math.pi * i / 8), 22.5 + 2.5 * math.sin(2 * math.pi * i / 8)) for i in range(8)]
            if ax == 'z':
                m.poly([(a, b, k) for a, b in ring], 'trim', out=(0, 0, sg))
                if lod == 0:
                    m.poly([(-.2, 22.5, k + sg * .03), (.2, 22.5, k + sg * .03), (.2, 24.6, k + sg * .03), (-.2, 24.6, k + sg * .03)], 'iron', out=(0, 0, sg))
                    for j in range(3):
                        m.poly([(-3 + j * 2.4, 29, sg * 3.63), (-1.8 + j * 2.4, 29, sg * 3.63), (-1.8 + j * 2.4, 33, sg * 3.63), (-3 + j * 2.4, 33, sg * 3.63)], 'iron', out=(0, 0, sg))
                    m.poly([(-1.2, 6, k), (1.2, 6, k), (1.2, 16, k), (-1.2, 16, k)], 'glass', out=(0, 0, sg))
            else:
                m.poly([(k, b, a) for a, b in ring], 'trim', out=(sg, 0, 0))
                if lod == 0:
                    for j in range(3):
                        m.poly([(sg * 3.63, 29, -3 + j * 2.4), (sg * 3.63, 29, -1.8 + j * 2.4), (sg * 3.63, 33, -1.8 + j * 2.4), (sg * 3.63, 33, -3 + j * 2.4)], 'iron', out=(sg, 0, 0))
    return m


def marker():
    """A mission's column of light: the cap is the 'mCap' slot, which blinks."""
    m = GMesh(core=(0, 3, 0))
    m.lathe(0, 0, [(0, .32), (4.5, .32)], 'mark', n=6)
    m.lathe(0, 0, [(4.5, .75), (5.0, .75), (5.0, 0)], 'mCap', n=6)
    return m


# name, builder, levels of detail, turns with a heading (0: only the body's pitch matters)
MODELS = [('hatch', hatch, 3), ('van', van, 3), ('tram', tram, 3), ('scooter', scooter, 3),
          ('man', lambda: person(False), 3), ('woman', lambda: person(True), 3),
          ('tree', tree, 3), ('lamp', lamp, 3), ('tlight', traffic_light, 1), ('stall', stall, 3),
          ('table', table_set, 3), ('bench', bench, 2), ('fountain', fountain, 2), ('stop', tram_stop, 3),
          ('bunting', bunting, 2), ('poles', wire_poles, 1), ('belfry', belfry, 3), ('marker', marker, 1)]
