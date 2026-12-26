#!/usr/bin/env python3
"""Makes the furniture of the sample living room: python3 make.py [FOLDER]

Every piece is one .glb in metres, standing on y = 0 and centred in x and z. Fronts look along +z.
The room is open towards +z, its floor is at y = 0.
"""
import math, os, random, sys
from shapes import *


# Materials

def grain(seed, dark, light, w=256, h=512, rings=9.0):
    """Wood that repeats: long fibres along v, slow waves across."""
    slow, fine, spots = Noise(3, 2, seed), Noise(w // 3, 5, seed + 1), Noise(24, 3, seed + 2)
    a, b = [[int(c[i:i + 2], 16) for i in (1, 3, 5)] for c in (dark, light)]

    def tone(u, v):
        t = slow.at(u, v) * 2 + spots.at(u, v) * 0.18
        ring = 0.5 + 0.5 * math.sin(2 * math.pi * t * rings / 3)
        return min(max(0.30 + 0.34 * ring + 0.36 * (fine.at(u, v) - 0.5) + 0.22 * spots.at(u, v), 0), 1)
    return tone, lambda u, v: [x + (y - x) * tone(u, v) for x, y in zip(a, b)]


PICTURES = {}


def once(name, make):
    if name not in PICTURES: PICTURES[name] = make()
    return PICTURES[name]


def wood(f, name, kind='oak', rough=0.5):
    dark, light, seed = {'oak': ('#a87a4c', '#d9b287', 3), 'walnut': ('#4f3323', '#8a6044', 8)}[kind]
    tone, color = grain(seed, dark, light)
    return f.material(name, rough=rough, picture=once(kind, lambda: paint(256, 512, color)), size=(0.5, 1.0))


def weave(kind='plain', n=128, threads=16):
    """Heights of woven cloth."""
    loose = Noise(threads, threads, 5)

    def height(u, v):
        x, y = u * threads, v * threads
        over = (int(x) + int(y)) % 2 == 0
        a, b = abs(math.sin(math.pi * x)), abs(math.sin(math.pi * y))
        return (0.55 + 0.45 * a if over else 0.55 * a) * 0.5 + (0.55 * b if over else 0.55 + 0.45 * b) * 0.5 + 0.25 * loose.at(u, v)
    return height


def cloth(f, name, color, rough=0.95, size=0.06, bump=0.55):
    height = weave()
    mottle = Noise(4, 4, 12)
    picture = once('cloth', lambda: paint(128, 128, lambda u, v: [min(255, 178 + 62 * height(u, v) + 10 * mottle.at(u, v))] * 3))
    return f.material(name, color, rough, picture=picture, bump=once('cloth bump', lambda: bumps(128, 128, height, 1.6)), size=size, bump_scale=bump)


def cushion(w, h, d, r=0.05, soft=0.02):
    return box(w, h, d, r, steps=5, soft=soft, cells=12)


# Furniture

def seat(f, width, places, arm=0.15):
    """What the sofa and the armchair share. Inside width is width - 2 * arm."""
    main, legs = cloth(f, 'cloth', '#b7ab98'), wood(f, 'legs', 'walnut', 0.45)
    depth, floor = 0.92, 0.15
    inside = width - 2 * arm
    f.put(main, box(width - 0.03, 0.15, depth - 0.06, 0.025, 4).move(y=floor))
    for s in (-1, 1):
        f.put(main, cushion(arm, 0.45, depth, 0.055, 0.008).move(s * (width - arm) / 2, floor + 0.005))
    f.put(main, cushion(inside + 0.02, 0.60, 0.17, 0.06, 0.006).turn('x', -7).move(0, floor + 0.06, -depth / 2 + 0.105))
    each = inside / places
    for i in range(places):
        x = -inside / 2 + each * (i + 0.5)
        f.put(main, cushion(each - 0.008, 0.165, 0.735, 0.05, 0.022).move(x, floor + 0.145, depth / 2 - 0.735 / 2 + 0.012))
        f.put(main, cushion(each - 0.014, 0.44, 0.17, 0.07, 0.035).turn('x', -13).move(x, floor + 0.30, -0.175))
    for x in (-1, 1):
        for z in (-1, 1):
            f.put(legs, leg(x * (width / 2 - 0.11), z * (depth / 2 - 0.11), 0, floor + 0.01, 0.021, 0.013, x * 0.025, z * 0.025))
    return main


def pillow(size, thick):
    """A thrown pillow: thin at the edge, drawn in between its corners. Lies flat."""
    m, n = Mesh(), 20
    for side in (1, -1):
        rows = []
        for i in range(n + 1):
            row = []
            for j in range(n + 1):
                a, b = 2 * i / n - 1, 2 * j / n - 1
                x = a * (1 - 0.07 * (1 - b * b)); z = b * (1 - 0.07 * (1 - a * a))
                y = side * thick / 2 * (max(0, (1 - a ** 4)) * max(0, (1 - b ** 4))) ** 0.55
                row.append(m.point((x * size / 2, y, z * size / 2), (0, side, 0), (x * size / 2, z * size / 2)))
            rows.append(row)
        m.grid(rows)
    return m.smooth()


def sofa():
    f = File('sofa')
    seat(f, 2.10, 3, 0.16)
    warm, light = cloth(f, 'warm pillow', '#b8694a', size=0.045), cloth(f, 'light pillow', '#e6dccb', size=0.045)
    f.put(warm, pillow(0.46, 0.17).turn('x', 72).turn('y', 14).move(-0.68, 0.67, 0.0))
    f.put(light, pillow(0.42, 0.16).turn('x', 70).turn('y', -12).move(0.70, 0.65, 0.0))
    return f


def armchair():
    f = File('armchair')
    cover, wooden = cloth(f, 'cloth', '#7d8b78'), wood(f, 'frame', 'oak', 0.45)
    w, d = 0.72, 0.78
    # Two side frames of round oak: front leg, arm, back leg.
    for s in (-1, 1):
        x = s * (w / 2 - 0.02)
        f.put(wooden, leg(x, d / 2 - 0.10, 0, 0.565, 0.019, 0.013, 0, 0.03), leg(x, -d / 2 + 0.17, 0, 0.575, 0.019, 0.013, 0, -0.10))
        arm = box(0.066, 0.026, 0.66, 0.012, 4, cells=10).bend(lambda p: (p[0] * (1 - 0.25 * (p[2] / 0.33) ** 2), p[1] + 0.014 * (1 - (p[2] / 0.33) ** 2) + 0.02 * p[2], p[2]))
        f.put(wooden, grain_along(arm, 2).move(x, 0.557, 0.02))
        f.put(wooden, tube([(x, 0.30, d / 2 - 0.075), (x, 0.265, -d / 2 + 0.14)], 0.014))
    for z, y in ((d / 2 - 0.09, 0.285), (-d / 2 + 0.16, 0.25)):
        f.put(wooden, tube([(-w / 2 + 0.02, y, z), (w / 2 - 0.02, y, z)], 0.015))
    f.put(cover, cushion(w - 0.10, 0.15, 0.62, 0.055, 0.022).turn('x', -4).move(0, 0.30, 0.055))
    f.put(cover, cushion(w - 0.10, 0.60, 0.14, 0.06, 0.028).turn('x', -17).move(0, 0.375, -0.175))
    f.put(wooden, tube([(-w / 2 + 0.05, 0.60, -0.315), (w / 2 - 0.05, 0.60, -0.315)], 0.013))
    return f


def coffee_table():
    f = File('coffee-table')
    top, dark = wood(f, 'oak', 'oak', 0.4), wood(f, 'walnut', 'walnut', 0.45)
    w, d, h = 1.10, 0.60, 0.40
    # A top with half-round ends.
    f.put(top, slab(w, d, 0.028, 0.10).move(y=h - 0.028))
    f.put(top, slab(w - 0.24, d - 0.18, 0.016, 0.07).move(y=0.15))
    for x in (-1, 1):
        for z in (-1, 1): f.put(dark, leg(x * (w / 2 - 0.13), z * (d / 2 - 0.11), 0, h - 0.026, 0.021, 0.013, x * 0.045, z * 0.03))
    pages, red, blue = f.material('paper', '#ece4d4', 0.9), f.material('red cover', '#a4533b', 0.6), f.material('grey cover', '#59646a', 0.6)
    f.put(red, *book(0.27, 0.020, 0.20, pages, f, 0.22, 0.004, h, 8))
    f.put(blue, *book(0.24, 0.026, 0.17, pages, f, 0.215, 0.0, h + 0.020, -5))
    bowl = f.material('bowl', '#ded5c5', 0.35)
    f.put(bowl, lathe(rounded([(0, 0), (0.045, 0), (0.05, 0.008), (0.115, 0.06), (0.112, 0.064), (0.045, 0.016), (0, 0.014)], 0.006), 56).move(-0.24, h, 0.02))
    return f


def slab(w, d, h, r, edge=0.007, steps=10):
    """A flat board lying in x and z with round corners of radius r and softened edges."""
    ring = []
    for k, (sx, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        for i in range(steps + 1):
            a = math.pi / 2 * (k + i / steps)
            ring.append((sx * (w / 2 - r), sz * (d / 2 - r), math.cos(a), math.sin(a)))
    ring.append(ring[0])
    m, rows, length = Mesh(), [], [0.0]
    for a, b in zip(ring, ring[1:]): length.append(length[-1] + math.hypot(a[0] + r * a[2] - b[0] - r * b[2], a[1] + r * a[3] - b[1] - r * b[3]))
    e = min(edge, h / 2 - 1e-4)
    profile = [(math.sin(t), -math.cos(t), e - e * math.cos(t)) for t in (math.pi / 2 * i / 4 for i in range(5))]
    profile += [(math.cos(t), math.sin(t), h - e + e * math.sin(t)) for t in (math.pi / 2 * i / 4 for i in range(5))]
    for out, up, y in profile:
        rows.append([m.point((x + (r - e + e * out) * c, y, z + (r - e + e * out) * s), (out * c, up, out * s), (y, l)) for (x, z, c, s), l in zip(ring, length)])
    m.grid(rows)
    for row, up in ((rows[0], -1.0), (rows[-1], 1.0)):
        rim = [m.point(m.p[i], (0.0, up, 0.0), (m.p[i][2], m.p[i][0])) for i in row]
        middle = m.point((0.0, m.p[row[0]][1], 0.0), (0.0, up, 0.0), (0.0, 0.0))
        for a, b in zip(rim, rim[1:]): m.tri(middle, a, b)
    return m


def book(w, h, d, pages, f, x, z, y, angle):
    """A book lying flat, its back to the left. The pages go to their own material."""
    place = lambda m: m.turn('y', angle).move(x, y, z)
    c = 0.0025
    f.put(pages, place(box(w - 0.008, h - 2 * c, d - 0.010, 0.001, 1).move(0.001, c)))
    return [place(box(w, c, d, 0.001, 1)), place(box(w, c, d, 0.001, 1).move(y=h - c)), place(box(0.004, h, d, 0.0018, 2).move(-w / 2 + 0.002))]


def side_table():
    f = File('side-table')
    top, dark = wood(f, 'walnut', 'walnut', 0.4), f.material('black metal', '#2b2a29', 0.45, 0.9)
    f.put(top, lathe(rounded([(0, 0.522), (0.215, 0.522), (0.225, 0.532), (0.225, 0.55), (0, 0.55)], 0.007), 72))
    flat_top(f.parts[top][0], 0.549)
    f.put(dark, lathe(rounded([(0, 0), (0.145, 0), (0.145, 0.012), (0.02, 0.016), (0.0125, 0.03), (0.0125, 0.50), (0.05, 0.522), (0, 0.522)], 0.006), 56))
    return f


def flat_top(m, y):
    """Straight wood on the round top, instead of wood turned around the middle."""
    m.uv = [(p[0], p[2]) if abs(n[1]) > 0.9 else uv for p, n, uv in zip(m.p, m.n, m.uv)]


def floor_lamp():
    f = File('floor-lamp')
    threads = Noise(128, 40, 3)

    def inside_light(u, v):
        # Brightest at the height of the bulb, with the threads of the linen in front of it.
        k = 0.42 + 0.58 * math.exp(-((v - 0.56) / 0.30) ** 2)
        k *= 0.93 + 0.14 * (threads.at(u, v) - 0.5) + 0.05 * (threads.at(v, u) - 0.5)
        return (255 * k ** 0.45, 255 * k ** 0.55, 255 * k ** 0.75)
    wooden, brass = wood(f, 'oak', 'oak', 0.45), f.material('brass', '#c9a35c', 0.32, 1.0)
    shade = f.material('shade', '#f3e4cb', 0.9, glow='#ffc98a', strength=3.2, two_sided=True,
                       glow_map=paint(128, 128, inside_light))
    bulb = f.material('bulb', '#fff2dc', 0.6, glow='#ffd9a3', strength=14.0)
    low, high = 1.26, 1.56
    # Three legs that meet under the shade.
    for k in range(3):
        a = 2 * math.pi * k / 3 + math.pi / 2
        c, s = math.cos(a), math.sin(a)
        f.put(wooden, leg(0.028 * c, 0.028 * s, 0, 1.16, 0.0135, 0.0105, 0.235 * c, 0.235 * s))
    f.put(brass, lathe(rounded([(0, 1.12), (0.044, 1.12), (0.048, 1.13), (0.048, 1.165), (0.02, 1.175), (0.011, 1.18), (0.011, 1.30), (0.019, 1.305), (0.019, 1.345), (0, 1.345)], 0.004), 40))
    f.put(brass, tube([(0.115 * math.cos(t), 0.60, 0.115 * math.sin(t)) for t in (2 * math.pi * i / 48 for i in range(50))], 0.004, 10))
    f.put(bulb, lathe([(0, 1.34)] + [(0.042 * math.sin(t), 1.395 - 0.045 * math.cos(t)) for t in (math.pi * i / 12 for i in range(2, 12))] + [(0, 1.44)], 24, 60))
    r0, r1, t = 0.235, 0.165, 0.0022
    cover = lathe(rounded([(r0 - t, low), (r0, low), (r1, high), (r1 - t, high), (r0 - t, low)], 0.0005, 2), 72)
    cover.uv = [(4 * u / (2 * math.pi * r0), (high - p[1]) / (high - low)) for (u, _), p in zip(cover.uv, cover.p)]
    f.put(shade, cover)
    for r, y in ((r0, low + 0.002), (r1, high - 0.002)):
        f.put(brass, tube([(r * math.cos(t), y, r * math.sin(t)) for t in (2 * math.pi * i / 72 for i in range(74))], 0.0032, 8))
    for k in range(3):
        a = 2 * math.pi * k / 3
        f.put(brass, tube([(0.01 * math.cos(a), 1.303, 0.01 * math.sin(a)), (0.222 * math.cos(a), 1.303, 0.222 * math.sin(a))], 0.0022, 8))
    return f


def bookshelf():
    f = File('bookshelf')
    frame, back = wood(f, 'oak', 'oak', 0.45), wood(f, 'back', 'oak', 0.6)
    w, h, d, t = 0.90, 1.86, 0.30, 0.024
    foot = 0.09
    side = lambda: box(t, h - foot, d, 0.004, 3)
    for s in (-1, 1): f.put(frame, side().move(s * (w - t) / 2, foot))
    levels = [foot + 0.0, 0.455, 0.80, 1.135, 1.455, h - t]
    for y in levels:
        board = box(w - 2 * t + 0.002, t, d - 0.006, 0.003, 3)
        grain_along(board, 0).uv = [(u, v + y * 1.7) for u, v in grain_along(board, 0).uv]
        f.put(frame, board.move(y=y))
    f.put(back, box(w - 0.01, h - foot - 0.01, 0.008, 0.001, 1).move(0, foot + 0.005, -d / 2 + 0.005))
    for x in (-1, 1):
        for z in (-1, 1): f.put(frame, leg(x * (w / 2 - 0.05), z * (d / 2 - 0.045), 0, foot + 0.004, 0.018, 0.013, x * 0.012, z * 0.008))

    pages = f.material('paper', '#e9e0cf', 0.9)
    tones = ['#8f3f2e', '#c98a4b', '#e3d5b8', '#5f7263', '#33464f', '#b9b2a4', '#6d4a3a', '#d8a48f', '#8c96a0', '#a9653f']
    covers = [f.material('book %d' % (i + 1), c, 0.68) for i, c in enumerate(tones)]
    dice, last = random.Random(21), None
    front = d / 2 - 0.035

    def standing(x, y, wide, tall, deep, lean=0.0):
        nonlocal last
        color = dice.choice([c for c in covers if c != last]); last = color
        c, z = 0.0028, front - dice.uniform(0, 0.012) - deep / 2
        place = lambda m: m.turn('z', lean).move(x + wide / 2, y, z)
        # The back of the book is a little round and looks out of the shelf.
        spine = box(wide, tall, 0.012, 0.0045, 2).move(0, 0, deep / 2 - 0.006)
        f.put(color, place(spine), *[place(box(c, tall, deep - 0.004, 0.001, 1).move(s * (wide - c) / 2, 0, -0.002)) for s in (-1, 1)])
        f.put(pages, place(box(wide - 2 * c + 0.0004, tall - 0.007, deep - 0.012, 0.0005, 1).move(0, 0.0035, -0.004)))

    def row(y, x0, x1, tallest, lean_last=False):
        x = x0
        while True:
            wide, tall = dice.uniform(0.018, 0.043), tallest * dice.uniform(0.74, 0.97)
            if x + wide > x1: break
            standing(x, y, wide, tall, min(0.225, tall * dice.uniform(0.68, 0.76)))
            x += wide + 0.0012
        if lean_last:
            tall = tallest * 0.86
            a = 13.0
            standing(x + tall * math.sin(math.radians(a)) + 0.001, y + 0.0, 0.026, tall, 0.17, a)
        return x

    def pile(x, y, sizes, turn=0):
        nonlocal last
        for w1, h1, d1 in sizes:
            color = dice.choice([c for c in covers if c != last]); last = color
            place = dice.uniform(-6, 6) + turn
            f.put(color, *book(w1, h1, d1, pages, f, x, front - d1 / 2 - 0.01, y, place))
            y += h1
        return y
    left, right = -w / 2 + t + 0.004, w / 2 - t - 0.004
    top = lambda i: levels[i] + t
    clay, white, green = f.material('clay', '#b9714f', 0.75), f.material('white glaze', '#eee9df', 0.25), f.material('green glaze', '#5d7a6b', 0.3)

    def vase(r, high):
        """A round belly, a short neck and a lip that opens a little."""
        outside = []
        for i in range(29):
            t = i / 28
            belly = 0.46 + 0.54 * math.sin(math.pi * min(t / 0.80, 1.0)) ** 1.15
            outside.append((r * (belly - 0.10 * max(0.0, 1 - abs(t - 0.86) / 0.14)), high * t))
        lip = outside[-1][0]
        return lathe([(0, 0)] + outside + [(lip - r * 0.03, high + 0.0015), (lip - r * 0.08, high), (lip - r * 0.16, high * 0.88), (0, high * 0.84)], 48, 50)
    row(top(0), left, right - 0.005, 0.315)
    x = row(top(1), left, 0.06, 0.29, True)
    f.put(white, vase(0.075, 0.20).move(0.27, top(1), 0.01))
    row(top(2), -0.10, right, 0.285)
    y = pile(-0.265, top(2), [(0.25, 0.034, 0.19), (0.23, 0.026, 0.17), (0.21, 0.030, 0.155)])
    f.put(clay, lathe(rounded([(0, 0), (0.035, 0), (0.062, 0.05), (0.058, 0.052), (0.03, 0.01), (0, 0.008)], 0.01), 40).move(-0.265, y, 0.03))
    row(top(3), left, 0.12, 0.27, True)
    y = pile(0.295, top(3), [(0.22, 0.03, 0.17), (0.20, 0.024, 0.155)], 4)
    f.put(green, vase(0.05, 0.13).move(0.295, y, 0.03))
    row(top(4), 0.02, right, 0.27)
    f.put(clay, vase(0.085, 0.25).move(-0.27, top(4), 0.0))
    f.put(white, lathe(rounded([(0, 0), (0.036, 0), (0.04, 0.09), (0.036, 0.09), (0.033, 0.008), (0, 0.008)], 0.004), 40).move(-0.11, top(4), 0.05))
    return f


def rug():
    f = File('rug')
    w, d, h = 2.30, 1.60, 0.012
    knots = Noise(110, 77, 4)
    fine, slow = Noise(256, 178, 9), Noise(23, 16, 41)
    base, line, warm = (222, 211, 192), (122, 104, 88), (186, 122, 92)

    def color(u, v):
        # A calm pattern: a wide border and long diamonds, drawn as if by hand.
        x, y = (u - 0.5) * w, (v - 0.5) * d
        wave = (slow.at(u, v) - 0.5) * 0.014 + (knots.at(u, v) - 0.5) * 0.003
        edge = min(w / 2 - abs(x), d / 2 - abs(y)) + wave
        c = base
        if 0.085 < edge < 0.100 or 0.125 < edge < 0.131: c = line
        if edge > 0.17:
            k = 2 * abs((x / 0.392 + 0.5) % 1 - 0.5) + 2 * abs((y / 0.42 + 0.5) % 1 - 0.5)
            k += wave * 3
            if abs(k - 1) < 0.030: c = line
            elif k < 0.22: c = warm
        s = 0.90 + 0.10 * knots.at(u, v) + 0.13 * (fine.at(u, v) - 0.5)
        return [q * s for q in c]
    pile = Noise(200, 139, 33)
    m = f.material('wool', rough=1.0, picture=paint(768, 534, color), bump=bumps(384, 267, lambda u, v: pile.at(u, v), 0.35), size=(w, d))
    top = slab(w, d, h, 0.03, 0.005)
    top.uv = [(p[0] + w / 2, p[2] + d / 2) for p in top.p]
    f.put(m, top)
    fringe = f.material('fringe', '#d8ccb6', 1.0)
    dice = random.Random(2)
    n = 92
    for s in (-1, 1):
        for i in range(n):
            z = -d / 2 + 0.03 + (d - 0.06) * i / (n - 1)
            a, b = dice.uniform(-0.007, 0.007), dice.uniform(0.045, 0.06)
            f.put(fringe, tube([(s * (w / 2 - 0.004), 0.006, z), (s * (w / 2 + b * 0.5), 0.0042, z + a * 0.4), (s * (w / 2 + b), 0.0032, z + a)], lambda t: 0.0036 - 0.001 * t, 6))
    low = min(p[1] for p in f.parts[fringe][0].p)
    f.parts[fringe][0].move(y=-low)
    return f


def leaf_mesh(length, width, bend, fold=0.25, n=14):
    """A long leaf that starts at the origin, goes up and falls over towards +x."""
    rows = []
    for i in range(n + 1):
        t = i / n
        # Rubber tree: widest below the middle, with a small tip.
        half = width / 2 * (math.sin(math.pi * min(t ** 0.80, 1.0)) ** 0.75) * (1 - 0.12 * t) + 0.0006
        a = math.pi / 2 - bend * t
        x = sum(math.cos(math.pi / 2 - bend * (k + 0.5) / n) for k in range(i)) * length / n
        y = sum(math.sin(math.pi / 2 - bend * (k + 0.5) / n) for k in range(i)) * length / n
        up = (-math.sin(a), math.cos(a))
        rows.append([(x + up[0] * abs(s) ** 1.4 * half * fold, y + up[1] * abs(s) ** 1.4 * half * fold, s * half) for s in (-1, -0.72, -0.4, -0.12, 0, 0.12, 0.4, 0.72, 1)])
    return sheet(rows)


def plant():
    f = File('plant')
    pot = f.material('pot', '#d9cfbf', 0.55)
    soil = f.material('soil', '#3b2c22', 1.0)
    bark = f.material('bark', '#6b5a41', 0.9)

    def color(u, v):
        middle = abs(u - 0.5) * 2
        vein = abs(((v * 11 + middle * 2.6) % 1) - 0.5) * 2
        k = 0.82 + 0.10 * middle + (0.10 if vein > 0.90 else 0)
        if middle < 0.045: return (150, 172, 104)
        return (62 * k, 98 * k, 58 * k)
    m = f.material('leaf', rough=0.42, picture=paint(96, 256, color), two_sided=True)
    f.put(pot, lathe(rounded([(0, 0), (0.115, 0), (0.128, 0.012), (0.168, 0.285), (0.168, 0.30), (0.152, 0.30), (0.148, 0.255), (0, 0.255)], 0.009, 5), 64))
    f.put(soil, lathe([(0.1495, 0.262), (0.11, 0.268), (0.05, 0.274), (0, 0.272)], 40, 70))
    dice = random.Random(14)
    for k, (lean, high, turn) in enumerate(((5, 0.88, 20), (15, 0.66, 150), (13, 0.52, 262))):
        path = []
        n = 12
        for i in range(n + 1):
            t = i / n
            off = math.sin(math.radians(lean)) * high * (t ** 1.4) + 0.035 * (1 if k else 0)
            path.append((off * math.cos(math.radians(turn)) + 0.012 * math.sin(t * 5 + k), 0.255 + high * t, off * math.sin(math.radians(turn)) + 0.010 * math.cos(t * 4 + k)))
        f.put(bark, tube(path, lambda t: 0.0105 - 0.0055 * t, 10))
        leaves = int(high * 21)
        for j in range(leaves):
            t = 0.24 + 0.76 * j / (leaves - 1)
            i = min(int(t * n), n - 1)
            p = add(path[i], mul(sub(path[i + 1], path[i]), t * n - i))
            size = (0.25 - 0.10 * abs(t - 0.5)) * dice.uniform(0.86, 1.08)
            open_ = 62 - 46 * t ** 2 + dice.uniform(-7, 7)
            around = j * 137.5 + k * 60 + dice.uniform(-12, 12)
            stem = 0.045
            one = leaf_mesh(size, size * 0.46, 0.75 + 0.35 * (1 - t) + dice.uniform(-0.1, 0.15)).move(y=stem)
            stalk = tube([(0, 0, 0), (0, stem * 0.5, 0), (0, stem + 0.004, 0)], 0.0026, 6)
            for g, part in ((m, one), (bark, stalk)): f.put(g, part.turn('z', -open_).turn('y', around).move(*p))
    return f


def picture_frame():
    f = File('picture-frame')
    w, h, d, b = 0.56, 0.76, 0.024, 0.020
    oak = wood(f, 'oak', 'oak', 0.45)
    # Four bars with mitred corners: a profile led around the picture.
    profile = [(0.0, 0.0), (0.0, d - 0.003), (0.003, d), (b - 0.002, d), (b, d - 0.002), (b, 0.010)]
    for k in range(4):
        long, wide = (h, w) if k % 2 else (w, h)
        rows, m = [], Mesh()
        for (x0, z0), (x1, z1) in zip(profile, profile[1:]):
            n = unit((0.0, -(z1 - z0), 0.0)) if x0 == x1 else unit((0.0, (z0 - z1), (x1 - x0)))
            row = [[m.point((s * (long / 2 - x), -wide / 2 + x, z), n, (x + z, s * (long / 2 - x) + k * 0.3)) for s in (-1, 1)] for x, z in ((x0, z0), (x1, z1))]
            m.grid(row)
        f.put(oak, m.turn('z', 90 * k).move(y=h / 2))
    f.put(f.material('back', '#8d7a63', 0.9), box(w - 0.004, h - 0.004, 0.006, 0.001, 1).move(0, 0.002, 0.003))
    paper = f.material('mount', '#f4efe6', 0.95)
    f.put(paper, box(w - 2 * b + 0.002, h - 2 * b + 0.002, 0.003, 0.0005, 1).move(0, b - 0.001, 0.0095))
    pw, ph = 0.36, 0.50
    dust = Noise(180, 250, 6)
    slow = Noise(5, 7, 16)

    def art(u, v):
        # Sun over three hills, in the colours of the room.
        x, y = u * pw, v * ph
        c = (238, 226, 205)
        if math.hypot(x - 0.215, y - 0.155) < 0.072: c = (201, 108, 72)
        for top, wave, tone in ((0.265, 0.030, (214, 178, 140)), (0.335, 0.026, (132, 148, 128)), (0.405, 0.022, (66, 84, 82))):
            line = top + wave * math.sin(x * 14 + top * 31) + 0.35 * wave * math.sin(x * 33 + top * 80)
            if y > line: c = tone
        k = 0.95 + 0.08 * (dust.at(u, v) - 0.5) + 0.07 * slow.at(u, v)
        return [q * k for q in c]
    m = f.material('print', rough=0.85, picture=paint(360, 500, art), size=(pw, ph))
    face = Mesh()
    ids = [face.point((x * pw / 2, h / 2 + y * ph / 2, 0.0132), (0, 0, 1), (pw * (x + 1) / 2, ph * (1 - y) / 2)) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    face.quad(*ids)
    f.put(m, face)
    return f


def room():
    f = File('room')
    w, d, h, t = 5.2, 4.4, 2.6, 0.12
    x0, x1, z0 = -w / 2, w / 2, -d / 2
    # Boards of 14 cm, 24 of them make a picture of 1.68 by 2.4 m.
    boards, across, along = 12, 1.68, 2.4
    tones = [grain(s, '#9c7047', '#cfa87c', 256, 512, 7)[0] for s in (40, 51, 62)]
    dice = random.Random(77)
    cuts = [dice.random() for _ in range(boards)]
    look = [[(dice.randrange(3), dice.random(), dice.random(), dice.uniform(0.86, 1.08)) for _ in range(2)] for _ in range(boards)]

    def where(u, v):
        i = min(int(u * boards), boards - 1)
        inside = u * boards - i
        y = (v - cuts[i]) % 1.0
        half = 0 if y < 0.5 else 1
        gap = min(inside, 1 - inside) * across / boards, min(y % 0.5, 0.5 - y % 0.5) * along
        return i, half, inside, min(gap)

    def color(u, v):
        i, half, inside, gap = where(u, v)
        kind, du, dv, k = look[i][half]
        tone = tones[kind](du + inside * 0.28, dv + v * 2.0)
        c = [a + (b - a) * tone for a, b in zip((152, 110, 72), (206, 168, 126))]
        if gap < 0.0016: k *= 0.45
        elif gap < 0.003: k *= 0.85
        return [q * k for q in c]
    height = lambda u, v: min(where(u, v)[3], 0.004) * 250
    floor = f.material('oak floor', rough=0.42, picture=paint(1024, 1024, color), bump=bumps(512, 512, height, 0.3), size=(across, along))
    wall = f.material('wall', '#e9e1d3', 0.95)
    trim = f.material('white paint', '#f3efe7', 0.5)

    def flat(p, u, v, n, m):
        a = [m.point(q, n, (dot(q, unit(u)), dot(q, unit(v)))) for q in (p, add(p, u), add(add(p, u), v), add(p, v))]
        m.quad(*a)
        return m
    ground = flat((x0 - t, 0, z0 - t), (w + t, 0, 0), (0, 0, d + t), (0, 1, 0), Mesh())
    ground.uv = [(p[0], p[2]) for p in ground.p]
    f.put(floor, ground)
    under = Mesh()
    flat((x0 - t, -0.10, z0 - t), (w + t, 0, 0), (0, 0, d + t), (0, -1, 0), under)
    flat((x0 - t, -0.10, -z0), (w + t, 0, 0), (0, 0.10, 0), (0, 0, 1), under)
    flat((x1, -0.10, z0 - t), (0, 0, d + t), (0, 0.10, 0), (1, 0, 0), under)
    f.put(trim, under)

    # Back wall with a window, left wall whole. The right and the front stay open for the camera.
    wx0, wx1, wy0, wy1 = 0.35, 1.95, 0.95, 2.20

    def wall_box(a, b):
        m = Mesh()
        s = sub(b, a)
        for k in range(3):
            i, j = [q for q in range(3) if q != k]
            uu = [0, 0, 0]; uu[i] = s[i]
            vv = [0, 0, 0]; vv[j] = s[j]
            for side in (0, 1):
                n = [0, 0, 0]; n[k] = 1 if side else -1
                p = list(a)
                if side: p[k] = b[k]
                flat(tuple(p), tuple(uu), tuple(vv), tuple(n), m)
        return m
    f.put(wall, wall_box((x0 - t, -0.10, z0 - t), (wx0, h, z0)), wall_box((wx1, -0.10, z0 - t), (x1, h, z0)),
          wall_box((wx0, -0.10, z0 - t), (wx1, wy0, z0)), wall_box((wx0, wy1, z0 - t), (wx1, h, z0)), wall_box((x0 - t, -0.10, z0), (x0, h, -z0)))
    # Skirting boards, window frame, sill.
    skirt = lambda long: box(long, 0.085, 0.014, 0.004, 3)
    f.put(trim, skirt(w).move(0, 0, z0 + 0.007), skirt(d).turn('y', 90).move(x0 + 0.007, 0, 0))
    ww, wh, bar = wx1 - wx0, wy1 - wy0, 0.055
    cx, deep, z = (wx0 + wx1) / 2, 0.06, z0 - 0.065
    f.put(trim, box(ww, bar, deep, 0.006, 3).move(cx, wy0, z), box(ww, bar, deep, 0.006, 3).move(cx, wy1 - bar, z),
          *[box(bar, wh, deep, 0.006, 3).move(x, wy0, z) for x in (wx0 + bar / 2, wx1 - bar / 2)],
          box(0.05, wh, deep * 0.8, 0.006, 3).move(cx, wy0, z), box(ww + 0.12, 0.028, 0.20, 0.008, 4).move(cx, wy0 - 0.026, z0 + 0.012))
    return f


EVERY = [sofa, armchair, coffee_table, side_table, floor_lamp, bookshelf, rug, plant, picture_frame, room]


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    os.makedirs(folder, exist_ok=True)
    for make in EVERY:
        f = make()
        f.write(os.path.join(folder, f.name + '.glb'), stand=make is not room)


if __name__ == '__main__': main()
