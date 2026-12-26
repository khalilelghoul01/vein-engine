// A small fluid simulation for the pictures of smoke and fire. See bake.m
#include <metal_stdlib>
using namespace metal;

struct Sim {
    uint4 size;                                              // cells each way; seed
    float4 step;                                             // seconds; seconds since the beginning; how strongly it curls; push of the turbulence
    float4 force;                                            // lift by heat; weight of smoke; cooling; how fast smoke thins out
    float4 burn;                                             // fuel per second that burns; heat of it; soot of it; how much it swells
    float4 source;                                           // where fuel comes in: height, radius, until when, how fast it goes up
    float4 view;                                             // middle of the picture in cells, half its width in cells
    float4 look;                                             // light lost per cell of smoke; glow; pixels each way; steps between two pictures * seconds
    float4 grown;                                            // how the middle moves and the width grows from this picture to the next one, in cells
};
constexpr sampler S(coord::normalized, filter::linear, address::clamp_to_edge);
constexpr sampler Z(coord::normalized, filter::linear, address::clamp_to_zero);

static uint mix_(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ x >> 16; }
static float3 hash3(int3 p, uint seed) {
    const uint h = mix_(uint(p.x) * 73856093u ^ uint(p.y) * 19349663u ^ uint(p.z) * 83492791u ^ seed * 2654435761u);
    return float3(h & 1023, h >> 10 & 1023, h >> 20 & 1023) / 511.5 - 1;
}
static float wave(float3 p, uint seed) {
    const float3 i = floor(p), f = p - i, u = f * f * f * (f * (f * 6 - 15) + 10);
    float v[8];
    for (int k = 0; k < 8; k++) { const float3 o = float3(k & 1, k >> 1 & 1, k >> 2); v[k] = dot(hash3(int3(i + o), seed), f - o); }
    return mix(mix(mix(v[0], v[1], u.x), mix(v[2], v[3], u.x), u.y), mix(mix(v[4], v[5], u.x), mix(v[6], v[7], u.x), u.y), u.z);
}
static float3 waves(float3 p, uint seed) { return float3(wave(p, seed), wave(p + 31.7, seed + 7), wave(p - 17.3, seed + 13)); }
// Turbulence without sources: the curl of three waves.
static float3 curl(float3 p, uint seed) {
    const float e = 0.05;
    const float3 x = waves(p + float3(e, 0, 0), seed) - waves(p - float3(e, 0, 0), seed), y = waves(p + float3(0, e, 0), seed) - waves(p - float3(0, e, 0), seed),
        z = waves(p + float3(0, 0, e), seed) - waves(p - float3(0, 0, e), seed);
    return float3(y.z - z.y, z.x - x.z, x.y - y.x) / (2 * e);
}

// What there is at the beginning. x: smoke, y: heat, z: fuel.
kernel void begin(uint3 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], texture3d<float, access::write> vel [[texture(0)]], texture3d<float, access::write> all [[texture(1)]]) {
    const float3 n = float3(s.size.xyz), p = (float3(id) + 0.5) / n.x;
    float3 v = 0; float4 a = 0;
    if (s.source.z <= 0) {                                   // a puff: some balls that touch each other, each with its own push
        const float3 mid = float3(0.5, s.source.x, 0.5), q = (p - mid) / s.source.y;
        // Three sizes of dents and knobs, so that it is torn from the beginning.
        const float d = length(q * float3(1, 1.12, 1)) + 0.3 * wave(p * 9, s.size.w + 3) + 0.42 * wave(p * 21, s.size.w + 4) + 0.25 * wave(p * 44, s.size.w + 5);
        const float body = smoothstep(1.0, 0.78, d);
        a = float4(body, body * (0.7 + 0.6 * wave(p * 13, s.size.w + 6)), body * s.burn.w, 0);
        v = s.source.w * body * (q * 0.55 + 0.16 * curl(p * 8, s.size.w) + 0.07 * curl(p * 19, s.size.w + 1));
    }
    vel.write(float4(v, 0), id); all.write(a, id);
}

