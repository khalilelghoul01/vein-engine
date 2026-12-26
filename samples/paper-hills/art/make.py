#!/usr/bin/env python3
"""Makes every picture of Paper Hills: python3 make.py [NAME...]. Needs Pillow. The pictures go to ../assets."""
import math, os, random, sys
from paper import *

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
MAKERS = {}


def picture(name):
    def keep(f): MAKERS[name] = f; return f
    return keep


# The fox

FUR, DEEP, CREAM, INK, SCARF = "#ee7f3b", "#c95f2c", "#fff1dc", "#3a2436", "#2f9c95"


def leg(s, x, y, angle, bend, tone, foot):
    """From the hip: an upper and a lower part, and a dark foot."""
    a = math.radians(angle); b = math.radians(angle + bend)
    knee = (x + math.sin(a) * .13, y + math.cos(a) * .13)
    end = (knee[0] + math.sin(b) * .13, knee[1] + math.cos(b) * .13)
    m = s.shape(stroke=(smooth([(x, y), knee, end], closed=False), .068))
    s.lay(m, color(tone), shadow=.008)
    if tone == FUR: s.cut("#f7c948", ball=(x, y + .004, .013, .013), shadow=.004)
    s.cut(foot, ball=(end[0] + .018, end[1] - .004, .056, .034, math.degrees(-b) * .5), shadow=0)


def fox(s, x0, step):
    """`step` None stands, else 0 to 1 is one leap: stretched at 0, gathered at a half."""
    at = lambda line: [(x0 + x, y) for x, y in line]
    if step is None: near, far, up, tail, tip = (0, 0), (6, -8), 0, 0, 0
    else:
        c, q = math.cos(step * 2 * math.pi), math.sin(step * 2 * math.pi)
        near, far = (52 * c - 6, -52 * c), (40 * math.cos(step * 2 * math.pi - .7), -44 * math.cos(step * 2 * math.pi - .7) - 6)
        up, tail, tip = -.035 * c - .015, -16 * c - 6, 6 * q
    y = .655 + up
    bend = lambda a, front: (-14 if front else 26) if step is None else (-abs(a) * .5 - 12 if front else abs(a) * .45 + 18)
    # The tail goes behind everything.
    root = (x0 + .29, y - .02)
    line = smooth([(0, .045), (-.13, .055), (-.235, -.05), (-.235, -.2), (-.17, -.31), (-.115, -.2), (-.085, -.1), (0, -.05)])
    s.cut(DEEP, turned(line, *root, tail))
    white = smooth([(-.245, -.13), (-.24, -.22), (-.17, -.315), (-.125, -.21), (-.15, -.17), (-.18, -.19), (-.205, -.14)], 8)
    s.cut(CREAM, turned(white, *root, tail), shadow=.004)
    leg(s, x0 + .60, y + .07, far[0], bend(far[0], True), DEEP, INK)
    leg(s, x0 + .37, y + .07, far[1], bend(far[1], False), DEEP, INK)
    lean = 0 if step is None else 5 * math.sin(step * 2 * math.pi)
    body = smooth([(-.225, .0), (-.18, -.115), (-.04, -.125), (.1, -.135), (.19, -.09), (.215, .03), (.13, .125), (-.03, .118), (-.17, .115)])
    s.cut(FUR, turned(body, x0 + .475, y, lean))
    belly = smooth([(-.09, .105), (.02, .055), (.14, .02), (.21, .02), (.15, .118), (.03, .118)])
    s.cut(CREAM, turned(belly, x0 + .475, y, lean), shadow=.004)
    leg(s, x0 + .625, y + .075, near[0], bend(near[0], True), FUR, INK)
    leg(s, x0 + .335, y + .07, near[1], bend(near[1], False), FUR, INK)
    hx, hy = x0 + .655, y - .235 + (0 if step is None else .012 * math.sin(step * 2 * math.pi))
    ears = 0 if step is None else -14
    s.cut(DEEP, turned([(-.055, .05), (-.035, -.12), (.055, .02)], hx + .055, hy - .105, 14 + ears))
    # The scarf, its end in the wind.
    wave = 0 if step is None else .03 * math.sin(step * 2 * math.pi)
    end = smooth([(-.05, .11), (-.17, .105 + wave), (-.27, .15 - wave), (-.285, .2 - wave), (-.16, .165 + wave), (-.05, .165)]) if step is not None else smooth([(-.09, .12), (-.135, .19), (-.15, .29), (-.09, .3), (-.065, .2), (-.03, .15)])
    s.cut("#23807b", [(hx + a, hy + b) for a, b in end])
    s.cut(SCARF, smooth([(hx - .1, hy + .075), (hx - .02, hy + .14), (hx + .085, hy + .125), (hx + .1, hy + .165), (hx - .01, hy + .2), (hx - .125, hy + .135)]))
    head = smooth([(-.155, .02), (-.135, -.085), (-.03, -.135), (.075, -.105), (.13, -.03), (.235, .035), (.245, .075), (.15, .11), (.02, .135), (-.1, .11)])
    s.cut(FUR, [(hx + a, hy + b) for a, b in head])
    cheek = smooth([(-.09, .085), (.02, .04), (.1, .025), (.235, .045), (.24, .078), (.15, .108), (.02, .133), (-.06, .118)])
    s.cut(CREAM, [(hx + a, hy + b) for a, b in cheek], shadow=.004)
    s.cut(FUR, turned([(-.06, .06), (-.045, -.135), (.06, .03)], hx - .055, hy - .1, -8 + ears))
    s.cut(INK, turned([(-.028, .035), (-.03, -.07), (.026, .022)], hx - .055, hy - .098, -8 + ears), shadow=0)
    s.cut(INK, ball=(hx + .238, hy + .046, .024, .02), shadow=.003)
    s.cut(INK, ball=(hx + .062, hy - .012, .021, .029), shadow=0)
    s.cut("#ffffff", ball=(hx + .069, hy - .022, .007, .009), shadow=0, rough=0)


