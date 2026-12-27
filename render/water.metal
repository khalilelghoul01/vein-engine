// ---------------------------------------------------------------- water: its shape, and the light on it, in it and through it. The waves come from water_waves.metal.

struct WaterLook {
    float4 place;                                            // the middle, y at rest. w: metres from the eye to the last ring of the mesh
    float4 size, cos_turn, sin_turn;                         // the tiles of waves, see water_waves.metal
    float4 steep[9];                                         // for each layer, how much of its slope is lost in each smaller picture of it, as a square
    float4 color;                                            // deep down. w: how much of the light one metre takes, for the clearest colour
    float4 waves;                                            // metres from trough to crest; slopes too small for any picture, as a square; how much foam; seconds
    float4 fan;                                              // the mesh: the middle and half the width of the fan, in radians; metres to the first ring; the eye above the water
    float4 span;                                             // for a flat camera instead: the middle of what it sees, half as wide and as long. Otherwise how deep the water is in x
    float4 breaks;                                           // how much the surface is squeezed together where it breaks, how pointed crests are; 1 when there were waves in the last picture; how strong the finest ripples are, which are the last layer once more, smaller
    float4 wind;                                             // the way it blows along x and z, metres per second, how much it draws foam out to streaks
    float4 rect;                                             // of a pool or a river: half its width and length, how it is turned as a cosine and a sine
    float4 pool;                                             // which picture its own waves are in, how strong the layers of waves are, metres of one of its cells, which water this is, from 1
    float4 rain;                                             // how hard it rains, 1 is a usual rain; slopes of the finest ripples that the wind makes, as a square
    uint4 mesh;                                              // columns, rows, what the id picture holds; 1 for a flat camera, 2 when rays were followed and 4 for a pool, 16 for a river that runs
};
constant uint FLAT_EYE = 1, FOLLOWED = 2, BASIN = 4, NEARLY = 8, RUNNING = 16, WAKES = 32, WAKES_NEW = 64;
// The first look of a picture also says which water the eye is in, in the bits from the ninth on: 0 for none, and how many looks there are, in those from the 17th on. With NEARLY each pixel finds out for itself, from the glass
// of the camera, which is this many metres in front of the eye.
constant float GLASS = 0.12;

struct WaterCorner {
    float4 at [[position]];
    float4 from_eye;                                         // divided by w: where it is, from the eye. w is 0 at the horizon
    float3 still;                                            // the same without the waves
    float3 since;                                            // how far it has moved since the last picture
};

static float least(float3 c) { return min(c.r, min(c.g, c.b)); }
// How much of the light a metre of the water takes away: of its own colour the least.
static float3 water_takes(constant WaterLook &w) { return w.color.w * (0.7 + 3.2 * pow(saturate(1 - w.color.rgb / max(max3(w.color.rgb), 1e-3)), 1.35)); }
// The water as the rules in wet.metal want it, `deep` metres under its surface.
static InWater water_like(constant WaterLook &w, float deep) { return in_water(w.color.rgb, 1.1 / w.color.w, deep); }
// Seen through water everything is sent a little off its way again and again: a point becomes a spot, this many metres wide.
static float water_soft(constant WaterLook &w, float far) { const float x = 0.55 * w.color.w * far; return far * 0.25 * (1 - exp(-x * sqrt(x))); }
// The light of the sky inside the water. The colour of the water is what one sees of it, so the blue of the sky does not count for all of it once more.
static float3 water_glow(float3 open) { return mix(float3(luma(open)), open, 0.55); }
static float2 water_uv(constant WaterLook &w, int layer, float2 p) {
    return float2(w.cos_turn[layer] * p.x + w.sin_turn[layer] * p.y, w.cos_turn[layer] * p.y - w.sin_turn[layer] * p.x) / w.size[layer];
}
// Gusts: waves are not equally high everywhere. This also hides that tiles repeat.
static float water_gust(float2 p, float size) { return 0.72 + 0.56 * wave(p / (size * 0.83) + 3.7); }

// From the world into a pool, from its middle along its sides, and slopes back.
static float2 water_own(constant WaterLook &w, float2 p) { float2 q = p - w.place.xz; return float2(w.rect.z * q.x - w.rect.w * q.y, w.rect.w * q.x + w.rect.z * q.y); }
static float2 water_turned(constant WaterLook &w, float2 s) { return float2(w.rect.z * s.x + w.rect.w * s.y, w.rect.z * s.y - w.rect.w * s.x); }
static float2 water_held(constant WaterLook &w, float2 p) { return w.place.xz + water_turned(w, clamp(water_own(w, p), -w.rect.xy, w.rect.xy)); }
static float2 water_in(constant WaterLook &w, float2 p) { return water_own(w, p) / (2 * w.rect.xy) + 0.5; }
// A square of the sea around the eye has waves of its own as a pool has: the wakes of what goes through it. How much of them shows here: none at the edge of it.
static float water_wakes(constant WaterLook &w, float2 p) {
    if (!(w.mesh.w & WAKES)) return 0;
    const float2 q = abs(p - w.place.xz) / w.rect.xy;
    return smoothstep(0.98, 0.78, max(q.x, q.y));
}

// ---- rivers. How the water runs is worked out once, see water_run.blood; its two pictures say how high it stands, how fast it goes and how white it is, and how
// steep and how deep. Of a river `pool.x` says which two, and `wind.z` how fast it runs now against then.
struct WaterRun { float level, white, deep, speed, stands, drifts; float2 v, slope; };
static WaterRun water_runs(constant WaterLook &w, texture2d_array<float> runs, sampler still, float2 p) {
    const float2 uv = water_in(w, p);
    const uint at = uint(w.pool.x) * 2;
    const float4 a = runs.sample(still, uv, at, level(0)), b = runs.sample(still, uv, at + 1, level(0));
    WaterRun r;
    r.level = a.x; r.white = a.w * saturate(w.wind.z); r.deep = b.z;
    r.v = water_turned(w, a.yz) * w.wind.z; r.speed = length(r.v);
    r.slope = water_turned(w, b.xy);
    // Waves that stay where the ground makes them, as `RunAt.stands`, and ripples that the water takes along.
    const float enough = saturate(r.deep / 0.25);
    r.stands = enough * (0.3 + 1.9 * smoothstep(0.5, 3.0, r.speed) + 1.6 * r.white);
    r.drifts = enough * (0.35 + 1.25 * smoothstep(0.2, 2.2, r.speed) + 0.8 * r.white);
    return r;
}
// What drifts is drawn twice, half a turn apart: each time it starts anew somewhere else while nobody sees it, so that the stream never draws it out to threads.
struct WaterDrift { float2 off[2]; float share[2]; };
static WaterDrift water_drift(constant WaterLook &w, thread const WaterRun &r, float2 p) {
    const float lasts = 2;                                   // seconds. The clock begins anew after 1024
    const float t = w.waves.w / lasts + 1.7 * wave(p / 9.0 + 1.3);
    WaterDrift o;
    for (int n = 0; n < 2; n++) {
        const float at = t + 0.5 * float(n), part = fract(at);
        const float turn = floor(at) + 0.5 * float(n);
        o.off[n] = r.v * lasts * (part - 0.5) + float2(fract(turn * 0.7549), fract(turn * 0.5698)) * 37;
        o.share[n] = 1 - abs(2 * part - 1);
    }
    return o;
}

// Rings around the eye, near ones close together, the last one at the horizon itself, so that there is neither an end nor a seam.
vertex WaterCorner vs_water(uint id [[vertex_id]], constant Globals &g [[buffer(0)]], constant WaterLook &w [[buffer(1)]], texture2d_array<float> lift [[texture(0)]],
                            texture2d_array<float> before [[texture(1)]], texture2d_array<float> pool [[texture(2)]], texture2d_array<float> pool_before [[texture(3)]],
                            texture2d_array<float> runs [[texture(4)]], sampler s [[sampler(0)]], sampler still [[sampler(2)]]) {
    const bool basin = w.mesh.w & BASIN, running = w.mesh.w & RUNNING;
    uint across = id % (w.mesh.x + 1), row = id / (w.mesh.x + 1);
    float2 at = float2(across, row) / float2(w.mesh.xy), way, p;
    float apart;
    WaterCorner o;
    o.since = 0;
    float3 eye = g.eye.w > 0 ? g.eye.xyz : float3(w.span.x, 0, w.span.y);
    if (running) {                                           // an even net, its columns along the river
        p = w.place.xz + water_turned(w, (at.yx * 2 - 1) * w.rect.xy);
        apart = max(w.rect.x * 2 / float(w.mesh.y), w.rect.y * 2 / float(w.mesh.x));
    } else if (w.mesh.w & FLAT_EYE) {
        p = w.span.xy + (at * 2 - 1) * w.span.zw;
        apart = max(w.span.z * 2 / float(w.mesh.x), w.span.w * 2 / float(w.mesh.y));
    } else {
        float a = w.fan.x + (at.x * 2 - 1) * w.fan.y, grow = log(w.place.w / w.fan.z) / float(w.mesh.y - 1), r = w.fan.z * exp(grow * float(row));
        way = float2(cos(a), sin(a));
        p = eye.xz + way * r;
        apart = r * max(grow, 2 * w.fan.y / float(w.mesh.x));
        if (row == w.mesh.y && !basin) {
            o.at = g.clip * float4(way.x, 0, way.y, 0);
            o.from_eye = float4(way.x, 0, way.y, 0); o.still = float3(way, 0);
            return o;
        }
    }
    if (basin && !running) p = water_held(w, p);             // what lies outside is folded onto the edge
    float3 moved = 0;
    WaterRun r;
    if (running) r = water_runs(w, runs, still, p);
    for (int k = 0; k < 4; k++) {
        float lod = log2(apart * 256 / w.size[k]) + 0.5;
        if (lod > 7.5) continue;
        float2 uv = water_uv(w, k, p);
        float much = smoothstep(7.5, 6.0, lod) * (k < 2 ? water_gust(p, w.size[k]) : 1) * w.pool.y * (running ? r.stands : 1.0);
        float3 l = lift.sample(s, uv, k, level(max(lod, 0.0))).xyz * much;
        moved += l;
        if (w.breaks.z > 0 && k < 3) o.since += l - before.sample(s, uv, k, level(max(lod, 0.0))).xyz * much;
    }
    float3 world = float3(p.x, w.place.y, p.y) + moved;
    if (running) {
        world.y += r.level;
        o.since += float3(r.v.x, 0, r.v.y) * w.breaks.z * saturate(0.3 + r.white);
    } else if (basin) {
        float2 uv = water_in(w, p);
        float lod = max(log2(apart / w.pool.z), 0.0), high = pool.sample(still, uv, uint(w.pool.x), level(lod)).x;
        world.y += high;
        if (w.breaks.z > 0) o.since.y += high - pool_before.sample(still, uv, uint(w.pool.x), level(lod)).x;
        world.xz = water_held(w, world.xz);
    } else if (const float share = water_wakes(w, p)) {
        const float2 uv = water_in(w, p);
        const float lod = max(log2(apart / w.pool.z), 0.0), high = pool.sample(still, uv, uint(w.pool.x), level(lod)).x;
        world.y += high * share;
        if (w.breaks.z > 0 && !(w.mesh.w & WAKES_NEW)) o.since.y += (high - pool_before.sample(still, uv, uint(w.pool.x), level(lod)).x) * share;
    }
    o.at = g.clip * float4(world, 1);
    o.from_eye = float4(world - eye, 1); o.still = float3(p - eye.xz, 1);
    return o;
}

