// Flat pictures in the world: sprites, letters, tiles. See flat.c, which puts this behind shaders.metal.

struct FlatIs {
    float4 mid;                                              // the middle
    float4 right, up;                                        // from edge to edge
    float4 uv;                                               // the part of its picture: left, top, right, bottom
    float4 color;
    float4 more;                                             // x: how strongly it shines by itself. y: for letters, how many pixels of their picture the distances reach
    uint4 what;                                              // flags, which of the pictures at hand, tag, mark
};
constant uint FLAT_LIT = 1, FLAT_PIXELS = 2, FLAT_EDGES = 4, FLAT_LETTERS = 8;
struct FlatHow { float4 how; };                              // x: metres across one pixel in a picture that is drawn once and not moved, else 0. y: how much finer pictures are read
#define FLAT_PICTURES 12
struct FlatPictures { array<texture2d<float>, FLAT_PICTURES> all [[texture(0)]]; sampler s [[sampler(0)]]; };

// A corner of one. `grow`: half a pixel more on each side, for an edge that is smoothed here.
static float3 flat_corner(constant FlatIs &f, uint k, float grow, thread float2 &uv, thread float2 &at) {
    const float2 c = float2(k == 1 || k == 2 || k == 4, k == 2 || k == 4 || k == 5);
    const float2 e = grow > 0 && (f.what.x & FLAT_EDGES) ? grow * 0.5 / max(float2(length(f.right.xyz), length(f.up.xyz)), 1e-6) : 0;
    at = mix(-e, 1 + e, c);
    uv = float2(mix(f.uv.x, f.uv.z, at.x), mix(f.uv.w, f.uv.y, at.y));
    return f.mid.xyz + f.right.xyz * (at.x - 0.5) + f.up.xyz * (at.y - 0.5);
}

// The colour at one place, already multiplied with how much of it is there. No pixel comes from outside of the part that is shown, also not in the coarser steps of the picture.
static float4 flat_texel(texture2d<float> t, sampler s, constant FlatIs &f, float2 uv, float2 dx, float2 dy, float finer) {
    const float2 size = float2(t.get_width(), t.get_height());
    dx *= size; dy *= size;
    float2 p = uv * size;
    // Hard pixels: only within one pixel of the screen does one go over into the next.
    if (f.what.x & FLAT_PIXELS) { const float2 b = floor(p + 0.5), wide = clamp(abs(dx) + abs(dy), 1e-5, 1.0); p = b + clamp((p - b) / wide, -0.5, 0.5); }
    const float more = exp2(finer), step = max(sqrt(max(dot(dx, dx), dot(dy, dy))) * more, 1.0);
    const float2 a = min(f.uv.xy, f.uv.zw) * size, b = max(f.uv.xy, f.uv.zw) * size, in = min(exp2(ceil(log2(step))) * 0.5, (b - a) * 0.5);
    const float4 c = t.sample(s, clamp(p, a + in, b - in) / size, gradient2d(dx * more / size, dy * more / size));
    if (!(f.what.x & FLAT_LETTERS)) return c;
    const float per = 1 / max((length(dx) + length(dy)) * 0.5, 1e-5);        // pixels of the screen for one of the picture
    return float4(saturate((c.r - 0.5) * max(f.more.y * per, 1.0) + 0.5));
}

struct FlatThin { float4 at [[position]]; float2 uv; uint n [[flat]]; };
vertex FlatThin vs_flat_thin(uint k [[vertex_id]], uint n [[instance_id]], constant float4x4 &clip [[buffer(0)]], constant FlatIs *all [[buffer(1)]]) {
    FlatThin o;
    float2 at;
    o.at = clip * float4(flat_corner(all[n], k, 0, o.uv, at), 1);
    o.n = n;
    return o;
}
#define FLAT_THIN FlatThin i [[stage_in]], constant FlatIs *all [[buffer(FLAT_ALL)]], array<texture2d<float>, FLAT_PICTURES> pictures [[texture(0)]], sampler s [[sampler(0)]]
static bool flat_there(FlatThin i, constant FlatIs *all, thread const array<texture2d<float>, FLAT_PICTURES> &pictures, sampler s) {
    constant FlatIs &f = all[i.n];
    return flat_texel(pictures[f.what.y], s, f, i.uv, dfdx(i.uv), dfdy(i.uv), 0).a * f.color.a >= 0.5;
}
#define FLAT_ALL 0
fragment void fs_flat_depth(FLAT_THIN) { if (!flat_there(i, all, pictures, s)) discard_fragment(); }
fragment float4 fs_flat_deep(FLAT_THIN, float4 under [[color(0)]]) { if (!flat_there(i, all, pictures, s)) discard_fragment(); return under; }
fragment uint fs_flat_tag(FLAT_THIN) { if (!flat_there(i, all, pictures, s)) discard_fragment(); return all[i.n].what.z; }
#undef FLAT_ALL
#define FLAT_ALL 1
fragment Marks fs_flat_mark(FLAT_THIN, constant Behind &b [[buffer(0)]], depth2d<float> near [[texture(12)]]) {
    const uint mark = all[i.n].what.w;
    if (mark == 0 || !flat_there(i, all, pictures, s)) discard_fragment();
    Thin t;
    t.at = i.at; t.uv = i.uv; t.tag = 0; t.color = float4(mark == 1, mark == 2, mark == 3, 1); t.normal = 0;
    return marked(t, b, near);
}
#undef FLAT_ALL

