#ifndef SURFACE_ONLY                                          // for a surface that somebody wrote, see custom.c
// ---------------------------------------------------------------- fog, mist, and the light in it. See air.c

// The space in front of the camera is cut into columns, and each column into steps that get longer with the distance. cs_air works out for every step how thick
// the air is and what light arrives there, and adds it up from front to back, so that everything at any distance finds its fog with one look.
// The sun is kept apart: its shafts are thinner than a column. fs_air_sun follows the way of every second pixel through the sun's shadows.

// One fog. The first three rows lead from the world into its own space, which reaches from -1 to 1.
struct AirOne {
    float4 rows[3];
    float4 body;                                             // light lost per metre; form: 0 everywhere, 1 box, 2 ball; soft edge as a part of it; how strongly it lights up towards the sun
    float4 color;                                            // w: dust
    float4 lies;                                             // its floor; one over the metres above it where it ends, or 0; how much it comes in patches; how much they swirl
    float4 bank, shred;                                      // how far the two sizes of patches have drifted; w: one over how large the pattern is
};
// Where something went through the air. from, to: w is how many seconds ago. how: how wide it is, how much it stirs, how much higher than wide it is.
struct AirWake { float4 from, to, how; };
struct AirAll {
    float4x4 last_clip;                                      // of the last picture, not moved
    float4 steps, last_steps;                                // see air_step. w of the first: one over the farthest
    float4 how;                                              // x: how much the past counts. yzw: where in its cell each cell looks, 0 to 1
    float4 sun;                                              // the sun's light as the air shows it. w: how many steps along the way of a pixel
    float4 sky;                                              // light from all sides where no probes are
    uint4 size;                                              // columns, rows, steps, fogs
    float4 shows[18];                                        // how much each lamp of the list shows in the air
    float4 dust;                                             // how far the specks have drifted, as a part of the space they fill; w: a clock that goes round once in 64 seconds
    uint4 more;                                              // wakes, specks
    AirOne all[16];
    AirWake wakes[32];
};

constexpr sampler AIR_SMOOTH(filter::linear, address::clamp_to_edge);
constexpr sampler AIR_ROUND(filter::linear, address::repeat);
constexpr sampler AIR_SHADOW(filter::linear, address::clamp_to_edge, compare_func::less_equal);

// Metres straight ahead to steps, 0 to 1, and back.
static float air_step(float4 s, float deep) { return log(1 + deep * s.x) * s.y; }
static float air_deep(float4 s, float step) { return (exp(step / s.y) - 1) / s.x; }

// How light goes on in small drops: most of it straight ahead, some of it everywhere. 1 when it is the same in all directions. `ahead`: 1 is as usual.
static float air_phase(float c, float ahead) {
    const float g = 0.80, w = min(0.42 * ahead, 0.9), soft = 1 + 0.35 * c * min(ahead, 1.0);
    const float x = rsqrt(1 + g * g - 2 * g * c);
    return soft * (1 - w) + w * (1 - g * g) * x * x * x;
}

// What haze sends on of the light of the sun. That straight ahead has its color. That to all sides was thrown about more than once: under a low sun it has come through so much
// of the same haze that little is left of it, and the light of the whole sky has mixed with it.
static float3 air_sun(constant Globals &g, float3 sun, float c, float ahead) {
    const float low = sun_low(g), even = (1 + 0.35 * c * min(ahead, 1.0)) * (1 - min(0.42 * ahead, 0.9));
    return (sun * (air_phase(c, ahead) - even) + mix(sun, float3(luma(sun)), 0.5 * low) * (even * (1 - 0.85 * low))) * 0.25;
}

struct AirHere { float thick, ahead; float3 color; };        // light lost per metre, and of all fogs together how much it shines towards the sun and its colour

// How much of a fog is at a place because of its box or ball: from 0 at its end to 1 where it is whole.
static float air_inside(constant AirOne &f, float3 at) {
    float inside = 1;
    if (f.body.y > 0.5) {
        const float4 h = float4(at, 1);
        const float3 p = float3(dot(f.rows[0], h), dot(f.rows[1], h), dot(f.rows[2], h)), q = f.body.y > 1.5 ? float3(length(p), 0, 0) : abs(p);
        if (max3(q) >= 1) return 0;
        const float3 e = smoothstep(0.0, 1.0, (1 - q) / max(f.body.z, 1e-3));
        inside = e.x * e.y * e.z;
        if (f.lies.z > 0) {                              // what comes in shreds has no corners
            const float3 r = q * q;
            inside = mix(inside, smoothstep(0.0, 1.0, (1 - sqrt(length(r))) / max(f.body.z * 1.5, 1e-3)), f.lies.z);
        }
    }
    return inside;
}

