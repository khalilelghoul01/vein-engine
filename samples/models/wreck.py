"""The sunken ship of samples/reef and what lies around it, as .glb files: `python3 wreck.py FOLDER [NAME ...]`. Standard library only.

`hull`: the front half of a wooden ship, 17 metres long, with planks missing and its ribs showing. `mast`: a broken mast with yards, ropes and rope
ladders. `ribs`, `timber`, `anchor`, `chain`, `barrel`: pieces to lay around it. `kelp`: a plant as high as a house. Wood and iron have no pictures: their
surface comes from `shaders/overgrown.shader`. Weed hangs from everything.
"""
import math, os, random, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, Noise, add, box, cross, lathe, mul, paint, sheet, sub, unit
from corals import bar, dice, noise, worn

LONG, HIGH, HALF = 17.0, 7.4, 4.1


def shell(s, h, out=0.0):
    """A point of the hull: `s` from the bow to the break, `h` from the keel to the rail."""
    h = max(h, 0)
    full = 1.25 + 2.3 * h ** 1.3
    wide = HALF * (1 - (1 - s) ** full) ** .92 * min(1, (h * 1.45 + .02) ** .62) * (1 - .10 * max(0, h - .7) / .3 * s)
    stem = 3.4 * (1 - h) ** 2.0
    y = h * (HIGH + 1.5 * (1 - s) ** 2)
    return (wide + out, y, stem + s * (LONG - stem))


