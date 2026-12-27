// ---------------------------------------------------------------- following rays through the scene

struct TreeNode { packed_float3 low0; uint at0; packed_float3 high0; uint n0; packed_float3 low1; uint at1; packed_float3 high1; uint n1; };
struct TreeTriangle { packed_float3 a; uint color; packed_float3 u; uint glow; packed_float3 v; uint unused; };
// An object: from the world to its own measure, where its tree is, and its look. flags: 1 mirrored, 2 with clouds of leaves. free: a bit for each lamp
// whose light passes the parts that glow, or the whole object.
struct Solid { float4 inverse[3]; uint nodes; uint triangles; uint flags; float glow; float4 color; uint free_glow[2]; uint free_all[2]; };

struct Found { float t; uint triangle; uint solid; bool back; };

// The four buffers that hold the scene for rays.
struct World { const device Solid *solids; const device TreeNode *top; const device TreeNode *nodes; const device TreeTriangle *triangles; };

static float2 through_box(float3 low, float3 high, float3 o, float3 inverse, float far) {
    float3 a = (low - o) * inverse, b = (high - o) * inverse, near = min(a, b), away = max(a, b);
    return float2(max(max(near.x, near.y), max(near.z, 0.0)), min(min(away.x, away.y), min(away.z, far)));
}
static float3 inverse_of(float3 d) { return 1 / select(d, copysign(float3(1e-9), d), abs(d) < 1e-9); }

static uint stirred(uint3 a, uint3 b) {
    uint h = a.x * 73856093 ^ a.y * 19349663 ^ a.z * 83492791 ^ b.x * 2654435761 ^ b.y * 2246822519 ^ b.z * 3266489917;
    h = (h ^ h >> 16) * 2246822519; h = (h ^ h >> 13) * 3266489917;
    return h ^ h >> 16;
}

// A cloud of leaves stands in the place of a triangle: `a` is its middle, `u` how far it reaches, and `v.x` how many leaves a metre of way through it
// meets. Hundreds of leaves cost no more than one. Which ray gets how deep is chance, but always the same for the same ray, so nothing flickers.
// Returns where the ray ends, or -1.
static float in_cloud(const device TreeTriangle &t, float3 o, float3 d, uint which, float far) {
    const float3 small = 1 / float3(t.u), p = (o - float3(t.a)) * small, q = d * small;
    const float a = dot(q, q), b = dot(p, q), c = dot(p, p) - 1, e = b * b - a * c;
    if (e <= 0) return -1;
    const float root = sqrt(e), to = min((root - b) / a, far), from = max((-root - b) / a, 0.0);
    if (from >= to) return -1;
    const float at = from - log((float(stirred(as_type<uint3>(o), as_type<uint3>(d) + which) >> 8) + 1) / 16777216) / (t.v[0] * length(d));
    return at < to ? at : -1;
}

