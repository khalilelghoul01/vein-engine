// ---------------------------------------------------------------- what each pixel shows, before any light

// All that light needs to know, so that each pixel is lit once however many triangles there are.
// ways: normal with the fine relief, then without, both folded. base: colour as square roots, and roughness. what: 1 + the instance, 0 is
// nothing, then 6 bits how metallic or LEAF, 6 bits how open small dents are. glow: its own light, or what a leaf lets through.
struct Thing { float4 ways [[color(0)]]; float4 base [[color(1)]]; uint what [[color(2)]]; float4 glow [[color(3)]]; };

static float pattern(constant Globals &g, int2 p) { return fract((float((((p.x + p.y) & 3) << 2) + (p.x & 3)) + 0.5) / 16 + g.shift.w); }

static float3 relief(Surface i, float3 n, constant Material &m, texture2d<float> t, sampler s, float finer) {
    if (m.surface.z <= 0 || dot(i.tangent.xyz, i.tangent.xyz) <= 1e-12) return n;
    float3 x = normalize(i.tangent.xyz - n * dot(n, i.tangent.xyz)), y = cross(n, x) * i.tangent.w;
    float3 q = t.sample(s, i.uv, bias(finer)).xyz * 2 - 1;
    q.xy *= m.surface.z;
    return normalize(x * q.x + y * q.y + n * max(q.z, 0.05));
}
// A relief that is finer than a pixel is gone from the smaller pictures, but not from the thing: it is rougher then. How much shorter the average of many directions is than one of
// them says how far apart they are (after "Frequency domain normal map filtering", Han and others, 2007).
static float flattened(Surface i, constant Material &m, texture2d<float> t, sampler s, float finer, float rough) {
    if (m.surface.z <= 0 || t.get_width() < 4) return rough;
    const float r2 = saturate(length_squared(t.sample(s, i.uv, bias(finer)).xyz * 2 - 1)), r = sqrt(r2), a = rough * rough;
    return sqrt(sqrt(saturate(a * a + min(2 * m.surface.z * max(1 - r2 - 0.02, 0.0) / max(r * (3 - r2), 0.1), 0.35))));
}
// Where the eye meets a surface with a picture of its height, in the alpha of `orm`: as if the lower parts lay behind the plane that is drawn, so that stones hide the joints behind them.
// The way the picture lies on the surface comes from the neighbours of the pixel. Far away, where the steps are finer than a pixel, nothing is left to do.
static float2 sunk(Surface i, constant Globals &g, constant Material &m, texture2d<float> orm, sampler s) {
    const float deep = -m.surface.w;
    const float2 ux = dfdx(i.uv), uy = dfdy(i.uv);
    const float3 px = dfdx(i.world), py = dfdy(i.world);
    if (deep <= 0) return i.uv;
    const float2 size = float2(orm.get_width(), orm.get_height());
    const float finest = max(0.5 * log2(max(max(length_squared(ux * size), length_squared(uy * size)), 1e-8)) + g.shift.z, 0.0), fade = saturate((log2(size.x * deep) + 1 - finest) * 0.7);
    if (fade <= 0) return i.uv;
    const float3 n = normalize(cross(px, py)), v = normalize(g.eye.xyz - i.world * g.eye.w), a = cross(py, n), b = cross(n, px), flat_v = v - n * dot(v, n);
    const float area = dot(px, a);
    if (abs(area) < 1e-12) return i.uv;
    const float2 along = (ux * dot(flat_v, a) + uy * dot(flat_v, b)) / area;                     // how the picture goes on towards the eye, per metre
    const float slant = length(flat_v), way = length(along);
    if (way < 1e-6 || slant < 1e-3) return i.uv;
    const float2 whole = -along / way * (slant / max(abs(dot(v, n)), 0.22)) * deep * fade;        // from the plane down to the ground of it
    const float steps = clamp(length(whole * size) * exp2(-finest) * 0.6, 4.0, 28.0), by = 1 / ceil(steps);
    float at = 0, over = 0, was = 0;
    for (int k = 0; k < 28; k++) {
        const float low = 1 - orm.sample(s, i.uv + whole * at, level(finest)).a;                  // how far down the surface is here
        over = low - at;
        if (over <= 0 || at >= 1) break;
        was = over; at += by;
    }
    if (at > 0 && over < 0) at -= by * over / (over - was);
    return i.uv + whole * saturate(at);
}
// Soft noise in space: how it changes, and w: how much, from -1 to 1.
static float4 uneven(float3 p) {
    const float3 cell = floor(p), f = p - cell, u = f * f * (3 - 2 * f), du = 6 * f * (1 - f);
    const uint3 a = uint3(int3(cell)) * uint3(0x8da6b343, 0xd8163841, 0xcb1ab31f), b = a + uint3(0x8da6b343, 0xd8163841, 0xcb1ab31f);
    uint4 h0 = uint4(a.x, b.x, a.x, b.x) ^ uint4(a.y, a.y, b.y, b.y), h1 = h0 ^ b.z;
    h0 ^= a.z;
    h0 = (h0 ^ h0 >> 15) * 0x2c1b3c6d; h0 ^= h0 >> 12; h1 = (h1 ^ h1 >> 15) * 0x2c1b3c6d; h1 ^= h1 >> 12;
    const float4 v0 = float4(h0 & 0xffff) / 65535, v1 = float4(h1 & 0xffff) / 65535, v = mix(v0, v1, u.z);
    const float2 row = mix(v.xz, v.yw, u.x), d = float2(v.y - v.x, v.w - v.z);
    const float4 up = v1 - v0;
    const float2 up_row = mix(up.xz, up.yw, u.x);
    return float4(mix(d.x, d.y, u.y) * du.x, (row.y - row.x) * du.y, mix(up_row.x, up_row.y, u.y) * du.z, mix(row.x, row.y, u.y) - 0.5) * 2;
}
// Nothing real is of one colour and quite even. What has no picture of its own gets a little of that: patches as large as a hand and larger, more of
// them on the ground, and from about three metres on a relief and a grain, which a low light brings out. What is finer than a pixel is left out.
static void worn(Surface i, thread float3 &color, thread float3 &n, thread float &rough) {
    const float3 p = float3x3(0.36, 0.48, -0.8, -0.8, 0.6, 0.0, 0.48, 0.64, 0.6) * i.own;      // turned, or the grain would stand in rows along a wall
    const float3 ox = dfdx(p), oy = dfdy(p), px = dfdx(i.world), py = dfdy(i.world);
    const float pixel = max(length(ox), length(oy)), hands = saturate(1.5 - pixel * 21), rubs = saturate(1.5 - pixel * 90), grains = saturate(1.5 - pixel * 285);
    const float4 broad = uneven(p * 0.9 + 17.3);
    float tone = broad.w * 0.045, dull = broad.w * 0.14;
    float3 climb = 0;                                         // how the height changes, along the directions of `p`
    if (hands > 0) { const float4 q = uneven(p * 7 + 5.1) * hands; tone += q.w * 0.03; dull += q.w * 0.10; climb += q.xyz * 0.005; }
    if (rubs > 0) { const float4 q = uneven(p * 30 + 9.7) * rubs; tone += q.w * 0.015; climb += q.xyz * 0.018; }
    if (grains > 0) { const float4 q = uneven(p * 95) * grains; tone += q.w * 0.03; climb += q.xyz * 0.04; }
    color *= 1 + tone * (1 + 0.5 * smoothstep(0.6, 0.9, n.y));
    const float3 a = cross(py, n), b = cross(n, px);
    const float d = dot(px, a);
    float3 tilt = (a * dot(climb, ox) + b * dot(climb, oy)) * (abs(d) > 1e-12 ? 1 / d : 0);
    tilt *= min(1.0, 0.35 / max(length(tilt), 1e-6)) * smoothstep(0.25, 0.8, rough);                // what shines is smooth
    n = normalize(n - tilt);
    rough = clamp(rough * (1 + dull), 0.045, 1.0);
}
static float roughness(Surface i, constant Material &m, float g) { return clamp(m.surface.y * g * i.params.y, 0.045, 1.0); }
// Normals that change quickly from pixel to pixel would sparkle: rougher there. `change`: how much, squared.
static float calmer(float rough, float change) {
    float a = rough * rough;
    return sqrt(sqrt(saturate(a * a + min(0.5 * change, 0.18))));
}
// The same out of the finished normals. Measured while drawing it would depend on the order of the triangles. The nearer of the two
// neighbours counts, so that outlines stay as they are.
static float rough_at(constant Globals &g, texture2d<float> ways, texture2d<float> base, int2 p) {
    const float own = base.read(uint2(p)).a;
    if (own > 0.75) return own;                              // it would not show
    float3 n = unfold(ways.read(uint2(p)).xy);
    int2 last = int2(g.size.xy) - 1;
    float change = 0;
    for (int k = 0; k < 2; k++) {
        int2 by = k == 0 ? int2(1, 0) : int2(0, 1);
        float3 a = unfold(ways.read(uint2(max(p - by, 0))).xy) - n, b = unfold(ways.read(uint2(min(p + by, last))).xy) - n;
        change += any(p - by < 0) ? dot(b, b) : any(p + by > last) ? dot(a, a) : min(dot(a, a), dot(b, b));
    }
    return calmer(own, change);
}

