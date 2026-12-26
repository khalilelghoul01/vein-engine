"""The sample `reef`: a wreck in murky water at the edge of the deep, a whale over it, and five jars to find.
`python3 reef.py FOLDER`, after `corals.py`, `wreck.py`, `whale.py`, `shark.py`, `manta.py` and `diver.py`, each with FOLDER/assets.

It writes two scenes. `reef` is the game. `whale` is the same place, posed for a photograph: `engine look scene=scenes/whale`.
Corals stand on the stones themselves: this file reads the models of the stones and looks for free places on them.
"""
import array, bisect, json, math, os, random, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import cross, unit

HOME = sys.argv[1]
AIR = {'kind': 'bubbles', 'picture': 'assets/bubble.png', 'scale': .45, 'life': 2}
RED, DULL = [1, .5, .3], [.62, .55, .45]                                           # sea fans, less pink than their model
SURFACE = 16.0                                              # metres above the ground
WARM = [1, .6, .42]                                         # a diver's lamp: water takes the red out of it first
FAN_TOWARDS = (0.2, 9.4)                                    # sea fans stand across the look of whoever comes from here


class Scene:
    def __init__(self): self.all = {}

    def add(self, name, place=(0, 0, 0), turn=(0, 0, 0), size=1, parent=None, **parts):
        key = 'rf%08d' % len(self.all)
        size = size if isinstance(size, (list, tuple)) else (size,) * 3
        where = {'position': [round(x, 3) for x in place]}
        if any(turn): where['rotation'] = [round(x, 2) for x in turn]
        if tuple(size) != (1, 1, 1): where['scale'] = [round(x, 3) for x in size]
        self.all[key] = {'name': name, **({'parent': parent} if parent else {}), 'components': {'Transform': where, **parts}}
        return key

    def write(self, name):
        path = os.path.join(HOME, 'scenes', name + '.scene.json')
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w') as f: json.dump({'format': 1, 'entities': self.all}, f, indent=1); f.write('\n')
        print('%-6s %4d things' % (name, len(self.all)))


def model(name, shader=None, color=None, **settings):
    return {'model': 'assets/%s.glb' % name, **({'color': color} if color else {}), **({'shader': 'shaders/%s.shader' % shader} if shader else {}),
            **({'settings': settings} if settings else {})}


# Where a coral can stand

def corners_of(name):
    """The points and triangles of a model file with one part."""
    data = open(os.path.join(HOME, 'assets', name + '.glb'), 'rb').read()
    long = struct.unpack('<I', data[12:16])[0]
    doc, start = json.loads(data[20:20 + long]), 28 + long
    part = doc['meshes'][0]['primitives'][0]
    def read(which, kind):
        view = doc['bufferViews'][doc['accessors'][which]['bufferView']]
        out = array.array(kind); out.frombytes(data[start + view['byteOffset']:start + view['byteOffset'] + view['byteLength']])
        return out
    p = read(part['attributes']['POSITION'], 'f')
    t = read(part['indices'], 'H' if doc['accessors'][part['indices']]['componentType'] == 5123 else 'I')
    return [tuple(p[i:i + 3]) for i in range(0, len(p), 3)], [tuple(t[i:i + 3]) for i in range(0, len(t), 3)]


def turned(turn):
    """The matrix of a rotation in degrees, as a Transform means it: around y, then x, then z."""
    (a, b, c), (d, e, f) = ((math.cos(math.radians(v)) for v in turn), (math.sin(math.radians(v)) for v in turn))
    return ((b * c + e * d * f, e * d * c - b * f, e * a), (a * f, a * c, -d), (b * d * f - e * c, e * f + b * d * c, b * a))


def standing(up, spin):
    """The rotation of a thing that stands along `up` and is turned by `spin` around itself."""
    side = unit(cross(up, (math.sin(spin), 0, math.cos(spin))))
    front = cross(side, up)
    return (math.degrees(math.asin(max(-1, min(1, -front[1])))), math.degrees(math.atan2(front[0], front[2])), math.degrees(math.atan2(side[1], up[1])))


