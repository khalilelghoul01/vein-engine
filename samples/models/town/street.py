"""The street for the sample `the-letter`: python3 street.py FOLDER

It makes the road with its pavement, houses, lamps, walls, a post box and a letter. Standard library only.

Houses look along +z. The road is made in the place where it lies, so its entity stands at 0, 0, 0.
"""
import math, os, random, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from shapes import *

HALF, KERB, WALK = 3.5, 0.15, 2.6


# The middle of the road: straight ahead along -z, around a bend to the right, and straight along +x to a round place.

BEND, START, TURN, END = 26.0, 46.0, -34.0, 74.0


def middle(step=0.5):
    out = []
    z = START
    while z > TURN: out.append((0.0, z)); z -= step
    n = int(BEND * math.pi / 2 / step)
    out += [(BEND - BEND * math.cos(a), TURN - BEND * math.sin(a)) for a in (math.pi / 2 * i / n for i in range(n))]
    x = BEND
    while x <= END: out.append((x, TURN - BEND)); x += step
    return out


def normals(path, closed):
    out, n = [], len(path)
    for i in range(n):
        a, b = (path[(i - 1) % n], path[(i + 1) % n]) if closed else (path[max(i - 1, 0)], path[min(i + 1, n - 1)])
        dx, dz = b[0] - a[0], b[1] - a[1]
        k = math.hypot(dx, dz) or 1.0
        out.append((-dz / k, dx / k))
    return out


def outline():
    """The edge of the road: both sides, and a round place at each end, smoothed where they meet."""
    line = middle()
    nn = normals(line, False)
    left = [(p[0] - n[0] * HALF, p[1] - n[1] * HALF) for p, n in zip(line, nn)]
    right = [(p[0] + n[0] * HALF, p[1] + n[1] * HALF) for p, n in zip(line, nn)]

    def around(c, a, b, r=8.0):
        """A circle around c from the direction of a to that of b, the long way."""
        u, v = math.atan2(a[1] - c[1], a[0] - c[0]), math.atan2(b[1] - c[1], b[0] - c[0])
        d = (v - u) % (2 * math.pi)
        if d < math.pi: d -= 2 * math.pi
        n = int(abs(d) * r / 0.5)
        return [(c[0] + r * math.cos(u + d * i / n), c[1] + r * math.sin(u + d * i / n)) for i in range(n + 1)]
    cut = 15
    last, first = line[-1], line[0]
    loop = left[cut:-cut] + around(last, left[-cut], right[-cut]) + right[cut:-cut][::-1] + around(first, right[cut], left[cut])
    # Points at even distances, then every one goes a little to the middle of its neighbours.
    out, rest = [], 0.0
    n = len(loop)
    for i in range(n):
        a, b = loop[i], loop[(i + 1) % n]
        k = math.dist(a, b)
        while rest < k:
            t = rest / k
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
            rest += 0.5
        rest -= k
    for _ in range(60):
        m = len(out)
        out = [((out[i - 1][0] + out[i][0] * 2 + out[(i + 1) % m][0]) / 4, (out[i - 1][1] + out[i][1] * 2 + out[(i + 1) % m][1]) / 4) for i in range(m)]
    return out


def outward(path):
    nn = normals(path, True)
    area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(path, path[1:] + path[:1]))
    # Away from the road.
    s = 1 if area > 0 else -1
    test = [(-n[0] * s, -n[1] * s) for n in nn]
    return test


def reach(p, d, ring):
    """How far it is from p along d to the edge."""
    best = None
    for a, b in zip(ring, ring[1:] + ring[:1]):
        ex, ez = b[0] - a[0], b[1] - a[1]
        k = d[0] * ez - d[1] * ex
        if abs(k) < 1e-9: continue
        wx, wz = a[0] - p[0], a[1] - p[1]
        t, u = (wx * ez - wz * ex) / k, (wx * d[1] - wz * d[0]) / k
        if t > 0 and -1e-6 <= u <= 1 + 1e-6 and (best is None or t < best): best = t
    return best or 0.0


# Pictures

