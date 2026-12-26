"""Shapes, pictures and .glb files for make.py. Standard library only.

Metres, y up, counter-clockwise from outside. A mesh is a list of corner groups: smooth normals inside a
group come from the shape itself, so rounded edges look round.
"""
import array, json, math, random, struct, zlib


def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, k): return (a[0] * k, a[1] * k, a[2] * k)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(a):
    n = math.sqrt(dot(a, a))
    return mul(a, 1 / n) if n > 1e-12 else (0.0, 1.0, 0.0)


class Mesh:
    """Points, normals, picture coordinates in metres, and triangles."""

    def __init__(self):
        self.p, self.n, self.uv, self.t = [], [], [], []

    def point(self, p, n, uv):
        self.p.append(p); self.n.append(n); self.uv.append(uv)
        return len(self.p) - 1

    def grid(self, rows):
        """Joins rows of point numbers with quads. Turns each so that it faces along its normals."""
        for a, b in zip(rows, rows[1:]):
            for i in range(len(a) - 1):
                self.quad(a[i], a[i + 1], b[i + 1], b[i])

    def quad(self, a, b, c, d):
        self.tri(a, b, c); self.tri(a, c, d)

    def tri(self, a, b, c):
        p, q, r = self.p[a], self.p[b], self.p[c]
        face = cross(sub(q, p), sub(r, p))
        if dot(face, face) < 1e-18: return
        out = add(add(self.n[a], self.n[b]), self.n[c])
        self.t.append((a, b, c) if dot(face, out) >= 0 else (a, c, b))

    def join(self, other):
        k = len(self.p)
        self.p += other.p; self.n += other.n; self.uv += other.uv
        self.t += [(a + k, b + k, c + k) for a, b, c in other.t]
        return self

    def move(self, x=0, y=0, z=0):
        self.p = [(p[0] + x, p[1] + y, p[2] + z) for p in self.p]
        return self

    def turn(self, axis, degrees):
        s, c = math.sin(math.radians(degrees)), math.cos(math.radians(degrees))
        f = {'x': lambda v: (v[0], v[1] * c - v[2] * s, v[1] * s + v[2] * c),
             'y': lambda v: (v[0] * c + v[2] * s, v[1], -v[0] * s + v[2] * c),
             'z': lambda v: (v[0] * c - v[1] * s, v[0] * s + v[1] * c, v[2])}[axis]
        self.p = [f(p) for p in self.p]; self.n = [f(n) for n in self.n]
        return self

    def bend(self, f):
        """Moves every point with f, and works out the normals again from the triangles."""
        self.p = [f(p) for p in self.p]
        return self.smooth()

    def smooth(self):
        """Normals from the triangles, shared by all points at the same place whose normals were alike."""
        near = {}
        key = lambda i: tuple(round(x, 5) for x in self.p[i])
        for a, b, c in self.t:
            face = cross(sub(self.p[b], self.p[a]), sub(self.p[c], self.p[a]))
            for i in (a, b, c): near.setdefault(key(i), []).append((face, i))
        old, new = self.n, []
        for i in range(len(self.p)):
            total = (0.0, 0.0, 0.0)
            for face, j in near.get(key(i), []):
                if dot(old[i], old[j]) > 0.6: total = add(total, face)
            new.append(unit(total) if dot(total, total) > 0 else old[i])
        self.n = new
        return self


def box(w, h, d, r=0.01, steps=3, soft=0.0, cells=1):
    """A box with rounded edges, standing on y = 0. `soft` blows its faces up like a cushion by so many metres."""
    r = min(r, w / 2 - 1e-4, h / 2 - 1e-4, d / 2 - 1e-4)
    half = (w / 2, h / 2, d / 2)
    m = Mesh()

    def line(k):
        """Places along one axis: around the rounded edge, across, around the other edge."""
        inner = half[k] - r
        out = [(-inner, -math.tan(math.pi / 4 * (1 - i / steps))) for i in range(steps + 1)]
        out += [(-inner + 2 * inner * i / cells, 0.0) for i in range(1, cells)]
        return out + [(-a, -b) for a, b in reversed(out[:steps + 1])]

    for axis in range(3):
        u, v = [(2, 1), (0, 2), (0, 1)][axis]
        for side in (-1, 1):
            rows = []
            for a, na in line(u):
                row = []
                for b, nb in line(v):
                    n = [0.0, 0.0, 0.0]
                    n[axis], n[u], n[v] = float(side), na, nb
                    n = unit(n)
                    c = [0.0, 0.0, 0.0]
                    c[axis], c[u], c[v] = side * (half[axis] - r), a, b
                    p = add(c, mul(n, r))
                    if soft:
                        # The same for both sides of an edge, so that no gap opens there.
                        flat = [max(0.0, 1 - (p[k] / half[k]) ** 2) ** 0.7 for k in range(3)]
                        p = tuple(p[k] + n[k] * soft * flat[(k + 1) % 3] * flat[(k + 2) % 3] for k in range(3))
                    # The picture goes on around the edge, so that wood and cloth do not smear.
                    uv = (a + r * na * 0.8, -(b + r * nb * 0.8)) if axis != 1 else (a + r * na * 0.8, b + r * nb * 0.8)
                    row.append(m.point(p, n, uv))
                rows.append(row)
            m.grid(rows)
    if soft: m.smooth()
    return m.move(y=h / 2)