// A leaf. `n`: the side that is seen, `crown`: outwards from the middle of the crown. Light taken from between the two makes a crown soft and
// both sides of its leaves alike. `through`: the colour of sunlight that comes out on the other side. `deep`: 0 outside, 1 in the middle of the crown.
static Thing leaf(uint item, float3 n, float3 crown, float3 color, float3 through, float rough, float deep) {
    return { float4(fold(normalize(n + crown)), fold(n)), float4(sqrt(saturate(color)), rough),
        min(item + 1, 0xfffffu) | IN_CROWN << 20 | uint(saturate(1 - 0.75 * deep) * 63 + 0.5) << 26, float4(through * (1 - 0.5 * deep), 1) };
}
static float3 leaf_light(float3 color) { return color * float3(1.3, 1.15, 0.45); }    // green takes out what is not yellow

// How much of a pixel something cut out covers, from 0 to 1. Smaller pictures blur thin leaves away: there less is enough. `size`: of the picture.
static float covered(float alpha, float cut, float2 uv, float2 size, float finer) {
    const float2 x = dfdx(uv) * size, y = dfdy(uv) * size;
    const float level = max(0.5 * log2(max(max(dot(x, x), dot(y, y)), 1e-8)) + finer, 0.0);
    alpha *= 1 + 0.25 * min(level, 6.0);
    return saturate((alpha - cut) / max(fwidth(alpha), 1e-3) + 0.5);
}
// Each picture decides anew for the pixels of an edge, and together they are smooth.
static bool cut_away(float alpha, float cut, float2 uv, float2 size, float2 pixel, constant Globals &g) {
    return covered(alpha, cut, uv, size, g.shift.z) <= pattern(g, int2(pixel));
}

#define THING_ARGS Surface i [[stage_in]], bool front [[front_facing]], constant Globals &g [[buffer(0)]], constant Material &m [[buffer(1)]], texture2d<float> color [[texture(0)]], \
    texture2d<float> normal [[texture(1)]], texture2d<float> orm [[texture(2)]], texture2d<float> glow [[texture(3)]], sampler s [[sampler(0)]]

// `cut`: with a cut-out edge. When it has two sides as well it is a leaf, and the last number of its relief says how much light it lets through.
// `plain`: without a picture.
static Thing thing(Surface i, bool front, bool cut, bool plain, constant Globals &g, constant Material &m, float3 base, texture2d<float> normal, texture2d<float> orm, texture2d<float> glow, sampler s) {
    float3 n = normalize(i.normal), more = orm.sample(s, i.uv, bias(g.shift.z)).rgb, fine;
    if (m.surface.w > 0 && !front) n = -n;
    fine = relief(i, n, m, normal, s, g.shift.z);
    base *= i.color;
    float rough = flattened(i, m, normal, s, g.shift.z, roughness(i, m, more.g));
    uint metal = uint(saturate(max(m.surface.x * more.b, i.params.x)) * 63 + 0.5);
    if (plain && !cut && m.surface.z <= 0 && g.eye.w > 0 && any(i.own != 0) && !(metal >= 32 && rough < 0.2)) worn(i, base, fine, rough);
    uint open = uint(saturate(more.r) * 63 + 0.5);
    float3 own = base * i.params.z;
    if (max3(m.glow.rgb) > 0) own += m.glow.rgb * glow.sample(s, i.uv, bias(g.shift.z)).rgb;
    if (cut && m.surface.w > 0 && metal < 32 && max3(own) <= 0) {
        metal = LEAF;
        own = leaf_light(base) * (m.surface.z > 0 ? normal.sample(s, i.uv, bias(g.shift.z)).a : 1.0);
    } else if (i.params.w > 1 && metal < 32 && max3(own) <= 0) {
        metal = CLOTH;
        own = base * (i.params.w - 1);
    } else if (metal >= LOOSE) metal = 63;
    return { float4(fold(fine), fold(n)), float4(sqrt(saturate(base)), rough),
        min(i.item + 1, 0xfffffu) | metal << 20 | open << 26, float4(min(own, 500.0), 1) };
}
// The ground of a land: turf, earth or sand where it is level, and rock where it is steep. Which of them a pixel shows depends on the slope there, on patches of some metres and on the
// blades themselves, so rock comes through between them. Rock is laid on from the side it faces, or its picture would be stretched on a wall. A picture that repeats often within the
// view shows it: from far the same one counts four times larger, and patches of tens of metres are a little lighter and darker.
static Thing land(Surface i, constant Globals &g, constant Material &m, texture2d<float> turf, texture2d<float> turf_relief, texture2d<float> stone_relief, texture2d<float> stone, sampler s) {
    constexpr float EACH = 0.4;                               // pictures in a metre
    const float3 n = normalize(i.normal), px = dfdx(i.world), py = dfdy(i.world), at = i.world * EACH;
    const float finer = exp2(g.shift.z), pixel = max(length(px), length(py)), far = smoothstep(0.02, 0.22, pixel);
    const float4 broad = uneven(i.world * 0.021 + 3.7), some = uneven(i.world * 0.19), few = uneven(i.world * 0.53 + 11.3) * saturate(2 - pixel);
    float3 color = turf.sample(s, i.uv, bias(g.shift.z)).rgb;
    const float light = dot(color, float3(0.3, 0.6, 0.1));
    if (far > 0) color = mix(color, turf.sample(s, float2(0.8 * i.uv.x + 0.6 * i.uv.y, 0.8 * i.uv.y - 0.6 * i.uv.x) * 0.23, bias(g.shift.z)).rgb, 0.65 * far);
    color *= m.color.rgb * (1 + 0.22 * broad.w + 0.16 * some.w * (1 - 0.5 * far));
    float3 fine = relief(i, n, m, turf_relief, s, g.shift.z);
    const float steep = length(n.xz) / max(n.y, 0.05) + 0.16 * some.w + 0.10 * few.w + 0.10 * broad.w;
    const float bare = smoothstep(0.32, 0.68, saturate((steep - 0.60) / 0.42) + (light - 0.15) * 0.7 * (1 - far));
    float rough = 0.95;
    if (bare > 0.003) {
        float3 by = pow(abs(n), 5.0); by /= by.x + by.y + by.z;
        const float3 dx = px * EACH * finer, dy = py * EACH * finer;
        float3 rock = 0, lean = 0, wide = 0;
        for (int k = 0; k < 3; k++) {
            if (by[k] < 0.04) continue;
            const float2 p = k == 0 ? float2(at.z, -at.y) : k == 1 ? at.xz : float2(at.x, -at.y), ax = k == 0 ? float2(dx.z, -dx.y) : k == 1 ? dx.xz : float2(dx.x, -dx.y),
                ay = k == 0 ? float2(dy.z, -dy.y) : k == 1 ? dy.xz : float2(dy.x, -dy.y);
            rock += by[k] * stone.sample(s, p, gradient2d(ax, ay)).rgb;
            wide += by[k] * stone.sample(s, p * 0.19 + 0.31, gradient2d(ax * 0.19, ay * 0.19)).rgb;
            const float2 q = (stone_relief.sample(s, p, gradient2d(ax, ay)).xy * 2 - 1) + (stone_relief.sample(s, p * 0.19 + 0.31, gradient2d(ax * 0.19, ay * 0.19)).xy * 2 - 1) * 0.8;
            lean += by[k] * (k == 0 ? float3(0, q.y, q.x) : k == 1 ? float3(q.x, 0, -q.y) : float3(q.x, q.y, 0));
        }
        rock = mix(rock, wide, 0.35 + 0.5 * far) * -m.glow.rgb * (1 + 0.25 * broad.w + 0.3 * some.w + 0.2 * few.w);
        color = mix(color, rock, bare);
        fine = normalize(mix(fine, normalize(n + lean), bare));
        rough = mix(rough, 0.86, bare);
    }
    return { float4(fold(fine), fold(n)), float4(sqrt(saturate(color * i.color)), rough), min(i.item + 1, 0xfffffu) | LOOSE << 20 | 63u << 26, float4(0, 0, 0, 1) };
}
fragment Thing fs_thing(THING_ARGS) { if (m.glow.x < 0) return land(i, g, m, color, normal, orm, glow, s); i.uv = sunk(i, g, m, orm, s); return thing(i, front, false, color.get_width() < 2 && orm.get_width() < 2, g, m, (color.sample(s, i.uv, bias(g.shift.z)) * m.color).rgb, normal, orm, glow, s); }
fragment Thing fs_thing_cut(THING_ARGS) {
    float4 c = color.sample(s, i.uv, bias(g.shift.z)) * m.color;
    if (m.glow.w > 0 && cut_away(c.a, m.glow.w, i.uv, float2(color.get_width(), color.get_height()), i.at.xy, g)) discard_fragment();
    return thing(i, front, true, false, g, m, c.rgb, normal, orm, glow, s);
}