def asphalt():
    a, b, c, big = Noise(170, 170, 1), Noise(85, 85, 2), Noise(256, 256, 3), Noise(5, 5, 4)
    crack = Noise(9, 9, 6)

    def color(u, v):
        t = 0.45 * a.at(u, v) + 0.25 * b.at(u, v) + 0.3 * c.at(u, v)
        k = 58 + 46 * (t - 0.5) + 16 * (big.at(u, v) - 0.5)
        if c.at(u, v) > 0.86: k += 26
        d = abs(crack.at(u, v) - 0.5)
        if d < 0.006 and big.at(u, v) > 0.55: k *= 0.6
        return (k * 1.02, k, k * 0.985)
    return color, lambda u, v: 0.6 * a.at(u, v) + 0.5 * c.at(u, v)


def slabs(columns, rows, dark, light, joint, seed):
    """Laid stones: u across, v along, every second row half a stone further."""
    dice = random.Random(seed)
    tone = [[dice.random() for _ in range(columns)] for _ in range(rows)]
    fine, spots = Noise(120, 120, seed + 1), Noise(14, 14, seed + 2)

    def where(u, v):
        r = int(v * rows) % rows
        x = u * columns + (0.5 if r % 2 else 0.0)
        return r, int(x) % columns, min(x % 1, 1 - x % 1) / columns, min(v * rows % 1, 1 - v * rows % 1) / rows

    def color(u, v):
        r, c, du, dv = where(u, v)
        t = 0.45 * tone[r][c] + 0.3 * fine.at(u, v) + 0.25 * spots.at(u, v)
        k = 0.52 if min(du, dv) < joint else 1.0
        return [(a + (b - a) * t) * k for a, b in zip(dark, light)]

    def height(u, v):
        _, _, du, dv = where(u, v)
        return min(min(du, dv) / (joint * 1.6), 1.0) + 0.10 * fine.at(u, v)
    return color, height


def plaster(seed):
    a, b, c = Noise(60, 60, seed), Noise(150, 150, seed + 1), Noise(4, 4, seed + 2)
    return (lambda u, v: [236 + 12 * (a.at(u, v) - 0.5) + 10 * (b.at(u, v) - 0.5) + 14 * (c.at(u, v) - 0.5)] * 3), (lambda u, v: 0.7 * a.at(u, v) + 0.5 * b.at(u, v))


def tiles(dark, light):
    """A roof: rows of round clay tiles. One picture is 8 tiles wide and 6 rows high."""
    dice = random.Random(3)
    tone = [[dice.random() for _ in range(8)] for _ in range(6)]
    fine = Noise(90, 90, 5)

    def color(u, v):
        c, r = int(u * 8) % 8, int(v * 6) % 6
        x, y = u * 8 % 1, v * 6 % 1
        t = 0.6 * tone[r][c] + 0.4 * fine.at(u, v)
        k = 0.45 + 0.55 * min(math.sin(math.pi * x) * 1.6, 1.0)
        k *= 0.55 + 0.45 * min(y * 7, 1.0)
        return [(a + (b - a) * t) * k for a, b in zip(dark, light)]
    return color, lambda u, v: math.sin(math.pi * (u * 8 % 1)) ** 0.6 * 1.2 + (1 - v * 6 % 1) * 0.8


def flat(p, u, v, n, m, uv=None):
    a = [m.point(q, n, uv(q) if uv else (dot(q, unit(u)), -dot(q, unit(v)))) for q in (p, add(p, u), add(add(p, u), v), add(p, v))]
    m.quad(*a)
    return m


KEPT = {}


def kept(name, f, w=512, h=512, strength=None):
    if name not in KEPT: KEPT[name] = paint(w, h, f) if strength is None else bumps(w, h, f, strength)
    return KEPT[name]