// What one pixel of water is like, before any light: its slope along x and z, how much slope is too small to be seen as a square, how much foam; how far away it is;
// 0 for the picture that says which object is where, and how it has moved since the last picture, with the number of the water in w.
struct WaterFace { float4 face [[color(0)]]; float far [[color(1)]]; float4 since [[color(2)]]; };
// Each drop of rain makes a ring that widens and dies. In every square there is one at a time, and four nets of squares lie over each other, each turned another way, so that no
// pattern shows. xy: slopes, z: how white it is where a drop has just hit, w: slopes too small for this pixel, as a square.
static uint rain_mixed(uint x) { x = (x ^ (x >> 16)) * 0x7feb352d; x = (x ^ (x >> 15)) * 0x846ca68b; return x ^ (x >> 16); }
static float4 water_rain(float2 p, float seconds, float much, float pixel) {
    const float near = 1 - smoothstep(0.012, 0.035, pixel), rough = 0.0035 * min(much, 2.0);
    if (near <= 0) return float4(0, 0, 0, rough);
    float2 slope = 0;
    float white = 0;
    for (int k = 0; k < 4; k++) {
        const float turn = 0.7 + float(k) * 1.31, c = cos(turn), s = sin(turn);
        const float2 q = float2(c * p.x - s * p.y, s * p.x + c * p.y) / 0.46 + float(k) * 7.37, cell = floor(q);
        const uint own = rain_mixed(uint(int(cell.x)) * 0x9e3779b9u ^ rain_mixed(uint(int(cell.y)) + uint(k) * 7919u));
        const float turns = seconds / (0.75 + 0.35 * float(own & 255) / 255) + float((own >> 8) & 255) / 28, age = fract(turns);
        const uint one = rain_mixed(own + uint(floor(turns)) * 0x85ebca6bu);
        const float3 now = float3(uint3(one, one >> 10, one >> 20) & 1023) / 1023;
        if (now.z > much * 0.55) continue;                   // the harder it rains, the fewer squares have a pause
        const float2 off = (q - cell - 0.5 - (now.xy - 0.5) * 0.36) * 0.46;
        const float far = length(off), at = 0.012 + age * 0.13, wide = 0.010 + age * 0.012, x = (far - at) / wide;
        if (abs(x) > 3) continue;
        // A crest with a trough on both sides, highest while it is young.
        const float2 up = off / max(far, 1e-3) * (1.5 * x * (x * x - 1.5) * exp(-x * x)) * 1.05 * (1 - age) * (1 - age) * smoothstep(0.0, 0.05, age);
        slope += float2(c * up.x + s * up.y, c * up.y - s * up.x);
        white = max(white, (1 - smoothstep(0.004, 0.011, far)) * (1 - smoothstep(0.05, 0.14, age)));
    }
    return float4(slope * near, white * near, rough * (1 - near));
}

static WaterFace water_face(WaterCorner i, constant Globals &g, constant WaterLook &w, texture2d_array<float> lift, texture2d_array<float> tilt, texture2d_array<float> pool, texture2d_array<float> runs,
                            sampler s, sampler still) {
    const bool running = w.mesh.w & RUNNING;
    bool flat_eye = w.mesh.w & FLAT_EYE;
    float3 eye = g.eye.w > 0 ? g.eye.xyz : float3(w.span.x, 0, w.span.y);
    float3 to = i.from_eye.xyz / max(i.from_eye.w, 1e-6);
    float2 p = i.still.xy / max(i.still.z, 1e-6);
    float far = length(to);
    float3 d = flat_eye ? -g.eye.xyz : to / far;
    // How much water one pixel covers: along the look much more than across.
    float pixel = flat_eye ? 2 * w.span.w * g.size.w * 0.7 : far * 2 * g.unproject[1][1] * g.size.w * g.share.x;
    if (w.fan.w < 0 && !flat_eye) pixel += water_soft(w, far);
    float2 way = normalize(d.xz + 1e-6);
    float along = pixel / max(abs(d.y), 0.06);
    float2 gx = float2(-way.y, way.x) * pixel, gy = way * along;
    float4 sum = 0;
    float2 squeezed = 0;
    const bool breaks = w.waves.z > 0 && w.wind.z > 4;       // no wind, no white crests
    float lost = w.waves.y * 0.25, foam = 0, crest = 1, hidden = 0;
    float2 world = eye.xz + p;
    WaterRun r;
    WaterDrift drift;
    float2 shares = 0;
    if (running) { r = water_runs(w, runs, still, world); drift = water_drift(w, r, world); shares = float2(drift.share[0], drift.share[1]); shares *= r.drifts / length(shares); }
    for (int k = 0; k < 4; k++) {
        // The dear lookup goes in up to eight steps along the look, for the two smaller sizes in four: they are the first to be too small to see, and then count as rough.
        const float across = max(pixel, along / (k < 2 || w.rain.w > 0 ? 8.0 : 4.0));
        float cell = w.size[k] / 256, wide = log2(max(along / cell, 1e-3)), thin = log2(max(across / cell, 1e-3));
        float gust = (k < 2 ? water_gust(world, w.size[k]) : 1) * w.pool.y, gust2 = gust * gust * (running ? r.stands * r.stands + r.drifts * r.drifts : 1.0);
        float a = clamp(wide, 0.0, 8.0), b = clamp(thin, 0.0, 8.0);
        int ai = int(min(a, 7.0)), bi = int(min(b, 7.0));
        float less = gust2 * 0.5 * (mix(w.steep[ai][k], w.steep[ai + 1][k], a - float(ai)) + mix(w.steep[bi][k], w.steep[bi + 1][k], b - float(bi)));
        lost += less;
        if (k < 3) hidden += less;
        if (thin > 8) continue;
        float2 uv = water_uv(w, k, world), dx = water_uv(w, k, gx * (across / pixel)), dy = water_uv(w, k, gy);
        float4 q = 0;
        if (running) {                                       // the largest stay where the ground makes them, the smallest all go with the stream
            const float still_ones = k == 3 ? 0.0 : r.stands, going = k == 0 ? 0.0 : 1.0;
            if (still_ones > 0.02) q = tilt.sample(s, uv, k, gradient2d(dx, dy)) * gust * still_ones;
            if (going > 0) for (int n = 0; n < 2; n++) if (shares[n] > 0.05) q += tilt.sample(s, water_uv(w, k, world - drift.off[n]), k, gradient2d(dx, dy)) * gust * shares[n];
        } else q = tilt.sample(s, uv, k, gradient2d(dx, dy)) * gust;
        sum += q;
        if (k < 3) squeezed += q.zw;
        if (k < 3 && breaks) {
            const float4 l = lift.sample(s, uv, k, level(clamp((wide + thin) * 0.5, 0.0, 8.0)));      // foam does not need the dear lookup of the slopes
            // White water breaks on the crests of the large waves. As the tiles of these and those of the smaller ones never fit together, it repeats nowhere.
            if (k == 0) crest = smoothstep(-0.12, 0.30, l.y * gust / w.waves.x);
            else foam = max(foam, l.w * smoothstep(0.75, 1.1, gust) * crest);
        }
    }
    // The finest ripples are the smallest tiles once more, five times smaller: near the eye they break the glitter up into sparks. Farther away they only count as rough.
    {
        const float small = w.size[3] / 5.3, cell = small / 256, across = max(pixel, along / (w.rain.w > 0 ? 8.0 : 4.0)), wide = log2(max(along / cell, 1e-3)), thin = log2(max(across / cell, 1e-3)), much = w.breaks.w * w.pool.y * (running ? r.drifts : 1.0);
        float a = clamp(wide, 0.0, 8.0), b = clamp(thin, 0.0, 8.0);
        int ai = int(min(a, 7.0)), bi = int(min(b, 7.0));
        lost += much * much * 0.5 * (mix(w.steep[ai][3], w.steep[ai + 1][3], a - float(ai)) + mix(w.steep[bi][3], w.steep[bi + 1][3], b - float(bi)));
        if (thin < 7) {
            const float2 dx = water_uv(w, 3, gx * (across / pixel)).yx * float2(5.3, -5.3), dy = water_uv(w, 3, gy).yx * float2(5.3, -5.3);
            if (running) for (int n = 0; n < 2; n++) sum.xy += tilt.sample(s, water_uv(w, 3, world - drift.off[n]).yx * float2(5.3, -5.3), 3, gradient2d(dx, dy)).xy * much * shares[n] / r.drifts;
            else sum.xy += tilt.sample(s, water_uv(w, 3, world + 0.37 * w.wind.xy * w.waves.w).yx * float2(5.3, -5.3), 3, gradient2d(dx, dy)).xy * much;
        }
    }
    // The breath of the wind on the water, too fine for any picture: it goes over it in gusts, in long streaks, with smooth water between them.
    // Near the eye the ripples drawn above are what one sees of it. Farther away it makes the water dull and the path of the sun wide.
    if (w.rain.y > 0 && w.fan.w >= 0) {
        const float2 blown = world - w.wind.xy * (w.waves.w * 0.7);
        lost += w.rain.y * mix(0.12, 1.0, smoothstep(-3.5, 1.0, log2(along))) * (0.15 + 1.7 * smoothstep(0.25, 0.75, cloud_noise(float2(dot(blown, w.wind.xy) * 0.013, (blown.y * w.wind.x - blown.x * w.wind.y) * 0.034), 3)));
    }
    // Where all waves together fold the surface over, it breaks. Waves too small to be seen count by how likely they do that.
    if (breaks) {
        float beyond = (w.breaks.x - (1 + squeezed.x) * (1 + squeezed.y)) / (w.breaks.y * sqrt(hidden) + 0.035);
        foam = max(foam, 1 / (1 + exp(-1.7 * beyond)));
    }
    WaterFace o;
    o.face = float4(sum.xy / max(1 + sum.zw, 0.35), lost, foam);
    if (running) {
        o.face.xy += r.slope;
        o.face.z += r.white * r.white * 0.04;
        o.face.w = r.white;
    } else if (w.mesh.w & BASIN) {
        float4 q = pool.sample(still, water_in(w, world), uint(w.pool.x), gradient2d(water_own(w, gx + w.place.xz) / (2 * w.rect.xy), water_own(w, gy + w.place.xz) / (2 * w.rect.xy)));
        o.face.xy += water_turned(w, q.yz);
        o.face.z += max(q.w - dot(q.yz, q.yz), 0.0);
        o.face.w = max(o.face.w, smoothstep(0.6, 1.5, length(q.yz)) * 0.72);    // a splash is white where it is steep
    } else if (const float share = water_wakes(w, world)) {
        const float4 q = pool.sample(still, water_in(w, world), uint(w.pool.x), gradient2d(gx / (2 * w.rect.xy), gy / (2 * w.rect.xy)));
        o.face.xy += q.yz * share;
        o.face.z += max(q.w - dot(q.yz, q.yz), 0.0) * share;
        const float white = pool.sample(still, water_in(w, world), uint(w.pool.x) + 1, level(max(log2(sqrt(pixel * along) / w.pool.z), 0.0))).x;
        o.face.w = max(o.face.w, max(smoothstep(0.30, 0.95, sqrt(q.w)) * 0.8, white * 0.85) * share);
    }
    if (w.rain.x > 0) {
        const float4 rings = water_rain(world, w.waves.w, w.rain.x, sqrt(pixel * along));
        o.face.xy += rings.xy;
        o.face.z += rings.w;
        o.face.w = max(o.face.w, rings.z * 0.8);
    }
    o.far = min(far, 1e6);
    o.since = float4(i.since, w.pool.w);
    return o;
}
fragment WaterFace fs_water_face(WaterCorner i [[stage_in]], constant Globals &g [[buffer(0)]], constant WaterLook &w [[buffer(1)]],
                                 texture2d_array<float> lift [[texture(0)]], texture2d_array<float> tilt [[texture(1)]], texture2d_array<float> pool [[texture(2)]],
                                 texture2d_array<float> runs [[texture(3)]], sampler s [[sampler(1)]], sampler still [[sampler(2)]]) {
    return water_face(i, g, w, lift, tilt, pool, runs, s, still);
}
// The same with the eye at the water line. It stands alone, as a drawing that may leave pixels out makes the card work out every wave behind another one.
fragment WaterFace fs_water_glass(WaterCorner i [[stage_in]], constant Globals &g [[buffer(0)]], constant WaterLook &w [[buffer(1)]],
                                  texture2d_array<float> lift [[texture(0)]], texture2d_array<float> tilt [[texture(1)]], texture2d_array<float> pool [[texture(2)]],
                                  texture2d_array<float> runs [[texture(3)]], sampler s [[sampler(1)]], sampler still [[sampler(2)]]) {
    if (length(i.from_eye.xyz / max(i.from_eye.w, 1e-6)) < GLASS) discard_fragment();
    return water_face(i, g, w, lift, tilt, pool, runs, s, still);
}
// What is dry goes first, in the same drawing: a copy made before it would have to be read and written once more.
struct WaterBed { float z [[depth(any)]]; };
fragment WaterBed fs_water_bed(Full i [[stage_in]], depth2d<float> near [[texture(0)]]) { return { near.read(uint2(i.at.xy)) }; }
fragment uint fs_water_tag(WaterCorner i [[stage_in]], constant WaterLook &w [[buffer(1)]]) { return w.mesh.z; }