def grain_along(m, axis):
    """Lets wood fibres run along an axis of a board."""
    a, b = [k for k in range(3) if k != axis]
    m.uv = [(p[a] + p[b], p[axis]) for p in m.p]
    return m


def lathe(profile, around=48, sharp=35):
    """Turns (radius, height) points around the y axis. Corners sharper than `sharp` degrees stay sharp."""
    m = Mesh()
    parts, length = [], 0.0
    lean = []
    for (r0, y0), (r1, y1) in zip(profile, profile[1:]):
        k = math.hypot(r1 - r0, y1 - y0) or 1.0
        lean.append(((y1 - y0) / k, -(r1 - r0) / k, k))
    ends = []
    for i in range(len(profile)):
        before = lean[i - 1] if i > 0 else None
        after = lean[i] if i < len(lean) else None
        if before and after and before[0] * after[0] + before[1] * after[1] > math.cos(math.radians(sharp)):
            n = (before[0] + after[0], before[1] + after[1])
            before = after = (n[0] / math.hypot(*n), n[1] / math.hypot(*n))
        ends.append((before, after))
    for i, (_, _, k) in enumerate(lean):
        rows = []
        for (r, y), n, along in ((profile[i], ends[i][1], length), (profile[i + 1], ends[i + 1][0], length + k)):
            wide = max(profile[i][0], profile[i + 1][0], 0.001)
            rows.append([m.point((r * math.cos(a), y, r * math.sin(a)), (n[0] * math.cos(a), n[1], n[0] * math.sin(a)), (wide * a, -along))
                         for a in (2 * math.pi * j / around for j in range(around + 1))])
        m.grid(rows)
        length += k
    return m


def rounded(points, r, steps=4):
    """A profile whose inner corners are rounded with radius r."""
    out = [points[0]]
    for a, b, c in zip(points, points[1:], points[2:]):
        u, v = (a[0] - b[0], a[1] - b[1]), (c[0] - b[0], c[1] - b[1])
        lu, lv = math.hypot(*u), math.hypot(*v)
        k = min(r, lu * 0.45, lv * 0.45)
        p, q = (b[0] + u[0] / lu * k, b[1] + u[1] / lu * k), (b[0] + v[0] / lv * k, b[1] + v[1] / lv * k)
        for i in range(steps + 1):
            t = i / steps
            out.append(tuple((1 - t) ** 2 * p[j] + 2 * t * (1 - t) * b[j] + t * t * q[j] for j in (0, 1)))
    return out + [points[-1]]


def leg(x, z, y0, y1, top, foot, lean_x=0.0, lean_z=0.0, around=24):
    """A round leg from the floor up to (x, y1, z), thinner at the foot, which stands out by lean."""
    e = 0.004
    m = lathe([(0, 0), (foot - e, 0), (foot, e), (top, 1 - e), (top - e, 1), (0, 1)], around, 50)
    m.p = [(x + p[0] + lean_x * (1 - p[1]), y0 + p[1] * (y1 - y0), z + p[2] + lean_z * (1 - p[1])) for p in m.p]
    m.uv = [(u, v * (y1 - y0)) for u, v in m.uv]
    return m