def street():
    f = File('street')
    c, b = asphalt()
    tar = f.material('asphalt', rough=0.9, picture=kept('asphalt', c), bump=kept('asphalt bump', b, 512, 512, 1.4), size=4.0, bump_scale=0.7)
    c, b = slabs(6, 6, (128, 122, 114), (176, 170, 160), 0.0035, 21)
    stone = f.material('paving', rough=0.85, picture=kept('paving', c), bump=kept('paving bump', b, 512, 512, 1.2), size=2.4)
    c, b = slabs(1, 2, (134, 131, 126), (176, 173, 167), 0.006, 8)
    kerb = f.material('kerb', rough=0.8, picture=kept('kerb', c, 128, 256), size=(1.0, 2.0))
    white = f.material('white line', '#d9d8d2', 0.7)
    iron = f.material('iron', '#3c3a38', 0.55, 0.8)

    ring = outline()
    out = outward(ring)
    line = middle(1.0)
    # Out to both round ends.
    line = [(0.0, START + 7.9 - i * 0.5) for i in range(16)] + line + [(END + 0.4 + i * 0.5, TURN - BEND) for i in range(16)]
    nn = normals(line, False)
    road, rows = Mesh(), []
    for p, n in zip(line, nn):
        a, d = reach(p, (-n[0], -n[1]), ring), reach(p, n, ring)
        rows.append([road.point((p[0] + n[0] * t, 0.0, p[1] + n[1] * t), (0, 1, 0), (p[0] + n[0] * t, p[1] + n[1] * t)) for t in (-a, -a / 2, 0.0, d / 2, d)])
    road.grid(rows)
    f.put(tar, road)

    # The edge: (metres away from the road, height). Rounded in front.
    round_ = [(0.035 * (1 - math.cos(a)), 0.085 + 0.035 * math.sin(a)) for a in (math.pi / 2 * i / 4 for i in range(5))]
    ring2, out2 = ring + ring[:1], out + out[:1]
    way = [0.0]
    for a, b in zip(ring2, ring2[1:]): way.append(way[-1] + math.dist(a, b))

    def along(profile, m):
        cuts = [0.0]
        for a, b in zip(profile, profile[1:]): cuts.append(cuts[-1] + math.dist(a, b))
        for k in range(len(profile) - 1):
            (x0, y0), (x1, y1) = profile[k], profile[k + 1]
            d = math.dist(profile[k], profile[k + 1])
            n0 = n1 = (-(y1 - y0) / d, (x1 - x0) / d)
            if m is edge and 0 < k <= 4:
                a0, a1 = math.pi / 2 * (k - 1) / 4, math.pi / 2 * k / 4
                n0, n1 = (-math.cos(a0), math.sin(a0)), (-math.cos(a1), math.sin(a1))
            rows = []
            for (x, y), n, cut in (((x0, y0), n0, cuts[k]), ((x1, y1), n1, cuts[k + 1])):
                rows.append([m.point((p[0] + o[0] * x, y, p[1] + o[1] * x), (o[0] * n[0], n[1], o[1] * n[0]), (cut, w)) for p, o, w in zip(ring2, out2, way)])
            m.grid(rows)
    edge, walk = Mesh(), Mesh()
    along([(0.0, -0.02)] + round_ + [(KERB, 0.12)], edge)
    along([(KERB, 0.12), (KERB + WALK, 0.14), (KERB + WALK + 0.06, 0.14), (KERB + WALK + 0.06, -0.1)], walk)
    f.put(kerb, edge)
    f.put(stone, walk)

    def mark(p, d, long, wide, y=0.006):
        """A painted stripe with its middle at p, along d."""
        s = (-d[1], d[0])
        m = Mesh()
        flat((p[0] - d[0] * long / 2 - s[0] * wide / 2, y, p[1] - d[1] * long / 2 - s[1] * wide / 2), (d[0] * long, 0, d[1] * long), (s[0] * wide, 0, s[1] * wide), (0, 1, 0), m)
        f.put(white, m)
    dash = middle(0.5)
    dn = normals(dash, False)
    for i in range(8, len(dash) - 24, 12):
        if abs(dash[i][1] - 22) < 5: continue
        # In short pieces, so that it follows the bend.
        for k in range(6):
            p, n = dash[i + k], dn[i + k]
            mark(p, (n[1], -n[0]), 0.52, 0.12)
    for k in range(8): mark((-3.06 + k * 0.875, 22.0), (0, 1), 3.2, 0.45)
    for x, z in ((1.2, 6.0), (-1.1, -21.0), (40.0, -61.2)):
        # Only what is seen from above: wheels roll over it, and a slanted edge of a centimetre is a ramp to them.
        ring = lambda r, y, inner, m: m.grid([[m.point((x + q * math.cos(a), y, z + q * math.sin(a)), (0, 1, 0), (x + q * math.cos(a), z + q * math.sin(a)))
                                              for a in (2 * math.pi * k / 28 for k in range(29))] for q in (r, inner)])
        lid = Mesh()
        ring(0.34, 0.004, 0.0, lid)
        for k in range(-3, 4):
            for j in range(-3, 4):
                if math.hypot(k, j) < 3.3: flat((x + k * 0.075 - 0.026, 0.007, z + j * 0.075 + 0.010), (0.052, 0, 0), (0, 0, -0.020), (0, 1, 0), lid)
        f.put(iron, lid)
        rim = Mesh()
        ring(0.34, 0.007, 0.315, rim)
        f.put(iron, rim)
    return f


