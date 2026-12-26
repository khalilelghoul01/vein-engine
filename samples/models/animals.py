"""Animals and people for samples/wolf-wood, as .glb files: `python3 animals.py FOLDER`. Standard library only.

A body is one smooth skin around round shapes, each from one point to another with a radius at both ends. Legs are files of their own, with
the hip at 0, so that a Swing that `walks` can swing them. The front is negative z.
"""
import math, os, random, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, Noise, add, dot, lathe, mul, paint, sub, tube, unit


def skin(shapes, h=0.022, soft=0.05):
    """The surface around the shapes `(a, b, ra, rb)`, which flow into each other over `soft` metres."""
    made = []
    for a, b, ra, rb in shapes:
        d = sub(b, a)
        made.append((a, d, max(dot(d, d), 1e-9), ra, rb - ra))

    def far(p):
        out = 9.0
        for a, d, l, r, more in made:
            q = (p[0] - a[0], p[1] - a[1], p[2] - a[2])
            t = min(max((q[0] * d[0] + q[1] * d[1] + q[2] * d[2]) / l, 0.0), 1.0)
            x, y, z = q[0] - d[0] * t, q[1] - d[1] * t, q[2] - d[2] * t
            s = math.sqrt(x * x + y * y + z * z) - r - more * t
            e = max(soft - abs(out - s), 0.0) / soft
            out = min(out, s) - e * e * soft * 0.25
        return out

    lo = [min(min(a[k] - ra, b[k] - rb) for a, b, ra, rb in shapes) - h * 2 for k in range(3)]
    hi = [max(max(a[k] + ra, b[k] + rb) for a, b, ra, rb in shapes) + h * 2 for k in range(3)]
    n = [int((hi[k] - lo[k]) / h) + 2 for k in range(3)]
    at = lambda i, j, k: (lo[0] + i * h, lo[1] + j * h, lo[2] + k * h)
    f = [[[far(at(i, j, k)) for k in range(n[2])] for j in range(n[1])] for i in range(n[0])]
    m, of = Mesh(), {}
    for i in range(n[0] - 1):
        for j in range(n[1] - 1):
            for k in range(n[2] - 1):
                c = {(x, y, z): f[i + x][j + y][k + z] for x in (0, 1) for y in (0, 1) for z in (0, 1)}
                if min(c.values()) > 0 or max(c.values()) <= 0: continue
                total, many = [0.0, 0.0, 0.0], 0
                for a in c:
                    for e in range(3):
                        if a[e]: continue
                        b = tuple(1 if q == e else a[q] for q in range(3))
                        if (c[a] > 0) == (c[b] > 0): continue
                        t = c[a] / (c[a] - c[b])
                        for q in range(3): total[q] += a[q] + (t if q == e else 0)
                        many += 1
                p = tuple(lo[q] + (ijk + total[q] / many) * h for q, ijk in enumerate((i, j, k)))
                e = h * 0.5
                g = unit(tuple(far(tuple(p[r] + (e if r == q else 0) for r in range(3))) - far(tuple(p[r] - (e if r == q else 0) for r in range(3))) for q in range(3)))
                p = sub(p, mul(g, far(p)))
                of[i, j, k] = m.point(p, g, (0, 0))
    for (i, j, k) in list(of):
        for e in range(3):
            u, v = [(1, 2), (2, 0), (0, 1)][e]
            here = (i, j, k)
            if here[u] == 0 or here[v] == 0: continue
            there = tuple(here[q] + (1 if q == e else 0) for q in range(3))
            if (f[here[0]][here[1]][here[2]] > 0) == (f[there[0]][there[1]][there[2]] > 0): continue
            step = lambda du, dv: tuple(here[q] - (du if q == u else 0) - (dv if q == v else 0) for q in range(3))
            ring = [of.get(step(*x)) for x in ((0, 0), (1, 0), (1, 1), (0, 1))]
            if None not in ring: m.quad(*ring)
    return m


def both(shapes):
    """Those beside the middle a second time on the other side."""
    out = []
    for a, b, ra, rb in shapes:
        out.append((a, b, ra, rb))
        if a[0] or b[0]: out.append(((-a[0], a[1], a[2]), (-b[0], b[1], b[2]), ra, rb))
    return out


def ball(p, r, squash=1.0):
    m = lathe([(r * math.sin(t), -r * math.cos(t)) for t in (math.pi * i / 10 for i in range(11))], 14, 180)
    m.p = [(p[0] + q[0] * squash, p[1] + q[1], p[2] + q[2]) for q in m.p]
    return m


