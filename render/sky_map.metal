#ifndef SURFACE_ONLY                                          // for a surface that somebody wrote, see custom.c
// ---------------------------------------------------------------- what lies over the painted sky: clouds, or a picture of a sky

// All of it is in one map, which a pixel, a mirror or a ray only looks up. Of clouds it does not hold the colour, but what a cloud does with light, so that a day can
// pass over them for nothing: x how much of the sun gets in, y and z how much light from above and from below there is, a how much of the sky behind still comes through.
// `clouds_lit` in sky.metal makes light of it.

struct SkyPart {
    uint4 at;            // where this part goes, and how large it is
    float4 from;         // x y: the place in its map of its first texel, z w: 1 / size of that map
    float4 sun;          // towards the sun, as the clouds see it, which may be turned. w: how many clouds
    float4 looks;        // x: along a ray
};

constant float CLOUD_LOW = 1400, CLOUD_HIGH = 4200;           // metres

// The other way round than cloud_uv.
static float3 cloud_way(float2 uv) {
    const float a = (uv.x - 0.5) * 2 * M_PI_F, e = pow(uv.y, 1 / 0.65) * M_PI_2_F;
    return float3(cos(e) * sin(a), sin(e), -cos(e) * cos(a));
}

// ---- a block of noise that repeats

static float3 sky_dice(int3 p, int wrap) {
    const uint3 q = uint3((p % wrap + wrap) % wrap);
    uint h = q.x * 0x8da6b343u ^ q.y * 0xd8163841u ^ q.z * 0xcb1ab31fu ^ uint(wrap) * 0x9e3779b9u;
    h = (h ^ h >> 15) * 0x2c1b3c6du; h = (h ^ h >> 12) * 0x297a2d39u; h ^= h >> 15;
    return float3(h & 1023, h >> 10 & 1023, h >> 20 & 1023) / 1023;
}
static float sky_perlin(float3 p, int wrap) {
    const float3 c = floor(p), f = p - c, u = f * f * f * (f * (f * 6 - 15) + 10);
    float v[8];
    for (int k = 0; k < 8; k++) { const int3 o = int3(k & 1, k >> 1 & 1, k >> 2); v[k] = dot(sky_dice(int3(c) + o, wrap) * 2 - 1, f - float3(o)); }
    return mix(mix(mix(v[0], v[1], u.x), mix(v[2], v[3], u.x), u.y), mix(mix(v[4], v[5], u.x), mix(v[6], v[7], u.x), u.y), u.z);
}
// 1 in the middle of a ball, 0 between them.
static float sky_balls(float3 p, int wrap) {
    const float3 c = floor(p), f = p - c;
    float near = 1;
    for (int k = 0; k < 27; k++) { const int3 o = int3(k % 3, k / 3 % 3, k / 9) - 1; const float3 to = float3(o) + sky_dice(int3(c) + o, wrap) - f; near = min(near, dot(to, to)); }
    return 1 - sqrt(near);
}
// x: heaps of balls joined by soft noise, the form of a cloud. y: finer balls, which gnaw at its edge.
kernel void cs_sky_noise(uint3 id [[thread_position_in_grid]], texture3d<float, access::write> out [[texture(0)]]) {
    const float3 p = (float3(id) + 0.5) / float(out.get_width());
    float soft = 0, k = 0.5;
    for (int n = 4; n <= 32; n *= 2) { soft += sky_perlin(p * n, n) * k; k *= 0.5; }
    const float heaps = sky_balls(p * 4, 4) * 0.625 + sky_balls(p * 8, 8) * 0.25 + sky_balls(p * 16, 16) * 0.125;
    const float fine = sky_balls(p * 8, 8) * 0.5 + sky_balls(p * 16, 16) * 0.3 + sky_balls(p * 32, 32) * 0.2;
    out.write(float4(saturate(mix(heaps, 1.0, saturate(soft * 1.4 + 0.5) * 0.62)), saturate(fine), 0, 1), id);
}

