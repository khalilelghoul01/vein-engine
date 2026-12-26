"""Cut paper: sheets with fibres, pale cut edges and a small shadow on the sheet below. Needs Pillow."""
import math, random
from PIL import Image, ImageChops, ImageDraw, ImageFilter

FINER = 3  # Everything is cut so many times larger, and made smaller at the end.


def color(text): return tuple(int(text[i:i + 2], 16) for i in (1, 3, 5))


def mix(a, b, t): return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def noise(w, h, seed, sizes, wraps=False):
    """Grey clouds around 128, the sum of random fields of these sizes in pixels. `wraps`: left and right, above and below go on into each other."""
    r = random.Random(seed)
    out = Image.new("L", (w, h), 128)
    for size, strength in sizes:
        a, b = max(2, round(w / size)), max(2, round(h / size))
        one = Image.frombytes("L", (a, b), r.randbytes(a * b))
        if wraps:
            wide = Image.new("L", (a * 3, b * 3))
            for x in range(3):
                for y in range(3): wide.paste(one, (x * a, y * b))
            one = wide.resize((w * 3, h * 3), Image.BICUBIC).crop((w, h, w * 2, h * 2)) if w * h < 3e6 else wide.crop((a - 2, b - 2, a * 2 + 2, b * 2 + 2)).resize((round(w * (a + 4) / a), round(h * (b + 4) / b)), Image.BICUBIC).crop((round(w * 2 / a), round(h * 2 / b), round(w * 2 / a) + w, round(h * 2 / b) + h))
        else: one = one.resize((w, h), Image.BICUBIC)
        out = ImageChops.add(out, one.point(lambda v, s=strength: round(128 + (v - 128) * s)), 1, -128)
    return out