#ifndef SURFACE_ONLY                                          // for a surface that somebody wrote, see custom.c
// The place in front of the camera that a pixel shows.
static float3 seen_from(constant Globals &g, int2 p, float z) {
    float2 ndc = (float2(p) + 0.5) * g.size.zw * float2(2, -2) + float2(-1, 1);
    float4 q = g.unproject * float4(ndc, z, 1);
    return q.xyz / q.w;
}
static float3 seen_at(constant Globals &g, depth2d<float> t, int2 p) {
    p = clamp(p, int2(0), int2(g.size.xy) - 1);
    return seen_from(g, p, t.read(uint2(p)));
}
static float3 world_way(constant Globals &g, float3 d) { return float3(dot(g.view[0].xyz, d), dot(g.view[1].xyz, d), dot(g.view[2].xyz, d)); }
static float3 world_at(constant Globals &g, float3 seen) { return world_way(g, seen - g.view[3].xyz); }

// ---------------------------------------------------------------- shadows: sharp where a thing stands on another, softer the farther it is away

// Points spread evenly over a disc. Each pixel of a 4 by 4 pattern turns them differently; the average over the pattern has them all.
static float2 on_disc(uint k, uint n, float turn) {
    float r = sqrt((float(k) + 0.5) / float(n)), a = float(k) * 2.39996323 + turn * 2 * M_PI_F;
    return float2(cos(a), sin(a)) * r;
}
// The same from a table, for up to 24. `turned`: from `disc_turned`, for all looks of a place.
constant float2 DISC[24] = {
    { 0.707107, 0.000000 }, { -0.903089, 0.827303 }, { 0.138232, -1.575085 }, { 1.138285, 1.484691 }, { -2.088893, -0.369496 }, { 1.978782, -1.258739 },
    { -0.661864, 2.462100 }, { -1.262246, -2.430378 }, { 2.738569, 1.000121 }, { -2.849024, 1.176036 }, { 1.373418, -2.934914 }, { 1.014921, 3.235728 },
    { -3.058984, -1.772744 }, { 3.588536, -0.788930 }, { -2.190028, 3.115089 }, { -0.505947, -3.904359 }, { 3.106019, 2.617756 }, { -4.179728, 0.172845 },
    { 3.048791, -3.033954 }, { -0.203976, 4.411167 }, { -2.900934, -3.476289 }, { 4.595400, 0.618305 }, { -3.893673, 2.709116 }, { 1.063975, -4.729477 },
};
static float2 disc_turned(uint n, float turn) { const float a = turn * 2 * M_PI_F; return float2(cos(a), sin(a)) / sqrt(float(n)); }
static float2 on_disc(uint k, float2 turned) { const float2 q = DISC[k]; return float2(q.x * turned.x - q.y * turned.y, q.x * turned.y + q.y * turned.x); }
static void across(float3 d, thread float3 &x, thread float3 &y) {
    x = normalize(abs(d.y) < 0.9 ? cross(float3(0, 1, 0), d) : cross(float3(1, 0, 0), d));
    y = cross(d, x);
}

static float deep_of(depth2d<float> t, int2 p) { return t.read(uint2(p)); }
static float deep_of(texture2d<float> t, int2 p) { return t.read(uint2(p)).r; }

// Whether something in the picture stands in the way close to the place, up to `far` metres towards the light: what a shadow picture is too coarse
// for, where things touch. `t` has the depth of every `step`th pixel, the first of them at `by`.
template <uint STEPS, typename T> static float touch(constant Globals &g, T t, int step, int2 by, float3 p, float3 n, float3 to, float far, float turn) {
    float px = 2 * g.unproject[1][1] * g.size.w * step * (g.eye.w > 0 ? max(-(g.view * float4(p, 1)).z, 1e-3) : 1);
    if (far < 2 * px) return 1;
    float3 from = p + n * (px + 0.001);
    float4 a = g.clip * float4(from, 1), b = g.clip * float4(to * far, 0);
    float za = (g.view * float4(from, 1)).z, zb = (g.view * float4(to * far, 0)).z, room = 0.5 * px + 0.001 + abs(zb) * 0.5 / STEPS, thick = 0.05 + 2 * room;
    int2 end = (int2(g.size.xy) - 1 - by) / step;
    float first = 2;
    LOOP for (uint k = 0; k < STEPS; k++) {
        float x = (k + turn) / STEPS;
        x *= 0.4 + 0.6 * x;
        const float4 c = a + b * x;
        const int2 q = int2(round(((c.xy / max(c.w, 1e-6) * float2(0.5, -0.5) + 0.5) * g.size.xy - 0.5 - float2(by)) / step)), r = clamp(q, int2(0), end);
        const float before = seen_from(g, r * step + by, deep_of(t, r)).z - (za + zb * x);
        if (c.w > 0 && all(q == r) && before > room && before < thick) first = min(first, x);
    }
    return first > 1 ? 1.0 : smoothstep(0.6, 1.0, first);
}

constexpr sampler EXACT(filter::nearest, address::clamp_to_edge);

// An even slope of light over 5 by 5 texels. `tilt`: how the depth of the surface changes from there to its side.
static float soft5(depth2d_array<float> t, uint layer, sampler s, float2 uv, float z, float2 tilt) {
    float size = t.get_width();
    float2 p = uv * size, b = floor(p + 0.5), f = p + 0.5 - b;
    b = (b - 0.5) / size;
    float3 wu = float3(4 - 3 * f.x, 7, 1 + 3 * f.x), wv = float3(4 - 3 * f.y, 7, 1 + 3 * f.y);
    float3 u = float3(3 - 2 * f.x, 3 + f.x, f.x) / wu + float3(-2, 0, 2);
    float3 v = float3(3 - 2 * f.y, 3 + f.y, f.y) / wv + float3(-2, 0, 2);
    float sum = 0;
    for (int y = 0; y < 3; y++) for (int x = 0; x < 3; x++) {
        float2 at = b + float2(u[x], v[y]) / size;
        sum += wu[x] * wv[y] * t.sample_compare(s, at, layer, z + dot(tilt, at - uv), level(0));
    }
    return sum / 144;
}

