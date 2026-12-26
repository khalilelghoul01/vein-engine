// ---------------------------------------------------------------- what a file in shaders/ can use. docs/SHADERS.md explains it to people
#pragma clang diagnostic ignored "-Wunused-function"

struct Look {
    float3 color;      // what the surface gives back of the light: red, green, blue
    float metallic;    // 0 is plastic, wood or stone, 1 is bare metal
    float roughness;   // 0 is a mirror, 1 is matt
    float3 glow;       // light of its own
    float3 normal;     // which way the surface looks in the scene, length 1
    float opacity;     // 1 is there, 0 is a hole
    float open;        // 1 is free, 0 is deep in a crease that light does not reach
    float3 through;    // sunlight that comes out on the other side, as with leaves. 0 is nothing
    float3 inside;     // sunlight that went in and spread, as in wax and skin: the colour in which it comes out again. 0 is nothing
    float reach;       // how many metres that light goes. Only with `inside`
    // In a file with the line `see-through`:
    float3 clear;      // which colours of what is behind come through. 1 is clear glass
    float bend;        // through how many metres of glass one looks: what is behind is bent as much
    float blur;        // 0 is clear, 1 is milky
    // In a file without it, for things that look drawn:
    bool drawn;        // painted in two tones instead of lit
    float3 shade;      // the tone away from the light. `color` is the one in it
    float ink;         // how wide the black line around it is, in pixels, at most 7
};
struct Place {
    float3 at;         // on the thing itself, in metres. It stays the same when the thing moves
    float3 world;      // in the scene, in metres
    float3 normal;     // of the form in the scene, without fine relief
    float2 uv;         // in the thing's picture
    float3 eye;        // the way to the eye, length 1
    float facing;      // 1 where one looks straight at it, 0 at its edge
    float far;         // metres to the eye
    float time;        // seconds
    float chance;      // from 0 to 1, another one for each thing
    float pixel;       // how many metres a pixel covers there
    bool back;         // it is the side turned away from the front
    float behind;      // how many metres behind it the next thing is, in a file with `see-through`
    float4 turn;       // how the thing is turned, for `in_scene` and `on_thing`
    float age;         // of a particle: 0 at its birth, 1 at its end
};