// The first thing a ray meets, or with `any` just whether it meets one. `front` passes through the backs of one-sided surfaces, as the picture does.
static Found follow(World w, float3 o, float3 d, float far, bool any, bool front, uint lamp = 64) {
    Found out = { far, 0, 0xffffffff, false };
    uint stack[56];
    int sp = 0;
    uint node = 0, nodes = 0, triangles = 0, solid = 0;
    int own = -1;                                          // where the stack of the object's own tree starts, -1 in the tree of objects
    float3 ro = o, rd = d, inv = inverse_of(d);
    bool mirrored = false, free = false, cloudy = false;
    const device TreeNode *tree = w.top;
    for (int step = 0; step < 2048; step++) {
        uint next = 0xffffffff;
        if (node != 0xffffffff) {                          // none after an object that was skipped
            const device TreeNode &n = tree[node];
            float2 a = through_box(n.low0, n.high0, ro, inv, out.t), b = through_box(n.low1, n.high1, ro, inv, out.t);
            bool in0 = a.x <= a.y, in1 = b.x <= b.y;
            for (int side = 0; side < 2; side++) {
                if (side ? !in1 : !in0) continue;
                uint at = side ? n.at1 : n.at0, count = side ? n.n1 : n.n0;
                if (count == 0) {
                    if (next == 0xffffffff) next = at;
                    else {                                       // both: the nearer first
                        uint later = at;
                        if (b.x < a.x) { later = next; next = at; }
                        if (sp < 56) stack[sp++] = later;
                    }
                } else if (own < 0) {
                    for (uint k = 0; k < count; k++) if (sp < 56) stack[sp++] = (at + k) | 0x80000000;
                } else {
                    for (uint k = at; k < at + count; k++) {
                        const device TreeTriangle &t = w.triangles[triangles + k];
                        if (cloudy && t.color >> 26 & 1) {
                            const float z = in_cloud(t, ro, rd, solid * 64 + k, out.t);
                            if (z < 0) continue;
                            out = { z, triangles + k, solid, false };
                            if (any) return out;
                            continue;
                        }
                        float3 u = t.u, v = t.v, p = cross(rd, v), s = ro - float3(t.a);
                        float det = dot(u, p);
                        if (det == 0) continue;
                        float one = 1 / det, x = dot(s, p) * one;
                        float3 q = cross(s, u);
                        float y = dot(rd, q) * one, z = dot(v, q) * one;
                        if (x < 0 || y < 0 || x + y > 1 || z <= 0 || z >= out.t) continue;
                        bool back = (det < 0) != mirrored;
                        if (free && t.color >> 25) continue;
                        if (front && back && !(t.color >> 24 & 1)) continue;
                        out = { z, triangles + k, solid, back && !(t.color >> 24 & 1) };
                        if (any) return out;
                    }
                }
            }
        }
        if (next != 0xffffffff) { node = next; continue; }
        if (sp == own) { own = -1; tree = w.top; ro = o; rd = d; inv = inverse_of(d); }
        if (sp == 0) break;
        uint top = stack[--sp];
        if (own < 0 && top >> 31) {                        // into an object: its tree starts on top of what is still to do
            solid = top & 0x7fffffff;
            const device Solid &i = w.solids[solid];
            if (any && i.glow >= 6) { node = 0xffffffff; continue; }     // light and not a thing: throws no shadow, see PURE_LIGHT in plan.blood
            if (lamp < 64) {
                free = i.free_glow[lamp >> 5] >> (lamp & 31) & 1;
                if (i.free_all[lamp >> 5] >> (lamp & 31) & 1 || (free && i.glow > 0)) { node = 0xffffffff; continue; }
            }
            ro = float3(dot(i.inverse[0], float4(o, 1)), dot(i.inverse[1], float4(o, 1)), dot(i.inverse[2], float4(o, 1)));
            rd = float3(dot(i.inverse[0].xyz, d), dot(i.inverse[1].xyz, d), dot(i.inverse[2].xyz, d));
            inv = inverse_of(rd);
            nodes = i.nodes; triangles = i.triangles; mirrored = i.flags & 1; cloudy = i.flags & 2;
            tree = w.nodes + nodes; node = 0; own = sp;
        } else node = top;
    }
    return out;
}

static uint pack_glow(float3 c) {                            // three numbers of 9 bits with one exponent
    float most = clamp(max3(c), 1e-5, 60000.0);
    c = clamp(c, 0.0, 60000.0);
    int e = max(int(floor(log2(most))) + 1, -15);
    uint3 q = min(uint3(c * exp2(float(9 - e)) + 0.5), 511);
    return q.x | q.y << 9 | q.z << 18 | uint(e + 15) << 27;
}
static float3 unpack_glow(uint p) { return float3(p & 511, p >> 9 & 511, p >> 18 & 511) * exp2(float(p >> 27) - 24); }
static float3 unpack_color(uint p) { float3 c = float3(p & 255, p >> 8 & 255, p >> 16 & 255) / 255; return c * c; }

// The ball folded onto a square, from -1 to 1 on both sides.
#define LOOP _Pragma("clang loop unroll(full)")            // so that the looks in it can all be on their way at once

static float2 fold(float3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    return n.z >= 0 ? n.xy : (1 - abs(n.yx)) * select(float2(-1), float2(1), n.xy >= 0);
}
static float3 unfold(float2 p) {
    float3 n = float3(p, 1 - abs(p.x) - abs(p.y));
    float t = max(-n.z, 0.0);
    n.xy += select(float2(t), float2(-t), n.xy >= 0);
    return normalize(n);
}
static uint pack_way(float3 n) { uint2 q = uint2(saturate(fold(n) * 0.5 + 0.5) * 65535 + 0.5); return q.x | q.y << 16; }
static float3 unpack_way(uint p) { return unfold(float2(p & 65535, p >> 16) / 65535 * 2 - 1); }

// ---------------------------------------------------------------- lamps

// How much of a lamp arrives over a distance, without shadows. A lamp that reaches far is a big one: it has a size, so that the light
// on a wall next to it does not grow without end.
static float lamp_reach(thread const Lamp &l, float3 at, thread float3 &to, thread float &d) {
    to = l.place.xyz - at;
    float d2 = dot(to, to), range2 = l.place.w * l.place.w;
    if (d2 >= range2) return 0;
    d = sqrt(d2);
    to /= max(d, 1e-4);
    float far = d2 / range2, fade = 1 - far * far;
    float size = min(l.place.w * 0.06, 0.5);
    fade = fade * fade / (d2 + size * size);
    if (l.color.w > 1.5) { float e = saturate((dot(-to, l.dir.xyz) - l.dir.w) / max(l.extra.x - l.dir.w, 1e-4)); fade *= e * e * (3 - 2 * e); }
    return fade;
}

// ---------------------------------------------------------------- light probes: what light arrives at the places of a grid

