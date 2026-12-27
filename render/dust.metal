// ---------------------------------------------------------------- particles, see dust.c
// The files before this one are common, sky, trace, soft and air. SDL's binding order: uniforms, then storage buffers that are read, then those that are written.
// They live in steps of a 60th of a second. What the store holds is up to one step ahead of the picture, and a speck flies straight within a step: so the place in
// between is exact, whatever the window does, and who is born within the step begins at its own moment.

constant uint DUST_BLOCK = 256;                              // chunks in one sum
enum DustLook : uint { SPARK, EMBER, MOTE, PUFF, FLAME, DROP, FLAKE, FOLIAGE, PAPER, BUBBLE, ARC, GLOW, PRINT, CARD, PIECE, TONGUE, STAR, CROWN, LINK };        // STAR: a spark that bursts. CROWN: a drop that hit something. LINK: a piece of a trail
enum DustClass : uint { THICK, FLAMES, SOLID, THIN, OWN, CLASSES = 8 };     // as in dust.h. Only the first two are sorted: they lie in PUFFS. From OWN on: with a shader of the project

struct DustLayer {
    uint4 what;                                              // seed, look, flags, first place in the store
    uint4 born;                                              // how many are born up to the step of the store: the low bits, modulo the places, at most 2^30 of it, and what is left over of the next one
    int4 go;                                                 // births per step * 65536 (as uint); how many may still be born, or how far back the last one is; steps to go now; places
    int4 at;                                                 // the step of its own time that the store is at
    float4 when;                                             // seconds that the store is ahead of the picture
    float4 rows[3];                                          // from the effect to the world
    float4 way;                                              // how fast it moves by itself
    float4 start;                                            // where they begin, see dust_birth: form, how wide, how high, how much of the middle is empty
    float4 push;                                             // metres per second, how much that differs, how far to the side in radians, how much of `way` they take along
    float4 life;                                             // seconds, how much that differs, share of it to appear and to vanish
    float4 size;                                             // metres across, how much that differs, times larger at the end, seconds of the way that show as a streak
    float4 air;                                              // falls with m/s2, takes on the way of the air (1/s), rises in it (m/s), turns (radians/s)
    float4 swirl;                                            // m/s, metres wide, how fast it changes, and how much of it is there at birth
    float4 wind;                                             // m/s; how much light they throw on what is near, see dust_shine
    float4 ground;                                           // how much of its speed it keeps when it bounces and when it rubs, below 0: it flies through everything; lies there; flutters
    float4 young, old;                                       // colour and how thick
    float4 hot;                                              // kelvin at birth and at the end, how bright, how much it flickers
    float4 more[2];                                          // how unevenly bright they are, in halvings; share that bursts, and how many metres wide; metres above their place that they begin
                                                             // how fast they go around their place; how different their colours are from each other: 1 any between the two, 2 any colour
};
struct DustSpeck { packed_float3 at; float a; packed_float3 way; float b; };      // `way` brought it here from the last step
struct DustAll { uint chunks, layers, borders[9], solid, shines, per, from; };   // borders: where the chunks of each class begin
// 32 bytes for each that is drawn. along: from its middle to its end. light: what it gives or sends back.
struct DustSeen { packed_float3 at; half wide, thick; packed_half3 along; half turn; uint light; ushort look, own; };

static uint dust_mix(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ x >> 16; }
static float dust_chance(uint own, uint n) { return float(dust_mix(own + n * 0x9e3779b9u) >> 8) / 16777216.0; }
static float3 dust_ball(uint own, uint n) {                  // evenly over the surface of a ball
    const float y = dust_chance(own, n) * 2 - 1, a = dust_chance(own, n + 1) * 2 * M_PI_F, r = sqrt(max(1 - y * y, 0.0));
    return float3(r * cos(a), y, r * sin(a));
}
static uint dust_pack(float3 c) {
    c = clamp(c, 0.0f, 65000.0f);
    int e = max(int(floor(log2(max(max3(c), 1.6e-5f)))), -16) + 16;
    if (max3(c) * exp2(float(24 - e)) >= 511.5) e++;
    const uint3 q = uint3(c * exp2(float(24 - e)) + 0.5);
    return q.x | q.y << 9 | q.z << 18 | uint(e) << 27;
}
static float3 dust_unpack(uint p) { return float3(p & 511, p >> 9 & 511, p >> 18 & 511) * exp2(float(p >> 27) - 24); }

// ---- who is where

struct DustOne { uint own; int steps; float part, life; bool there; };      // steps and part of one since its birth, at the step of the store. life: steps
static DustOne dust_one(device const DustLayer &l, uint place) {
    const int all = l.go.w, end = min(0, l.go.y), back = ((int(l.born.y) + end - 1 - int(place)) % all + all) % all, n = end - 1 - back;       // `end`: those after it were never born
    DustOne o;
    if (l.start.x == 5) {                                    // rain and snow have no birth
        o.own = dust_mix(place ^ l.what.x); o.steps = l.at.x; o.part = 0; o.life = 1e9;
        o.there = float(place) < float(l.go.x) * (60 / 65536.0);
        return o;
    }
    o.there = n >= -int(l.born.z);
    o.own = dust_mix((l.born.x + uint(n)) ^ l.what.x);
    // Whole numbers, so that it is born at the same moment however many steps are gone at once.
    const uint per = as_type<uint>(l.go.x), low = uint(-(n + 1)) * 65536u + l.born.w;
    o.steps = int(max((float(-(n + 1)) * 65536 + float(l.born.w)) / float(per), 0.0));
    int left = int(low - uint(o.steps) * per);
    if (left < 0) { o.steps--; left += int(per); } else if (left >= int(per)) { o.steps++; left -= int(per); }
    o.part = float(left) / float(per);
    o.life = l.life.x * (1 - l.life.y * dust_chance(o.own, 0)) * 60;
    return o;
}

// The slope of a noise, from -1 to 1, that has another form everywhere.
static float3 dust_corner(int3 p) {
    const uint h = dust_mix(uint(p.x) * 0x8da6b343u ^ uint(p.y) * 0xd8163841u ^ uint(p.z) * 0xcb1ab31fu);
    return float3(h & 1023, h >> 10 & 1023, h >> 20 & 1023) / 511.5 - 1;
}
static float3 dust_slope(float3 p) {
    const int3 i = int3(floor(p));
    const float3 f = p - float3(i), u = f * f * f * (f * (f * 6 - 15) + 10), du = 30 * f * f * (f * (f - 2) + 1);
    float v[8]; float3 c[8];
    for (int k = 0; k < 8; k++) { const int3 o = int3(k & 1, k >> 1 & 1, k >> 2); c[k] = dust_corner(i + o); v[k] = dot(c[k], f - float3(o)); }
    const float3 a = mix(mix(mix(c[0], c[1], u.x), mix(c[2], c[3], u.x), u.y), mix(mix(c[4], c[5], u.x), mix(c[6], c[7], u.x), u.y), u.z);
    const float4 x = float4(v[1] - v[0], v[3] - v[2], v[5] - v[4], v[7] - v[6]), y = float4(v[2] - v[0], v[3] - v[1], v[6] - v[4], v[7] - v[5]), z = float4(v[4] - v[0], v[5] - v[1], v[6] - v[2], v[7] - v[3]);
    return a + du * float3(mix(mix(x.x, x.y, u.y), mix(x.z, x.w, u.y), u.z), mix(mix(y.x, y.y, u.x), mix(y.z, y.w, u.x), u.z), mix(mix(z.x, z.y, u.x), mix(z.z, z.w, u.x), u.y));
}
// Air that turns in itself and never piles up anywhere: at a right angle to two slopes.
static float3 dust_curl(float3 p) { return cross(dust_slope(p), dust_slope(p.yzx + float3(31.4, 17.8, 5.3))) * 1.6; }

static float dust_gust(float2 at, float t) {                 // as `many_gust` in many.metal, for leaves
    const float a = dot(at, float2(0.8, 0.6)), b = dot(at, float2(-0.6, 0.8));
    return 1 + 0.5 * (sin(a * 0.42 - t * 1.9 + 1.6 * sin(b * 0.23 + t * 0.31)) + sin(a * 0.17 - t * 0.9 + b * 0.09)) * 0.5;
}
static float3 dust_air(device const DustLayer &l, float3 at, float age, float t) {
    float3 v = l.wind.xyz * dust_gust(at.xz, t);
    v.y += l.air.z;
    if (l.more[1].x != 0) {                                  // around their place
        const float3 off = at - float3(l.rows[0].w, l.rows[1].w, l.rows[2].w), up = normalize(float3(l.rows[0].y, l.rows[1].y, l.rows[2].y)), r = off - up * dot(off, up);
        const float d = length(r);
        v += cross(up, r) * (l.more[1].x / max(d, 0.05)) - r * (l.more[1].x * l.more[1].x / max(d * d, 0.02)) * 0.05;
    }
    if (l.swirl.x > 0) {
        const float3 p = (at - l.wind.xyz * t * 0.8) / l.swirl.y + float3(0, -t * l.swirl.z, t * l.swirl.z * 0.37);
        const float there = mix(l.swirl.w, 1.0, saturate(age * 2));
        v += l.swirl.x * there * (dust_curl(p) + 0.5 * dust_curl(p * 2.17 + 7.7));
    }
    return v;
}

// Where it begins, and how fast. All in the measure of the effect, whose way is up.
// On the surface of a model: `at` in the model's own measure, `n` out of it in the world. Of a few triangles it takes one by chance, the larger ones more often, and those that
// look up more than those below, as fire and dust do. `start`: 7, nothing, the first triangle of the model, and how many there are.
// `try_`: which of these few. Gives back how much there is of it.
static float dust_spot(device const DustLayer &l, const device TreeTriangle *triangles, uint own, uint try_, thread float3 &p, thread float3 &n) {
    const uint first = as_type<uint>(l.start.z), count = as_type<uint>(l.start.w);
    const float3 a = l.rows[0].xyz, b = l.rows[1].xyz, c = l.rows[2].xyz;
    const device TreeTriangle &t = triangles[first + min(uint(dust_chance(own, 60 + try_) * float(count)), count - 1)];
    float3 u = t.u, v = t.v;
    if (t.color >> 26 & 1) {                                 // a cloud of leaves, see in_cloud
        const float3 d = dust_ball(own, 90 + try_ * 2);
        p = float3(t.a) + u * d;
        n = normalize(float3(dot(a, d), dot(b, d), dot(c, d)));
        const float wide = length(float3(dot(a, u), dot(b, u), dot(c, u)));
        return wide * wide * 6;
    }
    float x = dust_chance(own, 120 + try_), y = dust_chance(own, 140 + try_);
    if (x + y > 1) { x = 1 - x; y = 1 - y; }
    p = float3(t.a) + u * x + v * y;
    u = float3(dot(a, u), dot(b, u), dot(c, u)); v = float3(dot(a, v), dot(b, v), dot(c, v));
    const float3 m = cross(u, v) * (dot(cross(a, b), c) < 0 ? -1 : 1);        // a mirrored one is inside out
    const float twice = length(m);
    n = twice > 0 ? m / twice : float3(0, 1, 0);
    return twice * 0.5;
}
static uint dust_surface(device const DustLayer &l, const device TreeTriangle *triangles, uint own, thread float3 &at, thread float3 &n) {
    float all = 0;
    uint which = 0;
    at = 0; n = float3(0, 1, 0);
    for (uint j = 0; j < 12; j++) {
        float3 p, m;
        const float weight = dust_spot(l, triangles, own, j, p, m) * (0.35 + 0.65 * saturate(m.y + 0.5));
        all += weight;
        if (weight > 0 && dust_chance(own, 160 + j) * all <= weight) { at = p; n = m; which = j; }
    }
    return which;
}
// Of what walks or bends: some of its triangles as they are in this picture, in the measure of the layer, so that the rest goes as with a model that stays as it is.
struct DustBody { float4 back[3]; uint first, corners, base, unused; };       // back: from the world to that measure
constant uint BODY = 1024;
kernel void dust_body(uint k [[thread_position_in_grid]], constant DustBody &j [[buffer(0)]], device const packed_float3 *corners [[buffer(1)]], device const uint *order [[buffer(2)]],
                      device TreeTriangle *out [[buffer(3)]]) {
    const uint n = j.corners / 3;
    if (k >= BODY || !n) return;
    const uint t = min(uint((float(k) + dust_chance(k, 5)) / BODY * float(n)), n - 1) * 3;
    float3 p[3];
    for (uint i = 0; i < 3; i++) { const float4 q = float4(float3(corners[(j.base + order[t + i]) * 4]), 1); p[i] = float3(dot(j.back[0], q), dot(j.back[1], q), dot(j.back[2], q)); }
    out[j.first + k] = { p[0], 0, p[1] - p[0], 0, p[2] - p[0], 0 };
}
static float3 dust_put_there(device const DustLayer &l, float3 p) { return float3(dot(l.rows[0], float4(p, 1)), dot(l.rows[1], float4(p, 1)), dot(l.rows[2], float4(p, 1))); }