// `wide`: how large the cell is that asks. What is smaller than that is left out, as it would only flicker.
static AirHere air_here(constant AirAll &a, float3 at, texture3d<float> noise, float wide) {
    AirHere o = { 0, 0, 0 };
    for (uint k = 0; k < a.size.w; k++) {
        constant AirOne &f = a.all[k];
        float t = f.body.x;
        const float inside = air_inside(f, at);
        if (inside <= 0) continue;
        const float above = at.y - f.lies.x;
        float ends = f.lies.y;
        if (ends > 0 && above * ends > 2.0) continue;
        if (f.lies.z > 0) {
            float3 p = at * f.bank.w + f.bank.xyz;
            const float2 big = noise.sample(AIR_ROUND, p, level(0)).rg;
            p = at * f.shred.w + f.shred.xyz + (big.g - 0.5) * f.lies.w * float3(0.35, 0.2, -0.3);
            const float there = saturate(1.6 - wide * f.shred.w * 9), m = big.r + (there > 0 ? (noise.sample(AIR_ROUND, p, level(0)).r - 0.5) * 0.55 * there : 0.0);
            // Where it lies on the ground, a bank is higher too, and between two of them it hardly rises.
            ends /= mix(1.0, 0.18 + 1.8 * smoothstep(0.28, 0.75, m), f.lies.z);
            // Towards the end of a box only the thickest shreds are left, so that it does not look like a box.
            const float low = 0.30 + 0.5 * (1 - inside);
            t *= mix(inside, saturate(inside * 4) * smoothstep(low, low + 0.48, m) * (f.lies.y > 0 ? 1.7 : 2.1), f.lies.z);
        } else t *= inside;
        if (ends > 0) {                                      // thick on the ground, and gone at its top
            const float up = saturate(above * ends);
            t *= (1 - up) * (1 - up) * (1 + 0.5 * up);
        }
        if (t <= 0) continue;
        o.thick += t; o.ahead += t * f.body.w; o.color += t * f.color.rgb;
    }
    if (o.thick > 0) { o.ahead /= o.thick; o.color /= o.thick; }
    return o;
}

// How much of the sun gets to a place through the fog itself, 1 for all: only thick fog has a light side and a dark one, thin fog is the same all over.
// `at` must not jump about from picture to picture, or it flickers.
static float air_shade(constant AirAll &a, constant Globals &g, float3 at, texture3d<float> noise, float thick, float wide) {
    const float much = smoothstep(0.06, 0.16, thick);
    if (much <= 0 || g.counts.x == 0) return 1;
    const float far = clamp(1.1 / thick, 0.5, 8.0);
    float deep = 0;
    for (uint k = 0; k < 2; k++) deep += air_here(a, at + g.sun_dir.xyz * far * (k == 0 ? 0.35 : 1.1), noise, wide).thick;
    deep *= far * 0.7;
    return mix(1.0, max(exp(-deep), 0.45 * exp(-0.3 * deep)) + 0.08, much);
}

// Which wakes a column of cells may touch. `way`: from the camera, one metre straight ahead, `wide`: how wide the column is there.
static uint air_wakes(constant AirAll &a, float3 eye, float3 way, float wide) {
    uint near = 0;
    for (uint k = 0; k < a.more.x; k++) {
        constant AirWake &w = a.wakes[k];
        const float3 middle = (w.from.xyz + w.to.xyz) * 0.5 - eye;
        const float reach = length(w.to.xyz - w.from.xyz) * 0.5 + w.how.x * (2.2 + 0.6 * max(w.from.w, w.to.w)) * 2.4 + w.how.z, x = max(dot(middle, way) / dot(way, way), 0.0);
        if (distance(middle, way * x) < reach + x * wide) near |= 1u << k;
    }
    return near;
}
// What went through it leaves a hole, a thicker rim around that, and curls. Returns the place where to look for the fog instead. `left`: how much of it is there.
static float3 air_stirred(constant AirAll &a, uint near, float3 at, thread float &left) {
    left = 1;
    float3 there = at;
    while (near) {
        constant AirWake &w = a.wakes[ctz(near)];
        near &= near - 1;
        const float3 go = w.to.xyz - w.from.xyz;
        const float long2 = max(dot(go, go), 1e-6), x = saturate(dot(at - w.from.xyz, go) / long2), ago = mix(w.from.w, w.to.w, x), size = w.how.x * (2.2 + 0.6 * ago);
        float3 off = at - w.from.xyz - go * x;
        off.y -= clamp(off.y, -w.how.z, w.how.z);
        const float q = dot(off, off) / (size * size);
        if (q > 6) continue;
        const float power = w.how.y * exp(-0.3 * ago) * saturate(4.5 - ago), hole = exp(-0.7 * q * q) * power;       // even inside, with a soft end
        left *= max(1 - 0.95 * hole, 0.0) * (1 + 0.5 * q * hole);
        // The curl turns the pattern. The height stays nearly the same, or thick fog from the ground would fill the hole.
        const float3 curl = (cross(go / sqrt(long2), off) * 1.4 - off * 0.4) * hole * (0.4 + ago);
        there += float3(curl.x, clamp(curl.y, -0.1, 0.1), curl.z);
    }
    return there;
}

struct AirMaps {
    depth2d<float> near [[texture(0)]];
    depth2d_array<float> lamps [[texture(1)]];
    texture2d<float> soft [[texture(2)]];                    // the light probes
    texture2d<float> far [[texture(3)]];
    texture3d<float> noise [[texture(4)]];
    texture3d<float> past [[texture(5)]];
    texture3d<float, access::write> now [[texture(6)]];      // light that the cell sends on, and the light lost per metre, spread over the last pictures
    texture3d<float, access::write> sum [[texture(7)]];      // all light from there to the camera but the sun's, and how much is left of what is behind
    texture3d<float, access::write> sunny [[texture(8)]];    // the sun's as if nothing threw a shadow, and what is left once more
};

