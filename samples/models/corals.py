"""What grows and lies in samples/reef, as .glb files: `python3 corals.py FOLDER [NAME ...]`. Standard library only.

Corals: `staghorn`, `fan`, `tubes`, `leaves`, `anemone`, `brain`. Stone: `rock-a`, `rock-b`, `rock-c`. `jar` is what the player looks for, `seagrass` stands
between everything. The surface of stones and brain corals comes from the shader files of the sample, so these have no pictures.
"""
import math, os, random, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, Noise, add, bumps, cross, dot, lathe, mul, paint, sheet, sub, tube, unit

# Chance in space, always the same.
TABLE = [random.Random(77).random() for _ in range(1)] + [random.Random(1000 + i).random() for i in range(4095)]
def dice(i, j, k): return TABLE[(i * 73856093 ^ j * 19349663 ^ k * 83492791) & 4095]
def noise(x, y, z):
    i, j, k = math.floor(x), math.floor(y), math.floor(z)
    fx, fy, fz = x - i, y - j, z - k
    fx, fy, fz = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy), fz * fz * (3 - 2 * fz)
    out = 0
    for a, wa in ((0, 1 - fx), (1, fx)):
        for b, wb in ((0, 1 - fy), (1, fy)):
            out += wa * wb * (dice(i + a, j + b, k) * (1 - fz) + dice(i + a, j + b, k + 1) * fz)
    return out * 2 - 1


def rgb(text): return tuple(int(text[i:i + 2], 16) for i in (1, 3, 5))


