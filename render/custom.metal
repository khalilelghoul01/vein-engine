#line 1 "custom.metal"
// ---------------------------------------------------------------- the surfaces of shaders/NAME.shader, between the scene and the light. Behind the person's functions, see custom.c
// Defined before: OWN_BENDS there is a `shape`, OWN_HOLES it uses `opacity`, OWN_THROUGH it is see-through, OWN_INSIDE light spreads in it, OWN_DETAIL or OWN_MANY for a heavy model or a swarm.

static float own_chance(uint k) { return float(own_mix(uint3(k, 17, 4)).x >> 8) / 16777216.0; }

struct OwnCorner {
    float4 at [[position]];
    float3 world, normal;
    float4 tangent;
    float2 uv;
    float3 own;                                              // on the thing itself, in metres
    float3 color [[flat]];
    float4 params [[flat]];
    uint item [[flat]];
    float chance [[flat]];
    float4 turn [[flat]];
};
struct OwnThin { float4 at [[position]]; float2 uv; float3 normal, world, own; float chance [[flat]]; float4 turn [[flat]]; };

// One corner before it is anywhere: in metres on the thing, and how that is turned and where it stands.
struct OwnRaw { float3 at, normal; float4 tangent; float2 uv; float3x3 turn; float3 foot; float chance; };

// A turn as four numbers. What is turned inside out by its scale counts as not.
static float4 own_turn(float3x3 m) {
    if (determinant(m) < 0) m[2] = -m[2];
    const float4 q = 0.5 * sqrt(max(0.0, 1 + float4(m[0].x - m[1].y - m[2].z, m[1].y - m[0].x - m[2].z, m[2].z - m[0].x - m[1].y, m[0].x + m[1].y + m[2].z)));
    return normalize(float4(copysign(q.x, m[1].z - m[2].y), copysign(q.y, m[2].x - m[0].z), copysign(q.z, m[0].y - m[1].x), q.w));
}

static void own_bend(thread OwnRaw &c, constant float4 *numbers, bool before = false) {
#ifdef OWN_BENDS
    Place p;
    p.at = c.at; p.world = c.foot + c.turn * c.at; p.normal = c.turn * c.normal; p.uv = c.uv; p.eye = p.normal; p.facing = 1; p.far = 0; p.time = before ? numbers[0].y : numbers[0].x;
    p.chance = c.chance; p.pixel = 0; p.back = false; p.behind = 0; p.turn = own_turn(c.turn);
    const own::Settings my = own::own_settings(numbers);
    const float3 n = c.normal, x = normalize(abs(n.y) < 0.9 ? cross(float3(0, 1, 0), n) : cross(float3(1, 0, 0), n)), y = cross(n, x);
    const float h = 0.004 + 1e-4 * length(c.at);
    const float3 a = own::shape(c.at, p, my);
    p.at = c.at + x * h; p.world = c.foot + c.turn * p.at;
    const float3 b = own::shape(p.at, p, my);
    p.at = c.at + y * h; p.world = c.foot + c.turn * p.at;
    const float3 d = own::shape(p.at, p, my), m = cross(b - a, d - a);
    c.at = a;
    if (dot(m, m) > 1e-20) c.normal = normalize(m);
#endif
}

#if defined(OWN_MANY)
#define OWN_FROM MANY_CORNERS, constant float4 *numbers [[buffer(3)]]
static OwnRaw own_raw(uint id, ManySeen s, device const ManySwarm &m, device const packed_float3 *places, device const DetailLook *looks, float moves, float3 eye) {
    const ManyCorner k = many_corner(id, s, m, places, looks, moves, eye);
    const float4 q = float4(short4(s.turn)) / 32767;
    OwnRaw c;
    c.at = float3(places[id]) * float(s.size); c.normal = detail_way(float2(looks[id].normal) / 32767); c.uv = k.uv;
    c.turn = float3x3(many_spin(q, float3(1, 0, 0)), many_spin(q, float3(0, 1, 0)), many_spin(q, float3(0, 0, 1)));
    c.foot = k.world - c.turn * c.at;                        // with what the wind does to it
    c.tangent = k.tangent;
    c.chance = own_chance(s.who);
    return c;
}
#else
#ifdef OWN_DETAIL
#define OWN_FROM DETAIL_ARGS, constant Instance *all [[buffer(1)]], constant uint *tags [[buffer(3)]], constant float4 *numbers [[buffer(7)]]
#define OWN_READ const DetailVertex v = detail_vertex(id, seen, places, looks); const uint k = v.item;
#else
#define OWN_FROM VIn v [[stage_in]], uint n [[instance_id]], constant Instance *all [[buffer(1)]], constant uint *order [[buffer(2)]], constant uint *tags [[buffer(3)]], constant float4 *numbers [[buffer(4)]]
#define OWN_READ const uint k = order[n];
#endif
static float3 own_scale(constant Instance &i) {
    return max(float3(length(float3(i.world[0].x, i.world[1].x, i.world[2].x)), length(float3(i.world[0].y, i.world[1].y, i.world[2].y)), length(float3(i.world[0].z, i.world[1].z, i.world[2].z))), 1e-6);
}
static OwnRaw own_raw(float3 place, float3 normal, float2 uv, float4 tangent, constant Instance &i, uint tag) {
    const float3 size = own_scale(i);
    OwnRaw c;
    c.at = place * size; c.normal = normalize(normal / size); c.uv = uv;
    c.turn = float3x3(float3(i.world[0].x, i.world[1].x, i.world[2].x) / size.x, float3(i.world[0].y, i.world[1].y, i.world[2].y) / size.y, float3(i.world[0].z, i.world[1].z, i.world[2].z) / size.z);
    c.foot = float3(i.world[0].w, i.world[1].w, i.world[2].w);
    c.tangent = float4(c.turn * (tangent.xyz * size), tangent.w);
    c.chance = own_chance(tag);
    return c;
}
#endif

