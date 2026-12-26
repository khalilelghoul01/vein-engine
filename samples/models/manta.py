"""The manta ray of samples/reef, as a .glb file: `python3 manta.py FOLDER`. Standard library only.

It is 4 metres from wing tip to wing tip and looks along negative z. One picture holds both sides of its skin: black with pale shoulders from above on
the left half, white with spots from below on the right half. Its wings lie flat, with corners enough for `shaders/glide.shader`, which beats them.
"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, Noise, add, cross, lathe, mul, paint, sub, tube, unit
from shark import smooth

HALF = 2.0
# Parts of half its width, from the middle outwards: the front and the hind edge, and how thick it is.
FRONT = smooth([(0, -.425), (.07, -.43), (.14, -.44), (.20, -.41), (.30, -.325), (.45, -.205), (.62, -.075), (.78, .07), (.90, .21), (.97, .325), (1, .40)])
HIND = smooth([(0, .40), (.06, .405), (.13, .385), (.24, .315), (.38, .255), (.55, .235), (.72, .265), (.86, .33), (.95, .39), (1, .41)])
THICK = smooth([(0, .120), (.10, .112), (.20, .085), (.32, .054), (.5, .030), (.75, .014), (1, .002)])


def half_sheet(above):
    m, across, along = Mesh(), 96, 34
    for i in range(across + 1):
        x = i / across * 2 - 1
        x = math.copysign(abs(x) ** .92, x)
        a, b = FRONT(abs(x)), max(HIND(abs(x)), FRONT(abs(x)) + .004)
        for k in range(along + 1):
            u = (k / along) ** 1.35
            fat = 0 if k in (0, along) else THICK(abs(x)) * (2.05 * math.sqrt(u) * (1 - u) ** .95 + .10 * (1 - u))
            z = a + (b - a) * u
            # The mouth is wide, right at the front, and the belly is flatter than the back.
            y = fat * (.92 if above else -.62)
            m.point((x * HALF, y * HALF, z * HALF), (0, 0, 0), ((x * .5 + .5) * .48 + .01 + (0 if above else .5), (z + .72) / 1.2))
    w = along + 1
    for i in range(across):
        for k in range(along):
            a, b, c, d = i * w + k, i * w + k + 1, (i + 1) * w + k + 1, (i + 1) * w + k
            for t in ((a, b, c), (a, c, d)): m.t.append(t if above else (t[0], t[2], t[1]))
    return m


def soft(m):
    at = {}
    for a, b, c in m.t:
        n = cross(sub(m.p[b], m.p[a]), sub(m.p[c], m.p[a]))
        for i in (a, b, c):
            k = tuple(round(x, 4) for x in m.p[i]); at[k] = add(at.get(k, (0, 0, 0)), n)
    m.n = [unit(at.get(tuple(round(x, 4) for x in p), (0, 1, 0))) for p in m.p]
    return m


def horns():
    """The two paddles beside its mouth, that lead the water in."""
    out = []
    for side in (1, -1):
        for face in (1, -1):
            m = Mesh()
            for i in range(17):
                t = i / 16
                mid = (side * (.165 + .015 * math.sin(t * 3)), .012 - .085 * t ** 1.5, -.40 - .25 * t + .02 * t * t)
                wide = .056 * (1 - .25 * t) * math.sqrt(max(0, 1 - (max(0, t - .72) / .28) ** 2)) + .002
                for k in range(9):
                    s = k / 4 - 1
                    fat = face * .013 * math.sqrt(max(0, 1 - s * s)) * (1 - .6 * t)
                    p = (mid[0] + fat + side * .012 * s, mid[1] + s * wide, mid[2] + .02 * s)
                    m.point(mul(p, HALF), (0, 0, 0), (.25 if face * side > 0 else .27, .52 + .03 * s))
            for i in range(16):
                for k in range(8):
                    a, b, c, d = i * 9 + k, i * 9 + k + 1, (i + 1) * 9 + k + 1, (i + 1) * 9 + k
                    for t in ((a, b, c), (a, c, d)):
                        f = cross(sub(m.p[t[1]], m.p[t[0]]), sub(m.p[t[2]], m.p[t[0]]))
                        m.t.append(t if f[0] * face >= 0 else (t[0], t[2], t[1]))
            out.append(soft(m))
    return out


def rest():
    tail = tube([(0, .03 * (1 - i / 14), (.36 + .82 * i / 14) * HALF) for i in range(15)], lambda t: .030 * (1 - t) ** .7 + .004, 10)
    tail.uv = [(.25, .52)] * len(tail.p)
    fin = Mesh()
    rows = [[fin.point((.004 * s, (.02 + .06 * t) * HALF, (.33 + .05 * t + .055 * u * (1 - .6 * t)) * HALF), (s, 0, 0), (.25, .52)) for u in (0, .5, 1)] for s in (1, -1) for t in (0, .5, 1)]
    fin.grid(rows[:3]); fin.grid(rows[3:])
    return [tail, fin]


def eyes():
    out = []
    for side in (1, -1):
        m = lathe([(.0001, -1), (.71, -.71), (1, 0), (.71, .71), (.0001, 1)], 14, 90)
        m.p = [(side * .197 * HALF + p[0] * .035, .002 * HALF + p[1] * .032, -.375 * HALF + p[2] * .036) for p in m.p]
        out.append(m)
    return out


def skin():
    fine, wide, blot = Noise(260, 260, 3), Noise(12, 12, 8), Noise(34, 34, 5)
    spots = [(.05, .10, .020), (-.07, .13, .016), (.02, .19, .026), (-.03, .06, .012), (.11, .17, .014), (-.12, .20, .018), (.07, .25, .013), (-.09, .27, .012), (.0, .29, .017), (.15, .09, .010), (-.16, .11, .012), (.30, .14, .012), (-.34, .16, .014)]
    def at(u, v):
        below = u > .5
        x = ((u - (.51 if below else .01)) / .48) * 2 - 1
        z = v * 1.2 - .72
        n, w, b = fine.at(u, v) - .5, wide.at(u * 2, v) - .5, blot.at(u, v) - .5
        a = abs(x)
        if not below:
            c = [30 + 14 * n + 10 * w, 35 + 14 * n + 10 * w, 42 + 14 * n + 10 * w]
            # A pale hook on each shoulder, and pale wing tips.
            d = abs(z - (-.255 + .55 * (a - .12) + 1.1 * max(0, a - .33) ** 1.5 * 0)) - .050 * (1 - ((a - .27) / .20) ** 2 if abs(a - .27) < .20 else -9)
            pale = min(max(-d / .022 + .5 + b * 1.2, 0), 1) if .07 < a < .47 else 0
            pale = max(pale, min(max((a - .955 + b * .03) / .02, 0), 1) * .7)
            pale = max(pale, .8 * min(max((-.385 - z + b * .02) / .02, 0), 1) * (a < .15))
            return [x_ + (y_ - x_) * pale for x_, y_ in zip(c, (196, 200, 200))]
        c = [226 + 12 * n + 14 * w, 228 + 12 * n + 14 * w, 224 + 12 * n + 14 * w]
        rim = HIND(min(a, 1)) - z
        dark = min(max((.075 - rim + b * .06) / .05, 0), 1) * .75 * min(1, a / .2)
        dark = max(dark, min(max((a - .80 + b * .2) / .12, 0), 1) * .7)
        for sx, sz, r in spots:
            dark = max(dark, min(max((r - math.hypot(x - sx, z - sz) + b * .010) / .004, 0), 1) * .92)
        for i in range(5):                                                   # its gills
            gz = -.215 + i * .058
            bow = gz + .10 * (a - .115) ** 2 / .01 * .06
            if abs(a - (.120 - i * .008)) < .052 - i * .004: dark = max(dark, min(max((.0065 - abs(z - bow)) / .003, 0), 1) * .88)
        if z < -.395 and a < .135: dark = max(dark, min(max((-.395 - z) / .008, 0), 1) * .93)
        return [x_ * (1 - dark) + 26 * dark for x_ in c]
    return paint(1536, 768, at)


def main(folder):
    f = File('Manta')
    f.material('Skin', rough=.42, picture=skin(), two_sided=True); f.material('Eyes', '#08080a', .08)
    top, low = half_sheet(True), half_sheet(False)
    f.put('Skin', soft(top.join(low)), *horns(), *rest()); f.put('Eyes', *eyes())
    f.write(os.path.join(folder, 'manta.glb'), stand=False)


if __name__ == '__main__': main(sys.argv[1])