// A place in one of the sun's pictures. False where that picture does not reach, or not `far` metres around it.
struct Sunned { float3 q, dx, dy; float texel, deep, edge; uint layer; };
static bool sun_picture(constant Shadow &m, float3 p, float3 n, float3 to, float3 x, float3 y, float2 lean, float slope, float far, thread Sunned &v) {
    v.texel = m.info.x; v.deep = m.info.z; v.layer = uint(m.info.y);
    v.q = (m.clip * float4(p + n * v.texel * (0.5 + 1.1 * slope) + to * v.texel * 0.7, 1)).xyz;
    v.edge = 1 - max(abs(v.q.x), abs(v.q.y));
    if (v.edge < 0.012 + far / (1024 * v.texel) || v.q.z > 0.99) return false;
    v.dx = (m.clip * float4(x + to * lean.x, 0)).xyz; v.dy = (m.clip * float4(y + to * lean.y, 0)).xyz;
    return true;
}

// Where look `k` of `looks` goes that searches close by: the first at the place itself, for what touches it, the others outwards in equal ratios as far as `beside`. What stands
// so near that it covers the sun from here, but from nowhere beside, would be missed by a disc of even looks, and its shadow would begin half a metre behind it.
static float2 close_look(uint k, uint looks, float2 turned, float texel, float beside) {
    if (k == 0) return 0;
    const float2 o = on_disc(k, turned);
    const float first = 1.5 * texel;
    return o * (first * pow(max(beside / first, 1.0), float(k - 1) / float(max(looks - 2, 1u))) / max(length(o), 1e-6));
}

// How far away the things that stand in the sun's way may be for their soft edge: as far as they throw one that is seen as such.
constant float SUN_FAR = 130;

// How much of the sun a place sees. The sun is a disc, so what covers a part of it makes a half shade, the wider the farther away it is. First a few looks find out what
// stands in the way and how far off: some close by, and some as far to the side as the edge of a high house still counts, in a coarser picture. Only where some say yes and
// some no, it is measured: with a narrow filter where the thing is near, over the width that the sun gives where it is far.
// `size`: half the width of the sun at a distance of one. `edge_width`: half the width of the edge here in metres, or 0. `fine`: a texel of the picture that was used.
template <uint LOOKS, uint TAPS, bool MORE> static float sun_seen(constant Globals &g, constant Shadow *all, depth2d_array<float> t, sampler s, float3 p, float3 n, float size, float turn,
                      thread float &edge_width, thread float &fine) {
    float3 to = g.sun_dir.xyz, x, y;
    float nl = dot(n, to);
    edge_width = 0; fine = 0;
    if (nl <= 0.001) return 0;
    across(to, x, y);
    // How the surface runs away from the light, for the points around p.
    float2 lean = clamp(-float2(dot(n, x), dot(n, y)) / max(nl, 0.08), -8.0, 8.0);
    const float slope = sqrt(saturate(1 - nl * nl)), pixel = 1.0 / t.get_width(), wide_most = min(size * SUN_FAR, 4.0), lean_room = 0.25 + 0.7 * min(length(lean), 3.0);
    const float2 close_turned = disc_turned(LOOKS, turn), far_turned = disc_turned(LOOKS - 1, fract(turn * 7 + 0.37));
    float light = 1, left = 1;
    for (uint c = 0; c < g.counts.z; c++) {
        Sunned v;
        if (!sun_picture(all[c], p, n, to, x, y, lean, slope, 0, v)) continue;
        const float here = saturate((v.edge - 0.012) / 0.12);
        fine = max(fine, v.texel);
        // Something counts when it is far enough away to cover a part of the sun from where it was found: so what stands close does not get a wide edge.
        const float beside = max(2.5 * v.texel, wide_most * 0.14);
        float sum = 0, hits = 0, dark = 0, room = lean_room * v.texel / v.deep;
        LOOP for (uint k = 0; k < LOOKS; k++) {              // close by, denser in the middle, so that thin things are not missed
            const float2 o = close_look(k, LOOKS, close_turned, v.texel, beside);
            const float3 a = v.q + v.dx * o.x + v.dy * o.y;
            const float4 z = t.gather(EXACT, clamp(float2(a.x, -a.y) * 0.5 + 0.5, pixel, 1 - pixel), v.layer), h = (a.z - z) * v.deep, hit = float4(z < a.z - room), good = hit * float4(h * size > length(o) - 2.5 * v.texel);
            sum += dot(good, h); hits += dot(good, float4(1)); dark += dot(hit, float4(1));
        }
        // And farther to the side, out of the first picture that is coarse enough.
        Sunned w = v, u;
        for (uint e = c + 1; e < g.counts.z && w.texel * 14 < wide_most; e++) { if (!sun_picture(all[e], p, n, to, x, y, lean, slope, wide_most, u)) break; w = u; }
        room = lean_room * w.texel / w.deep;
        LOOP for (uint k = 0; k < LOOKS - 1; k++) {
            float2 o = on_disc(k, far_turned);
            const float r = mix(beside, wide_most, length(o) * length(o));
            o *= r / length(o);
            const float3 a = w.q + w.dx * o.x + w.dy * o.y;
            const float4 z = t.gather(EXACT, clamp(float2(a.x, -a.y) * 0.5 + 0.5, pixel, 1 - pixel), w.layer), h = (a.z - z) * w.deep, hit = float4(z < a.z - room), good = hit * float4(h * size > r - w.texel);
            sum += dot(good, h); hits += dot(good, float4(1)); dark += dot(hit, float4(1));
        }
        float open = dark < 4 * (2 * LOOKS - 1);
        if (hits == 0 && dark > 0) { hits = 1; sum = 0; }    // something is there, but between the looks that count: the narrow filter tells
        if (hits > 0 && open > 0) {
            const float wide = min(sum / hits * size, wide_most);
            if (wide < 2.5 * v.texel) {
                float3 right = float3(all[c].clip[0].x, all[c].clip[1].x, all[c].clip[2].x), top = float3(all[c].clip[0].y, all[c].clip[1].y, all[c].clip[2].y);
                float r2 = 1 / dot(right, right);            // how far the picture reaches, squared
                float2 tilt = clamp(float2(dot(n, right), -dot(n, top)) * r2 / max(nl, 0.08), -8 * sqrt(r2), 8 * sqrt(r2)) * 2 / v.deep;
                open = soft5(t, v.layer, s, float2(v.q.x, -v.q.y) * 0.5 + 0.5, v.q.z, tilt);
                edge_width = max(edge_width, v.texel);
            } else {
                w = v;                                       // the picture whose texels suit the width
                for (uint e = c + 1; e < g.counts.z && w.texel * 12 < wide; e++) { if (!sun_picture(all[e], p, n, to, x, y, lean, slope, wide, u)) break; w = u; }
                const uint taps = MORE ? TAPS * 3 / 2 : TAPS;
                const float2 spun = disc_turned(taps, turn) * wide;
                open = 0;
                LOOP for (uint k = 0; k < taps; k++) {
                    const float2 o = on_disc(k, spun);
                    const float3 a = w.q + w.dx * o.x + w.dy * o.y;
                    open += t.sample_compare(s, clamp(float2(a.x, -a.y) * 0.5 + 0.5, 1.5 * pixel, 1 - 1.5 * pixel), w.layer, a.z, level(0));
                }
                open /= taps;
                edge_width = max(edge_width, wide);
            }
        }
        light -= left * here * (1 - open);
        left *= 1 - here;
        if (left < 0.01) break;
    }
    return light;
}

// The same for cloth. Light falls through a fold as well, so what the cloth throws on itself is never black, and as its folds are finer than the
// shadow picture this shade gets a soft edge. What others throw on it, further away, counts in full.
static float cloth_sun(constant Globals &g, constant Shadow *all, depth2d_array<float> t, sampler s, float3 at, float3 n, float size, float turn, thread float &wide) {
    float3 to = g.sun_dir.xyz;
    if (dot(n, to) < 0) n = -n;
    n = normalize(n + to * 0.35);                            // where the sun only grazes it, the picture is too coarse to say
    float own, fine, others = sun_seen<5, 8, false>(g, all, t, s, at + to * 0.2, n, size, turn, wide, fine);
    if (others <= 0) return 0;
    float folds = sun_seen<5, 8, false>(g, all, t, s, at + to * 0.03, n, max(size, 0.06), turn, own, fine);
    if (folds < others) wide = max(wide, max(own, 0.02));
    return others * mix(0.3, 1.0, min(folds / others, 1.0));
}