def squares(points, triangles):
    """Which triangles lie over which square of 25 centimetres."""
    out = {}
    for t in triangles:
        a, b, c = (points[i] for i in t)
        for i in range(math.floor(min(a[0], b[0], c[0]) * 4), math.floor(max(a[0], b[0], c[0]) * 4) + 1):
            for j in range(math.floor(min(a[2], b[2], c[2]) * 4), math.floor(max(a[2], b[2], c[2]) * 4) + 1): out.setdefault((i, j), []).append((a, b, c))
    return out


def heights(cells, x, z):
    """Where a line straight up at x, z goes through a stone."""
    for a, b, c in cells.get((math.floor(x * 4), math.floor(z * 4)), ()):
        d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
        if abs(d) < 1e-12: continue
        u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d
        v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d
        if u >= 0 and v >= 0 and u + v <= 1: yield u * a[1] + v * b[1] + (1 - u - v) * c[1]


def floor(x, z, bed=[]):
    """How high the silt lies there."""
    if not bed: bed.append(squares(*corners_of('bed')))
    return max(heights(bed[0], x, z), default=-.9)


class Stones:
    """Stones, and what has already grown on them."""

    def __init__(self, scene, seed=5):
        self.scene, self.chance, self.known, self.each, self.faces, self.taken = scene, random.Random(seed), {}, [], [], []
        self.group = self.corals = None

    def put(self, kind, place, big, yaw, name='Rock', **look):
        if self.group is None: self.group = self.scene.add('Stones')
        turn = (self.chance.uniform(-8, 8), yaw, self.chance.uniform(-8, 8))
        self.scene.add('%s %d' % (name, len(self.each) + 1), place, turn, big, self.group, Mesh=model('rock-' + kind, 'overgrown', **look))
        points, triangles = self.known.setdefault(kind, corners_of('rock-' + kind))
        m = turned(turn)
        q = [tuple(sum(m[i][k] * p[k] * big[k] for k in range(3)) + place[i] for i in range(3)) for p in points]
        for t in triangles:
            a, b, c = (q[i] for i in t)
            n = cross(tuple(b[k] - a[k] for k in range(3)), tuple(c[k] - a[k] for k in range(3)))
            self.faces.append((math.sqrt(sum(x * x for x in n)), len(self.each), a, b, c, unit(n)))
        self.each.append(squares(q, triangles))

    def heights(self, which, x, z): return heights(self.each[which], x, z)

    def top(self, x, z): return max((y for n in range(len(self.each)) for y in self.heights(n, x, z)), default=None)

    def seat(self, x, z, around):
        """The most level place near x, z, where something can lie and be reached from all sides."""
        def rough(p):
            y = self.top(*p)
            return 99 if y is None else max(abs((self.top(p[0] + q * math.cos(a), p[1] + q * math.sin(a)) or -99) - y) / q for q in (.5, 1.0) for a in (k * .785 for k in range(8)))
        q = min(((x + i * .4, z + k * .4) for i in range(-around, around + 1) for k in range(-around, around + 1)), key=rough)
        return q[0], self.top(*q), q[1]

    def grow(self, name, kinds, count, middle, around, size, seed, low=.55, high=1.01, wide=.28, lean=.35, room=.5, over=.25, under=99, faces=False):
        """Corals on faces that look up by `low` to `high`, `wide` apart, that lean out by `lean` and have `room` above them. `faces`: across the look."""
        if self.corals is None: self.corals = self.scene.add('Corals')
        r = random.Random(seed)
        pool = [f for f in self.faces if low <= f[5][1] <= high and math.hypot(f[2][0] - middle[0], f[2][2] - middle[1]) < around and over < f[2][1] < under]
        if not pool: return
        sums, total = [], 0
        for f in pool: total += f[0]; sums.append(total)
        made = 0
        for _ in range(count * 40):
            if made == count: break
            _, own, a, b, c, n = pool[min(bisect.bisect(sums, r.random() * total), len(pool) - 1)]
            u, v = r.random(), r.random()
            if u + v > 1: u, v = 1 - u, 1 - v
            p = tuple(a[k] + (b[k] - a[k]) * u + (c[k] - a[k]) * v for k in range(3))
            z = size * r.uniform(.65, 1.3)
            if any((p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 + (p[2] - q[2]) ** 2 < (wide * z + w) ** 2 for q, w in self.taken): continue
            if faces and n[0] * (FAN_TOWARDS[0] - p[0]) + n[2] * (FAN_TOWARDS[1] - p[2]) < 0: continue
            out = tuple(p[k] + n[k] * .12 for k in range(3))
            if any(k != own and sum(y > out[1] for y in self.heights(k, out[0], out[2])) % 2 for k in range(len(self.each))): continue       # inside another stone
            close = tuple(p[k] + n[k] * .05 for k in range(3))
            if min((y - close[1] for k in range(len(self.each)) for y in self.heights(k, close[0], close[2]) if y > close[1] + .05), default=9) < room * z: continue
            up = unit(tuple(n[k] * lean + (1 - lean if k == 1 else 0) for k in range(3)))
            self.taken.append((p, wide * z)); made += 1
            kind = r.choice(kinds)
            self.scene.add('%s %d' % (name, made), tuple(p[k] - up[k] * .03 * z for k in range(3)), standing(up, r.uniform(-.5, .5) if faces else r.uniform(0, math.tau)), z, self.corals,
                           Mesh=model(kind, 'brain' if kind == 'brain' else None, {'fan': RED, 'leaves': DULL, 'staghorn': DULL}.get(kind)), Body={'kind': 'ghost'})

    def garden(self, name, middle, seed, around=2.2, much=1.0):
        """What grows on the stones around a place: rust, olive and dull red, and one or two that shine."""
        n = lambda x: max(1, round(x * much))
        self.grow(name + ' brain coral', ['brain'], n(2), middle, around, .55, seed + 5, low=.6, wide=.42, room=.3, over=-.2)
        self.grow(name + ' sea fan', ['fan'], n(3), middle, around, .85, seed + 19, low=.1, high=.9, wide=.40, lean=.5, room=.6, over=-.2, faces=True)
        self.grow(name + ' branching coral', ['staghorn'], n(5), middle, around, .8, seed + 3, wide=.28, over=-.2)
        self.grow(name + ' lettuce coral', ['leaves'], n(7), middle, around, .7, seed + 12, low=.3, wide=.26, lean=.6, room=.3, over=-.2)
        self.grow(name + ' tube sponge', ['tubes'], n(4), middle, around, .7, seed + 15, low=.2, wide=.24, lean=.5, over=-.2)
        self.grow(name + ' anemone', ['anemone'], n(2), middle, around, .8, seed + 24, wide=.2, lean=.7, room=.3, over=-.2)


# The place

SHIP, LIST, SIZE = (-5.0, -.2, -4.6), (-2, 230, 13), .92     # where her stem stands, how she lies, and how large she is
WOOD = dict(wood='#5a4632', covered=.42, size=.55, bright=.85)
IRON = dict(stone='#3a1c10', covered=.45, size=.30, colourful=0, bright=.8)
STONE = dict(stone='#3d3a30', covered=.60, size=.55, colourful=.12, bright=.7)


def water(s, sun, light, exposure, clear):
    s.add('Sky', Sky={'clouds': .1})
    s.add('Sun', (0, 30, 0), sun, Light={'kind': 'sun', 'color': [1, .95, .84], 'intensity': light, 'shadows': True, 'size': 60})
    s.add('Sea', (0, SURFACE, 0), Water={'kind': 'sea', 'waves': .22, 'color': [.035, .21, .31], 'clear': clear, 'deep': 52})
    s.add('Finish', Finish={'exposure': exposure, 'contrast': 1.3, 'saturation': .95, 'corners': .35, 'eye': 0})


def wood(s, name, kind, place, turn=(0, 0, 0), size=1, look=WOOD, parent=None, **parts):
    return s.add(name, place, turn, size, parent, Mesh=model(kind, 'driftwood' if 'wood' in look else 'overgrown', **look), **parts)


def weed(s, kind, name='Weed', place=(0, 0, 0), turn=(0, 0, 0), size=1, parent=None, high=0, sway=.25, thin=.6):
    return s.add(name, place, turn, size, parent, Mesh=model(kind, 'weed', high=high, sway=sway, thin=thin), Body={'kind': 'ghost'})


def ship(s):
    home = s.add('Ship', SHIP, LIST, SIZE)
    wood(s, 'Hull', 'hull', (0, 0, 0), parent=home); weed(s, 'hull-weed', 'Weed on the hull', parent=home)
    mast = s.add('Mast', (0, 1.5, 6.4), (-7, 0, 0), parent=home)
    wood(s, 'Broken mast', 'mast', (0, 0, 0), parent=mast); s.add('Ropes', parent=mast, Mesh=model('mast-weed'), Body={'kind': 'ghost'})
    return home


def ground(s, near=()):
    """Silt, full of what fell off the ship."""
    s.add('Shelf', (0, -.9, 28), Terrain={'size': 120, 'height': 2, 'hills': 24, 'rough': .3, 'level': 60, 'seed': 4, 'ground': 'sand', 'grass': [.055, .052, .042]})
    s.add('Deep', (0, -34, -90), Terrain={'size': 250, 'height': 9, 'hills': 36, 'rough': .3, 'level': 0, 'seed': 7, 'ground': 'sand', 'grass': [.045, .045, .04]})
    s.add('Ground', Mesh=model('bed', 'overgrown', stone='#2e2a21', covered=.50, size=.8, colourful=0, bright=.62))
    lost, r = s.add('Lost load'), random.Random(17)
    for name, kind, place, turn, size in (
            ('Timber 1', 'timber', (-2.6, .05, 7.4), (0, 20, 0), .85), ('Timber 2', 'timber-2', (.2, 0, 4.7), (0, 100, 0), .75), ('Timber 3', 'timber', (-1.2, .1, 1.5), (0, 200, 0), 1.1), ('Timber 4', 'timber-2', (3.8, .1, -1.5), (0, 40, 0), 1.2),
            ('Timber 5', 'timber', (-9, .1, 1), (0, 70, 0), 1.2), ('Timber at the broken end', 'timber', (-21, -.2, -17.5), (0, 10, 0), 1.2), *near):
        here = wood(s, name, kind, place, turn, size, {**WOOD, 'heap': True}, lost)
        weed(s, kind + '-weed', parent=here)
    for name, kind, place, turn, size, look in (
            ('Ribs', 'ribs', (5.6, -.1, -3.2), (0, -52, 6), 1.0, WOOD), ('Anchor', 'anchor', (2.75, .85, 4.0), (56, 20, 12), .85, IRON), ('Chain', 'chain', (2.2, .12, 4.6), (0, 100, 0), 1.3, IRON),
            ('Barrel 1', 'barrel', (-4.2, .32, 6.0), (90, 35, 0), 1.1, WOOD), ('Barrel 2', 'barrel', (-3.5, .0, 4.6), (8, 0, -14), 1.1, WOOD), ('Barrel 3', 'barrel', (2.6, .3, 2.4), (84, -60, 0), 1.1, WOOD)):
        wood(s, name, kind, place, turn, size, look, lost)
    for i in range(90):
        a, d = r.uniform(0, math.tau), 13 * r.random() ** .7
        big = r.uniform(.25, .95)
        wood(s, 'Stone %d' % (i + 1), 'rock-' + r.choice('abc'), (d * math.sin(a), floor(d * math.sin(a), 1.5 + d * math.cos(a)) + .02, 1.5 + d * math.cos(a)), (r.uniform(-20, 20), r.uniform(0, 360), r.uniform(-20, 20)), (big * r.uniform(1, 1.8), big * r.uniform(.5, .9), big * r.uniform(.9, 1.5)), STONE, lost)
    for i in range(110):
        a, d = r.uniform(0, math.tau), 11 * r.random() ** .6
        weed(s, 'seagrass', 'Sea grass %d' % (i + 1), (d * math.sin(a), floor(d * math.sin(a), 2 + d * math.cos(a)) - .09, 2 + d * math.cos(a)), (0, r.uniform(0, 360), 0), r.uniform(.6, 1.3), lost, high=.6, sway=.12)


ROCKS = [('a', (6.2, .6, 4.6), (4.6, 2.8, 3.8), 140), ('c', (8.2, 1.6, .5), (5.2, 4.4, 4.6), 20), ('b', (11.5, 2.6, -6), (8, 7, 7), 80), ('a', (17, 3.4, -15), (13, 9, 11), 200), ('c', (26, 4, -24), (17, 13, 14), 40),
         ('b', (-3.7, .0, 8.4), (2.4, 1.3, 2.0), 60), ('c', (-12, .8, 5), (6, 4, 6), 130), ('b', (-26, 3, -10), (14, 10, 12), 10)]


def rocks(s):
    stones = Stones(s)
    for kind, place, big, yaw in ROCKS: stones.put(kind, place, big, yaw, 'Rock', **STONE)
    # Behind the ship the ground ends: a wall that goes down into the dark
    r = random.Random(21)
    for row, (y, z, big) in enumerate(((-3.6, -33.5, 1.0), (-11, -35.5, 1.15), (-19.5, -38, 1.3), (-29, -41, 1.4))):
        for i in range(8):
            stones.put(r.choice('abc'), (-44 + i * 12 + (6 if row % 2 else 0) + r.uniform(-1.5, 1.5), y + r.uniform(-.8, .8), z + r.uniform(-1, 1)), (17 * big, 12 * big, 9 * big), r.uniform(-25, 25), 'Wall', **{**STONE, 'size': .9})
    stones.garden('Near', (-3.6, 8.4), 0, 1.6)
    stones.garden('East', (5.4, 5.6), 40, 2.4)
    stones.garden('Middle', (8, 1), 90, 3, .8)
    forest, r = s.add('Kelp'), random.Random(5)
    for i, (x, z, kind, size) in enumerate(((3.75, 7.2, 'kelp', .62), (5.3, 5.6, 'kelp-2', 1.1), (4.9, 3.2, 'kelp-2', 1.0), (7.4, 3.0, 'kelp', .9), (8.6, 1.4, 'kelp', 1.0), (6.8, -.6, 'kelp-2', 1.2), (10.4, -4, 'kelp', 1.0), (12.4, -5.6, 'kelp', 1.2), (11, -7.5, 'kelp', .9),
                                            (14, -12, 'kelp', 1.3), (16.5, -13.5, 'kelp', 1.5), (18.5, -15, 'kelp', 1.2), (15.6, -16, 'kelp', 1.4), (-6.8, 7.0, 'kelp-2', 1.3), (-7.8, 4.8, 'kelp', .8), (-11.6, 4.6, 'kelp', 1.0), (-13, 6, 'kelp', .9))):
        y = stones.top(x, z)
        weed(s, kind, 'Kelp %d' % (i + 1), (x, max(floor(x, z), y or -9) - .1, z), (0, r.uniform(0, 360), 0), size, forest, high=5 if kind == 'kelp' else 3, sway=.45, thin=1.2)
    for i, (kind, x, z, size, yaw) in enumerate((('fan', 2.75, 8.35, 1.0, 20), ('fan', 3.2, 8.0, .7, -25), ('anemone', 2.35, 8.7, .8, 0), ('staghorn', -.95, 9.3, .55, 70))):
        s.add('Coral on the ground %d' % (i + 1), (x, floor(x, z) - .03, z), (0, yaw, 0), size, stones.corals, Mesh=model(kind, color={'fan': RED, 'leaves': DULL, 'staghorn': DULL}.get(kind)), Body={'kind': 'ghost'})
    return stones


def jar(s, name, place, turn, parent=None, **parts):
    return s.add(name, place, turn, .95, parent, Mesh=model('jar', 'overgrown', stone='#8a4a2c', covered=.42, size=.16, colourful=.2, bright=.9), **parts)


def fish(s, name, place, count, around, size, colors, speed=.35, seed=8, **more):
    s.add(name, place, Swarm={'model': 'fish', 'moves': 'flock', 'count': count, 'around': around, 'scale': size, 'speed': speed, 'differs': .3, 'color': colors[0], 'other': colors[1], 'seed': seed, **more})


RUST, OLIVE, GREY, SILVER = ([.75, .26, .07], [.6, .3, .12]), ([.45, .42, .14], [.35, .36, .16]), ([.35, .4, .44], [.45, .48, .5]), ([.8, .85, .9], [.6, .7, .8])


def shoals(s):
    fish(s, 'Fish at the bow', (-6.4, 3.2, -1.5), 260, 2.2, .20, GREY, .5, 21, shy=.5)
    fish(s, 'Large fish', (-3.9, 2.5, 5.4), 9, 1.3, .55, GREY, .4, 22, shy=.4)
    fish(s, 'Large fish on the right', (4.4, 2.5, 3.6), 7, 1.2, .48, GREY, .4, 23, shy=.4)
    fish(s, 'Small fish over the ground', (1.6, 1.5, -1.5), 300, 1.8, .10, SILVER, .4, 24, shy=.6)
    fish(s, 'Rusty fish', (-2.7, 1.5, 7.9), 60, .8, .085, RUST, .3, 25, shy=.6)


def diver(s, place, turn, air, **parts):
    them = s.add('Diver', place, turn, Mesh=model('diver'), **parts)
    s.add('Their lamp', (.17, -.14, -1.12), parent=them, Light={'kind': 'spot', 'color': [1, .80, .50], 'intensity': 1500, 'range': 16, 'angle': 24, 'air': .5})
    s.add('Glass of the lamp', (.17, -.14, -1.10), size=.085, parent=them, Mesh={'model': 'sphere', 'color': [1, .85, .6], 'glow': 40}, Body={'kind': 'ghost'})
    s.add('Their breath', (0, .1, -.9), parent=them, Particles={**air, 'size': .25, 'amount': 2.5})


def whale(s, place, turn=(0, 0, 0), **parts):
    s.add('Whale', place, turn, Mesh=model('whale', 'swim', [.85, .88, .9], size=14, sweep=.085, beats=.10, waves=.55, begins=.22, up=True), Body={'kind': 'ghost'}, **parts)


def place(clear, exposure):
    s = Scene()
    water(s, (-31, 168, 0), 4, exposure, clear)
    ground(s, (('Broken beam 1', 'splinters', (-1.75, .1, 9.0), (6, 130, -12), .9), ('Broken beam 2', 'splinters', (1.0, -.2, 8.4), (0, 10, 0), .75)))
    stones = rocks(s)
    ship_ = ship(s)
    shoals(s)
    fish(s, 'Shoal at the mast', (-7.5, 10.4, -7), 3000, 4.5, .22, SILVER, 1.2, 26)
    return s, stones, ship_


def camera(s, eye, at, fov=64, far=220):
    d = tuple(at[k] - eye[k] for k in range(3))
    s.add('Camera', eye, (math.degrees(math.atan2(d[1], math.hypot(d[0], d[2]))), math.degrees(math.atan2(-d[0], -d[2])), 0), Camera={'fov': fov, 'far': far})


def photograph():
    s, _, _ = place(38, 1.55)
    jar(s, 'Jar 1', (.5, floor(.5, 7.4) + .16, 7.4), (80, -52, 12)); jar(s, 'Jar 2', (-.9, floor(-.9, 5.9) + .1, 5.9), (74, 140, -20))
    whale(s, (6.1, 9.0, -2.6), (-8, 47, -20))
    diver(s, (2.7, 2.75, 1.4), (4, 66, 0), {'kind': 'bubbles', 'life': 2})
    camera(s, (.1, 1.75, 11.6), (.55, 4.5, 0))
    s.add('Lamp of whoever looks', (-.5, 2.5, 11.5), Light={'kind': 'point', 'color': [1, .84, .64], 'intensity': 60, 'range': 7, 'air': 0})
    s.write('whale')


def game():
    s, stones, ship_ = place(38, 1.55)
    me = s.add('Me', (.1, .35, 13.5), Player={'view': 'first', 'speed': 2.6, 'run': 1.9, 'jump': 2.2})
    s.add('My lamp', (.25, 1.9, .5), parent=me, Light={'kind': 'point', 'color': [1, .82, .6], 'intensity': 6, 'range': 8, 'air': 0})
    camera(s, (.1, 2.05, 13.5), (.55, 4.2, 0), far=90)               # nobody sees farther than this in such water
    s.add('Slate', (1.05, .42, 11.3), (-34, 14, 4), (.42, .56, .03), Mesh={'model': 'cube', 'color': [.05, .07, .08], 'roughness': .6},
          Sign={'near': 3, 'text': 'This ship went down with a load of jars. Five of them are still whole.\nWhere bubbles rise, look closer. One is inside the ship: the way in is at her broken end.\nOne fell over the edge behind her. It is dark down there.\nAnd do not be afraid of the big one. She only comes to look.'})
    s.add('Score', (-.93, .88, 0), Text={'text': '{points} of 5 jars', 'place': 'screen', 'size': 2.6, 'color': [.92, .97, 1]})
    s.add('Music', Sound={'sound': 'calm', 'when': 'start', 'repeat': True, 'reach': 0, 'volume': .4})

    # Five jars: before the ship, inside her, by the ribs, on top of the rock in the east, and far down the wall
    top, ledge = stones.top(8.8, .9), stones.seat(-4.0, -41.5, 7)
    for i, (where, turn, parent) in enumerate((((.5, floor(.5, 7.4) + .16, 7.4), (80, -52, 12), None), ((0, 1.0, 10.5), (80, 20, 0), ship_), ((3.6, floor(3.6, -6.4) + .16, -6.4), (76, 60, 8), None), ((8.8, top + .05, .9), (80, 130, 6), None), ((ledge[0], ledge[1] + .16, ledge[2]), (82, 20, 10), None))):
        jar(s, 'Jar %d' % (i + 1), where, turn, parent, Pickup={})
        s.add('Bubbles at jar %d' % (i + 1), (where[0], where[1] + .2, where[2]), parent=parent, Particles={**AIR, 'size': .2, 'amount': 1.5})
    s.add('Lost lamp', (ledge[0] + .8, ledge[1] + .8, ledge[2] + .3), Light={'kind': 'point', 'color': [1, .8, .55], 'intensity': 14, 'range': 9})

    diver(s, (2.7, 2.75, 1.4), (4, 66, 0), AIR, Body={'kind': 'ghost'})
    # She comes out of the blue behind the ship, passes over whoever stands before it, and turns far out
    whale(s, (9, 10.5, -26), Path={'points': [[0, 0, 0], [-2, -1.5, 12], [-6, -3.6, 25], [-8.6, -4.0, 36], [-8, -2.6, 48], [2, -1.0, 58], [16, 0, 56], [25, .5, 42], [27, 0, 22], [22, -.5, 2], [12, 0, -10]], 'speed': 1.9, 'repeat': 'again'})
    s.add('Shark', (4, -9, -46), size=1.4, Mesh=model('shark', 'swim', [.6, .64, .68]), Harm={'points': 0}, Body={'kind': 'ghost'},
          Path={'points': [[0, 0, 0], [-10, 2, 3], [-20, 3, -2], [-22, 2, -12], [-10, 0, -18], [4, -1, -12]], 'speed': 2.2, 'repeat': 'again'})
    s.add('Manta', (22, 7.5, 4), size=1.2, Mesh=model('manta', 'glide', [.8, .84, .88]), Body={'kind': 'ghost'},
          Path={'points': [[0, 0, 0], [-4, 1, 12], [-16, 1.5, 17], [-30, 1, 14], [-38, 0, 2], [-34, .5, -12], [-20, 1.5, -20], [-5, 1, -13]], 'speed': 1.6, 'repeat': 'again'})
    fish(s, 'Great shoal at the wall', (-2, -6, -48), 20000, 9, .25, SILVER, 1.5, 3)
    s.write('reef')


game()
photograph()