// ---------------------------------------------------------------- the light

// All directions upwards in a square, by the eight sides of a ball.
static float2 up_uv(float3 d) { float2 p = d.xz / (abs(d.x) + abs(d.z) + max(d.y, 0.0)); return float2(p.x + p.y, p.x - p.y) * 0.5 + 0.5; }
static float3 up_way(float2 uv) { float2 q = uv * 2 - 1, p = float2(q.x + q.y, q.x - q.y) * 0.5; return normalize(float3(p.x, 1 - abs(p.x) - abs(p.y), p.y)); }

// The sky as water mirrors it, once for each sky: without the sun itself, whose glitter is worked out exactly.
kernel void cs_water_sky(uint3 id [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], texture2d<float> map [[texture(0)]], texture2d<float, access::write> out [[texture(1)]]) {
    float size = float(out.get_width());
    float3 sum = 0;
    for (int k = 0; k < 4; k++) {
        float3 d = up_way((float2(id.xy) + float2(k & 1, k >> 1) * 0.5 + 0.25) / size);
        float r = length(d - g.sun_dir.xyz);
        if (g.sun_dir.w > 0 && r < 0.03) d = normalize(g.sun_dir.xyz + (d - g.sun_dir.xyz) * (0.03 / max(r, 1e-4)));
        sum += min(sky_seen(g, map, d, 0.01, true), 20.0) * 0.25;
    }
    out.write(float4(sum, 1), id.xy);
}

struct WaterPoint { float3 at, d; float2 slope; float far, lost; };
static WaterPoint water_at(constant Globals &g, constant WaterLook &w, float2 pixel, float4 face, float far) {
    WaterPoint p;
    float2 ndc = pixel * g.size.zw * float2(2, -2) + float2(-1, 1);
    float4 q = g.unproject * float4(ndc, 1, 1), n = g.unproject * float4(ndc, 0, 1);
    p.d = g.eye.w > 0 ? world_way(g, normalize(q.xyz / q.w)) : -g.eye.xyz;
    p.far = far;
    p.at = g.eye.w > 0 ? g.eye.xyz + p.d * far : world_at(g, n.xyz / n.w);
    if (g.eye.w <= 0) p.at += p.d * ((w.place.y - p.at.y) / min(p.d.y, -1e-3));
    p.slope = face.xy; p.lost = face.z;
    return p;
}
// The slope that is seen on the whole: of rough water one sees more of the sides that lean this way, and at a flat angle hardly any others.
static float3 water_seen_normal(thread const WaterPoint &p, bool below) {
    if (below) { const float3 n = normalize(float3(p.slope.x, -1, p.slope.y)); const float to = dot(p.d, n) + 0.02; return to > 0 ? normalize(n - p.d * to) : n; }
    float2 way = -normalize(p.d.xz + 1e-6);                  // to the eye
    float one = sqrt(p.lost * 0.5), up = max(-p.d.y, 0.0) / max(length(p.d.xz), 1e-3) + dot(-p.slope, way);
    float lean = p.lost * 0.5 / (max(up, 0.0) + 0.8 * one + 1e-4);
    if (up < 0) lean -= up;                                  // what leans away more than one can see is hidden behind what does not
    float2 s = p.slope - way * lean;
    return normalize(float3(-s.x, 1, -s.y));
}

// What stands in the water or over it is mirrored by rays, one for every 2 by 2 pixels. Where a ray meets nothing, w is 0 and the sky is taken.
kernel void cs_water_mirror(uint3 id [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], constant WaterLook *looks [[buffer(1)]], const device Solid *solids [[buffer(2)]],
                            const device TreeNode *top [[buffer(3)]], const device TreeNode *nodes [[buffer(4)]], const device TreeTriangle *triangles [[buffer(5)]], const device Lamp *lamps [[buffer(6)]],
                            depth2d<float> t [[texture(0)]], texture2d<float> face [[texture(1)]], texture2d<float> far_of [[texture(2)]], texture2d<float> base [[texture(3)]],
                            texture2d<float> soft [[texture(4)]], texture2d<float> far [[texture(5)]], texture2d<float> since [[texture(6)]], texture2d_array<float> runs [[texture(7)]],
                            texture2d<float, access::write> out [[texture(8)]], sampler s [[sampler(4)]], sampler still [[sampler(7)]]) {
    if (any(id.xy * 2 >= uint2(g.size.xy))) return;
    uint2 at = min(id.xy * 2 + uint2(g.share.w > 0, g.share.z > 0), uint2(g.size.xy) - 1);
    float away = far_of.read(at).r;
    if (away <= 0) { out.write(float4(0), id.xy); return; }
    constant WaterLook &w = looks[uint(since.read(at).w + 0.5) - 1];
    WaterPoint p = water_at(g, w, float2(at) + 0.5, face.read(at), away);
    float rest = w.place.y;
    if (w.mesh.w & RUNNING) {
        rest += water_runs(w, runs, still, p.at.xz).level;
        if (g.eye.w <= 0) p.at += p.d * ((rest - p.at.y) / min(p.d.y, -1e-3));
    }
    // At the water line some of it is seen from above and some from below.
    const bool below = ((looks[0].mesh.w >> 8) & 255) && (!(looks[0].mesh.w & NEARLY) || p.d.y > 0 || dot(p.d, float3(-p.slope.x, 1, -p.slope.y)) > 0);
    const float3 seen_n = water_seen_normal(p, below);
    // From below only what lies past the rim of the window is mirrored, and only as far as a fiftieth of it still comes through the water to the surface and on to the eye.
    float most = 1e4;
    if (below) {
        const InWater in = water_like(w, 0);
        most = pow(max(3.9 / least(in.takes) - water_way(in, away), 0.0) * pow(in.clear, 0.4), 1 / 1.4);     // the way back from water_way
        if (-dot(p.d, seen_n) > 0.80 || most < 0.3) { out.write(float4(0), id.xy); return; }
    }
    // Steep from above it mirrors a fiftieth of the light: the sky will do.
    const float shows = below ? 1.0 : smoothstep(0.64, 0.54, -dot(p.d, seen_n));
    if (shows <= 0) { out.write(float4(0), id.xy); return; }
    float3 d = reflect(p.d, seen_n);
    d.y = below ? min(d.y, -0.01) : max(d.y, 0.01); d = normalize(d);
    float3 o = p.at + float3(0, (0.01 + away * 0.0006) * (below ? -1 : 1), 0);
    float4 c = struck(g, World { solids, top, nodes, triangles }, lamps, t, base, soft, far, s, o, d, most);
    // Rays know nothing of water. One that ends below it would have met the next wave, which shows the sky.
    bool drowned = o.y + d.y * c.a < rest + 0.12 * w.waves.x - (w.mesh.w & RUNNING ? 0.4 : 0.0);
    if (below) {                                             // what is mirrored down there is seen through the water on the way
        const InWater in = water_like(w, 0);
        c.rgb *= water_left(in, min(c.a, 1e3)) * exp(-in.falls * max(-d.y * c.a, 0.0));
        drowned = false;
    }
    out.write(c.a >= 1e4 || drowned ? float4(0) : float4(c.rgb / (1 + max3(c.rgb)), 1) * shows, id.xy);
}

