"""The shark of samples/reef, as a .glb file: `python3 shark.py FOLDER`. Standard library only.

It is 2.6 metres long and looks along negative z. Its skin is one picture: along the body from left to right, from the back at the top to the belly
at the bottom, the same for both sides. The fins have a picture of their own: grey on the left half, pale from below on the right half. It lies
straight, with corners enough along its body for `shaders/swim.shader`, which bends it.
"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, Noise, add, cross, lathe, mul, paint, sub, unit

LONG = 2.6


def smooth(points):
    """A smooth line through points `(x, y)`, without a stop at each of them."""
    def at(x):
        if x <= points[0][0]: return points[0][1]
        for i, ((a, p), (b, q)) in enumerate(zip(points, points[1:])):
            if x > b: continue
            before, after = points[max(i - 1, 0)], points[min(i + 2, len(points) - 1)]
            t, k = (x - a) / (b - a), b - a
            m = (q - before[1]) / (b - before[0]) * k
            n = (after[1] - p) / (after[0] - a) * k
            return (2 * t ** 3 - 3 * t * t + 1) * p + (t ** 3 - 2 * t * t + t) * m + (3 * t * t - 2 * t ** 3) * q + (t ** 3 - t * t) * n
        return points[-1][1]
    return at


# From the snout to the root of the tail, as parts of the whole length: half as wide, up from the middle, down from the middle.
WIDE = smooth([(0, .002), (.008, .016), (.03, .031), (.07, .046), (.12, .057), (.2, .068), (.3, .073), (.38, .071), (.48, .059), (.6, .037), (.7, .019), (.765, .0115), (.80, .006)])
UP = smooth([(0, .002), (.008, .008), (.03, .017), (.07, .031), (.12, .044), (.2, .060), (.3, .072), (.38, .071), (.48, .058), (.6, .038), (.7, .023), (.765, .018), (.80, .012)])
DOWN = smooth([(0, .002), (.008, .007), (.03, .013), (.07, .025), (.12, .040), (.2, .055), (.3, .064), (.38, .064), (.48, .054), (.6, .036), (.7, .021), (.765, .016), (.80, .010)])
LIFT = smooth([(0, -.004), (.05, -.002), (.12, 0), (.8, .002)])


def finished(m):
    """Normals from the triangles, over the seam too."""
    at = {}
    for a, b, c in m.t:
        n = cross(sub(m.p[b], m.p[a]), sub(m.p[c], m.p[a]))
        for i in (a, b, c):
            k = tuple(round(x, 5) for x in m.p[i]); at[k] = add(at.get(k, (0, 0, 0)), n)
    m.n = [unit(at[k]) if any(at.get(k, (0, 0, 0))) else (0, 1, 0) for k in (tuple(round(x, 5) for x in p) for p in m.p)]
    return m


def body():
    m, around, along = Mesh(), 44, 110
    for i in range(along + 1):
        t = i / along
        s = .80 * (t ** 1.35 * .45 + t * .55)
        for k in range(around + 1):
            a = 2 * math.pi * k / around                 # 0 is the back
            c, d = math.cos(a), math.sin(a)
            # A little fuller than an ellipse, and flat below.
            x = math.copysign(abs(d) ** .92, d) * WIDE(s)
            y = LIFT(s) + (c ** .95 * UP(s) if c > 0 else -abs(c) ** .82 * DOWN(s))
            m.point((x * LONG, y * LONG, (s - .45) * LONG), (0, 0, 0), (s / .80, abs(k / around * 2 - 1) * -1 + 1))
    w = around + 1
    for i in range(along):
        for k in range(around):
            a, b, c, d = i * w + k, i * w + k + 1, (i + 1) * w + k + 1, (i + 1) * w + k
            m.t += [(a, c, b), (a, d, c)]
    return finished(m)


def fin(lead, trail, place, thick, rows=16, across=9, pale=False, long=LONG):
    """A fin between its front and its hind edge. `place(z, t)` says where the point lies that is `t` of the way out."""
    out = []
    for side in (1, -1):
        m = Mesh()
        for i in range(rows + 1):
            t = i / rows
            a, b = lead(t), max(trail(t), lead(t) + .0015)
            for k in range(across + 1):
                u = (k / across) ** 1.3
                fat = side * thick * (1 - t) ** .7 * 2.2 * math.sqrt(u) * (1 - u) if 0 < k < across else 0
                p, n = place(a + (b - a) * u, t)
                m.point(mul(add(p, mul(n, fat)), long), (0, 0, 0), ((u * .47 + .015) + (.5 if pale and side < 0 else 0), .02 + .96 * t))
        w = across + 1
        for i in range(rows):
            for k in range(across):
                a, b, c, d = i * w + k, i * w + k + 1, (i + 1) * w + k + 1, (i + 1) * w + k
                for tri in ((a, b, c), (a, c, d)):
                    f = cross(sub(m.p[tri[1]], m.p[tri[0]]), sub(m.p[tri[2]], m.p[tri[0]]))
                    n = place((lead(.4) + trail(.4)) / 2, .4)[1]
                    m.t.append(tri if (f[0] * n[0] + f[1] * n[1] + f[2] * n[2]) * side >= 0 else (tri[0], tri[2], tri[1]))
        out.append(finished(m))
    return out



def fins():
    s = math.sin
    out = []
    back = lambda z: LIFT(z) + UP(z) * .93
    belly = lambda z: LIFT(z) - DOWN(z) * .93
    out += fin(lambda t: .292 + .122 * t ** 1.45, lambda t: .418 + .012 * t - .036 * s(math.pi * t ** .62), lambda z, t: ((0, back(.35) - .006 + .108 * t, z - .45), (1, 0, 0)), .0075)
    out += fin(lambda t: .622 + .030 * t ** 1.2, lambda t: .664 - .010 * t - .012 * s(math.pi * t ** .6), lambda z, t: ((0, back(.64) - .003 + .030 * t, z - .45), (1, 0, 0)), .003, 8, 6)
    out += fin(lambda t: .628 + .036 * t ** 1.2, lambda t: .668 - .002 * t - .012 * s(math.pi * t ** .6), lambda z, t: ((0, belly(.645) + .003 - .036 * t, z - .45), (1, 0, 0)), .003, 8, 6)
    # The tail: a long upper lobe and a short lower one.
    out += fin(lambda t: .757 + .205 * t ** 1.10, lambda t: .846 + .122 * t ** .96 + .004 * s(math.pi * t) - (.010 * max(0, 1 - abs(t - .84) / .05)), lambda z, t: ((0, .002 + .170 * t ** .94, z - .45), (1, 0, 0)), .0048, 22, 8)
    out += fin(lambda t: .757 + .082 * t ** 1.15, lambda t: .846 + .012 * t + .006 * s(math.pi * t), lambda z, t: ((0, .002 - .098 * t, z - .45), (1, 0, 0)), .0048, 12, 8)
    for side in (1, -1):
        # The breast fins hang down a little and bend up at their ends.
        def breast(z, t, side=side):
            down = .46 - .30 * t
            return ((side * (WIDE(.26) * .80 + .182 * t * math.cos(.35)), LIFT(.26) - DOWN(.26) * .55 - .182 * t * s(down) + .10 * (z - .27), z - .45), unit((side * s(down) * .8, math.cos(down), 0)))
        out += fin(lambda t: .228 + .130 * t ** 1.55, lambda t: .322 + .046 * t - .026 * s(math.pi * t ** .75), breast, .0062, 20, 9, True)
        def hip(z, t, side=side): return ((side * (WIDE(.5) * .45 + .050 * t), LIFT(.5) - DOWN(.5) * .80 - .026 * t, z - .45), unit((side * .5, .87, 0)))
        out += fin(lambda t: .490 + .040 * t ** 1.2, lambda t: .540 + .004 * t - .010 * s(math.pi * t), hip, .003, 8, 6, True)
    return out


def eyes():
    out = []
    for side in (1, -1):
        m = lathe([(.0001, -1), (.38, -.92), (.71, -.71), (.92, -.38), (1, 0), (.92, .38), (.71, .71), (.38, .92), (.0001, 1)], 16, 90)
        r = .0085 * LONG
        c = (side * WIDE(.068) * .93 * LONG, (LIFT(.068) + UP(.068) * .22) * LONG, (.068 - .45) * LONG)
        m.p = [add(c, (p[0] * r * .75, p[1] * r, p[2] * r)) for p in m.p]
        out.append(m)
    return out


def skin():
    fine, wide, edge = Noise(320, 200, 3), Noise(14, 7, 8), Noise(40, 1, 5)
    def at(u, v):
        s = u * .80
        n, w = fine.at(u, v) - .5, wide.at(u, v) - .5
        # Dark above, pale below, and the border is quick and a little ragged.
        line = .545 + .05 * math.sin(s * 9 + 1) + .035 * (edge.at(u, .5) - .5) - (.10 * max(0, 1 - s / .10))
        pale = min(max((v - line) / .055 + .5 + n * .5, 0), 1)
        pale = pale * pale * (3 - 2 * pale)
        top = [84 + 26 * v + 16 * w + 14 * n, 96 + 28 * v + 16 * w + 14 * n, 102 + 28 * v + 15 * w + 14 * n]
        low = [226 + 14 * n + 10 * w, 226 + 14 * n + 10 * w, 216 + 14 * n + 8 * w]
        c = [a + (b - a) * pale for a, b in zip(top, low)]
        dark = 0
        # Five slits behind the head, longer in front.
        for i in range(5):
            x = .168 + i * .0135
            tall = .115 - i * .010
            mid = .50 + i * .004
            bow = x + .010 * ((v - mid) / .12) ** 2
            if abs(v - mid) < tall: dark = max(dark, max(0, 1 - abs(s - bow) / .0022) * min(1, (tall - abs(v - mid)) / .02))
        # The mouth below, open a hand wide and turned down at its corners.
        if .045 < s < .105 and v > .60:
            lip = .052 + .046 * (1 - min(1, (v - .60) / .40)) ** .8 * 1.0
            dark = max(dark, max(0, 1 - abs(s - lip) / .0035) * min(1, (v - .60) / .03))
        nose = math.hypot((s - .030) / .0035, (v - .66) / .035)
        if nose < 1: dark = max(dark, 1 - nose ** 3)
        ring = math.hypot((s - .068) / .013, (v - .435) / .10)
        if ring < 1: c = [x * (.72 + .28 * ring) for x in c]
        return [x * (1 - .86 * dark) for x in c]
    return paint(2048, 768, at)


def fin_skin():
    fine = Noise(90, 90, 4)
    def at(u, v):
        n = fine.at(u, v) - .5
        below = u > .5
        k = u * 2 - 1 if below else u * 2
        tip = min(max((v - .80 + n * .05) / .10, 0), 1)
        hind = min(max((k - .90) / .07, 0), 1) * .55
        c = [222, 222, 212] if below else [98, 110, 116]
        c = [x + 12 * n for x in c]
        d = max(tip * .82, hind)
        return [x * (1 - d) + 26 * d for x in c]
    return paint(768, 512, at)


def main(folder):
    f = File('Shark')
    f.material('Skin', rough=.42, picture=skin())
    f.material('Fins', rough=.45, picture=fin_skin(), two_sided=True)
    f.material('Eyes', '#0a0a0c', .08)
    f.put('Skin', body()); f.put('Fins', *fins()); f.put('Eyes', *eyes())
    f.write(os.path.join(folder, 'shark.glb'), stand=False)


if __name__ == '__main__': main(sys.argv[1])