# Houses

def house(name, wall, trim, shut, wide=8.0, deep=7.5, floors=2, columns=3, door=1, roof=('#8a4a34', '#c98a68'), lit=(), seed=1):
    f = File(name)
    c, b = plaster(11)
    walls = f.material('plaster', wall, 0.92, picture=kept('plaster', c, 256, 256), bump=kept('plaster bump', b, 256, 256, 1.0), size=2.2, bump_scale=0.6)
    base = f.material('plinth', trim, 0.85, bump=kept('plaster bump', b, 256, 256, 1.0), size=1.5)
    paint_ = f.material('frame', '#ece8df', 0.45)
    wood_ = f.material('shutter', shut, 0.55)
    glass = f.material('glass', '#11171c', 0.05)
    warm = f.material('lit window', '#f2c98c', 0.4, glow='#ffb765', strength=0.9)
    curtain = f.material('curtain', '#b9b2a4', 0.95)
    r0, r1 = [[int(x[i:i + 2], 16) for i in (1, 3, 5)] for x in roof]
    c, b = tiles(r0, r1)
    clay = f.material('tiles', rough=0.85, picture=kept('tiles' + roof[0], c, 512, 384), bump=kept('tiles bump', b, 512, 384, 2.6), size=(1.76, 2.0))
    metal = f.material('zinc', '#8b8f92', 0.45, 0.8)
    brass = f.material('brass', '#b08a3e', 0.3, 1.0)
    high, tall = 0.35 + floors * 2.9, 2.9
    x0, z1 = -wide / 2, deep / 2

    # Openings in the front: (left, bottom, right, top, kind).
    holes = []
    for level in range(floors):
        for k in range(columns):
            cx = x0 + wide * (k + 0.5) / columns
            y = 0.35 + level * tall
            if level == 0 and k == door: holes.append((cx - 0.52, 0.35, cx + 0.52, 0.35 + 2.25, 'door'))
            else: holes.append((cx - 0.50, y + 0.88, cx + 0.50, y + 2.32, 'window'))

    def pierced(holes, left, right, bottom, top, put, n, into):
        """A wall in the plane that `put` makes from (across, up), without its openings, and their sides."""
        xs = sorted({left, right, *[h[0] for h in holes], *[h[2] for h in holes]})
        ys = sorted({bottom, top, *[h[1] for h in holes], *[h[3] for h in holes]})
        m = Mesh()
        for a, b in zip(xs, xs[1:]):
            for c, d in zip(ys, ys[1:]):
                mx, my = (a + b) / 2, (c + d) / 2
                if any(h[0] < mx < h[2] and h[1] < my < h[3] for h in holes): continue
                q = [m.point(put(x, y, 0), n, (x, -y)) for x, y in ((a, c), (b, c), (b, d), (a, d))]
                m.quad(*q)
        for a, c, b, d, _ in holes:
            for (p, q, s) in (((a, c), (a, d), (1, 0)), ((b, c), (b, d), (-1, 0)), ((a, d), (b, d), (0, -1)), ((a, c), (b, c), (0, 1))):
                side = sub(put(p[0] + s[0], p[1] + s[1], 0), put(p[0], p[1], 0))
                w = [m.point(put(x, y, t), side, (x + t, -y - t)) for (x, y), t in ((p, 0), (q, 0), (q, into), (p, into))]
                m.quad(*w)
        return m
    front = lambda x, y, t: (x, y, z1 - t)
    f.put(walls, pierced(holes, x0, -x0, 0.35, high, front, (0, 0, 1), 0.16))
    # The other three sides, with a window on each floor of the back and one at each end.
    back = [(h[0], h[1], h[2], h[3], 'window') for h in holes if h[4] == 'window']
    f.put(walls, pierced(back, x0, -x0, 0.35, high, lambda x, y, t: (x, y, -z1 + t), (0, 0, -1), 0.16))
    ends = [(-0.45, 0.35 + l * tall + 0.95, 0.45, 0.35 + l * tall + 2.25, 'window') for l in range(floors)]
    f.put(walls, pierced(ends, -z1, z1, 0.35, high, lambda z, y, t: (-x0 - t, y, z), (1, 0, 0), 0.16))
    f.put(walls, pierced(ends, -z1, z1, 0.35, high, lambda z, y, t: (x0 + t, y, z), (-1, 0, 0), 0.16))
    f.put(base, box(wide + 0.08, 0.37, deep + 0.08, 0.02, 2))

    number = [0]

    def window(cx, y0, w, h, turn, at, shutters=True):
        """A window that looks along +z in its own place, then turned and moved."""
        parts = []
        bar = 0.055
        def add_(material, m): parts.append((material, m))
        for x in (-w / 2 + bar / 2, w / 2 - bar / 2): add_(paint_, box(bar, h, 0.06, 0.006, 2).move(x, 0, -0.11))
        for y in (0, h - bar): add_(paint_, box(w, bar, 0.06, 0.006, 2).move(0, y, -0.11))
        add_(paint_, box(0.045, h, 0.05, 0.006, 2).move(0, 0, -0.112))
        for y in (h * 0.36, h * 0.68): add_(paint_, box(w, 0.028, 0.035, 0.005, 1).move(0, y, -0.112))
        number[0] += 1
        on = number[0] in lit
        add_(warm if on else glass, flat((-w / 2, 0, -0.125), (w, 0, 0), (0, h, 0), (0, 0, 1), Mesh()))
        if number[0] % 3 != 0:
            # Curtains, seen through the glass.
            for s in (-1, 1):
                rows = [[(s * (w / 2 - (0.02 + 0.26 * k / 10) * (0.75 + 0.25 * t)), h * t, -0.1235 + 0.0015 * math.sin(k * 2.4)) for k in range(11)] for t in (0.02, 0.35, 1.0)]
                m = sheet(rows)
                m.n = [(0.35 * math.cos(k * 2.4), 0, 0.93) for _ in range(3) for k in range(11)]
                add_(curtain, turned(m, (0, 0, 1)))
        add_(base, box(w + 0.16, 0.05, 0.22, 0.012, 3).move(0, -0.05, -0.02))
        if shutters:
            for s in (-1, 1):
                cx_ = s * (w / 2 + w * 0.25 + 0.03)
                for x in (-w * 0.25 + 0.03, w * 0.25 - 0.03): add_(wood_, box(0.06, h, 0.035, 0.006, 1).move(cx_ + x, 0, 0.022))
                for y in (0, h / 2 - 0.03, h - 0.07): add_(wood_, box(w * 0.5, 0.07, 0.034, 0.005, 1).move(cx_, y, 0.022))
                n = int(h / 0.062)
                for i in range(n):
                    y = 0.05 + i * (h - 0.1) / n
                    slat = Mesh()
                    flat((-w * 0.25 + 0.05, y, 0.030), (w * 0.5 - 0.10, 0, 0), (0, 0.055, -0.022), unit((0, 0.4, 1)), slat)
                    add_(wood_, slat.move(cx_, 0, 0))
        for material, m in parts: f.put(material, m.turn('y', turn).move(*at(cx, y0)))

    def turned(m, way):
        for i, (a, b, c) in enumerate(m.t):
            if dot(cross(sub(m.p[b], m.p[a]), sub(m.p[c], m.p[a])), way) < 0: m.t[i] = (a, c, b)
        return m
    for a, c, b, d, kind in holes:
        if kind == 'window': window((a + b) / 2, c, b - a, d - c, 0, lambda x, y: (x, y, z1))
    for a, c, b, d, kind in back: window((a + b) / 2, c, b - a, d - c, 180, lambda x, y: (x, y, -z1))
    for a, c, b, d, kind in ends:
        window(0, c, b - a, d - c, 90, lambda x, y: (-x0, y, 0), False)
        window(0, c, b - a, d - c, -90, lambda x, y: (x0, y, 0), False)

    # The door with its frame, two steps and a roof over it.
    for a, c, b, d, kind in holes:
        if kind != 'door': continue
        cx, w, h = (a + b) / 2, b - a, d - c
        for x in (a + 0.035, b - 0.035): f.put(paint_, box(0.07, h, 0.09, 0.008, 2).move(x, c, z1 - 0.10))
        f.put(paint_, box(w, 0.07, 0.09, 0.008, 2).move(cx, d - 0.07, z1 - 0.10))
        leaf = w - 0.14
        f.put(wood_, box(leaf, h - 0.07, 0.045, 0.004, 2).move(cx, c, z1 - 0.12))
        for y, t in ((0.18, 0.62), (0.92, 0.38), (1.42, 0.62)):
            for s in (-1, 1): f.put(wood_, box(leaf * 0.36, t, 0.022, 0.009, 2).move(cx + s * leaf * 0.225, c + y, z1 - 0.095))
        f.put(brass, tube([(cx + leaf * 0.40, c + 1.02, z1 - 0.095), (cx + leaf * 0.40, c + 1.02, z1 - 0.045), (cx + leaf * 0.28, c + 1.02, z1 - 0.045)], 0.011, 10))
        f.put(brass, box(0.24, 0.045, 0.012, 0.005, 2).move(cx, c + 0.78, z1 - 0.092))
        f.put(base, box(w + 0.5, 0.35, 0.40, 0.015, 2).move(cx, 0, z1 + 0.20), box(w + 0.9, 0.175, 0.75, 0.015, 2).move(cx, 0, z1 + 0.375))
        f.put(paint_, box(w + 0.55, 0.05, 0.62, 0.01, 2).move(cx, d + 0.16, z1 + 0.29))
        for s in (-1, 1): f.put(paint_, tube([(cx + s * (w / 2 + 0.16), d - 0.18, z1 + 0.01), (cx + s * (w / 2 + 0.16), d - 0.02, z1 + 0.16), (cx + s * (w / 2 + 0.16), d + 0.17, z1 + 0.46)], 0.02, 10))

    # The roof goes along x. Its lowest point stands out over the wall.
    over, rise = 0.42, 0.62
    run = deep / 2 + over
    top = high + deep / 2 * rise
    for s in (-1, 1):
        n = unit((0, 1, s * rise))
        low, ridge = high - over * rise + 0.12, top + 0.12
        long = math.hypot(run, ridge - low)
        m = Mesh()
        a = [m.point(p, n, uv) for p, uv in (((x0 - 0.3, low, s * run), (x0 - 0.3, long)), ((-x0 + 0.3, low, s * run), (-x0 + 0.3, long)), ((-x0 + 0.3, ridge, 0), (-x0 + 0.3, 0)), ((x0 - 0.3, ridge, 0), (x0 - 0.3, 0)))]
        m.quad(*a)
        f.put(clay, m)
        under = Mesh()
        a = [under.point(p, mul(n, -1), (p[0], p[2])) for p in ((x0 - 0.3, low - 0.10, s * run), (-x0 + 0.3, low - 0.10, s * run), (-x0 + 0.3, ridge - 0.10, 0), (x0 - 0.3, ridge - 0.10, 0))]
        under.quad(*a)
        f.put(paint_, under)
        f.put(paint_, box(wide + 0.6, 0.14, 0.03, 0.004, 1).move(0, low - 0.13, s * run))
        for e in (-1, 1):
            board = Mesh()
            x = e * (wide / 2 + 0.3)
            a = [board.point(p, (e, 0, 0), (p[2], p[1])) for p in ((x, low - 0.12, s * run), (x, low + 0.01, s * run), (x, ridge + 0.01, 0), (x, ridge - 0.12, 0))]
            board.quad(*a)
            f.put(paint_, board)
        gutter = Mesh()
        rows = [[gutter.point((x, low - 0.03 - 0.065 * math.sin(a), s * (run + 0.075 - 0.065 * math.cos(a))), (0, -math.sin(a), -s * math.cos(a)), (0, 0)) for a in (math.pi * i / 10 for i in range(11))] for x in (x0 - 0.3, -x0 + 0.3)]
        gutter.grid(rows)
        f.put(metal, gutter)
        inner = Mesh()
        rows = [[inner.point((x, low - 0.03 - 0.060 * math.sin(a), s * (run + 0.075 - 0.060 * math.cos(a))), (0, math.sin(a), s * math.cos(a)), (0, 0)) for a in (math.pi * i / 10 for i in range(11))] for x in (x0 - 0.3, -x0 + 0.3)]
        inner.grid(rows)
        f.put(metal, inner)
        f.put(metal, tube([(-x0 - 0.12, low - 0.09, s * (run + 0.06)), (-x0 - 0.12, low - 0.28, s * (run - 0.02)), (-x0 - 0.12, low - 0.55, s * (deep / 2 + 0.06)), (-x0 - 0.12, 0.05, s * (deep / 2 + 0.06))], 0.042, 12))
    f.put(clay, tube([(x0 - 0.3 + (wide + 0.6) * i / 24, top + 0.10, 0) for i in range(25)], 0.10, 12))
    gable = Mesh()
    for e in (-1, 1):
        a = [gable.point(p, (e, 0, 0), (p[2], -p[1])) for p in ((e * wide / 2, high, -z1), (e * wide / 2, high, z1), (e * wide / 2, top, 0))]
        gable.tri(*a)
    f.put(walls, gable)
    dice = random.Random(seed)
    cx = dice.choice((-1, 1)) * wide * 0.28
    f.put(walls, box(0.75, 1.5, 0.5, 0.01, 1).move(cx, top - 0.75, -0.7))
    f.put(base, box(0.87, 0.09, 0.62, 0.012, 2).move(cx, top + 0.75, -0.7))
    for s in (-1, 1): f.put(clay, lathe([(0.0, 0.0), (0.10, 0.0), (0.085, 0.26), (0.07, 0.26), (0.07, 0.05), (0, 0.05)], 20, 30).move(cx + s * 0.18, top + 0.84, -0.7))
    return f