constant int3 PROBES = int3(16, 8, 16);
constant int GRIDS = 6;                                      // as in gpu.c
constant int SIDE = 8, FAR_SIDE = 16;                        // pixels of one probe in the light pictures and in the distance picture, with a border of 1

static int2 probe_tile(constant Globals &g, int3 p, int level) {
    p = (p + g.turned[level].xyz) & (PROBES - 1);
    return int2(p.x + p.z * PROBES.x, p.y + level * PROBES.y);
}

struct ProbeMaps { texture2d<float> soft, sharp, far; sampler s; };

static float2 probe_uv(int2 tile, float3 way, int side, float2 size) {
    return (float2(tile * side) + 1 + (fold(way) * 0.5 + 0.5) * float(side - 2)) / size;
}

// Rougher than this, what comes from all sides is as good as what comes from one, and half the work.
static float dulled(float rough) { return saturate(rough * rough * 4 - 1.25); }
static bool shines(float rough) { return dulled(rough) < 1; }

struct Arriving { float4 soft, sharp; };                       // on the whole surface, and from one side. w: how much can be trusted

// The light of one grid at a place: from the eight probes around it, without those that a wall hides (after "Dynamic Diffuse Global
// Illumination", Majercik and others, 2019). Trust is 0 when no probe sees the place.
// The looks at the eight stand together in front, so that none of them waits for another.
template <bool BOTH> static Arriving probes_at(constant Globals &g, thread const ProbeMaps &m, int grid, float3 at, float3 n, float3 way, float3 side_way) {
    const float gap = g.level[grid].w;
    const float3 off_wall = at + n * gap * 0.22, p = (off_wall - g.level[grid].xyz) / gap;
    const int3 low = clamp(int3(floor(p)), int3(0), PROBES - 2), kept = low + g.turned[grid].xyz;
    const float3 f = saturate(p - float3(low));
    const float2 near_one = 1 / float2(PROBES.x * PROBES.z * SIDE, PROBES.y * GRIDS * SIDE), far_one = near_one * (float(SIDE) / FAR_SIDE);
    const float2 in_soft = 1 + (fold(way) * 0.5 + 0.5) * float(SIDE - 2), in_sharp = BOTH ? 1 + (fold(side_way) * 0.5 + 0.5) * float(SIDE - 2) : 0;
    float4 light[8]; float3 other[8], from[8]; float d[8], seen[8];
    LOOP for (int k = 0; k < 8; k++) {
        const int3 off = int3(k & 1, k >> 1 & 1, k >> 2), q = (kept + off) & (PROBES - 1);
        const float2 tile = float2(q.x + q.z * PROBES.x, q.y + grid * PROBES.y);
        from[k] = off_wall - (g.level[grid].xyz + float3(low + off) * gap);
        d[k] = length(from[k]);
        light[k] = m.soft.sample(m.s, (tile * SIDE + in_soft) * near_one, level(0));
        other[k] = BOTH ? m.sharp.sample(m.s, (tile * SIDE + in_sharp) * near_one, level(0)).rgb : 0;
        seen[k] = m.far.sample(m.s, (tile * FAR_SIDE + 1 + (fold(from[k] / max(d[k], 1e-5)) * 0.5 + 0.5) * float(FAR_SIDE - 2)) * far_one, level(0)).x;
    }
    float whole[8], strict[8], gentle[8], bright[8];
    float4 a = 0, blind = 0; float3 b = 0, blind_b = 0;
    float usual = 0, all = 0;
    LOOP for (int k = 0; k < 8; k++) {
        const float3 part = mix(1 - f, f, float3(k & 1, k >> 1 & 1, k >> 2)), to = n * (gap * 0.22) - from[k];
        const float facing = dot(normalize(to + 1e-6), n) * 0.5 + 0.5, side = dot(to, n), over = max(d[k] - seen[k], 0.0);
        // Nothing may count beyond its part of the cell, or the light would jump where one cell ends and the next begins with other probes.
        const float mine = part.x * part.y * part.z * (facing * facing + 0.05);
        whole[k] = light[k].a < 0.5 ? 0.0 : mine;
        all += mine;                                         // one that stands inside a thing sees nothing either
        // One behind the surface lights its other side. A little behind is allowed, as surfaces are not all flat.
        // Under an open sky it is hundreds of times brighter than in a room, so a probe behind the wall must count for next to nothing. How far the
        // distances differ says little there: a probe that looks over the edge of a roof sees near and far at once, and light would come in at the corner.
        const float spread = min(gap * gap * 0.004, 0.002), c = spread / (spread + over * over), wide = gap * gap * 0.06, e = wide / (wide + over * over);
        strict[k] = smoothstep(-min(gap * 0.2, 0.1), 0.0, side) * c * c * c;
        gentle[k] = smoothstep(-gap * 0.6, gap * 0.1, side) * e * e;
        bright[k] = log2(max(luma(light[k].rgb), 1e-6));
        const float w = whole[k] * (strict[k] + 0.0005);
        blind += float4(light[k].rgb * w, w); blind_b += other[k] * w; usual += bright[k] * w;
    }
    // So strict a choice changes from one place to the next, and one would see its edges. It is only needed where a probe has a light quite unlike the usual one, that of those
    // that see the place, or of all when none does; the others may count as soon as they see the place more or less.
    usual /= max(blind.a, 1e-12);
    LOOP for (int k = 0; k < 8; k++) {
        const float w = whole[k] * mix(gentle[k], strict[k], smoothstep(1.0, 2.5, abs(bright[k] - usual)));
        a += float4(light[k].rgb * w, w); b += other[k] * w;
    }
    // The less this grid sees of the place, as beside a thing that hides all the near probes, the more the next one decides. A place that no probe of any grid sees takes what
    // all around it have, or it would be black.
    const float sure = max(smoothstep(0.0, 0.2, a.a / max(all, 1e-9)), 0.001 * saturate(all * 100));
    a += blind * 0.01; b += blind_b * 0.01;
    const float one = 1 / max(a.a, 1e-12);
    return { float4(a.rgb * one, sure), float4(b * one, sure) };
}
// The finest grid that covers a place, going over into the next one near its edge. Trust is 0 where no grid knows.
static Arriving probe_light(constant Globals &g, thread const ProbeMaps &m, float3 at, float3 n, float3 way, float3 side_way, bool both) {
    float3 a = 0, b = 0;
    float sum = 0, reach = 0;
    for (uint l = 0; l < g.field.x; l++) {
        float3 p = (at - g.level[l].xyz) / g.level[l].w, last = float3(PROBES - 1);
        float inside = min(min(min(p.x, last.x - p.x), min(p.y, last.y - p.y)), min(p.z, last.z - p.z));
        float here = saturate((inside + 0.6) / 0.9);
        reach = max(reach, here);
        here *= 1 - sum;
        if (here <= 0.002) continue;
        Arriving c = both ? probes_at<true>(g, m, int(l), at, n, way, side_way) : probes_at<false>(g, m, int(l), at, n, way, side_way);
        here *= c.soft.a;
        a += c.soft.rgb * here; b += c.sharp.rgb * here; sum += here;
        if (sum > 0.99) break;
    }
    // Within a grid its probes are to be trusted even where they see little of the place: the sky, which would come instead, is far too bright for a room.
    float one = 1 / max(sum, 1e-9), sure = reach * saturate(sum * 1000);
    return { float4(a * one, sure), float4(b * one, sure) };
}