def tube(path, r, around=16, closed=False):
    """A round bar along a path."""
    m, rows, length = Mesh(), [], 0.0
    side = None
    for i, p in enumerate(path):
        a, b = path[max(i - 1, 0)], path[min(i + 1, len(path) - 1)]
        d = unit(sub(b, a))
        if side is None: side = unit(cross(d, (0, 0, 1) if abs(d[2]) < 0.9 else (1, 0, 0)))
        side = unit(sub(side, mul(d, dot(side, d))))
        up = cross(d, side)
        if i: length += math.dist(p, path[i - 1])
        rr = r(i / (len(path) - 1)) if callable(r) else r
        rows.append([m.point(add(p, mul(n, rr)), n, (rr * t, -length)) for t in (2 * math.pi * j / around for j in range(around + 1))
                     for n in [add(mul(side, math.cos(t)), mul(up, math.sin(t)))]])
    m.grid(rows)
    for row, k in ((rows[0], -1), (rows[-1], 1)):
        a, b = (path[1], path[0]) if k < 0 else (path[-2], path[-1])
        n = unit(sub(b, a))
        middle = m.point(b, n, (0, 0))
        ring = [m.point(m.p[i], n, (0, 0)) for i in row]
        for i, j in zip(ring, ring[1:]): m.tri(middle, i, j)
    return m


def sheet(rows, normals=None):
    """A surface through rows of points, one side only."""
    m = Mesh()
    grid = []
    for i, row in enumerate(rows):
        line = []
        for j, p in enumerate(row):
            a, b = rows[max(i - 1, 0)][j], rows[min(i + 1, len(rows) - 1)][j]
            c, d = row[max(j - 1, 0)], row[min(j + 1, len(row) - 1)]
            line.append(m.point(p, unit(cross(sub(b, a), sub(d, c))), (j / (len(row) - 1), 1 - i / (len(rows) - 1))))
        grid.append(line)
    m.grid(grid)
    return m


# Pictures

def png(w, h, rows, channels=3):
    def chunk(kind, data): return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    kind = {1: 0, 3: 2, 4: 6}[channels]
    raw = b''.join(b'\1' + bytes(((row[i] - (row[i - channels] if i >= channels else 0)) & 255) for i in range(len(row))) for row in rows)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, kind, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')


class Noise:
    """Smooth noise that repeats after `nx` by `ny` cells."""

    def __init__(self, nx, ny, seed):
        dice = random.Random(seed)
        self.nx, self.ny = nx, ny
        self.v = [[dice.random() for _ in range(nx)] for _ in range(ny)]

    def at(self, u, v):
        x, y = u * self.nx, v * self.ny
        i, j = math.floor(x), math.floor(y)
        fx, fy = x - i, y - j
        fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
        a, b = self.v[j % self.ny], self.v[(j + 1) % self.ny]
        i0, i1 = i % self.nx, (i + 1) % self.nx
        return (a[i0] * (1 - fx) + a[i1] * fx) * (1 - fy) + (b[i0] * (1 - fx) + b[i1] * fx) * fy


def srgb(x):
    x = min(max(x, 0.0), 1.0)
    return 12.92 * x if x <= 0.0031308 else 1.055 * x ** (1 / 2.4) - 0.055