def lamp():
    f = File('street-lamp')
    iron = f.material('iron', '#1d2422', 0.45, 0.6)
    glass = f.material('lamp glass', '#ffe9c4', 0.3, glow='#ffc27a', strength=3.0)
    f.put(iron, lathe(rounded([(0, 0), (0.17, 0), (0.17, 0.10), (0.12, 0.16), (0.11, 0.55), (0.075, 0.62), (0.055, 0.70), (0.040, 3.55), (0.055, 3.58), (0.055, 3.64), (0, 3.64)], 0.02, 3), 28, 35))
    for y in (0.66, 1.35, 3.2): f.put(iron, lathe(rounded([(0.03, y - 0.03), (0.075, y - 0.02), (0.075, y + 0.02), (0.03, y + 0.03)], 0.015, 3), 24, 30))
    f.put(glass, lathe([(0.0, 3.64), (0.10, 3.64), (0.17, 4.02), (0.0, 4.02)], 6, 20))
    for k in range(6):
        a = math.pi * k / 3
        f.put(iron, tube([(0.103 * math.cos(a), 3.64, 0.103 * math.sin(a)), (0.175 * math.cos(a), 4.03, 0.175 * math.sin(a))], 0.009, 6))
    f.put(iron, lathe(rounded([(0, 4.02), (0.21, 4.02), (0.21, 4.045), (0.09, 4.17), (0.04, 4.19), (0.03, 4.24), (0.0, 4.28)], 0.01, 3), 24, 30))
    return f


