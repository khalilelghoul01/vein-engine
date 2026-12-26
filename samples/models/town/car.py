"""A small car and its wheel for the sample `the-letter`: python3 car.py FOLDER. The front looks along -z, the ground is y = 0."""
import math, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from shapes import *

LONG, WIDE, AXLE, TYRE, TRACK = 2.02, 0.875, 1.27, 0.33, 0.755
ARCH = 0.395


def power(x, n): return math.copysign(abs(x) ** n, x)


def smooth(a, b, x):
    t = min(max((x - a) / (b - a), 0.0), 1.0)
    return t * t * (3 - 2 * t)


def shoulder(z):
    """How high the edge between side and bonnet is."""
    return 0.70 + 0.21 * smooth(-2.05, -0.9, z) + 0.035 * smooth(0.5, 1.4, z) - 0.05 * smooth(1.55, 1.9, z)


def outline(a, wide, long, corner):
    """Around the car, seen from above. a = 0 is the right side, a quarter is the back."""
    return wide * power(math.cos(a), corner), long * power(math.sin(a), corner)


def ring(count, corner):
    """Angles that give points at even distances along the outline."""
    fine = [2 * math.pi * i / 4000 for i in range(4001)]
    way, out = [0.0], []
    p = [outline(a, WIDE, LONG, corner) for a in fine]
    for a, b in zip(p, p[1:]): way.append(way[-1] + math.dist(a, b))
    k = 0
    for i in range(count):
        want = way[-1] * i / count
        while way[k + 1] < want: k += 1
        out.append(fine[k] + (fine[k + 1] - fine[k]) * (want - way[k]) / max(way[k + 1] - way[k], 1e-9))
    return out


def body_point(a, q):
    """A point of the lower body: q goes from the sill, 0, to the shoulder, 1."""
    x, z = outline(a, 1.0, 1.0, 0.36)
    # Bulging a little in the middle, rounded over at the shoulder and drawn in at the sill.
    side = 1 - 0.07 * (1 - q) ** 3 - 0.012 * math.sin(math.pi * min(q / 0.62, 1.0) + math.pi) * 0 - 0.055 * smooth(0.72, 1.0, q) ** 2
    end = 1 - 0.05 * (1 - q) ** 2 - 0.075 * smooth(0.55, 1.0, q) ** 1.5
    # Seen from above the front is narrower than the middle.
    slim = 1 - 0.07 * smooth(0.35, 1.0, abs(z)) - (0.03 * smooth(0.5, 1.0, -z))
    # A line pressed into the side, below the windows.
    crease = 0.010 * math.exp(-((q - 0.70) / 0.05) ** 2) * smooth(0.2, 0.6, abs(x))
    X = x * WIDE * side * slim + math.copysign(crease, x)
    Z = z * LONG * end
    top = shoulder(Z)
    low = 0.20 + 0.05 * smooth(0.75, 1.0, abs(z))
    return (X, low + q * (top - low), Z)


def grid_normals(m, rows, closed):
    """Normals from the neighbours in a grid of point numbers."""
    for i, row in enumerate(rows):
        n = len(row) - (1 if closed else 0)
        for j in range(n):
            a, b = m.p[rows[max(i - 1, 0)][j]], m.p[rows[min(i + 1, len(rows) - 1)][j]]
            if closed: c, d = m.p[row[(j - 1) % n]], m.p[row[(j + 1) % n]]
            else: c, d = m.p[row[max(j - 1, 0)]], m.p[row[min(j + 1, n - 1)]]
            m.n[row[j]] = unit(cross(sub(d, c), sub(b, a)))
        if closed: m.n[row[-1]] = m.n[row[0]]


def outward(m, middle):
    for i, (p, n) in enumerate(zip(m.p, m.n)):
        if dot(n, sub(p, middle)) < 0: m.n[i] = mul(n, -1)