// The same for a leaf of a tree and a blade in a field. The others around it do not take the light away, they dim it, the more of them the less is left: so a crown
// gets darker towards its inside, and grass towards the ground, without a line where that begins. `behind`: metres of leaves that the light has come through.
// Most of it is gone soon, but what goes from leaf to leaf gets far in.
static float4 through_crown(float4 behind) { return (1 - 0.22 * saturate(behind * 20)) * (0.5 * exp(behind * -1.2) + 0.38 * exp(behind * -0.24) + 0.12 * exp(behind * -0.06)); }
static float4 through_field(float4 behind) { return 0.7 * exp(behind * -5) + 0.3 * exp(behind * -1.1); }
constant float FIELD_FAR = 2.5;                              // what stands farther off than this throws its shadow on a field as everywhere
template <uint LOOKS, bool FIELD> static float leaves_sun(constant Globals &g, constant Shadow *all, depth2d_array<float> t, float3 p, float turn) {
    float3 to = g.sun_dir.xyz, x, y;
    across(to, x, y);
    const float pixel = 1.0 / t.get_width();
    const float2 turned = disc_turned(LOOKS, turn);
    float light = 1, left = 1;
    for (uint c = 0; c < g.counts.z; c++) {
        Sunned v;
        if (!sun_picture(all[c], p, to, to, x, y, float2(0), 0, 0, v)) continue;
        const float here = saturate((v.edge - 0.012) / 0.12), wide = (FIELD ? 0.03 : 0.10) + 1.5 * v.texel;
        float sum = 0;
        LOOP for (uint k = 0; k < LOOKS; k++) {
            const float2 o = on_disc(k, turned) * wide;
            const float3 a = v.q + v.dx * o.x + v.dy * o.y;
            const float4 behind = max((a.z - t.gather(EXACT, clamp(float2(a.x, -a.y) * 0.5 + 0.5, pixel, 1 - pixel), v.layer)) * v.deep - 0.5 * v.texel, 0.0);
            // What counts in a field is how deep under its tips a place lies: at a low sun the way of the light is long, and yet the tips glow.
            sum += dot(FIELD ? select(through_field(behind * min(1.3 * to.y, 1.0)), float4(1), behind > FIELD_FAR + 2 * v.texel) : through_crown(behind), float4(0.25));
        }
        light -= left * here * (1 - sum / LOOKS);
        left *= 1 - here;
        if (left < 0.01) break;
    }
    return light;
}

// The shadow of the sun. y: how wide the soft edge is here, in sixteenths of 16 pixels. The quick way looks at every second pixel, like the black fields of a
// chessboard and in the next picture the white ones, packed together to half the width.
static bool sun_given(constant Globals &g, int2 p) { return g.share.y == 0 || ((p.x + p.y + int(g.share.y)) & 1) == 0; }
template <bool QUICK> static float2 sun_on(int2 p, constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, depth2d<float> t, texture2d<float> ways, depth2d_array<float> sun,
                                           texture2d<uint> what, sampler s) {
    if (p.x >= int(g.size.x)) return float2(1, 0);
    float z = t.read(uint2(p));
    if (z >= 1) return float2(1, 0);
    float3 seen = seen_from(g, p, z), n = unfold(ways.read(uint2(p)).zw);
    const uint kind = what.read(uint2(p)).r >> 20 & 63;
    const float px = 2 * g.unproject[1][1] * g.size.w * (g.eye.w > 0 ? max(-seen.z, 1e-3) : 1);
    float3 at = world_at(g, seen);
    const float size = lamps[0].extra.w + water_day(g, at).wide;       // deep in water its light comes from all around, and edges fade away
    if (kind == CLOTH) { float wide = 0, light = cloth_sun(g, shadows, sun, s, at, n, size, pattern(g, p), wide); return float2(light, saturate(wide / px / 16)); }
    if (kind == IN_CROWN) return float2(leaves_sun<QUICK ? 4 : 6, false>(g, shadows, sun, at, pattern(g, p)), 0);
    if (kind == LEAF) {
        const float3 to = g.sun_dir.xyz;
        float wide = 0, fine, others = sun_seen<QUICK ? 5 : 8, QUICK ? 8 : 12, !QUICK>(g, shadows, sun, s, at + to * FIELD_FAR, to, size, pattern(g, p), wide, fine);
        if (others > 0) others *= leaves_sun<QUICK ? 4 : 6, true>(g, shadows, sun, at, pattern(g, p));
        return float2(others, saturate(wide / px / 16));
    }
    // A pixel off the surface, which nobody sees: heavy things are coarser the smaller they are in the picture, and in the shadow picture they may be coarser again.
    float turn = pattern(g, p), wide, texel, light = sun_seen<QUICK ? 5 : 8, QUICK ? 8 : 12, !QUICK>(g, shadows, sun, s, at + n * px, n, size, turn, wide, texel);
    if (light > 0) {
        float free = touch<QUICK ? 6 : 10>(g, t, 1, int2(0), at, n, g.sun_dir.xyz, clamp(12 * texel, 0.06, 0.4), turn);
        if (free < 1) { light *= free; wide = max(wide, 3 * px); }
    }
    return float2(light, saturate(wide / px / 16));
}
fragment float2 fs_sun(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lamp *lamps [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                       depth2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]], depth2d_array<float> sun [[texture(2)]], texture2d<uint> what [[texture(3)]], sampler s [[sampler(2)]]) {
    return sun_on<false>(int2(i.at.xy), g, lamps, shadows, t, ways, sun, what, s);
}
fragment float2 fs_sun_quick(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lamp *lamps [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                             depth2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]], depth2d_array<float> sun [[texture(2)]], texture2d<uint> what [[texture(3)]], sampler s [[sampler(2)]]) {
    const int2 p = int2(i.at.xy);
    return sun_on<true>(int2(p.x * 2 + ((p.y + int(g.share.y)) & 1), p.y), g, lamps, shadows, t, ways, sun, what, s);
}
// Out of that picture. In a wide edge every pixel took other samples: the average of its neighbours on the same surface has them all.
static float sun_at(constant Globals &g, depth2d<float> near, texture2d<float> sunny, int2 p, float3 seen, float3 flat_n) {
    if (g.counts.z == 0) return 1;
    const float2 own = sunny.read(uint2(p)).xy;
    const int2 last = int2(g.size.xy) - 1;
    float wide = own.y * 16;
    // Inside a wide edge some pixels find nothing in the way, or nothing else. Those beside them know better.
    if (wide < 2.5) for (int k = 0; k < 4; k++) wide = max(wide, sunny.read(uint2(clamp(p + int2(k < 2 ? k * 2 - 1 : 0, k < 2 ? 0 : k * 2 - 5), int2(0), last))).y * 16);
    if (wide < 2.5) return own.x;
    const float3 n = (g.view * float4(flat_n, 0)).xyz;
    const float slack = 0.004 * abs(seen.z) + 0.004, narrow = 2 / (wide * wide);
    float total = 0, sum = 0;
    for (int y = -2; y < 2; y++) for (int x = -2; x < 2; x++) {
        const int2 q = clamp(p + int2(x, y), int2(0), last);
        const float w = (saturate(1.5 - abs(dot(n, seen_at(g, near, q) - seen)) / slack) + 1e-3) * exp(-narrow * float(x * x + y * y));
        sum += sunny.read(uint2(q)).x * w; total += w;
    }
    return sum / total;
}
// The same out of the half that the quick way has. What it left out comes from the ones to the left and right, or from the one of them that is on the same surface.
// A look between four pixels has the average of all of them.
static float sun_near(constant Globals &g, depth2d<float> near, texture2d<float> sunny, sampler s, int2 p, float3 seen, float3 flat_n) {
    if (g.counts.z == 0) return 1;
    const int2 last = int2(g.size.xy) - 1;
    const bool given = sun_given(g, p);
    const float3 n = (g.view * float4(flat_n, 0)).xyz;
    const float slack = 0.006 * abs(seen.z) + 0.006;
    const float2 one = 1 / float2(sunny.get_width(), sunny.get_height());
    float2 at = float2((p.x >> 1) + 0.5, p.y + 0.5);
    if (!given) {
        const int2 l = int2(max(p.x - 1, 0), p.y), r = int2(min(p.x + 1, last.x), p.y);
        const float off_l = abs(dot(n, seen_at(g, near, l) - seen)), off_r = abs(dot(n, seen_at(g, near, r) - seen));
        at.x = float(p.x + 1) * 0.5;                         // on the line between the two
        if (max(off_l, off_r) > slack) at.x += off_l < off_r ? -0.5 : 0.5;
        at.x = clamp(at.x, 0.5, float(last.x >> 1) + 0.5);
    }
    const float2 own = sunny.sample(s, at * one, level(0)).xy;
    if (own.y * 16 < 2.5) return own.x;
    float sum = own.x, total = 1;
    for (int k = 0; k < 2; k++) {                            // four above and four below
        const int2 q = clamp(p + int2(0, k ? 2 : -2), int2(0), last);
        if (abs(dot(n, seen_at(g, near, q) - seen)) > slack * 1.5) continue;
        sum += sunny.sample(s, float2(clamp(float(p.x + 1) * 0.5, 1.0, float(last.x >> 1)), clamp(float(p.y) + (k ? 2.0 : -1.0), 1.0, float(last.y))) * one, level(0)).x * 2; total += 2;
    }
    return sum / total;
}