static void dust_birth(device const DustLayer &l, uint own, float ago, thread float3 &at, thread float3 &way) {
    const float u = dust_chance(own, 1), a = dust_chance(own, 2) * 2 * M_PI_F;
    const uint form = uint(l.start.x);
    float3 p = 0, d = float3(0, 1, 0);
    if (form == 1) { d = dust_ball(own, 1); p = d * l.start.y * mix(pow(dust_chance(own, 3), 1 / 3.0), 1.0, l.start.w); }                         // a ball
    else if (form == 2) p = (float3(u, dust_chance(own, 2), dust_chance(own, 3)) - 0.5) * l.start.yzy;                                            // a box
    else if (form == 3) { const float r = l.start.y * sqrt(mix(l.start.w * l.start.w, 1.0, u)); p = float3(cos(a) * r, (dust_chance(own, 3) - 0.5) * l.start.z, sin(a) * r); }      // a disc or ring
    else if (form == 4) p = float3((u - 0.5) * l.start.y, 0, 0);                                                                                 // a line
    const float speed = l.push.x * (1 - l.push.y * dust_chance(own, 4)), side = l.push.z;
    if (side > 0) {
        const float y = mix(1.0, cos(side), dust_chance(own, 5)), b = dust_chance(own, 6) * 2 * M_PI_F, r = sqrt(max(1 - y * y, 0.0));
        const float3 to = float3(cos(b) * r, y, sin(b) * r);
        d = form == 1 && side > 3 ? d : to;
    }
    if (form == 6) {                                         // out of an opening: the farther from its middle, the more to the side
        const float r = l.start.y * sqrt(u), far = tan(side) * r / max(l.start.y, 1e-4);
        p = float3(cos(a) * r, 0, sin(a) * r); d = normalize(float3(cos(a) * far, 1, sin(a) * far));
    }
    p.y += l.more[0].w;
    at = float3(dot(l.rows[0], float4(p, 1)), dot(l.rows[1], float4(p, 1)), dot(l.rows[2], float4(p, 1))) - l.way.xyz * (ago / 60 - l.when.x);
    const float3 w = float3(dot(l.rows[0].xyz, d), dot(l.rows[1].xyz, d), dot(l.rows[2].xyz, d));
    way = w / max(length(w), 1e-6) * speed + l.way.xyz * l.push.w;
}

// What is in the way from `o` along `d`, and which way its surface looks.
static float dust_meets(World w, float3 o, float3 d, float far, thread float3 &n) {
    const Found h = follow(w, o, d, far, false, false);
    if (h.solid == 0xffffffff) return -1;
    const device Solid &s = w.solids[h.solid];
    const device TreeTriangle &t = w.triangles[h.triangle];
    const float3 c = cross(float3(t.u), float3(t.v));
    n = normalize(s.inverse[0].xyz * c.x + s.inverse[1].xyz * c.y + s.inverse[2].xyz * c.z);
    if (dot(n, d) > 0) n = -n;
    return h.t;
}
// The same for smoke, which begins inside of a chimney too: from within, nothing is in the way.
static float dust_shut(World w, float3 o, float3 d, float far, thread float3 &n) {
    const Found h = follow(w, o, d, far, false, false);
    if (h.solid == 0xffffffff) return -1;
    const device Solid &s = w.solids[h.solid];
    const device TreeTriangle &t = w.triangles[h.triangle];
    const float3 c = cross(float3(t.u), float3(t.v));
    n = normalize(s.inverse[0].xyz * c.x + s.inverse[1].xyz * c.y + s.inverse[2].xyz * c.z);
    return dot(n, d) > 0 ? -1 : h.t;
}

// Rain and snow: each one falls for ever through a box around the camera that repeats itself. Where it is comes from whole numbers, so that it is the same after any time.
// Only where it hits something is kept, found by one ray each time that it begins at the top again. In the store: at, a: how high it hits, way, b: how it lies there.
static float3 dust_falls(device const DustLayer &l, uint own) {
    return l.wind.xyz * (0.85 + 0.3 * dust_chance(own, 5)) - float3(0, 1, 0) * l.push.x * (1 - l.push.y * dust_chance(own, 4));
}
static float3 dust_sky(device const DustLayer &l, uint own, float3 way) {
    const float3 box = l.start.yzy, middle = float3(l.rows[0].w, l.rows[1].w, l.rows[2].w);
    const int3 each = int3(way / (60 * box) * 4294967296.0f);
    const uint3 first = uint3(dust_mix(own + 101), dust_mix(own + 202), dust_mix(own + 303)), now = first + uint3(each) * uint(l.at.x);
    const float3 u = float3(now) / 4294967296.0f;
    return (u + floor(middle / box - u + 0.5)) * box;
}

kernel void dust_go(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant DustAll &a [[buffer(0)]], device const DustLayer *layers [[buffer(1)]],
                    device const uint2 *chunks [[buffer(2)]], const device Solid *solids [[buffer(3)]], const device TreeNode *top [[buffer(4)]], const device TreeNode *nodes [[buffer(5)]],
                    const device TreeTriangle *triangles [[buffer(6)]], const device TreeTriangle *bodies [[buffer(7)]], device DustSpeck *specks [[buffer(8)]]) {
    if (at >= a.chunks) return;
    device const DustLayer &l = layers[chunks[at].x];
    const uint place = chunks[at].y + k;
    const DustOne o = dust_one(l, place);
    if ((l.go.z <= 0 && l.start.x != 5) || !o.there || float(o.steps - 1) > o.life) return;
    device DustSpeck &to = specks[l.what.w + place];
    const World w = { solids, top, nodes, triangles };
    const bool held = l.start.x == 7 && l.what.y == FLAME;   // it stays where it is on the model
    if (l.start.x == 5) {
        const float3 way = dust_falls(l, o.own), p = dust_sky(l, o.own, way), was = float3(to.at) + way * (float(l.go.z) / 60);
        const uint mark = o.own ^ as_type<uint>(way.x);
        if (all(abs(p - was) < l.start.y * 0.02) && as_type<uint>(to.b) == mark) { to.at = p; return; }
        // From far above, or it would rain below a high roof.
        const float3 d = normalize(way);
        const float up = min(80.0, 80.0 / max(-d.y, 0.2)), far = up + l.start.z * 1.2 / max(-d.y, 0.2);
        float3 n;
        const float t = a.solid ? dust_meets(w, p - d * up, d, far, n) : -1;
        to.at = p; to.way = way; to.b = as_type<float>(mark); to.a = t >= 0 ? p.y + d.y * (t - up) : -1e9;
        return;
    }
    const float h = 1.0 / 60, take = 1 - exp(-l.air.y * h);
    float3 p, v, n;
    float lies = 0, turned = 0;                              // above 0: on the ground, since that age. turned: seconds that it tumbled, fewer when it is slow
    int left = min(o.steps, l.go.z);
    if (o.steps < l.go.z) {
        dust_birth(l, o.own, float(o.steps) + o.part, p, v);
        if (l.start.x == 7) {
            float3 on;
            const uint which = dust_surface(l, l.at.y ? bodies : triangles, o.own, on, n);
            if (held) { to.at = on; to.way = n; to.a = -1 - float(which); to.b = 0; return; }        // how the surface is turned there, for the way that it burns
            p += dust_put_there(l, on) - float3(l.rows[0].w, l.rows[1].w, l.rows[2].w) + n * 0.004;
            // What does not rise flies away from the surface.
            const float3 up = normalize(float3(l.rows[0].y, l.rows[1].y, l.rows[2].y)), along = v - l.way.xyz * l.push.w, q = cross(up, n);
            const float c = dot(up, n);
            if (l.air.z <= 0) v += (c > -0.999 ? along * c + cross(q, along) + q * dot(q, along) / (1 + c) : -along) - along;
        }
        p += v * (o.part * h);
    } else if (held) {
        // On somebody who walks the same spot is somewhere else now.
        float3 on;
        if (l.at.y && dust_spot(l, bodies, o.own, uint(-1 - to.a), on, n) > 0) { to.at = on; to.way = n; }
        return;
    }
    else { p = to.at; v = to.way; lies = to.a; turned = to.b; }
    for (; left > 0 && lies <= 0; left--) {
        const int lived = o.steps - left;
        v.y -= l.air.x * h;
        turned += h * saturate(length(v) * 0.6);
        if (take > 0) v += (dust_air(l, p, (float(lived) + o.part) * h, float(l.at.x - left) * h) - v) * take;
        const float far = length(v) * h;
        if (l.what.y == PUFF && l.ground.x >= 0 && a.solid && far > 1e-5) {
            // Smoke does not go through a roof or a wall: it gathers there and creeps along to the sides. One ray in each step, by turns up and along its way.
            const float share = (float(lived) + o.part) / o.life, room = l.size.x * (1 - l.size.y * dust_chance(o.own, 7)) * mix(1.0, l.size.z, sqrt(saturate(share))) * 0.3;
            const float3 d = lived & 1 && l.air.z > 0 ? float3(0, 1, 0) : v / (far / h);
            const float t = dust_shut(w, p, d, room + far + 0.01, n);
            const float into = -dot(v, n);
            if (t >= 0 && into > 0) {
                float3 off = p - float3(l.rows[0].w, l.rows[1].w, l.rows[2].w) + dust_ball(o.own, 41) * 0.3;
                off -= n * dot(off, n);
                v += n * into + off / max(length(off), 0.05) * into * 0.7;
                p += v * h - n * -max(room * 0.7 - t * abs(dot(d, n)), 0.0) * 0.08;
                continue;
            }
        } else if (l.ground.x >= 0 && a.solid && far > 1e-5) {
            // Pieces and pictures are as wide as they are, or half of them would stick in the ground.
            const bool body = l.what.y == PIECE || l.what.y == PRINT;
            const float wide = body ? l.size.x * (1 - l.size.y * dust_chance(o.own, 7)) * 0.4 : 0;
            float t = dust_meets(w, p, v / (far / h), far + wide * 3 + 0.004, n);
            if (body && t >= 0) {
                const float c = max(-dot(v, n) / (far / h), 1e-3), high = t * c;
                if (high < wide) { p += n * (wide - high); t = 0; } else t = high - far * c > wide ? -1.0 : (high - wide) / c;
            }
            if (t >= 0) {
                const float3 back = v - n * dot(v, n);
                const float into = -dot(v, n);
                // No two bounce the same way: nothing is as even as it looks.
                const float3 rough = dust_ball(dust_mix(o.own + uint(lived) * 77u), 0) * (into * 0.35);
                p += v / (far / h) * max(t - 0.003, 0.0);
                v = back * l.ground.y + n * (into * l.ground.x) + rough;
                v += n * max(-dot(v, n), 0.0);
                if (l.ground.z > 0 || (body && into < 0.7 && n.y > 0.5)) { lies = (float(lived) + o.part) * h + 1e-4; v = 0; }
                else if (into < 0.25 && n.y > 0.5) v = float3(v.x, l.air.x * h, v.z) * 0.9;      // it rolls
                continue;
            }
        }
        p += v * h;
    }
    to.at = p; to.way = lies > 0 ? 0 : v; to.a = lies; to.b = turned;
}

// ---- what is seen of them

struct DustNow { float3 at; float age, share, size, edge, hit; };       // share: of its life, 0 to 1. edge: how far it is inside of its box. hit: seconds since it hit something
static DustNow dust_now(device const DustLayer &l, DustOne o, DustSpeck s) {
    DustNow n;
    n.edge = 1; n.hit = 0;
    if (l.start.x == 5) {
        const float3 box = l.start.yzy, middle = float3(l.rows[0].w, l.rows[1].w, l.rows[2].w), way = float3(s.way);
        n.at = float3(s.at) - way * l.when.x;
        n.age = dust_chance(o.own, 12) * 100 + float(uint(l.at.x) % 360000u) / 60 - l.when.x; n.share = 0.5;
        n.size = l.size.x * (1 - l.size.y * dust_chance(o.own, 7));
        const float3 in = 1 - abs(n.at - middle) / (box * 0.5);
        n.edge = saturate(min(in.x, in.z) * 5) * saturate(in.y * 6);
        if (n.at.y < s.a) {
            n.hit = (s.a - n.at.y) / max(-way.y, 0.05);
            n.at += way * -n.hit; n.at.y = s.a;
            if (n.hit > l.ground.w) n.edge = 0;
        } else if (l.what.y == FLAKE) {                      // it sways
            const float a = n.age * (1.3 + 1.2 * dust_chance(o.own, 21)), b = n.age * (1.7 + 1.1 * dust_chance(o.own, 22));
            n.at += float3(sin(a) + 0.5 * sin(a * 2.3 + 1), 0.4 * sin(a * 1.4), cos(b) + 0.5 * sin(b * 1.9)) * l.swirl.x * min(1.0, (n.at.y - s.a) * 2);
        }
        return n;
    }
    n.age = (float(o.steps) + o.part) / 60 - l.when.x;
    n.share = n.age * 60 / max(o.life, 1.0);
    n.at = float3(s.at) - float3(s.way) * l.when.x;
    n.size = l.size.x * (1 - l.size.y * dust_chance(o.own, 7)) * mix(1.0, l.size.z, l.what.y == PUFF ? sqrt(saturate(n.share)) : n.share);
    if (s.a > 0 && l.ground.w > 0 && l.what.y == DROP) {      // it burst where it fell
        n.hit = max(n.age - s.a, 1e-4);
        if (n.hit > l.ground.w) n.edge = 0;
    }
    if (l.what.y == FLAME) {                                 // a flame stays with what burns, wherever that goes
        float3 way;
        if (l.start.x == 7) n.at = dust_put_there(l, float3(s.at)) + float3(0, l.more[0].w, 0);
        else dust_birth(l, o.own, 60 * l.when.x, n.at, way);
    }
    return n;
}
static float dust_there(device const DustLayer &l, float share) {
    if (l.start.x == 5) return 1;
    return saturate(share / max(l.life.z, 1e-4)) * saturate((1 - share) / max(l.life.w, 1e-4));
}