def beam(way, wide, thick, sides):
    """A timber with four edges along a path. `sides(i)` is the direction of its width."""
    m, rings, long = Mesh(), [], [0.0]
    for a, b in zip(way, way[1:]): long.append(long[-1] + math.dist(a, b))
    for i, p in enumerate(way):
        d = unit(sub(way[min(i + 1, len(way) - 1)], way[max(i - 1, 0)]))
        a = sides(i); a = unit(sub(a, mul(d, a[0] * d[0] + a[1] * d[1] + a[2] * d[2]))); b = cross(d, a)
        w, t = (wide(i) if callable(wide) else wide) / 2, (thick(i) if callable(thick) else thick) / 2
        rings.append([add(p, add(mul(a, x * w), mul(b, y * t))) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
    for k in range(4):
        n_ = [unit(add(sub(r[k], p), sub(r[(k + 1) % 4], p))) for r, p in zip(rings, way)]
        m.grid([[m.point(r[k], n, (k * .31, l)), m.point(r[(k + 1) % 4], n, (k * .31 + math.dist(r[k], r[(k + 1) % 4]), l))] for r, n, l in zip(rings, n_, long)])
    for r, p, q in ((rings[0], way[0], way[1]), (rings[-1], way[-1], way[-2])):
        n = unit(sub(p, q)); i = [m.point(x, n, (0, 0)) for x in r]
        m.quad(*i)
    return m


def slim(t): return .12 + .95 * math.sin(math.pi * min(1, .06 + t * .94)) ** .6


def weed(m, p, long, r, many=5):
    """Strands that hang down from a place."""
    r, given = random.Random(r.random()), [r.random() for _ in range(7 * many - 1)]        # so that more or less weed moves nothing else
    for _ in range(many * 2):
        l, a = long * r.uniform(.25, 1.2), r.uniform(0, math.tau)
        w, q = r.uniform(.005, .016), add(p, (r.uniform(-.15, .15), 0, r.uniform(-.15, .15)))
        drift = (r.uniform(-.10, .22), r.uniform(-.12, .12))
        rows = []
        for k in range(11):
            t = k / 10
            c = (q[0] + drift[0] * l * t + .05 * t * math.sin(t * 6 + a), q[1] - l * t, q[2] + drift[1] * l * t + .05 * t * math.cos(t * 5 + a))
            rows.append([add(c, (math.cos(a) * w * slim(t) * s, 0, math.sin(a) * w * slim(t) * s)) for s in (-1, 1)])
        m.join(sheet(rows))


def hull():
    r = random.Random(6)
    wood, green = Mesh(), Mesh()
    strakes = 24
    # Where planks are gone: one great hole low at the bow, and more and more towards the break.
    def gone(s, h, side):
        x, y, z = shell(s, h)
        hole = math.hypot((s - .42) / .17, (h - .42) / .17) if side > 0 else math.hypot((s - .62) / .14, (h - .50) / .2)
        return hole + .55 * noise(z * .9 + side * 9, y * 1.1, 3) < 1 or noise(z * .55 + 40 * side, y * .8, 7) + .9 * max(0, s - .62) / .38 > .55
    for side in (1, -1):
        for i in range(strakes):
            h0, h1 = i / strakes, (i + 1) / strakes
            s = 0.0
            while s < 1:
                e = min(1, s + r.uniform(.16, .30))
                a, b, runs, run = s, e, [], []
                for k in range(13):
                    t = a + (b - a) * k / 12
                    if gone(t, (h0 + h1) / 2, side) and i < strakes - 1: runs.append(run); run = []
                    else: run.append(t)
                runs.append(run)
                for run in runs:
                    if len(run) < 2 or r.random() < .045: continue
                    slip = r.uniform(0, .035)                # no two lie quite alike
                    out, inn = Mesh(), .11
                    rows = [[], [], [], []]
                    for t in run:
                        p, q = shell(t, h0 - .004, slip + .05), shell(t, h1 + .001, slip)
                        for row, (c, d) in zip(rows, ((p, 0), (q, 0), (q, inn), (p, inn))): row.append(((c[0] - d) * side, c[1], c[2]))
                    for k in range(4):
                        one, two = rows[k], rows[(k + 1) % 4]
                        f = unit(mul(cross(sub(one[-1], one[0]), sub(two[0], one[0])), 1))
                        middle = mul(add(add(rows[0][0], rows[1][0]), add(rows[2][0], rows[3][0])), .25)
                        if sum(x * y for x, y in zip(f, sub(mul(add(one[0], two[0]), .5), middle))) < 0: f = mul(f, -1)
                        wide = math.dist(one[0], two[0]); out.grid([[out.point(p, f, (i * .37 + k * .1, t * LONG)) for p, t in zip(one, run)], [out.point(p, f, (i * .37 + k * .1 + wide, t * LONG)) for p, t in zip(two, run)]])
                    for end in (0, -1):
                        n = unit(sub(rows[0][end], rows[0][1 if end == 0 else -2]))
                        out.quad(*[out.point(rows[k][end], n, (0, 0)) for k in range(4)])
                    wood.join(out)
                    if r.random() < .16: weed(green, (rows[0][len(run) // 2][0], rows[0][len(run) // 2][1], rows[0][len(run) // 2][2]), r.uniform(.4, 1.3), r, 4)
                s = e
        # Its ribs stand behind the planks, and some of them alone
        for i in range(22):
            s = .05 + .045 * i
            top = 1.0 if i < 13 else r.uniform(.55, 1.08)
            way = [(lambda p: ((p[0] - .26) * side if p[0] > .3 else p[0] * .1 * side, p[1], p[2]))(shell(min(s, 1), top * k / 14)) for k in range(15)]
            wood.join(beam(way, .26, .24, lambda k: (0, 0, 1)))
        for h, w in ((1.0, .34), (.86, .22)):              # the rail and a wale
            way = [(p[0] * side, p[1] + (.06 if h == 1 else 0), p[2]) for p in (shell(k / 24 * .93, h, .10) for k in range(25))]
            wood.join(beam(way, w, .2, lambda k: (1, 0, 0)))
            for p in way:
                if r.random() < .6: weed(green, p, r.uniform(.5, 1.7), r, 5)
    # Stem and keel, one curved timber in front and below
    way = [(0, 0, LONG)] + [(0, -.05, 9)] + [(0, shell(0, k / 16)[1] - .08 * (1 - k / 16), shell(0, k / 16)[2] - .16) for k in range(17)] + [(0, HIGH + 2.2, -.7)]
    wood.join(beam(way, .5, .46, lambda k: (1, 0, 0)))
    # Deck beams and what is left of the deck
    for i in range(15):
        s = .10 + .055 * i
        p = shell(s, .80)
        if r.random() < .15: continue
        end = r.uniform(-.2, .7) if i > 9 else 1
        wood.join(beam([(-(p[0] - .2), p[1], p[2]), (0, p[1] + .16, p[2]), ((p[0] - .2) * end, p[1] + .16 * (1 - end), p[2])], .24, .26, lambda k: (0, 0, 1)))
    for i in range(34):
        x = -HALF + .24 * (i + .5)
        a, b = 1.6 + .55 * abs(x), r.uniform(5, 10.5)
        while b > a + 1:
            if r.random() < .75:
                y = HIGH * .80 + .42
                wood.join(beam([(x, y + .5 * (1 - a / LONG) ** 2, a), (x, y + .3 * (1 - (a + b) / 2 / LONG) ** 2, (a + b) / 2), (x, y, b)], .22, .07, lambda k: (1, 0, 0)))
            a = b + .05; b += r.uniform(-1, 4)
            if b > 14: break
    # The bowsprit, with a lower one beside it
    tip = (0, HIGH + 5.6, -9.4)
    way = [add(mul((0, HIGH + .9, 2.6), 1 - k / 12), mul(tip, k / 12)) for k in range(13)]
    wood.join(bar(way, [.30 - .018 * k for k in range(13)], 12))
    for k in range(3, 13):
        weed(green, way[k], r.uniform(.6, 2.2), r, 6)
    rope = lambda a, b, sag, thick=.028, n=14: bar([(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n - sag * 4 * (k / n) * (1 - k / n), a[2] + (b[2] - a[2]) * k / n) for k in range(n + 1)], [thick] * (n + 1), 5)
    for a, b, sag in ((way[11], (0, 3.6, .55), .5), (way[8], (0, 4.4, .25), .35), (way[11], (2.4, HIGH + .7, 2.4), .4), (way[11], (-2.4, HIGH + .7, 2.4), .7)):
        wood.join(rope(a, b, sag))
        for _ in range(5):
            t = r.uniform(.1, .9)
            weed(green, tuple(a[k] + (b[k] - a[k]) * t - (sag * 4 * t * (1 - t) if k == 1 else 0) for k in range(3)), r.uniform(.4, 1.4), r, 4)
    return wood, green


def mast():
    """It stands on y = 0, looks along negative z as the ship does, and is broken off 17 metres up."""
    r = random.Random(8)
    wood, ropes, green = Mesh(), Mesh(), Mesh()
    lean = lambda y: (.10 * math.sin(y * .3), y, .055 * y)
    wood.join(bar([lean(17.2 * k / 24) for k in range(25)], [.36 - .0085 * k * (1 if k < 14 else 1.1) for k in range(25)], 14))
    for a, k in ((0, .5), (2.1, .9), (4.0, .4)): wood.join(beam([add(lean(16.9), (math.cos(a) * .08, 0, math.sin(a) * .08)), add(lean(17.2 + k), (math.cos(a) * .14, 0, math.sin(a) * .14))], .10, .06, lambda i: (1, 0, 0)))
    top = lean(10.8)
    wood.join(worn(box(2.3, .16, 1.9, .03, 2, cells=8).move(*add(top, (0, 0, .1))), .03, 3))
    for y, wide, tilt, turn, half in ((9.6, 11.5, .13, .10, 1), (14.4, 8.0, -.24, -.12, .72)):
        c = add(lean(y), (0, 0, -.42))
        way = []
        for k in range(15):
            x = (k / 14 * 2 - 1) * wide / 2
            if x > wide / 2 * half: break
            way.append((c[0] + x * math.cos(turn), c[1] + x * tilt, c[2] + x * math.sin(turn)))
        wood.join(bar(way, [.17 - .010 * abs(k - 7) for k in range(len(way))], 10))
        for p in way:
            for _ in range(2): weed(green, add(p, (r.uniform(-.3, .3), 0, 0)), r.uniform(.5, 2.3), r, 6)
        # What is left of the sail
        for part in range(3):
            a, b = r.randint(0, 5), r.randint(7, len(way) - 1)
            if part: b = a + 2
            long, rows = r.uniform(1.2, 2.8), []
            for i in range(9):
                t, row = i / 8, []
                for k in range(13):
                    u = k / 12
                    p = add(mul(way[a], 1 - u), mul(way[b], u))
                    torn = long * (.55 + .45 * math.sin(u * 7 + part * 2) * math.sin(u * 17 + 1)) * (.5 + .5 * abs(math.cos(u * 3 + part)))
                    row.append((p[0] + .10 * math.sin(t * 5 + u * 9), p[1] - .15 - torn * t, p[2] - .25 * t + .22 * math.sin(u * 11 + part) * t))
                rows.append(row)
            s = sheet(rows); s.uv = [(.5, .75)] * len(s.p); green.join(s)
    def rope(a, b, sag, thick, n=12):
        way = [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n - sag * 4 * (k / n) * (1 - k / n), a[2] + (b[2] - a[2]) * k / n) for k in range(n + 1)]
        ropes.join(bar(way, [thick] * (n + 1), 5))
        return way
    for side in (1, -1):                                   # rope ladders to the top
        feet = [(side * 3.7, .5, 1.0 + .85 * k) for k in range(5)]
        lines = [rope(f, add(top, (side * .9, -.1, .3 + .12 * k)), .05 + .12 * (k == 3), .034) for k, f in enumerate(feet) if not (side < 0 and k == 1)]
        for i in range(1, 25):
            t = i / 25
            across = [tuple(l[0][k] + (l[-1][k] - l[0][k]) * t for k in range(3)) for l in lines]
            if r.random() < .16: across = across[:r.randint(2, 3)]
            for a, b in zip(across, across[1:]): ropes.join(bar([a, add(mul(add(a, b), .5), (0, -r.uniform(.01, .10), 0)), b], [.017] * 3, 4))
            if r.random() < .4: weed(green, r.choice(across), r.uniform(.3, 1.2), r, 4)
    for a, b, sag in ((lean(16.4), (0, 5.4, -14.5), .7), (lean(12.4), (0, 3.4, -11.0), .5), (top, (0, 1.6, -7.4), .3), (lean(15.6), (1.6, 0, 9.5), 1.6), (add(lean(9.6), (-5.2, -.6, -.9)), (-3.9, .2, 4.0), 1.1), (add(lean(14.4), (-3.7, .8, 0)), (-5.4, 8.9, -.9), .5)):
        way = rope(a, b, sag, .030, 18)
        for p in way:
            if r.random() < .45: weed(green, p, r.uniform(.3, 1.5), r, 4)
    return wood, ropes, green


def ribs():
    """Seven bent timbers of a ship that has fallen apart, still in a row."""
    r, m = random.Random(3), Mesh()
    for i in range(7):
        top, z = r.uniform(.45, 1), i * 1.05
        way = []
        for k in range(13):
            t = k / 12 * top
            way.append((1.9 * math.sin(t * 1.9) + .1 * noise(i, t * 3, 2), 3.6 * t ** 1.35 - .15, z + .25 * noise(i * 3, t * 2, 5)))
        m.join(beam(way, lambda k: .24 - .004 * k, .20, lambda k: (0, 0, 1)))
    m.join(beam([(-.05, -.02, -1.2), (0, 0, 3), (.05, .05, 7.4)], .42, .34, lambda k: (1, 0, 0)))
    return m


def broken(way, wide, thick, side, r, ends=(True, True), lies=(0, 0)):
    """An old plank along a path: its edges are worn round, its width wanders, and where it broke it ends in splinters. `lies` tells the shader which way its grain runs."""
    n, m, rings, long = len(way), Mesh(), [], [0.0]
    for a, b in zip(way, way[1:]): long.append(long[-1] + math.dist(a, b))
    seed, corner = r.uniform(0, 99), min(wide, thick) * .30
    def frame(i):
        d = unit(sub(way[min(i + 1, n - 1)], way[max(i - 1, 0)]))
        a = unit(sub(side, mul(d, sum(x * y for x, y in zip(side, d))))); return d, a, cross(d, a)
    outline = lambda w, t: [(-w + corner, -t), (w - corner, -t), (w, -t + corner), (w, t - corner), (w - corner, t), (-w + corner, t), (-w, t - corner), (-w, -t + corner)]
    for i, p in enumerate(way):
        d, a, b = frame(i)
        w, t = wide / 2 * (1 + .10 * noise(i * .6, seed, 1)), thick / 2 * (1 + .14 * noise(i * .5, seed, 5))
        rings.append([add(p, add(mul(a, x + .05 * wide * noise(i * .9, k * 2.1, seed)), mul(b, y + .08 * thick * noise(i * 1.1, k * 1.7, seed + 9)))) for k, (x, y) in enumerate(outline(w, t))])
    for k in range(8):
        q = (k + 1) % 8
        rows = []
        for i in range(n):
            d, a, b = frame(i)
            f = unit(cross(sub(rings[i][q], rings[i][k]), d))
            if sum(x * y for x, y in zip(f, sub(rings[i][k], way[i]))) < 0: f = mul(f, -1)
            rows.append([m.point(rings[i][k], f, lies), m.point(rings[i][q], f, lies)])
        m.grid(rows)
    for end in (0, -1):
        d, a, b = frame(0 if end == 0 else n - 1)
        if end == 0: d = mul(d, -1)
        p = way[end]
        if not ends[end]:
            m_ = [m.point(q, d, lies) for q in rings[end]]
            for k in range(1, 7): m.tri(m_[0], m_[k], m_[k + 1])
            continue
        across, deep = max(3, round(wide / .021)), max(1, round(thick / .036))
        slope = r.uniform(-1, 1)
        for _ in range(3 * max(3, round(wide / .035)) * max(1, round(thick / .05))): r.random()         # so that finer splinters move nothing else
        for i in range(across):
            for k in range(deep):
                u, v = ((i + .5) / across * 2 - 1), ((k + .5) / deep * 2 - 1)
                tall = wide * (.25 + 1.0 * dice(i + 50 * k, 3, round(seed * 9)) ** 2.2) * (1.1 + slope * u)
                w, t = wide / across / 2 * .98, thick / deep / 2 * .98
                c = add(p, add(mul(a, u * (wide / 2 - corner * .5)), mul(b, v * (thick / 2 - corner * .5))))
                bend = add(mul(a, .18 * (dice(i, k, 7 + round(seed * 9)) - .5) * tall), mul(b, .28 * (dice(i, k, 8 + round(seed * 9)) - .5) * tall))
                rows = []
                for part, narrow in ((-.25, 1), (.45, .82), (.8, .5), (1, .08)):
                    e = add(c, add(mul(d, tall * part), mul(bend, max(0, part) ** 2)))
                    rows.append([add(e, add(mul(a, x * w * (narrow if part > .5 else 1)), mul(b, y * t * narrow))) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1), (-1, -1))])
                for q, f in enumerate((mul(b, -1), a, b, mul(a, -1))):
                    m.grid([[m.point(row[q], f, lies), m.point(row[q + 1], f, lies)] for z, row in enumerate(rows)])
    return m


def timber(seed=4, count=17, spread=.75, longest=3.8):
    """Broken planks and beams, thrown over each other, with weed on them and nails that rusted."""
    r, m, green = random.Random(seed), Mesh(), Mesh()
    for i in range(count):
        long, a, up = r.uniform(.3, 1) * longest, r.uniform(0, math.pi), r.uniform(-.08, .26) if i < count - 2 else r.uniform(.45, .8)
        d = (math.cos(a) * math.cos(up), math.sin(up), math.sin(a) * math.cos(up))
        c = (r.gauss(0, spread), .10 + .05 * i * r.random() + math.sin(up) * long * .42, r.gauss(0, spread))
        w, t = (r.uniform(.17, .31), r.uniform(.05, .085)) if r.random() < .65 else (r.uniform(.15, .24),) * 2
        n = 14
        way = [add(c, mul(d, (k / n - .5) * long)) for k in range(n + 1)]
        way = [add(p, (0, .035 * noise(k * .5, i, 3), 0)) for k, p in enumerate(way)]
        flat = (-math.sin(a), 0, math.cos(a))
        m.join(broken(way, w, t, flat, r, lies=(a, up)))
        for _ in range(r.randint(1, 4)):                   # nails
            p = add(r.choice(way[1:-1]), mul(flat, r.uniform(-.35, .35) * w))
            m.join(bar([add(p, (0, t * .3, 0)), add(p, (.01, t * .5 + .05, 0)), add(p, (r.uniform(-.03, .05), t * .5 + r.uniform(.08, .13), r.uniform(-.03, .03)))], [.011, .010, .008], 6))
        for p in way[1:-1]:
            if r.random() < .33: weed(green, add(p, mul(flat, r.choice((-.5, .5)) * w)), r.uniform(.12, .5), r, 5)
            if r.random() < .55: tuft(green, add(p, add(mul(flat, r.uniform(-.4, .4) * w), (0, t * .45, 0))), r.uniform(.05, .15), r)
    return m, green


def tuft(m, p, high, r):
    """Short weed that stands."""
    for _ in range(9):
        a, w = r.uniform(0, math.tau), r.uniform(.003, .007)
        l, out = high * r.uniform(.5, 1.2), (math.cos(a), 0, math.sin(a))
        q = add(p, mul((r.uniform(-1, 1), 0, r.uniform(-1, 1)), .05))
        m.join(sheet([[add(q, (out[0] * l * .6 * t * t + s * w * (1.05 - t) * out[2], l * t * (1 - .25 * t), out[2] * l * .6 * t * t - s * w * (1.05 - t) * out[0])) for s in (-1, 1)] for t in (0, .35, .7, 1)]))


def anchor():
    """An old anchor, 3 metres long, lying with one arm up."""
    m = bar([(0, 0, -1.5 + 3 * k / 10) for k in range(11)], [.075 + .004 * k for k in range(11)], 10)
    arms = [(math.sin(a) * 1.15, 0, 1.5 - (math.cos(a) - 1) * -1.0 * .95) for a in (-1.15 + 2.3 * k / 14 for k in range(15))]
    m.join(bar(arms, [.05 + .06 * math.sin(math.pi * k / 14) for k in range(15)], 10))
    for s in (1, -1):
        p, q = arms[-1 if s > 0 else 0], arms[-3 if s > 0 else 2]
        d = unit(sub(p, q))
        m.join(beam([add(q, mul(d, -.12)), add(p, mul(d, .10))], lambda k: .46 if k == 0 else .06, .06, lambda k: (0, 1, 0)))
    stock = Mesh(); stock.join(beam([(0, -1.25, -1.22), (0, 0, -1.22), (0, 1.25, -1.22)], lambda k: .16 if k != 1 else .25, lambda k: .16 if k != 1 else .25, lambda k: (1, 0, 0))); m.join(stock)
    m.join(bar([(math.cos(a) * .20, math.sin(a) * .02, -1.68 + math.sin(a) * .20) for a in (math.tau * k / 16 for k in range(17))], [.035] * 17, 8))
    return m


def chain(links=34):
    m, r = Mesh(), random.Random(5)
    p, d = (0, .06, 0), (1, 0, 0)
    for i in range(links):
        a = .5 * math.sin(i * .33) + .3 * math.sin(i * .13 + 1)
        d = (math.cos(a), 0, math.sin(a)); n = (-d[2], 0, d[0]) if i % 2 else (0, 1, 0)
        ring = [add(add(p, mul(d, math.cos(t) * .125)), mul(n, math.sin(t) * .062)) for t in (math.tau * k / 14 for k in range(15))]
        m.join(bar(ring, [.021] * 15, 6)); p = add(p, mul(d, .185))
    return m


def barrel():
    m = lathe([(.0001, 0), (.27, 0), (.27, .03), (.295, .03), (.315, .14), (.318, .14), (.332, .20), (.345, .32), (.352, .32), (.355, .44), (.348, .56), (.342, .56), (.328, .68), (.312, .74), (.308, .74), (.29, .85), (.27, .85), (.27, .82), (.0001, .82)], 26, 25)
    return worn(m, .012, 6)


def kelp(seed=2, high=6.0):
    """Two or three stalks in the drift, with a leaf and its float every few hands."""
    r = random.Random(seed)
    leaf, stalk = Mesh(), Mesh()
    for i in range(4):
        a, tall = i * 1.7 + r.uniform(-.4, .4), high * r.uniform(.62, 1)
        base, n = (math.cos(a) * .10, 0, math.sin(a) * .10), int(tall / .115)
        at = lambda t: (base[0] + .55 * tall * .28 * t * t + .10 * math.sin(t * 9 + i * 2), tall * (t - .10 * t * t), base[2] + .16 * math.sin(t * 7 + i) + .06 * tall * t * t * (i - 1))
        stalk.join(bar([at(k / 30) for k in range(31)], [.017 - .0003 * k for k in range(31)], 6))
        for k in range(1, n):
            t = k / n
            p, side = at(t), a + k * 2.4 + r.uniform(-.4, .4)
            long, wide = r.uniform(.55, 1.05) * (1 - .35 * abs(2 * t - .9)), r.uniform(.050, .085)
            out, across = (math.cos(side), 0, math.sin(side)), (-math.sin(side), 0, math.cos(side))
            bend, wave = r.uniform(-.75, .10), r.uniform(0, 6)
            rows = []
            for q in range(16):
                u = q / 15
                c = add(p, add(mul(out, long * (u - .12 * u * u) * .9), (.20 * long * u * u, long * (.42 * u + bend * u * u), .02 * math.sin(u * 7 + wave))))
                w = wide * math.sin(math.pi * min(1, .10 + u * .90) ** .75) ** .8 + .003
                rows.append([add(c, add(mul(across, w * s), (0, .022 * math.sin(u * 13 + wave) * s + .012 * abs(s), 0))) for s in (-1, -.5, 0, .5, 1)])
            s = sheet(rows); leaf.join(s)
            m = lathe([(.0001, -1), (.7, -.7), (1, 0), (.6, .8), (.0001, 1)], 8, 90)
            m.p = [add(add(p, mul(out, .035)), (v[0] * .017, v[1] * .024, v[2] * .017)) for v in m.p]; stalk.join(m)
    return leaf, stalk


def bed(half=32, cells=150):
    """The ground around the ship: silt in heaps, with hollows between. Flat towards its edge, where the terrain goes on."""
    m, grid = Mesh(), []
    high = lambda x, z: (.42 * noise(x * .16, z * .16, 1) + .20 * noise(x * .5, z * .5, 2) + .07 * noise(x * 1.7, z * 1.7, 3) + .03 * noise(x * 4.1, z * 4.1, 4)) * min(1, max(0, (half - math.hypot(x, z)) / 8)) - .3 * max(0, math.hypot(x, z) / half - .85)
    for i in range(cells + 1):
        row = []
        for k in range(cells + 1):
            x, z = ((v / cells * 2 - 1) for v in (i, k))
            x, z = half * x * (.35 + .65 * abs(x)), half * z * (.35 + .65 * abs(z))
            e = .06
            n = unit((high(x - e, z) - high(x + e, z), 2 * e, high(x, z - e) - high(x, z + e)))
            row.append(m.point((x, high(x, z), z), n, (0, 0)))
        grid.append(row)
    for a, b in zip(grid, grid[1:]):
        for k in range(cells): m.t += [(a[k], a[k + 1], b[k + 1]), (a[k], b[k + 1], b[k])]
    return m


def leaf_skin():
    n = Noise(9, 24, 3)
    def at(u, v):
        rib = max(0, 1 - abs(u - .5) / .05) * .3 + .10 * abs(math.sin((abs(u - .5) * 14 - v * 30)))
        k = n.at(u, v)
        return [(a + (b - a) * k) * (1 - rib * .5) for a, b in zip((92, 84, 24), (150, 124, 40))]
    return paint(96, 192, at)


def write(folder, name, file, parts):
    f = File(name)
    for part, (key, mesh) in enumerate(parts):
        if key == 'Wood': f.material(key, '#ffffff', .9)
        elif key == 'Weed': f.material(key, '#4b4a22', .8, two_sided=True)
        elif key == 'Rope': f.material(key, '#4a4430', .95)
        elif key == 'Leaf': f.material(key, '#ffffff', .45, picture=leaf_skin(), two_sided=True)
        elif key == 'Stalk': f.material(key, '#8a7a2c', .5)
        f.put(key, mesh)
    f.write(os.path.join(folder, file + '.glb'), stand=False)



MADE = {
    'hull': lambda o: split(o, 'hull', hull(), ('Wood', 'Weed')), 'mast': lambda o: split(o, 'mast', mast(), ('Wood', 'Rope', 'Weed')),
    'ribs': lambda o: write(o, 'Ribs', 'ribs', [('Wood', ribs())]), 'timber': lambda o: split(o, 'timber', timber(), ('Wood', 'Weed')), 'timber-2': lambda o: split(o, 'timber-2', timber(9), ('Wood', 'Weed')),
    'splinters': lambda o: split(o, 'splinters', timber(23, 5, .38, 3.2), ('Wood', 'Weed')),
    'anchor': lambda o: write(o, 'Anchor', 'anchor', [('Wood', anchor())]), 'chain': lambda o: write(o, 'Chain', 'chain', [('Wood', chain())]), 'barrel': lambda o: write(o, 'Barrel', 'barrel', [('Wood', barrel())]),
    'kelp': lambda o: write(o, 'Kelp', 'kelp', list(zip(('Leaf', 'Stalk'), kelp()))), 'kelp-2': lambda o: write(o, 'Kelp', 'kelp-2', list(zip(('Leaf', 'Stalk'), kelp(7, 3.6)))),
    'bed': lambda o: write(o, 'Bed', 'bed', [('Wood', bed())]),
}


def split(folder, file, parts, keys):
    """Timber gets the shader of the sample, weed does not: so they are two files that stand at the same place."""
    write(folder, file.capitalize(), file, [(keys[0], parts[0])])
    write(folder, file.capitalize() + ' weed', file + '-weed', list(zip(keys[1:], parts[1:])))


if __name__ == '__main__':
    for name in sys.argv[2:] or MADE: MADE[name](sys.argv[1])