struct WaterMaps {
    texture2d<float> scene [[texture(0)]];                   // the light of all that is dry, squeezed
    depth2d<float> near [[texture(1)]];                      // and how far away it is
    texture2d<float> face [[texture(2)]];
    texture2d<float> far [[texture(3)]];
    texture2d<float> sky [[texture(4)]];
    texture2d<float> mirror [[texture(5)]];
    texture2d<float> foam [[texture(6)]];
    depth2d_array<float> sun [[texture(7)]];
    texture2d_array<float> tilt [[texture(8)]];              // of the sea
    texture2d<float> since [[texture(9)]];                   // w: which water it is
    texture2d_array<float> breeze [[texture(10)]];           // the slopes of the small waves on pools
    texture2d_array<float> pool [[texture(11)]];             // and the waves that were made in them
    texture2d_array<float> lift [[texture(12)]];             // how far the sea is moved, and the small waves on pools
    texture2d_array<float> ripple [[texture(13)]];
    texture2d_array<float> runs [[texture(14)]];             // how rivers run
    texture2d_array<float> steps [[texture(15)]];            // the light between, see cs_water_steps
    sampler clamp [[sampler(0)]];
    sampler wrap [[sampler(6)]];
    sampler compare [[sampler(7)]];
    sampler smooth [[sampler(8)]];
    sampler still [[sampler(11)]];
};
// The sun's shadow on water, one look: the waves hide its edge anyway.
static float water_sun(constant Globals &g, constant Shadow *all, depth2d_array<float> t, sampler s, float3 p, uint from = 0) {
    for (uint c = from; c < g.counts.z; c++) {
        constant Shadow &m = all[c];
        float3 q = (m.clip * float4(p + g.sun_dir.xyz * m.info.x * 2, 1)).xyz;
        const float edge = 1 - max(abs(q.x), abs(q.y));
        if (edge < 0.015 || q.z > 0.99) continue;
        const float lit = t.sample_compare(s, float2(q.x, -q.y) * m.rect.xy + m.rect.zw, uint(m.info.y), q.z, level(0));
        // Behind the last picture nothing is in the shade any more: that comes softly, or a lake in the evening has a corner in it.
        return c + 1 < g.counts.z ? lit : mix(1.0f, lit, smoothstep(0.015f, 0.3f, edge));
    }
    return 1;
}
// How deep in the picture something is, in metres in front of the camera.
static float water_metres(constant Globals &g, float z) { return -(g.unproject[2][2] * z + g.unproject[3][2]) / (g.unproject[2][3] * z + g.unproject[3][3]); }

static float level_of(float x) { return max(log2(x), 0.0); }
// How high the water stands at rest: in a river that is another height everywhere.
static float water_rest(constant WaterLook &w, thread const WaterMaps &t, float2 p) { return w.place.y + (w.mesh.w & RUNNING ? water_runs(w, t.runs, t.still, p).level : 0.0); }
static float2 water_slope(constant WaterLook &w, thread const WaterMaps &t, float2 p, float blur, float much) {
    float2 sum = 0;                                          // the longest waves bend the light, but make no net of it
    if (!(w.mesh.w & BASIN)) {
        for (int k = 2; k < 4; k++) sum += t.tilt.sample(t.smooth, water_uv(w, k, p), k, level(max(log2(blur * 256 / w.size[k]), 0.0))).xy;
        return sum;
    }
    for (int k = 2; k < 4; k++) sum += t.breeze.sample(t.smooth, water_uv(w, k, p), k, level(max(log2(blur * 256 / w.size[k]), 0.0))).xy;
    if (w.mesh.w & RUNNING) return sum * w.pool.y * much;
    return sum * w.pool.y + water_turned(w, t.pool.sample(t.still, water_in(w, p), uint(w.pool.x), level(max(log2(blur / w.pool.z), 0.0))).yz);
}
// How much more light than usual falls on a place `deep` metres under water: the waves above it are lenses. Found by going back from there to where the light came in.
static float water_caustic(constant Globals &g, constant WaterLook &w, thread const WaterMaps &t, float2 ground, float deep, float pixel) {
    float2 sun = g.sun_dir.xz / 1.333;
    // Waves too small for this depth have their light crossed many times over by the time it gets here: that is even light again, not a net.
    float bend = 0.25 * deep, blur = max(max(deep * 0.045, pixel * 1.4), 0.012), clear = 1 / (1 + deep * 0.12 + pixel * 6);
    float2 from = ground + sun / sqrt(1 - dot(sun, sun)) * deep, p = from;
    float much = 1;
    if (w.mesh.w & RUNNING) { const WaterRun r = water_runs(w, t.runs, t.still, from); much = (r.stands + r.drifts * 0.5) * 0.6; clear *= 1 - 0.8 * r.white; }
    p = from - bend * water_slope(w, t, p, blur * 2, much);
    float2 a = water_slope(w, t, p, blur, much), x = (water_slope(w, t, p + float2(blur, 0), blur, much) - a) / blur, z = (water_slope(w, t, p + float2(0, blur), blur, much) - a) / blur;
    float squeezed = abs((1 + bend * x.x) * (1 + bend * z.y) - bend * bend * x.y * z.x);
    return mix(1.0, min(1 / (squeezed + 0.16), 5.0) * 0.88, clear);
}
static float3 unsqueezed(float3 c) { return c / max(1 - max3(c), 0.002); }

// Takes the place of fs_move where there is water, as waves are not stiff. Light on water changes faster than the water moves, so its past counts for less.
fragment float4 fs_water_moves(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]], constant Move *moves [[buffer(2)]], device const uint *members [[buffer(3)]],
                               depth2d<float> near [[texture(0)]], texture2d<uint> what [[texture(1)]], depth2d<float> wet [[texture(2)]], texture2d<float> far [[texture(3)]], texture2d<float> since [[texture(4)]]) {
    uint2 at = uint2(i.at.xy);
    if (far.read(at).r <= 0) return moved(i, g, k, moves, members, near, what);
    float2 ndc = i.at.xy * g.size.zw * float2(2, -2) + float2(-1, 1);
    float4 q = g.unproject * float4(ndc, wet.read(at), 1);
    float4 l = k.last_clip * float4(world_at(g, q.xyz / q.w) - since.read(at).xyz, 1);
    if (l.w <= 0) return 0;
    return float4((l.xy / max(l.w, 1e-6) - ndc + g.shift.xy) * float2(0.5, -0.5), clamp(metres(k.last_rows, l.z / l.w), 1e-3, 6e4), 0.45);
}

// How high the water stands at a place, as it is drawn: what is seen there has come from a little beside it.
static float water_stands(constant WaterLook &w, thread const WaterMaps &t, float2 p) {
    const bool basin = w.mesh.w & BASIN;
    float2 from = p;
    float high = 0;
    for (int n = 0; n < 3; n++) {
        float3 sum = 0;
        for (int k = 0; k < 4; k++) {
            const float2 uv = water_uv(w, k, from);
            float3 l;
            if (n == 2) {                                    // between points a sampler knows 256 steps only, and close to the eye those are stairs
                const float2 at = fract(uv) * 256 - 0.5, part = at - floor(at);
                const uint2 a = uint2(int2(floor(at)) + 256) & 255, b = (a + 1) & 255;
                thread const texture2d_array<float> &m = basin ? t.ripple : t.lift;
                l = mix(mix(m.read(a, k).xyz, m.read(uint2(b.x, a.y), k).xyz, part.x), mix(m.read(uint2(a.x, b.y), k).xyz, m.read(b, k).xyz, part.x), part.y);
            } else l = (basin ? t.ripple.sample(t.smooth, uv, k, level(0)) : t.lift.sample(t.smooth, uv, k, level(0))).xyz;
            sum += l * (k < 2 ? water_gust(from, w.size[k]) : 1);
        }
        sum *= w.pool.y;
        from = p - sum.xz; high = sum.y;
    }
    if (w.mesh.w & RUNNING) { const WaterRun r = water_runs(w, t.runs, t.still, p); return w.place.y + r.level + high * r.stands; }
    if (basin) high += t.pool.sample(t.still, water_in(w, p), uint(w.pool.x), level(0)).x;
    return w.place.y + high;
}
// Crests gather the light into beams, troughs leave dark lanes between them, and all of them slant the way the sun does: so what a beam is like follows from where its light came in.
// `from`: that place, `fine`: how many of them there are to a metre. 1 on the whole. They move more slowly than the waves would: what one sees is many waves one after the other.
static float water_beam(constant WaterLook &w, thread const WaterMaps &t, float2 from, float fine) {
    const float2 a = from * fine, b = float2(0.8 * a.x - 0.6 * a.y, 0.6 * a.x + 0.8 * a.y);
    const float now = w.waves.w;
    float m = (wave(a + now * float2(0.21, 0.13)) + wave(b * 0.87 - now * float2(0.11, 0.24) + 5.3)) * 0.7 - 0.7 + (wave(b * 2.3 + now * float2(-0.32, 0.27) + 9.1) - 0.5) * 0.9;
    if ((w.mesh.w & (BASIN | RUNNING)) == BASIN) {           // and what somebody does in a pool shows in its light
        const float2 uv = water_in(w, from);
        m += clamp((t.pool.sample(t.still, uv, uint(w.pool.x), level(1.0)).x - t.pool.sample(t.still, uv, uint(w.pool.x), level(4.0)).x) * 14, -0.4, 0.4);
    }
    return min(exp(4.0 * m - 0.55), 5.0);
}