// ---- those that are models: where each piece is, for the swarm that draws them. Packed as many_piece in many.metal unpacks it.
struct DustPieces { uint layer, first, count, places; float4 from; };
kernel void dust_pieces(uint i [[thread_position_in_grid]], constant DustPieces &w [[buffer(0)]], device const DustLayer *layers [[buffer(1)]], device const DustSpeck *specks [[buffer(2)]], device uint4 *to [[buffer(3)]]) {
    if (i >= w.count) return;
    to[w.first + i] = 0;                                     // nobody there
    if (i >= w.places) return;
    device const DustLayer &l = layers[w.layer];
    const DustOne o = dust_one(l, i);
    if (!o.there) return;
    const DustSpeck s = specks[l.what.w + i];
    const DustNow n = dust_now(l, o, s);
    if (n.age < 0 || n.share >= 1 || n.edge <= 0) return;
    // It grows and shrinks instead of fading: one does not see through a stone.
    const float size = n.size / (l.size.x * max(l.size.z, 1.0)) * smoothstep(0.0, 1.0, dust_there(l, n.share)) * n.edge;
    const float3 p = (n.at - w.from.xyz + 256) * 4096;
    if (size < 1 / 63.0 || any(p < 0) || any(p >= 2097151)) return;
    // Any way up at first, and then it tumbles around an axis of its own.
    const float a = (l.start.x == 5 ? n.age : s.b - l.when.x * saturate(length(float3(s.way)) * 0.6)) * l.air.w * (0.4 + 1.2 * dust_chance(o.own, 11)) * 0.5;
    const float2 r = float2(dust_chance(o.own, 27), dust_chance(o.own, 28)) * 2 * M_PI_F;
    const float z = dust_chance(o.own, 29);
    const float4 b = float4(sin(r.x) * sqrt(1 - z), cos(r.x) * sqrt(1 - z), sin(r.y) * sqrt(z), cos(r.y) * sqrt(z));
    const float3 axis = dust_ball(o.own, 30) * sin(a);
    float4 q = float4(b.w * axis + cos(a) * b.xyz + cross(axis, b.xyz), cos(a) * b.w - dot(axis, b.xyz));
    const float4 m = abs(q);
    const uint big = m.x > m.y ? (m.x > m.z ? (m.x > m.w ? 0 : 3) : (m.z > m.w ? 2 : 3)) : (m.y > m.z ? (m.y > m.w ? 1 : 3) : (m.z > m.w ? 2 : 3));
    q *= q[big] < 0 ? -1 : 1;
    const uint3 c = uint3(round((float3(q[(big + 1) & 3], q[(big + 2) & 3], q[(big + 3) & 3]) * M_SQRT2_F * 0.5 + 0.5) * 511));
    const uint3 at = uint3(p);
    const int3 way = int3(round(clamp(float3(s.way) / 50, -1.0, 1.0) * 511));
    to[w.first + i] = uint4(at.x | at.y << 21, at.y >> 11 | at.z << 10 | (c.x >> 8) << 31, (uint(way.x) & 1023) | (uint(way.y) & 1023) << 10 | (uint(way.z) & 1023) << 20 | (c.y >> 8) << 30 | (c.z >> 8) << 31,
        big | (c.x & 255) << 2 | (c.y & 255) << 10 | (c.z & 255) << 18 | uint(round(min(size, 1.0) * 63)) << 26);
}

// For how many a small thing stands in the picture, 0 when another one stands for it. Of a hundred thousand sparks that are each a tenth of a pixel wide, a third with three
// times the light looks the same, and the card has a third to draw. It goes by its own number and fades, so nothing jumps when one comes closer.
static float dust_stands(constant Globals &g, device const DustLayer &l, DustOne o, float size, float w) {
    const float least = l.more[1].w;
    if (least >= 1 || l.what.y > FLAKE || l.what.y == PUFF || l.what.y == FLAME) return 1;
    const float p = max(saturate(size * 0.5 * 0.5 * g.size.y / (g.unproject[1][1] * max(w, 0.02)) / 0.45), least), fade = min(0.25 * p, 1 - p);
    return p >= 1 ? 1.0 : saturate((p - dust_chance(o.own, 40)) / fade) / (p - fade * 0.5);
}

kernel void dust_look(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant Globals &g [[buffer(0)]], constant DustAll &a [[buffer(1)]],
                      device const DustLayer *layers [[buffer(2)]], device const uint2 *chunks [[buffer(3)]], device const DustSpeck *specks [[buffer(4)]], device uint4 *tally [[buffer(5)]]) {
    threadgroup atomic_uint halves[2];
    if (at >= a.chunks) return;
    if (k == 0) for (uint i = 0; i < 2; i++) atomic_store_explicit(&halves[i], 0, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    device const DustLayer &l = layers[chunks[at].x];
    const DustOne o = dust_one(l, chunks[at].y + k);
    bool seen = false;
    if (o.there) {
        const DustSpeck s = specks[l.what.w + chunks[at].y + k];
        const DustNow n = dust_now(l, o, s);
        if (n.age >= 0 && n.share < 1 && n.edge > 0) {
            const float4 c = g.clip * float4(n.at, 1);
            const float r = n.size * (l.what.y == TONGUE ? 2.5 : l.what.y == FLAME ? 2.0 : l.what.y == PUFF ? 0.75 : 0.5) + length(float3(s.way)) * l.size.w;
            const float x = length(float3(g.clip[0].x, g.clip[1].x, g.clip[2].x)) * r, y = length(float3(g.clip[0].y, g.clip[1].y, g.clip[2].y)) * r;
            seen = abs(c.x) < c.w + x && abs(c.y) < c.w + y && (c.w > 0.02 || g.eye.w == 0) && c.z < c.w && dust_stands(g, l, o, n.size, c.w) > 0;
        }
    }
    if (seen) atomic_fetch_or_explicit(&halves[k >> 5], 1u << (k & 31), memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (k == 0) {
        const uint x = atomic_load_explicit(&halves[0], memory_order_relaxed), y = atomic_load_explicit(&halves[1], memory_order_relaxed);
        tally[at] = uint4(x, y, 0, popcount(x) + popcount(y));
    }
}

// How many are before each chunk, so that everybody gets the same place in the list every time.
kernel void dust_sums(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], uint lane [[thread_index_in_simdgroup]], uint group [[simdgroup_index_in_threadgroup]],
                      uint groups [[simdgroups_per_threadgroup]], constant DustAll &a [[buffer(0)]], device uint4 *tally [[buffer(1)]], device uint *sums [[buffer(2)]]) {
    threadgroup uint parts[DUST_BLOCK / 4];
    const uint c = at * DUST_BLOCK + k, n = c < a.chunks ? tally[c].w : 0;
    uint before = simd_prefix_exclusive_sum(n);
    const uint all = simd_sum(n);
    if (lane == 0) parts[group] = all;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    for (uint j = 0; j < group; j++) before += parts[j];
    if (c < a.chunks) tally[c].z = before;
    if (k == 0) { uint sum = 0; for (uint j = 0; j < groups; j++) sum += parts[j]; sums[at] = sum; }
}
struct DustArgs { uint corners, copies, first, first_copy; };
kernel void dust_totals(constant DustAll &a [[buffer(0)]], device const uint4 *tally [[buffer(1)]], device uint *sums [[buffer(2)]], device DustArgs *args [[buffer(3)]]) {
    args[CLASSES] = { 0, 0, 0, 0 };                               // the first one is what dust_puff adds to
    uint all = 0;
    for (uint b = 0; b * DUST_BLOCK < a.chunks; b++) { const uint n = sums[b]; sums[b] = all; all += n; }
    uint from = 0;
    for (uint c = 0; c < CLASSES; c++) {
        const uint x = a.borders[c + 1], to = x < a.chunks ? sums[x / DUST_BLOCK] + tally[x].z : all;
        args[c] = { 4, to - from, 0, from };
        from = to;
    }
}

// The colour of something that hot, 1 for the brightest of the three, and next to it how bright it is compared with 1900 kelvin, pressed together as an eye or a film would.
static float4 dust_heat(float kelvin) {
    const float3 c = exp(float3(23587, 26208, 30744) * (1 / 6500.0 - 1 / max(kelvin, 500.0)));
    const float most = max3(c);
    return float4(c / most, pow(most / 1.527e-4, 0.42));
}

struct DustLight { constant Globals &g; constant Lamp *lamps; constant Shadow *shadows; depth2d_array<float> sun, views; sampler compare, clamp; ProbeMaps probes; texture2d<float> around; };
static float dust_sun(thread const DustLight &t, float3 p) {
    for (uint c = 0; c < t.g.counts.z; c++) {
        constant Shadow &m = t.shadows[c];
        const float3 q = (m.clip * float4(p, 1)).xyz;
        if (max(abs(q.x), abs(q.y)) > 0.985 || q.z > 0.99) continue;
        return t.sun.sample_compare(t.compare, float2(q.x, -q.y) * m.rect.xy + m.rect.zw, uint(m.info.y), q.z - 1e-4, level(0));
    }
    return 1;
}
static float dust_lamp(thread const DustLight &t, Lamp l, float3 to, float d, float3 p) {
    if (l.extra.y < 0) return 1;
    int i = int(l.extra.y);
    if (l.color.w < 1.5) {
        const float3 v = -to, a = abs(v);
        i += a.x >= a.y && a.x >= a.z ? (v.x > 0 ? 0 : 1) : a.y >= a.z ? (v.y > 0 ? 2 : 3) : (v.z > 0 ? 4 : 5);
    }
    constant Shadow &m = t.shadows[i];
    float4 q = m.clip * float4(p + to * m.info.x * d * 2, 1);
    if (q.w <= 0) return 1;
    q.xyz /= q.w;
    return t.views.sample_compare(t.compare, float2(q.x, -q.y) * m.rect.xy + m.rect.zw, uint(m.info.y), q.z, level(0));
}
// How a speck sends light on: most of it goes on the way it came. 1 on average.
static float dust_ahead(float c, float k) { return (1 - k * k) / pow(max(1 + k * k - 2 * k * c, 1e-3), 1.5); }
// Light that reaches a small thing in the air and goes on to the eye.
static float3 dust_lit(thread const DustLight &t, float3 p, float3 away, float ahead) {
    float3 sum = 0;
    for (uint k = 0; k < t.g.counts.x; k++) {
        const Lamp l = t.lamps[k];
        const float shade = l.extra.y >= 0 ? dust_sun(t, p) : 1;
        if (shade > 0) sum += l.color.rgb * shade * mix(1.0, dust_ahead(dot(l.dir.xyz, -away), 0.75), ahead);
    }
    for (uint k = 0; k < t.g.counts.y; k++) {
        const Lamp l = t.lamps[t.g.counts.x + k];
        float3 to; float d;
        const float reach = lamp_reach(l, p, to, d);
        if (reach > 0) sum += l.color.rgb * reach * dust_lamp(t, l, to, d, p) * mix(1.0, dust_ahead(dot(-to, -away), 0.75), ahead);
    }
    float3 soft = sky_color(t.g, t.around.sample(t.clamp, float2(0.75, 32.5 / 33), level(0)).rgb) * 0.7;
    if (t.g.field.x > 0) {
        const Arriving up = probe_light(t.g, t.probes, p, float3(0, 1, 0), float3(0, 1, 0), float3(0, 1, 0), false), down = probe_light(t.g, t.probes, p, float3(0, -1, 0), float3(0, -1, 0), float3(0, -1, 0), false);
        soft = mix(soft, (up.soft.rgb + down.soft.rgb) * 0.5, up.soft.a);
    }
    // What throws light on ahead shines against a lamp and hardly in the light of a room.
    return sum * 0.25 + soft * (1 - 0.8 * ahead);
}

static float4 dust_colour(device const DustLayer &l, DustOne o, float share) {
    float4 c = mix(l.young, l.old, l.more[1].y == 1 ? dust_chance(o.own, 23) : share);
    if (l.more[1].y == 2) c.rgb = l.young.rgb * pow(saturate(0.5 + 0.55 * cos(2 * M_PI_F * (dust_chance(o.own, 23) + float3(0, 0.33, 0.67)))), 2.2);
    return c;
}
// How brightly something glows that turns and burns unevenly.
static float3 dust_glow(device const DustLayer &l, DustOne o, DustNow n, float there, float3 colour) {
    if (l.what.y == FLAME) return colour * float3(1, 0.41, 0.1) * l.hot.z * there * there;       // as the lamp of a fire
    if (l.what.y == GLOW) return colour * (l.hot.x > 0 ? dust_heat(mix(l.hot.x, l.hot.y, n.share)).rgb : float3(1)) * l.hot.z * there * (1 - l.hot.w * dust_chance(uint(n.age * 40) + o.own, 24));
    const float cool = l.what.y == SPARK ? n.share : n.share * n.share;
    const float4 heat = l.hot.x > 0 ? dust_heat(mix(l.hot.x, l.hot.y, cool) * (1 - 0.08 * dust_chance(o.own, 10))) : float4(1);
    const float beat = n.age * (5 + 9 * dust_chance(o.own, 11)) + dust_chance(o.own, 12) * 40, flicker = 1 - l.hot.w * (0.5 + 0.5 * sin(beat) * sin(beat * 0.61 + 1.3));
    const float uneven = exp2((dust_chance(o.own, 13) + dust_chance(o.own, 14) + dust_chance(o.own, 15) - 1.5) * l.more[0].x);
    return heat.rgb * heat.w * l.hot.z * there * flicker * uneven * colour;
}

// ---- the light that sparks and other small glowing things throw on what is near them. Some that were born one after the other fly near each other, so they are one light without a
// shadow. All of these together are added to the finished light at half the size, see fs_dust_shine: a lamp of the scene for each would cost far more than it shows.
constant uint DUST_SHINES = 64;
struct DustShine { float4 at, light; };                      // at.w: how far they are from each other, as a square. light.w: metres that it reaches, below 0 after the last one
kernel void dust_shine(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], uint lane [[thread_index_in_simdgroup]], uint group [[simdgroup_index_in_threadgroup]],
                       uint groups [[simdgroups_per_threadgroup]], constant DustAll &a [[buffer(0)]], device const DustLayer *layers [[buffer(1)]], device const uint2 *chunks [[buffer(2)]],
                       device const DustSpeck *specks [[buffer(3)]], device DustShine *out [[buffer(4)]]) {
    threadgroup float4 lights[16], places[16];
    float4 light = 0, place = 0;                             // w: how much they weigh; the squares of how far they are from the place of the effect
    float3 middle = 0;
    if (at < a.shines) {
        const uint2 c = chunks[a.from + at];
        device const DustLayer &l = layers[c.x];
        middle = float3(l.rows[0].w, l.rows[1].w, l.rows[2].w);
        for (uint j = c.y + k; j < min(c.y + a.per, uint(l.go.w)); j += 64) {
            const DustOne o = dust_one(l, j);
            if (!o.there) continue;
            const DustNow n = dust_now(l, o, specks[l.what.w + j]);
            if (!(n.age >= 0 && n.share < 1 && n.edge > 0)) continue;
            const float3 c = dust_glow(l, o, n, dust_there(l, n.share) * n.edge, dust_colour(l, o, n.share).rgb) * (n.size * n.size * l.wind.w), p = n.at - middle;
            const float w = max3(c);
            light += float4(c, w); place += float4(p, dot(p, p)) * w;
        }
    }
    light = simd_sum(light); place = simd_sum(place);
    if (lane == 0) { lights[group] = light; places[group] = place; }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (k > 0) return;
    for (uint j = 1; j < groups; j++) { light += lights[j]; place += places[j]; }
    DustShine s = { float4(0), float4(0, 0, 0, at < a.shines ? 0 : -1) };
    if (light.w > 1e-6) {
        const float3 p = place.xyz / light.w;
        s = { float4(middle + p, max(place.w / light.w - dot(p, p), 0.0)), float4(light.rgb, clamp(sqrt(light.w / 0.003), 0.3, 6.0)) };
    }
    out[at] = s;
}