// ---- the clouds

struct CloudAt { float thick, high; };
constexpr sampler SKY_BLOCK(filter::linear, address::repeat);

static float sky_between(float v, float a, float b) { return saturate((v - a) / max(b - a, 1e-4)); }

// How thick the cloud is at a place, from 0 to 1. `p`: metres, from the eye. `high`: 0 where clouds begin, 1 where they end.
static float cloud_thick(texture3d<float> block, float3 p, float high, float much, bool fine) {
    // Where in the sky there are more of them, and how high they tower there.
    const float2 far = p.xz / 26000 + 0.37;
    const float wide = block.sample(SKY_BLOCK, float3(far, 0.31), level(0)).x * 0.65 + block.sample(SKY_BLOCK, float3(far.yx * 2.3, 0.77), level(0)).x * 0.35;
    const float cover = saturate(sky_between(wide, mix(0.74, 0.22, much), mix(0.95, 0.60, much)));
    if (cover <= 0) return 0;
    // Their lower side is flat, but not a floor: it hangs down in lobes and is torn open here and there, or a low sun would light it all alike.
    if (high < 0.16) high -= 0.13 * (1 - saturate(high / 0.16)) * (block.sample(SKY_BLOCK, p / float3(2300, 9000, 2300) + 0.15, level(0)).y * 0.65 + block.sample(SKY_BLOCK, p / float3(760, 3000, 760) + 0.45, level(0)).y * 0.35);
    const float top = mix(0.25, 1.0, cover * cover), body = smoothstep(0.0, 0.06, high) * (1 - smoothstep(top * 0.30, top, high));
    if (body <= 0) return 0;
    const float form = block.sample(SKY_BLOCK, p / 7400, level(0)).x;
    float thick = sky_between(form * body, 1 - cover * 0.90, 1.0 - cover * 0.25);
    if (thick <= 0 || !fine) return thick;
    // Balls on balls on balls gnaw at it, and at the lowest edge threads.
    const float up = saturate(0.55 + high * 4), a = block.sample(SKY_BLOCK, p / 3100, level(0)).y, b = block.sample(SKY_BLOCK, p / 1070 + 0.3, level(0)).y, c = block.sample(SKY_BLOCK, p / 370 + 0.6, level(0)).y;
    const float balls = saturate(((a * 0.50 + b * 0.31 + c * 0.19) - 0.28) / 0.42), bite = mix(1 - balls, balls, up);
    return saturate((thick - (1 - bite) * 0.80 * (1 - thick * 0.6)) * 3.6);
}

static float4 clouds_along(texture3d<float> block, float3 d, float3 to_sun, float much, int looks) {
    const float from = cloud_shell(d.y, CLOUD_LOW), to = min(cloud_shell(d.y, CLOUD_HIGH), from + 26000);
    if (d.y <= 0 || from > 90000) return float4(0, 0, 0, 1);
    const float step = (to - from) / looks;
    float3 light = 0;
    float through = 1, t = from + step * 0.5;
    for (int k = 0; k < looks; k++, t += step) {
        if (through < 0.01) break;
        const float3 p = d * t;
        const float up = length(p + float3(0, EARTH, 0)) - EARTH, high = (up - CLOUD_LOW) / (CLOUD_HIGH - CLOUD_LOW);
        const float thick = cloud_thick(block, p, high, much, true);
        if (thick <= 0) continue;
        // How much cloud lies between here and the sun.
        float deep = 0, s = 60, last = 0;
        for (int n = 0; n < 5; n++) {
            const float3 q = p + to_sun * (last + s * 0.5);
            const float h = (length(q + float3(0, EARTH, 0)) - EARTH - CLOUD_LOW) / (CLOUD_HIGH - CLOUD_LOW);
            deep += cloud_thick(block, q, h, much, n < 2) * s; last += s; s *= 1.9;
        }
        const float hold = 0.032, above = saturate(high * 1.1 + 0.1);                    // per metre in the thickest part
        const float lets = exp(-thick * hold * step), part = through * (1 - lets);
        light += float3(exp(-deep * hold * CLOUD_THROWN), float2(above, 1 - above) * mix(0.55, 1.0, exp(-thick * 1.6)) * 0.85) * part;
        through *= lets;
    }
    return float4(light, through);
}

