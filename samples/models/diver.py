"""The diver of samples/reef, and their breath: `python3 diver.py FOLDER` writes diver.glb and bubble.png. Standard library only.

They swim along negative z, 1.9 metres tall without the fins, with a lamp in the right hand, stretched forward. Standing still, for a scene that moves them.
"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shapes import File, Mesh, add, lathe, mul, png, sheet, sub, unit
from corals import bar


def limb(way, sizes, sides=14):
    """A rounded limb through some places, as thick as `sizes` there."""
    n, fine, r = 5, [], []
    for i in range(len(way) - 1):
        for k in range(n):
            t = k / n; e = t * t * (3 - 2 * t)
            fine.append(tuple(way[i][j] + (way[i + 1][j] - way[i][j]) * t for j in range(3))); r.append(sizes[i] + (sizes[i + 1] - sizes[i]) * e)
    fine.append(way[-1]); r.append(sizes[-1])
    a, b = unit(sub(fine[0], fine[1])), unit(sub(fine[-1], fine[-2]))
    fine = [add(fine[0], mul(a, r[0] * k)) for k in (.95, .7)] + fine + [add(fine[-1], mul(b, r[-1] * k)) for k in (.7, .95)]
    return bar(fine, [r[0] * .2, r[0] * .72] + r + [r[-1] * .72, r[-1] * .2], sides)


def flat(m, k):
    """Wider than it is thick."""
    m.p = [(x * k, y, z) for x, y, z in m.p]; return m


def diver():
    suit, gear, tank, fins, skin = (Mesh() for _ in range(5))
    suit.join(flat(limb([(0, .02, -.52), (0, .03, -.40), (0, .02, -.18), (0, 0, .08), (0, -.01, .22)], [.075, .135, .125, .108, .105]), 1.32))
    suit.join(limb([(0, .05, -.60), (0, .07, -.70), (0, .08, -.76)], [.062, .100, .104]))
    for side in (1, -1):
        if side > 0: arm = [(.17, .02, -.42), (.24, -.10, -.66), (.17, -.13, -.93)]
        else: arm = [(-.17, .02, -.42), (-.30, -.12, -.30), (-.27, -.20, -.04)]
        suit.join(limb(arm, [.062, .050, .037], 12)); skin.join(limb([arm[-1], add(arm[-1], (0, -.01, -.09 if side > 0 else .09))], [.036, .030], 10))
        knee = (side * .13, -.10 if side > 0 else .02, .62); foot = (side * .12, .06 if side > 0 else -.06, 1.02)
        suit.join(limb([(side * .085, -.01, .18), knee, foot], [.092, .066, .045], 14))
        # A fin, bent by the water
        rows, bend = [], -.20 if side > 0 else .16
        for k in range(12):
            t = k / 11
            w = .048 + .062 * t ** .8 * (1 - .15 * max(0, t - .85) / .15)
            c = (foot[0], foot[1] - .03 + bend * t * t + .03 * t, foot[2] - .03 + .60 * t)
            rows.append([(c[0] + w * s, c[1] - .012 * (1 - abs(s)), c[2] - .03 * abs(s) ** 3 * t) for s in (-1, -.6, 0, .6, 1)])
        fins.join(sheet(rows)); fins.join(limb([add(foot, (0, -.01, -.09)), add(foot, (0, -.02, .07))], [.050, .054], 10))
    # Mask, bottle, hoses, lamp
    gear.join(limb([(-.065, .055, -.845), (.065, .055, -.845)], [.045, .045], 10)); gear.join(limb([(0, -.03, -.85), (0, -.03, -.89)], [.035, .035], 10))
    tank.join(bar([(0, .22, -.42), (0, .225, -.40), (0, .225, -.36), (0, .22, .14), (0, .22, .19), (0, .22, .20)], [.02, .06, .088, .088, .07, .02], 18))
    gear.join(bar([(0, .22, -.42), (0, .22, -.50)], [.028, .028], 10))
    for side in (1, -1):
        gear.join(bar([(side * a, b, c) for a, b, c in ((.02, .22, -.47), (.12, .20, -.55), (.15, .10, -.70), (.11, -.01, -.82), (.03, -.03, -.87))], [.012] * 5, 8))
    gear.join(flat(limb([(0, .10, -.40), (0, .10, .12)], [.13, .12], 14), 1.15))
    gear.join(bar([(.17, -.14, -.95), (.17, -.14, -1.02), (.17, -.14, -1.03), (.17, -.14, -1.09)], [.028, .030, .050, .054], 14))
    return suit, gear, tank, fins, skin


def bubble(n=96):
    """A bubble of air in water: clear in the middle, a silver rim that is brighter above, and a small light."""
    rows = []
    for y in range(n):
        row = []
        for x in range(n):
            u, v = (x + .5) / n * 2 - 1, 1 - (y + .5) / n * 2
            q = math.hypot(u, v) / .94
            rim, lit = max(0, q - .55) / .45, .62 + .38 * v
            spot = max(0, 1 - math.hypot(u + .3, v - .42) / .2) ** 1.5 + .6 * max(0, 1 - math.hypot(u - .28, v + .5) / .3)
            seen = min(1, .05 + .8 * rim ** 2.2 * lit + spot) * max(0, min(1, (1 - q) * n / 3))
            c = min(1, .55 + .45 * lit + spot)
            row += [round(255 * c * .86), round(255 * min(1, c * .97)), round(255 * c), round(255 * seen)]
        rows.append(row)
    return png(n, n, rows, 4)


def main(folder):
    with open(os.path.join(folder, 'bubble.png'), 'wb') as f: f.write(bubble())
    f = File('Diver')
    for (name, color, rough), mesh in zip((('Suit', '#16181b', .75), ('Gear', '#0d0f11', .5), ('Tank', '#a8801c', .4), ('Fins', '#1c2024', .5), ('Skin', '#8a5a44', .6)), diver()):
        f.material(name, color, rough, two_sided=name == 'Fins'); f.put(name, mesh)
    f.write(os.path.join(folder, 'diver.glb'), stand=False)


if __name__ == '__main__': main(sys.argv[1])