def car(color='#a51d1d', name='car'):
    f = File(name)
    paint_ = f.material('paint', color, 0.22, 0.0)
    glass = f.material('glass', '#0c1114', 0.04)
    black = f.material('plastic', '#17181a', 0.62)
    chrome = f.material('chrome', '#c9ccd0', 0.16, 1.0)
    dark = f.material('dark', '#050506', 0.95)
    lamp = f.material('headlight', '#59616a', 0.06, 0.35)
    bulb = f.material('lens', '#f2f5f8', 0.1, glow='#fff1d6', strength=1.2)
    red = f.material('taillight', '#3d0303', 0.08, glow='#ff1408', strength=0.12)
    amber = f.material('indicator', '#c96a10', 0.2, glow='#ff8a10', strength=0.4)
    plate = f.material('plate', '#e8e8e2', 0.4)

    # The lower body, with the arches cut out: a corner that would lie in an arch goes to its edge.
    around, high = 260, 34
    angles = ring(around, 0.36)
    angles.append(angles[0] + 2 * math.pi)
    qs = [i / high for i in range(high + 1)]
    pts = [[body_point(a, q) for a in angles] for q in qs]

    def arch(p):
        if abs(p[0]) < 0.62: return None
        for z in (-AXLE, AXLE):
            if math.hypot(p[2] - z, p[1] - TYRE) < ARCH: return z
        return None
    skin = Mesh()
    rows = [[skin.point(p, (0, 1, 0), (0, 0)) for p in row] for row in pts]
    grid_normals(skin, rows, True)
    outward(skin, (0, 0.5, 0))
    for i in range(len(rows)):
        for j in range(len(angles)):
            p = pts[i][j]
            z = arch(p)
            if z is not None:
                dz, dy = p[2] - z, p[1] - TYRE
                k = ARCH / max(math.hypot(dz, dy), 1e-6)
                skin.p[rows[i][j]] = (p[0], TYRE + dy * k, z + dz * k)
    cladding = Mesh()
    cladding.p, cladding.n, cladding.uv = list(skin.p), list(skin.n), list(skin.uv)
    for i in range(high):
        for j in range(around):
            corners = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]
            if all(arch(pts[a][b]) is not None for a, b in corners): continue
            (cladding if qs[i] < 0.17 else skin).quad(*[rows[a][b] for a, b in corners])
    f.put(paint_, skin)
    f.put(black, cladding)

    # Bonnet and everything else that looks up, below the windows. Its rows end on the upper edge of the ring.
    half = [body_point(-math.pi / 2 + math.pi * i / 400, 1.0) for i in range(401)]

    def width(z):
        if z <= half[0][2]: return 0.0
        for a, b in zip(half, half[1:]):
            if a[2] <= z <= b[2]: return a[0] + (b[0] - a[0]) * (z - a[2]) / max(b[2] - a[2], 1e-9)
        return 0.0

    def rise(x, z):
        u = min(abs(x) / max(width(z), 1e-3), 1.0)
        ends = 1 - smooth(1.15, 1.86, abs(z))
        fold = 0.012 * math.exp(-((abs(x) - 0.50) / 0.07) ** 2) * smooth(-0.9, -1.2, z)
        return shoulder(z) + (0.045 * (1 - u ** 2.4) + fold * (1 - u ** 4)) * ends
    top, grid = Mesh(), []
    picks = [k for k in range(around) if -math.pi / 2 <= (angles[k] + math.pi) % (2 * math.pi) - math.pi <= math.pi / 2]
    picks.sort(key=lambda k: (angles[k] + math.pi) % (2 * math.pi) - math.pi)
    for k in picks:
        x, _, z = pts[-1][k]
        row = []
        for c in range(33):
            px = x * (-1 + 2 * c / 32)
            e = 0.012
            n = unit((rise(px - e, z) - rise(px + e, z), 2 * e, (rise(px, z - e) - rise(px, z + e)) if abs(z) < 1.8 else 0.0))
            row.append(top.point((px, rise(px, z), z), n, (0, 0)))
        grid.append(row)
    top.grid(grid)
    f.put(paint_, top)

    # Windows and roof: one ring that gets narrower to the top.
    count, up = 200, 26
    ang = ring(count, 0.42)
    ang.append(ang[0] + 2 * math.pi)

    def house(a, q):
        x, z = outline(a, 1.0, 1.0, 0.42)
        wide = 0.775 - 0.165 * q - 0.02 * q * q
        z0, z1 = -1.02 + 0.80 * q - 0.10 * q * (1 - q), 1.74 - 0.44 * q + 0.10 * q * (1 - q)
        belt = 0.90
        return (x * wide, belt + 0.50 * math.sin(q * math.pi / 2) ** 0.92, (z0 + z1) / 2 + z * (z1 - z0) / 2)
    hq = [i / up for i in range(up + 1)]
    hp = [[house(a, q) for a in ang] for q in hq]
    cabin = Mesh()
    hr = [[cabin.point(p, (0, 1, 0), (0, 0)) for p in row] for row in hp]
    grid_normals(cabin, hr, True)
    outward(cabin, (0, 1.0, 0.3))
    pane = Mesh()
    pane.p, pane.n, pane.uv = [sub(p, mul(n, 0.004)) for p, n in zip(cabin.p, cabin.n)], list(cabin.n), list(cabin.uv)
    seal = Mesh()
    seal.p, seal.n, seal.uv = list(cabin.p), list(cabin.n), list(cabin.uv)
    # Behind both, so that no light comes through where they meet.
    lining = Mesh()
    lining.p, lining.n, lining.uv = [sub(p, mul(n, 0.012)) for p, n in zip(cabin.p, cabin.n)], list(cabin.n), list(cabin.uv)
    lining.grid(hr)
    f.put(dark, lining)

    def kind(i, j):
        """What this part of the ring is: a window or a post between two."""
        a = (ang[j] + ang[j + 1]) / 2 % (2 * math.pi)
        x, z = outline(a, 1.0, 1.0, 0.42)
        q = (hq[i] + hq[i + 1]) / 2
        if q < 0.05: return 'seal'
        if q > 0.86: return 'paint'
        if abs(x) > 0.93:
            if -0.86 < z < -0.06 or 0.01 < z < 0.70: return 'glass'
            if -0.06 <= z <= 0.01: return 'seal'
            return 'paint'
        if abs(x) < 0.90 and z < 0: return 'glass'
        if abs(x) < 0.86 and z > 0: return 'glass' if q > 0.16 else 'paint'
        return 'paint'
    for i in range(up):
        for j in range(count):
            m = {'glass': pane, 'paint': cabin, 'seal': seal}[kind(i, j)]
            m.quad(hr[i][j], hr[i][j + 1], hr[i + 1][j + 1], hr[i + 1][j])
    f.put(paint_, cabin)
    f.put(glass, pane)
    f.put(black, seal)
    roof, rr = Mesh(), []
    last = hp[-1]
    c = (0.0, last[0][1], sum(p[2] for p in last[:-1]) / count)
    for t in [i / 10 for i in range(11)]:
        k = 1 - t
        rr.append([roof.point((c[0] + (p[0] - c[0]) * k, p[1] + 0.045 * (1 - k ** 2.2), c[2] + (p[2] - c[2]) * k), (0, 1, 0), (0, 0)) for p in last])
    roof.grid(rr)
    grid_normals(roof, rr[:-1], True)
    outward(roof, (0, 0, 0.3))
    f.put(paint_, roof)

    # Lines between the panels: thin and dark, along the skin.
    def along(points, r=0.0032): f.put(dark, tube(points, r, 6))

    def side_at(z, y, out=0.0):
        """The point of the right side at this place."""
        best = min((p for row in pts for p in row if p[0] > 0.4), key=lambda p: (p[2] - z) ** 2 + (p[1] - y) ** 2)
        return best[0] + out
    for s in (-1, 1):
        for z0, z1 in ((-0.72, -0.72), (0.30, 0.30)):
            along([(s * side_at(z0, y, 0.0005), y, z0) for y in [0.30 + 0.58 * i / 14 for i in range(15)]])
        along([(s * side_at(1.02 - 0.18 * (1 - i / 14), 0.40 + 0.48 * i / 14, 0.0005), 0.40 + 0.48 * i / 14, 0.80 + 0.22 * (i / 14)) for i in range(15)])
        along([(s * side_at(z, 0.30, 0.0005), 0.30, z) for z in [-0.72 + 1.52 * i / 20 for i in range(21)]])
        # Handles, mirrors, a strip over the arches, the wells behind the wheels.
        for z in (0.17, 0.80):
            f.put(paint_, box(0.022, 0.026, 0.15, 0.010, 4).move(s * (side_at(z, 0.80) + 0.016), 0.785, z))
        f.put(paint_, box(0.17, 0.115, 0.085, 0.036, 6).move(s * 0.90, 0.93, -0.70))
        f.put(black, box(0.10, 0.03, 0.05, 0.012, 3).move(s * 0.80, 0.93, -0.70))
        f.put(chrome, box(0.135, 0.085, 0.006, 0.003, 2).move(s * 0.90, 0.945, -0.655))
        for z in (-AXLE, AXLE):
            arc = [math.pi * (-0.10 + 1.20 * i / 36) for i in range(37)]
            line = [(s * (side_at(z + ARCH * math.cos(a), TYRE + ARCH * math.sin(a)) - 0.004), TYRE + ARCH * math.sin(a), z + ARCH * math.cos(a)) for a in arc]
            f.put(black, tube([p for p in line if p[1] > 0.22], 0.017, 10))
            well = Mesh()
            grid = [[well.point((s * x, TYRE + ARCH * math.sin(a), z + ARCH * math.cos(a)), (0, -math.sin(a), -math.cos(a)), (0, 0)) for a in arc] for x in (0.46, 0.84)]
            well.grid(grid)
            back = [well.point((s * 0.46, TYRE + ARCH * math.sin(a), z + ARCH * math.cos(a)), (s, 0, 0), (0, 0)) for a in arc]
            mid = well.point((s * 0.46, TYRE, z), (s, 0, 0), (0, 0))
            for a, b in zip(back, back[1:]): well.tri(mid, a, b)
            f.put(dark, well)
    # Under it nothing shines through.
    f.put(dark, box(1.0, 0.05, 3.6, 0.01, 2).move(0, 0.20, 0), box(1.55, 0.05, 1.70, 0.01, 2).move(0, 0.20, 0))

    # The face: lamps, grille, plate.
    def front_at(x, y, sign):
        """Where the front or the back of the body is, at this place of the picture seen from there."""
        z = sign * 1.9
        for _ in range(12):
            low = 0.20 + 0.05 * smooth(0.75, 1.0, abs(z) / LONG)
            q = min(max((y - low) / (shoulder(z) - low), 0.0), 1.0)
            # From the right corner to the left one, by halves.
            a, b = (0.0, math.pi) if sign > 0 else (0.0, -math.pi)
            for _ in range(40):
                m = (a + b) / 2
                if body_point(m, q)[0] > x: a = m
                else: b = m
            z = body_point((a + b) / 2, q)[2]
        return z

    def patch(material, x0, x1, y0, y1, sign, out, nx=28, ny=14, r=0.35, edge=0.005):
        """Something that lies on the skin: a lamp or a grille, with rounded corners. Its border stays `edge` above the skin, or the facets cut it."""
        m, grid = Mesh(), []
        cx, cy, hx, hy = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2
        for i in range(ny + 1):
            v = -1 + 2 * i / ny
            row = []
            for j in range(nx + 1):
                u = -1 + 2 * j / nx
                # A square turned into a rounded one.
                x, y = cx + hx * u * math.sqrt(1 - r * v * v / 2), cy + hy * v * math.sqrt(1 - r * u * u / 2)
                rise = (out - edge) * (1 - max(abs(u), abs(v)) ** 6)
                row.append(m.point((x, y, front_at(x, y, sign) + sign * (edge + rise)), (0, 0, sign), (0, 0)))
            grid.append(row)
        m.grid(grid)
        grid_normals(m, grid, False)
        outward(m, (0, 0.5, 0))
        f.put(material, m)
    for s in (-1, 1):
        a, b = sorted((s * 0.42, s * 0.74))
        patch(black, a - 0.02, b + 0.02, 0.555, 0.685, -1, 0.010)
        patch(lamp, a, b, 0.572, 0.668, -1, 0.024, edge=0.012)
        for x in (0.51, 0.63): patch(bulb, s * x - 0.034, s * x + 0.034, 0.588, 0.652, -1, 0.034, 10, 10, 1.0, edge=0.026)
        a, b = sorted((s * 0.46, s * 0.70))
        patch(amber, a, b, 0.40, 0.43, -1, 0.012, 8, 3)
        a, b = sorted((s * 0.46, s * 0.715))
        patch(black, a - 0.015, b + 0.015, 0.605, 0.815, 1, 0.012)
        patch(red, a, b, 0.62, 0.80, 1, 0.024, edge=0.012)
        patch(plate, a + 0.05, b - 0.05, 0.645, 0.675, 1, 0.030, 8, 3, edge=0.026)
    patch(black, -0.36, 0.36, 0.565, 0.665, -1, 0.012, 20)
    for k in range(4): f.put(chrome, box(0.66, 0.006, 0.010, 0.003, 2).move(0, 0.580 + k * 0.024, front_at(0, 0.6, -1) - 0.012))
    patch(black, -0.52, 0.52, 0.30, 0.42, -1, 0.010, 24)
    patch(plate, -0.24, 0.24, 0.43, 0.53, -1, 0.014, 10, 3, 0.05)
    patch(plate, -0.24, 0.24, 0.44, 0.54, 1, 0.014, 10, 3, 0.05)
    patch(black, -0.55, 0.55, 0.28, 0.37, 1, 0.010, 24)
    for s in (-1, 1): f.put(chrome, lathe([(0.0, 0.0), (0.028, 0.0), (0.030, 0.10), (0.024, 0.10), (0.022, 0.02), (0, 0.02)], 18, 30).turn('x', 90).move(s * 0.45, 0.235, 1.86))
    return f