struct FlatSettle { float4x4 last_clip; float4 rows, last_rows, size, last_size, how; };                     // Settle in shaders.metal
// Where it was one picture before, over what fs_move says about the thing behind it.
struct FlatWas { float4 mid, right, up; };                   // mid.w: how much its past counts, 0 when it was not there
struct FlatMove { float4 at [[position]]; float2 uv; float4 last; float trust [[flat]]; uint n [[flat]]; };
vertex FlatMove vs_flat_move(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], constant FlatSettle &s [[buffer(1)]], constant FlatIs *all [[buffer(2)]], constant FlatWas *was [[buffer(3)]]) {
    FlatMove o;
    float2 at;
    o.at = g.clip * float4(flat_corner(all[n], k, 0, o.uv, at), 1);
    o.last = s.last_clip * float4(was[n].mid.xyz + was[n].right.xyz * (at.x - 0.5) + was[n].up.xyz * (at.y - 0.5), 1);
    o.trust = was[n].mid.w; o.n = n;
    return o;
}
fragment float4 fs_flat_move(FlatMove i [[stage_in]], constant Globals &g [[buffer(0)]], constant FlatSettle &k [[buffer(1)]], constant FlatIs *all [[buffer(2)]],
                             array<texture2d<float>, FLAT_PICTURES> pictures [[texture(0)]], depth2d<float> near [[texture(12)]], sampler s [[sampler(0)]]) {
    if (!flat_there({ i.at, i.uv, i.n }, all, pictures, s)) discard_fragment();
    if (i.at.z > near.read(uint2(i.at.xy)) + 1e-7) discard_fragment();
    if (i.last.w <= 0 || i.trust <= 0) return 0;
    const float2 ndc = i.at.xy * g.size.zw * float2(2, -2) + float2(-1, 1);
    return float4((i.last.xy / i.last.w - ndc + g.shift.xy) * float2(0.5, -0.5), clamp(metres(k.last_rows, i.last.z / i.last.w), 1e-3, 6e4), i.trust);
}

// ---------------------------------------------------------------- light
// Something flat is like paper: light from the side reaches it too, and a part of what falls on its back comes through. So a lamp that stands in the same plane as all
// pictures of a flat game lights them as well.
static float paper(float x) { return x > 0 ? 0.6 + 0.4 * x : 0.6 + 0.3 * x; }

struct Card {
    float4 at [[position]];
    float3 world;
    float2 uv, across;                                       // across: 0 to 1 over the whole of it
    float3 soft;                                             // light from all around, worked out at the corners
    float3 normal [[flat]];
    uint n [[flat]];
};
struct FlatAround { texture2d<float> soft [[texture(0)]], far [[texture(1)]], around [[texture(2)]]; sampler clamp [[sampler(0)]]; };
static float3 flat_soft(constant Globals &g, FlatAround t, float3 p, float3 n) {
    float3 sky = sky_light_on(g, n, sky_color(g, t.around.sample(t.clamp, float2(n.y * 0.5 + 0.5, 32.5 / 33), level(0)).rgb));
    if (g.field.x == 0) return sky;
    const ProbeMaps m = { t.soft, t.soft, t.far, t.clamp };
    const Arriving c = probe_light(g, m, p, n, n, n, false);
    return mix(sky, c.soft.rgb, c.soft.a);
}
vertex Card vs_flat(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], constant FlatHow &h [[buffer(1)]], constant FlatIs *all [[buffer(2)]], FlatAround t) {
    constant FlatIs &f = all[n];
    Card o;
    o.world = flat_corner(f, k, h.how.x, o.uv, o.across);
    o.at = g.clip * float4(o.world, 1);
    float3 face = cross(f.right.xyz, f.up.xyz);
    face /= max(length(face), 1e-9);
    if (dot(face, g.eye.xyz - f.mid.xyz * g.eye.w) < 0) face = -face;
    o.normal = face; o.n = n;
    o.soft = f.what.x & FLAT_LIT ? flat_soft(g, t, o.world, face) * 0.75 + flat_soft(g, t, o.world, -face) * 0.25 : float3(0);
    return o;
}