def garden_wall():
    f = File('garden-wall')
    c, b = slabs(5, 8, (120, 108, 94), (182, 168, 148), 0.004, 31)
    stone = f.material('stones', rough=0.9, picture=kept('stones', c, 512, 512), bump=kept('stones bump', b, 512, 512, 1.6), size=(1.6, 1.0))
    cap = f.material('cap', '#b9b2a5', 0.8)
    m = Mesh()
    x, h, d = 1.5, 0.62, 0.13
    for s in (-1, 1):
        flat((-x, 0, s * d), (2 * x, 0, 0), (0, h, 0), (0, 0, s), m)
        flat((s * x, 0, -d), (0, 0, 2 * d), (0, h, 0), (s, 0, 0), m)
    f.put(stone, m)
    f.put(cap, box(3.02, 0.07, 0.34, 0.018, 3).move(0, h, 0))
    return f


def post_box():
    f = File('post-box')
    red = f.material('red', '#a3161a', 0.3)
    black = f.material('black', '#101010', 0.6)
    plate = f.material('plate', '#ece9df', 0.5)
    f.put(black, lathe(rounded([(0, 0), (0.27, 0), (0.27, 0.16), (0.24, 0.18), (0, 0.18)], 0.01, 3), 48, 30))
    f.put(red, lathe(rounded([(0.235, 0.17), (0.235, 1.30), (0.275, 1.33), (0.275, 1.40), (0.24, 1.44), (0.12, 1.53), (0.0, 1.55)], 0.02, 5), 64, 30))
    for y in (0.22, 1.24): f.put(red, lathe(rounded([(0.23, y - 0.02), (0.248, y - 0.015), (0.248, y + 0.015), (0.23, y + 0.02)], 0.006, 3), 64, 30))
    f.put(black, box(0.26, 0.04, 0.05, 0.004, 2).move(0, 1.13, 0.215))
    f.put(red, box(0.30, 0.018, 0.08, 0.006, 3).move(0, 1.175, 0.225))
    f.put(plate, box(0.15, 0.20, 0.03, 0.004, 2).move(0, 0.82, 0.215))
    for k in range(6): f.put(black, box(0.11 if k else 0.07, 0.008, 0.002, 0.0005, 1).move(0, 0.98 - k * 0.025, 0.231))
    return f