static OwnCorner own_corner(OwnRaw c, constant Globals &g, float3 color, float4 params, uint item) {
    OwnCorner o;
    o.own = c.at; o.world = c.foot + c.turn * c.at; o.at = g.clip * float4(o.world, 1);
    o.normal = c.turn * c.normal; o.tangent = c.tangent; o.uv = c.uv; o.color = color; o.params = params; o.item = item; o.chance = c.chance; o.turn = own_turn(c.turn);
    return o;
}
static OwnThin own_thin(OwnRaw c, constant float4x4 &clip) {
    OwnThin o;
    o.own = c.at; o.world = c.foot + c.turn * c.at; o.at = clip * float4(o.world, 1); o.normal = c.turn * c.normal; o.uv = c.uv; o.chance = c.chance; o.turn = own_turn(c.turn);
    return o;
}

// `own` stays where the thing was before it bent, so that what is painted on it bends with it.
#ifdef OWN_MANY
vertex OwnCorner vs_own(OWN_FROM, constant Globals &g [[buffer(0)]]) {
    const uint slot = order[copy];
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 511];
    OwnRaw c = own_raw(id, s, m, places, looks, 1, mix(m.player.xyz, g.eye.xyz, g.eye.w));
    const float3 was = c.at;
    own_bend(c, numbers);
    OwnCorner o = own_corner(c, g, many_color(m, s.who), float4(m.color.w, m.other.w, m.plain.w, 1), many_item(slot, g.many));
    o.own = was;
    return o;
}
vertex Thin vs_own_thin(OWN_FROM, constant float4x4 &clip [[buffer(0)]]) {
    const ManySeen s = seen[order[copy]];
    OwnRaw c = own_raw(id, s, swarms[s.who & 511], places, looks, 1, swarms[s.who & 511].player.xyz);
    own_bend(c, numbers);
    const OwnThin t = own_thin(c, clip);
    return { t.at, t.uv, swarms[s.who & 511].lists.z, float4(0), t.normal };
}
static OwnThin own_shade(uint id, ManySeen s, device const ManySwarm &m, device const packed_float3 *places, device const DetailLook *looks, constant float4 *numbers, constant Shadow &v) {
    OwnRaw c = own_raw(id, s, m, places, looks, many_moves(v, max((v.clip * float4(float3(s.place), 1)).w, 0.1)), m.player.xyz);
    const float3 was = c.at;
    own_bend(c, numbers);
    OwnThin o = own_thin(c, v.clip);
    o.own = was;
    o.at.z += many_behind(m, s.size, v, many_per(v, o.at.w));
    return o;
}
vertex Thin vs_own_shade(OWN_FROM, constant Shadow &v [[buffer(0)]]) {
    const ManySeen s = seen[order[copy]];
    const OwnThin t = own_shade(id, s, swarms[s.who & 511], places, looks, numbers, v);
    return { t.at, t.uv, 0, float4(0), t.normal };
}
vertex OwnThin vs_own_holes(OWN_FROM, constant Shadow &v [[buffer(0)]]) {
    const ManySeen s = seen[order[copy]];
    return own_shade(id, s, swarms[s.who & 511], places, looks, numbers, v);
}
#else
vertex OwnCorner vs_own(OWN_FROM, constant Globals &g [[buffer(0)]]) {
    OWN_READ
    constant Instance &i = all[k & INDEX];
    OwnRaw c = own_raw(v.place, v.normal, v.uv, v.tangent, i, tags[k & INDEX]);
    const float3 was = c.at;
    own_bend(c, numbers);
    OwnCorner o = own_corner(c, g, float3(i.normal[0].w, i.normal[1].w, i.normal[2].w), i.params, k & INDEX);
    o.own = was;
    return o;
}
vertex Thin vs_own_thin(OWN_FROM, constant float4x4 &clip [[buffer(0)]]) {
    OWN_READ
    constant Instance &i = all[k & INDEX];
    OwnRaw c = own_raw(v.place, v.normal, v.uv, float4(0), i, tags[k & INDEX]);
    own_bend(c, numbers);
    const float3 size = own_scale(i);
    return thin_corner(c.at / size, c.normal * size, v.uv, k, clip, all, tags);
}
vertex OwnThin vs_own_holes(OWN_FROM, constant float4x4 &clip [[buffer(0)]]) {
    OWN_READ
    OwnRaw c = own_raw(v.place, v.normal, v.uv, float4(0), all[k & INDEX], tags[k & INDEX]);
    const float3 was = c.at;
    own_bend(c, numbers);
    OwnThin o = own_thin(c, clip);
    o.own = was;
    return o;
}
#endif