// ---------------------------------------------------------------- filling the probes

struct Hit { float t; uint way; uint color; uint light; };   // t < 0: the back of something. Its last bit: it is a leaf in a cloud. way: the surface's normal, 0xffffffff for the sky
constant uint BACK = 0xffffffff;                             // in place of light: the back of something
// A job is one probe to work out. `jobs` says where it is kept: grid * 2048 + its place there.
// The directions are the same for every probe, evenly over the ball, so that neighbours agree and nothing flickers. gpu.c makes the list.

static float3 probe_place(constant Globals &g, uint probe, thread int3 &p, thread int &level) {
    uint each = uint(PROBES.x * PROBES.y * PROBES.z), k = probe % each;
    level = int(probe / each);
    p = int3(k % PROBES.x, k / PROBES.x % PROBES.y, k / (PROBES.x * PROBES.y));
    p = (p - g.turned[level].xyz) & (PROBES - 1);
    return g.level[level].xyz + float3(p) * g.level[level].w;
}

// The light that lamps and suns throw on a surface, with shadows followed as rays.
static float3 lamps_on(constant Globals &g, World w, const device Lamp *lamps, float3 at, float3 n, float skin) {
    float3 sum = 0;
    for (uint k = 0; k < g.field.y; k++) {
        Lamp l = lamps[k];
        float3 to = -l.dir.xyz;
        float d = 1e5, fade = 1;
        if (l.color.w > 0.5) fade = lamp_reach(l, at, to, d);
        float nl = dot(n, to);
        if (fade * nl <= 0) continue;
        if (l.extra.y >= 0) {
            // Things very close to the lamp do not cast: the same distance as for its shadow picture.
            float far = l.color.w > 0.5 ? d - min(l.place.w * 0.04, 0.4) : d;
            if (far > skin && follow(w, at + n * skin, to, far - skin, true, false, k).solid != 0xffffffff) continue;
        }
        sum += l.color.rgb * fade * nl;
    }
    return sum;
}