// Thin ones, twice as high, made of ice and drawn out by the wind.
static float4 veils(float3 d, float much) {
    if (d.y <= 0.004 || much <= 0) return float4(0, 0, 0, 1);
    const float2 p = d.xz * cloud_shell(d.y, 8500) / 8500;
    const float2 bend = float2(cloud_noise(p * 0.40 + 4.1, 3), cloud_noise(p * 0.40 + 9.7, 3)) - 0.44;
    const float body = cloud_noise(float2(p.x * 0.52 + p.y * 0.24, p.y * 1.35 - p.x * 0.46) + bend * 1.9, 7);
    const float thick = smoothstep(mix(0.60, 0.36, much), mix(0.92, 0.72, much), body) * smoothstep(0.012, 0.20, d.y) * 0.62;
    return float4(float3(0.6, 0, 2.6) * thick, 1 - thick);
}

kernel void cs_sky_clouds(uint2 id [[thread_position_in_grid]], constant SkyPart &k [[buffer(0)]], texture3d<float> block [[texture(0)]], texture2d<float, access::write> out [[texture(1)]]) {
    if (any(id >= k.at.zw)) return;
    const float3 d = cloud_way((float2(id) + k.from.xy + 0.5) * k.from.zw);
    const float4 back = veils(d, k.sun.w), front = clouds_along(block, d, k.sun.xyz, k.sun.w, int(k.looks.x));
    out.write(float4(back.rgb * front.a + front.rgb, back.a * front.a), id + k.at.xy);
}

// ---- a picture of a sky

// Any kind of picture as one that is twice as wide as high. x of `k`: 0 it is one already, 1 a cross that lies, 2 one that stands; y and z: how large it becomes. As sky_place in sky.c.
kernel void cs_sky_opened(uint2 id [[thread_position_in_grid]], constant uint4 &k [[buffer(0)]], texture2d<float> from [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], sampler s [[sampler(0)]]) {
    if (any(id >= k.yz)) return;
    float2 at = (float2(id) + 0.5) / float2(k.yz);
    if (k.x) {
        const float a = (at.x - 0.5) * 2 * M_PI_F, b = at.y * M_PI_F;
        const float3 d = float3(sin(b) * sin(a), cos(b), -sin(b) * cos(a)), l = abs(d);
        float2 cell, p;                                      // which square, and where in it from -1 to 1, to the right and down
        if (l.y >= l.x && l.y >= l.z) { cell = float2(1, d.y > 0 ? 0 : 2); p = float2(d.x, d.y > 0 ? -d.z : d.z) / l.y; }
        else if (l.x >= l.z) { cell = float2(d.x > 0 ? 2 : 0, 1); p = float2(d.x > 0 ? d.z : -d.z, -d.y) / l.x; }
        else if (d.z < 0) { cell = float2(1, 1); p = float2(d.x, -d.y) / l.z; }
        else { cell = k.x == 1 ? float2(3, 1) : float2(1, 3); p = (k.x == 1 ? float2(-d.x, -d.y) : float2(d.x, d.y)) / l.z; }
        const float2 squares = k.x == 1 ? float2(4, 3) : float2(3, 4);
        at = (cell + 0.5 + p * (0.5 - 0.5 * squares.x / float(from.get_width()))) / squares;
    }
    out.write(float4(clamp(from.sample(s, at, level(0)).rgb, 0.0, 30000.0), 0), id);
}
#endif