// Where what bends was one picture before, over what fs_move left and with the same meaning.
#if defined(OWN_BENDS) && defined(OWN_MOVES)
struct OwnPast { float4x4 last_clip; float4 rows, last_rows, size, last_size, how; };       // Settle in shaders.metal
struct OwnMove { float4 rows[3]; };
struct OwnMoved { float4 at [[position]]; float3 was; uint item [[flat]]; };
vertex OwnMoved vs_own_moves(OWN_FROM, constant Globals &g [[buffer(0)]]) {
    OWN_READ
    OwnRaw c = own_raw(v.place, v.normal, v.uv, v.tangent, all[k & INDEX], tags[k & INDEX]), b = c;
    own_bend(c, numbers);
    own_bend(b, numbers, true);
    return { g.clip * float4(c.foot + c.turn * c.at, 1), b.foot + b.turn * b.at, k & INDEX };
}
fragment float4 fs_own_moves(OwnMoved i [[stage_in]], constant Globals &g [[buffer(0)]], constant OwnPast &k [[buffer(1)]], constant OwnMove *moves [[buffer(2)]], depth2d<float> near [[texture(0)]]) {
    if (metres(k.rows, i.at.z) > metres(k.rows, near.read(uint2(i.at.xy))) * 1.002 + 0.002) discard_fragment();     // something stands before it
    float4 h = float4(i.was, 1);
    if (k.how.w > 0) { constant OwnMove &m = moves[i.item]; h = float4(dot(m.rows[0], h), dot(m.rows[1], h), dot(m.rows[2], h), 1); }
    const float4 l = k.last_clip * h;
    if (l.w <= 0) return 0;
    const float2 ndc = i.at.xy * g.size.zw * float2(2, -2) + float2(-1, 1);
    return float4((l.xy / max(l.w, 1e-6) - ndc + g.shift.xy) * float2(0.5, -0.5), clamp(metres(k.last_rows, l.z / l.w), 1e-3, 6e4), 1);
}
#endif

// A mistake in somebody's arithmetic must not become a hole in the light of the whole picture. The compiler leaves out `isnan`, so the bits are looked at.
static float3 own_sound(float3 v, float3 instead) { return any((as_type<uint3>(v) & 0x7f800000u) == 0x7f800000u) ? instead : v; }