// Which of them reach what stands in each 32 by 32 pixels, one bit for each. Most of the picture sees none, and is left alone then.
constant int DUST_TILE = 16;                                      // pixels of the picture at half the size
static uint2 dust_tiled(constant Globals &g) { return (uint2(ceil(g.size.xy * 0.5)) + DUST_TILE - 1) / DUST_TILE; }
kernel void dust_tiles(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], uint lane [[thread_index_in_simdgroup]], uint group [[simdgroup_index_in_threadgroup]],
                       uint groups [[simdgroups_per_threadgroup]], constant Globals &g [[buffer(0)]], device const DustShine *all [[buffer(1)]], device uint2 *out [[buffer(2)]], depth2d<float> near [[texture(0)]]) {
    threadgroup float3 lows[16], highs[16];
    const uint2 tiles = dust_tiled(g), full = uint2(g.size.xy);
    const int2 from = int2(at % tiles.x, at / tiles.x) * DUST_TILE;
    float3 low = 1e9, high = -1e9;
    for (uint j = 0; j < 4; j++) {                           // the same pixels that fs_dust_shine looks at, so nothing is missed
        const uint2 p = uint2(from + int2(k % 8, k / 8) * 2 + int2(j & 1, j >> 1)) * 2;
        if (any(p >= full + 1)) continue;
        const uint2 q = min(p, full - 1);
        const float z = near.read(q);
        if (z >= 1) continue;
        const float3 w = world_at(g, seen_from(g, int2(q), z));
        low = min(low, w); high = max(high, w);
    }
    low = simd_min(low); high = simd_max(high);
    if (lane == 0) { lows[group] = low; highs[group] = high; }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (k > 0) return;
    for (uint j = 1; j < groups; j++) { low = min(low, lows[j]); high = max(high, highs[j]); }
    uint2 bits = 0;
    if (low.x <= high.x) for (uint j = 0; j < DUST_SHINES; j++) {
        const DustShine s = all[j];
        if (s.light.w < 0) break;
        const float3 off = s.at.xyz - clamp(s.at.xyz, low, high);
        if (dot(off, off) < s.light.w * s.light.w) bits[j >> 5] |= 1u << (j & 31);
    }
    out[at] = bits;
}
struct DustTile { float4 at [[position]]; uint2 bits [[flat]]; };
static DustTile dust_tile(uint k, uint n, uint2 bits, float2 pixels, float2 size, uint across) {
    const float2 p = min((float2(n % across, n / across) + float2(k & 1, k >> 1)) * pixels / size, 1.0);
    return { any(bits != 0) ? float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1) : float4(2, 2, 2, 1), bits };
}
vertex DustTile vs_dust_shine(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const uint2 *tiles [[buffer(1)]]) { return dust_tile(k, n, tiles[n], DUST_TILE, ceil(g.size.xy * 0.5), dust_tiled(g).x); }
vertex DustTile vs_dust_shone(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const uint2 *tiles [[buffer(1)]]) { return dust_tile(k, n, tiles[n], DUST_TILE * 2, g.size.xy, dust_tiled(g).x); }