// The light that the water round a lamp catches: a glow of a metre or two, and with a spot the whole cone, which the water swallows at its end. `shows`: how much each lamp is to be seen
// so, and `masks`: which lamps reach this part of the picture. What a look gathers from a lamp beside it goes by the angle under which the lamp sees that look, so a few places at even angles are enough, without noise.
static float3 water_glow(constant Globals &g, InWater in, constant float4 *shows, const device Lamp *lamps, const device uint *masks, float2 pixel, float3 eye, float3 d, float path) {
    float3 sum = 0;
    if (g.counts.y == 0) return sum;
    const uint2 tile = min(uint2(saturate(pixel * g.size.zw) * float2(g.tiles.xy)), g.tiles.xy - 1);
    const float3 pale = mix(in.color, float3(max3(in.color)), 0.6) / max(max3(in.color), 1e-3);
    for (uint n = 0; n < 2; n++) {
        uint mask = masks[(g.tiles.z + tile.y * g.tiles.x + tile.x) * 2 + n];
        while (mask) {
            const uint of = g.counts.x + ctz(mask) + n * 32;
            mask &= mask - 1;
            const float much = of < 72 ? shows[of >> 2][of & 3] : 1;
            if (much <= 0) continue;
            const Lamp l = lamps[of];
            const float3 from = eye - l.place.xyz;
            const float mid = -dot(from, d), beside = length(from + d * mid), range = min(l.place.w, l.color.w > 1.5 ? 2.5 * in.clear : 2.5);
            if (beside >= range) continue;
            const float half_of = sqrt(range * range - beside * beside);
            float a = max(mid - half_of, 0.0), b = min(mid + half_of, path);
            if (l.color.w > 1.5) {                           // only where the look is in the cone
                const float edge = l.dir.w * l.dir.w, x = dot(d, l.dir.xyz), y = dot(from, l.dir.xyz), p = x * x - edge, q = x * y - edge * dot(d, from), r = y * y - edge * dot(from, from), root = q * q - p * r;
                if (root <= 0 || abs(p) < 1e-6) continue;
                const float one = (-q - sqrt(root)) / p, two = (-q + sqrt(root)) / p;
                if (p < 0) { if (y + x * (one + two) * 0.5 <= 0) continue; a = max(a, min(one, two)); b = min(b, max(one, two)); }
                else if (x > 0) a = max(a, max(one, two));
                else b = min(b, min(one, two));
            }
            if (a >= b) continue;
            // A lamp has a size: no look goes nearer to its middle than that.
            const float near = max(beside, 0.06), begins = atan((a - mid) / near), turns = atan((b - mid) / near) - begins;
            float3 got = 0;
            for (int k = 0; k < 4; k++) {
                const float s = mid + near * tan(begins + turns * (float(k) + 0.5) / 4);
                const float3 to = from + d * s;
                const float off = length(to), share = saturate(off / range), c = dot(to, l.dir.xyz) / max(off, 1e-3);
                float there = 1 - share * share;
                if (l.color.w > 1.5) there *= smoothstep(l.dir.w, l.extra.x, c);
                got += exp(-in.takes * water_way(in, s) - in.falls * off) * (there * there * (0.5 + 0.5 * water_sent(0.5, dot(d, -to) / max(off, 1e-3))));
            }
            sum += l.color.rgb * got * (much * turns / near / 4);
        }
    }
    return sum * pale * (0.09 * in.sends);
}

// The beams in the water between the eye and what it sees, and the dark lanes behind things. All looks that lie in one line with the sun meet the same beams. So they are looked up at the
// same eight distances from the line between the eye and the sun, not at the same distances from the eye: then they run together where the sun stands, and need no noise. The dark lanes
// do, or one would see the outline of the thing again and again. Far down there is neither.
// All of it is worked out ahead, in one small picture, as it is the same whatever a look ends at. The beams by their angle around that line, BEAMS of them, in the last rows. Above those the
// dark lanes, for every 4 by 4 pixels: layers 0 and 1 how bright the eight steps are, 2 and 3 how much of that the beams change.
constant float WATER_STEP[8] = { 0.7, 1.05, 1.575, 2.3625, 3.54375, 5.315625, 7.9734375, 11.96015625 };
constant uint BEAM_ROWS = 8;
struct WaterSteps { float2 from, way; float first, rate; };      // `first` times WATER_STEP: how far along the look each place is
static WaterSteps water_steps(constant Globals &g, constant WaterLook &w, InWater in, float3 eye, float3 d, float3 to_sun) {
    const float2 aside = (d - to_sun * (d.y / to_sun.y)).xz;
    const float across = max(length(aside), 1e-3);
    return { eye.xz + to_sun.xz * (in.deep / to_sun.y), aside / across, 1 / across, -log(water_straight(water_like(w, 1), to_sun)) };
}
// Once around, 0 to 4, evenly enough and without the dear functions. And the way back.
static float round_of(float2 way) { const float2 p = way / (abs(way.x) + abs(way.y)); return p.y >= 0 ? 1 - p.x : 3 + p.x; }
static float2 round_way(float at) { const float x = at < 2 ? 1 - at : at - 3, y = 1 - abs(x); return normalize(float2(x, at < 2 ? y : -y)); }
// How bright the water is from `last` to `next`, looked up at so many places. x: the whole, y: how much of that the beams change.
static float2 water_step(constant Globals &g, constant WaterLook &w, constant Shadow *shadows, depth2d_array<float> sun, sampler compare, WaterSteps q, float s, float3 eye, float3 d, float rest, float last, float next, float at, int looks) {
    const float under = max(rest - eye.y - d.y * s, 0.0), straight_on = exp(-q.rate * under);
    if (straight_on <= 0.02) return float2(1, 0);
    const uint of = min(1u, max(g.counts.z, 1u) - 1);        // small fish throw no lanes: the finest of the shadow pictures is left out
    float open = 0;
    for (int n = 0; n < looks; n++) open += water_sun(g, shadows, sun, compare, eye + d * mix(last, next, fract(at + float(n) / float(looks))), of);
    const float bright = mix(1.0, open / float(looks), sqrt(straight_on));
    return float2(bright, bright * straight_on * (1 - smoothstep(0.25, 0.90, under / max(w.span.x, 0.1))));
}
kernel void cs_water_steps(uint3 id [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], constant WaterLook *looks [[buffer(1)]], constant Shadow *shadows [[buffer(2)]], WaterMaps t,
                           array<texture2d_array<float, access::write>, 4> out [[texture(16)]]) {
    const uint wide = out[0].get_width(), first = out[0].get_height() - BEAM_ROWS;
    const bool beams = id.y >= first;
    if (id.x >= wide || (!beams && any(id.xy * 4 >= uint2(g.size.xy)))) return;
    constant WaterLook &w = looks[((looks[0].mesh.w >> 8) & 255) - 1];
    const float2 pixel = float2(id.xy) * 4 + 2;
    const float3 eye = g.eye.xyz, d = water_at(g, w, pixel, 0, 1).d;
    const float rest = water_rest(w, t, eye.xz);
    const InWater in = water_like(w, max(rest - eye.y, 0.0));
    const WaterSteps q = water_steps(g, w, in, eye, d, water_sun_way(g));
    float4 bright[2], change[2];
    if (beams) {
        const float2 way = round_way(float((id.y - first) * wide + id.x) * 4 / float(BEAM_ROWS * wide));
        for (int k = 0; k < 8; k++) bright[k >> 2][k & 3] = water_beam(w, t, q.from + way * WATER_STEP[k], 1.2 + 4 / WATER_STEP[k]) - 1;
        change[0] = change[1] = 0;
    } else {
        const float turn = fract(52.9829189 * fract(dot(float2(id.xy) + 0.5, float2(0.06711056, 0.00583715))) + g.shift.w);
        float last = 0;
        for (int k = 0; k < 8; k++) {                        // past the farthest that one sees there is no more to know
            const float s = q.first * WATER_STEP[k], next = s * 1.22;
            const float2 here = last < 3 * in.clear ? water_step(g, w, shadows, t.sun, t.compare, q, s, eye, d, rest, last, next, fract(turn + float(k) * 0.618), 4) : float2(1, 0);
            bright[k >> 2][k & 3] = here.x; change[k >> 2][k & 3] = here.y;
            last = next;
        }
    }
    for (uint n = 0; n < 2; n++) { out[n].write(bright[n], id.xy, 0); out[n + 2].write(change[n], id.xy, 0); }
}

