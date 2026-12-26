// The waves of a sea as sums of thousands of sines, worked out with Fourier transforms: four layers of tiles, large to small, each with waves of its own
// sizes and turned its own way, so that nothing is seen to repeat. This file stands alone, apart from the other shaders: it is quickly compiled.
// What a wave is like is written down a second time in water_heights.blood, for what floats: change both or none.
#include <metal_stdlib>
using namespace metal;

constant int N = 256;
constant float G = 9.81, LOOP = 1024;                        // seconds after which all waves are where they began: so the sums stay exact for hours

struct WaterField {
    float4 size;                                             // metres of each layer's tile
    float4 cos_turn, sin_turn;                               // how it is turned
    float4 low, high;                                        // the wave numbers in it
    float4 wind;                                             // the way it blows along x and z, seconds of the moment, seconds since the last
    float4 sea;                                              // strength, peak in radians per second, metres deep, how pointed the crests are
    float4 fold;                                             // for each layer: how much the surface has to be squeezed together to foam
    float4 edge;                                             // and how suddenly it does
    float4 foam;                                             // how much of it stays after the step, how much of it spreads; how soon waves are too small to be there; unused
    uint4 how;                                               // seed
};

static uint mixed(uint x) { x = (x ^ (x >> 16)) * 0x7feb352d; x = (x ^ (x >> 15)) * 0x846ca68b; return x ^ (x >> 16); }
static float chance(uint own, uint n) { return float(mixed(own + n * 0x9e3779b9) >> 8) / 16777216; }

// How often a wave of this number swings, in radians per second. A whole number of times within LOOP.
static float swings(float k, float deep) {
    float w = sqrt((G * k + 7.4e-5 * k * k * k) * tanh(min(k * deep, 20.0))), step = 2 * M_PI_F / LOOP;
    return round(w / step) * step;
}
// How the energy of waves spreads to the sides of the wind: cos^2s of half the angle. `c`: the cosine of the angle.
static float spread(float c, float s) {
    float s2 = s * s, norm = s < 5 ? -0.000564 * s2 * s2 + 0.00776 * s2 * s - 0.044 * s2 + 0.192 * s + 0.163 : -4.80e-08 * s2 * s2 + 1.07e-05 * s2 * s - 9.53e-04 * s2 + 5.90e-02 * s + 0.393;
    return norm * pow(max(0.5 + 0.5 * c, 1e-6), s);
}
// After "Measurements of wind-wave growth" (JONSWAP, 1973), with the spread of Hasselmann, Dunckel and Ewing (1980).
static float energy(float w, float peak, float strength) {
    float q = peak / w, side = w > peak ? 0.09 : 0.07, d = (w - peak) / (side * peak);
    q *= q;
    return strength * G * G / (w * w * w * w * w) * exp(-1.25 * q * q) * pow(3.3, exp(-0.5 * d * d));
}
static float2 way_of(constant WaterField &f, int layer, int2 n) {
    float2 t = 2 * M_PI_F * float2(n) / f.size[layer];
    return float2(f.cos_turn[layer] * t.x - f.sin_turn[layer] * t.y, f.sin_turn[layer] * t.x + f.cos_turn[layer] * t.y);
}
// One wave at the beginning: how high, and where in its swing.
static float2 begins(constant WaterField &f, int layer, int2 n) {
    if (any(n == -N / 2)) return 0;
    float2 way = way_of(f, layer, n);
    float k = length(way);
    if (k < f.low[layer] || k >= f.high[layer] || k <= 0) return 0;
    way /= k;
    float w = sqrt(G * k), peak = f.sea.y, r = w / peak, c = dot(way, f.wind.xy);
    float all = energy(w, peak, f.sea.x) * spread(c, r < 1 ? 6.97 * pow(r, 4.06) : max(9.77 * pow(r, -2.5), 0.35));
    // Old waves from a storm far away: longer, lower and all one way.
    float2 far = float2(0.76 * f.wind.x - 0.65 * f.wind.y, 0.65 * f.wind.x + 0.76 * f.wind.y);
    all += 0.012 * energy(w, peak * 0.58, f.sea.x) * spread(dot(way, far), 30);
    float cell = 2 * M_PI_F / f.size[layer];
    all *= 0.5 * sqrt(G / k) / k * cell * cell * exp(-k * k * f.foam.z);
    uint own = mixed(uint(n.x + N / 2 + (n.y + N / 2) * N + layer * N * N) ^ mixed(f.how.x));
    float a = chance(own, 1) * 2 * M_PI_F;
    return sqrt(-log(1 - chance(own, 0)) * all * 0.5) * float2(cos(a), sin(a));
}
// All waves at the beginning, once for a sea. xy: the wave itself, zw: the one that runs the other way.
kernel void water_begins(uint3 id [[thread_position_in_grid]], constant WaterField &f [[buffer(0)]], device float4 *out [[buffer(1)]]) {
    int2 n = select(int2(id.xy), int2(id.xy) - N, int2(id.xy) >= N / 2);
    float2 a = begins(f, int(id.z), n), b = begins(f, int(id.z), -n);
    out[id.z * uint(N * N) + id.y * uint(N) + id.x] = float4(a, b.x, -b.y);
}