// Light from all sides at a place in the air, from the probes around it that see it.
static float4 air_probes(constant Globals &g, texture2d<float> soft, texture2d<float> far, float3 at) {
    const float2 near_size = float2(PROBES.x * PROBES.z * SIDE, PROBES.y * GRIDS * SIDE), far_size = near_size * (FAR_SIDE / SIDE);
    float4 all = 0;
    for (uint l = 0; l < g.field.x && all.a < 0.99; l++) {
        const float gap = g.level[l].w;
        const float3 p = (at - g.level[l].xyz) / gap, last = float3(PROBES - 1);
        const float inside = min(min(min(p.x, last.x - p.x), min(p.y, last.y - p.y)), min(p.z, last.z - p.z));
        const float here = saturate((inside + 0.6) / 0.9) * (1 - all.a);
        if (here <= 0.002) continue;
        const int3 low = clamp(int3(floor(p)), int3(0), PROBES - 2);
        const float3 f = saturate(p - float3(low));
        float4 a = 0;
        for (int k = 0; k < 8; k++) {
            const int3 off = int3(k & 1, k >> 1 & 1, k >> 2), q = low + off;
            const float3 part = mix(1 - f, f, float3(off));
            float w = max(part.x * part.y * part.z, 1e-4);
            const int2 tile = probe_tile(g, q, int(l));
            const float4 up = soft.sample(AIR_SMOOTH, probe_uv(tile, float3(0.36, 0.86, 0.36), SIDE, near_size), level(0));
            if (up.a < 0.5) continue;
            const float3 down = soft.sample(AIR_SMOOTH, probe_uv(tile, float3(-0.36, -0.86, -0.36), SIDE, near_size), level(0)).rgb;
            const float3 from = at - (g.level[l].xyz + float3(q) * gap);
            const float d = length(from);
            const float2 seen = far.sample(AIR_SMOOTH, probe_uv(tile, from / max(d, 1e-5), FAR_SIDE, far_size), level(0)).xy;
            if (d > seen.x) {
                const float spread = max(abs(seen.y - seen.x * seen.x), gap * gap * 0.0004), over = d - seen.x, c = spread / (spread + over * over);
                w *= max(c * c * c, 1e-3);
            }
            a += float4((up.rgb + down) * 0.5 * w, w);
        }
        if (a.a > 1e-6) all += float4(a.rgb / a.a, 1) * here * saturate(a.a * 400);
    }
    return all.a > 0 ? float4(all.rgb / all.a, all.a) : float4(0);
}

// The light of all lamps that reach a place in the air. `wide`: of the cell, so that a lamp inside of one does not flash.
static float3 air_lamps(constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, constant uint *masks, constant AirAll &a, depth2d_array<float> t,
                        float2 uv, float deep, float3 at, float3 way, float ahead, float wide) {
    float3 sum = 0;
    const uint2 tile = min(uint2(saturate(uv) * float2(g.tiles.xy)), g.tiles.xy - 1);
    const uint bin = uint(clamp(log2(max(deep, 0.1) * 10) * 4.5, 0.0, float(g.tiles.z - 1)));
    for (uint w = 0; w < 2; w++) {
        uint mask = masks[(g.tiles.z + tile.y * g.tiles.x + tile.x) * 2 + w] & masks[bin * 2 + w];
        while (mask) {
            const uint k = ctz(mask) + w * 32;
            mask &= mask - 1;
            Lamp l = lamps[g.counts.x + k];
            const uint n = g.counts.x + k;
            const float show = n < 72 ? a.shows[n >> 2][n & 3] : 1;
            float3 to; float d;
            if (l.color.w > 1.5) {                           // the edge of a cone is as soft as the cell is wide there, or one sees the cells as steps
                const float soft = min(wide * 0.6 / max(distance(l.place.xyz, at), wide), 0.5) * sqrt(saturate(1 - l.dir.w * l.dir.w));
                l.dir.w -= soft; l.extra.x = min(l.extra.x + soft, 1.0);
            }
            float fade = show > 0 ? lamp_reach(l, at, to, d) : 0;
            if (fade <= 0) continue;
            fade *= d * d / (d * d + wide * wide * 0.25);
            if (l.extra.y >= 0) {
                uint layer;
                const float4 q = in_lamp(shadows, l, at, 1.0 / t.get_width(), layer);
                if (q.z >= 0) fade *= t.sample_compare(AIR_SHADOW, q.xy, layer, q.z, level(0));
            }
            sum += l.color.rgb * fade * show * air_phase(dot(to, way), ahead * 0.6);
        }
    }
    return sum;
}

