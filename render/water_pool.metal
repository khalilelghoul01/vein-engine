// The waves of a pool. Between four walls every wave is a sum of standing ones, cosines that fit the pool, and each of them only swings, at its own speed: long
// ones fast, short ones slowly, the smallest fast again. So they are kept as they are, and the surface is added up from them once for each picture. They run
// into each other, come back from the walls and never blow up, however long the step is.
// What falls in or moves is written down as `WaterStir` and added to every wave at once. water_basin.blood does the same for the longest ones, for what floats.
#include <metal_stdlib>
using namespace metal;

constant int M = 512;
constant float G = 9.81;

struct WaterBasin {
    float4 size;                                             // metres along x and z, metres deep, seconds of this step
    float4 how;                                              // how fast waves die: all of them, and small ones; how many stirs; 1 to begin with a calm pool
    float4 from;                                             // the first of the stirs; unused
};
// Something under water went from one place to another, `ago` seconds before the end of the step: water comes back where it was and is pushed aside where it is.
struct WaterStir { float4 at, was, how; };                   // at: x and z from the corner of the pool, how wide it is, ago. was: x and z before; how many cubic metres it took then, and takes now. how: metres per second

static float2 times(float2 a, float2 b) { return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
static float2 way(float a) { float c, s = sincos(a, c); return float2(c, s); }
static float swings(float k, float deep) { return sqrt((G * k + 7.4e-5 * k * k * k) * tanh(min(k * deep, 20.0))); }

// Each wave as a number of two parts: how high it is, and how fast it falls, so that swinging is turning.
kernel void pool_swings(uint2 id [[thread_position_in_grid]], constant WaterBasin &b [[buffer(0)]], const device WaterStir *stirs [[buffer(1)]], const device float2 *was [[buffer(2)]],
                        device float2 *out [[buffer(3)]]) {
    float2 k2 = M_PI_F * float2(id) / b.size.xy;
    float k = length(k2), w = swings(k, b.size.z);
    uint at = id.y * uint(M) + id.x;
    float dies = k > 0 ? b.how.x + b.how.y * k * k : 0;       // the water that is pushed up stays
    float2 sum = b.how.w > 0 ? float2(0) : times(was[at], way(-w * b.size.w)) * exp(-dies * b.size.w);
    float each = (id.x ? 2 : 1) * (id.y ? 2 : 1) / (b.size.x * b.size.y);
    for (uint n = 0; n < uint(b.how.z); n++) {
        float4 s = stirs[n + uint(b.from.x)].at, o = stirs[n + uint(b.from.x)].was;
        float fine = k * k * s.z * s.z * 0.25 + dies * s.w;
        if (fine > 12) continue;
        float much = each * exp(-fine) * (o.w * cos(k2.x * s.x) * cos(k2.y * s.y) - o.z * cos(k2.x * o.x) * cos(k2.y * o.y));
        sum += much * way(-w * s.w);
    }
    out[at] = sum;
}

// ---------------------------------------------------------------- adding them up: a cosine transform by a Fourier transform of the same length (after Makhoul, 1980)

static void step_of_eight(threadgroup const float2 *from, threadgroup float2 *to, uint j, uint p) {
    uint k = j & (p - 1), at = ((j - k) << 3) + k;
    float a = 2 * M_PI_F * float(k) / float(8 * p);
    float2 x[8];
    for (uint n = 0; n < 8; n++) x[n] = n && k ? times(from[j + n * 64], way(a * float(n))) : from[j + n * 64];
    float2 e[4], o[4];
    for (int half_no = 0; half_no < 2; half_no++) {
        float2 s = x[half_no] + x[half_no + 4], d = x[half_no] - x[half_no + 4], t = x[half_no + 2] + x[half_no + 6], u = x[half_no + 2] - x[half_no + 6];
        u = float2(-u.y, u.x);
        thread float2 *r = half_no ? o : e;
        r[0] = s + t; r[1] = d + u; r[2] = s - t; r[3] = d - u;
    }
    const float h = M_SQRT1_2_F;
    o[1] = times(o[1], float2(h, h)); o[2] = float2(-o[2].y, o[2].x); o[3] = times(o[3], float2(-h, h));
    for (uint n = 0; n < 4; n++) { to[at + n * p] = e[n] + o[n]; to[at + (n + 4) * p] = e[n] - o[n]; }
}
// `x` holds the waves, and then the sum, at places 0 to 511. y is room to work in.
#define COSINES(x, y, j) \
    for (uint q = 0; q < 8; q++) { uint n = j + q * 64; y[n] = n ? 0.5 * times(way(M_PI_F * float(n) / float(2 * M)), x[n] + float2(x[M - n].y, -x[M - n].x)) : x[0]; } \
    threadgroup_barrier(mem_flags::mem_threadgroup); \
    step_of_eight(y, x, j, 1); threadgroup_barrier(mem_flags::mem_threadgroup); \
    step_of_eight(x, y, j, 8); threadgroup_barrier(mem_flags::mem_threadgroup); \
    step_of_eight(y, x, j, 64); threadgroup_barrier(mem_flags::mem_threadgroup)
static uint sorted(uint n) { return n & 1 ? uint(M) - 1 - (n >> 1) : n >> 1; }

kernel void pool_rows(uint j [[thread_index_in_threadgroup]], uint2 group [[threadgroup_position_in_grid]], const device float2 *in [[buffer(0)]], device float2 *out [[buffer(1)]]) {
    threadgroup float2 x[M], y[M];
    for (uint q = 0; q < 8; q++) x[j + q * 64] = in[group.x * uint(M) + j + q * 64];
    threadgroup_barrier(mem_flags::mem_threadgroup);
    COSINES(x, y, j);
    for (uint q = 0; q < 8; q++) { uint n = j + q * 64; out[group.x * uint(M) + n] = x[sorted(n)]; }
}
kernel void pool_columns(uint j [[thread_index_in_threadgroup]], uint2 group [[threadgroup_position_in_grid]], const device float2 *in [[buffer(0)]], device float2 *out [[buffer(1)]]) {
    threadgroup float2 x[M], y[M];
    for (uint q = 0; q < 8; q++) x[j + q * 64] = in[(j + q * 64) * uint(M) + group.x];
    threadgroup_barrier(mem_flags::mem_threadgroup);
    COSINES(x, y, j);
    for (uint q = 0; q < 8; q++) { uint n = j + q * 64; out[n * uint(M) + group.x] = x[sorted(n)]; }
}
// The surface as a picture: how high it is, its slopes along x and z, and their squares together: in a smaller picture these say how much slope is lost in it.
kernel void pool_shows(uint2 id [[thread_position_in_grid]], constant WaterBasin &b [[buffer(0)]], const device float2 *in [[buffer(1)]], texture2d_array<float, access::write> out [[texture(0)]]) {
    int2 at = int2(id), last = M - 1;
    #define HIGH(X, Y) in[uint(clamp(at.y + (Y), 0, last.y)) * uint(M) + uint(clamp(at.x + (X), 0, last.x))].x
    float2 cell = b.size.xy / float(M);
    float h = HIGH(0, 0), l = HIGH(-1, 0), r = HIGH(1, 0), d = HIGH(0, -1), u = HIGH(0, 1);
    float2 slope = float2(r - l, u - d) / (2 * cell);
    out.write(float4(h, slope, dot(slope, slope)), id, 0);
}

// Behind what goes fast the sea is white. That spreads a little and goes out within some seconds.
kernel void wake_whitens(uint2 id [[thread_position_in_grid]], constant WaterBasin &b [[buffer(0)]], const device WaterStir *stirs [[buffer(1)]], const device float *was [[buffer(2)]], device float *out [[buffer(3)]]) {
    const uint at = id.y * uint(M) + id.x;
    const float2 p = (float2(id) + 0.5) / float(M) * b.size.xy;
    float white = b.how.w > 0 ? 0 : was[at] * exp(-0.30 * b.size.w);
    for (uint n = 0; n < uint(b.how.z); n++) {
        const device WaterStir &s = stirs[n + uint(b.from.x)];
        const float2 way = s.at.xy - s.was.xy, to = p - s.was.xy;
        const float wide = s.at.z * 0.95 + 0.10 + s.at.w * 0.10;
        const float2 off = to - way * saturate(dot(to, way) / max(dot(way, way), 1e-6));
        white = max(white, smoothstep(1.2, 6.0, s.how.x) * exp(-dot(off, off) / (wide * wide) - 0.30 * s.at.w));
    }
    out[at] = white;
}
kernel void wake_whitened(uint2 id [[thread_position_in_grid]], const device float *in [[buffer(0)]], texture2d_array<float, access::write> out [[texture(0)]]) { out.write(float4(in[id.y * uint(M) + id.x], 0, 0, 0), id, 0); }