// The world seen from in the water. `away` is how far the surface is, or 0 where the look does not meet it from below. How light goes through water is in wet.metal.
static float3 water_within(constant Globals &g, constant WaterLook &w, constant Shadow *shadows, constant float4 *shows, const device Lamp *lamps, const device uint *masks, thread const WaterMaps &t, float2 pixel, float4 dry, float4 face, float away, float ground, float3 straight, float3 d, float3 eye) {
    const float3 sun_way = g.sun_dir.xyz, open = t.sky.sample(t.clamp, float2(0.5), level(7)).rgb;
    const bool has_sun = g.sun_dir.w > 0 && sun_way.y > 0;
    const float3 sun = has_sun ? g.sun_color.rgb : 0, to_sun = water_sun_way(g);
    const float rest = water_rest(w, t, eye.xz);
    const InWater in = water_like(w, max(rest - eye.y, 0.0));
    const float path = away > 0 ? away : ground < 1 ? distance(straight, eye) : 1e5;
    // What is left of a thing after this much water. Where nobody would see it, it is not worked out: down in the deep that is most of the picture.
    const float3 through = water_left(in, path), left = through * smoothstep(0.0005, 0.002, max3(through));

    float3 seen = 0;
    if (max3(left) <= 0) {
    } else if (away > 0) {
        const float3 at = eye + d * away;
        const float2 slope = face.xy;
        float3 n = normalize(float3(slope.x, -1, slope.y));
        if (dot(d, n) > -0.02) n = normalize(n - d * (dot(d, n) + 0.02));
        const float3 whole = n;
        const float one = sqrt(face.z * 0.5);
        float in_cos = saturate(-dot(d, n));
        // Out through the surface: everything above lies in one round window, and past its rim the water mirrors itself. Waves too small to be seen, and the water on the way, make the rim soft.
        const float rim = 0.6613, soft = 0.5 * one + 0.5 * water_soft(w, away) / away + 1e-4, window = saturate(1.02 / (1 + exp((rim - in_cos) / soft * 1.7)) - 0.01);
        float mirrors = 1;
        float3 above = 0;
        if (window > 0) {
            // Of a surface that leans too far those waves are seen that lean less.
            const float least_cos = rim + 0.3 * min(soft, 0.3) + 1e-3;
            if (in_cos < least_cos) {
                const float wide = acos(in_cos), part = acos(least_cos) / wide;
                n = normalize((sin((1 - part) * wide) * -d + sin(part * wide) * n) / max(sin(wide), 1e-3));
                in_cos = least_cos;
            }
            const float3 out = refract(d, n, 1.333);
            const float out_cos = saturate(-dot(out, n));
            const float a = (1.333 * in_cos - out_cos) / (1.333 * in_cos + out_cos), b = (in_cos - 1.333 * out_cos) / (in_cos + 1.333 * out_cos);
            mirrors = mix(1.0, saturate((a * a + b * b) * 0.5), window);
            const float3 up = normalize(float3(out.x, max(out.y, 0.02), out.z));
            above = t.sky.sample(t.clamp, up_uv(up), level(clamp(log2(one * 256 + 1e-3), 0.0, 6.0))).rgb;
            // What stands over the water, as far as the picture holds it.
            for (int k = 0; k < 5; k++) {
                const float3 q3 = at + up * (0.35 * exp2(float(k) * 1.25));
                const float4 q = g.clip * float4(q3, 1);
                const float2 to = (q.xy / max(q.w, 1e-4) * float2(0.5, -0.5) + 0.5) * g.size.xy;
                if (q.w <= 0 || any(to < 1) || any(to > g.size.xy - 1)) break;
                const float z = t.near.read(uint2(to));
                if (z >= 1) continue;
                const float3 there = world_at(g, seen_from(g, int2(to), z));
                if (there.y < rest - 0.05) continue;
                const float before = -(g.view * float4(q3, 1)).z - water_metres(g, z), step = 0.35 * exp2(float(k) * 1.25);
                if (before > -step * 0.5 && before < step * 4 + 1.5) {
                    above = unsqueezed(t.scene.sample(t.clamp, to / float2(t.scene.get_width(), t.scene.get_height()), level(0)).rgb);
                    break;
                }
            }
            above *= 1.777;                                  // the whole sky is pressed into the window, and brighter for that
            if (has_sun) {                                   // the sun itself, torn by the waves that are too small to see
                const float3 off = out - sun_way;
                const float wide = face.z * 0.12 + 2.5e-4;
                above += sun * min(exp(-dot(off, off) / wide) / (M_PI_F * wide), 900.0) * 0.5 * water_sun(g, shadows, t.sun, t.compare, at);
            }
        }
        // What the surface mirrors from below: the ground through the water before it, or only the water.
        const float3 r = reflect(d, whole);
        const InWater top = water_like(w, 0);
        const float3 lights = water_sends(g, top, r, 1);
        float3 down = lights * water_holds(top, r, 1e4);
        if (w.mesh.w & FOLLOWED) {
            const float4 m = t.mirror.sample(t.clamp, clamp(pixel, 1.0, g.size.xy - 1) / (float2(t.mirror.get_width(), t.mirror.get_height()) * 2), level(clamp(one * 6, 0.0, 2.0)));
            if (m.a > 0.01) down = mix(down, unsqueezed(m.rgb / m.a) + lights * water_holds(top, r, w.span.x / max(-r.y, 0.03)), saturate(m.a));
        }
        const float white = face.w * w.waves.z;              // foam over the head is a bright cloud
        seen = mix(mix(above, down, mirrors), w.color.rgb * 0.4 + (open * 0.35 + sun * 0.12), saturate(white) * 0.7);
    } else {
        const float deep = max(rest - straight.y, 0.0);
        seen = unsqueezed(dry.rgb);
        if (deep > 0 && has_sun && max3(left) > 0.03) {
            const float share = saturate(luma(sun) * sun_way.y / max(luma(sun) * sun_way.y + luma(open), 1e-3)) * smoothstep(0.0, 0.12, deep) * water_straight(water_like(w, deep), to_sun) * smoothstep(0.03, 0.08, max3(left));
            if (share > 0.01) seen *= mix(1.0, water_caustic(g, w, t, straight.xz, deep, path * 2 * g.unproject[1][1] * g.size.w + water_soft(w, path)), share);
        }
        if (g.wet[0].w <= 0) seen *= exp(-in.falls * deep);  // otherwise the light knows, see water_day
    }
    // The light between, step by step, see cs_water_steps. The dark lanes in the step that this look ends in are looked up here: so the light stops exactly at the edges of things.
    float beams = 1;
    const WaterSteps q = water_steps(g, w, in, eye, d, to_sun);
    const float far = min(path, 3 * in.clear);
    if (has_sun && exp(-q.rate * max(in.deep - far * max(d.y, 0.0), 0.0)) > 0.03) {
        const float fades = 1.6 / in.clear, whole = 1 - exp(-fades * far);
        const uint wide = t.steps.get_width(), first = t.steps.get_height() - BEAM_ROWS, all = BEAM_ROWS * wide;
        const float2 uv = clamp(pixel, 2.0, ceil(g.size.xy / 4) * 4 - 2) / (float2(wide, first + BEAM_ROWS) * 4);
        const float around = round_of(q.way) * float(all) / 4;
        const uint a = min(uint(around), all - 1), b = (a + 1) % all;
        const uint2 at_a = uint2(a % wide, first + a / wide), at_b = uint2(b % wide, first + b / wide);
        float4 bright[2];
        for (uint n = 0; n < 2; n++) bright[n] = mix(t.steps.read(at_a, n), t.steps.read(at_b, n), fract(around));
        const float4 beam[2] = { bright[0], bright[1] };
        for (uint n = 0; n < 2; n++) bright[n] = t.steps.sample(t.clamp, uv, n, level(0)) + t.steps.sample(t.clamp, uv, n + 2, level(0)) * beam[n];
        const float turn = fract(52.9829189 * fract(dot(pixel, float2(0.06711056, 0.00583715))) + g.shift.w);
        float sum = 0, before = 0, last = 0;
        for (int k = 0; k < 8 && before < whole; k++) {
            const float s = q.first * WATER_STEP[k], next = s * 1.22, after = min(1 - exp(-fades * min(next, far)), whole);
            float here = bright[k >> 2][k & 3];
            if (next > far) { const float2 own = water_step(g, w, shadows, t.sun, t.compare, q, min(s, far), eye, d, rest, last, far, fract(turn + float(k) * 0.618), 2); here = own.x + own.y * beam[k >> 2][k & 3]; }
            sum += (after - before) * here;
            before = after; last = next;
        }
        beams = (sum + whole - before) / max(whole, 1e-4);
    }
    return seen * left + water_sends(g, in, d, beams) * water_holds(in, d, path) + water_glow(g, in, shows, lamps, masks, pixel, eye, d, path);
}

// What the waves have washed over a moment ago is still wet: darker, and at a flat angle it shines. How high they come changes along the shore, and slowly with time.
static float4 water_wet(constant Globals &g, constant WaterLook *looks, thread const WaterMaps &t, int2 at, float4 dry) {
    const float z = t.near.read(uint2(at));
    if (z >= 1) return dry;
    const float3 p = world_at(g, seen_from(g, at, z)), beside = world_at(g, seen_from(g, at + int2(1, 0), t.near.read(uint2(at) + uint2(1, 0)))), over = world_at(g, seen_from(g, at + int2(0, 1), t.near.read(uint2(at) + uint2(0, 1))));
    for (uint k = 0, n = looks[0].mesh.w >> 16; k < n; k++) {
        constant WaterLook &w = looks[k];
        const float room = w.mesh.w & RUNNING ? 0.16 : w.mesh.w & BASIN ? 0.025 + min(w.waves.x, 0.3) * 0.5 : 0.10 + w.waves.x * 0.42;
        if (w.mesh.w & BASIN && any(abs(water_own(w, p.xz)) > w.rect.xy + 0.12)) continue;
        const float up = p.y - water_rest(w, t, p.xz);
        if (up < -w.waves.x - 0.1 || up > room * 1.5) continue;
        const float washed = room * (0.45 + 0.75 * cloud_noise(p.xz * 0.45 + w.waves.w * 0.02, 3));
        const float wet = 1 - smoothstep(washed * (w.mesh.w & RUNNING ? 0.25 : 0.60), washed, up);
        if (wet <= 0) return dry;
        float3 c = unsqueezed(dry.rgb) * mix(float3(1), float3(0.50, 0.47, 0.45), wet);
        const float3 across = cross(over - p, beside - p);
        const float size = length(across);
        const float3 d = normalize(p - g.eye.xyz * (g.eye.w > 0 ? 1.0 : 0.0));
        if (size > 1e-12 && abs(across.y) > size * 0.86) {   // lying nearly flat
            const float3 r = reflect(d, normalize(across * sign(across.y)));
            const float shines = 0.02 + 0.98 * pow(1 - saturate(-d.y), 5.0);
            c += t.sky.sample(t.clamp, up_uv(normalize(float3(r.x, max(r.y, 0.02), r.z))), level(3.0)).rgb * shines * wet * wet * 0.45;
        }
        c = min(c, 500);
        return float4(c / (1 + max3(c)), dry.a);
    }
    return dry;
}

// Depth between four pixels. Samplers cannot do this for depths.
static float water_between(depth2d<float> near, float2 p) {
    const uint2 a = uint2(p), b = min(a + 1, uint2(near.get_width(), near.get_height()) - 1);
    const float2 f = fract(p);
    return mix(mix(near.read(a), near.read(uint2(b.x, a.y)), f.x), mix(near.read(uint2(a.x, b.y)), near.read(b), f.x), f.y);
}

// Threads between bubbles at one place, in three sizes: how soon there is foam, and how much thicker it is here than a little nearer to the sun.
struct WaterFoam { float soon, lump; float2 fine; };
static WaterFoam water_foam(constant WaterLook &w, thread const WaterMaps &t, float2 p, float2 long_way, float3 n, float3 sun_way, float blown, float tile, float lod) {
    const float2 look = float2(dot(p, long_way) / blown, dot(p, float2(-long_way.y, long_way.x))) / tile + n.xz * 0.05;
    const float2 a = t.foam.sample(t.wrap, look, level(lod)).rg, b = t.foam.sample(t.wrap, look * float2x2(0.8, 0.6, -0.6, 0.8) * 3.1 + 0.31, level(lod + 1.63)).rg, c = t.foam.sample(t.wrap, look.yx * 10.7 + 0.67, level(lod + 3.4)).rg;
    // The heap throws shadows on itself.
    const float2 to_sun = float2(dot(sun_way.xz, long_way), dot(sun_way.xz, float2(-long_way.y, long_way.x))) * 0.012;
    WaterFoam o;
    o.soon = a.r * 0.46 + b.r * 0.32 + c.r * 0.22;
    o.lump = (a.r - t.foam.sample(t.wrap, look + to_sun, level(lod)).r) * 2.2 + (b.r - t.foam.sample(t.wrap, (look + to_sun * 0.4) * float2x2(0.8, 0.6, -0.6, 0.8) * 3.1 + 0.31, level(lod + 1.63)).r) * 1.4;
    o.fine = float2(b.g, c.g);
    return o;
}

