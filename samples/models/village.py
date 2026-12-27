"""Models for the village: python3 make.py FOLDER"""
import math, os, random, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import *
from make import grain
OUT = sys.argv[1]
def mixc(a, b, t): return [x + (y - x) * t for x, y in zip(a, b)]
big, mid, fine = Noise(5, 5, 1), Noise(23, 23, 2), Noise(90, 90, 3)
def plaster(u, v): return mixc((196, 184, 160), (232, 224, 205), 0.45 * big.at(u, v) + 0.35 * mid.at(u, v) + 0.2 * fine.at(u, v))
def plaster_h(u, v): return 0.6 * mid.at(u, v) + 0.4 * fine.at(u, v)
straw, tuft, row = Noise(110, 9, 4), Noise(37, 5, 5), Noise(9, 3, 6)
def layer(u, v):
    y = (v + 0.012 * tuft.at(u, 0.3)) * 6
    return y - math.floor(y)
def thatch_h(u, v): return 0.55 * layer(u, v) + 0.35 * straw.at(u, v) + 0.1 * tuft.at(u, v)
def thatch(u, v): return mixc((70, 55, 34), (182, 152, 98), min(max(0.12 + 0.42 * layer(u, v) + 0.42 * straw.at(u, v) + 0.12 * row.at(u, v) - 0.08, 0), 1))
cells = [(random.Random(k).random(), random.Random(k + 999).random(), random.Random(k + 5555).random()) for k in range(49)]
def stones(u, v):
    x, y, best, second, own = u * 7, v * 7, 9, 9, 0
    for j in range(-1, 2):
        for i in range(-1, 2):
            a, b = math.floor(x) + i, math.floor(y) + j
            c = cells[(b % 7) * 7 + a % 7]
            d = math.hypot(a + 0.15 + 0.7 * c[0] - x, (b + 0.15 + 0.7 * c[1] - y) * 1.35)
            if d < best: best, second, own = d, best, c[2]
            elif d < second: second = d
    e = min(max((second - best - 0.03) / 0.22, 0), 1)
    return e * e * (3 - 2 * e), own
def stone_h(u, v): e, own = stones(u, v); return e * (0.7 + 0.3 * own) + 0.12 * fine.at(u, v)
def stone(u, v): e, own = stones(u, v); return mixc((62, 56, 48), mixc((118, 112, 102), (168, 158, 140), own), e * (0.75 + 0.25 * mid.at(u, v)))
PIC = 320
def materials(f):
    tone, wood = grain(11, '#3a2a1c', '#6f5439', 128, 256)
    return (f.material('stone', rough=0.9, picture=paint(PIC, PIC, stone), bump=bumps(PIC, PIC, stone_h, 3.0), size=1.7),
            f.material('plaster', rough=0.95, picture=paint(PIC, PIC, plaster), bump=bumps(PIC, PIC, plaster_h, 1.6), size=2.4),
            f.material('thatch', rough=1.0, picture=paint(PIC, PIC, thatch), bump=bumps(PIC, PIC, thatch_h, 3.5), size=2.2),
            f.material('beams', rough=0.85, picture=paint(128, 256, wood), bump=bumps(128, 256, tone, 1.2), size=(0.4, 1.4)))
def slab(points, thick):
    """A thick sheet through rows of points."""
    m = Mesh(); rows = []
    for r in points:
        line = []
        for j, (p, n, uv) in enumerate(r): line.append(m.point(p, n, uv))
        rows.append(line)
    m.grid(rows)
    return m
def roof(long, wide, wall, rise, over):
    """Thatch: thick, round over the ridge, a little hollow towards the eaves."""
    m = Mesh(); n = 14; half = wide / 2 + over; steps = 10
    for outside in (1, 0):
        rows = []
        for i in range(-n, n + 1):
            t = i / n; x = half * t
            y = wall + rise * (1 - abs(t)) * (0.93 + 0.07 * abs(t)) + 0.10 * math.exp(-(t * 7) ** 2) - rise * over / half * 0.55
            y += 0.0 if outside else -0.34 * (1 - 0.25 * abs(t))
            line = []
            for k in range(steps + 1):
                z = (long / 2 + 0.45) * (2 * k / steps - 1)
                sag = 0.07 * math.cos(math.pi * z / long) + 0.03 * math.sin(k * 2.3 + i * 0.4)
                line.append(m.point((x, y - sag, z), (0.6 * (1 if t > 0 else -1 if t < 0 else 0) * (1 if outside else -1), 1 if outside else -1, 0), (z, abs(t) * math.hypot(half, rise))))
            rows.append(line)
        m.grid(rows)
        if outside: top = rows
        else: low = rows
    # The cut edges of the straw.
    def edge(a, b, normal):
        ra = [m.point(m.p[i], normal, (m.p[i][2] + m.p[i][0], m.p[i][1])) for i in a]; rb = [m.point(m.p[i], normal, (m.p[i][2] + m.p[i][0], m.p[i][1])) for i in b]
        m.grid([ra, rb])
    edge(top[0], low[0], (-1, -0.3, 0)); edge(top[-1], low[-1], (1, -0.3, 0))
    edge([r[0] for r in top], [r[0] for r in low], (0, 0, -1)); edge([r[-1] for r in top], [r[-1] for r in low], (0, 0, 1))
    return m.smooth()