static float2 times(float2 a, float2 b) { return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
// Four transforms at once, of 256 numbers each. A group of 64 threads does four steps of four.
struct Four { float4 a, b; };                                // a.xy, a.zw, b.xy, b.zw: one number each
static float4 turned(float4 x, float2 w) { return float4(times(x.xy, w), times(x.zw, w)); }
static float4 quarter(float4 x) { return float4(-x.y, x.x, -x.w, x.z); }
static void step_of_four(threadgroup const Four *from, threadgroup Four *to, uint j, uint p) {
    uint k = j & (p - 1);
    float a = 2 * M_PI_F * float(k) / float(4 * p);
    float2 w1 = float2(cos(a), sin(a)), w2 = times(w1, w1), w3 = times(w2, w1);
    Four x0 = from[j], x1 = from[j + 64], x2 = from[j + 128], x3 = from[j + 192];
    uint at = ((j - k) << 2) + k;
    for (int half_no = 0; half_no < 2; half_no++) {
        float4 y0 = half_no ? x0.b : x0.a, y1 = turned(half_no ? x1.b : x1.a, w1), y2 = turned(half_no ? x2.b : x2.a, w2), y3 = turned(half_no ? x3.b : x3.a, w3);
        float4 s = y0 + y2, d = y0 - y2, t = y1 + y3, u = quarter(y1 - y3);
        if (half_no) { to[at].b = s + t; to[at + p].b = d + u; to[at + 2 * p].b = s - t; to[at + 3 * p].b = d - u; }
        else { to[at].a = s + t; to[at + p].a = d + u; to[at + 2 * p].a = s - t; to[at + 3 * p].a = d - u; }
    }
}
#define TRANSFORM(x, y) for (uint p = 1, turn = 0; turn < 4; p *= 4, turn++) { threadgroup_barrier(mem_flags::mem_threadgroup); step_of_four(turn % 2 ? y : x, turn % 2 ? x : y, j, p); } \
    threadgroup_barrier(mem_flags::mem_threadgroup)

struct Pair { half4 a, b; };
// The waves at the moment, and the first half of the sum: along x. A group for every row of every layer.
kernel void water_rows(uint j [[thread_index_in_threadgroup]], uint3 group [[threadgroup_position_in_grid]], constant WaterField &f [[buffer(0)]],
                       const device float4 *waves [[buffer(1)]], device Pair *out [[buffer(2)]]) {
    threadgroup Four x[N], y[N];
    int layer = int(group.y);
    uint row = group.x + group.y * uint(N);
    for (uint q = 0; q < 4; q++) {
        uint at = j + q * 64;
        int2 n = int2(int(at), int(group.x));
        n = select(n, n - N, n >= N / 2);
        float4 w = waves[row * uint(N) + at];
        Four o = { float4(0), float4(0) };
        if (any(w != 0)) {
            float2 way = way_of(f, layer, n);
            float k = length(way), a = swings(k, f.sea.z) * f.wind.z;
            a -= floor(a / (2 * M_PI_F)) * 2 * M_PI_F;
            float2 e = float2(cos(a), -sin(a)), h = times(w.xy, e) + times(w.zw, float2(e.x, -e.y)), ih = float2(-h.y, h.x), d = way / k;
            float chop = f.sea.w;
            // How far a point is moved along x, z and y; how that changes; and the slope. Two real numbers go into each complex one.
            float2 dx = ih * d.x * chop, dz = ih * d.y * chop, xz = -h * way.x * d.y * chop, sx = ih * way.x, sz = ih * way.y, xx = -h * way.x * d.x * chop, zz = -h * way.y * d.y * chop;
            o.a = float4(dx.x - dz.y, dx.y + dz.x, h.x - xz.y, h.y + xz.x);
            o.b = float4(sx.x - sz.y, sx.y + sz.x, xx.x - zz.y, xx.y + zz.x);
        }
        x[at] = o;
    }
    TRANSFORM(x, y);
    for (uint q = 0; q < 4; q++) { uint at = j + q * 64; out[row * uint(N) + at] = { half4(x[at].a), half4(x[at].b) }; }
}
// The other half, along z, into the pictures, each a list of one: how far each point is moved and how much foam is on it; its slopes and how it is squeezed.
kernel void water_columns(uint j [[thread_index_in_threadgroup]], uint3 group [[threadgroup_position_in_grid]], constant WaterField &f [[buffer(0)]], const device Pair *in [[buffer(1)]],
                          texture2d_array<float> last [[texture(0)]], array<texture2d_array<float, access::write>, 4> lift [[texture(1)]], array<texture2d_array<float, access::write>, 4> tilt [[texture(5)]]) {
    threadgroup Four x[N], y[N];
    uint layer = group.y;
    for (uint q = 0; q < 4; q++) { uint at = j + q * 64; Pair p = in[(layer * uint(N) + at) * uint(N) + group.x]; x[at] = { float4(p.a), float4(p.b) }; }
    TRANSFORM(x, y);
    for (uint q = 0; q < 4; q++) {
        uint2 at = uint2(group.x, j + q * 64);
        float4 a = x[at.y].a, b = x[at.y].b;
        // Foam is made where the surface folds over, stays, spreads a little and fades.
        float squeezed = (1 + b.z) * (1 + b.w) - a.w * a.w, made = saturate((f.fold[layer] - squeezed) * f.edge[layer]);
        float was = last.read(at, layer).w, around = 0;
        if (f.foam.x > 0) for (int k = 0; k < 4; k++) around += last.read((at + uint2(k & 1 ? k - 2 : 0, k & 1 ? 0 : k - 1)) & uint(N - 1), layer).w * 0.25;
        float stays = mix(was, around, f.foam.y) * f.foam.x;
        lift[layer].write(float4(a.x, a.z, a.y, max(stays, made)), at, 0);
        tilt[layer].write(b, at, 0);
    }
}

// ---------------------------------------------------------------- what foam looks like: a picture that repeats without a seam

static float2 spot(int2 c, int all, uint seed) { c = (c % all + all) % all; uint own = mixed(uint(c.x + c.y * all) + seed * 7919); return float2(chance(own, 0), chance(own, 1)); }
// Distances to the nearest and the second nearest of points strewn over `all` by `all` cells.
static float2 cells(float2 p, int all, uint seed) {
    int2 c = int2(floor(p));
    float2 f = p - floor(p), best = 9;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        float2 to = float2(x, y) + spot(c + int2(x, y), all, seed) - f;
        float d = length(to);
        if (d < best.x) best = float2(d, best.x); else if (d < best.y) best.y = d;
    }
    return best;
}
static float hills(float2 p, int all, uint seed) {
    int2 c = int2(floor(p));
    float2 f = p - floor(p);
    f = f * f * (3 - 2 * f);
    return mix(mix(spot(c, all, seed).x, spot(c + int2(1, 0), all, seed).x, f.x), mix(spot(c + int2(0, 1), all, seed).x, spot(c + 1, all, seed).x, f.x), f.y);
}
// r: how soon a place is covered as foam gets more: threads between bubbles first, the holes last. g: how thick it is there.
kernel void water_foam(uint3 id [[thread_position_in_grid]], texture2d<float, access::write> out [[texture(0)]]) {
    float2 p = (float2(id.xy) + 0.5) / float(out.get_width());
    float2 bend = float2(hills(p * 8, 8, 1) + 0.5 * hills(p * 16, 16, 2) + 0.25 * hills(p * 32, 32, 9), hills(p * 8, 8, 3) + 0.5 * hills(p * 16, 16, 4) + 0.25 * hills(p * 32, 32, 8)) - 0.87;
    float2 q = p + bend * 0.055;
    float2 a = cells(q * 9, 9, 5), b = cells(q * 23, 23, 6), c = cells((p + bend * 0.02) * 64, 64, 7);
    float net = 1 - smoothstep(0.0, 0.22, a.y - a.x), finer = 1 - smoothstep(0.0, 0.26, b.y - b.x), fine = 1 - smoothstep(0.0, 0.42, c.y - c.x);
    float patch = hills(p * 5, 5, 11) * 0.6 + hills(p * 13, 13, 12) * 0.4;
    float soon = saturate(net * 0.46 + finer * 0.27 + fine * 0.13 + (patch - 0.5) * 0.55 + 0.08);
    out.write(float4(soon, saturate(0.45 + 0.4 * fine + 0.3 * (hills(p * 120, 120, 13) - 0.5)), 0, 1), id.xy);
}