fragment float4 fs_water(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant WaterLook *looks [[buffer(1)]], constant float4 *shows [[buffer(2)]],
                         constant Shadow *shadows [[buffer(3)]], const device Lamp *lamps [[buffer(4)]], const device uint *masks [[buffer(5)]], WaterMaps t) {
    uint2 at = uint2(i.at.xy);
    float4 dry = t.scene.read(at);
    float away = t.far.read(at).r;
    if (const uint inside = (looks[0].mesh.w >> 8) & 255) {
        constant WaterLook &own = looks[inside - 1];
        const float ground = t.near.read(at);
        const float3 eye = g.eye.xyz, d = water_at(g, own, i.at.xy, 0, 1).d;
        float over = -1;
        if (looks[0].mesh.w & NEARLY) { const float3 glass = eye + d * GLASS; over = glass.y - water_stands(own, t, glass.xz); }
        if (over < 0) {
            const float3 straight = world_at(g, seen_from(g, int2(at), ground));
            float3 light = water_within(g, own, shadows, shows, lamps, masks, t, i.at.xy, dry, t.face.read(at), away, ground, straight, d, eye);
            // Where the water touches the glass it climbs a little, and that rim is dark.
            if (looks[0].mesh.w & NEARLY) light *= smoothstep(0.0, 0.006, -over) * 0.75 + 0.25;
            light = min(max(light, 0), 500);
            return float4(light / (1 + max3(light)), 1);
        }
    }
    if (away <= 0) return water_wet(g, looks, t, int2(at), dry);
    constant WaterLook &w = looks[uint(t.since.read(at).w + 0.5) - 1];
    float4 face = t.face.read(at);
    WaterPoint p = water_at(g, w, i.at.xy, face, away);
    const bool running = w.mesh.w & RUNNING;
    float rest = w.place.y;
    WaterRun run;
    if (running) {
        run = water_runs(w, t.runs, t.still, p.at.xz);
        rest += run.level;
        if (g.eye.w <= 0) p.at += p.d * ((rest - p.at.y) / min(p.d.y, -1e-3));
    }
    float3 v = -p.d, n = normalize(float3(-p.slope.x, 1, -p.slope.y)), sun_way = g.sun_dir.xyz;
    bool has_sun = g.sun_dir.w > 0 && sun_way.y > 0;
    float lit = has_sun ? water_sun(g, shadows, t.sun, t.compare, p.at) : 0;
    float3 sun = has_sun ? g.sun_color.rgb * lit : 0;
    float3 open = t.sky.sample(t.clamp, float2(0.5), level(7)).rgb;                       // light from all of the sky

    // ---- through the surface: what is behind it, bent, and the light that the water itself sends back
    float3 takes = water_takes(w);
    float ground = t.near.read(at);
    float3 straight = world_at(g, seen_from(g, int2(at), ground)), behind = straight, under = dry.rgb, bent = refract(p.d, n, 1 / 1.333);
    if (bent.y > -0.15) bent = normalize(float3(bent.x, -0.15, bent.z));
    float path = 1e5;
    bool bottom = false;                                     // whether the look ends at something under water
    // Along the bent look until it meets what the picture shows there. Where that is hidden, by a rim or by something under water, it is bent less, so that nothing tears.
    const float3 level_bent = refract(p.d, float3(0, 1, 0), 1 / 1.333), least_bent = normalize(p.d + (bent - level_bent) * 0.6);
    if (ground < 1) {                                        // nothing is known beyond the rim of the picture: the nearer to it, the less it is bent, slowly enough that nothing is drawn out
        const float4 q = g.clip * float4(p.at + bent * (max(p.at.y - straight.y, 0.02) / -bent.y), 1);
        const float2 move = (q.xy / max(q.w, 1e-3) * float2(0.5, -0.5) + 0.5) * g.size.xy - i.at.xy, room = select(i.at.xy, g.size.xy - i.at.xy, move > 0);
        const float2 left = saturate(room / (3.5 * abs(move) + 1));
        bent = normalize(mix(least_bent, bent, q.w > 0 ? min(left.x, left.y) : 0.0));
    }
    const float3 whole = bent;
    float reach = max(p.at.y - straight.y, 0.02) / max(-bent.y, 0.05);
    const bool black = reach * least(takes) > 4.6;           // less than a hundredth of the light comes back from down there: nobody follows the look
    if (ground < 1 && !black) {
        // Most ground under water is even: then its height at the place where the look would end tells right away where it does end, and nobody has to feel the way down there.
        if (bent.y > -0.05) bent = normalize(float3(bent.x, -0.05, bent.z));
        const float4 from = g.clip * float4(p.at, 1), by = g.clip * float4(bent, 0);
        const float in_from = -(g.view * float4(p.at, 1)).z, in_by = -(g.view * float4(bent, 0)).z;
        float now = reach, was = 0, was_off = 0;
        for (int k = 0; k < 5; k++) {
            const float4 q = from + by * now;
            const float2 to = (q.xy / max(q.w, 1e-3) * float2(0.5, -0.5) + 0.5) * g.size.xy;
            if (q.w <= 0 || any(to < 0.5) || any(to > g.size.xy - 0.5)) break;
            const float z = water_between(t.near, to - 0.5);
            if (z >= 1) break;
            const float here = in_from + in_by * now, there = water_metres(g, z), off = here - there;
            if (abs(off) < 0.004 + 0.0012 * away) {
                if (t.far.read(uint2(to)).r <= 0) break;     // not water: something stands in front there
                bottom = true; path = max(now, 0.001); behind = p.at + bent * path;
                under = t.scene.sample(t.clamp, to / float2(t.scene.get_width(), t.scene.get_height()), level(0)).rgb;
                break;
            }
            float next = now;
            if (k == 0 || abs(off) > 0.25 * now) {           // the height of what is seen there
                const float y = g.eye.w > 0 ? g.eye.y + (p.at.y + bent.y * now - g.eye.y) * there / max(here, 1e-3) : p.at.y + bent.y * now;
                next = (p.at.y - y) / -bent.y;
                if (next <= 0.01) break;
            } else next = now - off * (now - was) / (abs(off - was_off) > 1e-5 ? off - was_off : 1e-5);
            was = now; was_off = off; now = clamp(next, was * 0.3, was * 40);
            reach = max(reach, now);
        }
    }
    for (int tries = 0; ground < 1 && !black && !bottom && tries < 3; tries++) {
        bent = normalize(mix(whole, least_bent, float(tries) * 0.5));
        if (bent.y > -0.05) bent = normalize(float3(bent.x, -0.05, bent.z));
        path = max(p.at.y - straight.y, 0.02) / -bent.y;
        const float most = min(max(path, reach) * 1.7 + 0.2, 7 / least(takes));
        const float4 from = g.clip * float4(p.at, 1), by = g.clip * float4(bent, 0);
        const float in_from = -(g.view * float4(p.at, 1)).z, in_by = -(g.view * float4(bent, 0)).z;
        const float turn = fract(52.9829189 * fract(dot(i.at.xy, float2(0.06711056, 0.00583715))) + g.shift.w);
        float last = 0, gap = 0;
        const int steps = tries ? 6 : 9;
        for (int k = 0; k < steps; k++) {
            float along = (float(k) + 0.5 + 0.5 * turn) / float(steps), now = most * along * along;
            if (k == steps - 1) now = most;
            float4 q = from + by * now;
            float2 to = (q.xy / q.w * float2(0.5, -0.5) + 0.5) * g.size.xy;
            if (q.w <= 0 || any(to < 0.5) || any(to > g.size.xy - 0.5)) break;
            float z = t.near.read(uint2(to)), other = t.far.read(uint2(to)).r;
            if (other <= 0) break;                           // not water: something stands in front there
            float beyond = in_from + in_by * now - (z < 1 ? water_metres(g, z) : 1e6);
            // It passes behind something under water. Behind a rise in the ground there is more of the same ground, behind a thing that swims there there is not.
            if (beyond > 0.4 + (now - last) * 1.3 && beyond > now * 0.5 + away * 0.06) break;
            if (beyond >= 0 || (k == steps - 1 && z < 1)) {
                bottom = true;
                if (beyond >= 0) {                           // between the last two steps, drawn in, with the depth between the pixels, which is exact on flat ground
                    float low = last, high = now, low_gap = min(gap, 1e4), high_gap = beyond;
                    for (int n = 0; n < 3; n++) {
                        now = mix(low, high, clamp(low_gap / (low_gap + high_gap + 1e-5), 0.02, 0.98));
                        q = from + by * now;
                        const float y = water_between(t.near, clamp((q.xy / q.w * float2(0.5, -0.5) + 0.5) * g.size.xy, 0.5, g.size.xy - 0.5) - 0.5);
                        const float left_over = in_from + in_by * now - (y < 1 ? water_metres(g, y) : 1e6);
                        if (left_over >= 0) { high = now; high_gap = left_over; } else { low = now; low_gap = -left_over; }
                    }
                }
                q = from + by * now; to = (q.xy / q.w * float2(0.5, -0.5) + 0.5) * g.size.xy;
                under = t.scene.sample(t.clamp, clamp(to, 0.5, g.size.xy - 0.5) / float2(t.scene.get_width(), t.scene.get_height()), level(0)).rgb;
                path = max(now, 0.001);
                if (beyond < 0 && g.eye.w > 0) {             // it has not come down yet: what is seen there lies as deep as it does, and not as deep as the look came
                    const float here = in_from + in_by * now, y = g.eye.y + (p.at.y + bent.y * now - g.eye.y) * (here - beyond) / max(here, 1e-3);
                    path = max(path, (p.at.y - y) / -bent.y);
                }
                behind = p.at + bent * path;
                break;
            }
            last = now; gap = -beyond;
            if (k == steps - 1) { path = 1e5; tries = 3; }   // out into the deep
        }
    }
    if (ground < 1 && !bottom && path < 1e5) bottom = true;  // what lies straight behind has to do
    float deep = max(p.at.y - behind.y, 0.0);
    under = unsqueezed(under);
    if (bottom && has_sun && deep * least(takes) < 2.5) {
        float share = saturate(luma(sun) * sun_way.y / max(luma(sun) * sun_way.y + luma(open), 1e-3)) * smoothstep(0.0, 0.12, deep) * exp(-deep * least(takes) * 0.6);
        if (share > 0.01) under *= mix(1.0, water_caustic(g, w, t, behind.xz, deep, away * 2 * g.unproject[1][1] * g.size.w / max(-p.d.y, 0.2)), share);
    }
    float3 left = !bottom ? float3(0) : exp(-takes * (path + deep * 1.1));
    float3 body = w.color.rgb * (water_glow(open) * 0.55 + sun * saturate(sun_way.y) * 0.35);
    float3 inside = under * left + body * (1 - exp(-takes * path)) * 0.42;
    // Light through the crests, towards an eye that looks against the sun.
    if (running) {                                           // where it falls it is full of bubbles, and those are bright all the way down
        const float full = smoothstep(0.30, 1.0, run.white) * saturate(run.deep / 0.25);
        inside = mix(inside, mix(w.color.rgb, float3(1), 0.45) * (open * 0.36 + sun * 0.20), full * 0.55);
    }
    float high = max(p.at.y - rest, 0.0) / max(w.waves.x, 0.05);
    float against = pow(saturate(dot(normalize(float3(sun_way.x, 0.05, sun_way.z)), p.d)), 4.0), side = pow(saturate(0.5 - 0.5 * dot(sun_way, n)), 3.0);
    inside += (w.color.rgb + 0.02) * sun * (high * against * side * 7.0 + 0.10 * high * saturate(dot(v, n)));

    // ---- off the surface
    float one = sqrt(p.lost * 0.5);
    float3 seen_n = water_seen_normal(p, false), r = reflect(p.d, seen_n);
    r.y = abs(r.y); r = normalize(r + float3(0, 0.002, 0));
    float cosine = saturate(dot(v, seen_n));
    float mirrors = 0.02 + 0.98 * pow(1 - cosine, 5.0 * exp(-2.69 * one)) / (1 + 22.7 * pow(one, 1.5));
    float3 above = t.sky.sample(t.clamp, up_uv(r), level(clamp(log2(one * 2 * 256 / 1.6 + 1e-3), 0.0, 6.0))).rgb;
    float2 half_room = float2(t.mirror.get_width(), t.mirror.get_height()) * 2;
    float4 m = 0;
    if (w.mesh.w & FOLLOWED) {                               // rough water draws what it mirrors out up and down
        const float angle = 2 * g.unproject[1][1] * g.size.w, tall = clamp(one * 0.35 / angle, 1.0, 14.0), soft = clamp(log2(tall * 0.5), 0.0, 2.0);
        for (int k = 0; k < 4; k++) m += 0.25 * t.mirror.sample(t.clamp, clamp(i.at.xy + float2(k & 1 ? 1.0 : -1.0, (float(k) - 1.5) * tall * 0.67), 1.0, g.size.xy - 1) / half_room, level(soft));
    }
    if (m.a > 0.01) above = mix(above, unsqueezed(m.rgb / m.a), m.a);
    float3 light = mix(inside, above, mirrors);

    // Glitter: how many of the slopes in this pixel mirror the sun into the eye. The ones too small to see count by how likely they are, so it does not flicker.
    if (has_sun && lit > 0) {
        float3 h = normalize(v + sun_way);
        float2 want = -h.xz / max(h.y, 1e-3), off = want - p.slope;
        float wide = p.lost + 6e-5, likely = exp(-dot(off, off) / wide) / (M_PI_F * wide);
        float up = max(v.y, 0.0) + dot(p.slope, normalize(p.d.xz + 1e-6)) * length(v.xz), shown = 0.5 * (up + sqrt(up * up + 0.636 * one * one)) + 1e-3;
        float f = 0.02 + 0.98 * pow(1 - saturate(dot(v, h)), 5.0), h2 = h.y * h.y;
        // Near the eye every spark stands alone and is as bright as it likes. Farther away many of them share a pixel, and as bright as they are together they would be one white patch:
        // there they are held back, the brightest most, so that one still sees the waves in the path of the sun.
        const float gleam = M_PI_F * f * likely / (4 * shown * h2 * h2), covers = p.far * 2 * g.unproject[1][1] * g.size.w / max(abs(p.d.y), 0.06);
        const float holds = exp2(mix(3.0, -4.0, smoothstep(-4.6, 0.6, log2(covers))));
        light += sun * min(gleam / pow(1 + gleam / holds, 0.61), 400.0);
    }

    // ---- foam: on crests, and where the water ends
    float cover = face.w * w.waves.z, heaps = 0.5;
    if (running && cover > 0.02) {                           // in tongues and heaps with clear water between them, and never quite closed
        const WaterDrift far_drift = water_drift(w, run, p.at.xz);
        const float2 one_way = water_turned(w, float2(0, 1)), other_way = float2(-one_way.y, one_way.x);
        heaps = 0;
        for (int k = 0; k < 2; k++) { const float2 q = p.at.xz - far_drift.off[k]; heaps += far_drift.share[k] * cloud_noise(float2(dot(q, one_way) * 0.55, dot(q, other_way) * 1.5), 3); }
        cover = saturate(cover * (0.35 + 1.25 * heaps) + (heaps - 0.55) * 0.5 * smoothstep(0.05, 0.4, cover)) * 0.86;
        cover *= smoothstep(0.02, 0.12, run.deep);
    }
    float thin = ground < 1 ? min(max(p.at.y - straight.y, 0.0), distance(straight, p.at) * 0.6) : 10;
    if (thin < 0.5) {
        float wide = 0.05 + 0.30 * cloud_noise(p.at.xz * 0.7 + w.waves.w * 0.05, 2) + 0.25 * w.waves.x * 0.4;
        // Along a beach a broad seam, around what stands or swims in deep water only a thin torn one.
        float beach = smoothstep(0.25, 0.75, thin / max(distance(straight, p.at) * -p.d.y, 1e-3) * 0.6);
        wide *= 0.6 + 0.9 * cloud_noise(p.at.xz * 0.55 + w.wind.xy * 0.02, 2);
        const float stirred = running ? saturate(run.speed * 0.45 - 0.25) : w.mesh.w & BASIN ? saturate(w.waves.x * 5 + length(p.slope) * 2 - 0.3) : 1;     // calm water has no foam at its edge
        cover = max(cover, stirred * w.waves.z * mix(0.55, 0.85, beach) * (1 - smoothstep(0.0, wide * mix(0.35, 1.0, beach), thin)) * smoothstep(0.0, 0.02, thin));
    }
    if (w.wind.w > 0) {                                      // a gale draws old foam out into long streaks
        float2 q = float2(dot(p.at.xz, w.wind.xy), dot(p.at.xz, float2(-w.wind.y, w.wind.x))) + p.slope.yx * 0.8;
        float streak = cloud_noise(float2(q.x * 0.022, q.y * 0.42), 3) + 0.35 * cloud_noise(float2(q.x * 0.09, q.y * 1.7) + 8.3, 2);
        cover = max(cover, w.wind.w * smoothstep(0.50, 0.86, streak) * 0.62);
    }
    if (cover > 0.004) {
        // Threads between bubbles, in three sizes, torn along the wind. Fresh foam is a thick white heap, old foam a thin grey net. Farther away only how much of it there is.
        const float blown = w.mesh.w & BASIN ? 1.0 : 1.0 + 1.6 * saturate(w.wind.z / 14);
        const float tile = running ? 2.4 : 3.7;
        const float wide = away * 2 * g.unproject[1][1] * g.size.w * 512 / tile, lod = log2(max(wide / sqrt(max(-p.d.y, 0.05)), 1.0));
        WaterFoam f;
        if (running) {                                       // it goes with the stream
            const WaterDrift drift = water_drift(w, run, p.at.xz);
            const float2 downstream = water_turned(w, float2(0, 1));
            const WaterFoam a = water_foam(w, t, p.at.xz - drift.off[0], downstream, n, sun_way, 2.3, tile, lod), b = water_foam(w, t, p.at.xz - drift.off[1], downstream, n, sun_way, 2.3, tile, lod);
            f.soon = mix(b.soon, a.soon, drift.share[0]); f.lump = mix(b.lump, a.lump, drift.share[0]); f.fine = mix(b.fine, a.fine, drift.share[0]);
        } else f = water_foam(w, t, p.at.xz, w.wind.xy, n, sun_way, blown, tile, lod);
        float fresh = smoothstep(0.55, 0.95, cover), edge = 1 - cover * 0.88, lump = f.lump + (running ? (heaps - 0.5) * 1.1 : 0.0);
        float holes = smoothstep(edge - 0.05, edge + mix(0.16, 0.30, fresh), f.soon + 0.16);
        float white = mix(holes * mix(0.42, 1.0, smoothstep(0.15, 0.75, cover)), cover * cover * (1.6 - 0.6 * cover) * 0.9, saturate((lod - 2) / 3));
        float shade = saturate(0.80 + lump + (f.fine.y - 0.55) * 0.5);
        float3 bright = (0.40 + 0.42 * fresh * shade + 0.10 * (f.fine.x - 0.5)) * (open * mix(0.75, 1.0, shade) + sun * saturate(dot(n, sun_way) * 0.8 + 0.2) * mix(0.55, 1.0, shade));
        if (thin < 0.5) {                                    // white bubbles are never darker than the ground that they lie on, also in the shade, where that ground lights them
            const float3 bed = unsqueezed(dry.rgb);
            bright = max(bright, min(mix(float3(luma(bed)), bed, 0.65), 4.0) * (0.85 + 0.45 * shade) * (1 - smoothstep(0.15, 0.5, thin)));
        }
        light = mix(light, bright, saturate(white) * 0.95);
    }
    if (ground < 1) light = mix(unsqueezed(dry.rgb), light, smoothstep(0.0, 0.04, min(distance(straight, p.at), (p.at.y - straight.y) * 1.6)));   // a film of water over sand is wet sand

    light = through_air(g, light, p.d, away);
    light = min(max(light, 0), 500);
    return float4(light / (1 + max3(light)), 1);
}