class Sheet:
    """A picture made of pieces of paper that lie on each other. Lengths are parts of its height."""

    def __init__(self, w, h, seed=1, wraps=False):
        self.w, self.h, self.k, self.wraps = w * FINER, h * FINER, h * FINER, wraps
        self.r = random.Random(seed)
        self.seed = seed
        self.out = Image.new("RGBA", (self.w, self.h), (0, 0, 0, 0))

    def points(self, line): return [(x * self.k, y * self.k) for x, y in line]

    def shape(self, line=None, ball=None, holes=(), stroke=None):
        """A stencil: a closed line, a ball (x, y, half wide, half high, turn), or a line with a width."""
        m = Image.new("L", (self.w, self.h), 0)
        d = ImageDraw.Draw(m)
        for dx in ((-self.w, 0, self.w) if self.wraps else (0,)):
            move = lambda p: [(x + dx, y) for x, y in p]
            if line: d.polygon(move(self.points(line)), fill=255)
            if ball: d.polygon(move(self.points(ring(*ball))), fill=255)
            if stroke:
                p, wide = move(self.points(stroke[0])), stroke[1] * self.k
                for (x, y), (u, v) in zip(p, p[1:]):
                    n = max(1, int(math.hypot(u - x, v - y) / max(1, wide / 10)))
                    for i in range(n + 1):
                        a, b = x + (u - x) * i / n, y + (v - y) * i / n
                        d.ellipse((a - wide / 2, b - wide / 2, a + wide / 2, b + wide / 2), fill=255)
            for h in holes: d.polygon(move(self.points(h)), fill=0)
        return m

    def lay(self, stencil, tone, shadow=.012, edge=.0035, rough=.10, light=.10, dark=.42):
        """Lays a piece on what is there. `shadow` is how far it stands off the sheet below."""
        self.seed += 1
        k = self.k
        if shadow:
            s = ImageChops.offset(stencil, round(shadow * k * .55), round(shadow * k)) if self.wraps else shifted(stencil, round(shadow * k * .55), round(shadow * k))
            s = s.filter(ImageFilter.GaussianBlur(shadow * k * .8)).point(lambda v: round(v * dark))
            # It falls only on paper, never on what is see-through.
            s = ImageChops.multiply(s, self.out.getchannel("A"))
            a = self.out.getchannel("A")
            self.out.paste(Image.new("RGBA", self.out.size, (52, 26, 48, 255)), (0, 0), s)
            self.out.putalpha(a)
        fibre = noise(self.w, self.h, self.seed, ((2 * FINER, .35 * rough * 2), (9 * FINER, .3 * rough * 2), (70 * FINER, .4 * rough * 2)), self.wraps)
        # Lighter where the light comes from, above on the left: a slope over the whole piece, and the cut edge.
        soft = stencil.filter(ImageFilter.GaussianBlur(max(1, edge * k)))
        step = max(1, round(edge * k))
        lit = ImageChops.subtract(soft, shifted(soft, step, step, 255 if self.wraps else 0), 1, 0)
        dim = ImageChops.subtract(shifted(soft, step, step, 255 if self.wraps else 0), soft, 1, 0)
        box = stencil.getbbox() or (0, 0, self.w, self.h)
        slope = Image.linear_gradient("L").resize((self.w, max(1, box[3] - box[1])))
        whole = Image.new("L", (self.w, self.h), 128)
        whole.paste(slope.point(lambda v: round(128 + (128 - v) * light)), (0, box[1]))
        grey = ImageChops.add(ImageChops.add(fibre, whole, 1, -128), ImageChops.subtract(lit.point(lambda v: round(v * .55)), dim.point(lambda v: round(v * .28)), 1, 128), 1, -128)
        bands = [ImageChops.add(Image.new("L", self.out.size, c), grey, 1, -128) for c in tone]
        piece = Image.merge("RGB", bands).convert("RGBA")
        piece.putalpha(stencil)
        self.out = Image.alpha_composite(self.out, piece)
        return self

    def cut(self, tone, line=None, ball=None, holes=(), stroke=None, **k): return self.lay(self.shape(line, ball, holes, stroke), color(tone) if isinstance(tone, str) else tone, **k)

    def torn(self, line, tone, core="#fff4e2", by=.012, **k):
        """Torn, not cut: the pale inside of the paper shows along the edge."""
        self.cut(core, rough_line(self.r, line, by * .5, self.wraps and self.w / self.k), **k)
        return self.cut(tone, rough_line(self.r, [(x, y + by) for x, y in line], by * .7, self.wraps and self.w / self.k), shadow=0, edge=.0015)

    def done(self):
        out = self.out.resize((self.w // FINER, self.h // FINER), Image.LANCZOS)
        # What is see-through keeps the colour next to it, so that no dark rim shows when the picture is made smaller.
        solid = out.getchannel("A").point(lambda v: 255 if v > 200 else 0)
        base = Image.new("RGB", out.size, (0, 0, 0))
        filled = Image.new("L", out.size, 0)
        base.paste(out.convert("RGB"), (0, 0), solid)
        filled.paste(solid)
        for radius in (2, 6):
            a = filled.filter(ImageFilter.GaussianBlur(radius))
            b = base.filter(ImageFilter.GaussianBlur(radius))
            px = Image.merge("RGB", [ImageChops.multiply(c, Image.new("L", out.size, 255)) for c in b.split()])
            grown = divided(px, a)
            free = ImageChops.subtract(a.point(lambda v: 255 if v > 3 else 0), filled)
            base.paste(grown, (0, 0), free)
            filled = ImageChops.lighter(filled, free)
        # Further away one colour is enough.
        left = ImageChops.invert(filled)
        base.paste(tuple(base.resize((1, 1), Image.BOX).getpixel((0, 0))), (0, 0) + out.size, left)
        rgb = out.convert("RGB")
        rgb.paste(base, (0, 0), ImageChops.invert(solid))
        rgb.putalpha(out.getchannel("A"))
        return rgb


def divided(px, a):
    """Colour that was mixed with black by `a`, made whole again."""
    data = bytearray(px.tobytes()); al = a.tobytes()
    for i, v in enumerate(al):
        if 3 < v < 255:
            for c in range(3): data[i * 3 + c] = min(255, data[i * 3 + c] * 255 // v)
    return Image.frombytes("RGB", px.size, bytes(data))


def shifted(m, dx, dy, fill=0):
    out = Image.new("L", m.size, 0)
    out.paste(m, (dx, dy))
    if fill: out.paste(m.crop((m.size[0] - dx, 0, m.size[0], m.size[1])), (0, dy)) if dx else None
    return out


def ring(x, y, a, b, turn=0, n=90):
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    return [(x + a * math.cos(t) * c - b * math.sin(t) * s, y + a * math.cos(t) * s + b * math.sin(t) * c) for t in (i * 2 * math.pi / n for i in range(n))]


def smooth(points, n=14, closed=True):
    """A soft line through these points."""
    out, c = [], len(points)
    for i in range(c if closed else c - 1):
        p = [points[(i + k) % c] if closed else points[min(max(i + k, 0), c - 1)] for k in (-1, 0, 1, 2)]
        for j in range(n):
            t = j / n
            out.append(tuple(.5 * (2 * p[1][a] + (p[2][a] - p[0][a]) * t + (2 * p[0][a] - 5 * p[1][a] + 4 * p[2][a] - p[3][a]) * t * t + (3 * p[1][a] - p[0][a] - 3 * p[2][a] + p[3][a]) * t ** 3) for a in (0, 1)))
    if not closed: out.append(points[-1])
    return out


def rough_line(r, line, by, wide=0):
    """The same line, torn. With `wide` it goes on into itself at that distance."""
    n = 512
    a = [r.gauss(0, .8) for _ in range(n)]
    out = []
    for i, (x, y) in enumerate(line):
        f = (x / wide * n) if wide else i * 1.7
        j = int(math.floor(f)); t = f - j
        t = t * t * (3 - 2 * t)
        v = a[j % n] * (1 - t) + a[(j + 1) % n] * t
        out.append((x, y + v * by if y < 1.2 else y))
    return out


def turned(line, x, y, angle, size=1):
    c, s = math.cos(math.radians(angle)) * size, math.sin(math.radians(angle)) * size
    return [(x + a * c - b * s, y + a * s + b * c) for a, b in line]