// The view of a lamp that a place falls into, and where in it. w: how far away, straight ahead.
static float4 in_lamp(constant Shadow *all, thread const Lamp &l, float3 p, float edge, thread uint &layer) {
    int i = int(l.extra.y);
    if (l.color.w < 1.5) {
        float3 v = p - l.place.xyz, a = abs(v);
        i += a.x >= a.y && a.x >= a.z ? (v.x > 0 ? 0 : 1) : a.y >= a.z ? (v.y > 0 ? 2 : 3) : (v.z > 0 ? 4 : 5);
    }
    constant Shadow &m = all[i];
    layer = uint(m.info.y);
    float4 q = m.clip * float4(p, 1);
    if (q.w <= 1e-4) return float4(0, 0, -1, 0);
    float2 half_side = abs(m.rect.xy) - edge;
    return float4(clamp(float2(q.x, -q.y) / q.w * m.rect.xy, -half_side, half_side) + m.rect.zw, q.z / q.w, q.w);
}
template <uint LOOKS, uint TAPS> static float lamp_soft(constant Shadow *all, depth2d_array<float> t, sampler s, thread const Lamp &l, float3 p, float3 n, float3 to, float d, float turn, thread float &edge_width) {
    float nl = dot(n, to);
    if (nl <= 0.001) return 0;
    float3 x, y;
    across(to, x, y);
    float2 lean = clamp(-float2(dot(n, x), dot(n, y)) / max(nl, 0.08), -6.0, 6.0);
    float texel = all[int(l.extra.y)].info.x * d, slope = sqrt(saturate(1 - nl * nl)), size = t.get_width(), edge = 1.0 / size;
    float near = min(l.place.w * 0.04, 0.4), scale = (l.place.w - near) / l.place.w, lamp = l.extra.w;
    float most = clamp(lamp * 2.2, 2 * texel, min(40 * texel, 0.3 * d)), sum = 0, hits = 0;
    float3 base = p + n * texel * (0.6 + 1.6 * slope) + to * texel;
    uint layer = 0;
    const float2 turned = disc_turned(LOOKS, turn) * most;
    LOOP for (uint k = 0; k < LOOKS; k++) {
        const float2 o = on_disc(k, turned);
        const float4 a = in_lamp(all, l, base + (x + to * lean.x) * o.x + (y + to * lean.y) * o.y, edge, layer);
        const float z = near / max(1 - t.read(uint2(max(a.xy, 0.0) * size), layer) * scale, 1e-5);     // straight ahead, in metres
        const float hit = a.z >= 0 && z < a.w - texel * 0.5;
        sum += hit * z / max(a.w, 1e-4); hits += hit;
    }
    if (hits == 0) return 1;
    float part = sum / hits, wide = clamp(lamp * (1 - part) / max(part, 0.05), 2 * texel, most), open = 0;
    edge_width = min(edge_width, wide);
    const float2 spun = disc_turned(TAPS, turn) * wide;
    LOOP for (uint k = 0; k < TAPS; k++) {
        const float2 o = on_disc(k, spun);
        const float4 a = in_lamp(all, l, base + (x + to * lean.x) * o.x + (y + to * lean.y) * o.y, edge, layer);
        const float free = t.sample_compare(s, a.xy, layer, a.z, level(0));
        open += a.z < 0 ? 1.0 : free;
    }
    return open / TAPS;
}

// A lamp in a crown or in grass, as `leaves_sun`: the leaves around it dim its light, and what stands farther off throws its shadow as everywhere.
template <uint LOOKS> static float lamp_leaves(constant Shadow *all, depth2d_array<float> t, thread const Lamp &l, float3 p, float3 to, float d, float turn, bool field) {
    float3 x, y;
    across(to, x, y);
    const float texel = all[int(l.extra.y)].info.x * d, size = t.get_width(), edge = 1.0 / size, near = min(l.place.w * 0.04, 0.4), scale = (l.place.w - near) / l.place.w,
        steep = field ? min(1.3 * max(to.y, 0.15), 1.0) : 1, most = field ? 0.9 : 6;
    const float2 turned = disc_turned(LOOKS, turn) * ((field ? 0.03 : 0.10) + 1.5 * texel);
    float sum = 0;
    uint layer = 0;
    LOOP for (uint k = 0; k < LOOKS; k++) {
        const float2 o = on_disc(k, turned);
        const float4 a = in_lamp(all, l, p + x * o.x + y * o.y, edge, layer);
        if (a.z < 0) { sum += 1; continue; }
        const float4 behind = max(a.w - near / max(1 - t.gather(EXACT, a.xy, layer) * scale, 1e-5) - 0.5 * texel, 0.0);
        sum += dot(select(field ? through_field(behind * steep) : through_crown(behind), float4(0), behind > most + 2 * texel), float4(0.25));
    }
    return sum / LOOKS;
}

struct Shades { float4 a [[color(0)]]; float4 b [[color(1)]]; };         // nothing, lamps 1 to 3; lamps 4 to 6, and how open the place is

static bool is_leaf(texture2d<uint> what, int2 p) { const uint k = what.read(uint2(p)).r >> 20 & 63; return k == LEAF || k == CLOTH || k == IN_CROWN; }
// The lamps, as fs_sun has the sun. `wide`: how wide the narrowest soft edge here is, in metres.
template <uint LOOKS, uint TAPS, typename T> static void shades_at(constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, depth2d_array<float> atlas, sampler s, T near, int step, int2 by, float3 at, float3 n, uint kind, float turn,
                      thread float *out, thread float &wide) {
    const float pixel = 2 * g.unproject[1][1] * g.size.w * (g.eye.w > 0 ? max(-(g.view * float4(at, 1)).z, 1e-3) : 1);     // as for the sun
    uint left = 6;
    for (uint k = 0; k < g.counts.y && left > 0; k++) {
        Lamp l = lamps[g.counts.x + k];
        if (l.extra.z < 0.5) continue;
        left--;
        float3 to; float d;
        if (lamp_reach(l, at, to, d) <= 0) continue;
        if (kind == LEAF || kind == IN_CROWN) { out[int(l.extra.z)] = lamp_leaves<LOOKS / 2>(shadows, atlas, l, at, to, d, turn, kind == LEAF); continue; }
        const float3 m = kind == CLOTH && dot(n, to) < 0 ? -n : n;       // light falls through cloth, so its back counts as well
        float light = lamp_soft<LOOKS, TAPS>(shadows, atlas, s, l, at + m * pixel, m, to, d, turn, wide);
        if (light > 0) light *= touch<LOOKS - 2>(g, near, step, by, at, m, to, clamp(15 * shadows[int(l.extra.y)].info.x * d, 0.05, 0.25), turn);
        out[int(l.extra.z)] = light;
    }
}
fragment Shades fs_shades(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lamp *lamps [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                          depth2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]], depth2d_array<float> atlas [[texture(2)]], texture2d<uint> what [[texture(3)]], sampler s [[sampler(2)]]) {
    int2 p = int2(i.at.xy);
    float z = t.read(uint2(p));
    if (z >= 1) return { float4(1), float4(1) };
    float out[7] = { 1, 1, 1, 1, 1, 1, 1 };
    float wide = 1e9;
    shades_at<10, 14>(g, lamps, shadows, atlas, s, t, 1, int2(0), world_at(g, seen_from(g, p, z)), unfold(ways.read(uint2(p)).zw), what.read(uint2(p)).r >> 20 & 63, pattern(g, p), out, wide);
    return { float4(out[0], out[1], out[2], out[3]), float4(out[4], out[5], out[6], 1) };
}
// The average over one 4 by 4 pattern, only of pixels of the same surface.
fragment Shades fs_shades_smooth(Full i [[stage_in]], constant Globals &g [[buffer(0)]], depth2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]],
                                 texture2d<float> a [[texture(2)]], texture2d<float> b [[texture(3)]], texture2d<float> open [[texture(4)]]) {
    int2 p = int2(i.at.xy), last = int2(g.size.xy) - 1;
    float own = t.read(uint2(p));
    if (own >= 1) return { float4(1), float4(1) };
    float3 c = seen_from(g, p, own), n = unfold(ways.read(uint2(p)).zw);
    float3 seen_n = (g.view * float4(n, 0)).xyz;
    float slack = 0.004 * abs(c.z) + 0.004, total = 0;
    float4 sa = 0, sb = 0;
    for (int y = -2; y < 2; y++) for (int x = -2; x < 2; x++) {
        int2 q = clamp(p + int2(x, y), int2(0), last);
        float w = saturate(1.5 - abs(dot(seen_n, seen_at(g, t, q) - c)) / slack) + 1e-3;       // off the plane of this surface
        sa += a.read(uint2(q)) * w; sb += float4(b.read(uint2(q)).rgb, open.read(uint2(q)).r) * w; total += w;
    }
    sb /= total;
    return { sa / total, float4(sb.rgb, saturate(2 * sb.a)) };             // fs_open wrote half of it
}
// ---------------------------------------------------------------- reflections