struct FlatLight { depth2d_array<float> sun [[texture(12)]], lamps [[texture(13)]]; texture3d<float> air [[texture(14)]], air_sunny [[texture(15)]]; sampler compare [[sampler(12)]]; };
static float3 flat_light(constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, constant uint *masks, FlatLight t, float2 pixel, float3 p, float3 n) {
    float3 light = 0;
    for (uint k = 0; k < g.counts.x; k++) {
        const float3 to = -lamps[k].dir.xyz;
        const float x = dot(n, to);
        light += lamps[k].color.rgb * (paper(x) * (lamps[k].extra.y >= 0 ? sun_shadow(g, shadows, t.sun, t.compare, p, x < 0 ? -n : n) : 1.0));
    }
    if (g.counts.y > 0) {
        const uint2 tile = min(uint2(pixel * g.size.zw * float2(g.tiles.xy)), g.tiles.xy - 1);
        const float deep = -(g.view * float4(p, 1)).z;
        const uint bin = uint(clamp(log2(max(deep, 0.1) * 10) * 4.5, 0.0, float(g.tiles.z - 1)));
        for (uint w = 0; w < 2; w++) {
            uint mask = masks[(g.tiles.z + tile.y * g.tiles.x + tile.x) * 2 + w] & masks[bin * 2 + w];
            while (mask) {
                const uint k = ctz(mask) + w * 32;
                mask &= mask - 1;
                const Lamp l = lamps[g.counts.x + k];
                float3 to; float d;
                float fade = lamp_reach(l, p, to, d);
                if (fade <= 0) continue;
                const float x = dot(n, to);
                if (l.extra.y >= 0) fade *= lamp_shadow(shadows, t.lamps, t.compare, l, p, x < 0 ? -n : n, to, d);
                light += l.color.rgb * (fade * paper(x));
            }
        }
    }
    return light;
}

// The picture so far is read and written here, so that what lies on top of each other mixes as light does. Its fourth number: 1, and more than that where a picture shows as it is
// in its file, which the curve of the film then leaves alone, see fs_finish.
fragment float4 fs_flat(Card i [[stage_in]], float4 under [[color(0)]], constant Globals &g [[buffer(0)]], constant AirAll &air [[buffer(1)]], constant FlatHow &h [[buffer(2)]],
                        constant Lamp *lamps [[buffer(3)]], constant Shadow *shadows [[buffer(4)]], constant uint *masks [[buffer(5)]], constant FlatIs *all [[buffer(6)]],
                        array<texture2d<float>, FLAT_PICTURES> pictures [[texture(0)]], sampler s [[sampler(0)]], FlatLight t) {
    constant FlatIs &f = all[i.n];
    const float2 dx = dfdx(i.uv), dy = dfdy(i.uv);
    float4 c = flat_texel(pictures[f.what.y], s, f, i.uv, dx, dy, h.how.y) * float4(f.color.rgb, 1) * f.color.a;
    if (h.how.x > 0 && f.what.x & FLAT_EDGES) {              // how much of this pixel it covers
        const float2 in = (0.5 - abs(i.across - 0.5)) / max(fwidth(i.across), 1e-9) + 0.5;
        c *= saturate(in.x) * saturate(in.y);
    }
    if (c.a <= 0.0005) return under;
    const bool lit = f.what.x & FLAT_LIT;
    if (lit) {
        c.rgb *= (flat_light(g, lamps, shadows, masks, t, i.at.xy, i.world, i.normal) + i.soft) * water_day(g, i.world).left + f.more.x;
        float3 one = min(c.rgb / c.a, 500);
        one = air_before(g, air, shadows, t.sun, t.air, t.air_sunny, one / (1 + max3(one)), i.at.xyz);
        c.rgb = one / max(1 - max3(one), 0.002) * c.a;
    } else c.rgb *= 1 + f.more.x;
    const float3 sum = c.rgb + under.rgb / max(1 - max3(under.rgb), 0.002) * (1 - c.a);
    const float as_is = saturate(under.a - 1) * (1 - c.a) + (lit || f.more.x > 0 ? 0 : c.a);
    return float4(sum / (1 + max3(sum)), 1 + as_is);
}