def near(points, x):
    """Where a line of points sorted by x is at this x."""
    for a, b in zip(points, points[1:]):
        if a[0] <= x <= b[0]:
            t = (x - a[0]) / max(b[0] - a[0], 1e-9)
            return tuple(p + (q - p) * t for p, q in zip(a, b))
    return points[0] if x < points[0][0] else points[-1]


def wheel():
    """Turns around x. The outside looks along +x as well as along -x, so that one model fits both sides."""
    f = File('wheel')
    rubber = f.material('rubber', '#141416', 0.88)
    alloy = f.material('alloy', '#b9bdc2', 0.28, 0.9)
    dark = f.material('dark', '#0a0a0b', 0.8)
    steel = f.material('steel', '#6d6f72', 0.35, 1.0)
    w = 0.098
    profile = rounded([(0.215, -w * 0.86), (0.235, -w), (0.300, -w * 1.02), (TYRE, -w * 0.72), (TYRE, w * 0.72), (0.300, w * 1.02), (0.235, w), (0.215, w * 0.86)], 0.03, 6)
    m = lathe(profile, 72, 40)
    f.put(rubber, m.turn('z', 90))
    # Grooves around it, and cuts across.
    for x in (-0.034, 0.0, 0.034): f.put(dark, lathe([(TYRE - 0.004, x - 0.0035), (TYRE + 0.0006, x - 0.0035), (TYRE + 0.0006, x + 0.0035), (TYRE - 0.004, x + 0.0035)], 72, 20).turn('z', 90))
    for i in range(48):
        for s in (-1, 1): f.put(dark, box(0.026, 0.002, 0.005, 0.0005, 1).move(s * 0.055, TYRE - 0.0012, 0).turn('x', i * 7.5 + s * 1.9))
    f.put(dark, lathe([(0.0, -0.030), (0.205, -0.030), (0.205, 0.030), (0.0, 0.030)], 48, 20).turn('z', 90))
    for s in (-1, 1):
        rim = lathe(rounded([(0.196, 0.030), (0.200, 0.074), (0.222, 0.086), (0.218, 0.094), (0.206, 0.092)], 0.006, 4), 72, 40)
        f.put(alloy, rim.turn('z', -90 * s))
        for i in range(5):
            for lean in (-9, 9):
                spoke = box(0.020, 0.165, 0.026, 0.008, 3)
                spoke.p = [(p[0] + 0.052 + 0.020 * (p[1] / 0.165), p[1] + 0.042, p[2] * (1.25 - 0.4 * p[1] / 0.165)) for p in spoke.p]
                if s < 0: spoke = mirrored(spoke)
                f.put(alloy, spoke.turn('x', i * 72 + lean))
        hub = lathe(rounded([(0.0, 0.080), (0.026, 0.080), (0.032, 0.074), (0.056, 0.066), (0.058, 0.028)], 0.005, 4), 40, 40)
        f.put(alloy, hub.turn('z', -90 * s))
        for i in range(5):
            bolt = lathe([(0.0, 0.074), (0.006, 0.074), (0.007, 0.060)], 8, 20)
            f.put(steel, bolt.turn('z', -90 * s).move(0, 0.043, 0).turn('x', i * 72 + 36))
        f.put(steel, lathe([(0.055, 0.036), (0.150, 0.036), (0.150, 0.030)], 48, 20).turn('z', -90 * s))
    return f


def mirrored(m):
    m.p = [(-p[0], p[1], p[2]) for p in m.p]
    m.n = [(-n[0], n[1], n[2]) for n in m.n]
    m.t = [(a, c, b) for a, b, c in m.t]
    return m


if __name__ == '__main__':
    out = sys.argv[1]
    car().write(out + '/car.glb', stand=False)
    wheel().write(out + '/wheel.glb', stand=False)