// How much of a lamp reaches a place that a ray met, out of the lamp's shadow picture: a few looks, where another ray through the scene costs far more, and plants of a
// Scatter are in it as well. -1: this lamp has no picture there.
static float pictured(constant Globals &g, constant Shadow *all, depth2d_array<float> sun, depth2d_array<float> views, sampler s, Lamp l, int view, float3 p, float3 n, float3 to, float d) {
    if (view < 0) return -1;
    const float slope = sqrt(saturate(1 - pow(dot(n, to), 2.0)));
    if (l.color.w < 0.5) {
        for (uint c = 0; c < g.counts.z; c++) {
            constant Shadow &m = all[c];
            const float3 q = (m.clip * float4(p + n * m.info.x * (0.5 + 1.5 * slope) + to * m.info.x * 0.7, 1)).xyz;
            if (1 - max(abs(q.x), abs(q.y)) < 0.012 || q.z > 0.99) continue;
            const float2 uv = float2(q.x, -q.y) * m.rect.xy + m.rect.zw, by = 0.6 / float2(sun.get_width(), sun.get_height());
            float light = 0;
            LOOP for (int k = 0; k < 4; k++) light += sun.sample_compare(s, uv + by * float2(k & 1 ? 1 : -1, k & 2 ? 1 : -1), uint(m.info.y), q.z, level(0));
            return light / 4;
        }
        return -1;
    }
    if (l.color.w < 1.5) {                                   // a point lamp: six views, x -x y -y z -z
        const float3 v = -to, a = abs(v);
        view += a.x >= a.y && a.x >= a.z ? (v.x > 0 ? 0 : 1) : a.y >= a.z ? (v.y > 0 ? 2 : 3) : (v.z > 0 ? 4 : 5);
    }
    constant Shadow &m = all[view];
    const float texel = m.info.x * d;
    float4 q = m.clip * float4(p + n * texel * (0.8 + 2.0 * slope) + to * texel * 1.5, 1);
    if (q.w <= 0) return -1;
    q.xyz /= q.w;
    const float2 uv = float2(q.x, -q.y) * m.rect.xy + m.rect.zw, by = 0.6 / float2(views.get_width(), views.get_height());
    float light = 0;
    LOOP for (int k = 0; k < 4; k++) light += views.sample_compare(s, uv + by * float2(k & 1 ? 1 : -1, k & 2 ? 1 : -1), uint(m.info.y), q.z, level(0));
    return light / 4;
}
struct Pictures { constant int4 *of; constant Shadow *all; depth2d_array<float> sun, views; sampler s; };
struct NoPictures {};
static float3 lamps_shown(constant Globals &g, World w, thread const NoPictures &, const device Lamp *lamps, float3 at, float3 n, float skin) { return lamps_on(g, w, lamps, at, n, skin); }
static float3 lamps_shown(constant Globals &g, World w, thread const Pictures &m, const device Lamp *lamps, float3 at, float3 n, float skin) {
    float3 sum = 0;
    for (uint k = 0; k < g.field.y; k++) {
        const Lamp l = lamps[k];
        float3 to = -l.dir.xyz;
        float d = 1e5, fade = 1;
        if (l.color.w > 0.5) fade = lamp_reach(l, at, to, d);
        const float nl = dot(n, to);
        if (fade * nl <= 0) continue;
        if (l.extra.y >= 0) {
            const float free = pictured(g, m.all, m.sun, m.views, m.s, l, m.of[k / 4][k % 4], at, n, to, d), far = l.color.w > 0.5 ? d - min(l.place.w * 0.04, 0.4) : d;
            if (free >= 0) fade *= free;
            else if (far > skin && follow(w, at + n * skin, to, far - skin, true, false, k).solid != 0xffffffff) continue;
        }
        sum += l.color.rgb * fade * nl;
    }
    return sum;
}

// What one ray finds, with the light that lamps, the sky and glowing things send back along it at once.
static Hit first_light(constant Globals &g, World w, thread const Pictures &pictures, const device Lamp *lamps, float3 o, float3 d) {
    Found f = follow(w, o, d, 1e5, false, false);
    if (f.solid == 0xffffffff) return { 1e5, 0xffffffff, 0, pack_glow(sky_light(g, d) * (g.sun_dir.w > 0 ? g.sun_dir.w : 1)) };
    if (f.back) return { -f.t, 0, 0, BACK };
    const device Solid &s = w.solids[f.solid];
    const device TreeTriangle &t = w.triangles[f.triangle];
    float3 n = cross(float3(t.u), float3(t.v));
    n = normalize(s.inverse[0].xyz * n.x + s.inverse[1].xyz * n.y + s.inverse[2].xyz * n.z);
    const bool leaf = t.color >> 26 & 1;
    if (leaf) {                                            // one in a cloud: it looks anywhere
        const uint h = stirred(as_type<uint3>(o), as_type<uint3>(d));
        n = unfold(float2(h & 65535, h >> 16) / 65535 * 2 - 1);
    }
    if (dot(n, d) > 0) n = -n;
    float3 color = min(unpack_color(t.color) * s.color.rgb, 0.92), at = o + d * f.t;
    float3 light = color * lamps_shown(g, w, pictures, lamps, at, n, 0.002 + f.t * 1e-4);
    if (!(s.flags & 4)) light += (unpack_glow(t.glow) + unpack_color(t.color) * s.color.rgb * s.glow) * glow_by(g);     // else it is a Shine, or stands for a lamp
    if (leaf) {                                            // light falls through it as well, and comes out yellower: as leaf_light, through a leaf like most
        const float3 through = color * float3(0.98, 0.86, 0.34);
        light += through * lamps_shown(g, w, pictures, lamps, at, -n, 0.002 + f.t * 1e-4);
        color += through;
    }
    return { as_type<float>((as_type<uint>(f.t) & ~1u) | leaf), pack_way(n), pack_glow(color), pack_glow(min(light, 250.0)) };
}