def mix(a, b, t):
    t = min(max(t, 0.0), 1.0); t = t * t * (3 - 2 * t)
    return tuple(x + (y - x) * t for x, y in zip(a, b))


SIZE = 2.0  # metres that a fur picture is wide and high, seen from the side, with z = -1 and y = 0 in its corner


def fur(color, seed, w=512):
    """A coat, painted from the side. `color(y, z)` in metres."""
    fine, wide, dice = Noise(170, 60, seed), Noise(17, 13, seed + 1), random.Random(seed)
    def f(u, v):
        z, y = u * SIZE - 1.0, (1 - v) * SIZE
        k = 0.80 + 0.30 * fine.at(u, v) + 0.16 * (wide.at(u, v) - 0.5) + 0.05 * dice.random()
        return tuple(c * k for c in color(y, z))
    return paint(w, w, f)


def coat(m, lift=0.0):
    """Looks up the picture from the side, a little along the way round, so that back and belly do not smear."""
    m.uv = [((p[2] + 1.0 + 0.35 * p[0] * n[1]), -(p[1] + lift) + 0.35 * abs(p[0]) * n[1]) for p, n in zip(m.p, m.n)]
    return m


def animal(folder, name, body, legs, hips, color, eye=(0.02, '#070605', None), eyes=(), antlers=(), nose=None, soft=0.05, seed=1):
    f = File(name)
    f.material('fur', rough=0.95, picture=fur(color, seed), size=SIZE)
    f.put('fur', coat(skin(both(body), 0.022, soft)))
    f.material('eye', eye[1], rough=0.12, glow=eye[2], strength=1.6 if eye[2] else 1)
    for x, y, z in eyes: f.put('eye', ball((x, y, z), eye[0]), ball((-x, y, z), eye[0]))
    if nose: f.material('nose', '#0c0a09', rough=0.35); f.put('nose', ball(nose[:3], nose[3], 1.2))
    if antlers:
        f.material('horn', '#8a7455', rough=0.7)
        for path, r in antlers:
            for s in (1, -1): f.put('horn', tube([(s * x, y, z) for x, y, z in path], lambda t, r=r: r * (1 - 0.72 * t), 8))
    f.write('%s/%s.glb' % (folder, name), stand=False)
    for part, shapes in legs.items():
        g = File('%s-%s' % (name, part))
        g.material('fur', rough=0.95, picture=fur(color, seed, 256), size=SIZE)
        m = skin(shapes, 0.013, 0.03)
        coat(m, hips)
        g.put('fur', m)
        g.write('%s/%s-%s.glb' % (folder, name, part), stand=False)


def deer_color(y, z):
    back, side, pale, dark = (74, 51, 34), (104, 75, 50), (152, 136, 114), (42, 32, 25)
    c = mix(side, back, (y - 0.88) / 0.16)
    if -0.75 < z < 0.5: c = mix(pale, c, (y - 0.64) / 0.12)
    if z > 0.40: c = mix(c, (190, 180, 164), (z - 0.50) / 0.05) if y > 0.66 else c
    if z < -0.55: c = mix((92, 67, 46), pale, (1.2 - y) / 0.1 if z > -0.7 else 0)
    if z < -0.80: c = mix(c, dark, (-0.86 - z) / 0.05)
    return mix(dark, c, (y - 0.02) / 0.34) if y < 0.6 else c


def wolf_color(y, z):
    back, side, pale = (32, 31, 32), (74, 70, 67), (126, 118, 107)
    c = mix(side, back, (y - 0.66) / 0.12)
    c = mix(pale, c, (y - 0.44) / 0.14)
    if z < -0.45: c = mix(pale, mix(side, back, (y - 0.90) / 0.08), (y - 0.80) / 0.08)
    if z > 0.5: c = mix(c, (28, 27, 27), (0.42 - y) / 0.12)
    return mix((104, 97, 87), c, (y - 0.2) / 0.3)


def dog_color(y, z):
    back, side, pale = (86, 50, 27), (122, 76, 42), (188, 176, 158)
    c = mix(side, back, (y - 0.62) / 0.14)
    c = mix(pale, c, (y - 0.46) / 0.08)
    if z < -0.40: c = mix(c, pale, (0.80 - y) / 0.06)
    if z > 0.62: c = mix(c, pale, (z - 0.62) / 0.05)
    return mix(pale, c, (y - 0.12) / 0.06)


