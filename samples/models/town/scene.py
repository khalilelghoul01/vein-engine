"""Writes the two scenes of the sample `the-letter`: python3 scene.py ../../the-letter

Its models come first: python3 car.py ../../the-letter/assets, and python3 street.py ../../the-letter/assets. The room is that of `living-room`.
"""
import json, math, os, random, shutil, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from street import BEND, START, TURN, END, HALF, KERB, WALK

ROOT = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
R = os.path.join(HERE, '../../living-room/assets/')
EDGE = HALF + KERB + WALK
dice = random.Random(4)
A = '0123456789abcdefghjkmnpqrstvwxyz'


def r(v): return [round(x, 3) + 0 for x in v]


class Scene:
    def __init__(self): self.e = {}

    def add(self, name, at=(0, 0, 0), turn=None, size=None, under=None, **parts):
        id_ = ''.join(dice.choice(A) for _ in range(10))
        t = {'position': r(at)}
        if turn: t['rotation'] = r(turn if isinstance(turn, tuple) else (0, turn, 0))
        if size: t['scale'] = r(size if isinstance(size, tuple) else (size,) * 3)
        d = {'name': name, 'components': {'Transform': t, **parts}}
        if under: d['parent'] = under
        self.e[id_] = d
        return id_

    def write(self, name):
        with open('%s/scenes/%s.scene.json' % (ROOT, name), 'w') as f:
            json.dump({'format': 1, 'entities': dict(sorted(self.e.items()))}, f, indent=2, sort_keys=True)
            f.write('\n')


def model(x, **more): return {'model': 'assets/%s.glb' % x, **more}


LONG = START - TURN
ROUND = BEND * math.pi / 2


def road(s, off):
    """A place on the road: s metres from its beginning, off metres to the right. And the direction to the right."""
    if s <= LONG: p, n = (0.0, START - s), (1.0, 0.0)
    elif s <= LONG + ROUND:
        a = (s - LONG) / BEND
        p, n = (BEND - BEND * math.cos(a), TURN - BEND * math.sin(a)), (math.cos(a), math.sin(a))
    else: p, n = (BEND + s - LONG - ROUND, TURN - BEND), (0.0, 1.0)
    return (p[0] + n[0] * off, p[1] + n[1] * off), n


def facing(n, side): return math.degrees(math.atan2(-n[0] * side, -n[1] * side))


SKY = {'top': [0.17, 0.3, 0.58], 'horizon': [0.86, 0.68, 0.52], 'ground': [0.22, 0.19, 0.17], 'strength': 0.9}