@picture("fox")
def _():
    s = Sheet(320 * 6, 320, 11)
    for i in range(6): fox(s, i + .044, None if i == 0 else (i - 1) / 5)
    return s.done()


# The ground

@picture("soil")
def _():
    n = 512
    base = noise(n, n, 5, ((2, .15), (7, .10), (40, .09), (170, .05)), True)
    r = random.Random(8)
    waves = [(r.randint(1, 3), r.uniform(0, 6.28), r.uniform(.004, .012)) for _ in range(3)]
    tones = [color(c) for c in ("#a8623f", "#9c5838", "#ad6844", "#945234")]
    band = Image.new("RGB", (n * 2, n * 2))
    px = ImageDraw.Draw(band)
    for i in range(4):
        # Sheets of cardboard on each other. The last goes on into the first of the field below.
        top = [(x / 128 * n * 2, (i / 4 + sum(a * math.sin(k * 2 * math.pi * x / 128 + p + i) for k, p, a in waves)) * n * 2) for x in range(129)]
        for off in (0, n * 2):
            px.polygon([(x, y + off) for x, y in top] + [(n * 2, n * 4), (0, n * 4)], fill=tones[i])
            px.line([(x, y + off) for x, y in top], fill=mix(tones[i], (255, 230, 200), .38), width=5)
            px.line([(x, y + off - 6) for x, y in top], fill=mix(tones[i - 1], (40, 10, 30), .28), width=6)
    band = band.resize((n, n), Image.LANCZOS)
    return Image.merge("RGB", [ImageChops.add(c, base, 1, -128) for c in band.split()])


@picture("turf")
def _():
    n = 512
    base = noise(n, n, 15, ((2, .15), (8, .10), (50, .08), (200, .05)), True)
    return Image.merge("RGB", [ImageChops.add(Image.new("L", (n, n), c), base, 1, -128) for c in color("#6f9f57")])


@picture("fringe")
def _():
    """Grass that hangs over the edge, four metres of it."""
    s = Sheet(2048, 256, 21, True)
    r = random.Random(3)
    for tone, deep, count, up in (("#4c7a4a", .82, 30, .10), ("#6f9f57", .58, 38, .0), ("#8dba66", .30, 46, -.05)):
        line, w = [(0, -.3)], 8.0
        for i in range(count + 1):
            x = i * w / count
            d = deep * (.55 + .45 * random.Random(i % count + count * 7).random())
            line += [(x, .16 + up), (x + w / count * .42, d), (x + w / count * .58, d - .02)]
        line += [(w, .16 + up), (w, -.3)]
        s.cut(tone, line, shadow=.05, edge=.012)
    return s.done()


@picture("grass")
def _():
    """A tuft that stands."""
    s = Sheet(384, 256, 31)
    r = random.Random(12)
    for tone, count, high in (("#47734a", 9, .85), ("#6f9f57", 8, .7), ("#9cc46d", 6, .5)):
        for i in range(count):
            x = .75 + (i - (count - 1) / 2) * 1.05 / count + r.uniform(-.03, .03)
            lean = (x - .75) * .75 + r.uniform(-.12, .12)
            h = high * r.uniform(.75, 1)
            s.cut(tone, smooth([(x - .045, 1.05), (x - .03 + lean * .3, 1 - h * .55), (x + lean, 1 - h), (x + .03 + lean * .3, 1 - h * .5), (x + .05, 1.05)]), shadow=.02, edge=.008)
    return s.done()