// Where a cell came from, carried along the stream, with the error of one way there and back taken out.
static float4 carried(texture3d<float> t, texture3d<float> vel, float3 at, float dt, float3 scale, uint3 id) {
    const float3 one = 1 / float3(t.get_width(), t.get_height(), t.get_depth());
    const float3 v1 = vel.sample(S, at).xyz, mid = at - v1 * dt * 0.5 * scale, v = vel.sample(S, mid).xyz, from = at - v * dt * scale;
    const float4 there = t.sample(Z, from);
    const float3 v2 = vel.sample(S, from).xyz, back = from + v2 * dt * scale;
    const float4 better = there + 0.5 * (t.read(id) - t.sample(Z, back));
    float4 lo = 1e9, hi = -1e9;
    const float3 cells = from / one - 0.5, base = floor(cells);
    for (int k = 0; k < 8; k++) {
        const float4 c = t.sample(Z, (base + float3(k & 1, k >> 1 & 1, k >> 2) + 0.5) * one);
        lo = min(lo, c); hi = max(hi, c);
    }
    return clamp(better, lo, hi);
}
// Velocities are in widths of the box per second.
kernel void advect(uint3 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], texture3d<float> vel [[texture(0)]], texture3d<float> all [[texture(1)]],
                   texture3d<float, access::write> vel2 [[texture(2)]], texture3d<float, access::write> all2 [[texture(3)]]) {
    const float3 n = float3(s.size.xyz), one = 1 / n, at = (float3(id) + 0.5) * one, scale = n.x * one;
    vel2.write(carried(vel, vel, at, s.step.x, scale, id), id);
    all2.write(max(carried(all, vel, at, s.step.x, scale, id), 0), id);
}
kernel void spin(uint3 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], texture3d<float> vel [[texture(0)]], texture3d<float, access::write> out [[texture(1)]]) {
    const float3 one = 1 / float3(s.size.xyz), at = (float3(id) + 0.5) * one;
    const float3 x = (vel.sample(S, at + float3(one.x, 0, 0)) - vel.sample(S, at - float3(one.x, 0, 0))).xyz, y = (vel.sample(S, at + float3(0, one.y, 0)) - vel.sample(S, at - float3(0, one.y, 0))).xyz,
        z = (vel.sample(S, at + float3(0, 0, one.z)) - vel.sample(S, at - float3(0, 0, one.z))).xyz;
    const float3 w = float3(y.z - z.y, z.x - x.z, x.y - y.x) * 0.5 * float(s.size.x);
    out.write(float4(w, length(w)), id);
}
// Forces, burning and cooling. Writes how much the gas swells next to the velocity.
kernel void push(uint3 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], texture3d<float> vel [[texture(0)]], texture3d<float> all [[texture(1)]], texture3d<float> spins [[texture(2)]],
                 texture3d<float, access::write> vel2 [[texture(3)]], texture3d<float, access::write> all2 [[texture(4)]]) {
    const float3 n = float3(s.size.xyz), one = 1 / n, at = (float3(id) + 0.5) * one, p = (float3(id) + 0.5) / n.x;
    const float dt = s.step.x, now = s.step.y;
    float3 v = vel.read(id).xyz;
    float4 a = all.read(id);
    if (now < s.source.z) {                                  // fuel comes in through a torn disc
        const float3 q = p - float3(0.5, s.source.x, 0.5);
        // Gas comes out in some places between the logs, more here, then more there.
        float in = 0;
        for (int k = 0; k < 9; k++) {
            const float3 h = hash3(int3(k, 21, 4), s.size.w);
            const float a = k * 2.4 + h.x * 0.3, far = sqrt((k + 0.3) / 9.0) * (0.85 + 0.15 * h.y) * s.source.y;
            const float2 at = far * float2(cos(a * 1.0), sin(a)) + 0.02 * float2(wave(float3(k, now * 1.7, 0.5), s.size.w), wave(float3(k, 7.5, now * 1.6), s.size.w));
            const float strong = saturate(0.55 + 1.5 * wave(float3(k * 3.7, now * 1.9, 0.3), s.size.w + 2) + (k < 2 ? 0.3 : -0.12));
            const float high = 0.05 * (1 - far / s.source.y) + 0.02 * h.z;
            in = max(in, saturate((s.source.y * (0.12 + 0.13 * strong) - length(q.xz - at)) * n.x / 2.0) * strong * saturate(1.5 - abs(q.y - high) * n.x / 2.0));
        }
        in *= smoothstep(s.source.z, s.source.z * 0.6, now);
        a.z = max(a.z, in); a.y = max(a.y, in * 0.7);
        v = mix(v, float3(0, s.source.w, 0) + curl(float3(q.xz * 7, now * 4), s.size.w + 5) * 0.12 * s.source.w, in);
    }
    const float burns = a.y > 0.12 ? min(a.z, s.burn.x * dt * (0.4 + a.y)) : 0;
    a.z -= burns; a.y += burns * s.burn.y; a.x += burns * s.burn.z;
    const float hot = min(a.y, 4.0);
    a.y = max(hot - dt * s.force.z * (0.12 * hot + hot * hot * hot * 0.5), 0.0);
    a.x *= exp(-dt * s.force.w);
    v.y += dt * (s.force.x * a.y - s.force.y * a.x);
    const float3 grow = float3(spins.sample(S, at + float3(one.x, 0, 0)).w - spins.sample(S, at - float3(one.x, 0, 0)).w, spins.sample(S, at + float3(0, one.y, 0)).w - spins.sample(S, at - float3(0, one.y, 0)).w,
        spins.sample(S, at + float3(0, 0, one.z)).w - spins.sample(S, at - float3(0, 0, one.z)).w);
    v += dt * s.step.z / n.x * cross(grow / (length(grow) + 1e-3), spins.read(id).xyz);
    const float there = saturate(a.x * 2 + a.y * 2);
    v += dt * s.step.w * there * (curl(p * 7 + float3(0, -now * 0.7, 0), s.size.w + 11) + 0.6 * curl(p * 17 + float3(0, -now * 1.3, now), s.size.w + 12)) * 0.4;
    // Still air at the walls, so that nothing piles up there.
    const float3 e = min(float3(id), n - 1 - float3(id));
    v *= smoothstep(0.0, 5.0, min(min(e.x, e.y), e.z) + 1);
    vel2.write(float4(v, burns * s.burn.w / dt), id); all2.write(a, id);
}
kernel void spread(uint3 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], texture3d<float> vel [[texture(0)]], texture3d<float, access::write> div [[texture(1)]]) {
    const int3 n = int3(s.size.xyz) - 1, i = int3(id);
    const float d = vel.read(uint3(min(i + int3(1, 0, 0), n))).x - vel.read(uint3(max(i - int3(1, 0, 0), 0))).x + vel.read(uint3(min(i + int3(0, 1, 0), n))).y - vel.read(uint3(max(i - int3(0, 1, 0), 0))).y
        + vel.read(uint3(min(i + int3(0, 0, 1), n))).z - vel.read(uint3(max(i - int3(0, 0, 1), 0))).z;
    div.write(float4(0.5 * d * float(s.size.x) - vel.read(id).w), id);
}
static float beside(texture3d<float> p, int3 i, int3 n) { return any(i < 0) || any(i >= n) ? 0 : p.read(uint3(i)).x; }
kernel void press(uint3 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], texture3d<float> p [[texture(0)]], texture3d<float> div [[texture(1)]], texture3d<float, access::write> out [[texture(2)]]) {
    const int3 n = int3(s.size.xyz), i = int3(id);
    const float h = 1 / float(s.size.x);
    const float sum = beside(p, i + int3(1, 0, 0), n) + beside(p, i - int3(1, 0, 0), n) + beside(p, i + int3(0, 1, 0), n) + beside(p, i - int3(0, 1, 0), n) + beside(p, i + int3(0, 0, 1), n) + beside(p, i - int3(0, 0, 1), n);
    out.write(float4((sum - div.read(id).x * h * h) / 6), id);
}
kernel void settle(uint3 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], texture3d<float> vel [[texture(0)]], texture3d<float> p [[texture(1)]], texture3d<float, access::write> out [[texture(2)]]) {
    const int3 n = int3(s.size.xyz), i = int3(id);
    const float3 g = float3(beside(p, i + int3(1, 0, 0), n) - beside(p, i - int3(1, 0, 0), n), beside(p, i + int3(0, 1, 0), n) - beside(p, i - int3(0, 1, 0), n), beside(p, i + int3(0, 0, 1), n) - beside(p, i - int3(0, 0, 1), n));
    out.write(float4(vel.read(id).xyz - g * 0.5 * float(s.size.x), 0), id);
}

