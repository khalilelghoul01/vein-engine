"""The falcon of samples/starlings, as a .glb file: `python3 falcon.py FOLDER`. Standard library only.

It is 1 metre from wing tip to wing tip and looks along negative z, with bent wings as in a fast turn. One picture holds both sides of its
feathers: slate grey from above on the left half, pale with dark bars from below on the right half.
"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, add, cross, paint, sub, unit


def curve(points):
    """A smooth line through points `(x, y)`."""
    def at(x):
        for (a, p), (b, q) in zip(points, points[1:]):
            if x <= b:
                t = (x - a) / (b - a)
                return p + (q - p) * t * t * (3 - 2 * t)
        return points[-1][1]
    return at


# Metres from the middle of the body outwards: the front and the hind edge of a wing, and how high it is.
FRONT = curve([(0, -.10), (.06, -.115), (.15, -.150), (.20, -.153), (.30, -.115), (.40, -.03), (.47, .055), (.5, .105)])
HIND = curve([(0, .075), (.06, .06), (.14, .045), (.20, .052), (.30, .072), (.40, .092), (.47, .108), (.5, .113)])
RISE = curve([(0, .022), (.09, .05), (.20, .075), (.34, .055), (.5, 0)])
# From the beak to the tail: how thick the body is.
THICK = curve([(-.238, .002), (-.222, .011), (-.196, .027), (-.168, .033), (-.135, .034), (-.09, .047), (-.03, .055), (.04, .047), (.10, .033), (.16, .018), (.21, .006)])


def surface(rows, above, turned):
    """Joins rows of points. `above` says of a point which side of the feathers it shows."""
    m = Mesh()
    w = len(rows[0])
    for row in rows:
        for p in row: m.point(p, (0.0, 0.0, 0.0), ((p[0] + .5) * .5 + (0 if above(p) else .5), (p[2] + .25) / .62))
    for i in range(len(rows) - 1):
        for k in range(w - 1):
            a, b, c, d = i * w + k, i * w + k + 1, (i + 1) * w + k + 1, (i + 1) * w + k
            for t in ((a, b, c), (a, c, d)): m.t.append((t[0], t[2], t[1]) if turned else t)
    for a, b, c in m.t:
        n = cross(sub(m.p[b], m.p[a]), sub(m.p[c], m.p[a]))
        for i in (a, b, c): m.n[i] = add(m.n[i], n)
    m.n = [unit(n) for n in m.n]
    return m


def wing(side, above):
    rows = []
    for i in range(33):
        x = .5 * (i / 32) ** .9
        front, wide = FRONT(x), max(HIND(x) - FRONT(x), .004)
        row = []
        for k in range(11):
            u = (k / 10) ** 1.4
            thick = 0 if k in (0, 10) else (.10 * math.sqrt(u) * (1 - u) + .006 * (1 - u)) * wide
            bent = .09 * wide * math.sin(math.pi * min(1, u * 1.15) ** .8)
            # Between the long feathers of the hand the hind edge is cut in a little.
            cut = (.010 * abs(math.sin(x * 95)) if x > .22 else .004 * abs(math.sin(x * 70))) * u ** 6
            row.append((side * x, RISE(x) + bent + (thick if above else -thick * .5), front + u * wide - cut))
        rows.append(row)
    return surface(rows, lambda p: above, (side > 0) == above)


def body():
    rows = []
    for i in range(41):
        z = -.238 + i / 40 * .448
        r, drop = max(THICK(z), .0015), -.012 * max(0, min(1, (-.19 - z) / .045))
        turn = [2 * math.pi * k / 20 for k in range(21)]
        rows.append([(r * .95 * math.cos(a), r * math.sin(a) * (1 if math.sin(a) < 0 else .9) + .012 + drop, z) for a in turn])
    return surface(rows, lambda p: p[1] > .012, False)


def tail(above):
    rows = []
    for i in range(13):
        t = i / 12
        across = [k / 6 - 1 for k in range(13)]
        rows.append([((.020 + .026 * t) * s, .010 - .018 * s * s * t + (.0025 if above else -.0025) * (1 - t), .09 + t * .245 - .012 * abs(s) ** 3 * t) for s in across])
    return surface(rows, lambda p: above, not above)


def feathers(u, v):
    def mix(a, b, t):
        t = max(0, min(1, t))
        return tuple(p + (q - p) * t for p, q in zip(a, b))
    above, z = u < .5, v * .62 - .25
    out = abs((u if above else u - .5) * 2 - .5)
    if above:
        c = mix((66, 74, 88), (38, 42, 50), (out - .2) / .22)
        if out < .25: c = mix(c, (92, 100, 112), .35 * max(0, math.sin(z * 150 + out * 20)))
        if z > .1 and out < .06: c = mix(c, (40, 44, 52), .6 * max(0, math.sin(z * 170)))
        return (34, 37, 44) if z < -.15 and out < .05 else c
    if z > .29 and out < .06: return (48, 46, 48)
    if z < -.165 and out < .05: return (40, 42, 48) if out > .012 else (206, 190, 160)
    bars = max(0, math.sin((z + out * .25) * 330)) ** 2 if z > -.1 else 0
    return mix(mix((196, 178, 146), (62, 56, 52), (.62 if out > .05 else .45) * bars), (58, 54, 54), (out - .40) / .08)


def main(folder):
    f = File('Falcon')
    f.material('Feathers', rough=.72, picture=paint(1024, 1024, feathers), two_sided=True)
    f.put('Feathers', *[wing(side, above) for side in (1, -1) for above in (True, False)], body(), tail(True), tail(False))
    f.write(os.path.join(folder, 'falcon.glb'), stand=False)


if __name__ == '__main__': main(sys.argv[1] if len(sys.argv) > 1 else '.')