def street():
    s = Scene()
    s.add('Sun', (0, 30, 0), (-23, 58, 0), Light={'kind': 'sun', 'color': [1, 0.8, 0.58], 'intensity': 3.6, 'shadows': True})
    s.add('Evening Sky', Sky=SKY)
    s.add('Haze', Fog={'kind': 'haze'})
    s.add('Land', (36, 0, -8), Terrain={'size': 460, 'height': 34, 'hills': 70, 'level': 92, 'seed': 6, 'grass': [0.13, 0.2, 0.06]})
    s.add('Street', (0, 0.03, 0), Mesh=model('street'))

    deep = {'house-a': 7.5, 'house-b': 7.5, 'house-c': 7.0}
    door = {'house-a': 0.0, 'house-b': -4.5 + 9.0 * 0.5 / 4, 'house-c': 1.6}
    yard = 2.4
    homes = [(1, 30.0, 'house-a'), (1, 42.5, 'house-c'), (1, 54.0, 'house-b'), (1, 18.0, 'house-b'), (1, 66.5, 'house-a'),
             (-1, 12.0, 'house-c'), (-1, 23.0, 'house-a'), (-1, 34.5, 'house-b'), (-1, 46.0, 'house-c'), (-1, 57.0, 'house-a'), (-1, 69.0, 'house-b'),
             (-1, 82.0, 'house-c'), (-1, 93.5, 'house-a'), (-1, 107.0, 'house-b'), (-1, 125.0, 'house-c'), (-1, 137.0, 'house-a'), (-1, 149.5, 'house-b'),
             (1, 133.0, 'house-b'), (1, 146.0, 'house-a')]
    gates, home = [], None
    for count, (side, at, kind) in enumerate(homes, 1):
        p, n = road(at, side * (EDGE + yard + deep[kind] / 2))
        a = facing(n, side)
        name = 'Home' if count == 1 else 'House %d' % count
        s.add(name, (p[0], 0, p[1]), a, Mesh=model(kind))
        k, d, front = math.radians(a), door[kind], deep[kind] / 2
        # The path to its door.
        x, z = p[0] + math.cos(k) * d + math.sin(k) * (front + 1.6), p[1] - math.sin(k) * d + math.cos(k) * (front + 1.6)
        s.add('Path %d' % count, (x, 0.05, z), a, (1.3, 0.12, 1.75), Mesh={'color': [0.42, 0.39, 0.35], 'roughness': 0.95})
        gates.append((x, z))
        if count == 1: home = (p, front)
    # Low walls in front of the gardens, with a gap at every path.
    count = 0
    for side, first, last in ((1, 13.0, 72.0), (-1, 7.0, 154.0), (1, 127.0, 152.0)):
        q = first
        while q + 3.0 <= last:
            p, n = road(q + 1.5, side * (EDGE + 0.22))
            # On the outside of the bend a piece covers less of the way along the middle.
            grow = 1 - side * (EDGE + 0.22) / BEND if LONG < q + 1.5 < LONG + ROUND else 1
            if all(math.hypot(p[0] - g[0], p[1] - g[1]) > 2.7 for g in gates):
                count += 1
                s.add('Garden Wall %d' % count, (p[0], 0, p[1]), facing(n, side), Mesh=model('garden-wall'))
            q += 3.0 / grow
    for k, (at, side) in enumerate([(14, -1), (37, 1), (60, -1), (84, 1), (108, -1), (130, 1), (153, -1)], 1):
        p, n = road(at, side * (HALF + KERB + 0.45))
        s.add('Street Lamp %d' % k, (p[0], 0.15, p[1]), Mesh=model('street-lamp'))
        s.add('Lamp Light %d' % k, (p[0], 3.95, p[1]), Light={'kind': 'point', 'color': [1, 0.74, 0.42], 'intensity': 5, 'range': 9, 'shadows': False})
    for k, (at, side) in enumerate([(5, 1), (26, -1), (49, 1), (72, -1), (92, 1), (102, 1), (119, -1), (142, 1)], 1):
        p, n = road(at, side * (EDGE + 1.6))
        s.add('Street Tree %d' % k, (p[0], 0, p[1]), Scatter={'model': 'oak' if k % 2 else 'birch', 'count': 1, 'around': 0.3, 'scale': 0.62, 'differs': 0.15, 'seed': k + 3, 'solid': True, 'clear': 0, 'wind': 0.3})
    s.add('Lawns', (36, 0, -8), Scatter={'model': 'grass', 'count': 150000, 'around': 80, 'scale': 0.8, 'clear': 0.1, 'seed': 2, 'on': 'Land'})
    s.add('Old Trees', (36, 0, -8), Scatter={'model': 'oak birch', 'count': 420, 'around': 170, 'apart': 6, 'clear': 9, 'clumps': 0.35, 'seed': 5, 'on': 'Land', 'solid': False})
    s.add('Bushes', (36, 0, -8), Scatter={'model': 'bush', 'count': 240, 'around': 85, 'apart': 2, 'clear': 0.8, 'clumps': 0.5, 'seed': 7, 'on': 'Land'})

    car = s.add('Car', (2.35, 0.03, 4.6), Mesh=model('car'), Body={'kind': 'falling', 'mass': 1050}, Vehicle={'fast': 95, 'pull': 8, 'grip': 0.8})
    for name, x, z in (('Front Wheel Left', -0.755, -1.27), ('Front Wheel Right', 0.755, -1.27), ('Back Wheel Left', -0.755, 1.27), ('Back Wheel Right', 0.755, 1.27)):
        s.add(name, (x, 0.33, z), under=car, Mesh=model('wheel'))

    p, front = home
    s.add('Front Door', (p[0] - front - 0.42, 1.45, p[1]), None, (0.7, 2.3, 1.1), Passage={'scene': 'scenes/living-room', 'arrive': 'Hall', 'seconds': 0.9})
    s.add('Door Mat', (p[0] - front - 2.0, 0.14, p[1]), 90)
    s.add('You', (5.15, 0.2, 21.4), (0, 14, 0), Player={'view': 'first', 'speed': 3.2, 'run': 6.0})
    note = '\n'.join(['Somebody at the end of the street waits for a letter.', 'It still lies in the living room. Bring it to the red post box.', 'The car is yours. Do not scratch it.'])
    s.add('Note', (5.4, 1.2, 20.2), Sign={'text': note, 'near': 3.0})

    s.add('Evening Air', Sound={'sound': 'wind', 'volume': 0.22, 'reach': 0, 'repeat': True})
    q, n = road(LONG + ROUND + (END - BEND) + 8.9, 0)
    s.add('Post Box', (q[0], 0.15, q[1]), -90, Mesh=model('post-box'))
    s.add('Drop Here', (q[0] - 3.2, 1.0, q[1]), None, (5.0, 2.0, 7.0), Mesh={'visible': False}, Goal={'points': 1})
    s.write('street')