// How much smoke lies between each cell and the outside, along the six directions. One thread for each line of cells.
kernel void shade(uint2 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], constant uint &axis [[buffer(1)]], texture3d<float> all [[texture(0)]], texture3d<float, access::read_write> up [[texture(1)]],
                  texture3d<float, access::read_write> down [[texture(2)]]) {
    const uint3 n = s.size.xyz;
    const uint long_ = n[axis];
    float sum = 0;
    for (uint k = 0; k < long_; k++) {
        const uint3 c = axis == 0 ? uint3(k, id) : axis == 1 ? uint3(id.x, k, id.y) : uint3(id, k);
        const float d = all.read(c).x * s.look.x;
        float4 v = down.read(c); v[axis] = sum + 0.5 * d; down.write(v, c);
        sum += d;
    }
    sum = 0;
    for (uint k = long_; k-- > 0;) {
        const uint3 c = axis == 0 ? uint3(k, id) : axis == 1 ? uint3(id.x, k, id.y) : uint3(id, k);
        const float d = all.read(c).x * s.look.x;
        float4 v = up.read(c); v[axis] = sum + 0.5 * d; up.write(v, c);
        sum += d;
    }
}
// Light that arrives through that much smoke. The later parts have been thrown about many times and reach deeper.
static float3 arrives(float3 tau) { return (exp(-tau) + 0.55 * exp(-0.38 * tau) + 0.3 * exp(-0.14 * tau)) / 1.85; }