def person(folder, name, cloth, trousers, hat, band):
    f = File(name)
    weave, wide = Noise(150, 150, 3), Noise(11, 9, 5)
    def dyed(c): return paint(256, 256, lambda u, v: tuple(x * (0.78 + 0.3 * weave.at(u, v) + 0.22 * (wide.at(u, v) - 0.5)) for x in c))
    f.material('cloth', rough=0.95, picture=dyed(cloth), size=1.0)
    f.put('cloth', coat(skin(both([((0, 0.84, 0.01), (0, 0.98, 0), 0.172, 0.150), ((0, 0.98, 0), (0, 1.27, 0), 0.150, 0.175), ((0.12, 1.33, 0), (0.17, 1.32, 0), 0.085, 0.08),
        ((0.20, 1.31, 0), (0.27, 1.06, 0.01), 0.072, 0.058), ((0.27, 1.06, 0.01), (0.26, 0.84, -0.07), 0.056, 0.046), ((0, 1.38, 0.01), (0, 1.43, 0.0), 0.085, 0.075)]), 0.02, 0.05)))
    f.material('skin', '#c79a78', rough=0.6)
    f.put('skin', skin(both([((0, 1.545, -0.012), (0, 1.63, 0.0), 0.086, 0.098), ((0, 1.42, 0), (0, 1.52, 0), 0.05, 0.05), ((0, 1.555, -0.10), (0, 1.55, -0.108), 0.018, 0.02),
        ((0.255, 0.82, -0.08), (0.25, 0.77, -0.095), 0.038, 0.03)]), 0.014, 0.03))
    f.material('eye', '#0a0808', rough=0.15)
    for s in (1, -1): f.put('eye', ball((s * 0.036, 1.592, -0.094), 0.012))
    f.material('hat', rough=0.95, picture=dyed(hat), size=1.0)
    f.put('hat', lathe([(0.0, 1.64), (0.108, 1.632), (0.192, 1.624), (0.19, 1.632), (0.115, 1.648), (0.108, 1.655), (0.098, 1.725), (0.07, 1.755), (0.0, 1.76)], 40, 40))
    f.material('band', band, rough=0.6)
    f.put('band', lathe([(0.107, 1.652), (0.112, 1.655), (0.110, 1.685), (0.103, 1.69)], 40, 60))
    f.write('%s/%s.glb' % (folder, name), stand=False)
    g = File(name + '-leg')
    g.material('trousers', rough=0.95, picture=dyed(trousers), size=1.0)
    g.put('trousers', coat(skin([((0, 0.0, 0), (0, -0.40, -0.005), 0.094, 0.066), ((0, -0.40, -0.005), (0, -0.62, 0.01), 0.066, 0.056)], 0.016, 0.03)))
    g.material('boot', '#2a1c13', rough=0.55)
    g.put('boot', skin([((0, -0.55, 0.01), (0, -0.76, 0.01), 0.068, 0.058), ((0, -0.775, 0.02), (0, -0.78, -0.13), 0.05, 0.042)], 0.014, 0.04))
    g.write('%s/%s-leg.glb' % (folder, name), stand=False)