def polyps(color, pit, cells=22, seed=1, much=1.0):
    """The skin of a coral: small cups close together, darker between them. A colour picture and one of its relief, both repeat."""
    r = random.Random(seed)
    spots = [[((i + r.uniform(.2, .8)) / cells, (j + r.uniform(.2, .8)) / cells, r.uniform(.75, 1.1)) for i in range(cells)] for j in range(cells)]
    cloud = Noise(5, 5, seed + 9)
    def near(u, v):
        i, j, best = int(u * cells), int(v * cells), 9
        for y in range(j - 1, j + 2):
            for x in range(i - 1, i + 2):
                a, b, s = spots[y % cells][x % cells]
                a += (x // cells); b += (y // cells)
                best = min(best, math.hypot(u - a, v - b) * cells / s)
        return best
    size = 192
    held = [[near((x + .5) / size, (y + .5) / size) for x in range(size)] for y in range(size)]
    def high(d): return max(0, 1 - (d / .62) ** 2) - .55 * max(0, 1 - (d / .24) ** 2)
    def at(u, v):
        d = held[int(v * size) % size][int(u * size) % size]
        k = min(max(.35 + .75 * high(d), 0), 1.05)
        c = cloud.at(u, v) * .3 + .85
        return [(p + (q - p) * k) * c for p, q in zip(pit, color)]
    return paint(size, size, at), bumps(size, size, lambda u, v: high(held[int(v * size) % size][int(u * size) % size]), 1.6 * much)


def branch(way, r0, r1, around=8):
    """A round branch that ends in a dome."""
    n = len(way) - 1
    return bar(way, [(r0 + (r1 - r0) * i / n) * (1 if i < n else .6) for i in range(n + 1)], around)


def bar(way, radii, around):
    """A round bar with a radius at every point, open at its beginning and closed to a point at its end."""
    m, rows, side, long = Mesh(), [], None, 0.0
    for i, p in enumerate(way):
        d = unit(sub(way[min(i + 1, len(way) - 1)], way[max(i - 1, 0)]))
        if side is None: side = unit(cross(d, (0, 0, 1) if abs(d[2]) < .9 else (1, 0, 0)))
        side = unit(sub(side, mul(d, dot(side, d))))
        up = cross(d, side)
        if i: long += math.dist(p, way[i - 1])
        rows.append([m.point(add(p, mul(n, radii[i])), n, (radii[i] * t, -long)) for t in (math.tau * j / around for j in range(around + 1))
                     for n in [add(mul(side, math.cos(t)), mul(up, math.sin(t)))]])
    m.grid(rows)
    tip = m.point(add(way[-1], mul(d, radii[-1] * .8)), d, (0, -long))
    for a, b in zip(rows[-1], rows[-1][1:]): m.tri(tip, a, b)
    return m


def staghorn(seed=3, spread=.95):
    r = random.Random(seed)
    body, tips = Mesh(), Mesh()
    def grow(p, d, long, thick, left):
        way, q = [p], p
        for i in range(4):
            d = unit(add(d, (r.uniform(-.16, .16), .13 + r.uniform(-.05, .10), r.uniform(-.16, .16))))
            q = add(q, mul(d, long / 4)); way.append(q)
        thin = thick * .80
        if left == 0:
            body.join(branch(way[:4], thick, thin * 1.02, 6))
            end = add(way[4], mul(d, long * .06))
            tips.join(branch([way[3], add(way[3], mul(sub(way[4], way[3]), .5)), way[4], end], thin, thin * .62, 6))
            return
        body.join(branch(way, thick, thin, 7))
        for i in range(r.choice((2, 2, 3))):
            turn = unit(add(mul(d, 1.0), (r.uniform(-1, 1) * .85, r.uniform(-.2, .5), r.uniform(-1, 1) * .85)))
            grow(way[-1] if i < 2 else way[2], turn, long * r.uniform(.72, .95), thin * .93, left - 1)
        if r.random() < .5:
            grow(way[2], unit(add(d, (r.uniform(-1, 1), .2, r.uniform(-1, 1)))), long * .6, thin * .75, 0)
    for i in range(9):
        a = i / 9 * math.tau + r.uniform(-.3, .3)
        lean = spread * r.uniform(.35, 1.0)
        grow((math.cos(a) * .10 * lean, -.02, math.sin(a) * .10 * lean), unit((math.cos(a) * lean, .8, math.sin(a) * lean)), r.uniform(.15, .20), .0215, 3)
    return body, tips


def fan(seed=7, wide=.62, high=1.05):
    """A net of fine branches in one plane, across the current. It grows towards free places, as veins in a leaf do."""
    r = random.Random(seed)
    free = []
    while len(free) < 3600:
        x, y = r.uniform(-wide, wide), r.uniform(.14, high)
        if (x / wide) ** 2 + ((y - .56) / .50) ** 2 < 1: free.append((x, y))
    nodes, parent, step, reach, near = [(0, 0), (0, .03), (.004, .06), (0, .09), (-.004, .12), (0, .15)], [-1, 0, 1, 2, 3, 4], .019, .13, .0185
    for _ in range(120):
        pull = {}
        for f in free:
            best, who = reach, -1
            for i, n in enumerate(nodes):
                dx = n[0] - f[0]
                if abs(dx) > best: continue
                d = math.hypot(dx, n[1] - f[1])
                if d < best: best, who = d, i
            if who >= 0: pull.setdefault(who, []).append(f)
        if not pull: break
        made = []
        for i, fs in pull.items():
            n = nodes[i]
            d = [sum((f[k] - n[k]) / (math.hypot(f[0] - n[0], f[1] - n[1]) + 1e-6) for f in fs) for k in (0, 1)]
            l = math.hypot(*d) or 1
            made.append((n[0] + d[0] / l * step, n[1] + d[1] / l * step)); parent.append(i)
        nodes += made
        free = [f for f in free if all(math.hypot(f[0] - n[0], f[1] - n[1]) > near for n in made)]
    kids = [[] for _ in nodes]
    for i, p in enumerate(parent):
        if p >= 0: kids[p].append(i)
    load = [0.0] * len(nodes)
    for i in range(len(nodes) - 1, -1, -1):
        load[i] = 1 + max((load[k] for k in kids[i]), default=0)
    thick = [.0021 + .000021 * l ** 1.45 for l in load]
    out = Mesh()
    deep = lambda n: .05 * noise(n[0] * 2.2, n[1] * 2.2, 3) + .010 * noise(n[0] * 14, n[1] * 14, 8)
    at = lambda i: (nodes[i][0], nodes[i][1], deep(nodes[i]) * min(1, nodes[i][1] * 3))
    # One bar along each run of nodes, from where it leaves its branch to its end.
    begun = [(0, 0)]
    while begun:
        at_, i = begun.pop()
        run, last = ([at_] if at_ != i else []) + [i], i
        while kids[last]:
            go = max(kids[last], key=lambda k: load[k])
            begun += [(last, k) for k in kids[last] if k != go]
            run.append(go); last = go
        if len(run) > 1: out.join(bar([at(k) for k in run], [thick[run[1]] if k == at_ and at_ != i else thick[k] for k in run], 5))
    foot = lathe([(.0001, -.01), (.06, -.008), (.035, .015), (.018, .05), (.0001, .06)], 12, 80)
    return out.join(foot)


def tubes(seed=2):
    r = random.Random(seed)
    skin, inside = Mesh(), Mesh()
    for i in range(9):
        a, q = i * 2.4, .045 * math.sqrt(i) * 1.55
        tall, wide = r.uniform(.24, .62) * (1 - .035 * i), r.uniform(.036, .055)
        lean = (math.cos(a) * q * 1.1 + r.uniform(-.05, .05), math.sin(a) * q * 1.1 + r.uniform(-.05, .05))
        base = (math.cos(a) * q, math.sin(a) * q)
        path = lambda t: (base[0] + lean[0] * t * t, -.02 + tall * t, base[1] + lean[1] * t * t)
        rings = []
        for k in range(19):
            t = k / 18
            rr = wide * (.72 + .33 * t ** .7) * (1 + .045 * math.sin(t * tall * 95 + i) + .05 * math.sin(t * 7 + i))
            rings.append((path(t), rr))
        rings += [(add(path(1), (0, .006, 0)), wide * .97), (add(path(1), (0, .003, 0)), wide * .84)]
        hole = [(add(path(1), (0, .003, 0)), wide * .84)] + [(path(1 - .16 * k), wide * .74) for k in range(1, 4)] + [(path(.5), .001)]
        for part, m, sign in ((rings, skin, 1), (hole, inside, -1)):
            rows = [[m.point((c[0] + math.cos(b) * rr * (1 + .06 * noise(math.cos(b) * 2 + i, c[1] * 9, math.sin(b) * 2)), c[1], c[2] + math.sin(b) * rr * (1 + .06 * noise(math.cos(b) * 2 + i, c[1] * 9, math.sin(b) * 2))),
                             (math.cos(b) * sign, 0, math.sin(b) * sign), (b * wide, c[1])) for b in (j / 18 * math.tau for j in range(19))] for c, rr in part]
            m.grid(rows)
    skin.smooth(); inside.smooth()
    return skin, inside


def leaves(seed=4):
    """A lettuce coral: thin curled plates around one foot."""
    r = random.Random(seed)
    out, rim = Mesh(), Mesh()
    for i in range(13):
        a0, open_, tall = i * 2.39996, r.uniform(1.0, 1.7), r.uniform(.22, .40) * (1 - .02 * i)
        lean, foot = .35 + .055 * i, .02 + .012 * i
        ph = r.uniform(0, 6)
        def at(t, k):
            a = a0 + (k - .5) * open_
            ruffle = t ** 1.6 * (.045 * math.sin(k * 17 + ph) + .02 * math.sin(k * 41 + ph * 2))
            R = foot + tall * lean * t ** 1.25 + ruffle
            y = -.02 + tall * (1.05 * t - .38 * lean * t * t) * (1 - .55 * abs(2 * k - 1) ** 3) + .015 * math.sin(k * 29 + ph) * t
            return (R * math.cos(a), y, R * math.sin(a))
        rows = [[at(q / 11, k / 40) for k in range(41)] for q in range(12)]
        last = rows[10:]
        for m, part in ((out, rows[:11]), (rim, last)):
            s = sheet(part); s.uv = [(p[0] + p[2], p[1] * 1.3) for p in s.p]; m.join(s)
    return out, rim


def anemone(seed=6):
    r = random.Random(seed)
    foot = lathe([(.0001, 0), (.10, 0), (.085, .05), (.12, .11), (.15, .125), (.10, .115), (.0001, .10)], 28, 60)
    arms, ends = Mesh(), Mesh()
    for i in range(260):
        q = math.sqrt((i + .5) / 260)
        a = i * 2.39996
        p = (math.cos(a) * .145 * q, .112 + .01 * q, math.sin(a) * .145 * q)
        out = unit((math.cos(a) * q * 1.15 + .25, 1.15 - .8 * q ** 2, math.sin(a) * q * 1.15 + .1))
        long = r.uniform(.085, .135) * (1 + .25 * q)
        way, d = [p], out
        for k in range(6):
            d = unit(add(d, (r.uniform(-.28, .28) + .06, r.uniform(-.12, .22) - .10 * q, r.uniform(-.28, .28))))
            way.append(add(way[-1], mul(d, long / 6)))
        arms.join(bar(way[:6], [.0066 - .0018 * k / 5 for k in range(6)], 5))
        e = sub(way[6], way[5])
        ends.join(bar([way[5], add(way[5], mul(e, .35)), add(way[5], mul(e, .8)), add(way[5], mul(e, 1.02))], (.0048, .0076, .0070, .0036), 5))
    return foot, arms, ends


def boulder(seed, flat=.8, wild=.42, under=.25, n=40):
    """A stone with caves and ledges: a ball pushed in and out by chance, and eaten away near the ground."""
    m = Mesh()
    faces = [((1, 0, 0), (0, 1, 0), (0, 0, 1)), ((-1, 0, 0), (0, 0, 1), (0, 1, 0)), ((0, 1, 0), (0, 0, 1), (1, 0, 0)), ((0, -1, 0), (1, 0, 0), (0, 0, 1)), ((0, 0, 1), (1, 0, 0), (0, 1, 0)), ((0, 0, -1), (0, 1, 0), (1, 0, 0))]
    def push(d):
        x, y, z = (c * 1.35 + seed * 7.31 for c in d)
        out, k, f = 0, 1.0, 1.0
        for o in range(5):
            v = noise(x * f + o * 9.1, y * f * (1.25 if o else 1), z * f - o * 4.7)
            out += k * (v if o in (0, 3, 4) else (1 - 2 * abs(v)) * .7)
            k *= .48; f *= 2.03
        # Ledges: it lies in beds, and some of them are softer.
        bed = noise(d[0] * .7 + seed, d[1] * 4.2 + noise(d[0], d[1], d[2]) * .8, d[2] * .7)
        r = 1 + wild * out * .62 + .11 * bed
        eaten = under * max(0, 1 - abs(d[1] + .30) / .34) ** 2
        return r * (1 - eaten)
    for f, u, v in faces:
        rows = []
        for i in range(n + 1):
            row = []
            for j in range(n + 1):
                a, b = math.tan((i / n * 2 - 1) * math.pi / 4), math.tan((j / n * 2 - 1) * math.pi / 4)
                d = unit(tuple(f[k] + u[k] * a + v[k] * b for k in range(3)))
                r = push(d) * .5
                row.append(m.point((d[0] * r, d[1] * r * flat, d[2] * r), d, (0, 0)))
            rows.append(row)
        m.grid(rows)
    near = {}
    for a, b, c in m.t:
        q = cross(sub(m.p[b], m.p[a]), sub(m.p[c], m.p[a]))
        for i in (a, b, c):
            k = tuple(round(x, 5) for x in m.p[i]); near[k] = add(near.get(k, (0, 0, 0)), q)
    m.n = [unit(near[tuple(round(x, 5) for x in p)]) for p in m.p]
    return m


def brain(seed=3):
    m, rows = Mesh(), []
    for i in range(30):
        e = -.42 + i / 29 * (math.pi / 2 + .42)
        rows.append([])
        for k in range(65):
            a = k / 64 * math.tau
            d = (math.cos(e) * math.cos(a), math.sin(e), math.cos(e) * math.sin(a))
            r = .5 * (1 + .10 * noise(d[0] * 1.6 + seed, d[1] * 1.6, d[2] * 1.6) + .04 * noise(d[0] * 4, d[1] * 4 + seed, d[2] * 4))
            rows[-1].append(m.point((d[0] * r, d[1] * r * .82, d[2] * r), d, (0, 0)))
    m.grid(rows)
    return m.smooth()


def worn(m, much, seed):
    def f(p): return tuple(c + much * noise(p[0] * 3 + seed + 5 * k, p[1] * 3, p[2] * 3 - k) + much * .4 * noise(p[0] * 11, p[1] * 11 + seed + 5 * k, p[2] * 11) for k, c in enumerate(p))
    near = {}
    m.p = [f(p) for p in m.p]
    return m.smooth()


def jar():
    """An amphora, with two handles."""
    m = lathe([(.0001, 0), (.035, 0), (.045, .02), (.04, .05), (.075, .12), (.14, .25), (.185, .40), (.195, .50), (.18, .60), (.12, .69), (.065, .74), (.05, .80), (.052, .90), (.07, .93), (.082, .95), (.08, .975), (.062, .98), (.05, .95), (.04, .85), (.0001, .80)], 40, 50)
    for s in (1, -1):
        m.join(tube([(s * .045, .895, 0), (s * .10, .905, 0), (s * .145, .87, 0), (s * .155, .80, 0), (s * .15, .72, 0), (s * .135, .64, 0)], .014, 10))
    return m


def seagrass(seed=8):
    r, m = random.Random(seed), Mesh()
    for i in range(16):
        a, q, tall, wide = r.uniform(0, math.tau), .09 * math.sqrt(r.random()), r.uniform(.28, .70), r.uniform(.005, .0085)
        turn = r.uniform(0, math.pi)
        bend, way = r.uniform(.10, .34), r.uniform(-.6, .6)
        rows = []
        for k in range(9):
            t = k / 8
            c = (math.cos(a) * q + bend * tall * t * t * math.cos(way), tall * (t - .12 * t * t), math.sin(a) * q + bend * tall * t * t * math.sin(way))
            w = wide * (1 - t ** 5 * .8)
            rows.append([add(c, (math.cos(turn) * w * s, 0, math.sin(turn) * w * s)) for s in (-1, 0, 1)])
        s = sheet(rows); s.uv = [(u, 1 - v) for u, v in s.uv]
        m.join(s)
    return m


def coral(name, folder, colors, parts, cup=.10, file=None, rough=.75):
    """`colors`: for each part its colour and the one between its cups, or None for a plain one."""
    f = File(name)
    for i, (part, (color, pit)) in enumerate(zip(parts, colors)):
        key = '%s %d' % (name, i + 1)
        if pit is None: f.material(key, color, rough, two_sided=True)
        else:
            skin, relief = polyps(rgb(color), rgb(pit), 20, i + 1)
            f.material(key, '#ffffff', rough, picture=skin, bump=relief, size=cup, two_sided=True)
        f.put(key, part)
    f.write(os.path.join(folder, (file or name.lower()) + '.glb'), stand=False)


def plain(name, folder, mesh, file, color='#ffffff', rough=.9):
    f = File(name); f.material(name, color, rough); f.put(name, mesh)
    f.write(os.path.join(folder, file + '.glb'), stand=False)


MADE = {
    'staghorn': lambda o: coral('Staghorn', o, [('#c9853a', '#6d3f1c'), ('#f7e6c0', None)], staghorn(3), file='staghorn'),
    'fan': lambda o: coral('Sea fan', o, [('#e0457f', '#8e1746')], (fan(),), .055, file='fan', rough=.85),
    'tubes': lambda o: coral('Tube sponge', o, [('#e8c02a', '#a8760f'), ('#4a3208', None)], tubes(), .09, file='tubes'),
    'leaves': lambda o: coral('Lettuce coral', o, [('#a8794a', '#5f4024'), ('#f0d9a8', None)], leaves(), .08, file='leaves'),
    'anemone': lambda o: coral('Anemone', o, [('#7d2f62', None), ('#8f9a4e', None), ('#f2a8d8', None)], anemone(), file='anemone', rough=.45),
    'rock-a': lambda o: plain('Rock', o, boulder(1), 'rock-a'),
    'rock-b': lambda o: plain('Rock', o, boulder(2, .62, .5, .42), 'rock-b'),
    'rock-c': lambda o: plain('Rock', o, boulder(5, 1.0, .45, .15), 'rock-c'),
    'brain': lambda o: plain('Brain coral', o, brain(), 'brain'),
    'jar': lambda o: plain('Jar', o, jar(), 'jar'),
    'seagrass': lambda o: grass(o),
}


def grass(o):
    f = File('Seagrass')
    f.material('Seagrass', rough=.6, two_sided=True, picture=paint(8, 128, lambda u, v: [a + (b - a) * v for a, b in zip((150, 170, 70), (44, 66, 26))]))
    f.put('Seagrass', seagrass()); f.write(os.path.join(o, 'seagrass.glb'), stand=False)


if __name__ == '__main__':
    for name in sys.argv[2:] or MADE: MADE[name](sys.argv[1])