struct Texel { float4 a, b, c; };                            // light from the right, left, above, and how much it covers; light from below, front, back, and glow; movement, heat
kernel void view(uint2 id [[thread_position_in_grid]], constant Sim &s [[buffer(0)]], device Texel *out [[buffer(1)]], texture3d<float> all [[texture(0)]], texture3d<float> vel [[texture(1)]],
                 texture3d<float> up [[texture(2)]], texture3d<float> down [[texture(3)]]) {
    const uint wide = uint(s.look.z);
    const float3 n = float3(s.size.xyz);
    float3 high = 0, low = 0; float covers = 0, glow = 0, heat = 0; float2 moves = 0; float seen = 0;
    const int more = 2;
    for (int k = 0; k < more * more; k++) {
        const float2 sub = (float2(k % more, k / more) + 0.5) / more, q = float2(0, 1 - s.view.z) + (float2(id) + sub) / float(wide) * 2 - 1;      // -1 to 1, y down; higher than wide by view.z
        const float2 c = s.view.xy + float2(q.x, -q.y) * s.view.w;
        float left = 1;
        for (int z = int(n.z) * 2 - 1; z >= 0; z--) {        // from the front, which is at large z
            const float3 at = float3(c, (float(z) + 0.5) * 0.5) / n;
            const float4 a = all.sample(Z, at);
            const float d = a.x * s.look.x * 0.5, part = left * (1 - exp(-d));
            const float hot = a.y, shines = s.look.y * 0.5 * smoothstep(0.35, 1.2, hot) * hot * hot;
            if (part > 1e-6 || shines > 1e-6) {
                const float3 u = up.sample(S, at).xyz, w = down.sample(S, at).xyz;
                high += part * arrives(u); low += part * arrives(w);
                const float e = left * shines, counts = part + min(e, 1.0);
                glow += e; heat += e * hot;
                // Against the frame, which moves and grows itself.
                const float2 v = vel.sample(S, at).xy * n.x * s.look.w;
                moves += counts * ((v - s.grown.xy) / s.view.w - float2(q.x, -q.y) * s.grown.w / s.view.w); seen += counts;
            }
            left *= exp(-d);
        }
        covers += 1 - left;
    }
    const float k = 1.0 / (more * more), by = covers > 1e-5 ? 1 / covers : 0;
    out[id.y * wide + id.x] = { float4(high.x * by, low.x * by, high.y * by, covers * k), float4(low.y * by, high.z * by, low.z * by, glow * k),
        float4(seen > 1e-5 ? moves / seen * float2(1, -1) : 0, glow > 1e-6 ? heat / glow : 0, 0) };
}