// A thing that glows lights what is around it: a window, a shop, the head of a street lamp. From far away it is so small that hardly a ray of a probe meets it, and
// the next probe's ray misses it, which gives spots. So those that matter most are asked one by one. They stand behind the lamps in the same buffer, as many as many.w says.
struct Shine { float4 at; float4 light; float4 way; float4 half_size; };       // at.w: its area / pi. light.w: which solid. way: where its flat part looks; w: the area of that. half_size.w: the area that all sides see
constant uint SHINES = 256;                                  // as in gpu.c

// What one of them sends to a place: the way to it, and its light as one number. Nothing when that is less than `least`: by day nobody sees a lit window beside the sky.
static float4 shine_seen(World w, const device Shine &s, float3 o, float least) {
    const float3 to = s.at.xyz - o;
    const float dd = dot(to, to), d = sqrt(dd), size = length(s.half_size.xyz);
    const float3 way = to / max(d, 1e-4);
    const float3 light = s.light.rgb * ((max(-dot(way, s.way.xyz), 0.0) * s.way.w + s.half_size.w) / (M_PI_F * (dd + s.at.w)));
    if (max3(light) < least) return 0;
    const uint looks = size > d * 0.12 ? 4 : 1;              // a large one may be half hidden
    float seen = 0;
    LOOP for (uint k = 0; k < looks; k++) {
        const float3 side = looks == 1 ? float3(0) : float3(k & 1 ? 0.5 : -0.5, k & 2 ? 0.5 : -0.5, k == 1 || k == 2 ? 0.5 : -0.5), p = to + side * s.half_size.xyz;
        const float far = length(p);
        const Found f = follow(w, o, p / max(far, 1e-4), far + size, false, false);
        seen += f.solid == as_type<uint>(s.light.w) || f.solid == 0xffffffff || f.t >= far * 0.999 - 0.01;
    }
    return seen > 0 ? float4(way, as_type<float>(pack_glow(light * (seen / float(looks))))) : 0;
}