// The usual surface, then what the file makes of it. `n`: gets the normal without relief.
static Look own_look(OwnCorner o, bool front, bool cut, constant Globals &g, constant Material &m, constant float4 *numbers, float4 base, texture2d<float> normal, texture2d<float> orm, texture2d<float> glow,
                     sampler s, float behind, thread float3 &n) {
    Surface i;
    i.at = o.at; i.world = o.world; i.normal = o.normal; i.tangent = o.tangent; i.uv = o.uv; i.color = o.color; i.params = o.params; i.item = o.item;
    n = normalize(o.normal);
#ifdef OWN_HOLES
    if (!front) n = -n;                                      // through the holes one sees the other side
#else
    if (m.surface.w > 0 && !front) n = -n;
#endif
    const float3 more = orm.sample(s, i.uv, bias(g.shift.z)).rgb;
    Look l;
    l.normal = relief(i, n, m, normal, s, g.shift.z);
    l.color = base.rgb * i.color; l.opacity = base.a;
    l.metallic = saturate(max(m.surface.x * more.b, i.params.x)); l.roughness = roughness(i, m, more.g); l.open = saturate(more.r); l.through = 0; l.inside = 0; l.reach = 0; l.clear = 1; l.bend = 0; l.blur = 0; l.drawn = false; l.shade = 0; l.ink = 0;
    l.glow = l.color * i.params.z;
    if (max3(m.glow.rgb) > 0) l.glow += m.glow.rgb * glow.sample(s, i.uv, bias(g.shift.z)).rgb;
    if (cut && m.surface.w > 0 && l.metallic < 0.5 && max3(l.glow) <= 0) l.through = leaf_light(l.color) * (m.surface.z > 0 ? normal.sample(s, i.uv, bias(g.shift.z)).a : 1.0);
    Place p;
    p.at = o.own; p.world = o.world; p.normal = n; p.uv = o.uv;
    p.eye = normalize(g.eye.xyz - o.world * g.eye.w);
    p.facing = saturate(dot(n, p.eye));
    p.far = g.eye.w > 0 ? distance(g.eye.xyz, o.world) : -(g.view * float4(o.world, 1)).z;
    p.time = numbers[0].x; p.chance = o.chance; p.back = !front; p.turn = o.turn; p.behind = behind;
    p.pixel = max(length(dfdx(o.own)), length(dfdy(o.own)));
    const float3 usual = l.normal;
    l = own::surface(l, p, own::own_settings(numbers));
    l.normal = normalize(own_sound(l.normal, usual)); l.glow = clamp(own_sound(l.glow, 0), 0.0, 500.0); l.color = saturate(own_sound(l.color, 0)); l.through = max(own_sound(l.through, 0), 0);
    l.roughness = clamp(l.roughness, 0.045, 1.0);
    return l;
}