def letter():
    f = File('letter')
    paper = f.material('paper', '#f3ecdb', 0.8)
    ink = f.material('ink', '#27324e', 0.7)
    stamp = f.material('stamp', '#a8322b', 0.6)
    seal = f.material('seal', '#7d1518', 0.35)
    f.put(paper, box(0.24, 0.005, 0.165, 0.002, 2))
    for k, w in enumerate((0.09, 0.075, 0.06)): f.put(ink, box(w, 0.0006, 0.004, 0.0002, 1).move(0.015 + (w - 0.09) / 2, 0.005, 0.005 + k * 0.018))
    f.put(stamp, box(0.026, 0.0008, 0.032, 0.0003, 1).move(0.095, 0.005, -0.055))
    f.put(seal, lathe(rounded([(0.013, 0.0), (0.012, 0.003), (0, 0.003)], 0.001, 2), 24, 30).move(-0.095, 0.005, 0.055))
    return f


if __name__ == '__main__':
    out = sys.argv[1]
    street().write(out + '/street.glb', stand=False)
    house('house-a', '#e8cfa6', '#a89f90', '#2f5d63', lit=(2,), seed=1).write(out + '/house-a.glb', stand=False)
    house('house-b', '#dfe0d6', '#9c978d', '#7a3b2e', wide=9.0, columns=4, door=0, roof=('#6e4236', '#b5795d'), lit=(3, 5), seed=5).write(out + '/house-b.glb', stand=False)
    house('house-c', '#d79f86', '#a59b8b', '#46563a', wide=6.4, deep=7.0, floors=3, columns=2, door=1, lit=(4,), seed=8).write(out + '/house-c.glb', stand=False)
    for f in (lamp(), garden_wall(), post_box(), letter()): f.write(out + '/' + f.name + '.glb', stand=False)