constant float DULL = 0.62;                                  // rougher than this the probes are enough
constant int TILE = 16;                                      // pixels each way, see cs_tiles

constant float SMOOTH = 0.2;                                 // smoother than this, every pixel follows its own ray

// The sky for a ray that meets nothing, where somebody wants to know it.
struct NoSky { float3 seen(constant Globals &, float3) const thread { return 0; } };
struct SkySeen { texture2d<float> map; float3 seen(constant Globals &g, float3 d) const thread { return sky_seen(g, map, d, 0.01, false); } };

// What a reflection shows. It is lit like the scene itself; where that place is in the picture, its colour is taken from there. w: how far away, or -1. `most`: as far as it matters.
template <typename P, typename S> static float4 struck(constant Globals &g, World w, thread const P &pictures, thread const S &sky, const device Lamp *lamps, depth2d<float> t, texture2d<float> base,
                     texture2d<float> soft, texture2d<float> far, sampler s, float3 o, float3 d, float most = 1e4) {
    Found f = follow(w, o, d, most, false, true);
    if (f.solid == 0xffffffff) return float4(min(sky.seen(g, d), 60.0), 1e4);
    const device Solid &h = w.solids[f.solid];
    const device TreeTriangle &q = w.triangles[f.triangle];
    float3 hn = cross(float3(q.u), float3(q.v)), place = o + d * f.t;
    hn = normalize(h.inverse[0].xyz * hn.x + h.inverse[1].xyz * hn.y + h.inverse[2].xyz * hn.z);
    if (dot(hn, d) > 0) hn = -hn;
    float3 own = unpack_color(q.color) * h.color.rgb, color = own;
    float4 c = g.clip * float4(place, 1);
    if (c.w > 0) {
        float2 px = (c.xy / c.w * float2(0.5, -0.5) + 0.5) * g.size.xy;
        if (all(px >= 0) && all(px < g.size.xy)) {
            float deep = seen_at(g, t, int2(px)).z, want = (g.view * float4(place, 1)).z;
            if (abs(deep - want) < 0.01 + 0.01 * abs(want)) { float3 b = base.read(uint2(px)).rgb; color = b * b; }
        }
    }
    ProbeMaps m = { soft, soft, far, s };
    Arriving more = probe_light(g, m, place, hn, hn, hn, false);
    float3 light = color * (lamps_shown(g, w, pictures, lamps, place, hn, 0.003 + f.t * 2e-4) + more.soft.rgb * more.soft.a) + (unpack_glow(q.glow) + own * h.glow) * glow_by(g);
    light = through_air(g, light, d, f.t);
    return float4(min(light, 60.0), f.t);
}
static float4 struck(constant Globals &g, World w, const device Lamp *lamps, depth2d<float> t, texture2d<float> base, texture2d<float> soft, texture2d<float> far, sampler s, float3 o, float3 d, float most = 1e4) {
    return struck(g, w, NoPictures {}, NoSky {}, lamps, t, base, soft, far, s, o, d, most);
}
static float4 reflected(constant Globals &g, World w, thread const Pictures &pictures, texture2d<float> sky, const device Lamp *lamps, depth2d<float> t, texture2d<float> ways, texture2d<float> base,
                        texture2d<float> soft, texture2d<float> far, sampler s, int2 p, float z) {
    float4 w4 = ways.read(uint2(p));
    float3 at = world_at(g, seen_from(g, p, z)), n = unfold(w4.xy), flat_n = unfold(w4.zw);
    float away = g.eye.w > 0 ? distance(at, g.eye.xyz) : 10;
    float3 v = normalize(g.eye.xyz - at * g.eye.w), d = reflect(-v, n);
    float into = dot(d, flat_n);
    if (into < 0.01) d = normalize(d + flat_n * (0.01 - into));
    return struck(g, w, pictures, SkySeen { sky }, lamps, t, base, soft, far, s, at + flat_n * (0.002 + away * 0.0006), d);
}
// Most of what one sees is dull, and rays are dear: which tiles have something smooth in them (`fine`), and which something half smooth (`rough`). `out`: how many groups
// follow for the two, then the numbers of the tiles of `fine`, and as far behind as there are tiles those of `rough`. Leaves have no reflection of their own.
kernel void cs_tiles_none(uint one [[thread_index_in_threadgroup]], device uint *out [[buffer(1)]]) { for (uint k = 0; k < 8; k++) out[k] = (k & 3) == 1 || (k & 3) == 2; }
kernel void cs_tiles(uint3 id [[thread_position_in_grid]], uint3 tile [[threadgroup_position_in_grid]], uint one [[thread_index_in_threadgroup]], constant Globals &g [[buffer(0)]],
                     device atomic_uint *out [[buffer(1)]], texture2d<float> base [[texture(0)]], texture2d<uint> what [[texture(1)]]) {
    threadgroup atomic_uint kinds;
    if (one == 0) atomic_store_explicit(&kinds, 0, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    const float2 uv = (float2(id.xy) * 2 + 1) / float2(base.get_width(), base.get_height());
    const float4 rough = base.gather(EXACT, uv, int2(0), component::w);                 // 0 where nothing is
    const uint4 kind = what.gather(EXACT, uv, int2(0), component::x) >> 20 & 63;
    const bool4 leaf = kind == LEAF || kind == CLOTH || kind == IN_CROWN, seen = rough > 0 && !leaf;
    const uint own = (any(seen && rough <= SMOOTH) ? 1 : 0) | (any(seen && rough <= DULL) ? 2 : 0);     // what is smooth can be made rougher by its relief
    if (own) atomic_fetch_or_explicit(&kinds, own, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (one) return;
    const uint all = atomic_load_explicit(&kinds, memory_order_relaxed), many = (uint(g.size.x) + TILE - 1) / TILE * ((uint(g.size.y) + TILE - 1) / TILE), at = tile.x | tile.y << 16;
    // `fine` in groups of 8 by 8 pixels. `rough` in groups of half as many threads as there are places: the quick way follows only every second one.
    if (all & 1) atomic_store_explicit(out + 8 + atomic_fetch_add_explicit(out, 4, memory_order_relaxed) / 4, at, memory_order_relaxed);
    if (all & 2) atomic_store_explicit(out + 8 + many + atomic_fetch_add_explicit(out + 4, 1, memory_order_relaxed), at, memory_order_relaxed);
}
static int2 tile_at(const device uint *tiles, uint k) { return int2(tiles[8 + k] & 0xffff, tiles[8 + k] >> 16); }
static uint tiles_behind(constant Globals &g) { return (uint(g.size.x) + TILE - 1) / TILE * ((uint(g.size.y) + TILE - 1) / TILE); }

#define MIRROR_ARGS uint3 thread_at [[thread_position_in_threadgroup]], uint3 group [[threadgroup_position_in_grid]], constant Globals &g [[buffer(0)]], constant int4 *shown [[buffer(1)]], constant Shadow *shadows [[buffer(2)]], const device Solid *solids [[buffer(3)]], \
    const device TreeNode *top [[buffer(4)]], const device TreeNode *nodes [[buffer(5)]], const device TreeTriangle *triangles [[buffer(6)]], const device Lamp *lamps [[buffer(7)]], const device uint *tiles [[buffer(8)]], \
    depth2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]], texture2d<float> base [[texture(2)]], \
    texture2d<float> soft [[texture(3)]], texture2d<float> far [[texture(4)]], texture2d<uint> what [[texture(5)]], depth2d_array<float> sun [[texture(6)]], depth2d_array<float> views [[texture(7)]], texture2d<float> sky [[texture(8)]], texture2d<float, access::write> out [[texture(9)]], \
    sampler s [[sampler(3)]], sampler compare [[sampler(6)]]