def main(folder):
    os.makedirs(folder, exist_ok=True)
    leg = lambda hip, knee, foot, a, b, c: [((0, 0.03, 0), (0, hip - knee[0], 0) if False else (0, knee[0] - hip, knee[1]), a, b), ((0, knee[0] - hip, knee[1]), (0, foot[0] - hip, foot[1]), b, c),
        ((0, foot[0] - hip, foot[1]), (0, 0.022 - hip, foot[1] - 0.035), c, c * 1.15)]
    deer = [((0, 0.80, -0.26), (0, 0.83, 0.02), 0.195, 0.180), ((0, 0.83, 0.02), (0, 0.87, 0.34), 0.180, 0.170), ((0, 0.88, 0.36), (0, 0.86, 0.42), 0.160, 0.140),
        ((0, 0.90, -0.36), (0, 1.10, -0.53), 0.140, 0.095), ((0, 1.10, -0.53), (0, 1.27, -0.62), 0.095, 0.070), ((0, 1.31, -0.65), (0, 1.27, -0.75), 0.074, 0.056), ((0, 1.27, -0.75), (0, 1.22, -0.89), 0.050, 0.032),
        ((0.055, 1.36, -0.62), (0.15, 1.43, -0.58), 0.026, 0.030), ((0.15, 1.43, -0.58), (0.20, 1.46, -0.56), 0.030, 0.010), ((0, 0.93, 0.50), (0, 0.80, 0.565), 0.040, 0.026),
        ((0.085, 0.80, 0.34), (0.10, 0.60, 0.33), 0.125, 0.068), ((0.085, 0.76, -0.25), (0.09, 0.60, -0.25), 0.100, 0.056)]
    legs = {'front': leg(0.62, (0.33, -0.01), (0.07, 0.0), 0.054, 0.027, 0.018), 'back': leg(0.62, (0.36, 0.075), (0.07, 0.035), 0.064, 0.027, 0.018)}
    animal(folder, 'deer', deer, legs, 0.62, deer_color, eyes=[(0.058, 1.325, -0.725)], nose=(0, 1.225, -0.918, 0.018), seed=3)
    horns = [([(0.045, 1.37, -0.62), (0.10, 1.50, -0.58), (0.21, 1.64, -0.52), (0.24, 1.80, -0.55), (0.18, 1.93, -0.62)], 0.022), ([(0.07, 1.43, -0.60), (0.09, 1.50, -0.70), (0.08, 1.58, -0.79)], 0.015),
        ([(0.18, 1.60, -0.535), (0.21, 1.68, -0.64), (0.18, 1.77, -0.72)], 0.014), ([(0.24, 1.78, -0.55), (0.32, 1.86, -0.52), (0.35, 1.95, -0.54)], 0.013)]
    animal(folder, 'stag', deer + [((0, 0.92, -0.38), (0, 1.12, -0.54), 0.165, 0.125)], legs, 0.62, deer_color, eyes=[(0.058, 1.325, -0.725)], nose=(0, 1.225, -0.918, 0.018), antlers=horns, seed=4)
    wolf = [((0, 0.60, -0.24), (0, 0.62, 0.02), 0.180, 0.155), ((0, 0.62, 0.02), (0, 0.63, 0.30), 0.150, 0.138), ((0, 0.68, -0.32), (0, 0.80, -0.48), 0.165, 0.130), ((0, 0.84, -0.55), (0, 0.85, -0.62), 0.108, 0.092),
        ((0, 0.82, -0.67), (0, 0.785, -0.83), 0.056, 0.036), ((0.062, 0.92, -0.54), (0.078, 1.03, -0.53), 0.040, 0.010), ((0, 0.64, 0.42), (0, 0.50, 0.58), 0.050, 0.068), ((0, 0.50, 0.58), (0, 0.32, 0.68), 0.068, 0.018),
        ((0.085, 0.58, 0.28), (0.095, 0.42, 0.29), 0.110, 0.062), ((0.085, 0.55, -0.23), (0.09, 0.42, -0.23), 0.090, 0.054)]
    paws = {'front': leg(0.45, (0.22, 0.0), (0.05, 0.0), 0.054, 0.034, 0.030), 'back': leg(0.45, (0.21, 0.085), (0.05, 0.045), 0.060, 0.030, 0.030)}
    animal(folder, 'wolf', wolf, paws, 0.45, wolf_color, eye=(0.013, '#d8a030', '#ffb030'), eyes=[(0.050, 0.872, -0.688)], nose=(0, 0.797, -0.862, 0.019), seed=7)
    dog = [x for x in wolf if x[0] not in ((0.062, 0.92, -0.54), (0, 0.64, 0.42), (0, 0.50, 0.58))] + [((0.075, 0.90, -0.55), (0.125, 0.80, -0.56), 0.040, 0.028), ((0, 0.70, 0.40), (0, 0.86, 0.56), 0.042, 0.052), ((0, 0.86, 0.56), (0, 1.00, 0.56), 0.052, 0.016)]
    animal(folder, 'dog', dog, paws, 0.45, dog_color, eye=(0.014, '#0a0705', None), eyes=[(0.050, 0.872, -0.688)], nose=(0, 0.797, -0.862, 0.021), seed=9)
    person(folder, 'wanderer', (62, 74, 56), (52, 45, 38), (84, 58, 34), '#7a2318')
    person(folder, 'guard', (48, 38, 42), (34, 32, 35), (38, 32, 32), '#b0873a')


if __name__ == '__main__': main(sys.argv[1])