kernel void cs_air(uint3 id [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], constant AirAll &a [[buffer(1)]], constant Lamp *lamps [[buffer(2)]],
                   constant Shadow *shadows [[buffer(3)]], constant uint *masks [[buffer(4)]], AirMaps t) {
    if (any(id.xy >= a.size.xy)) return;
    const uint steps = a.size.z;
    const float2 cell = 1 / float2(a.size.xy);
    const float2 mid = (float2(id.xy) + 0.5) * cell, uv = (float2(id.xy) + a.how.yz) * cell;
    const float4 qm = g.unproject * float4(mid * float2(2, -2) + float2(-1, 1), 0.5, 1), qj = g.unproject * float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);
    const float3 seen_mid = qm.xyz / -qm.z, seen = qj.xyz / -qj.z;          // both one metre straight ahead
    const float3 middle = world_way(g, seen_mid), way = world_way(g, seen), look = normalize(way);
    const float longer = length(seen_mid), wide = 2 * abs(g.unproject[1][1]) * cell.y;
    // The farthest thing behind this column: no light from behind a wall may count for the air in front of it.
    float deepest = 0, own = 0;
    float3 clear = way;                                      // the way to that farthest thing, which nothing stands in
    {
        const int2 from = int2(float2(id.xy) * cell * g.size.xy), to = int2(float2(id.xy + 1) * cell * g.size.xy), at = min(int2(uv * g.size.xy), int2(g.size.xy) - 1);
        int2 far = from;
        float z = -1;
        for (int y = from.y; y < to.y; y += 2) for (int x = from.x; x < to.x; x += 2) { const float n = t.near.read(uint2(x, y)); if (n > z) { z = n; far = int2(x, y); } }
        const float3 end = seen_from(g, far, min(z, 0.99999));
        deepest = z >= 1 ? 1e9 : -end.z;
        clear = world_way(g, end / -end.z);
        z = t.near.read(uint2(at));
        own = z >= 1 ? 1e9 : -seen_from(g, at, z).z;
    }
    const float3 sunny = a.sun.rgb;
    const float c = dot(look, g.sun_dir.xyz);
    const uint wakes = air_wakes(a, g.eye.xyz, middle, wide);
    float left = 1, z0 = 0;
    float3 light = 0, sun = 0, from_sides = a.sky.rgb, tint = 1;
    float ahead = 0;
    for (uint k = 0; k < steps; k++) {
        const float z1 = air_deep(a.steps, (float(k) + 1) / float(steps));
        float z = mix(z0, z1, a.how.w);
        if (z0 < deepest && z > deepest) z = mix(z0, deepest, a.how.w);
        const float3 at = g.eye.xyz + way * z, still = g.eye.xyz + middle * mix(z0, z1, 0.5);
        const float3 lit = z < own ? at : g.eye.xyz + clear * z;             // under a roof, the way of this picture may have come out above it already
        const float size = max(wide * z, (z1 - z0) * 0.5);
        float4 s = 0;
        float shade = 1, old = 0;
        if (a.how.x > 0) {
            const float4 q = a.last_clip * float4(still, 1);
            const float3 was = float3(q.xy / max(q.w, 1e-4) * float2(0.5, -0.5) + 0.5, air_step(a.last_steps, q.w));
            if (q.w > 0 && all(was > 0) && all(was < 1)) { s = t.past.sample(AIR_SMOOTH, was, level(0)); old = a.how.x; }
        }
        // Well behind the last thing that is seen, and where the fog in front hides everything, what it was is good enough. In a window about half of all cells are there.
        if (!(a.steps.z > 0 && old > 0 && (z0 > deepest * 1.1 + 0.5 || left < 0.003))) {
            const float4 past = s;
            s = 0;
            float there = 1;
            const float3 from = wakes ? air_stirred(a, wakes, at, there) : at;
            AirHere h = air_here(a, from, t.noise, size);
            h.thick *= there;
            if (h.thick > 0) {
                shade = air_shade(a, g, still, t.noise, h.thick, size);
                // The light from all sides changes slowly along the way: worked out at every fourth step.
                const bool open = z0 < deepest;              // behind the last thing nobody sees it, but the next picture may
                if (g.field.x > 0 && open && k % 4 == 0) {
                    const float4 p = air_probes(g, t.soft, t.far, lit);
                    from_sides = mix(a.sky.rgb, mix(float3(luma(p.rgb)), p.rgb, 0.75), p.a);
                }
                float3 l = from_sides * (0.4 + 0.6 * shade);
                if (g.counts.y > 0 && open) l += air_lamps(g, lamps, shadows, masks, a, t.lamps, uv, z, lit, look, h.ahead, size) * 0.25;
                s = float4(l * h.color * h.thick, h.thick);
                tint = h.color; ahead = h.ahead;
            }
            s = mix(s, past, old);
        }
        t.now.write(s, uint3(id.xy, k));
        const float lost = s.a * (z1 - z0) * longer, stays = exp(-lost), part = lost > 1e-4 ? (1 - stays) / s.a : (z1 - z0) * longer;
        light += left * s.rgb * part;
        if (s.a > 0) sun += left * (1 - stays) * tint * air_sun(g, sunny, c, ahead) * shade;
        left *= stays;
        t.sum.write(float4(light, left), uint3(id.xy, k));
        t.sunny.write(float4(sun, left), uint3(id.xy, k));
        z0 = z1;
    }
}

// Where to look in the sums for a distance: they hold what is in front of the end of each step.
static float3 air_place(constant AirAll &a, float2 uv, float deep) { return float3(uv, air_step(a.steps, deep) - 0.5 / float(a.size.z)); }

// The ways of a picture smooth between each other. `at`: in pixels of theirs, `last`: the last of them. The texture may be larger than the picture, with old ones behind it.
static float2 air_ways(texture2d<float> t, float2 at, int2 last) {
    return t.sample(AIR_SMOOTH, clamp(at, 0.5, float2(last) + 0.5) / float2(t.get_width(), t.get_height()), level(0)).xy;
}