#define PICTURES Pictures { shown, shadows, sun, views, compare }

// For rough things one ray for every second pixel each way. The quick way follows every second one of these, the others in the next picture; -2 says that one was left out.
// 4 by 8 threads do 8 by 8 places, so that no thread waits for one that has nothing to do.
kernel void cs_mirror(MIRROR_ARGS) {
    const int2 low = tile_at(tiles + tiles_behind(g), group.x) * (TILE / 2);
    for (int k = 0; k < 2; k++) {
        const int2 h = low + int2(int(thread_at.x) * 2 + ((int(thread_at.y) + int(g.share.y) + k) & 1), thread_at.y), p = h * 2;
        if (any(p >= int2(g.size.xy))) continue;
        const float z = t.read(uint2(p)), rough = rough_at(g, ways, base, p);
        float4 seen = float4(0, 0, 0, -1);
        if (!(z >= 1 || rough > DULL || rough < SMOOTH * 0.8 || is_leaf(what, p)))
            seen = k == 1 && g.share.y > 0 ? float4(0, 0, 0, -2) : reflected(g, World { solids, top, nodes, triangles }, PICTURES, sky, lamps, t, ways, base, soft, far, s, p, z);
        out.write(seen, uint2(h));
    }
}
kernel void cs_mirror_fine(MIRROR_ARGS) {
    const int2 p = tile_at(tiles, group.x / 4) * TILE + int2(group.x & 1, group.x >> 1 & 1) * 8 + int2(thread_at.xy);
    if (any(p >= int2(g.size.xy))) return;
    const float z = t.read(uint2(p));
    if (z >= 1 || base.read(uint2(p)).a > SMOOTH || is_leaf(what, p) || rough_at(g, ways, base, p) > SMOOTH) return;
    out.write(float4(reflected(g, World { solids, top, nodes, triangles }, PICTURES, sky, lamps, t, ways, base, soft, far, s, p, z).rgb, 1), uint2(p));
}

// Spreads a reflection as wide as the roughness of the surface makes it at the distance of what it shows. Two rounds, the second fills the gaps of the first.
kernel void cs_mirror_smooth(uint3 thread_at [[thread_position_in_threadgroup]], uint3 group [[threadgroup_position_in_grid]], constant Globals &g [[buffer(0)]], constant uint4 &pass_no [[buffer(1)]], const device uint *tiles [[buffer(2)]],
                             depth2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]], texture2d<float> base [[texture(2)]], texture2d<float> in [[texture(3)]],
                             texture2d<float, access::write> out [[texture(4)]]) {
    const uint2 id = uint2(tile_at(tiles + tiles_behind(g), group.x)) * (TILE / 2) + thread_at.xy;
    int2 p = int2(id), last = int2(g.size.xy - 1) / 2;
    if (any(p > last)) return;
    float4 own = in.read(id);
    bool gap = own.a < -1.5;
    if (own.a < 0 && !gap) { out.write(own, id); return; }
    float rough = rough_at(g, ways, base, p * 2), a = rough * rough;
    float3 c = seen_at(g, t, p * 2), n = unfold(ways.read(uint2(p * 2)).xy);
    float px = 2 * g.unproject[1][1] * g.size.w * (g.eye.w > 0 ? -c.z : 1);     // metres that a pixel covers here
    float flight = gap ? 1e4 : own.a;
    if (gap) for (int k = 0; k < 4; k++) { float o = in.read(uint2(clamp(p + (k & 1 ? int2(k - 2, 0) : int2(0, k - 1)), int2(0), last))).a; if (o >= 0) flight = min(flight, o); }
    // Next to near things a ray can miss that its neighbours meet: the shortest of a few decides.
    for (int k = 0; k < 4; k++) { float o = in.read(uint2(clamp(p + int2(k % 2 * 4 - 2, k / 2 * 4 - 2), int2(0), last))).a; if (o >= 0) flight = min(flight, o * 1.5 + 0.02); }
    float wide = min(a * 0.9 * flight / max(px * 2 * (1 + flight / max(-c.z, 0.1)), 1e-5), 26.0);
    if (pass_no.x) wide *= 0.45;
    if (wide < 0.6 && !gap) { out.write(own, id); return; }
    float4 sum = gap ? float4(0) : float4(own.rgb / (1 + max3(own.rgb)), 1);
    bool quick = g.share.y > 0;
    float turn = (pass_no.x ? 0.37 : 0) + (quick ? g.shift.w : 0);
    uint most = quick ? 12 : 20;
    if (gap) for (int k = 0; k < 4; k++) {                   // the direct neighbours, which were followed
        int2 q = clamp(p + (k & 1 ? int2(k - 2, 0) : int2(0, k - 1)), int2(0), last);
        float4 l = in.read(uint2(q));
        if (l.a >= 0) sum += float4(l.rgb / (1 + max3(l.rgb)), 1) * (saturate(1.2 - abs(seen_at(g, t, q * 2).z - c.z) / (0.05 * abs(c.z) + 0.03)) + 1e-3);
    }
    for (uint k = 0; k < most; k++) {
        int2 q = p + int2(round(on_disc(k, most, turn) * wide));
        if (any(q < 0) || any(q > last)) continue;
        float4 l = in.read(uint2(q));
        if (l.a < 0) continue;
        float w = pow(saturate(dot(n, unfold(ways.read(uint2(q * 2)).xy))), 8 / max(a, 0.02)) * saturate(1.2 - abs(seen_at(g, t, q * 2).z - c.z) / (0.05 * abs(c.z) + 0.03 + wide * px * 2));
        sum += float4(l.rgb / (1 + max3(l.rgb)), 1) * w;
    }
    if (sum.a <= 0) { out.write(float4(0, 0, 0, -1), id); return; }
    float3 l = sum.rgb / sum.a;
    out.write(float4(l / max(1 - max3(l), 0.01), gap ? flight : own.a), id);
}
// The reflection for a fragment from the four rays around it that started on the same surface. w: 0 where none did.
static float4 mirror_at(constant Globals &g, depth2d<float> t, texture2d<float> ways, texture2d<float> half_size, int2 p, float3 n, float deep) {
    float4 sum = 0;
    int2 last = int2(g.size.xy - 1) / 2, low = p / 2;
    float2 f = float2(p & 1) * 0.5;
    for (int k = 0; k < 4; k++) {
        int2 off = int2(k & 1, k >> 1), q = min(low + off, last);
        float4 l = half_size.read(uint2(q));
        if (l.a < 0) continue;
        float2 part = mix(1 - f, f, float2(off));
        float w = (part.x * part.y + 0.02) * saturate(1.5 - abs(seen_at(g, t, q * 2).z + deep) / (0.02 * deep + 0.01)) * pow(saturate(dot(n, unfold(ways.read(uint2(q * 2)).xy))), 32.0);
        sum += float4(l.rgb, 1) * w;
    }
    return sum.a > 1e-4 ? float4(sum.rgb / sum.a, saturate(sum.a * 50)) : float4(0);
}
#endif
