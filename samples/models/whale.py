"""The humpback whale of samples/reef, as a .glb file: `python3 whale.py FOLDER`. Standard library only.

It is 14 metres long and looks along negative z. Its skin is one picture: along the body from left to right, from the back at the top to the belly at
the bottom, the same for both sides. The flippers and the fluke have another one. It lies straight, for `shaders/swim.shader` with `up`: a whale beats
its tail up and down.
"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, Noise, add, lathe, mul, paint, unit
from shark import fin, finished, smooth

LONG = 14.0
MID = .42
# From the snout to the root of the fluke, as parts of the whole length: half as wide, up from the middle, down from the middle.
WIDE = smooth([(0, .004), (.012, .026), (.04, .046), (.09, .064), (.15, .080), (.22, .094), (.30, .102), (.40, .098), (.50, .082), (.60, .061), (.70, .042), (.80, .027), (.88, .017), (.95, .012)])
UP = smooth([(0, .004), (.012, .012), (.04, .020), (.09, .029), (.15, .043), (.18, .050), (.22, .056), (.30, .068), (.40, .072), (.50, .066), (.60, .056), (.70, .043), (.80, .031), (.88, .022), (.95, .010)])
DOWN = smooth([(0, .006), (.012, .030), (.04, .056), (.09, .082), (.15, .101), (.22, .110), (.30, .106), (.40, .092), (.50, .074), (.60, .056), (.70, .042), (.80, .031), (.88, .022), (.95, .010)])
LIFT = smooth([(0, .006), (.10, .004), (.30, 0), (.60, .004), (.80, .012), (.95, .018)])
LIP = lambda s: .30 + .20 * min(1, s / .17) ** 1.6                    # how far down its side the mouth lies, from 0 at the back to 1 at the belly


def body():
    m, around, along = Mesh(), 72, 150
    for i in range(along + 1):
        s = .95 * (i / along) ** 1.12
        for k in range(around + 1):
            a = 2 * math.pi * k / around
            c, d = math.cos(a), math.sin(a)
            v = 1 - abs(k / around * 2 - 1)
            x = math.copysign(abs(d) ** .90, d) * WIDE(s)
            y = LIFT(s) + (c ** .92 * UP(s) if c > 0 else -abs(c) ** .90 * DOWN(s))
            if s < .20:                                    # the lower jaw is wider than the upper one, which lies in it like a lid
                k_ = min(1, (.20 - s) / .05)
                x *= 1 - .16 * k_ * max(0, 1 - abs(v - LIP(s) + .10) / .10) if v < LIP(s) else 1 + .03 * k_
            if s < .52 and v > .58:                        # folds of the throat
                deep = min(1, (v - .58) / .08) * min(1, (.52 - s) / .1)
                f = 1 - .012 * deep * (.5 - .5 * math.cos(v * 2 * math.pi * 26))
                x, y = x * f, LIFT(s) + (y - LIFT(s)) * f
            m.point((x * LONG, y * LONG, (s - MID) * LONG), (0, 0, 0), (s / .95, v))
    w = around + 1
    for i in range(along):
        for k in range(around):
            a, b, c, d = i * w + k, i * w + k + 1, (i + 1) * w + k + 1, (i + 1) * w + k
            m.t += [(a, c, b), (a, d, c)]
    return finished(m)


def limbs():
    s, out = math.sin, []
    top = lambda z: LIFT(z) + UP(z) * .95
    out += fin(lambda t: .600 + .040 * t ** 1.1, lambda t: .668 - .002 * t - .012 * s(math.pi * t ** .7), lambda z, t: ((0, top(.63) - .004 + .022 * t, z - MID), (1, 0, 0)), .010, 8, 7, long=LONG)
    for side in (1, -1):
        def flipper(z, t, side=side):
            down = .95 - .55 * t
            return ((side * (WIDE(.27) * .80 + .30 * t * math.cos(.62)), LIFT(.27) - DOWN(.27) * .42 - .30 * t * s(down) * .72, z - MID), unit((side * s(down) * .8, math.cos(down), 0)))
        knob = lambda t: .006 * abs(s(t * 26)) * (1 - t * .5)
        out += fin(lambda t: .222 + .150 * t ** 1.25 - knob(t), lambda t: .312 + .085 * t - .010 * s(math.pi * t) + .004 * abs(s(t * 17)) - .024 * t ** 9, flipper, .0085, 44, 10, True, LONG)
        def fluke(z, t, side=side): return ((side * (.004 + .165 * t), .020 + .016 * t * t, z - MID), (0, 1, 0))
        out += fin(lambda t: .905 + .072 * t ** 1.35, lambda t: .982 + .020 * t - .030 * s(math.pi * min(1, t * 1.02)) ** .8 * .55 - .020 * max(0, 1 - t / .10) - .023 * t ** 8, fluke, .0060, 30, 10, True, LONG)
    return out


def ball(place, r, flat=1.0):
    m = lathe([(.0001, -1), (.71, -.71), (1, 0), (.71, .71), (.0001, 1)], 10, 90)
    m.p = [tuple(place[k] + p[k] * r * (flat if k == 1 else 1) for k in range(3)) for p in m.p]
    m.uv = [(.05, .1)] * len(m.p)
    return m


def knobs():
    """The bumps on its head, in rows along the jaws."""
    out = []
    for side in (1, -1):
        for row, (v, n) in enumerate(((.12, 7), (.24, 9), (.50, 11))):
            for i in range(n):
                s = .016 + .125 * i / n + .004 * math.sin(i * 5 + row)
                a = v * math.pi
                c, d = math.cos(a), math.sin(a)
                y = LIFT(s) + (c ** .92 * UP(s) if c > 0 else -abs(c) ** .9 * DOWN(s))
                out.append(ball((side * d ** .9 * WIDE(s) * LONG * .99, y * LONG, (s - MID) * LONG), .06 + .025 * math.sin(i * 3 + row), .8))
    return out


def skin():
    fine, wide, spots = Noise(340, 200, 3), Noise(18, 9, 8), Noise(90, 50, 5)
    def at(u, v):
        s = u * .95
        n, w, q = fine.at(u, v) - .5, wide.at(u, v) - .5, spots.at(u, v)
        c = [44 + 16 * n + 16 * w, 50 + 16 * n + 16 * w, 56 + 16 * n + 16 * w]
        belly = min(max((v - .70 + w * .30 + (s - .3) * .35) / .10, 0), 1) * min(1, max(0, (.80 - s) / .2))
        c = [a + (b - a) * belly * .75 for a, b in zip(c, (150, 154, 150))]
        if q > .86: c = [a + (120 - a) * min(1, (q - .86) / .05) * .5 for a in c]        # barnacles and old scratches
        dark = 0
        if s < .52 and v > .58:
            dark = .55 * min(1, (v - .58) / .05) * min(1, (.52 - s) / .08) * (.5 + .5 * math.cos(v * 2 * math.pi * 26)) ** 3
        if s < .20: dark = max(dark, .8 * max(0, 1 - abs(v - LIP(s)) / .012) * min(1, (.20 - s) / .02))
        eye = math.hypot((s - .172) / .006, (v - .525) / .018)
        if eye < 1: dark = max(dark, .9)
        elif eye < 2: c = [a * 1.25 for a in c]
        return [a * (1 - dark) for a in c]
    return paint(1536, 768, at)


def limb_skin():
    fine, wide = Noise(70, 70, 4), Noise(9, 9, 6)
    def at(u, v):
        n, w = fine.at(u, v) - .5, wide.at(u, v) - .5
        k = min(max((.34 + w * .5 if u > .5 else -.2 + w) * 3, 0), 1)
        return [a + (b - a) * k + 16 * n for a, b in zip((46, 52, 58), (150, 154, 152))]
    return paint(384, 384, at)


def main(folder):
    f = File('Whale')
    f.material('Skin', rough=.5, picture=skin()); f.material('Limbs', rough=.5, picture=limb_skin(), two_sided=True)
    f.put('Skin', body(), *knobs()); f.put('Limbs', *limbs())
    f.write(os.path.join(folder, 'whale.glb'), stand=False)


if __name__ == '__main__': main(sys.argv[1])