#ifdef OWN_THROUGH
#ifdef OWN_BEHIND
// What lies behind a pixel, in metres in front of the camera. `small` has every other pixel.
static float own_deep(constant Globals &g, texture2d<float> small, float2 pixel) {
    const uint2 q = uint2(clamp(pixel * 0.5, float2(0), floor((g.size.xy - 1) * 0.5)));
    const float z = small.read(q).r;
    // How far away it is does not depend on where in the picture it is, so this is all that is left of `seen_from`. The walk below asks up to 40 times.
    return z >= 1 ? 1e5 : -(g.unproject[2][2] * z + g.unproject[3][2]) / (g.unproject[2][3] * z + g.unproject[3][3]);
}
// Where in the picture a look ends that leaves the glass at `from`. z: how much of it is not in the picture. It goes over the picture in even steps, so nothing wide is missed.
static float2 own_place(float4 c) { return c.xy / c.w * float2(0.5, -0.5) + 0.5; }
static float own_beside(float2 uv) { const float2 off = max(abs(uv - 0.5) * 2 - 0.92, 0.0); return saturate(max(off.x, off.y) * 12); }
static float3 own_walk(constant Globals &g, texture2d<float> small, float3 from, float3 out, float deep, float turn) {
    const float2 whole = g.size.xy;
    const float start = -(g.view * float4(from, 1)).z, sinks = -(g.view * float4(out, 0)).z;       // how deep it is after t metres: start + sinks * t
    const float far = sinks < 0 ? min(60.0, (start - 0.05) / -sinks) : 60.0;
    const float4 c0 = g.clip * float4(from, 1), c1 = g.clip * float4(from + out * far, 1);
    if (c0.w > 1e-3 && c1.w > 1e-3) {
        const float2 u0 = own_place(c0), u1 = own_place(c1), way = u1 - u0;
        // As far as the picture goes. Depth is even over the picture as one over it, w does that also for a camera without perspective.
        const float2 ends = (select(float2(0), float2(1), way > 0) - u0) / select(way, float2(1e-6), abs(way) < 1e-6);
        const float last = clamp(min(ends.x, ends.y), 0.0, 1.0), wide = length(way * last * whole);
        const int n = int(clamp(wide / 20, 4.0, 24.0));
        const float d1 = start + sinks * far, a0 = start / c0.w, a1 = d1 / c1.w, b0 = 1 / c0.w, b1 = 1 / c1.w;
        // How deep the look is at a part of its way over the picture, and the part of the way where it is so deep.
#define OWN_DEPTH(s) (mix(a0, a1, s) / mix(b0, b1, s))
#define OWN_PART(d) ((d * b0 - a0) / ((a1 - a0) - d * (b1 - b0)))
#define OWN_THERE(s) own_deep(g, small, (u0 + way * (s)) * whole)
        float a = 0, was = OWN_THERE(0.0);
        for (int k = 0; k < n; k++) {
            const float next = last * (k + 0.5 + turn) / n, there = OWN_THERE(next), ray = OWN_DEPTH(next);
            float hit = -1;
            if (there >= deep && ray >= there) {             // it went behind what is seen here
                float b = next, close = there;
                for (int m = 0; m < 5; m++) {
                    const float mid = (a + b) * 0.5, d = OWN_THERE(mid);
                    if (OWN_DEPTH(mid) < d) a = mid; else { b = mid; close = d; }
                }
                const float exact = clamp(OWN_PART(close), a, b);
                if (abs(OWN_DEPTH(exact) - OWN_THERE(exact)) < 0.15 + 0.05 * close) hit = exact;
            } else if (was >= deep && was < 9e4 && ray >= was) {   // it went behind what was seen at the step before, and is past it already
                const float exact = clamp(OWN_PART(was), 0.0, last);
                if (abs(OWN_THERE(exact) - was) < 0.05 + 0.02 * was) hit = exact;
            }
            if (hit >= 0) { const float2 uv = u0 + way * hit; return float3(clamp(uv * whole, float2(0.5), whole - 0.5), own_beside(uv)); }
            a = next; was = there;
        }
    }
    // It meets nothing: what is far away in that direction.
    const float4 c = g.clip * float4(out, 0);
    if (c.w <= 1e-3) return float3(whole * 0.5, 1);
    const float2 uv = own_place(c);
    return float3(clamp(uv * whole, float2(0.5), whole - 0.5), own_deep(g, small, uv * whole) > 9e4 || out.y < 0 ? own_beside(uv) : 1);
}
#define OWN_MAPS , texture2d<float> scene [[texture(13)]], texture2d<float> small [[texture(14)]]
#else
#define OWN_MAPS
#endif
// Its own light counts as `opacity` says, what mirrors in it and glows counts always. So glass can be clear and still shine.
fragment float4 fs_own_through(OwnCorner i [[stage_in]], bool front [[front_facing]], constant Globals &g [[buffer(0)]], constant Material &m [[buffer(1)]], constant AirAll &air [[buffer(2)]],
                               constant Lamp *lamps [[buffer(3)]], constant Shadow *shadows [[buffer(4)]], constant uint *masks [[buffer(5)]], constant float4 *numbers [[buffer(6)]], ThroughMaps t OWN_MAPS) {
    const float4 base = t.color.sample(t.wrap, i.uv, bias(g.shift.z)) * m.color;
    if (m.glow.w > 0 && base.a < m.glow.w) discard_fragment();
    const float deep = -(g.view * float4(i.world, 1)).z;
    // One over the radius of its form there: 0 is flat.
    const float round_ = length(fwidth(normalize(i.normal))) / max(length(fwidth(i.world)), 1e-6);
    float behind = 1e5;
#ifdef OWN_BEHIND
    behind = max(own_deep(g, small, i.at.xy) - deep, 0.0);
#endif
    Point p;
    const Look l = own_look(i, front, false, g, m, numbers, base, t.normal, t.orm, t.glow, t.wrap, behind, p.flat_n);
    const float covers = saturate(l.opacity);
    // A normal that was leaned so far that it looks away from the eye gets light that does not exist.
    const float3 v = normalize(g.eye.xyz - i.world * g.eye.w);
    p.world = i.world; p.n = normalize(l.normal + v * max(0.03 - dot(l.normal, v), 0.0)); p.color = l.color * mix(covers, 1.0, saturate(l.metallic)); p.rough = calmer(l.roughness, dot(dfdx(p.n), dfdx(p.n)) + dot(dfdy(p.n), dfdy(p.n)));
    p.metal = saturate(l.metallic); p.open = saturate(l.open); p.glow = l.glow; p.through = l.through; p.leaf = max3(l.through) > 0; p.cloth = p.earth = false;
    const LightMaps maps = { t.sun, t.lamps, t.around, t.brdf, t.soft, t.sharp, t.far, t.compare, t.clamp };
    float3 light = light_on(p, i.at.xy, g, lamps, shadows, masks, maps, false, nullptr, float4(0), false, Arriving());
    light /= max(1 - max3(light), 1e-3);
    // The haze in front of it belongs to what is behind too, and that has its own already.
    light = max(light - through_air(g, float3(0), -v, distance(g.eye.xyz, i.world)) * (1 - covers), 0);
    const float4 before = air_front(g, air, shadows, t.sun, t.air, t.air_sunny, i.at.xy * g.size.zw, deep, air_turn(g, int2(i.at.xy)));
    light = light * before.a * water_tints(g, distance(g.eye.xyz, i.world)) + before.rgb * covers;
#ifdef OWN_BEHIND
    float2 at = i.at.xy;
    float beside = 0;                                        // how much of it is not in the picture
    float3 out = -v;
    if (l.bend > 0 && covers < 0.98) {                       // under thick frost nobody sees it
        // Into the glass, and out again on its far side: a window makes up for its first bend there, and a ball bends once more by the same angle.
        const float3 in = refract(-v, p.n, 1 / 1.5);
        out = normalize(mix(-v, 2 * dot(in, -v) * in + v, saturate(round_ * l.bend * 0.55)));
        const float3 found = own_walk(g, small, i.world + in * l.bend, out, deep, pattern(g, int2(i.at.xy)) - 0.5);
        at = found.xy; beside = found.z;
    }
    const float2 whole = float2(scene.get_width(), scene.get_height());
    // The coarser ones also hold what lies outside the picture, where nothing was drawn.
    const float coarse = saturate(l.blur) * 6, border = 0.5 * exp2(ceil(coarse)) + 0.5;
    float3 seen = scene.sample(t.clamp, clamp(at, border, g.size.xy - border) / whole, level(coarse)).rgb;
    seen /= max(1 - max3(seen), 1e-3);
    if (beside > 0) seen = mix(seen, sky_seen(g, t.brdf, out, 0.02, false), beside);
    const float edge = 0.04 + 0.96 * pow(1 - saturate(dot(p.n, v)), 5.0);
    light += seen * max(own_sound(l.clear, 1), 0) * ((1 - covers) * (1 - edge));
    light = min(light, 500.0);
    return float4(light / (1 + max3(light)), 1);
#else
    return float4(light / (1 + max3(light)), covers);
#endif
}
#else
#ifdef OWN_INSIDE
// Light that went in somewhere else and comes out here. The pictures of the shadows know where it went in, so they know through how much of the thing it came.
// Colours that go far come out farther from there: that is the red edge of a shadow on skin. `deep`: metres it went through, `share`: how much of it leaves towards here.
static float3 own_out(float3 color, float reach, float deep) { return exp(-deep / max(reach * mix(float3(0.2), float3(1), color / max(max3(color), 1e-3)), 1e-5)); }
static float own_leaves(float nl) { return 0.5 * smoothstep(0.45, -0.35, nl); }       // nothing where the light falls straight: there the surface itself is bright
static float2 own_tap(int k, int n, float turn) { const float a = 2.399963 * (k + turn * 7); return float2(cos(a), sin(a)) * sqrt((k + 0.5) / n); }
static float3 own_inside(constant Globals &g, constant Shadow *all, constant Lamp *lamps, constant uint *masks, depth2d_array<float> sun, depth2d_array<float> atlas, float3 at, float3 n, float2 pixel, float3 color, float reach) {
    const float turn = pattern(g, int2(pixel));
    float3 sum = 0;
    float share = own_leaves(dot(n, g.sun_dir.xyz));
    if (g.counts.x > 0 && share > 0) {
        float3 out = own_out(color, reach, 3 * reach * saturate(-dot(n, g.sun_dir.xyz)));      // where no shadow is known
        for (uint c = 0; c < g.counts.z; c++) {
            constant Shadow &m = all[c];
            const float3 q = (m.clip * float4(at - n * 0.5 * m.info.x, 1)).xyz;
            if (max(abs(q.x), abs(q.y)) > 0.96 || q.z > 0.99) continue;
            const float side = sun.get_width(), wide = max(1.5, 0.6 * reach / m.info.x);
            const float2 p = (float2(q.x, -q.y) * m.rect.xy + m.rect.zw) * side;
            out = 0;
            for (int k = 0; k < 8; k++) out += own_out(color, reach, max(q.z - sun.read(uint2(clamp(p + own_tap(k, 8, turn) * wide, 0.0, side - 1)), uint(m.info.y)), 0.0) * m.info.z) / 8;
            break;
        }
        sum += lamps[0].color.rgb * share * out;
    }
    if (g.counts.y > 0) {
        const float deep = -(g.view * float4(at, 1)).z;
        const uint2 tile = min(uint2(pixel * g.size.zw * float2(g.tiles.xy)), g.tiles.xy - 1);
        const uint bin = uint(clamp(log2(max(deep, 0.1) * 10) * 4.5, 0.0, float(g.tiles.z - 1)));
        for (uint w = 0; w < 2; w++) {
            uint mask = masks[(g.tiles.z + tile.y * g.tiles.x + tile.x) * 2 + w] & masks[bin * 2 + w];
            while (mask) {
                const Lamp l = lamps[g.counts.x + ctz(mask) + w * 32];
                mask &= mask - 1;
                float3 to; float d;
                const float fade = lamp_reach(l, at, to, d);
                share = own_leaves(dot(n, to));
                if (fade <= 0 || share <= 0) continue;
                float3 out = own_out(color, reach, 3 * reach * saturate(-dot(n, to)));
                if (l.extra.y >= 0) {
                    int i = int(l.extra.y);
                    if (l.color.w < 1.5) { const float3 v = -to, a = abs(v); i += a.x >= a.y && a.x >= a.z ? (v.x > 0 ? 0 : 1) : a.y >= a.z ? (v.y > 0 ? 2 : 3) : (v.z > 0 ? 4 : 5); }
                    constant Shadow &m = all[i];
                    const float texel = m.info.x * d;
                    const float4 q = m.clip * float4(at - n * 0.5 * texel, 1);
                    if (q.w > 0) {
                        // Depth in the picture is a + b / metres.
                        const float3 ways = float3(m.clip[0].w, m.clip[1].w, m.clip[2].w);
                        const float a = dot(float3(m.clip[0].z, m.clip[1].z, m.clip[2].z), ways) / dot(ways, ways), b = m.clip[3].z - a * m.clip[3].w, side = atlas.get_width(), wide = max(1.5, 0.6 * reach / texel);
                        const float2 p = (float2(q.x, -q.y) / q.w * m.rect.xy + m.rect.zw) * side;
                        out = 0;
                        for (int k = 0; k < 4; k++) out += own_out(color, reach, max(q.w - b / min(atlas.read(uint2(clamp(p + own_tap(k, 4, turn) * wide, 0.0, side - 1)), uint(m.info.y)) - a, -1e-6), 0.0)) / 4;
                    }
                }
                sum += l.color.rgb * fade * share * out;
            }
        }
    }
    return sum * color;
}
#define OWN_LIGHTS , constant Shadow *shadows [[buffer(3)]], constant Lamp *lamps [[buffer(4)]], constant uint *masks [[buffer(5)]], depth2d_array<float> sun [[texture(4)]], depth2d_array<float> atlas [[texture(5)]]
#define OWN_GIVE , shadows, lamps, masks, sun, atlas
#define OWN_TAKE , constant Shadow *shadows, constant Lamp *lamps, constant uint *masks, depth2d_array<float> sun, depth2d_array<float> atlas
#else
#define OWN_LIGHTS
#define OWN_GIVE
#define OWN_TAKE
#endif
static Thing own_thing(OwnCorner i, bool front, bool cut, constant Globals &g, constant Material &m, constant float4 *numbers, float4 base, texture2d<float> normal, texture2d<float> orm, texture2d<float> glow, sampler s OWN_TAKE) {
    float3 n;
    base.a = 1;
    Look l = own_look(i, front, cut, g, m, numbers, base, normal, orm, glow, s, 1e5, n);
#ifdef OWN_INSIDE
    if (l.reach > 0) l.glow += min(own_inside(g, shadows, lamps, masks, sun, atlas, i.world, n, i.at.xy, max(own_sound(l.inside, 0), 0), l.reach), 500.0);
#endif
#ifdef OWN_HOLES
    if (l.opacity <= pattern(g, int2(i.at.xy))) discard_fragment();
#endif
    const bool leaf = max3(l.through) > 0;
    uint metal = uint(saturate(l.metallic) * 63 + 0.5);
    metal = leaf ? LEAF : metal >= LOOSE ? 63 : metal;
    if (l.drawn) return { float4(fold(l.normal), fold(n)), float4(sqrt(l.color), l.roughness), min(i.item + 1, 0xfffffu) | DRAWN << 20 | uint(clamp(l.ink, 0.0, 7.8) * 8 + 0.5) << 26, float4(max(l.shade, 0), 1) };
    return { float4(fold(l.normal), fold(n)), float4(sqrt(l.color), l.roughness), min(i.item + 1, 0xfffffu) | metal << 20 | uint(saturate(l.open) * 63 + 0.5) << 26, float4(leaf ? l.through : l.glow, 1) };
}
#define OWN_ARGS OwnCorner i [[stage_in]], bool front [[front_facing]], constant Globals &g [[buffer(0)]], constant Material &m [[buffer(1)]], constant float4 *numbers [[buffer(2)]], \
    texture2d<float> color [[texture(0)]], texture2d<float> normal [[texture(1)]], texture2d<float> orm [[texture(2)]], texture2d<float> glow [[texture(3)]], sampler s [[sampler(0)]] OWN_LIGHTS