def inside():
    s = Scene()
    with open(R + '../scenes/living-room.scene.json') as f: d = json.load(f)['entities']
    for e in d.values():
        c = e['components']
        if e['name'] in ('Cube', 'Camera', 'Dusk Light', 'Evening Sky'): continue
        t = c.pop('Transform')
        s.add(e['name'], t.get('position', (0, 0, 0)), tuple(t['rotation']) if 'rotation' in t else None, None, **c)
    s.add('Evening Sky', Sky=SKY)
    s.add('Sun', (0, 6, 0), (-20, 158, 0), Light={'kind': 'sun', 'color': [1, 0.78, 0.54], 'intensity': 3.0, 'shadows': True})
    wall = {'color': [0.81, 0.75, 0.65], 'roughness': 0.95}
    white = {'color': [0.9, 0.86, 0.8], 'roughness': 0.5}
    s.add('Right Wall', (2.67, 1.25, 0), None, (0.14, 2.7, 4.7), Mesh=wall)
    s.add('Front Wall Left', (-0.72, 1.25, 2.27), None, (3.9, 2.7, 0.14), Mesh=wall)
    s.add('Front Wall Right', (2.36, 1.25, 2.27), None, (0.5, 2.7, 0.14), Mesh=wall)
    s.add('Over the Door', (1.67, 2.35, 2.27), None, (0.9, 0.5, 0.14), Mesh=wall)
    s.add('Ceiling', (0, 2.66, 0), None, (5.5, 0.12, 4.8), Mesh={'color': [0.92, 0.9, 0.86], 'roughness': 0.95})
    s.add('Door', (1.67, 1.05, 2.28), None, (0.88, 2.1, 0.05), Mesh=white)
    for y, h in ((0.5, 0.62), (1.45, 0.95)):
        for x in (-0.19, 0.19): s.add('Door Panel', (1.67 + x, y, 2.25), None, (0.28, h, 0.02), Mesh=white)
    for x in (1.19, 2.15): s.add('Door Frame', (x, 1.07, 2.21), None, (0.09, 2.14, 0.05), Mesh=white)
    s.add('Door Frame Top', (1.67, 2.17, 2.21), None, (1.05, 0.09, 0.05), Mesh=white)
    s.add('Door Handle', (1.33, 1.02, 2.2), None, (0.12, 0.022, 0.03), Mesh={'color': [0.7, 0.55, 0.27], 'metallic': 1, 'roughness': 0.3})
    s.add('Way Out', (1.67, 1.05, 2.05), None, (0.8, 2.0, 0.34), Passage={'scene': 'scenes/street', 'arrive': 'Door Mat', 'seconds': 0.9})
    s.add('Hall', (1.67, 0.02, 1.25), (0, 18, 0))
    s.add('Quiet Music', Sound={'sound': 'calm', 'volume': 0.35, 'reach': 0, 'repeat': True})
    # It lies in the middle of the table: what is around it is as wide as an arm reaches.
    letter = s.add('Letter', (-0.12, 0.56, -0.42), (0, 24, 0), (1.5, 0.5, 1.2), Mesh={'visible': False}, Pickup={'points': 1})
    s.add('Envelope', (0, -0.2, 0), None, (1 / 1.5, 1 / 0.5, 1 / 1.2), under=letter, Mesh=model('letter'))
    s.add('You', (1.67, 0.02, 1.25), (0, 18, 0), Player={'view': 'first', 'speed': 2.4, 'run': 4.0})
    s.write('living-room')


os.makedirs(ROOT + '/scenes', exist_ok=True)
os.makedirs(ROOT + '/assets', exist_ok=True)
for name in os.listdir(R):
    if name.endswith('.glb'): shutil.copy(R + name, ROOT + '/assets/')
with open(ROOT + '/project.json', 'w') as f: json.dump({'format': 1, 'main_scene': 'scenes/street', 'name': 'The Letter'}, f, indent=2)
street()
inside()
