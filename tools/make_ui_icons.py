# The large icons of uiIcon() (src/script_ui_icons.h): 20 x 15 dots, drawn here.
#   python3 tools/make_ui_icons.py      shows them as text
#   python3 tools/make_ui_icons.py c    their rows, for scriptUiIconsLarge[]
import math, sys
W, H = 20, 15
def blank(): return [[0] * W for _ in range(H)]
def dot(g, x, y):
    if 0 <= x < W and 0 <= y < H: g[y][x] = 1
def hline(g, y, x0, x1):
    for x in range(x0, x1 + 1): dot(g, x, y)
def vline(g, x, y0, y1):
    for y in range(y0, y1 + 1): dot(g, x, y)
def line(g, x0, y0, x1, y1, thick=2):
    # a stroke `thick` dots wide (across x)
    n = max(abs(x1 - x0), abs(y1 - y0))
    for i in range(n + 1):
        x = round(x0 + (x1 - x0) * i / n); y = round(y0 + (y1 - y0) * i / n)
        for k in range(thick): dot(g, x + k, y)
def mirror(g): return [row[::-1] for row in g]
def flip(g): return g[::-1]

icons = {}
g = blank()                       # back: a head 11 rows high, a shaft of 3
for k in range(6):
    vline(g, 2 + k, 7 - k, 7 + k) if k < 6 else None
for k in range(6):                # keep the head 6 columns: columns 2..7
    pass
hline(g, 6, 3, 18); hline(g, 7, 2, 18); hline(g, 8, 3, 18)
icons['back'] = g
icons['forward'] = mirror(g)
g = blank()                       # up: a head 6 rows, a shaft 4 wide
for k in range(6): hline(g, 1 + k, 9 - k, 10 + k)
for y in range(7, 14): hline(g, y, 8, 11)
icons['up'] = g
icons['down'] = flip(g)
g = blank()                       # home: a roof, walls, a door
for k in range(7): hline(g, k, 9 - k, 10 + k)
for y in range(7, 14): hline(g, y, 5, 14)
for y in range(9, 14): hline(g, y, 9, 10); 
for y in range(9, 14):
    g[y][9] = 0; g[y][10] = 0
icons['home'] = g
g = blank()                       # close: a cross
for i in range(13):
    dot(g, 3 + i, 1 + i); dot(g, 4 + i, 1 + i); dot(g, 16 - i, 1 + i); dot(g, 15 - i, 1 + i)
icons['close'] = g
g = blank()                       # menu: three bars
for y0 in (1, 6, 11):
    for y in range(y0, y0 + 3): hline(g, y, 2, 17)
icons['menu'] = g
g = blank()                       # keyboard: a frame, three rows of keys, the space bar
hline(g, 2, 0, 19); hline(g, 12, 0, 19); vline(g, 0, 2, 12); vline(g, 19, 2, 12)
for x in range(2, 18, 2): dot(g, x, 4); dot(g, x, 8)
for x in range(3, 18, 2): dot(g, x, 6)
hline(g, 10, 5, 14); dot(g, 2, 10); dot(g, 3, 10); dot(g, 16, 10); dot(g, 17, 10)
icons['keyboard'] = g
g = blank()                       # reload: a ring open at the right, an arrow head at its upper end
art = """
....................
......#######...##..
....##########.###..
...###......######..
..###........#####..
..##........######..
..##................
..##................
..##............##..
..##............##..
..###..........###..
...###........###...
....############....
......########......
....................
""".split()
for y in range(H):
    for x in range(W):
        g[y][x] = 1 if art[y][x] == '#' else 0
icons['reload'] = g
g = blank()                       # search: a glass and its handle
cx, cy = 7.5, 5.5
for y in range(H):
    for x in range(W):
        d = math.hypot(x - cx, y - cy)
        if 4.0 <= d <= 5.7: g[y][x] = 1
for i in range(6):
    for k in range(3): dot(g, 11 + i + k, 9 + i)
icons['search'] = g
g = blank()                       # ok: a tick
line(g, 3, 7, 7, 11, 3); line(g, 7, 11, 15, 2, 3)
icons['ok'] = g
g = blank()                       # plus, minus
for y in range(6, 9): hline(g, y, 3, 17)
icons['minus'] = [row[:] for row in g]
for x in range(9, 12): vline(g, x, 0, 14)
icons['plus'] = g

order = ['back', 'forward', 'up', 'down', 'home', 'close', 'menu', 'keyboard', 'reload', 'search', 'ok', 'plus', 'minus']
if len(sys.argv) > 1 and sys.argv[1] == 'c':
    for name in order:
        rows = ', '.join('0x%05X' % int(''.join(str(b) for b in row), 2) for row in icons[name])
        print('    {"%s", {%s}},' % (name, rows))
else:
    for a in range(0, len(order), 4):
        names = order[a:a + 4]
        print('   '.join(n.ljust(W) for n in names))
        for y in range(H):
            print('   '.join(''.join('#' if b else '.' for b in icons[n][y]) for n in names))
        print()