// Every 4 by 4 pixels take turns so that each sixteenth of a step is looked at once, and neighbours look far from each other.
static float air_turn(constant Globals &g, int2 p) {
    const int a = p.x ^ p.y, b = p.y;
    return fract((float((a & 1) * 32 + (b & 1) * 16 + (a >> 1 & 1) * 8 + (b >> 1 & 1) * 4 + (a >> 2 & 1) * 2 + (b >> 2 & 1)) + 0.5) / 64 + g.shift.w);
}

// Between which two distances a way can meet fog at all. With nothing but a cloud somewhere, all steps go into the cloud.
static float2 air_between(constant AirAll &a, float3 eye, float3 way, float deep) {
    float2 all = float2(deep, 0);
    for (uint k = 0; k < a.size.w; k++) {
        constant AirOne &f = a.all[k];
        if (f.body.y < 0.5) return float2(0, deep);
        const float3 o = float3(dot(f.rows[0], float4(eye, 1)), dot(f.rows[1], float4(eye, 1)), dot(f.rows[2], float4(eye, 1)));
        float3 d = float3(dot(f.rows[0].xyz, way), dot(f.rows[1].xyz, way), dot(f.rows[2].xyz, way));
        d = select(d, float3(1e-9), abs(d) < 1e-9);
        const float3 one = (-1 - o) / d, two = (1 - o) / d;
        const float in = max(max3(min(one, two)), 0.0f), out = min(-max3(-max(one, two)), deep);
        if (in < out) all = float2(min(all.x, in), max(all.y, out));
    }
    return all;
}

// How much of the sun reaches the air along the first `deep` metres of a way, 0 to 1. `way`: from the camera, one metre straight ahead. `whole`: all light of the
// sun up to there, as if nothing threw a shadow. The way is cut into `n` steps that are about equally bright, and each is looked at twice.
static float air_sunny(constant AirAll &a, constant Globals &g, constant Shadow *shadows, depth2d_array<float> sun, texture3d<float> sunny,
                       float2 uv, float3 way, float deep, float4 whole, float n, float turn) {
    const float2 span = air_between(a, g.eye.xyz, way, deep);
    if (span.x >= span.y) return 1;
    const float gone = (1 - clamp(whole.a, 0.001f, 0.999f)) / n, per = (span.x - span.y) / log(1 - gone * n), full = luma(whole.rgb);
    float sum = 0, before = 0, to = span.x;
    // From the world into the pictures of the sun a way stays straight, and it leaves them one after the other.
    uint c = 0;
    float3 o = 0, d = 0;
    float until = -1, layer = 0;                             // how far the picture reaches that is looked at now
    for (int j = 1, last = int(n); j <= last; j++) {
        const float from = to;
        to = j < last ? span.x - log(1 - float(j) * gone) * per : span.y;
        const float upto = max(j < last ? luma(sunny.sample(AIR_SMOOTH, air_place(a, uv, to), level(0)).rgb) : full, before);     // the last step ends where the way ends
        float free = 0;
        for (int k = 0; k < 2; k++) {
            const float x = mix(from, to, (turn + float(k)) * 0.5);
            while (x >= until && c < g.counts.z) {
                const float since = until;
                o = (shadows[c].clip * float4(g.eye.xyz, 1)).xyz; d = (shadows[c].clip * float4(way, 0)).xyz;
                const float3 out = (select(float3(-0.985, -0.985, 0.0), float3(0.985, 0.985, 0.995), d > 0) - o) / select(d, float3(1e-9), abs(d) < 1e-9);
                until = min(out.x, min(out.y, out.z));
                layer = shadows[c].info.y;
                // A shaft in a window is wider than several dots of this picture. The next coarser one costs much less to look at, if the same piece of the way is in it.
                // But where its dots are large, planted trees have fewer leaves in it and throw their shadow from farther back. The same choice is made in many_lit_air.
                const uint wider = c + 1;
                if (a.steps.z > 0 && wider < g.counts.z && (g.many.y == 0 || shadows[wider].info.x < 0.035)) {
                    const float3 o1 = (shadows[wider].clip * float4(g.eye.xyz, 1)).xyz, d1 = (shadows[wider].clip * float4(way, 0)).xyz, p = o1 + d1 * max(since, span.x), q = o1 + d1 * min(until, span.y);
                    if (all(max(abs(p.xy), abs(q.xy)) < 0.985) && min(p.z, q.z) > 0 && max(p.z, q.z) < 0.995) { o = o1; d = d1; layer = shadows[wider].info.y; }
                }
                o.xy = float2(o.x, -o.y) * 0.5 + 0.5; d.xy = float2(d.x, -d.y) * 0.5;
                c++;
            }
            free += x < until ? sun.sample_compare(AIR_SHADOW, o.xy + d.xy * x, uint(layer), o.z + d.z * x, level(0)) : 1.0;
        }
        sum += (upto - before) * free;
        before = upto;
    }
    return before > 0 ? sum * 0.5 / before : 1;
}