kernel void dust_put(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant Globals &g [[buffer(0)]], constant DustAll &a [[buffer(1)]], constant AirAll &air [[buffer(2)]],
                     device const DustLayer *layers [[buffer(3)]], device const uint2 *chunks [[buffer(4)]], device const DustSpeck *specks [[buffer(5)]], device const uint4 *tally [[buffer(6)]],
                     device const uint *sums [[buffer(7)]], constant Lamp *lamps [[buffer(8)]], constant Shadow *shadows [[buffer(9)]], device DustSeen *seen [[buffer(10)]],
                     depth2d_array<float> sun [[texture(0)]], depth2d_array<float> views [[texture(1)]], texture2d<float> soft [[texture(2)]], texture2d<float> sharp [[texture(3)]],
                     texture2d<float> far [[texture(4)]], texture2d<float> around [[texture(5)]], texture3d<float> air_sum [[texture(6)]], texture3d<float> air_suns [[texture(7)]], sampler compare [[sampler(0)]], sampler clamp [[sampler(2)]]) {
    if (at >= a.chunks || at < a.borders[SOLID]) return;     // the others go through dust_puff
    const uint4 t = tally[at];
    const uint half_ = k >> 5, bit = k & 31;
    if (!((half_ ? t.y : t.x) >> bit & 1)) return;
    const uint slot = sums[at / DUST_BLOCK] + t.z + (half_ ? popcount(t.x) + popcount(t.y & ((1u << bit) - 1)) : popcount(t.x & ((1u << bit) - 1)));
    device const DustLayer &l = layers[chunks[at].x];
    const DustOne o = dust_one(l, chunks[at].y + k);
    const DustSpeck s = specks[l.what.w + chunks[at].y + k];
    const DustNow n = dust_now(l, o, s);
    const float3 to = g.eye.xyz - n.at * g.eye.w;
    const float far_away = g.eye.w > 0 ? length(to) : 0;
    const float3 away = g.eye.w > 0 ? to / max(far_away, 1e-4) : g.eye.xyz;
    const float gone = fogged(g, -away, far_away);
    const float there = dust_there(l, n.share) * n.edge;
    // The fog in front of it: its light, and how much it leaves.
    const float4 in_picture = g.clip * float4(n.at, 1);
    const float2 uv = saturate(in_picture.xy / max(in_picture.w, 0.02) * float2(0.5, -0.5) + 0.5);
    const float4 fog = air_front(g, air, shadows, sun, air_sum, air_suns, uv, max(-(g.view * float4(n.at, 1)).z, 0.02), dust_chance(o.own, 18));
    float4 colour = dust_colour(l, o, n.share);
    colour.rgb *= water_tints(g, far_away);
    if (l.hot.x <= 0) colour.rgb *= water_day(g, n.at).left;

    DustSeen q;
    const bool square_ = l.what.y == PRINT || l.what.y == CARD;
    // For a shader: how old it is, and a chance for each one.
    q.look = ushort(l.what.y | (l.what.z >> 16 ? o.own >> 21 << 5 : 0)); q.own = ushort(square_ ? (l.what.z >> 8 & 31) | uint(saturate(n.share) * 2047) << 5 : o.own >> 16);
    q.turn = half((dust_chance(o.own, 8) * 2 - 1) * M_PI_F + (dust_chance(o.own, 9) * 2 - 1) * l.air.w * n.age);
    q.wide = half(n.size * 0.5);
    // Its way through the picture, not more than it has flown since it was born.
    float3 along = float3(s.way) * min(l.size.w, n.age) * 0.5;
    q.at = n.at - along;
    q.along = packed_half3(half3(along));
    float3 light = 0;
    float thick = 0;
    if (l.what.y == SPARK || l.what.y == EMBER) {
        light = dust_glow(l, o, n, there, colour.rgb) * (1 - gone) * fog.a;
        if (l.ground.w > 0) q.look = LINK;
        // Steel with carbon in it bursts at the end: small bright rays to all sides.
        const float left = (1 - n.share) * o.life / 60;
        if (left < 0.05 && dust_chance(o.own, 16) < l.more[0].y) {
            const float u = 1 - left / 0.05;
            q.look = STAR; q.at = n.at; q.along = 0;
            q.wide = half(l.more[0].z * (0.4 + 0.6 * dust_chance(o.own, 17)) * (0.35 + 0.65 * u));
            q.turn = half(u);
            const float uneven = exp2((dust_chance(o.own, 13) + dust_chance(o.own, 14) + dust_chance(o.own, 15) - 1.5) * l.more[0].x);
            light = dust_heat(2300).rgb * l.hot.z * 0.55 * uneven * (1 - u * u) * colour.rgb * (1 - gone) * fog.a;
        }
    } else if (l.what.y == ARC || l.what.y == GLOW || l.what.y == TONGUE) {
        q.at = n.at; q.along = 0;
        if (l.what.y == TONGUE) {                            // it stands on its place and points along the y of that
            const float3 half_way = normalize(float3(l.rows[0].y, l.rows[1].y, l.rows[2].y)) * n.size * (0.7 + 0.5 * dust_chance(o.own, 25));
            q.at = n.at + half_way; q.along = packed_half3(half3(half_way));
        }
        if (l.what.y == ARC) {                               // from where it is to its place
            const float3 end = (n.at - float3(l.rows[0].w, l.rows[1].w, l.rows[2].w)) * 0.5;
            q.at = n.at - end; q.along = packed_half3(half3(end));
            q.wide = half(length(end) * 0.36);
        }
        const float beat = dust_chance(uint(n.age * 40) + o.own, 24);
        q.turn = half(floor(n.age * 28) + dust_chance(o.own, 25) * 60);
        light = colour.rgb * (l.hot.x > 0 ? dust_heat(mix(l.hot.x, l.hot.y, n.share)).rgb : float3(1)) * l.hot.z * there * (1 - l.hot.w * beat) * (1 - gone) * fog.a;
    } else {
        const DustLight all = { g, lamps, shadows, sun, views, compare, clamp, { soft, sharp, far, clamp }, around };
        if (l.what.y == FOLIAGE || l.what.y == PAPER || l.what.y == CARD) {
            // It turns over and over as it falls, and lies flat in the end. `along` is half its length, and `turn` how it is rolled around that.
            const float lies = s.a, t = lies > 0 ? min(n.age, lies) : n.age, flat_ = lies > 0 ? smoothstep(0.0, 0.25, n.age - lies) : 0;
            const float3 axis = dust_ball(o.own, 26), other = normalize(cross(axis, dust_ball(o.own, 28)));
            const float a_ = t * (2.2 + 3.2 * dust_chance(o.own, 11)) * (l.air.w + 0.2) + dust_chance(o.own, 12) * 7, r = t * (1.1 + 2.7 * dust_chance(o.own, 13)) * l.air.w;
            float3 e = other * cos(a_) + cross(axis, other) * sin(a_);
            const float b = dust_chance(o.own, 14) * 2 * M_PI_F;
            e = normalize(mix(e, float3(cos(b), 0.05, sin(b)), flat_));
            float3 x = normalize(cross(e, abs(e.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
            float3 up = cross(x, e);
            const float roll = mix(r, 0.0, flat_);
            up = up * cos(roll) - x * sin(roll);
            x = cross(e, up);
            q.at = n.at + float3(0, flat_ * 0.004, 0); q.along = packed_half3(half3(e * n.size * 0.5));
            q.turn = half(roll); q.wide = half(n.size * (l.what.y == FOLIAGE ? 0.34 : l.what.y == CARD ? 0.5 : 0.3));
            const float side = dot(up, away) > 0 ? 1 : -1;
            const float3 n_ = up * side;
            thick = there;
            float3 sum = 0, through = 0;
            for (uint k = 0; k < g.counts.x + g.counts.y; k++) {
                const Lamp m = lamps[k];
                float3 from = m.dir.xyz, c = m.color.rgb; float d = 0;
                if (k < g.counts.x) { if (m.extra.y >= 0) c *= dust_sun(all, n.at); }
                else { const float reach = lamp_reach(m, n.at, from, d); if (reach <= 0) continue; c *= reach * dust_lamp(all, m, from, d, n.at); }
                const float w = dot(n_, from);               // light falls through a leaf, and paper shines
                sum += c * (max(w, 0.0) + (l.what.y == FOLIAGE ? 0.0 : max(-w, 0.0) * 0.25)) / M_PI_F;
                // Mostly straight on, so before a low sun it glows. It is never quite flat, so some comes through from every side.
                if (l.what.y == FOLIAGE) through += c * smoothstep(0.2, -0.2, w) * (0.2 + 0.8 * max(-w, 0.0)) * (0.5 + 1.5 * pow(saturate(-dot(from, away)), 4.0)) / M_PI_F;
                if (l.what.y == PAPER) sum += c * pow(max(dot(normalize(from + away), n_), 0.0), 60.0) * 2.5;
            }
            float3 room = sky_color(g, around.sample(clamp, float2(0.75, 32.5 / 33), level(0)).rgb) * (0.7 + 0.3 * n_.y);
            if (g.field.x > 0) { const Arriving here = probe_light(g, all.probes, n.at, n_, n_, n_, false); room = mix(room, here.soft.rgb, here.soft.a); }
            light = ((sum + room) * colour.rgb + through * pow(max(colour.rgb, 0.0), 0.65)) * thick;
            light = mix(light, haze_color(g, -away) * thick, gone) * fog.a + fog.rgb * thick;
        } else if (l.what.y == PRINT) {                      // it sways a little. `hot`: it glows by itself, and how bright
            q.at = n.at; q.along = 0;
            q.turn = half(0.3 * sin(n.age * (1.1 + 1.3 * dust_chance(o.own, 11)) + dust_chance(o.own, 12) * 40));
            thick = there;
            light = l.hot.x > 0 ? colour.rgb * l.hot.z * thick : dust_lit(all, n.at, away, 0.3) * colour.rgb * thick;
            light = mix(light, haze_color(g, -away) * thick, gone) * fog.a + fog.rgb * thick;
        } else if (l.what.y == DROP || l.what.y == FLAKE || l.what.y == BUBBLE) {
            const bool drop = l.what.y == DROP;
            thick = colour.a * there;
            light = dust_lit(all, n.at, away, drop ? 0.55 : l.what.y == FLAKE ? 0.25 : 0.0) * colour.rgb * l.hot.z * thick;
            if (n.hit > 0) {
                const float u = n.hit / l.ground.w;
                q.along = 0; q.at = n.at;
                if (drop) { q.look = CROWN; q.turn = half(u); q.wide = half(l.more[0].z * (0.6 + 0.8 * dust_chance(o.own, 17))); q.at.y += q.wide * 0.55; light *= 4; }
                else { light *= 1 - u; thick *= 1 - u; }
            }
            if (l.what.y == BUBBLE) {
                q.at = n.at; q.along = packed_half3(half3(g.counts.x > 0 ? lamps[0].dir.xyz : normalize(float3(0.4, 0.8, 0.45))));
                q.turn = half(n.age);
                const float left = (1 - n.share) * o.life / 60;
                if (g.wet[0].w > 0) { if (n.at.y > g.wet[1].x) q.wide = 0; }        // air in water does not burst: it is gone when it gets to the surface
                else if (left < 0.09) { q.look = CROWN; q.along = 0; q.turn = half(1 - left / 0.09); q.wide *= 1.5; thick *= 0.4; }
            }
            light = mix(light, haze_color(g, -away) * thick, gone) * fog.a + fog.rgb * thick;
        } else {
        // A flat grain that turns: it flashes when it lies right.
        const float beat = n.age * (0.8 + 2.4 * dust_chance(o.own, 11)) + dust_chance(o.own, 12) * 40, flash = pow(abs(sin(beat)), 6.0);
        thick = colour.a * there;
        const float uneven = exp2((dust_chance(o.own, 13) + dust_chance(o.own, 14) + dust_chance(o.own, 15) - 1.5) * l.more[0].x);
        light = dust_lit(all, n.at, away, 0.8) * colour.rgb * l.hot.z * uneven * (0.35 + 1.6 * flash * l.hot.w) * thick;
        light = mix(light, haze_color(g, -away) * thick, gone) * fog.a + fog.rgb * thick;
        }
    }
    const float stands = dust_stands(g, l, o, n.size, in_picture.w);
    q.light = dust_pack(light * stands);
    q.thick = half(min(thick * stands, 1.0));
    seen[slot] = q;
}

// ---- drawing

constant float EDGE = 1.6;
struct DustThin {
    float4 at [[position]];
    float2 q;                                                // across and along, 1 at the edge. Along counts beyond that for the round ends
    float3 light [[flat]];
    float thick [[flat]];
    float ends [[flat]];                                     // how long it is, in widths; for STAR how wide a ray is, as a share
    float turn [[flat]];
    uint look [[flat]];
    float own [[flat]];
    float3 aside [[flat]];                                   // for a bubble: where the strongest light is, as the camera sees it
};
// Specks and streaks. None is narrower than a pixel or so: a finer one is drawn that wide and fainter, so that nothing twinkles that should not.
// `world` and `normal`: only of squares, for shaders of the project.
static DustThin dust_thin(uint k, DustSeen s, constant Globals &g, thread float3 &world, thread float3 &normal) {
    world = float3(s.at); normal = float3(0, 0, 1);
    const bool round_ = s.look == BUBBLE;
    const float3 along = round_ ? float3(0) : float3(half3(s.along));
    float4 a = g.clip * float4(float3(s.at) - along, 1), b = g.clip * float4(float3(s.at) + along, 1);
    DustThin o;
    o.at = float4(2, 2, 2, 1); o.q = 0; o.light = 0; o.thick = 0; o.ends = 0; o.look = s.look; o.own = float(s.own) / 65536; o.turn = float(s.turn);
    o.aside = round_ ? (g.view * float4(normalize(float3(half3(s.along))), 0)).xyz : float3(0);
    const float near = g.eye.w > 0 ? 0.02 : -1e9;
    if (s.look == PRINT) {                                   // it always looks at the camera
        const float2 c = float2(k & 2 ? 1 : -1, k & 1 ? 1 : -1);
        const float3 x0 = float3(g.view[0].x, g.view[1].x, g.view[2].x), y0 = float3(g.view[0].y, g.view[1].y, g.view[2].y);
        const float3 x = x0 * cos(o.turn) + y0 * sin(o.turn), y = y0 * cos(o.turn) - x0 * sin(o.turn);
        const float per = 0.5 * g.size.y / (g.unproject[1][1] * max(a.w, 0.02)), pixels = float(s.wide) * per, grows = max(1.0, 0.8 / max(pixels, 0.05));
        world = float3(s.at) + (x * c.x + y * c.y) * float(s.wide) * grows; normal = float3(g.view[0].z, g.view[1].z, g.view[2].z);
        o.at = g.clip * float4(world, 1);
        o.q = c; o.own = s.own & 31; o.light = dust_unpack(s.light) / (grows * grows); o.thick = float(s.thick) / (grows * grows);
        return o;
    }
    if (s.look == FOLIAGE || s.look == PAPER || s.look == CARD) {        // flat, and rolled around its length
        const float len = max(length(along), 1e-5);
        const float3 e = along / len, x0 = normalize(cross(e, abs(e.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0))), up0 = cross(x0, e);
        const float3 up = up0 * cos(o.turn) - x0 * sin(o.turn), x = cross(e, up);
        const float2 c = float2(k & 2 ? 1 : -1, k & 1 ? 1 : -1);
        const float per = 0.5 * g.size.y / (g.unproject[1][1] * max(a.w, 0.02)), pixels = float(s.wide) * per, grows = max(1.0, 0.8 / max(pixels, 0.05));
        // Right before a lens a leaf is out of focus: a soft edge, a few millimetres wide, and no veins. Paper stays sharp.
        const float soft = s.look == FOLIAGE ? max(1.0, min(per * 0.007, 40.0)) : 1.0, wider = 1.1 + min(0.5 * soft / max(pixels, 0.8), 1.0) * step(1.5, soft);
        world = float3(s.at) + (e * (c.y * len) + x * (c.x * float(s.wide))) * grows * wider; normal = up;
        o.at = g.clip * float4(world, 1);
        o.own = s.look == CARD ? float(s.own & 31) : o.own;
        o.q = c * wider; o.ends = pixels / soft; o.light = dust_unpack(s.light) / (grows * grows); o.thick = float(s.thick) / (grows * grows);
        return o;
    }
    if (a.w < near && b.w < near) return o;
    if (a.w < near) a = mix(a, b, (near - a.w) / (b.w - a.w)); else if (b.w < near) b = mix(b, a, (near - b.w) / (a.w - b.w));
    const float w = mix(a.w, b.w, 0.5), per = 0.5 * g.size.y / (g.unproject[1][1] * w);      // pixels of a metre
    float wide = float(s.wide) * per;
    const float2 pa = a.xy / a.w * g.size.xy * 0.5, pb = b.xy / b.w * g.size.xy * 0.5;
    float2 way = pb - pa;
    const float len = length(way);
    way = len > 1e-3 ? way / len : float2(0, 1);
    // An eye or a lens makes points that are near wider and fainter.
    const bool star = s.look == STAR;
    const float least = 0.75 * max(g.share.x, 0.6), blur = s.look == MOTE ? (g.wet[0].w > 0 ? min(per * 0.004, 28.0) : min(per * 0.0012, 14.0)) : 0, real = max(wide, 1e-4);
    wide = sqrt(wide * wide + least * least + blur * blur);
    const bool crown = s.look == CROWN;
    const float weaker = star || crown ? min(real * 0.3, 1.0) : s.look == ARC || s.look == TONGUE ? 1.0 : real * (len * 0.5 + real) / (wide * (len * 0.5 + wide));
    const bool end = k & 1;
    const float side = k & 2 ? 1 : -1;
    const float4 c = end ? b : a;
    // The picture fades out softly at the edge of the square, so it is made larger than the thing.
    const float2 p = (end ? pb : pa) + (float2(-way.y, way.x) * side + way * (end ? 1 : -1)) * wide * EDGE;
    o.at = float4(p / (g.size.xy * 0.5) * c.w, c.z, c.w);
    if (s.look == GLOW) { o.at.z = 0; o.turn = w; o.own = float(s.wide); }        // a ball of light, no disc: fs_dust_thin asks itself what stands in it
    if (crown) {                                             // its ring lies on the ground: narrower the flatter one looks, and not half hidden in it
        const float3 to = g.eye.xyz - float3(s.at) * g.eye.w, front = normalize(to);
        const float4 nearer = g.clip * float4(float3(s.at) + front * min(float(s.wide) * 2.0, length(to) * 0.5), 1);
        o.aside = max(abs(front.y), 0.12);
        o.at.z = nearer.z / nearer.w * c.w;
    }
    o.ends = star || crown ? least / wide : round_ ? g.view[1].z : len * 0.5 / wide;
    o.q = float2(side * EDGE, (end ? 1 : -1) * ((star || crown || round_ ? 0 : o.ends) + EDGE));
    o.light = dust_unpack(s.light) * weaker;
    o.thick = float(s.thick) * weaker;
    return o;
}

vertex DustThin vs_dust_thin(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const DustSeen *seen [[buffer(1)]]) {
    float3 world, normal;
    DustSeen s = seen[n];
    s.look &= 31;                                            // while a shader is still being compiled
    return dust_thin(k, s, g, world, normal);
}

struct DustOut { float4 light [[color(0)]]; };
// Most of the small ones are plain specks and streaks, often tens of thousands. These have a way of their own that knows nothing else, see fs_dust_plain.
static bool dust_plain(uint look) { return look <= MOTE || look == DROP || look == LINK; }
vertex DustThin vs_dust_rest(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const DustSeen *seen [[buffer(1)]]) {
    if (dust_plain(seen[n].look & 31)) { DustThin o = {}; o.at = float4(2, 2, 2, 1); return o; }
    float3 world, normal;
    return dust_thin(k, seen[n], g, world, normal);
}
struct DustPlain { float4 at [[position]]; float2 q; half3 light [[flat]]; half3 thick [[flat]]; };         // thick: how much it hides; how long, below 0 for a piece of a trail; how much fainter its tail is
vertex DustPlain vs_dust_plain(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const DustSeen *seen [[buffer(1)]]) {
    const uint look = seen[n].look & 31;
    if (!dust_plain(look)) return { float4(2, 2, 2, 1), 0, 0, 0 };
    DustSeen s = seen[n];
    s.look = look;
    float3 world, normal;
    const DustThin o = dust_thin(k, s, g, world, normal);
    return { o.at, o.q, half3(o.light), half3(half(o.thick), half(look == LINK ? -max(o.ends, 1e-3) : o.ends), look == SPARK ? half(saturate(o.ends * 0.5)) : 0.0h) };
}
// Lays light over the picture, which holds light / (1 + the brightest of the three). `thick`: how much of what is behind is lost. The fourth number is 1 for
// everything else and says to fs_settle how much the past counts there: where they fly the picture before was another one.
static DustOut dust_over(float4 was, float3 light, float thick) {
    const float3 behind = was.rgb / max(1 - max3(was.rgb), 0.002);
    const float3 c = min(behind * (1 - thick) + light, 500.0);
    const float changed = max(saturate(max3(light) / max(max3(c), 1e-3) * 1.6), saturate(max3(abs(c - behind)) / max(max3(max(c, behind)), 1e-3) * 5));
    return { float4(c / (1 + max3(c)), was.a * (1 - changed)) };
}

// How far a flash lies to the side of its straight way, `s` along it: bends that have bends.
static float dust_bend(float s, float seed) {
    float sum = 0, size = 0.55, wide = 2.3;
    for (int k = 0; k < 5; k++) {
        const float x = s * wide + seed * 7.3 + float(k) * 19.7, f = floor(x);
        const uint n = uint(int(f) + 40000);
        sum += size * (mix(dust_chance(n, 60 + k), dust_chance(n + 1, 60 + k), x - f) * 2 - 1);
        size *= 0.52; wide *= 2.2;
    }
    return sum;
}

static float dust_deep(constant Globals &g, float z) { return z >= 1 && g.eye.w > 0 ? 1e6 : -(g.unproject * float4(0, 0, z, 1)).z / (g.unproject * float4(0, 0, z, 1)).w; }

fragment DustOut fs_dust_thin(DustThin i [[stage_in]], float4 was [[color(0)]], constant Globals &g [[buffer(0)]], depth2d<float> near [[texture(0)]],
                               texture2d_array<float> prints [[texture(1)]], sampler smooth [[sampler(1)]]) {
    float much = 0;
    if (i.look == PRINT || i.look == CARD) {                 // a picture of the project
        // Without one it waits for a shader of the project: a soft disc until that is compiled.
        const float4 c = i.own > 30.5 ? float4(1, 1, 1, smoothstep(1.0, 0.6, length(i.q))) : prints.sample(smooth, i.q * float2(0.5, -0.5) + 0.5, uint(i.own + 0.5));
        much = any(abs(i.q) > 1) ? 0 : c.a;
        i.light *= c.rgb;
    } else if (i.look == STAR) {
        const float r = length(i.q);
        for (uint k = 0; k < 7; k++) {                       // rays that fly apart: each begins later and reaches as far as it likes
            const uint own = uint(i.own * 65536);
            const float a = dust_chance(own, k) * 2 * M_PI_F, long_ = dust_chance(own, k + 7), end = 0.12 + 0.88 * long_ * long_;
            const float2 d = float2(cos(a), sin(a));
            const float along = clamp(dot(i.q, d), end * i.turn * 0.75, end);
            const float2 off = (i.q - d * along) / i.ends;
            much += exp(-1.5 * dot(off, off)) * (1.2 - along);
        }
        much += 0.5 * exp(-r * r * 30) * (1 - i.turn);
        much *= saturate((EDGE - r) * 4);
    } else if (i.look == CROWN) {                            // drops that jump up from where one fell, and a ring that runs outwards
        const float u = i.turn, thin = max(i.ends * 0.85, 0.05), flat_ = i.aside.x;
        for (uint k = 0; k < 6; k++) {
            const uint own = uint(i.own * 65536);
            const float a = (float(k) + dust_chance(own, k)) * M_PI_F / 3, high = 0.6 + 0.9 * dust_chance(own, k + 7);
            const float2 off = (i.q - float2(cos(a) * (0.12 + 0.85 * u), -0.6 + 0.85 * flat_ * sin(a) * u + 4 * high * u * (1 - u) * sqrt(1 - flat_ * flat_))) / thin;
            much += exp(-1.5 * dot(off, off));
        }
        const float2 ring = (i.q + float2(0, 0.6)) * float2(1, 1 / flat_);
        const float d = (length(ring) - (0.15 + u)) / max(thin * 1.6 / mix(flat_, 1.0, abs(ring.x) / max(length(ring), 1e-3)), 0.08);
        much = (much + 0.45 * exp(-d * d)) * (1 - u) * 0.9;
    } else if (i.look == FOLIAGE) {
        const float y = i.q.y, half_ = pow(max(1 - y * y, 0.0), 0.75) * (0.92 - 0.25 * y) - max(abs(y) - 1, 0.0) * 1.2, x = abs(i.q.x), aa = 1 / max(i.ends, 0.8);
        const float stem = saturate((0.05 - x) / aa + 0.5) * step(y, -0.8) * step(-1.1, y);
        much = max(saturate((half_ - x) / aa + 0.5), stem);
        const float vein = exp(-x * x * 900) + 0.5 * exp(-pow((fract(y * 3.2 - x * 1.9) - 0.5) * 7, 2.0)) * step(0.04, x);
        i.light *= (1 - 0.3 * vein * saturate(i.ends * 0.12)) * (0.85 + 0.3 * dust_chance(uint(i.own * 65536), 40));
    } else if (i.look == PAPER) {
        const float2 left = (1 - abs(i.q)) * float2(1, 1.7) * max(i.ends, 0.8);
        much = saturate(left.x + 0.5) * saturate(left.y + 0.5);
    } else if (i.look == FLAKE) {                            // some grains of ice that hang together
        const float r = length(i.q), a = atan2(i.q.y, i.q.x) + i.turn;
        const float rim = 0.72 + 0.16 * cos(a * 3 + i.own * 40) + 0.12 * cos(a * 7 - i.own * 90);
        much = smoothstep(rim + 0.28, rim - 0.28, r) * (0.75 + 0.25 * smoothstep(0.0, 0.6, r));
    } else if (i.look == GLOW) {
        const float r = length(i.q) / EDGE, all_ = saturate(1 - r * r);
        const float ball = i.own * sqrt(all_) + 1e-3, wall = dust_deep(g, near.read(uint2(i.at.xy)));
        much = all_ * all_ * all_ * all_ * 0.0012 / pow(r * r + 0.0065, 1.5) * saturate((wall - i.turn + ball) / (2 * ball));        // as light spreads in an eye: no rim anywhere
    } else if (i.look == ARC) {
        const float s = i.q.y / max(i.ends, 1e-3), still = saturate(1 - s * s);
        const float x = i.q.x / 0.9, at = dust_bend(s, i.turn) * (0.25 + still) * 0.75 * smoothstep(1.0, 0.75, abs(s)), slope = (dust_bend(s + 0.02, i.turn) - dust_bend(s - 0.02, i.turn)) * 25 / max(i.ends, 1.0);
        float d = abs(x - at) / sqrt(1 + slope * slope), far2 = 9;
        for (int k = -5; k <= 5; k++) {
            const float u = clamp(s + float(k) * 0.05, -1.0, 1.0), y = (u - s) * i.ends / 0.9, off = x - dust_bend(u, i.turn) * (0.25 + saturate(1 - u * u)) * 0.75 * smoothstep(1.0, 0.75, abs(u));
            far2 = min(far2, off * off + y * y);
        }
        much = abs(s) < 1 ? exp(-d * d * 2600) * 3 : 0;
        const float halo = max(0.0022 / (far2 + 0.004) - 0.0055, 0.0);        // round about it, also at its ends, and gone before the square ends
        // Two that leave it and die on the way.
        for (int k = 0; k < 2; k++) {
            const float from = dust_chance(uint(i.turn * 7) + uint(k), 50) * 1.2 - 0.8, u = (s - from) / 0.7;
            if (u < 0 || u > 1) continue;
            const float to = dust_bend(from, i.turn) * (0.25 + saturate(1 - from * from)) * 0.75 + u * (k ? 0.75 : -0.75) + dust_bend(s * 1.7, i.turn + 5.0 + float(k)) * u * 0.5;
            const float e = abs(x - to);
            much += exp(-e * e * 5200) * 1.6 * (1 - u);
        }
        much = much * saturate((1 - abs(i.q.x) / EDGE) * 2.2) * smoothstep(1.0, 0.9, abs(s)) + halo;
        i.light = mix(i.light, float3(max3(i.light)), saturate(exp(-d * d * 2600) * 0.8));
    } else if (i.look == TONGUE) {
        // Gas that burns before a gun, for a few pictures: torn tongues out of one foot. From the side they lie one beside the other, from behind they make a star.
        const uint own = uint(i.own * 65536);
        const float2 foot = float2(0, -i.ends);
        for (uint k = 0; k < 9; k++) {
            const float a = (float(k) + dust_chance(own, k)) * M_PI_F * 0.25, far_ = dust_chance(own, k + 9), to = k == 8 ? 0.12 : 0.35 + 0.65 * far_;
            const float2 way = float2(cos(a), sin(a)) * to + float2(0, 2 * i.ends * (k == 8 ? 1.0 : 0.2 + 0.55 * dust_chance(own, k + 18)));
            const float long_ = max(length(way), 1e-3), h = saturate(dot(i.q - foot, way) / (long_ * long_));
            float2 off = i.q - foot - way * h;
            off += float2(-way.y, way.x) / long_ * 0.05 * h * sin(h * 9 + far_ * 40) * min(long_, 1.5);        // none of them is straight
            const float wide = (k == 8 ? 0.36 : 0.23) * pow(h + 0.05, 0.4) * (1.03 - h);
            much += exp(-dot(off, off) / (wide * wide)) * (1.3 - h) * (k == 8 ? 1.0 : 0.65);
        }
        much *= saturate((EDGE - abs(i.q.x)) * 3) * saturate((EDGE + i.ends - abs(i.q.y)) * 3);
        i.light *= mix(float3(1, 0.34, 0.07), float3(1, 0.86, 0.62), smoothstep(0.1, 1.1, much));        // white where it is thick, orange where it tears
    } else if (i.look == BUBBLE && g.wet[0].w > 0) {
        // Air in water. It rises flat and wobbles. Light that comes in farther out than three quarters of its radius is thrown back whole, so there it is a mirror, and its middle is clear.
        const float own = float(i.own) * 40, beat = i.turn * (9 + 4 * fract(own)) + own;
        float2 q = i.q * float2(1 - 0.10 * sin(beat), 1.28 + 0.14 * sin(beat));
        q.y += 0.10 * sin(q.x * 3.2 + beat * 0.7); q.x += 0.08 * sin(q.y * 3.0 - beat * 1.3);
        const float r = length(q), aa = max(fwidth(r), 1e-3), inside_ = saturate((1 - r) / aa + 0.5);
        if (inside_ <= 0 || near.read(uint2(i.at.xy)) < i.at.z) discard_fragment();
        const float3 n = float3(q, sqrt(max(1 - r * r, 0.0))), m = 2 * n.z * n - float3(0, 0, 1);
        const float high = m.y * sqrt(max(1 - i.ends * i.ends, 0.0)) + m.z * i.ends, mirror = 0.04 + 0.96 * smoothstep(0.66, 0.80, r) * (1 - 0.35 * smoothstep(0.93, 1.0, r));
        // It mirrors the bright surface above it, and the dark water everywhere else. Of the sky one sees only a round window there.
        const float sky = 0.10 + 0.30 * smoothstep(-0.4, 0.6, high) + 1.7 * smoothstep(0.50, 0.78, high);
        const float flash = pow(max(dot(m, i.aside), 0.0), 60.0) * 7 + pow(max(dot(float3(-m.xy, m.z), i.aside), 0.0), 24.0) * 0.5;
        return dust_over(was, i.light * (mirror * sky * 1.6 + flash) * inside_, saturate(i.thick * mirror * 0.75) * inside_);
    } else if (i.look == BUBBLE) {
        const float r2 = dot(i.q, i.q);
        if (r2 > 1.0) discard_fragment();
        const float3 n = float3(i.q.x, i.q.y, sqrt(1 - r2)), back = float3(-n.xy, n.z);
        const float rim = pow(1 - n.z, 2.6), up = n.y * sqrt(max(1 - i.ends * i.ends, 0.0)) + n.z * i.ends;
        // A skin of soap: thick below, thin above, with streams in it. How thick it is makes its colour.
        const float runs = sin(i.q.x * 5 + i.turn * 0.9 + 2 * sin(i.q.y * 4 - i.turn * 0.6)) * 0.5 + sin(i.q.y * 9 + i.q.x * 3 + i.turn * 0.7) * 0.25;
        const float skin = (420 - 190 * up + 60 * runs) * 1.33 * (0.55 + 0.45 * n.z);
        const float3 film = 0.5 - 0.5 * cos(4 * M_PI_F * skin / float3(620, 540, 455));
        // What it mirrors: the sky above and the dark ground below, once from the front and once, turned over, from inside of its back.
        const float3 m = 2 * n.z * n - float3(0, 0, 1), m2 = 2 * back.z * back - float3(0, 0, 1);
        const float sky = 0.35 + 0.65 * smoothstep(-0.15, 0.35, m.y) + 0.35 * smoothstep(-0.1, 0.3, m2.y);
        const float flash = pow(max(dot(m, i.aside), 0.0), 420.0) * 40 + pow(max(dot(m2, i.aside), 0.0), 160.0) * 7;
        const float edge = saturate((1 - sqrt(r2)) * 14);
        if (near.read(uint2(i.at.xy)) < i.at.z) discard_fragment();
        return dust_over(was, i.light * (film * (0.16 + 2.6 * rim) * sky * 1.7 + flash) * edge, saturate(i.thick * (0.05 + 0.75 * rim)) * edge);
    } else if (i.look == LINK) {                             // where two pieces meet, both halves together are as bright as either
        much = exp(-1.8 * i.q.x * i.q.x) * (smoothstep(-0.9, 0.9, i.q.y + i.ends) - smoothstep(-0.9, 0.9, i.q.y - i.ends));
    } else {
        const float past = max(abs(i.q.y) - i.ends, 0.0), r2 = i.q.x * i.q.x + past * past;
        much = (exp(-1.8 * r2) - 0.00998) * 1.01;            // reaches 0 at the edge
    }
    if (much <= (i.look == GLOW ? 1e-5 : 0.002) || near.read(uint2(i.at.xy)) < i.at.z) discard_fragment();
    if (i.look == SPARK) {                                   // the head is where it is now, the tail where it was
        const float u = saturate((i.q.y / (i.ends + 0.7)) * 0.5 + 0.5);
        much *= mix(1.0, u * u * 1.9, saturate(i.ends * 0.5));
    }
    return dust_over(was, i.light * much, saturate(i.thick * much));
}

fragment DustOut fs_dust_plain(DustPlain i [[stage_in]], float4 was [[color(0)]], depth2d<float> near [[texture(0)]]) {
    const float ends = i.thick.y;
    float much;
    if (ends < 0) much = exp(-1.8 * i.q.x * i.q.x) * (smoothstep(-0.9, 0.9, i.q.y - ends) - smoothstep(-0.9, 0.9, i.q.y + ends));        // where two pieces meet, both halves together are as bright as either
    else {
        const float past = max(abs(i.q.y) - ends, 0.0);
        much = (exp(-1.8 * (i.q.x * i.q.x + past * past)) - 0.00998) * 1.01;        // reaches 0 at the edge
        const float u = saturate((i.q.y / (ends + 0.7)) * 0.5 + 0.5);               // the head is where it is now, the tail where it was
        much *= mix(1.0, u * u * 1.9, float(i.thick.z));
    }
    if (much <= 0.002 || near.read(uint2(i.at.xy)) < i.at.z) discard_fragment();
    return dust_over(was, float3(i.light) * much, saturate(float(i.thick.x) * much));
}

// ---------------------------------------------------------------- smoke and fire
// Both are pictures of a small fluid simulation, see dust_bake: a puff that swells and tears, seen from its birth to its end, and a flame that burns on and on. For the
// puffs that simulation also worked out how much light gets through from each of six sides, so any light can fall on them, and for both where each bit goes until the
// next picture, so that they flow from one to the next.

struct DustPuff {
    packed_float3 at; float wide;                            // its middle, and half its width in metres
    packed_float3 right; float high;                         // how its picture lies in the world, and half its height
    packed_float3 up; float frame;                           // which picture, with a part of the next
    uint light[6];                                           // from its right, its left, above, below, from the camera's side, from behind
    uint sun, shade;                                         // the light of the sun, and how much of that reaches its four corners
    packed_half3 to_sun; half thick;                         // where the sun is, as the picture lies. thick: as many times as thick as it was made
    uint colour, fog, glow;                                  // fog: what lies in front of it, already times its light. glow: what it gives itself where it is deep
    half left, bright;                                       // how much gets through that; how bright a flame is
    ushort sheet, own;
};
struct DustSum { uint thick, flames; };

constant float PUFF_FRAMES = 36, FLAME_FRAMES = 64;

kernel void dust_puff(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant Globals &g [[buffer(0)]], constant DustAll &a [[buffer(1)]],
                      device const DustLayer *layers [[buffer(2)]], device const uint2 *chunks [[buffer(3)]], device const DustSpeck *specks [[buffer(4)]], device const uint4 *tally [[buffer(5)]],
                      device const uint *sums [[buffer(6)]], device DustPuff *puffs [[buffer(7)]], device atomic_uint *args [[buffer(8)]]) {
    if (at >= a.borders[SOLID]) return;
    const uint4 t = tally[at];
    const uint half_ = k >> 5, bit = k & 31;
    if (!((half_ ? t.y : t.x) >> bit & 1)) return;
    const uint slot = sums[at / DUST_BLOCK] + t.z + (half_ ? popcount(t.x) + popcount(t.y & ((1u << bit) - 1)) : popcount(t.x & ((1u << bit) - 1)));
    device const DustLayer &l = layers[chunks[at].x];
    const DustOne o = dust_one(l, chunks[at].y + k);
    const DustSpeck s = specks[l.what.w + chunks[at].y + k];
    const DustNow n = dust_now(l, o, s);
    const float there = dust_there(l, n.share), wide = n.size * 0.5;
    const float3 to = g.eye.xyz - n.at * g.eye.w, front = normalize(to), r0 = float3(g.view[0].x, g.view[1].x, g.view[2].x);
    DustPuff q;
    q.own = ushort(o.own >> 16);
    float3 right, up;
    if (l.what.y == FLAME) {
        // It stands upright and turns to the camera; from above one looks into it.
        const float3 lean = l.wind.xyz * 0.22 - l.way.xyz * 0.16;
        up = normalize(float3(0, 1, 0) + lean / max(1.0, length(lean)));
        const float3 out = l.start.x == 7 ? float3(s.way) : float3(0);
        if (out.y < 0) {
            // Below something it runs along until it is free: upright it would be inside.
            const float3 rises = float3(0, 1, 0) - out * out.y;
            up = normalize(mix(up, length(rises) > 0.1 ? normalize(rises) : normalize(cross(out, dust_ball(o.own, 31))), saturate(-out.y * 3) * 0.95));
        }
        up = normalize(up - front * dot(up, front) * 0.75);
        right = normalize(cross(up, front));
        const float size = mix(0.55, 1.0, smoothstep(0.0, 1.0, there));
        q.wide = wide * mix(0.8, 1.0, size); q.high = wide * 2 * size * (0.8 + 0.4 * dust_chance(o.own, 21));
        q.at = n.at + up * q.high * 0.9;
        // On the surface of something round, half of it would be inside.
        if (l.start.x == 7) q.at += front * q.wide * 0.5 + out * q.wide * 0.35;
        if (dust_chance(o.own, 20) < 0.5) right = -right;
        // Small flames are quicker.
        const float pace = 24 * clamp(sqrt(0.55 / max(wide * 2, 0.02)), 0.75, 1.8);
        q.frame = fmod(dust_chance(o.own, 19) * FLAME_FRAMES + n.age * pace, FLAME_FRAMES);
        q.thick = half(smoothstep(0.0, 1.0, there));
        q.sheet = l.start.x == 7 ? 1 : 0;                    // 1: licks out of a surface
    } else {
        const float turn = dust_chance(o.own, 8) * 2 * M_PI_F + (dust_chance(o.own, 9) * 2 - 1) * l.air.w * n.age, c = cos(turn), i = sin(turn);
        const float3 r = normalize(r0 - front * dot(r0, front)), u = cross(front, r);
        right = r * c + u * i; up = u * c - r * i;
        if (dust_chance(o.own, 20) < 0.5) right = -right;
        q.at = n.at; q.wide = wide; q.high = wide;
        q.frame = min(mix(dust_chance(o.own, 19) * 5, PUFF_FRAMES - 1, n.share), PUFF_FRAMES - 1.001);
        q.thick = half(mix(l.young.w, l.old.w, n.share) * there);
        q.sheet = ushort(1 + (o.own & 1));
    }
    q.right = right; q.up = up;
    q.colour = dust_pack(mix(l.young, l.old, n.share).rgb);
    const float beat = n.age * (5 + 6 * dust_chance(o.own, 11)) + dust_chance(o.own, 12) * 40;
    q.bright = half(l.hot.z * (1 - l.hot.w * (0.5 + 0.5 * sin(beat) * sin(beat * 0.61 + 1.3))));
    q.glow = 0;
    if (l.what.y == PUFF && l.more[1].z > 0) {                   // burning gas: it cools from outside, and what is hot is not yet smoke
        const float cool = saturate(n.share / l.more[1].z);
        const float4 heat = l.hot.x > 0 ? dust_heat(mix(l.hot.x, l.hot.y, cool)) : float4(1);
        q.glow = dust_pack(l.hot.x > 0 ? heat.rgb * heat.w * l.hot.z * (1 - cool) : l.young.rgb * l.hot.z * there);
        q.bright = half(l.hot.x > 0 ? 1 - cool : 1);
    }
    for (int j = 0; j < 6; j++) q.light[j] = 0;
    q.sun = 0; q.shade = 0; q.to_sun = 0; q.fog = 0; q.left = 1;
    puffs[slot] = q;
    if (l.what.y != PUFF) return;
    float2 lo = 1, hi = -1;
    for (int j = 0; j < 4; j++) {
        const float4 c = g.clip * float4(q.at + right * (j & 1 ? wide : -wide) + up * (j & 2 ? wide : -wide), 1);
        if (c.w < 0.05) { lo = -1; hi = 1; break; }          // around the camera
        lo = min(lo, c.xy / c.w); hi = max(hi, c.xy / c.w);
    }
    const float2 seen = max(min(hi, 1.0) - max(lo, -1.0), 0.0) * 0.5;
    atomic_fetch_add_explicit(args + CLASSES * 4, uint(seen.x * seen.y * 1024), memory_order_relaxed);
}

// Light that gets through so much smoke. What has been thrown about many times reaches deeper.
static float dust_arrives(float tau) { return 0.4 * exp(-tau) + 0.6 / (1 + 0.3 * tau); }
static float4 dust_arrives(float4 tau) { return 0.4 * exp(-tau) + 0.6 / (1 + 0.3 * tau); }

// The order from back to front, and the light. Each one looks at all others: they are few, and so the smoke in front of the sun shades that behind it.
kernel void dust_shade(uint i [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], constant DustAll &a [[buffer(1)]], constant AirAll &air [[buffer(2)]],
                       device const DustArgs *args [[buffer(3)]], constant Lamp *lamps [[buffer(4)]], constant Shadow *shadows [[buffer(5)]], device DustPuff *puffs [[buffer(6)]], device uint *order [[buffer(7)]],
                       depth2d_array<float> sun [[texture(0)]], depth2d_array<float> views [[texture(1)]], texture2d<float> soft [[texture(2)]], texture2d<float> sharp [[texture(3)]],
                       texture2d<float> far [[texture(4)]], texture2d<float> around [[texture(5)]], texture3d<float> air_sum [[texture(6)]], texture3d<float> air_suns [[texture(7)]],
                       sampler compare [[sampler(0)]], sampler clamp [[sampler(2)]]) {
    const uint thick = args[THICK].copies, all_n = thick + args[FLAMES].copies;
    if (i >= all_n) return;
    const DustPuff q = puffs[i];
    const float3 p = q.at, to = g.eye.xyz - p * g.eye.w, front = normalize(to), ahead = -float3(g.view[0].z, g.view[1].z, g.view[2].z);
    const float deep = dot(p, ahead), away = g.eye.w > 0 ? length(to) : 1e6;
    const bool flame = i >= thick;
    const float3 sun_at = g.sun_dir.xyz;

    uint before = 0;
    float4 sunny = 0;                                        // at its four corners
    float above = 0, under = 0, seen = 0;                    // smoke over it, below it, and in front of a flame
    const float3 across = float3(q.right) * q.wide * 0.55, along = float3(q.up) * q.wide * 0.55;
    const float4 cs = dot(across, sun_at) * float4(-1, 1, -1, 1) + dot(along, sun_at) * float4(-1, -1, 1, 1);
    for (uint j = 0; j < thick; j++) {
        const float3 d = float3(puffs[j].at) - p;
        const float far_ = dot(float3(puffs[j].at), ahead), r = puffs[j].wide * 0.75, part = 1 / (r * r), d2 = dot(d, d);
        if (!flame) before += far_ > deep || (far_ == deep && j < i);
        if (j == i) continue;
        const float tau = float(puffs[j].thick) * (4.2 - 2.4 * puffs[j].frame / PUFF_FRAMES);
        if (flame) { const float x = dot(d, front); seen += tau * exp(-(d2 - x * x) * part) * saturate(x / r) * step(x, away); continue; }
        const float x = dot(d, sun_at), y = d.y;
        // From each corner: how far to it, and how far past it the sun's ray goes.
        const float4 dx = x - cs, dd = d2 + dot(across, across) + dot(along, along) - 2 * (dot(d, across) * float4(-1, 1, -1, 1) + dot(d, along) * float4(-1, -1, 1, 1));
        sunny += tau * exp(-max(dd - dx * dx, 0.0) * part) * saturate(0.5 + 0.5 * dx / r);
        const float upright = tau * exp(-(d2 - y * y) * part), over = saturate(0.5 + 0.5 * y / r);
        above += upright * over; under += upright * (1 - over);
    }
    if (flame) for (uint j = thick; j < all_n; j++) { const float far_ = dot(float3(puffs[j].at), ahead); before += far_ > deep || (far_ == deep && j < i); }
    order[(flame ? thick : 0) + before] = i;

    device DustPuff &out = puffs[i];
    const float gone = fogged(g, -front, away);
    const float4 in_picture = g.clip * float4(p, 1);
    const float2 uv = saturate(in_picture.xy / max(in_picture.w, 0.02) * float2(0.5, -0.5) + 0.5);
    const float4 fog = air_front(g, air, shadows, sun, air_sum, air_suns, uv, max(-(g.view * float4(p, 1)).z, 0.02), float(q.own) / 65536);
    out.left = half(fog.a * (1 - gone));
    out.fog = dust_pack(fog.rgb + haze_color(g, -front) * gone * fog.a);
    if (flame) { out.bright = q.bright * half(exp(-0.8 * seen)); return; }

    const DustLight t = { g, lamps, shadows, sun, views, compare, clamp, { soft, sharp, far, clamp }, around };
    const float3 sides[6] = { q.right, -float3(q.right), q.up, -float3(q.up), front, -front };
    float3 light[6];
    // Many lie in each other where they are born, so each one counts for a part of what it is.
    const float open = dust_arrives(0.22 * above);
    const float3 sky = sky_color(g, around.sample(clamp, float2(0.75, 32.5 / 33), level(0)).rgb) * 0.7;
    for (int k = 0; k < 6; k++) {
        light[k] = sky * (0.75 + 0.35 * sides[k].y);
        if (g.field.x > 0) { const Arriving here = probe_light(g, t.probes, p, sides[k], sides[k], sides[k], false); light[k] = mix(light[k], here.soft.rgb, here.soft.a); }
        light[k] *= mix(1.0, open, saturate(0.6 + 0.4 * sides[k].y));
    }
    for (uint k = 0; k < g.counts.x + g.counts.y; k++) {
        const Lamp l = lamps[k];
        float3 from; float3 c;
        if (k < g.counts.x) {
            from = l.dir.xyz; c = l.color.rgb * mix(1.0, dust_ahead(dot(from, -front), 0.6), 0.5);
            if (l.extra.y >= 0) {                            // the sun, whose shadows go through it
                out.sun = dust_pack(c);
                out.to_sun = packed_half3(half3(float3(dot(from, sides[0]), dot(from, sides[2]), dot(from, front))));
                float4 parts;
                for (int j = 0; j < 4; j++) parts[j] = dust_sun(t, p + (float3(q.right) * (j & 1 ? 0.5 : -0.5) + float3(q.up) * (j & 2 ? 0.5 : -0.5)) * q.wide);
                out.shade = pack_float_to_unorm4x8(parts * dust_arrives(0.5 * sunny));
                continue;
            }
        } else {
            float d;
            const float reach = lamp_reach(l, p, from, d);
            if (reach <= 0) continue;
            c = l.color.rgb * reach * dust_lamp(t, l, from, d, p) * mix(1.0, dust_ahead(dot(from, -front), 0.6), 0.8);
            // Smoke over a fire takes its light from the smoke above that: below it glows, and further up it is dark.
            c *= dust_arrives(0.6 * from.y * from.y * (from.y < 0 ? under : above));
            c *= d * d / (d * d + q.wide * q.wide);   // it is no point: a lamp in its middle does not burn a hole into it
        }
        for (int j = 0; j < 6; j++) { const float w = max(dot(from, sides[j]), 0.0); light[j] += c * w * w; }
    }
    for (int k = 0; k < 6; k++) out.light[k] = dust_pack(light[k]);
}

struct DustSheet { float4 at [[position]]; float2 uv; float deep [[flat]]; uint n [[flat]]; };
static DustSheet dust_sheet(uint k, uint n, constant Globals &g, device const DustPuff *puffs, device const uint *order) {
    DustSheet o;
    o.n = order[n];
    device const DustPuff &q = puffs[o.n];
    const float2 c = float2(k & 1 ? 1 : -1, k & 2 ? 1 : -1);
    const float3 p = float3(q.at) + float3(q.right) * (c.x * q.wide) + float3(q.up) * (c.y * q.high);
    o.at = g.clip * float4(p, 1);
    o.uv = c * float2(0.5, -0.5) + 0.5;
    o.deep = -(g.view * float4(float3(q.at), 1)).z;
    return o;
}

vertex DustSheet vs_dust_sheet(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const DustPuff *puffs [[buffer(1)]], device const uint *order [[buffer(2)]]) { return dust_sheet(k, n, g, puffs, order); }

// How large smoke is drawn: half the size each way, and smaller when a lot of it fills the picture, as around a camera that stands in it. Then each puff is so large that
// nothing more is in it anyway. `filled`: how often all puffs together would cover the picture, in 1024ths, see dust_puff.
constant float DUST_FILL = 1.3e6;
static float dust_half(constant Globals &g, uint filled) { return clamp(sqrt(DUST_FILL / max(float(filled) / 1024 * g.size.x * g.size.y, 1.0)), 0.1, 0.5); }
struct DustSmoke { float4 at [[position]]; float2 uv; float deep [[flat]]; uint n [[flat]]; float half_ [[flat]]; };
struct DustSmokeOut { float4 at [[position]]; float2 uv; float deep [[flat]]; uint n [[flat]]; float half_ [[flat]]; float rim [[clip_distance]] [2]; };
vertex DustSmokeOut vs_dust_smoke(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const DustPuff *puffs [[buffer(1)]], device const uint *order [[buffer(2)]], device const uint *args [[buffer(3)]]) {
    const DustSheet s = dust_sheet(k, n, g, puffs, order);
    DustSmokeOut o;
    o.uv = s.uv; o.deep = s.deep; o.n = s.n;
    o.half_ = dust_half(g, args[CLASSES * 4]);
    // Into the corner at the top left of its picture.
    const float2 part = g.size.xy * o.half_ / float2((uint2(g.size.xy) + 1) / 2);
    o.at = float4((s.at.x + s.at.w) * part.x - s.at.w, s.at.w - (s.at.w - s.at.y) * part.y, s.at.zw);
    o.rim[0] = s.at.w - s.at.x; o.rim[1] = s.at.w + s.at.y;
    return o;
}

constexpr sampler DUST_SHEETS(filter::linear, mip_filter::linear, address::clamp_to_edge, max_anisotropy(1));
// Movement as pack.c wrote it: from -1/8 to 1/8 of a frame per picture, finer near none.
static float2 dust_moved(float2 v) { v = v * 2 - 1; v = select(v, float2(0), abs(v) < 0.02); return sign(v) * v * v * 0.125; }
// Where in the whole sheet a place of one frame is.
static float2 dust_cell(uint f, float2 uv, uint across, float2 frames, float2 rim) { return (float2(f % across, f / across) + clamp(uv, rim, 1 - rim)) / frames; }
// Smoke: what it sends on, and how much of what is behind is lost.
fragment float4 fs_dust_thick(DustSmoke i [[stage_in]], constant Globals &g [[buffer(0)]], device const DustPuff *puffs [[buffer(1)]], depth2d<float> near [[texture(0)]], texture2d_array<float> sheets [[texture(1)]]) {
    const DustPuff q = puffs[i.n];
    // As a ball: only the part of it between the camera and what stands there counts.
    const float2 r = i.uv * 2 - 1;
    const float r2 = dot(r, r), half_ = q.wide * 0.8 * sqrt(max(1 - r2 * 0.8, 0.08));
    const float wall = dust_deep(g, near.read(min(uint2(floor(i.at.xy) / i.half_), uint2(g.size.xy) - 1)));
    const float part = (min(wall, i.deep + half_) - max(0.05, i.deep - half_)) / (2 * half_);
    if (part <= 0) discard_fragment();
    const uint f = uint(q.frame), next = min(f + 1, uint(PUFF_FRAMES) - 1), sheet = (uint(q.sheet) - 1) * 2;
    const float t = q.frame - float(f);
    const float2 frames = 6, rim = 1.5 / 128;
    const float2 a = dust_cell(f, i.uv, 6, frames, rim), b = dust_cell(next, i.uv, 6, frames, rim);
    const float2 ma = dust_moved(sheets.sample(DUST_SHEETS, a, sheet + 1).zw), mb = dust_moved(sheets.sample(DUST_SHEETS, b, sheet + 1).zw);
    const float2 ua = dust_cell(f, i.uv - ma * t, 6, frames, rim), ub = dust_cell(next, i.uv + mb * (1 - t), 6, frames, rim);
    const float4 one = mix(sheets.sample(DUST_SHEETS, ua, sheet), sheets.sample(DUST_SHEETS, ub, sheet), t), two = mix(sheets.sample(DUST_SHEETS, ua, sheet + 1), sheets.sample(DUST_SHEETS, ub, sheet + 1), t);
    // Thinner smoke lets more light through on its way in, too.
    const float tau = -log(1 - min(one.a, 0.992)), thick = float(q.thick) * saturate(part);
    const float covers = 1 - exp(-tau * thick);
    if (covers < 0.002) discard_fragment();
    const float less = clamp(thick * 1.25, 0.6, 1.5);
    const float3 high = pow(max(float3(one.r, one.b, two.g), 0.004), less), low = pow(max(float3(one.g, two.r, dust_arrives(tau) * 0.92), 0.004), less);       // right, above, front; left, below, behind
    float3 c = dust_unpack(q.light[0]) * high.x + dust_unpack(q.light[1]) * low.x + dust_unpack(q.light[2]) * high.y + dust_unpack(q.light[3]) * low.y + dust_unpack(q.light[4]) * high.z + dust_unpack(q.light[5]) * low.z;
    c *= 0.36;
    const float3 to = float3(half3(q.to_sun)), w = to * to;
    const float4 shade = unpack_unorm4x8_to_float(q.shade);
    const float sunny = mix(mix(shade.x, shade.y, i.uv.x), mix(shade.z, shade.w, i.uv.x), 1 - i.uv.y);
    c += dust_unpack(q.sun) * sunny * dot(w, select(low, high, to > 0)) * 1.15;
    c *= dust_unpack(q.colour);
    if (q.glow) {                                            // at first all of it burns, then only what lies deep
        // Little light from the sides reaches what lies in a fold. The older a puff, the thinner it is, and the more reaches everywhere.
        const float sides = dot(float4(one.rgb, two.r), float4(0.25)), deep = saturate(0.5 + 3.6 * (mix(0.45, 0.61, saturate(q.frame / 20)) - sides));
        const float early = float(q.bright), hot = saturate(mix(deep * 1.6 - 0.62, 0.5 + 0.55 * deep, early));
        c += dust_unpack(q.glow) * float3(1, hot, hot * hot * hot) * hot * hot * hot;        // less hot is darker and redder
    }
    c = c * float(q.left) + dust_unpack(q.fog);
    return float4(c * covers, covers);
}

// The light of dust_shine on what stands there, at half the size: all of them for each pixel, as they are few.
fragment float4 fs_dust_shine(DustTile i [[stage_in]], constant Globals &g [[buffer(0)]], device const DustShine *all [[buffer(1)]], depth2d<float> near [[texture(0)]], texture2d<float> ways [[texture(1)]]) {
    const uint2 at = min(uint2(i.at.xy) * 2, uint2(g.size.xy) - 1);
    const float z = near.read(at);
    if (z >= 1) return 0;
    const float3 p = world_at(g, seen_from(g, int2(at), z)), n = unfold(ways.read(at).xy);
    float3 sum = 0;
    for (uint2 left = i.bits; any(left != 0);) {
        const uint j = left.x ? 0 : 1;
        const DustShine s = all[j * 32 + ctz(left[j])];
        left[j] &= left[j] - 1;
        const float3 to = s.at.xyz - p;
        const float d2 = dot(to, to), far = d2 / max(s.light.w * s.light.w, 1e-4);
        if (far >= 1) continue;
        // Not from one point: some of them are to the side of what looks past their middle.
        const float wide = sqrt(s.at.w) * 0.6, c = max((dot(n, to) + wide * 0.5) / (sqrt(d2) + wide), 0.0);
        const float ends = 1 - far * far;
        sum += s.light.rgb * (c * ends * ends / (d2 + s.at.w + 0.004));
    }
    return float4(sum, 1);
}

vertex Full vs_dust_whole(uint k [[vertex_id]]) { const float2 p = float2(k == 1 ? 3 : -1, k == 2 ? 3 : -1); return { float4(p, 1, 1), p }; }
// Lays that light over the picture, in the colour of what it falls on.
fragment DustOut fs_dust_shone(DustTile i [[stage_in]], float4 was [[color(0)]], constant Globals &g [[buffer(0)]], depth2d<float> near [[texture(0)]], texture2d<float> shone [[texture(1)]],
                               texture2d<float> base [[texture(2)]], texture2d<uint> what [[texture(3)]]) {
    const uint2 p = uint2(i.at.xy);
    const float z = near.read(p);
    if (z >= 1) discard_fragment();
    const float2 where = i.at.xy * 0.5 - 0.5, low = floor(where), f = where - low;
    const int2 last = int2(ceil(g.size.xy * 0.5)) - 1;
    const float own = dust_deep(g, z);
    float3 sum = 0; float total = 0;
    for (int k = 0; k < 4; k++) {
        const int2 off = int2(k & 1, k >> 1), at = clamp(int2(low) + off, int2(0), last);
        const float2 part = mix(1 - f, f, float2(off));
        const float there = dust_deep(g, near.read(min(uint2(at) * 2, uint2(g.size.xy) - 1))), w = (part.x * part.y + 0.002) / (0.02 + abs(there - own) / min(there, own));
        sum += shone.read(uint2(at)).rgb * w; total += w;
    }
    sum /= total;
    if (max3(sum) < 1e-4) discard_fragment();
    const float3 c = base.read(p).rgb;
    const uint k = what.read(p).r >> 20 & 63;
    return dust_over(was, sum * c * c * (k < LOOSE ? 1 - float(k) / 63 : 1) * (1 - fogged(g, float3(0, 0, -1), own)), 0);
}

// Lays the smoke over the picture. At edges of things only those of the four nearest count that lie as deep.
fragment DustOut fs_dust_lay(Full i [[stage_in]], float4 was [[color(0)]], constant Globals &g [[buffer(0)]], device const uint *args [[buffer(1)]], depth2d<float> near [[texture(0)]], texture2d<float> smoke [[texture(1)]]) {
    const uint2 p = uint2(i.at.xy);
    const float half_ = dust_half(g, args[CLASSES * 4]);
    const float2 where = i.at.xy * half_ - 0.5, low = floor(where), f = where - low;
    const int2 last = int2(ceil(g.size.xy * half_)) - 1;
    const float own = dust_deep(g, near.read(p));
    float4 sum = 0; float total = 0;
    for (int k = 0; k < 4; k++) {
        const int2 off = int2(k & 1, k >> 1), at = clamp(int2(low) + off, int2(0), last);
        const float2 part = mix(1 - f, f, float2(off));
        const float there = dust_deep(g, near.read(min(uint2(float2(at) / half_), uint2(g.size.xy) - 1))), w = (part.x * part.y + 0.002) / (0.02 + abs(there - own) / min(there, own));
        sum += smoke.read(uint2(at)) * w; total += w;
    }
    sum /= total;
    if (sum.a < 0.001) discard_fragment();
    DustOut o = dust_over(was, sum.rgb, sum.a);
    o.light.a = was.a * (1 - 0.65 * sum.a);
    return o;
}

fragment DustOut fs_dust_flame(DustSheet i [[stage_in]], float4 was [[color(0)]], constant Globals &g [[buffer(0)]], device const DustPuff *puffs [[buffer(1)]], depth2d<float> near [[texture(0)]], texture2d<float> sheet [[texture(1)]]) {
    const DustPuff q = puffs[i.n];
    const float wall = dust_deep(g, near.read(uint2(i.at.xy)));
    const float part = saturate((wall - i.deep) / (q.wide * 0.3) + 0.5) * saturate((i.deep - 0.05) / (q.wide * 0.5));
    if (part <= 0) discard_fragment();
    const uint f = uint(q.frame), next = (f + 1) % uint(FLAME_FRAMES);
    const float t = q.frame - float(f), own = float(q.own) / 65536;
    const float2 frames = 8, edge = float2(1.5 / 128, 1.5 / 256);
    // Bent a little, more at the top, another way each time: the same picture does not come back.
    float2 uv = i.uv;
    const float up = 1 - uv.y, beat = q.frame * 0.22 + own * 40;
    uv.x += up * (0.055 * sin(up * 4.6 - beat * 1.1) + 0.03 * sin(up * 11 - beat * 2.3 + own * 17));
    const float2 a = dust_cell(f, uv, 8, frames, edge), b = dust_cell(next, uv, 8, frames, edge), square = float2(1, 0.5);
    const float2 ma = dust_moved(sheet.sample(DUST_SHEETS, a).zw) * square, mb = dust_moved(sheet.sample(DUST_SHEETS, b).zw) * square;
    const float4 v = mix(sheet.sample(DUST_SHEETS, dust_cell(f, uv - ma * t, 8, frames, edge)), sheet.sample(DUST_SHEETS, dust_cell(next, uv + mb * (1 - t), 8, frames, edge)), t);
    // A young or dying one is not paler but smaller: only its hottest parts are left.
    const float there = float(q.thick), hot = v.g * 3;
    float e = v.r * v.r * 3;
    float rim = smoothstep(0.72, 1.0, up) + smoothstep(0.7, 1.0, abs(i.uv.x * 2 - 1)) * 0.6;       // nor does it end where its picture does
    if (q.sheet == 1) {
        // A camp fire has wood before its feet. One on cloth or on somebody begins narrow, or it stands there like a sticker.
        const float room = mix(0.12, 1.0, smoothstep(0.0, 0.42, up));
        rim += smoothstep(room * 0.45, room * 1.25, abs(i.uv.x * 2 - 1 + 0.25 * sin(own * 50) * (1 - up))) * smoothstep(0.55, 0.2, up);
    }
    e = max(e - min(1 - there + rim, 1.0) * 1.1 * (0.35 + e * 0.6), 0.0) * part * smoothstep(0.0, 0.07, up - 0.12 * (i.uv.x * 2 - 1) * (i.uv.x * 2 - 1));       // round below, as if it came out of something
    if (e < 0.0015) discard_fragment();
    const float3 c = float3(1, clamp(0.13 + 0.30 * (hot - 0.6), 0.05, 0.62), clamp(0.13 * (hot - 1.1), 0.004, 0.25));
    return dust_over(was, (c * dust_unpack(q.colour) * float(q.left) + dust_unpack(q.fog) * 0.02) * e * float(q.bright), saturate(e * 0.22));
}