kernel void cs_trace(uint3 id [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], constant int4 *shown [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                     const device Solid *solids [[buffer(3)]], const device TreeNode *top [[buffer(4)]], const device TreeNode *nodes [[buffer(5)]], const device TreeTriangle *triangles [[buffer(6)]],
                     const device Lamp *lamps [[buffer(7)]], const device packed_float4 *ways [[buffer(8)]], const device uint *jobs [[buffer(9)]], device Hit *hits [[buffer(10)]],
                     depth2d_array<float> sun [[texture(0)]], depth2d_array<float> views [[texture(1)]], sampler compare [[sampler(0)]]) {
    if (id.x >= g.field.z) return;
    int3 p; int level;
    float3 o = probe_place(g, jobs[id.y], p, level);
    hits[id.y * g.field.z + id.x] = first_light(g, World { solids, top, nodes, triangles }, Pictures { shown, shadows, sun, views, compare }, lamps, o, float4(ways[id.x]).xyz);
}

// What each ray brings back of the light that the last round found where it hit. The light thrown at once is in the pictures of cs_first.
kernel void cs_bounce(uint3 id [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], const device Hit *hits [[buffer(1)]], const device packed_float4 *ways [[buffer(2)]], const device uint *jobs [[buffer(3)]], device uint *light [[buffer(4)]],
                      texture2d<float> soft [[texture(0)]], texture2d<float> far [[texture(1)]], sampler s [[sampler(0)]]) {
    if (id.x >= g.field.z) return;
    uint at = id.y * g.field.z + id.x;
    Hit h = hits[at];
    if (h.t < 0 || h.way == 0xffffffff) { light[at] = h.t < 0 ? BACK : 0; return; }
    int3 p; int level;
    float3 o = probe_place(g, jobs[id.y], p, level), d = float4(ways[id.x]).xyz, n = unpack_way(h.way);
    ProbeMaps m = { soft, soft, far, s };
    float4 more = probe_light(g, m, o + d * h.t, n, n, n, false).soft;
    light[at] = pack_glow(unpack_glow(h.color) * more.rgb * more.a);
}

// The direction a pixel of a probe's square stands for. Border pixels repeat the pixel over the edge, so that reading between pixels is seamless.
static float3 tile_way(uint2 id, int side) {
    float2 q = (float2(id) - 0.5) / float(side - 2) * 2 - 1;
    if (abs(q.x) > 1) q = float2(sign(q.x) * 2 - q.x, -q.y);
    if (abs(q.y) > 1) q = float2(-q.x, sign(q.y) * 2 - q.y);
    return unfold(q);
}

// The pixel of the light pictures for one pixel of a job's square.
static uint2 tile_place(uint job, uint2 id, int side) {
    uint k = job % 2048, level = job / 2048;
    return uint2(int2(k % PROBES.x + k / (PROBES.x * PROBES.y) * PROBES.x, k / PROBES.x % PROBES.y + level * PROBES.y) * side) + id;
}

// The sum over all rays for one pixel of a probe's square: from the whole half ball, and for reflections only from about one side.
struct Sums { float3 a, b; float2 total; };
static void add_ray(thread Sums &s, float c, uint light) {
    if (c <= 0 || light == BACK) return;
    float3 x = unpack_glow(light);
    s.a += x * c; s.total.x += c;
    c *= c; c *= c; c *= c; c *= c;
    s.b += x * c; s.total.y += c;
}

// The light that comes straight from lamps, the sky, glowing things, and the places they shine on. One group of threads for each job.
// Mostly the rays of cs_trace are enough. In a closed room nearly all light may come from a window and a patch of sun on the floor, though, which a few
// of them hit and the next probe's do not: the ceiling would get spots. Such a probe sends FINE more. Not one between leaves: light comes there through a
// thousand gaps on all sides, nothing around it is flat enough to show a spot, and in a wood all of them would ask, for ten times the work. field.w: how many of the first
// jobs may not, for now, above that whether things move, and a number that is another one in every picture.
// Four threads for each place of the picture that comes out, as a group is only done when its last ray is: with 64 of them each had eight long ways to go one
// after another, and all the other probes were waiting for that.
constant uint FINE = 1024;                                   // as in gpu.c. Their directions follow those of cs_trace in `ways`
constant uint MANY = 4 * SIDE * SIDE, ROW = 16;              // threads, and how many of them add up what as many others found
kernel void cs_first(uint one [[thread_index_in_threadgroup]], uint3 group [[threadgroup_position_in_grid]], constant Globals &g [[buffer(0)]], constant int4 *shown [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                     const device Solid *solids [[buffer(3)]], const device TreeNode *top [[buffer(4)]], const device TreeNode *nodes [[buffer(5)]], const device TreeTriangle *triangles [[buffer(6)]],
                     const device Lamp *lamps [[buffer(7)]], const device packed_float4 *ways [[buffer(8)]], const device uint *jobs [[buffer(9)]], const device Hit *hits [[buffer(10)]],
                     depth2d_array<float> sun [[texture(0)]], depth2d_array<float> views [[texture(1)]], sampler compare [[sampler(0)]],
                     texture2d<float, access::write> soft [[texture(2)]], texture2d<float, access::write> sharp [[texture(3)]]) {
    threadgroup float4 part[MANY], row[ROW];
    threadgroup uint fine[FINE];
    threadgroup float4 shone[SHINES];
    uint rays = g.field.z, first = group.x * rays;
    float4 sum = 0;                                          // light, its square, backs, leaves
    for (uint k = one; k < rays; k += MANY) {
        uint l = hits[first + k].light;
        if (l == BACK) { sum.z++; continue; }
        float x = luma(unpack_glow(l));
        sum += float4(x, x * x, 0, as_type<uint>(hits[first + k].t) & 1);
    }
    part[one] = sum;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    sum = 0;
    if (one < ROW) {
        for (uint k = 0; k < MANY; k += ROW) sum += part[one + k];
        row[one] = sum;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    sum = 0;
    for (uint k = 0; k < ROW; k++) sum += row[k];
    const bool few = g.field.w >> 16 & 1;                    // things move: soon this probe is done again, and until then half is enough
    uint lot = jobs[group.x] * 2654435761u ^ uint(g.field.w >> 17) * 40503u;
    lot = (lot ^ lot >> 15) * 2246822519u;
    const bool waits = few && (lot ^ lot >> 13) & 3;         // and one of four of them in one picture. The others keep what they have: with fewer rays the light would flicker
    const uint count = few ? FINE / 2 : FINE, start = few ? rays + FINE : rays;
    float good = sum.z * 5 < rays ? 1 : 0;                   // a probe that sees many backs stands inside of something
    bool more = group.x >= (g.field.w & 0xffff) && good > 0 && sum.w * 5 < rays && sum.x * sum.x <= 48 * sum.y;   // as if fewer than 48 rays brought all the light, or none did
    if (more && waits) return;
    if (more) {
        int3 p; int level;
        float3 o = probe_place(g, jobs[group.x], p, level);
        World w = { solids, top, nodes, triangles };
        for (uint k = one; k < count; k += MANY) fine[k] = first_light(g, w, Pictures { shown, shadows, sun, views, compare }, lamps, o, float4(ways[start + k]).xyz).light;
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
    const uint shines = min(g.many.w, SHINES);
    if (shines && good > 0) {
        int3 p; int level;
        const float3 o = probe_place(g, jobs[group.x], p, level);
        const float least = 1e-5 + 5e-4 * luma(g.horizon.rgb);
        for (uint k = one; k < shines; k += MANY) shone[k] = shine_seen(World { solids, top, nodes, triangles }, ((const device Shine *)(lamps + g.field.y))[k], o, least);
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
    if (one >= SIDE * SIDE) return;
    const uint2 id = uint2(one % SIDE, one / SIDE);
    float3 n = tile_way(id, SIDE);
    Sums s = { 0, 0, 0 };
    if (more) for (uint k = 0; k < count; k++) add_ray(s, dot(n, float4(ways[start + k]).xyz), fine[k]);
    else for (uint k = 0; k < rays; k++) add_ray(s, dot(n, float4(ways[k]).xyz), hits[first + k].light);
    s.a /= max(s.total.x, 1e-4); s.b /= max(s.total.y, 1e-4);
    if (good > 0) for (uint k = 0; k < shines; k++) {
        const uint light = as_type<uint>(shone[k].w);
        float c = dot(n, shone[k].xyz);
        if (light == 0 || c <= 0) continue;
        const float3 x = unpack_glow(light) * c;
        s.a += x;
        const float c3 = c * c * c, c7 = c3 * c3 * c;
        s.b += x * (c7 * c7 * c * 8.5);                      // of all rays about one in 34 counts for the narrow one, and one in 4 for the wide one
    }
    uint2 to = tile_place(jobs[group.x], id, SIDE);
    soft.write(float4(s.a, good), to);
    sharp.write(float4(s.b, good), to);
}

// That, and what cs_bounce found. The first round of a new scene has nothing of the second kind yet.
kernel void cs_gather(uint3 id [[thread_position_in_threadgroup]], uint3 group [[threadgroup_position_in_grid]], constant Globals &g [[buffer(0)]], const device uint *light [[buffer(1)]],
                      const device packed_float4 *ways [[buffer(2)]], const device uint *jobs [[buffer(3)]], texture2d<float> first_soft [[texture(0)]], texture2d<float> first_sharp [[texture(1)]],
                      texture2d<float, access::write> soft [[texture(2)]], texture2d<float, access::write> sharp [[texture(3)]]) {
    uint rays = g.field.z, first = group.x * rays;
    float3 n = tile_way(id.xy, SIDE);
    Sums s = { 0, 0, 0 };
    if (g.field.w > 0) for (uint k = 0; k < rays; k++) add_ray(s, dot(n, float4(ways[k]).xyz), light[first + k]);
    uint2 to = tile_place(jobs[group.x], id.xy, SIDE);
    soft.write(first_soft.read(to) + float4(s.a / max(s.total.x, 1e-4), 0), to);
    sharp.write(first_sharp.read(to) + float4(s.b / max(s.total.y, 1e-4), 0), to);
}

kernel void cs_far(uint3 id [[thread_position_in_threadgroup]], uint3 group [[threadgroup_position_in_grid]], constant Globals &g [[buffer(0)]], const device Hit *hits [[buffer(1)]],
                   const device packed_float4 *ways [[buffer(2)]], const device uint *jobs [[buffer(3)]], texture2d<float, access::write> far [[texture(0)]]) {
    uint rays = g.field.z, first = group.x * rays;
    float3 n = tile_way(id.xy, FAR_SIDE);
    float most = g.level[jobs[group.x] / 2048].w * 2.2, total = 0;
    // A mean that leans to what is near. Over the edge of a roof some rays go far: with a plain mean the roof would lie deeper than the room below it.
    const float lean = 6 / g.level[jobs[group.x] / 2048].w;
    float sum = 0;
    for (uint k = 0; k < rays; k++) {
        float c = dot(n, float4(ways[k]).xyz);
        if (c <= 0.8) continue;
        // One looks through a crown, between its leaves: they hide a place only where nothing else is seen. Or the ground under a tree would have dark patches, where
        // all the probes around are above the lowest leaves.
        const float w = pow(c, 40.0) * (as_type<uint>(hits[first + k].t) & 1 ? 0.02 : 1.0);
        sum += exp(-lean * min(abs(hits[first + k].t), most)) * w; total += w;
    }
    far.write(float4(-log(max(sum / max(total, 1e-5), 1e-9)) / lean, 0, 0, 1), tile_place(jobs[group.x], id.xy, FAR_SIDE));
}