static uint3 own_mix(uint3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
// Three numbers from 0 to 1 that look like chance, always the same for the same cell of one metre.
static float3 chances(float3 p) { return float3(own_mix(uint3(int3(floor(p)))) >> 8) / 16777216.0; }
static float chance(float3 p) { return chances(p).x; }
static float chance(float2 p) { return chances(float3(p, 7)).x; }
static float chance(float p) { return chances(float3(p, 3, 7)).x; }

// Soft hills and valleys, about one on every metre, from -1 to 1. w: how high. xyz: how it rises there, for `leaned`.
static float4 hills(float3 p) {
    const float3 cell = floor(p), f = p - cell, u = f * f * (3 - 2 * f), du = 6 * f * (1 - f);
    const uint3 a = uint3(int3(cell)) * uint3(0x8da6b343, 0xd8163841, 0xcb1ab31f), b = a + uint3(0x8da6b343, 0xd8163841, 0xcb1ab31f);
    uint4 h0 = uint4(a.x, b.x, a.x, b.x) ^ uint4(a.y, a.y, b.y, b.y), h1 = h0 ^ b.z;
    h0 ^= a.z;
    h0 = (h0 ^ h0 >> 15) * 0x2c1b3c6d; h0 ^= h0 >> 12; h0 *= 0x297a2d39; h0 ^= h0 >> 15;
    h1 = (h1 ^ h1 >> 15) * 0x2c1b3c6d; h1 ^= h1 >> 12; h1 *= 0x297a2d39; h1 ^= h1 >> 15;
    const float4 v0 = float4(h0 >> 16) / 65535, v1 = float4(h1 >> 16) / 65535, v = mix(v0, v1, u.z), up = v1 - v0;
    const float2 row = mix(v.xz, v.yw, u.x), up_row = mix(up.xz, up.yw, u.x);
    return float4(mix(v.y - v.x, v.w - v.z, u.y) * du.x, (row.y - row.x) * du.y, mix(up_row.x, up_row.y, u.y) * du.z, mix(row.x, row.y, u.y) - 0.5) * 2;
}
static float noise(float3 p) { return hills(p).w; }
static float noise(float2 p) { return hills(float3(p, 0.37)).w; }
// The same with finer and finer hills on top, `layers` times. `pixel`: metres per pixel in the same measure as `p`. What is finer is left out, so that nothing flickers far away.
static float4 mountains(float3 p, int layers, float pixel = 0) {
    float4 sum = 0;
    float high = 0.5, close = 1;
    for (int k = 0; k < layers; k++) {
        const float seen = saturate(2 - 4 * pixel * close);
        if (seen <= 0) break;
        const float4 h = hills(p * close + k * 17.31);
        sum += float4(h.xyz * close, h.w) * high * seen;
        high *= 0.5; close *= 2.03;
    }
    return sum;
}
// One number for a corner of space out of the three of its place, which are made beforehand: `cells` asks for 27 of them, and multiplying whole numbers is dear.
constant uint3 OWN_FAR = uint3(0x8da6b343, 0xd8163841, 0xcb1ab31f);
static uint own_cell(uint h) { h = (h ^ h >> 15) * 0x2c1b3c6d; h ^= h >> 12; h *= 0x297a2d39; return h ^ h >> 15; }
static float3 own_three(uint h) { return float3(h & 1023, h >> 10 & 1023, h >> 20 & 1023) / 1023; }
// Cells as in dried mud, about one on every metre. x: how far to the middle of the nearest one, y: how far to its border, z: a chance for each cell.
static float3 cells(float3 p) {
    const float3 i = floor(p), f = p - i;
    const uint3 a = uint3(int3(i)) * OWN_FAR;
    float3 to = 0, all[27];
    float near = 8;
    uint best = 0;
    int n = 0;
    for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++, n++) {
        const uint h = own_cell((a.x + x * OWN_FAR.x) ^ (a.y + y * OWN_FAR.y) ^ (a.z + z * OWN_FAR.z));
        const float3 r = float3(x, y, z) + own_three(h) * 0.8 + 0.1 - f;
        const float d = dot(r, r);
        all[n] = r;
        if (d < near) { near = d; to = r; best = h; }
    }
    // Strictly, some neighbours of the nearest one are not among these. Their borders are a quarter of a cell away or more, so only the value there is a little too large.
    float border = 8;
    for (n = 0; n < 27; n++) {
        const float3 d = all[n] - to;
        const float l = dot(d, d);
        if (l > 1e-5) border = min(border, dot(0.5 * (to + all[n]), d) * rsqrt(l));
    }
    return float3(sqrt(near), border, float(own_cell(best + 7) >> 8) / 16777216.0);
}
// The same on a plane, at a third of the cost.
static float3 cells(float2 p) {
    const float2 i = floor(p), f = p - i;
    const uint2 a = uint2(int2(i)) * OWN_FAR.xy;
    float2 to = 0, all[9];
    float near = 8;
    uint best = 0;
    int n = 0;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++, n++) {
        const uint h = own_cell((a.x + x * OWN_FAR.x) ^ (a.y + y * OWN_FAR.y) ^ OWN_FAR.z);
        const float2 r = float2(x, y) + own_three(h).xy * 0.8 + 0.1 - f;
        const float d = dot(r, r);
        all[n] = r;
        if (d < near) { near = d; to = r; best = h; }
    }
    float border = 8;
    for (n = 0; n < 9; n++) {
        const float2 d = all[n] - to;
        const float l = dot(d, d);
        if (l > 1e-5) border = min(border, dot(0.5 * (to + all[n]), d) * rsqrt(l));
    }
    return float3(sqrt(near), border, float(own_cell(best + 7) >> 8) / 16777216.0);
}
// Cells with six equal sides on a plane, one metre wide. x: how far to the middle, y: how far to the border, z: a chance for each cell.
static float3 hexes(float2 p) {
    const float2 r = float2(1, 1.7320508);
    const float2 a = p - r * floor(p / r) - r * 0.5, b = p - r * 0.5 - r * floor((p - r * 0.5) / r) - r * 0.5, g = dot(a, a) < dot(b, b) ? a : b, q = abs(g);
    return float3(length(g), 0.5 - max(dot(q, float2(0.5, 0.8660254)), q.x), chance(round((p - g) * 2)));
}
static float square(float x) { return x * x; }
// From 0 to 1 while `x` goes from `a` to `b`, soft at both ends. `b` may be the smaller one.
static float ramp(float a, float b, float x) { const float t = saturate((x - a) / (b - a)); return t * t * (3 - 2 * t); }
// The colour of something that glows with heat. 0 is dark, 0.5 is red, 1 is yellow, more is white.
static float3 hot_color(float heat) { heat = max(heat, 0.0); return float3(heat * heat * 1.6, heat * heat * heat * 0.62, heat * heat * heat * heat * heat * 0.16); }
static float2 turned(float2 p, float angle) { const float s = sin(angle), c = cos(angle); return float2(p.x * c - p.y * s, p.x * s + p.y * c); }
static float3 own_spin(float4 q, float3 v) { const float3 t = 2 * cross(q.xyz, v); return v + q.w * t + cross(q.xyz, t); }
// A direction on the thing, as one in the scene, and the other way round. `at` is on the thing, `normal`, `eye` and `world` are in the scene.
static float3 in_scene(Place p, float3 way) { return own_spin(p.turn, way); }
static float3 on_thing(Place p, float3 way) { return own_spin(float4(-p.turn.xyz, p.turn.w), way); }
// Leans a normal against a slope in the scene, as `hills` gives one for a place in the scene. `high`: how many metres the hills are.
static float3 leaned(float3 normal, float3 slope, float high) { return normalize(normal - high * (slope - normal * dot(slope, normal))); }
// The same for the hills of a place on the thing, `p.at`.
static float3 leaned(float3 normal, Place p, float3 slope, float high) { return leaned(normal, in_scene(p, slope), high); }