def gable(wide, wall, rise, z, side):
    m = Mesh(); a = [m.point(p, (0, 0, side), (p[0], -p[1])) for p in [(-wide / 2, wall, z), (wide / 2, wall, z), (0, wall + rise, z)]]
    m.tri(*a); return m
def house(name, wide, long, wall, rise, seed):
    r = random.Random(seed); f = File(name); st, pl, th, wo = materials(f)
    f.put(st, box(wide + 0.16, 0.55, long + 0.16, 0.05, 2))
    f.put(pl, box(wide, wall - 0.4, long, 0.02, 1).move(y=0.4))
    steep = rise / (wide / 2 + 0.55)
    up = steep * wide / 2 * 0.97
    for s in (-1, 1): f.put(pl, gable(wide, wall, up, s * long / 2, s))
    f.put(th, roof(long, wide, wall + 0.06, rise, 0.55))
    d = 0.17
    for x in (-1, 1):
        for z in (-1, 1): f.put(wo, box(d, wall - 0.5, d, 0.015, 1).move(x * (wide / 2), 0.5, z * (long / 2)))
        for y in (0.52, wall * 0.62, wall - 0.12): f.put(wo, box(d * 0.8, d, long, 0.015, 1).move(x * wide / 2, y, 0))
        for k in range(1, 4): f.put(wo, box(d * 0.75, wall - 0.6, d * 0.8, 0.012, 1).move(x * wide / 2, 0.52, (k / 4 - 0.5) * long))
    for z in (-1, 1):
        for y in (0.52, wall - 0.12): f.put(wo, box(wide, d, d * 0.8, 0.015, 1).move(0, y, z * long / 2))
        for x in (-0.22, 0.22): f.put(wo, box(d * 0.8, wall - 0.6, d * 0.75, 0.012, 1).move(x * wide, 0.52, z * long / 2))
        for s in (-1, 1): f.put(wo, box(d * 0.8, math.hypot(wide / 2, up) * 0.98, d * 0.7, 0.012, 1).turn('z', s * math.degrees(math.atan2(wide / 2, up))).move(s * wide / 2, wall, z * long / 2))
        f.put(wo, box(d * 0.7, up * 0.92, d * 0.7, 0.012, 1).move(0, wall, z * long / 2))
    door, glass, dark = f.material('door', '#5a3d24', 0.8), f.material('window', '#1a1712', 0.12, glow='#ffb45a', strength=0.0), f.material('frame', '#3b2c1e', 0.85)
    z = long / 2
    f.put(dark, box(1.16, 2.12, 0.14, 0.02, 1).move(0, 0.02, z + 0.03)); f.put(door, box(0.94, 1.98, 0.1, 0.01, 1).move(0, 0.03, z + 0.09))
    for k in range(5): f.put(dark, box(0.012, 1.96, 0.104, 0.001, 1).move(-0.38 + k * 0.19, 0.04, z + 0.092))
    for x in (-1, 1):
        for q in (-0.25, 0.25):
            f.put(dark, box(0.12, 0.92, 0.86, 0.015, 1).move(x * wide / 2 + x * 0.03, 1.12, q * long)); f.put(glass, box(0.11, 0.74, 0.68, 0.008, 1).move(x * wide / 2 + x * 0.05, 1.21, q * long))
            f.put(dark, box(0.12, 0.74, 0.04, 0.004, 1).move(x * wide / 2 + x * 0.055, 1.21, q * long)); f.put(dark, box(0.12, 0.04, 0.68, 0.004, 1).move(x * wide / 2 + x * 0.055, 1.56, q * long))
    f.put(st, box(0.75, rise + wall + 0.55, 0.75, 0.05, 2).move(wide * 0.2, 0.0, -long * 0.28))
    return f
def log():
    f = File('log'); _, wood = grain(5, '#3d2f22', '#7d654a', 128, 256)
    bark, cut = f.material('bark', rough=0.95, picture=paint(128, 256, wood), size=(0.3, 0.8)), f.material('cut', '#c9a673', 0.8)
    m = lathe([(0.0, 0.0), (0.13, 0.0), (0.13, 1.5), (0.0, 1.5)], 14).turn('x', 90).move(0, 0.13, -0.75); f.put(bark, m)
    for z, s in ((-0.752, -1), (0.752, 1)):
        c = Mesh(); a = [c.point((0.115 * math.cos(k * math.pi / 7), 0.13 + 0.115 * math.sin(k * math.pi / 7), z), (0, 0, s), (0, 0)) for k in range(14)]
        for k in range(1, 13): c.tri(a[0], a[k], a[k + 1])
        f.put(cut, c)
    return f
for f in [house('house', 5.4, 7.4, 2.75, 3.3, 1), house('cottage', 4.6, 5.6, 2.4, 2.9, 2), log()]: f.write('%s/%s.glb' % (OUT, f.name), stand=False)