// The same for every second pixel each way. y: how far that way went, as a logarithm.
fragment float2 fs_air_sun(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant AirAll &a [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                           depth2d<float> near [[texture(0)]], depth2d_array<float> sun [[texture(1)]], texture3d<float> sunny [[texture(2)]]) {
    const int2 h = int2(i.at.xy), p = min(h * 2 + int2(g.share.zw), int2(g.size.xy) - 1);
    const float z = near.read(uint2(p)), far = 1 / a.steps.w;
    const float3 end = seen_from(g, p, min(z, 0.99999));
    const float deep = z >= 1 ? far : min(-end.z, far), mark = log2(max(deep, 0.01));
    const float2 uv = (float2(p) + 0.5) * g.size.zw;
    const float4 whole = sunny.sample(AIR_SMOOTH, air_place(a, uv, deep), level(0));
    if (luma(whole.rgb) < 1e-5) return float2(1, mark);
    return float2(air_sunny(a, g, shadows, sun, sunny, uv, world_way(g, end / -end.z), deep, whole, a.sun.w * 0.5, air_turn(g, h)), mark);
}
// The average over one 4 by 4 pattern. Ways that end in very different places are kept apart.
fragment float2 fs_air_smooth(Full i [[stage_in]], constant Globals &g [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
    const int2 h = int2(i.at.xy), last = (int2(g.size.xy) + 1) / 2 - 1;
    const float own = t.read(uint2(h)).y;
    float sum = 0, total = 0, off = 0;
    for (int k = 0; k < 4; k++) {                            // four at a time
        const float2 q = air_ways(t, float2(h) + float2(k & 1, k >> 1) * 2 - 1, last);
        sum += q.x; off = max(off, abs(q.y - own));
    }
    if (off < 0.12) return float2(sum * 0.25, own);
    sum = 0;
    for (int y = -2; y < 2; y++) for (int x = -2; x < 2; x++) {
        const float2 q = t.read(uint2(clamp(h + int2(x, y), int2(0), last))).xy;
        const float w = saturate(1.6 - 2.0 * abs(q.y - own)) + 0.02;
        sum += q.x * w; total += w;
    }
    return float2(sum / total, own);
}

// Beyond the last step only the fogs without an end count, without patches.
static float4 air_beyond(constant Globals &g, constant AirAll &a, float3 way, float from, float to, float sunny) {
    const int n = 4;
    float lost = 0, ahead = 0;
    float3 color = 0;
    const float more = log(to / from) / n, times = exp(more);
    float s = from * sqrt(times);
    for (int k = 0; k < n; k++, s *= times) {
        const float long_ = s * more, y = g.eye.y + way.y * s;
        for (uint i = 0; i < a.size.w; i++) {
            constant AirOne &f = a.all[i];
            if (f.body.y > 0.5) continue;
            float t = f.body.x * long_ * smoothstep(900.0, 300.0, y - f.lies.x);
            if (f.lies.y > 0) { const float up = saturate((y - f.lies.x) * f.lies.y); t *= (1 - up) * (1 - up) * (1 + 0.5 * up); }
            lost += t; ahead += t * f.body.w; color += t * f.color.rgb;
        }
    }
    if (lost <= 0) return float4(0, 0, 0, 1);
    color /= lost; ahead /= lost;
    const float left = exp(-lost);
    return float4(color * (a.sky.rgb + air_sun(g, a.sun.rgb, dot(way, g.sun_dir.xyz), ahead) * sunny) * (1 - left), left);
}

// The air between a place and the camera, over its light. `deep`: metres straight ahead. `sunny`: how much of the sun reaches that way. `shaft`: see sun_shafts.
static float3 air_over(constant Globals &g, constant AirAll &a, texture3d<float> sum, texture3d<float> suns, float sunny, float shaft, float3 c, float2 uv, float deep, float3 seen) {
    const float far = 1 / a.steps.w;
    const float3 at = air_place(a, uv, min(deep, far));
    const float4 l = sum.sample(AIR_SMOOTH, at, level(0));
    const float3 s = suns.sample(AIR_SMOOTH, at, level(0)).rgb;
    if (deep > far && l.a > 0.001) {
        const float longer = length(seen);
        const float4 b = air_beyond(g, a, world_way(g, seen / longer), far * longer, min(deep, 8000.0) * longer, shaft);
        c = c * b.a + b.rgb;
    }
    return c * l.a + l.rgb + s * (sunny * shaft);
}

// ---- for everything that is drawn after the light, as glass, sparks and letters. In C, `air_given` hands out what these ask for.

// The air in front of one place: the light it adds (rgb), and how much of what is there it leaves (a). `uv`: where in the picture, 0 to 1. `deep`: metres straight
// ahead. `turn`: 0 to 1, another one for every pixel or thing, against steps. Something that covers `a` of a pixel with the light `c` becomes c * f.a + f.rgb * a.
static float4 air_front(constant Globals &g, constant AirAll &a, constant Shadow *shadows, depth2d_array<float> sun, texture3d<float> sum, texture3d<float> suns,
                        float2 uv, float deep, float turn) {
    if (a.size.w == 0 && g.wet[0].w <= 0) return float4(0, 0, 0, 1);
    const float near = min(deep, 1 / a.steps.w);
    const float4 q = g.unproject * float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);
    const float3 seen = q.xyz / -q.z;                        // one metre straight ahead
    if (g.wet[0].w > 0) {
        const InWater w = in_water(g.wet[0].rgb, g.wet[0].w, g.wet[1].y);
        const float3 d = normalize(world_way(g, seen));
        const float path = deep * length(seen);
        return float4(water_sends(g, w, d, 1) * water_holds(w, d, path), max3(water_left(w, path)));
    }
    const float4 whole = suns.sample(AIR_SMOOTH, air_place(a, uv, near), level(0));
    const float sunny = g.counts.z > 0 && luma(whole.rgb) > 1e-5 ? air_sunny(a, g, shadows, sun, suns, uv, world_way(g, seen), near, whole, 4, turn) : 1;
    const float3 none = air_over(g, a, sum, suns, sunny, 1, 0, uv, deep, seen), one = air_over(g, a, sum, suns, sunny, 1, 1, uv, deep, seen);
    return float4(none, one.g - none.g);
}
// The same for one pixel at `at`, its place and depth as they come into a fragment shader. `c` is squeezed and comes back so.
static float3 air_before(constant Globals &g, constant AirAll &a, constant Shadow *shadows, depth2d_array<float> sun, texture3d<float> sum, texture3d<float> suns, float3 c, float3 at) {
    if (a.size.w == 0 && g.wet[0].w <= 0) return c;
    const float4 f = air_front(g, a, shadows, sun, sum, suns, at.xy * g.size.zw, -seen_from(g, int2(at.xy), min(at.z, 0.99999)).z, air_turn(g, int2(at.xy)));
    c /= max(1 - max3(c), 0.002);
    if (g.wet[0].w > 0) c *= water_tints(g, length(seen_from(g, int2(at.xy), min(at.z, 0.99999))));
    c = min(c * f.a + f.rgb, 500);
    return c / (1 + max3(c));
}

// Puts the air in front of the picture that is there already, in the same pass.
fragment float4 fs_air(Full i [[stage_in]], float4 under [[color(0)]], constant Globals &g [[buffer(0)]], constant AirAll &a [[buffer(1)]],
                       depth2d<float> near [[texture(0)]], texture3d<float> sum [[texture(1)]], texture3d<float> suns [[texture(2)]], texture2d<float> rays [[texture(3)]], texture2d<float> map [[texture(4)]]) {
    const int2 p = int2(i.at.xy);
    const float z = near.read(uint2(p));
    float3 seen = seen_from(g, p, min(z, 0.99999));
    const float deep = z >= 1 ? 1e6 : -seen.z;
    seen /= -seen.z;
    float sunny = 1;
    if (g.counts.z > 0) {                                    // from the four nearest ways, those that end at the same place first
        const int2 by = int2(g.share.zw), last = (int2(g.size.xy) + 1) / 2 - 1;
        const float2 where = float2(p - by) * 0.5, low = floor(where), f = where - low;
        const float own = log2(clamp(deep, 0.01, 1 / a.steps.w));
        const float2 all = air_ways(rays, where + 0.5, last);
        sunny = all.x;
        if (abs(all.y - own) > 0.12) {                       // at the edge of something: each on its own
            float total = 0;
            sunny = 0;
            for (int k = 0; k < 4; k++) {
                const int2 off = int2(k & 1, k >> 1);
                const float2 q = rays.read(uint2(clamp(int2(low) + off, int2(0), last))).xy, part = mix(1 - f, f, float2(off)) * 0.9 + 0.05;
                const float w = part.x * part.y * (saturate(1.6 - 2.0 * abs(q.y - own)) + 0.01);
                sunny += q.x * w; total += w;
            }
            sunny /= total;
        }
    }
    float3 c = under.rgb / max(1 - max3(under.rgb), 0.002);
    c = min(max(air_over(g, a, sum, suns, sunny, sun_shafts(g, map, normalize(world_way(g, seen))), c, (float2(p) + 0.5) * g.size.zw, deep, seen), 0), 500);
    return float4(c / (1 + max3(c)), under.a);
}

// ---- fine specks that float in the light. They fill a cube of AIR_CUBE metres that goes along with the camera: who leaves it on one side comes back on the other.
constant float AIR_CUBE = 10;
struct AirSpeck { float4 at [[position]]; float size [[point_size]]; float3 light [[flat]]; };
vertex AirSpeck vs_air_dust(uint id [[vertex_id]], constant Globals &g [[buffer(0)]], constant AirAll &a [[buffer(1)]], constant Lamp *lamps [[buffer(2)]], constant Shadow *shadows [[buffer(3)]],
                            constant uint *masks [[buffer(4)]], depth2d<float> near [[texture(0)]], depth2d_array<float> sun [[texture(1)]], depth2d_array<float> of_lamps [[texture(2)]]) {
    AirSpeck o = { float4(2, 2, 0, 1), 0, 0 };
    uint n = id * 747796405u + 2891336453u;
    float r[6];
    for (int k = 0; k < 6; k++) { n = (n ^ n >> 15) * 2246822519u; n = (n ^ n >> 13) * 3266489917u; n ^= n >> 16; r[k] = float(n & 0xffffff) / 16777216; }
    const float3 ahead = -float3(g.view[0].z, g.view[1].z, g.view[2].z), mid = g.eye.xyz + ahead * 3.5;
    // Each one swings on its own way, a whole number of times in one round of the clock.
    const float3 swing = sin(2 * M_PI_F * (a.dust.w * float3(5 + id % 7, 4 + id % 5, 6 + id % 3) + float3(r[3], r[4], r[5])));
    const float3 p = mid + (fract(float3(r[0], r[1], r[2]) + a.dust.xyz + swing * 0.016 - mid / AIR_CUBE) - 0.5) * AIR_CUBE;
    const float deep = -(g.view * float4(p, 1)).z;
    if (deep < 0.3) return o;
    const float4 c = g.clip * float4(p, 1);
    const float2 uv = c.xy / c.w * float2(0.5, -0.5) + 0.5;
    if (any(uv <= 0) || any(uv >= 1) || near.read(uint2(uv * g.size.xy)) < c.z / c.w) return o;
    float much = 0;
    for (uint k = 0; k < a.size.w; k++) {
        constant AirOne &f = a.all[k];
        if (f.color.w <= 0) continue;
        const float up = f.lies.y > 0 ? saturate((p.y - f.lies.x) * f.lies.y) : 0;
        much += f.color.w * air_inside(f, p) * (1 - up) * (1 - up);
    }
    const float3 edge = abs(p - mid) * (2 / AIR_CUBE);
    much = min(much, 2.0) * saturate((1 - max3(edge)) * 5) * smoothstep(0.3, 0.9, deep);
    if (much <= 0.01) return o;
    float lit = 1;
    for (uint k = 0; k < g.counts.z; k++) {
        const float3 q = (shadows[k].clip * float4(p, 1)).xyz;
        if (max(abs(q.x), abs(q.y)) > 0.985 || q.z > 0.99) continue;
        lit = sun.sample_compare(AIR_SHADOW, float2(q.x, -q.y) * 0.5 + 0.5, uint(shadows[k].info.y), q.z, level(0));
        break;
    }
    const float3 look = normalize(p - g.eye.xyz);
    float3 light = a.sun.rgb * lit * air_phase(dot(look, g.sun_dir.xyz), 1.8);
    if (g.counts.y > 0) light += air_lamps(g, lamps, shadows, masks, a, of_lamps, uv, deep, p, look, 1.6, 0.02);
    // In the shade nobody sees them. Smaller than a pixel one only gets darker. Each one turns, and shines when its flat side faces the light.
    const float px = mix(0.0016, 0.0060, r[3] * r[3] * r[3]) / (2 * abs(g.unproject[1][1]) * g.size.w * deep), size = clamp(px, 1.5, 12.0);
    const float turns = sin(2 * M_PI_F * (a.dust.w * float(17 + id % 23) + r[5]));
    light *= 4.0 * min(px * px / (size * size), 1.0) * (0.35 + 0.95 * turns * turns) * much;
    if (max3(light) < 0.004) return o;
    o.at = c; o.size = size; o.light = min(light, 30);
    return o;
}
fragment float4 fs_air_dust(AirSpeck i [[stage_in]], float2 in [[point_coord]], float4 under [[color(0)]]) {
    float3 c = under.rgb / max(1 - max3(under.rgb), 0.002);
    c = min(c + i.light * smoothstep(1.0, 0.3, length(in - 0.5) * 2), 500);
    return float4(c / (1 + max3(c)), under.a);
}

// ---- the pattern of the patches: 64 by 64 by 64, and it goes on without a seam on all sides. r: soft forms, g: larger ones for the swirl.
static float air_dot(int3 cell, float3 f, int period, uint seed) {
    uint3 c = uint3((cell % period + period) % period);
    uint n = c.x * 73856093u ^ c.y * 19349663u ^ c.z * 83492791u ^ seed * 2654435761u;
    n = (n ^ n >> 15) * 2246822519u; n = (n ^ n >> 13) * 3266489917u; n ^= n >> 16;
    const float z = float(n & 0xffff) / 32767.5 - 1, w = float(n >> 16) / 65536 * 2 * M_PI_F, r = sqrt(max(1 - z * z, 0.0));
    return dot(float3(cos(w) * r, sin(w) * r, z), f);
}
static float air_wave(float3 p, int period, uint seed) {
    const int3 i = int3(floor(p));
    const float3 f = p - float3(i), u = f * f * f * (f * (f * 6 - 15) + 10);
    float n[8];
    for (int k = 0; k < 8; k++) { const int3 o = int3(k & 1, k >> 1 & 1, k >> 2); n[k] = air_dot(i + o, f - float3(o), period, seed); }
    return mix(mix(mix(n[0], n[1], u.x), mix(n[2], n[3], u.x), u.y), mix(mix(n[4], n[5], u.x), mix(n[6], n[7], u.x), u.y), u.z);
}
kernel void cs_air_noise(uint3 id [[thread_position_in_grid]], texture3d<float, access::write> out [[texture(0)]]) {
    if (any(id >= 64)) return;
    const float3 p = (float3(id) + 0.5) / 64;
    const float3 bend = float3(air_wave(p * 4, 4, 11), air_wave(p * 4, 4, 12), air_wave(p * 4, 4, 13)) * 0.09;
    float a = 0, k = 1;
    for (int n = 0; n < 4; n++) { a += air_wave((p + bend) * float(4 << n), 4 << n, uint(n)) * k; k *= 0.52; }
    const float b = air_wave(p * 4, 4, 21) + 0.5 * air_wave(p * 8, 8, 22);
    out.write(float4(saturate(a * 0.62 + 0.5), saturate(b * 0.7 + 0.5), 0, 1), id);
}
#endif