@picture("flowers")
def _():
    s = Sheet(256, 256, 35)
    for x, y, tone, lean in ((.28, .42, "#f7c948", -.05), (.55, .24, "#f2f0e6", .02), (.76, .47, "#ef8a76", .07)):
        s.cut("#47734a", stroke=(smooth([(x - lean, 1.04), (x - lean * .4, .75), (x, y)], closed=False), .032), shadow=.01)
        s.cut("#6f9f57", smooth([(x - lean * .6, .84), (x + .06, .73), (x + .13, .74), (x + .07, .84)]), shadow=.01)
        petals = [p for i in range(6) for p in turned([(-.028, -.03), (-.05, -.10), (0, -.135), (.05, -.10), (.028, -.03)], x, y, i * 60)]
        for i in range(6): s.cut(tone, smooth(turned([(-.02, 0), (-.052, -.09), (0, -.135), (.052, -.09), (.02, 0)], x, y, i * 60)), shadow=.007, edge=.006)
        s.cut("#a8623f" if tone != "#f2f0e6" else "#f7c948", ball=(x, y, .042, .042), shadow=.007)
    return s.done()


# What lies in it

@picture("shell")
def _():
    """An old snail of the sea, in stone."""
    s = Sheet(320, 320, 221)
    spiral = lambda k, w: [(.5 + math.cos(t) * r * w, .5 + math.sin(t) * r * w) for t, r in ((i / 160 * k * 2 * math.pi, .36 * (1 - i / 160) ** 1.15 + .015) for i in range(161))]
    s.cut("#7d4430", ball=(.5, .5, .47, .47), shadow=0)
    line = spiral(3.1, 1)
    for i in range(0, 158, 2):
        x, y = line[i]; w = .17 * (1 - i / 160) + .03
        s.cut(mix(color("#e6cfa6"), color("#c9a37a"), (i // 6 % 2) * .55 + i / 500), ball=(x + (.5 - x) * .2, y + (.5 - y) * .2, w * .62, w * .62), shadow=.004 if i % 6 == 0 else 0, edge=.004)
    return s.done()


@picture("stones")
def _():
    s = Sheet(512, 256, 225)
    r = random.Random(16)
    for x, y, a, b, tone in ((.35, .62, .27, .2, "#b98f7c"), (.92, .5, .34, .27, "#a37868"), (1.5, .66, .24, .19, "#c4a08a"), (.66, .82, .13, .1, "#d8b89e"), (1.24, .86, .11, .08, "#b98f7c"), (1.82, .84, .09, .07, "#a37868")):
        s.cut("#7d4430", ball=(x, y + .02, a * 1.09, b * 1.12), shadow=0)
        s.cut(tone, smooth([(x + math.cos(t) * a * r.uniform(.86, 1.05), y + math.sin(t) * b * r.uniform(.86, 1.05)) for t in (i * 2 * math.pi / 8 for i in range(8))]), shadow=.0, edge=.012)
        s.cut(mix(color(tone), (255, 240, 220), .3), smooth([(x - a * .55, y - b * .2), (x - a * .2, y - b * .62), (x + a * .3, y - b * .6), (x - a * .1, y - b * .3)]), shadow=0, edge=.006)
    return s.done()


@picture("bone")
def _():
    s = Sheet(384, 192, 229)
    for grow, tone in ((.035, "#7d4430"), (0, "#f3e2c4")):
        m = s.shape(line=turned([(-.62, -.10 - grow), (.62, -.10 - grow), (.62, .10 + grow), (-.62, .10 + grow)], 1, .5, -14))
        for x, y in ((-.64, -.13), (-.64, .13), (.64, -.13), (.64, .13)):
            (a, b), = turned([(x, y)], 1, .5, -14)
            m = ImageChops.lighter(m, s.shape(ball=(a, b, .16 + grow, .16 + grow)))
        s.lay(m, color(tone), shadow=0, edge=.012)
    return s.done()


@picture("mole")
def _():
    """In its hole, with a lantern."""
    s = Sheet(640, 384, 233)
    s.cut("#5a2f28", smooth([(.05, .62), (.16, .2), (.6, .05), (1.1, .07), (1.52, .22), (1.63, .6), (1.4, .93), (.8, .97), (.26, .92)]), shadow=0)
    s.cut("#3a1f22", smooth([(.11, .62), (.2, .26), (.62, .11), (1.08, .13), (1.46, .27), (1.56, .6), (1.36, .87), (.8, .91), (.3, .87)]), shadow=.02)
    s.cut("#6b3a2c", ball=(1.2, .52, .26, .26), shadow=0, edge=.001)
    s.cut("#8c5330", ball=(1.2, .52, .18, .18), shadow=0, edge=.001)
    s.cut("#7a5a4a", smooth([(.2, .88), (.35, .8), (.9, .82), (1.4, .8), (1.5, .84), (1.36, .9), (.8, .93), (.3, .9)]), shadow=0)
    s.cut("#58505f", smooth([(.42, .86), (.40, .55), (.52, .36), (.72, .32), (.88, .42), (.95, .6), (.93, .86)]), shadow=.02)
    s.cut("#6b6273", smooth([(.62, .52), (.68, .36), (.84, .35), (.99, .47), (1.05, .56), (.95, .63), (.75, .64)]), shadow=.014)
    s.cut("#efa0a0", ball=(1.05, .545, .042, .036), shadow=.006)
    s.cut("#efa0a0", smooth([(.86, .74), (.96, .68), (1.06, .71), (1.08, .77), (.98, .81), (.88, .8)]), shadow=.01)
    s.cut("#2a1c24", ball=(.86, .465, .017, .021), shadow=0)
    s.cut("#ffffff", ball=(.866, .457, .006, .007), shadow=0)
    s.cut("#d9b892", stroke=([(1.2, .12), (1.2, .4)], .014), shadow=0)
    s.cut("#8c5330", [(1.13, .42), (1.27, .42), (1.245, .38), (1.155, .38)], shadow=.008)
    s.cut("#ffe59a", [(1.14, .42), (1.26, .42), (1.25, .62), (1.15, .62)], shadow=.008)
    s.cut("#fff6d6", ball=(1.2, .53, .03, .05), shadow=0)
    s.cut("#8c5330", [(1.13, .62), (1.27, .62), (1.27, .655), (1.13, .655)], shadow=.008)
    return s.done()


# What stands on it

@picture("tree")
def _():
    s = Sheet(640, 768, 41)
    s.cut("#7a4a3a", smooth([(.385, 1.03), (.40, .75), (.39, .5), (.445, .5), (.455, .72), (.475, 1.03)]), shadow=.01)
    s.cut("#7a4a3a", stroke=(smooth([(.43, .66), (.50, .58), (.55, .5)], closed=False), .022), shadow=.006)
    r = random.Random(5)
    blob = lambda x, y, a, b, n: smooth([(x + math.cos(t) * a * r.uniform(.88, 1.1), y + math.sin(t) * b * r.uniform(.88, 1.1)) for t in (i * 2 * math.pi / n for i in range(n))])
    for tone, x, y, a, b in (("#3f6f55", .42, .33, .37, .285), ("#558a58", .33, .37, .25, .2), ("#5f955b", .56, .28, .22, .2), ("#7fae62", .42, .22, .22, .16), ("#a3c873", .36, .175, .12, .085)):
        s.cut(tone, blob(x, y, a, b, 13), shadow=.018)
    for i in range(26):
        t, d = r.uniform(0, 6.28), r.uniform(.1, .85)
        x, y = .42 + math.cos(t) * .33 * d, .32 + math.sin(t) * .25 * d
        s.cut(r.choice(("#8dba66", "#6a9f5d", "#b8d482")), smooth(turned([(-.024, 0), (0, -.011), (.024, 0), (0, .011)], x, y, r.uniform(0, 180))), shadow=.005)
    return s.done()


@picture("pine")
def _():
    s = Sheet(512, 768, 51)
    s.cut("#7a4a3a", [(.30, 1.03), (.31, .7), (.355, .7), (.37, 1.03)], shadow=.01)
    for i, tone in enumerate(("#2f5f58", "#397060", "#47806a", "#5b9474", "#78ab80")):
        y, w, h = .892 - i * .165, .305 - i * .047, .27 - i * .012
        line, n = [(.333, y - h)], 7
        for k in range(n * 2 + 1):
            x = w - k * w / n
            # A notch stays inside the slope of the tree, else the outermost tip is a hair.
            notch = 0 if k % 2 == 0 else min(.045, .55 * (w - abs(x)) * h / w)
            line.append((.333 + x, y - notch + .035 * (1 - abs(x) / w)))
        s.cut(tone, line, shadow=.016)
    return s.done()


@picture("bush")
def _():
    s = Sheet(512, 320, 61)
    r = random.Random(6)
    for tone, x, y, a in (("#3f6f55", .52, .72, .42), ("#3f6f55", 1.05, .74, .40), ("#558a58", .8, .58, .43), ("#6f9f57", .55, .85, .33), ("#7fae62", 1.02, .88, .3), ("#8dba66", .8, .86, .25)):
        s.cut(tone, smooth([(x + math.cos(t) * a * r.uniform(.9, 1.08), y + math.sin(t) * a * r.uniform(.85, 1.05)) for t in (i * 2 * math.pi / 11 for i in range(11))]), shadow=.03, edge=.006)
    for i in range(9): s.cut("#e2574c", ball=(.45 + r.random() * .75, .5 + r.random() * .4, .026, .026), shadow=.012, edge=.006)
    return s.done()


@picture("spring")
def _():
    """A mushroom that throws one up."""
    s = Sheet(384, 320, 71)
    s.cut("#f5e3c6", smooth([(.46, 1.04), (.50, .75), (.47, .5), (.73, .5), (.70, .75), (.75, 1.04)]), shadow=.02)
    s.cut("#d9b892", smooth([(.30, .52), (.6, .62), (.9, .52), (.6, .46)]), shadow=.02)
    s.cut("#d9483f", smooth([(.12, .53), (.16, .3), (.36, .11), (.6, .06), (.84, .11), (1.04, .3), (1.08, .53), (.85, .485), (.6, .47), (.35, .485)]), shadow=.03, edge=.008)
    for x, y, a in ((.36, .3, .07), (.62, .2, .085), (.86, .33, .06), (.56, .38, .04), (.22, .43, .035)): s.cut("#fff1dc", ball=(x, y, a, a * .82), shadow=.012, edge=.006)
    return s.done()


@picture("star")
def _():
    """A folded star that turns: eight pictures of half a turn."""
    s = Sheet(256 * 8, 256, 81)
    for i in range(8):
        turn = i / 8 * math.pi
        c = math.cos(turn)
        wide = max(abs(c), .3)
        x0, y0 = i + .5, .52
        for k in range(5):
            a, b, z = [math.radians(-90 + 72 * k + d) for d in (0, 36, -36)]
            tip = (x0 + .43 * math.cos(a) * wide, y0 + .43 * math.sin(a))
            left = (x0 + .19 * math.cos(z) * wide, y0 + .19 * math.sin(z))
            right = (x0 + .19 * math.cos(b) * wide, y0 + .19 * math.sin(b))
            bright, dark = ("#ffd65a", "#eea62f") if c >= 0 else ("#f6b73c", "#ffe07a")
            s.cut(bright, [(x0, y0), left, tip], shadow=0, edge=.004)
            s.cut(dark, [(x0, y0), right, tip], shadow=0, edge=.004)
    return s.done()


@picture("thorns")
def _():
    s = Sheet(512, 256, 91)
    r = random.Random(2)
    for tone, off in (("#5a2f52", 0), ("#7d3f63", .35)):
        line = smooth([(-.1 + off * .3, 1.0), (.25, .52 + off * .3), (.6, .8), (.95, .42 + off * .3), (1.35, .78), (1.7, .5 + off * .3), (2.1, 1.0)], 16, False)
        s.cut(tone, stroke=(line, .075), shadow=.03)
        for i in range(8, len(line) - 6, 7):
            x, y = line[i]
            s.cut(tone, turned([(-.05, .02), (0, -.21 - .05 * r.random()), (.05, .02)], x, y, r.uniform(-50, 50) + (180 if r.random() < .2 else 0)), shadow=.012, edge=.006)
    s.cut("#47734a", smooth([(.5, .86), (.58, .7), (.72, .7), (.66, .86)]), shadow=.015)
    s.cut("#47734a", smooth([(1.4, .74), (1.46, .56), (1.6, .55), (1.55, .72)]), shadow=.015)
    return s.done()


@picture("burr")
def _():
    """It rolls, so it looks alike all around."""
    s = Sheet(320, 320, 95)
    for tone, n, a, b, off in (("#4a2745", 14, .48, .27, 0), ("#7d3f63", 14, .40, .25, 13), ("#a85a78", 11, .27, .17, 5)):
        s.cut(tone, [(.5 + math.cos(t) * q, .5 + math.sin(t) * q) for t, q in ((math.radians(off) + i * math.pi / n, a if i % 2 == 0 else b) for i in range(n * 2))], shadow=.012)
    for x in (.415, .585):
        s.cut("#fff1dc", ball=(x, .47, .058, .068), shadow=.006)
        s.cut("#3a2436", ball=(x + (.018 if x < .5 else -.018), .485, .026, .032), shadow=0)
    s.cut("#3a2436", [(.345, .385), (.475, .43), (.465, .40), (.35, .355)], shadow=0)
    s.cut("#3a2436", [(.655, .385), (.525, .43), (.535, .40), (.65, .355)], shadow=0)
    return s.done()


@picture("flag")
def _():
    s = Sheet(256 * 4, 512, 101)
    for i in range(4):
        x0, q = i * .5, i * math.pi / 2
        s.cut("#d9b892", stroke=([(x0 + .09, 1.03), (x0 + .09, .06)], .032), shadow=.008)
        s.cut("#f7c948", ball=(x0 + .09, .05, .03, .03), shadow=.004)
        top = [(x0 + .1 + t * .036, .1 + .022 * math.sin(q + t * .8) * t / 9) for t in range(10)]
        low = [(x, y + .235 - t * .006) for t, (x, y) in enumerate(top)]
        s.cut("#2f9c95", top + [(x0 + .385, (top[-1][1] + low[-1][1]) / 2)] + low[::-1], shadow=.012)
        s.cut("#fff1dc", turned(smooth([(-.035, 0), (0, -.05), (.035, 0), (0, .05)], 6), x0 + .21, (top[3][1] + low[3][1]) / 2, 0), shadow=.004)
    return s.done()


@picture("house")
def _():
    s = Sheet(896, 1024, 111)
    s.cut("#8c4f3f", [(.60, .16), (.70, .16), (.70, .45), (.60, .45)], shadow=.008)
    s.cut("#f5e3c6", rough_line(s.r, [(.14, 1.03), (.16, .48), (.72, .48), (.74, 1.03)], .002), shadow=.014)
    for y in (.62, .78, .93): s.cut("#e4c9a0", stroke=([(.17, y), (.71, y + .004)], .006), shadow=.002)
    s.cut("#c4473f", [(.06, .52), (.24, .20), (.62, .17), (.82, .52)], shadow=.02)
    for j in range(4):
        y = .52 - j * .083
        a, b = .06 + j * .046, .82 - j * .052
        n = 9 - j
        line = [(a, y - .085)] + [p for i in range(n) for p in smooth([(a + (b - a) * i / n, y - .02), (a + (b - a) * (i + .5) / n, y + .022), (a + (b - a) * (i + 1) / n, y - .02)], 5, False)] + [(b, y - .085)]
        s.cut(("#c4473f", "#d9594b", "#c4473f", "#d9594b")[j], line, shadow=.008)
    s.cut("#7a4a3a", smooth([(.36, 1.04), (.36, .74), (.445, .66), (.53, .74), (.53, 1.04)], 6), shadow=.01)
    s.cut("#9c6248", smooth([(.375, 1.04), (.38, .75), (.445, .685), (.51, .75), (.515, 1.04)], 6), shadow=.004)
    s.cut("#f7c948", ball=(.49, .87, .012, .012), shadow=.004)
    for x in (.255, .635):
        s.cut("#8c4f3f", [(x - .062, .60), (x + .062, .60), (x + .062, .75), (x - .062, .75)], shadow=.01)
        s.cut("#ffe59a", [(x - .048, .613), (x + .048, .613), (x + .048, .737), (x - .048, .737)], shadow=0)
        s.cut("#8c4f3f", stroke=([(x, .61), (x, .74)], .01), shadow=0)
        s.cut("#8c4f3f", stroke=([(x - .05, .675), (x + .05, .675)], .01), shadow=0)
        s.cut("#6f9f57", smooth([(x - .075, .752), (x - .04, .728), (x, .745), (x + .04, .728), (x + .075, .752), (x + .06, .785), (x - .06, .785)]), shadow=.006)
    s.cut("#8c4f3f", ball=(.445, .37, .062, .062), shadow=.01)
    s.cut("#ffe59a", ball=(.445, .37, .046, .046), shadow=0)
    return s.done()


@picture("board")
def _():
    s = Sheet(768, 512, 121)
    s.cut("#7a4a3a", [(.38, 1.03), (.40, .3), (.47, .3), (.48, 1.03)], shadow=.012)
    s.cut("#7a4a3a", [(1.03, 1.03), (1.04, .3), (1.11, .3), (1.13, 1.03)], shadow=.012)
    s.cut("#b98457", rough_line(s.r, [(.06, .09), (1.42, .05), (1.45, .62), (.04, .67)], .004), shadow=.02)
    s.cut("#f5e3c6", rough_line(s.r, [(.11, .135), (1.375, .10), (1.395, .575), (.10, .62)], .003), shadow=.012)
    return s.done()


@picture("crate")
def _():
    n = 512
    s = Sheet(n, n, 131)
    s.cut("#b98457", [(-.1, -.1), (1.1, -.1), (1.1, 1.1), (-.1, 1.1)], shadow=0)
    for y in (.25, .5, .75): s.cut("#8c5a3c", stroke=([(-.1, y), (1.1, y)], .012), shadow=0)
    s.cut("#cf9a68", [(.1, .02), (.24, -.0), (.92, .9), (.8, .99)], shadow=.02)
    for a in ([(0, 0), (1, 0), (1, .13), (0, .13)], [(0, .87), (1, .87), (1, 1), (0, 1)], [(0, 0), (.13, 0), (.13, 1), (0, 1)], [(.87, 0), (1, 0), (1, 1), (.87, 1)]): s.cut("#dbab78", a, shadow=.02)
    for x in (.065, .935):
        for y in (.065, .935): s.cut("#7a4a3a", ball=(x, y, .018, .018), shadow=.005)
    out = s.done(); out.putalpha(255)
    return out.convert("RGB")


@picture("plank")
def _():
    n = 512
    base = noise(n, n, 135, ((2, .15), (7, .10), (40, .07)), True)
    return Image.merge("RGB", [ImageChops.add(Image.new("L", (n, n), c), base, 1, -128) for c in color("#e3bd88")])


# What is behind it

def crest(s, base, waves, wide, n=360): return [(x, base + sum(a * math.sin(k * 2 * math.pi * x / wide + p) for k, p, a in waves)) for x in (i * wide / n for i in range(n + 1))]


def hill(s, tone, base, waves, wide, **k):
    line = crest(s, base, waves, wide)
    s.torn([(0, 1.4)] + line + [(wide, 1.4)], tone, **k)
    return line


def height(line, x, wide): return line[min(len(line) - 1, max(0, round(x % wide / wide * (len(line) - 1))))][1]


@picture("hills_far")
def _():
    s = Sheet(2048, 640, 141, True); w = 3.2
    hill(s, "#d9a5a0", .40, ((1, .4, .10), (2, 2.1, .07), (5, .3, .015)), w, core="#fbe3cf")
    hill(s, "#c98f97", .60, ((1, 3.3, .08), (3, 1.0, .05), (7, 2, .01)), w, core="#f6d3c4", shadow=.03)
    return s.done()


@picture("hills_mid")
def _():
    s = Sheet(2048, 640, 151, True); w = 3.2; r = random.Random(4)
    line = hill(s, "#a86f86", .44, ((1, 1.2, .12), (3, .2, .04), (6, 2.6, .012)), w, core="#efc6bd")
    for i in range(17):
        x = (i + r.random() * .7) * w / 17; y = height(line, x, w) + .03; h = r.uniform(.07, .14)
        for q in (0,): s.cut(r.choice(("#94607c", "#8a5876")), [(x, y - h), (x + h * .32, y), (x - h * .32, y)], shadow=.006, edge=.002)
    line = hill(s, "#8a5a7b", .66, ((2, .7, .07), (3, 2.2, .04), (8, .5, .008)), w, core="#dba9b0", shadow=.035)
    return s.done()


@picture("hills_near")
def _():
    s = Sheet(2048, 640, 161, True); w = 3.2; r = random.Random(9)
    line = hill(s, "#4f7f7c", .40, ((1, 2.6, .09), (2, .4, .06), (5, 1.6, .016)), w, core="#c9dcc6")
    for i in range(20):
        x = (i + r.random() * .8) * w / 20; y = height(line, x, w) + .035; h = r.uniform(.10, .19)
        for q, tone in ((1, "#3d6b6c"), (.7, "#467576")): s.cut(tone, [(x, y - h - (1 - q) * .02), (x + h * .34 * q, y - (1 - q) * h * .8), (x - h * .34 * q, y - (1 - q) * h * .8)], shadow=.008, edge=.002)
    x = .62; y = height(line, x, w) + .02
    s.cut("#e7c9a4", [(x - .045, y), (x - .032, y - .19), (x + .032, y - .19), (x + .045, y)], shadow=.012)
    s.cut("#c4605a", [(x - .045, y - .18), (x, y - .25), (x + .045, y - .18)], shadow=.008)
    for k in range(4): s.cut("#fff1dc", turned([(-.006, 0), (-.018, -.05), (-.018, -.15), (.018, -.15), (.006, -.04)], x, y - .185, 20 + k * 90), shadow=.008)
    hill(s, "#3c6a62", .68, ((1, .1, .05), (3, 1.9, .05), (9, .5, .008)), w, core="#a9c9ae", shadow=.04)
    return s.done()


@picture("sky")
def _():
    s = Sheet(1536, 1024, 171)
    s.cut("#7fb4bf", [(-1, -1), (3, -1), (3, 2), (-1, 2)], shadow=0, rough=.05, light=0)
    r = random.Random(7)
    for i, tone in enumerate(("#9cc6c4", "#bcd6c6", "#dcdfbf", "#f3dcae", "#f7c998", "#f3b18a")):
        y = .2 + i * .125
        s.torn([(-.2, 2)] + [(x / 60 * 1.7 - .1, y + .028 * math.sin(x / 60 * 5 + i * 1.7) + .012 * math.sin(x / 60 * 13 + i)) for x in range(61)] + [(1.8, 2)], tone, core="#fff6e4", by=.004, shadow=.012, dark=.22, rough=.05, light=0)
    return s.done().convert("RGB")


@picture("sun")
def _():
    s = Sheet(640, 640, 181)
    for tone, n, a, b, off in (("#f7a15e", 16, .49, .335, 0), ("#fbc06b", 16, .43, .32, 11.25)):
        s.cut(tone, [(.5 + math.cos(t) * q, .5 + math.sin(t) * q) for t, q in ((math.radians(off) + i * math.pi / n, a if i % 2 == 0 else b) for i in range(n * 2))], shadow=.012)
    s.cut("#ffe3a0", ball=(.5, .5, .3, .3), shadow=.016)
    s.cut("#fff1c4", ball=(.485, .485, .235, .235), shadow=.008)
    return s.done()


def cloud(name, seed, parts):
    @picture(name)
    def _():
        s = Sheet(768, 512, seed)
        s.cut("#a89a94", stroke=([(.45, -.05), (.45, .5)], .005), shadow=0)
        s.cut("#a89a94", stroke=([(1.05, -.05), (1.05, .5)], .005), shadow=0)
        for tone, off, size in (("#e9d9d3", .03, 1.0), ("#fffaf2", 0, .9)):
            m = Image.new("L", (s.w, s.h), 0)
            for x, y, a in parts: m = ImageChops.lighter(m, s.shape(ball=(x, y + off, a * size, a * size * .92)))
            a, b = min(x - q * size * .72 for x, y, q in parts), max(x + q * size * .72 for x, y, q in parts)
            m = ImageChops.lighter(m, s.shape(line=[(a, .72 + off), (b, .72 + off), (b, .9 + off), (a, .9 + off)]))
            floor = Image.new("L", (s.w, s.h), 0); ImageDraw.Draw(floor).rectangle((0, 0, s.w, (.86 + off) * s.h), fill=255)
            s.lay(ImageChops.multiply(m, floor), color(tone), shadow=.022, edge=.006, rough=.05)
        return s.done()


cloud("cloud_a", 191, ((.42, .72, .2), (.68, .56, .27), (.98, .62, .22), (1.18, .76, .16), (.75, .78, .25)))
cloud("cloud_b", 195, ((.35, .76, .16), (.55, .66, .2), (.82, .7, .2), (1.02, .76, .15), (.68, .8, .2)))


@picture("leaves")
def _():
    """Near the eye: dark blades that lean into the picture, long enough that nobody sees where they end."""
    s = Sheet(512, 1024, 201)
    r = random.Random(14)
    for tone, count, high in (("#1f3f42", 9, .95), ("#2b5350", 7, .72)):
        for i in range(count):
            q = (i + .5 + r.uniform(-.2, .2)) / count
            x = .3 + q * .4; lean = (q - .5) * 1.0 + r.uniform(-.12, .12); h = high * r.uniform(.62, 1)
            foot = .5 + (q - .5) * .22
            s.cut(tone, smooth([(u / 2, v / 2) for u, v in ((foot - .03, 2.06), (x - .05, 1.25), (x - .07 + lean * .4, 1 - h * .5), (x + lean * .8, 1 - h), (x + .06 + lean * .5, 1 - h * .45), (x + .05, 1.25), (foot + .03, 2.06))]), shadow=.025, edge=.006, rough=.06)
    return s.done()


@picture("waves")
def _():
    s = Sheet(1024, 256, 211, True); w = 4.0
    for tone, y, p, n in (("#8fc4c2", .20, 0, 8), ("#5aa3a8", .42, 1.8, 8), ("#3b8290", .66, 3.9, 8)):
        line = [(x, y + .09 * abs(math.sin(math.pi * n / w * x + p)) - .0) for x in (i * w / 400 for i in range(401))]
        s.cut(tone, [(0, 1.5)] + line + [(w, 1.5)], shadow=.05, edge=.012)
    return s.done()


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for name in sys.argv[1:] or MAKERS:
        MAKERS[name]().save(os.path.join(OUT, name + ".webp"), quality=90, alpha_quality=95, exact=True, method=5)
        print(name, flush=True)