fragment Thing fs_own(OWN_ARGS) { return own_thing(i, front, false, g, m, numbers, color.sample(s, i.uv, bias(g.shift.z)) * m.color, normal, orm, glow, s OWN_GIVE); }
fragment Thing fs_own_cut(OWN_ARGS) {
    const float4 c = color.sample(s, i.uv, bias(g.shift.z)) * m.color;
    if (m.glow.w > 0 && cut_away(c.a, m.glow.w, i.uv, float2(color.get_width(), color.get_height()), i.at.xy, g)) discard_fragment();
    return own_thing(i, front, true, g, m, numbers, c, normal, orm, glow, s OWN_GIVE);
}
#ifdef OWN_MEAN
// What it is like on the whole, for the light that it gives to what is around it: 64 threads look at four places each, all over a ball of one metre.
// Its colour on a black thing, on a white one, and its light.
kernel void cs_own_mean(constant float4 *numbers [[buffer(0)]], device float4 *out [[buffer(1)]], uint at [[thread_position_in_grid]]) {
    float3 dark = 0, bright = 0, light = 0;
    float moves = 0;                                         // whether its holes and its bulges follow the time: if not, its shadow can stay
    for (uint k = 0; k < 4; k++) {
        const float q = at * 4 + k + 0.5, y = 1 - q / 128, turn = q * 2.399963;
        const float3 n = float3(cos(turn) * sqrt(1 - y * y), y, sin(turn) * sqrt(1 - y * y)), side = normalize(cross(n, abs(n.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
        const float3 eye = normalize(n + side * (0.2 + 0.4 * k));
        for (int white = 0; white < 2; white++) {
            const Look l = own::surface({ float3(white), 0, 0.6, float3(0), n, 1, 1, float3(0), float3(0), 0, float3(1), 0, 0, false, float3(0), 0 },
                { n * 0.5, n * 0.5, n, float2(q / 256, fract(turn / 6.2831853)), eye, dot(n, eye), 5, numbers[0].x, 0.5, 0.01, false, 1e5, float4(0, 0, 0, 1) }, own::own_settings(numbers));
            const float3 c = saturate(own_sound(l.color, 0)) / 256;
            if (white) { bright += c; light += clamp(own_sound(l.glow, 0), 0.0, 500.0) * (l.opacity > 0 ? 1.0 : 0.0) / 256; } else dark += c;
        }
#if defined(OWN_HOLES) || defined(OWN_BENDS)
        float holes = 0;
        float3 bulge = 0;
        for (int late = 0; late < 3; late++) {
            const Place p = { n * 0.5, n * 0.5, n, float2(q / 256, fract(turn / 6.2831853)), eye, dot(n, eye), 5, numbers[0].x + late * (0.37 + late), 0.5, 0.01, false, 1e5, float4(0, 0, 0, 1) };
#ifdef OWN_HOLES
            const float there = own::surface({ float3(1), 0, 0.6, float3(0), n, 1, 1, float3(0), float3(0), 0, float3(1), 0, 0, false, float3(0), 0 }, p, own::own_settings(numbers)).opacity;
            if (late) moves += abs(there - holes); else holes = there;
#endif
#ifdef OWN_BENDS
            const float3 out_ = own::shape(p.at, p, own::own_settings(numbers));
            if (late) moves += length(out_ - bulge); else bulge = out_;
#endif
        }
#endif
    }
    out[at * 3] = float4(dark, moves); out[at * 3 + 1] = float4(bright, 0); out[at * 3 + 2] = float4(light, 0);
}
#endif
// In a shadow picture only the holes count. The function gets a plain grey surface there, as no pictures are bound.
fragment void fs_own_depth(OwnThin i [[stage_in]], bool front [[front_facing]], constant float4 *numbers [[buffer(0)]]) {
    const float3 n = normalize(i.normal);
    const Look l = own::surface({ float3(0.5), 0, 0.6, float3(0), n, 1, 1, float3(0), float3(0), 0, float3(1), 0, 0, false, float3(0), 0 }, { i.own, i.world, n, i.uv, n, 1, 0, numbers[0].x, i.chance, 0, !front, 1e5, i.turn }, own::own_settings(numbers));
    const int2 p = int2(i.at.xy);
    if (l.opacity <= fract((float((((p.x + p.y) & 3) << 2) + (p.x & 3)) + 0.5) / 16)) discard_fragment();
}
#endif