def linear(color):
    """#rrggbb to the numbers glTF wants."""
    v = [int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return [round(x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4, 5) for x in v]


def paint(w, h, f):
    """A colour picture. f(u, v) gives red, green, blue from 0 to 255."""
    rows = []
    for y in range(h):
        row = bytearray()
        for x in range(w): row += bytes(min(max(int(c + 0.5), 0), 255) for c in f((x + 0.5) / w, (y + 0.5) / h))
        rows.append(row)
    return png(w, h, rows)


def bumps(w, h, f, strength):
    """A normal map from heights that repeat at the edges."""
    z = [[f((x + 0.5) / w, (y + 0.5) / h) for x in range(w)] for y in range(h)]
    rows = []
    for y in range(h):
        row = bytearray()
        for x in range(w):
            n = unit(((z[y][x - 1] - z[y][(x + 1) % w]) * strength, (z[(y + 1) % h][x] - z[y - 1][x]) * strength, 1.0))
            row += bytes(int(c * 127.5 + 128) for c in n)
        rows.append(row)
    return png(w, h, rows)


# Files

class File:
    """Collects parts by material and writes one .glb."""

    def __init__(self, name):
        self.name, self.parts, self.materials, self.pictures = name, {}, [], []

    def material(self, name, color='#ffffff', rough=0.8, metal=0.0, picture=None, bump=None, size=1.0, glow=None, strength=1.0, glow_map=None, two_sided=False, bump_scale=1.0):
        """`size` is how many metres a picture is wide and high."""
        size = size if isinstance(size, tuple) else (size, size)
        m = {'name': name, 'pbrMetallicRoughness': {'baseColorFactor': linear(color) + [1.0], 'metallicFactor': metal, 'roughnessFactor': rough}}
        if picture: m['pbrMetallicRoughness']['baseColorTexture'] = {'index': self.picture(picture)}
        if bump: m['normalTexture'] = {'index': self.picture(bump), 'scale': bump_scale}
        if glow:
            m['emissiveFactor'] = linear(glow)
            if glow_map: m['emissiveTexture'] = {'index': self.picture(glow_map)}
            if strength != 1: m['extensions'] = {'KHR_materials_emissive_strength': {'emissiveStrength': strength}}
        if two_sided: m['doubleSided'] = True
        self.materials.append(m)
        self.parts[name] = (Mesh(), size, len(self.materials) - 1)
        return name

    def picture(self, data):
        if data not in self.pictures: self.pictures.append(data)
        return self.pictures.index(data)

    def put(self, material, *meshes):
        for m in meshes: self.parts[material][0].join(m)

    def write(self, path, stand=True):
        every = [p for m, _, _ in self.parts.values() for p in m.p]
        if stand:
            low, high = [min(p[k] for p in every) for k in range(3)], [max(p[k] for p in every) for k in range(3)]
            assert abs(low[1]) < 0.002, '%s stands at %.4f' % (self.name, low[1])
            shift = (-(low[0] + high[0]) / 2, -low[1], -(low[2] + high[2]) / 2)
        else: shift = (0, 0, 0)
        blob, views, accessors, primitives = bytearray(), [], [], []

        def view(data, target=None):
            while len(blob) % 4: blob.append(0)
            views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(data), **({'target': target} if target else {})})
            blob.extend(data)
            return len(views) - 1

        def numbers(data, count, kind, component, **more):
            target = 34963 if kind == 'SCALAR' else 34962
            if component == 5126: data = struct.pack('<%df' % len(data), *data)
            accessors.append({'bufferView': view(data, target), 'componentType': component, 'count': count, 'type': kind, **more})
            return len(accessors) - 1

        for m, size, material in self.parts.values():
            if not m.t: continue
            p = [add(x, shift) for x in m.p]
            flat = array.array('f', [c for x in p for c in x])
            low, high = [min(flat[k::3]) for k in range(3)], [max(flat[k::3]) for k in range(3)]
            wide = len(p) > 65535
            corners = array.array('I' if wide else 'H', [i for t in m.t for i in t])
            attributes = {'POSITION': numbers(flat, len(p), 'VEC3', 5126, min=low, max=high),
                          'NORMAL': numbers([c for n in m.n for c in unit(n)], len(p), 'VEC3', 5126)}
            if any(k in json.dumps(self.materials[material]) for k in ('Texture"',)):
                attributes['TEXCOORD_0'] = numbers([c for u, v in m.uv for c in (u / size[0], v / size[1])], len(p), 'VEC2', 5126)
            primitives.append({'attributes': attributes, 'material': material,
                               'indices': numbers(corners.tobytes(), len(corners), 'SCALAR', 5125 if wide else 5123)})
        images = [{'bufferView': view(data), 'mimeType': 'image/png'} for data in self.pictures]
        doc = {'asset': {'version': '2.0', 'generator': 'samples/models/make.py'}, 'scene': 0, 'scenes': [{'nodes': [0]}],
               'nodes': [{'mesh': 0, 'name': self.name}], 'meshes': [{'name': self.name, 'primitives': primitives}],
               'materials': self.materials, 'accessors': accessors, 'bufferViews': views}
        if images:
            doc['images'], doc['samplers'] = images, [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}]
            doc['textures'] = [{'source': i, 'sampler': 0} for i in range(len(images))]
        if any('extensions' in m for m in self.materials): doc['extensionsUsed'] = ['KHR_materials_emissive_strength']
        while len(blob) % 4: blob.append(0)
        doc['buffers'] = [{'byteLength': len(blob)}]
        text = json.dumps(doc, separators=(',', ':')).encode()
        text += b' ' * (-len(text) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(text) + len(blob)))
            f.write(struct.pack('<II', len(text), 0x4E4F534A) + text + struct.pack('<II', len(blob), 0x004E4942) + blob)
        size = [max(p[k] for p in every) - min(p[k] for p in every) for k in range(3)]
        print('%-14s %.2f x %.2f x %.2f m, %6d triangles, %4d KB' % ((self.name,) + tuple(size) + (sum(len(m.t) for m, _, _ in self.parts.values()), (28 + len(text) + len(blob)) // 1024)))
