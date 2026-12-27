// ---------------------------------------------------------------- scene

// One corner of an object, wherever its numbers come from. `k`: the object's place in `order`.
static Surface scene_corner(float3 place, float3 normal, float2 uv, float4 tangent, uint k, constant Globals &g, constant Instance *all) {
    constant Instance &i = all[k & INDEX];
    Surface o;
    o.world = to_world(i, place);
    o.at = g.clip * float4(o.world, 1);
    o.normal = float3(dot(i.normal[0].xyz, normal), dot(i.normal[1].xyz, normal), dot(i.normal[2].xyz, normal));
    o.tangent = float4(dot(i.world[0].xyz, tangent.xyz), dot(i.world[1].xyz, tangent.xyz), dot(i.world[2].xyz, tangent.xyz), tangent.w);
    o.uv = uv;
    o.color = float3(i.normal[0].w, i.normal[1].w, i.normal[2].w);
    o.params = i.params;
    o.item = k & INDEX;
    o.own = place * float3(length(float3(i.world[0].x, i.world[1].x, i.world[2].x)), length(float3(i.world[0].y, i.world[1].y, i.world[2].y)), length(float3(i.world[0].z, i.world[1].z, i.world[2].z)));
    return o;
}
vertex Surface vs_scene(VIn v [[stage_in]], uint n [[instance_id]], constant Globals &g [[buffer(0)]],
                        constant Instance *all [[buffer(1)]], constant uint *order [[buffer(2)]]) {
    return scene_corner(v.place, v.normal, v.uv, v.tangent, order[n], g, all);
}

#ifndef SURFACE_ONLY                                          // for a surface that somebody wrote, see custom.c
// Filters by Ignacio Castano: wide, smooth and free of noise, with few hardware-filtered reads.
// `tilt`: how the depth of the surface itself changes over the shadow picture, so that a slope does not shade itself.
static float soft7(depth2d_array<float> t, uint layer, sampler s, float2 uv, float z, float2 tilt) {
    float size = t.get_width();
    float2 p = uv * size, b = floor(p + 0.5), f = p + 0.5 - b;
    b = (b - 0.5) / size;
    float4 wu = float4(5 * f.x - 6, 11 * f.x - 28, -(11 * f.x + 17), -(5 * f.x + 1));
    float4 wv = float4(5 * f.y - 6, 11 * f.y - 28, -(11 * f.y + 17), -(5 * f.y + 1));
    float4 u = float4(4 * f.x - 5, 4 * f.x - 16, -(7 * f.x + 5), -f.x) / wu + float4(-3, -1, 1, 3);
    float4 v = float4(4 * f.y - 5, 4 * f.y - 16, -(7 * f.y + 5), -f.y) / wv + float4(-3, -1, 1, 3);
    float sum = 0;
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
        float2 at = b + float2(u[x], v[y]) / size;
        sum += wu[x] * wv[y] * t.sample_compare(s, at, layer, z + dot(tilt, at - uv), level(0));
    }
    return sum / 2704;
}
static float sun_shadow(constant Globals &g, constant Shadow *all, depth2d_array<float> t, sampler s, float3 p, float3 n) {
    float slope = sqrt(saturate(1 - pow(dot(n, g.sun_dir.xyz), 2.0)));
    float light = 1, left = 1;
    for (uint c = 0; c < g.counts.z; c++) {
        constant Shadow &m = all[c];
        float3 q = (m.clip * float4(p + n * m.info.x * (0.5 + 1.5 * slope) + g.sun_dir.xyz * m.info.x * 0.7, 1)).xyz;
        float edge = 1 - max(abs(q.x), abs(q.y));           // 0 at the border of this cascade
        if (edge < 0.012 || q.z > 0.99) continue;
        float here = saturate((edge - 0.012) / 0.12);
        float2 tilt = float2(dot(n, normalize(float3(m.clip[0].x, m.clip[1].x, m.clip[2].x))), -dot(n, normalize(float3(m.clip[0].y, m.clip[1].y, m.clip[2].y))))
            * (m.info.x * t.get_width() * 0.5 / m.info.z) / max(dot(n, g.sun_dir.xyz), 0.12) / m.rect.xy;
        float lit = soft7(t, uint(m.info.y), s, float2(q.x, -q.y) * m.rect.xy + m.rect.zw, q.z, tilt);
        light -= left * here * (1 - lit);
        left *= 1 - here;
        if (left < 0.01) break;
    }
    return light;
}

static float lamp_shadow(constant Shadow *all, depth2d_array<float> t, sampler s, Lamp l, float3 p, float3 n, float3 to, float d) {
    int i = int(l.extra.y);
    if (l.color.w < 1.5) {                                   // a point lamp: six views, x -x y -y z -z
        float3 v = -to, a = abs(v);
        i += a.x >= a.y && a.x >= a.z ? (v.x > 0 ? 0 : 1) : a.y >= a.z ? (v.y > 0 ? 2 : 3) : (v.z > 0 ? 4 : 5);
    }
    constant Shadow &m = all[i];
    float texel = m.info.x * d, slope = sqrt(saturate(1 - pow(dot(n, to), 2.0)));
    float4 q = m.clip * float4(p + n * texel * (0.8 + 2.0 * slope) + to * texel * 1.5, 1);
    if (q.w <= 0) return 1;
    q.xyz /= q.w;
    return soft5(t, uint(m.info.y), s, float2(q.x, -q.y) * m.rect.xy + m.rect.zw, q.z, float2(0));
}

struct Shaded { float3 n, v, diffuse, f0; float a, nv; float3 more; };

static float3 lit_by(thread const Shaded &s, float3 l, float widen) {
    float nl = saturate(dot(s.n, l));
    if (nl <= 0) return 0;
    float3 h = normalize(l + s.v);
    float nh = saturate(dot(s.n, h)), vh = saturate(dot(s.v, h));
    float a = min(s.a + widen, 1.0), a2 = a * a, d = nh * nh * (a2 - 1) + 1;
    float vis = 0.5 / (nl * sqrt(s.nv * s.nv * (1 - a2) + a2) + s.nv * sqrt(nl * nl * (1 - a2) + a2) + 1e-5);
    // At a flat angle everything smooth is a mirror. A rough surface is not: seen closely it has no flat angles, and grass against a low sun would look like metal.
    float3 f = s.f0 + (max(s.f0, saturate(50 * s.f0.g) * (1 - sqrt(s.a))) - s.f0) * pow(1 - vh, 5.0);
    return ((1 - f) * s.diffuse + f * min(a2 / (d * d) * vis, 200.0) * s.more) * nl;
}

// The same for a leaf or a blade of grass. As a crown or a field it is lit softly, by the way that this faces as a whole. But each one mirrors by itself, the way
// it lies: so some of them glint, and not a whole crown at once, and with the sun behind them none does. As it is never quite flat, a glint is wide and weak,
// unless it is wet.
static float dry_leaf(float rough) { return smoothstep(0.2, 0.5, rough); }
static float3 leaf_by(thread const Shaded &s, float3 flat_n, float3 l) {
    const float dry = dry_leaf(sqrt(s.a));
    Shaded own = s;
    own.n = flat_n; own.nv = clamp(dot(flat_n, s.v), 1e-3, 1.0); own.diffuse = 0; own.a = max(s.a, 0.5 * dry);
    // A little light goes from leaf to leaf and comes out on all sides, so a crown against the sun is dark green and not black.
    return s.diffuse * ((1 - s.f0) * max(dot(s.n, l) * 0.91 + 0.09, 0.09)) + lit_by(own, l, 0.004) * mix(1.0, 0.3, dry);
}

// The pictures that light comes from, wherever they are bound.
struct LightMaps { depth2d_array<float> sun, lamps; texture2d<float> around, brdf, soft, sharp, far; sampler compare, clamp; };
struct Point { float3 world, n, flat_n, color, glow, through; float rough, metal, open; bool leaf, cloth, earth; };       // through: what a leaf lets through, `leaf` when it is one, and cloth is one too

// Turf, soil and sand are blades and crumbs with gaps between them, and what the sky would shine on their tops is lost in there: without this a dark lawn has a grey veil. Rock among
// them and wet ground are smoother and keep their shine.
static float loose_shine(float rough) { return mix(1.0, 0.25, smoothstep(0.84, 0.94, rough)); }
// Where rough things mirror from, on the whole.
static float3 lobe(float3 r, float3 n, float a) { return normalize(mix(r, n, a * a * 0.5)); }

// `known`, `c`: the light of the probes, when it was looked up before.
// Everything that shines on one place, towards the eye. `shades`: the shadows from fs_shades, for things that one cannot see through.
// `mirror`: what a ray found in the reflection, and how much it counts.
// How much sun comes out of a leaf on the side away from it: a little to everywhere, much to where one looks through the leaf at the sun.
static float through_leaf(float3 n, float3 v, float3 to) {
    const float behind = saturate(0.1 - 1.1 * dot(n, to)), ahead = saturate(-dot(v, to)), near = ahead * ahead;
    return behind * (0.6 + 1.8 * near * near);
}

static float3 light_on(thread const Point &p, float2 pixel, constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, constant uint *masks,
                       thread const LightMaps &t, bool shaded, thread const float *shades, float4 mirrored, bool known, Arriving c) {
    float3 v = normalize(g.eye.xyz - p.world * g.eye.w), n = p.n;
    float rough = p.rough, a = rough * rough;
    Shaded s;
    s.n = n; s.v = v; s.a = a;
    s.nv = clamp(dot(n, v), 1e-3, 1.0);
    s.diffuse = p.color * (1 - p.metal);
    s.f0 = mix(float3(0.04), p.color, p.metal);
    const float loose = p.earth ? loose_shine(rough) : 1;
    float2 ab = t.brdf.sample(t.clamp, table_at(g, t.brdf, float2(s.nv, rough)), level(0)).xy;
    s.more = 1 + s.f0 * (1 / max(ab.x + ab.y, 0.05) - 1);
    float deep = -(g.view * float4(p.world, 1)).z, open = shaded ? shades[7] : 1;
    const Daylight day = water_day(g, p.world);

    float3 light = 0;
    for (uint k = 0; k < g.counts.x; k++) {
        float lit = 1;
        float3 to = -lamps[k].dir.xyz;
        if (lamps[k].extra.y >= 0 && (p.leaf || dot(n, to) > 0)) lit = shaded ? shades[0] : sun_shadow(g, shadows, t.sun, t.compare, p.world, p.flat_n);
        float3 sun = p.leaf && !p.cloth ? leaf_by(s, p.flat_n, to) * lit : lit_by(s, to, 0.004) * lit;
        if (p.earth) sun = mix(s.diffuse * max(dot(n, to), 0.0) * lit, sun, loose);
        if (day.straight < 1) sun = mix(s.diffuse * ((0.5 + 0.5 * n.y) * max(to.y, 0.0)), sun, day.straight) * day.left;
        light += sun * lamps[k].color.rgb;
        if (p.leaf) light += p.through * lamps[k].color.rgb * day.left * (through_leaf(p.flat_n, v, to) * lit);
    }
    if (g.counts.y > 0) {
        uint2 tile = min(uint2(pixel * g.size.zw * float2(g.tiles.xy)), g.tiles.xy - 1);
        uint bin = uint(clamp(log2(max(deep, 0.1) * 10) * 4.5, 0.0, float(g.tiles.z - 1)));
        for (uint w = 0; w < 2; w++) {
            uint mask = masks[(g.tiles.z + tile.y * g.tiles.x + tile.x) * 2 + w] & masks[bin * 2 + w];
            while (mask) {
                uint k = ctz(mask) + w * 32;
                mask &= mask - 1;
                Lamp l = lamps[g.counts.x + k];
                float3 to; float d;
                float fade = lamp_reach(l, p.world, to, d);
                if (fade <= 0 || (dot(n, to) <= 0 && !p.leaf)) continue;
                if (l.extra.z > 0.5 && shaded) fade *= shades[int(l.extra.z)];
                else if (l.extra.y >= 0) fade *= lamp_shadow(shadows, t.lamps, t.compare, l, p.world, p.flat_n, to, d);
                float3 falls = p.leaf && !p.cloth ? leaf_by(s, p.flat_n, to) : lit_by(s, to, 0.002);
                if (p.leaf) falls += p.through * through_leaf(p.flat_n, v, to);
                light += falls * l.color.rgb * water_lamp(g, d) * fade;
            }
        }
    }

    light *= mix(1.0, open, 0.35);                           // corners also get less of the direct light, as lamps have a size
    if (p.leaf && !p.cloth) open = sqrt(open);                           // between leaves light goes from one to the next, which no corner does
    open = min(open, p.open);
    float3 r = reflect(-v, n);
    r = lobe(r, n, a);
    float3 soft = 0, behind = 0, mirror = 0;
    if (g.field.x > 0) {
        if (!known) { ProbeMaps m = { t.soft, t.sharp, t.far, t.clamp }; c = probe_light(g, m, p.world, p.flat_n, n, r, shines(rough)); }
        // Light that went from wall to wall takes on more and more of their colour. The eye gets used to that, a picture does not.
        soft = mix(float3(luma(c.soft.rgb)), c.soft.rgb, 0.75);
        behind = c.soft.rgb;
        mirror = shines(rough) ? mix(c.sharp.rgb, c.soft.rgb, dulled(rough)) : c.soft.rgb;
    } else c.soft.a = 0;
    // Beyond the probes there is only the sky, as if nothing stood in its way.
    if (c.soft.a < 0.999) {
        float3 sky = sky_light_on(g, n, sky_color(g, t.around.sample(t.clamp, float2(n.y * 0.5 + 0.5, 32.5 / 33), level(0)).rgb));
        soft = mix(mix(float3(luma(sky)), sky, 0.6), soft, c.soft.a);
        if (p.leaf) behind = mix(sky_light_on(g, -n, sky_color(g, t.around.sample(t.clamp, float2(n.y * -0.5 + 0.5, 32.5 / 33), level(0)).rgb)), behind, c.soft.a);
        const float3 above = (g.counts.w & 3) == OVER_PICTURE ? pictured_rough(g, r, rough) : sky_color(g, t.around.sample(t.clamp, float2(r.y * 0.5 + 0.5, (rough * 31 + 0.5) / 33), level(0)).rgb);
        mirror = mix(above, mirror, c.soft.a);
    }
    mirror = mix(mirror, mirrored.rgb, mirrored.a);
    float gap = saturate(pow(s.nv + open, exp2(-16 * a - 1)) - 1 + open) * saturate(1 + 1.2 * dot(reflect(-v, n), p.flat_n));
    if (p.leaf && !p.cloth) gap *= mix(1.0, 0.25, dry_leaf(rough));       // a leaf mirrors other leaves, hardly ever the sky
    // Light that bounces between coloured surfaces keeps the dark places from turning grey.
    float3 bounce = max(float3(open), ((open * (2.0404 * s.diffuse - 0.3324) + (-4.7951 * s.diffuse + 0.6417)) * open + (2.7552 * s.diffuse + 0.6903)) * open);
    light += (soft * s.diffuse * (1 - (s.f0 * ab.x + ab.y)) * bounce + mirror * (s.f0 * ab.x + ab.y) * s.more * (gap * loose)) * day.left;

    if (p.leaf) light += behind * p.through * open * day.left;

    light += p.glow * glow_by(g);
    light = through_air(g, light, -v, distance(g.eye.xyz, p.world));
    light = min(max(light, 0), 500);
    return light / (1 + max3(light));                        // squeezed, so that edges stay smooth next to bright light
}

static float3 sky_at(constant Globals &g, texture2d<float> map, float2 ndc) {
    float3 d = -g.eye.xyz;
    if (g.eye.w > 0) {
        float4 q = g.unproject * float4(ndc, 1, 1);
        d = world_way(g, normalize(q.xyz / q.w));
    }
    float3 c = sky_seen(g, map, d, 2 * g.unproject[1][1] * g.size.w * g.share.x, true);
    return c / (1 + max3(c));
}

struct LitMaps {
    depth2d<float> near [[texture(0)]];                      // see fs_thing
    texture2d<float> ways [[texture(1)]];
    texture2d<float> base [[texture(2)]];
    texture2d<uint> what [[texture(3)]];
    texture2d<float> glow [[texture(4)]];
    texture2d<float> shades_a [[texture(5)]];                // see fs_shades
    texture2d<float> shades_b [[texture(6)]];
    texture2d<float> mirror [[texture(7)]];
    texture2d<float> mirror_fine [[texture(8)]];
    texture2d<float> sunny [[texture(9)]];                   // see fs_sun
    depth2d_array<float> lamps [[texture(10)]];
    texture2d<float> around [[texture(11)]];
    texture2d<float> brdf [[texture(12)]];
    texture2d<float> soft [[texture(13)]];                   // the light probes
    texture2d<float> sharp [[texture(14)]];
    texture2d<float> far [[texture(15)]];
    sampler clamp [[sampler(0)]];
    sampler compare [[sampler(10)]];
};

// What the pictures of `fs_thing` say about one pixel.
static Point point_at(constant Globals &g, texture2d<float> ways, texture2d<float> base, texture2d<uint> what, texture2d<float> glow, uint2 at, float3 seen) {
    float4 w = ways.read(at), b = base.read(at);
    uint k = what.read(at).r;
    Point p;
    p.world = world_at(g, seen);
    p.n = unfold(w.xy); p.flat_n = unfold(w.zw);
    p.color = b.rgb * b.rgb; p.rough = rough_at(g, ways, base, int2(at));
    p.cloth = (k >> 20 & 63) == CLOTH; p.leaf = (k >> 20 & 63) == LEAF || (k >> 20 & 63) == IN_CROWN || p.cloth;
    p.earth = (k >> 20 & 63) == LOOSE;
    p.metal = p.leaf || p.earth ? 0 : float(k >> 20 & 63) / 63; p.open = float(k >> 26) / 63;
    p.glow = glow.read(at).rgb; p.through = 0;
    if (p.leaf) { p.through = p.glow; p.glow = 0; }
    return p;
}
static float4 mirrored_at(constant Globals &g, depth2d<float> near, texture2d<float> ways, texture2d<float> mirror, texture2d<float> mirror_fine, uint2 at, thread const Point &p, float deep) {
    float4 m = 0;
    if (g.field.x == 0 || p.leaf || p.rough >= DULL) return m;
    float fine = smoothstep(SMOOTH, SMOOTH * 0.8, p.rough);
    if (fine < 1) { m = mirror_at(g, near, ways, mirror, int2(at), p.n, deep); m.a *= smoothstep(DULL, DULL - 0.14, p.rough); }
    if (fine > 0) m = mix(m, float4(mirror_fine.read(at).rgb, 1), fine);
    return m;
}

#ifndef OWN_THROUGH
// In drawn.metal.
static float4 drawn_on(thread const Point &p, uint k, uint2 at, float3 seen, constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, constant uint *masks, thread const LightMaps &t,
                       thread const float *shades, bool known, Arriving c, depth2d<float> near, texture2d<float> ways, texture2d<uint> what);
#define IF_DRAWN(known, c) if ((t.what.read(at).r >> 20 & 63) == DRAWN) return drawn_on(p, t.what.read(at).r, at, seen, g, lamps, shadows, masks, m, shades, known, c, t.near, t.ways, t.what);
#else
#define IF_DRAWN(known, c)
#endif

// All that is not see-through, each pixel once.
fragment float4 fs_lit(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lamp *lamps [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                       constant uint *masks [[buffer(3)]], LitMaps t) {
    uint2 at = uint2(i.at.xy);
    float z = t.near.read(at);
    if (z >= 1) return float4(sky_at(g, t.brdf, i.ndc), 1);
    float3 seen = seen_from(g, int2(at), z);
    Point p = point_at(g, t.ways, t.base, t.what, t.glow, at, seen);
    float4 sa = t.shades_a.read(at), sb = t.shades_b.read(at);
    float shades[8] = { sun_at(g, t.near, t.sunny, int2(at), seen, p.flat_n), sa.g, sa.b, sa.a, sb.r, sb.g, sb.b, sb.a };
    LightMaps m = { t.lamps, t.lamps, t.around, t.brdf, t.soft, t.sharp, t.far, t.compare, t.clamp };
    IF_DRAWN(false, Arriving())
    return float4(light_on(p, i.at.xy, g, lamps, shadows, masks, m, true, shades, mirrored_at(g, t.near, t.ways, t.mirror, t.mirror_fine, at, p, -seen.z), false, Arriving()), 1);
}

struct QuickMaps {
    depth2d<float> near [[texture(0)]];
    texture2d<float> ways [[texture(1)]];
    texture2d<float> base [[texture(2)]];
    texture2d<uint> what [[texture(3)]];
    texture2d<float> glow [[texture(4)]];
    texture2d<float> shades_a [[texture(5)]];                // these four and `small` at half the size, see fs_quick
    texture2d<float> shades_b [[texture(6)]];
    texture2d<float> mirror [[texture(7)]];
    texture2d<float> mirror_fine [[texture(8)]];
    texture2d<float> soft [[texture(9)]];
    texture2d<float> sharp [[texture(10)]];
    texture2d<float> small [[texture(11)]];
    depth2d_array<float> lamps [[texture(12)]];
    texture2d<float> around [[texture(13)]];
    texture2d<float> brdf [[texture(14)]];
    texture2d<float> sunny [[texture(15)]];                  // see fs_sun
    sampler clamp [[sampler(0)]];
    sampler compare [[sampler(12)]];
};
// The same with shadows and soft light from the four nearest pixels that were looked at, only from the same surface.
fragment float4 fs_lit_quick(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lamp *lamps [[buffer(1)]], constant Shadow *shadows [[buffer(2)]],
                             constant uint *masks [[buffer(3)]], QuickMaps t) {
    uint2 at = uint2(i.at.xy);
    float z = t.near.read(at);
    if (z >= 1) return float4(sky_at(g, t.brdf, i.ndc), 1);
    float3 seen = seen_from(g, int2(at), z);
    Point p = point_at(g, t.ways, t.base, t.what, t.glow, at, seen);
    // The four pixels around this one that were looked at. Where all of them lie on this surface, one look between them has the average, else the one that fits best has it.
    const float3 n = (g.view * float4(p.flat_n, 0)).xyz;
    const int2 by = int2(g.share.zw), last = max((int2(g.size.xy) - 1 - by) / 2 - 1, 0);
    const float2 where = float2(int2(at) - by) * 0.5, one = 1 / float2(t.small.get_width(), t.small.get_height());
    const int2 low = clamp(int2(floor(where)), int2(0), last);
    const float2 f = saturate(where - float2(low));
    const float4 z4 = t.small.gather(t.clamp, float2(low + 1) * one, int2(0));
    const float4 part = float4((1 - f.x) * f.y, f.x * f.y, f.x * (1 - f.y), (1 - f.x) * (1 - f.y)) + 0.02;      // in the order that gather has
    const float slack = 0.006 * abs(seen.z) + 0.006;
    float4 off;
    for (int k = 0; k < 4; k++) off[k] = abs(dot(n, seen_from(g, (low + int2(k == 1 || k == 2, k < 2)) * 2 + by, z4[k]) - seen));
    float2 uv = float2(low) + 0.5 + f * 0.8 + 0.1;
    if (max(max3(off.xyz), off.w) > slack) {
        const float4 fit = part * (saturate(1.5 - off / slack) + 1e-3);
        const float most = max(max3(fit.xyz), fit.w);
        const int k = fit.x == most ? 0 : fit.y == most ? 1 : fit.z == most ? 2 : 3;
        uv = float2(low + int2(k == 1 || k == 2, k < 2)) + 0.5;
    }
    uv *= one;
    const float4 sa = g.counts.y > 0 ? t.shades_a.sample(t.clamp, uv, level(0)) : 0, sb = t.shades_b.sample(t.clamp, uv, level(0));
    const Arriving c = { t.soft.sample(t.clamp, uv, level(0)), shines(p.rough) ? t.sharp.sample(t.clamp, uv, level(0)) : float4(0) };
    float shades[8] = { sun_near(g, t.near, t.sunny, t.clamp, int2(at), seen, p.flat_n), sa.g, sa.b, sa.a, sb.r, sb.g, sb.b, sb.a };
    LightMaps m = { t.lamps, t.lamps, t.around, t.brdf, t.soft, t.sharp, t.soft, t.compare, t.clamp };
    IF_DRAWN(true, c)
    return float4(light_on(p, i.at.xy, g, lamps, shadows, masks, m, true, shades, mirrored_at(g, t.near, t.ways, t.mirror, t.mirror_fine, at, p, -seen.z), true, c), 1);
}

struct ThroughMaps {
    texture2d<float> color [[texture(0)]];
    texture2d<float> normal [[texture(1)]];
    texture2d<float> orm [[texture(2)]];
    texture2d<float> glow [[texture(3)]];
    depth2d_array<float> sun [[texture(4)]];
    depth2d_array<float> lamps [[texture(5)]];
    texture2d<float> around [[texture(6)]];
    texture2d<float> brdf [[texture(7)]];
    texture2d<float> soft [[texture(8)]];
    texture2d<float> sharp [[texture(9)]];
    texture2d<float> far [[texture(10)]];
    texture3d<float> air [[texture(11)]];
    texture3d<float> air_sunny [[texture(12)]];
    sampler wrap [[sampler(0)]];
    sampler compare [[sampler(4)]];
    sampler clamp [[sampler(6)]];
};

fragment float4 fs_through(Surface i [[stage_in]], bool front [[front_facing]], constant Globals &g [[buffer(0)]], constant Material &m [[buffer(1)]],
                           constant AirAll &air [[buffer(2)]], constant Lamp *lamps [[buffer(3)]], constant Shadow *shadows [[buffer(4)]], constant uint *masks [[buffer(5)]], ThroughMaps t) {
    float4 base = t.color.sample(t.wrap, i.uv, bias(g.shift.z)) * m.color * float4(i.color, 1);
    if (m.glow.w > 0 && base.a < m.glow.w) discard_fragment();
    Point p;
    p.world = i.world;
    p.flat_n = normalize(i.normal);
    if (m.surface.w > 0 && !front) p.flat_n = -p.flat_n;
    p.n = relief(i, p.flat_n, m, t.normal, t.wrap, g.shift.z);
    float3 orm = t.orm.sample(t.wrap, i.uv, bias(g.shift.z)).rgb;
    p.color = base.rgb; p.rough = calmer(roughness(i, m, orm.g), dot(dfdx(p.n), dfdx(p.n)) + dot(dfdy(p.n), dfdy(p.n)));
    p.metal = saturate(max(m.surface.x * orm.b, i.params.x)); p.open = orm.r; p.leaf = p.cloth = p.earth = false; p.through = 0;
    p.glow = m.glow.rgb * t.glow.sample(t.wrap, i.uv, bias(g.shift.z)).rgb + base.rgb * i.params.z;
    // The less there is of it, the smoother it gets: glass, not gauze.
    if (i.params.w < 1) p.rough *= mix(0.12, 1.0, saturate(i.params.w * 2 - 1));
    LightMaps maps = { t.sun, t.lamps, t.around, t.brdf, t.soft, t.sharp, t.far, t.compare, t.clamp };
    const float3 light = light_on(p, i.at.xy, g, lamps, shadows, masks, maps, false, nullptr, float4(0), false, Arriving());
    if (i.params.w >= 1) return float4(air_before(g, air, shadows, t.sun, t.air, t.air_sunny, light, i.at.xyz), base.a);
    // Thin glass: what it mirrors is all there, and only its own colour is as weak as it says. From the side it mirrors more and lets less through.
    base.a *= saturate(i.params.w);
    p.color = 0; p.glow = 0; p.metal = 0;
    const float3 on_it = light_on(p, i.at.xy, g, lamps, shadows, masks, maps, false, nullptr, float4(0), false, Arriving());
    const float3 whole = light / max(1 - max3(light), 0.002), gleam = min(on_it / max(1 - max3(on_it), 0.002), whole);
    const float slant = 1 - saturate(abs(dot(p.n, normalize(g.eye.xyz - p.world * g.eye.w)))), mirrors = (0.04 + 0.96 * slant * slant * slant * slant * slant) * (1 - p.rough);
    const float solid = max(base.a + (1 - base.a) * mirrors, 0.004);
    const float3 all = ((whole - gleam) * base.a + gleam) / solid;
    return float4(air_before(g, air, shadows, t.sun, t.air, t.air_sunny, all / (1 + max3(all)), i.at.xyz), solid);
}

#endif
// ---------------------------------------------------------------- depth, marks and tags

struct Thin { float4 at [[position]]; float2 uv; uint tag [[flat]]; float4 color [[flat]]; float3 normal; };

static Thin thin_corner(float3 place, float3 normal, float2 uv, uint k, constant float4x4 &clip, constant Instance *all, constant uint *tags) {
    constant Instance &i = all[k & INDEX];
    Thin o;
    o.at = clip * float4(to_world(i, place), 1);
    o.uv = uv;
    o.tag = tags[k & INDEX];
    uint mark = k >> 30;
    o.color = mark ? float4(mark == 1, mark == 2, mark == 3, 1) : float4(i.normal[0].w, i.normal[1].w, i.normal[2].w, min(i.params.w, 1.0));
    o.normal = float3(dot(i.normal[0].xyz, normal), dot(i.normal[1].xyz, normal), dot(i.normal[2].xyz, normal));
    return o;
}
vertex Thin vs_thin(VIn v [[stage_in]], uint n [[instance_id]], constant float4x4 &clip [[buffer(0)]],
                    constant Instance *all [[buffer(1)]], constant uint *order [[buffer(2)]], constant uint *tags [[buffer(3)]]) {
    return thin_corner(v.place, v.normal, v.uv, order[n], clip, all, tags);
}
static void cut(Thin i, constant Material &m, texture2d<float> t, sampler s) {
    if (m.glow.w > 0 && covered(t.sample(s, i.uv).a * m.color.a, m.glow.w, i.uv, float2(t.get_width(), t.get_height()), 0) < 0.5) discard_fragment();
}
#define CUT_ARGS Thin i [[stage_in]], constant Material &m [[buffer(0)]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]

fragment void fs_depth() {}
fragment void fs_depth_cut(CUT_ARGS) {
    cut(i, m, t, s);
    // The shadow of glass has holes that the soft edge of shadows smooths away.
    if (i.color.a < 1) { const uint2 q = uint2(i.at.xy); const uint x = q.x ^ q.y; if (float((x & 1) << 3 | (q.y & 1) << 2 | (x & 2) | (q.y & 2) >> 1) + 0.5 >= i.color.a * 16) discard_fragment(); }
}
fragment uint fs_tag(Thin i [[stage_in]]) { return i.tag; }
fragment uint fs_tag_cut(CUT_ARGS) { cut(i, m, t, s); return i.tag; }

// Outlines have all the pixels of the finished picture, the depths may have fewer: so they are compared here, with some room.
struct Marks { float4 all [[color(0)]]; float4 seen [[color(1)]]; };
struct Behind { float4 rows; float4 size; };                 // from depth to metres; pixel to pixel of the depths, last pixel of them
static float metres(float4 rows, float z) { return abs((rows.x * z + rows.y) / (rows.z * z + rows.w)); }
static Marks marked(Thin i, constant Behind &b, depth2d<float> t) {
    float own = metres(b.rows, i.at.z), room = own * 0.004 + fwidth(own) * 2 / min(b.size.x, 1.0) + 0.002, away = 0;
    int2 p = int2(floor(i.at.xy * b.size.xy - 0.5));
    for (int k = 0; k < 4; k++) away = max(away, metres(b.rows, t.read(uint2(clamp(p + int2(k & 1, k >> 1), int2(0), int2(b.size.zw))))));
    return { i.color, own <= away + room ? i.color : float4(0) };
}
fragment Marks fs_mark(Thin i [[stage_in]], constant Behind &b [[buffer(1)]], depth2d<float> near [[texture(1)]]) { return marked(i, b, near); }
fragment Marks fs_mark_cut(CUT_ARGS, constant Behind &b [[buffer(1)]], depth2d<float> near [[texture(1)]]) { cut(i, m, t, s); return marked(i, b, near); }

fragment float4 fs_handle(Thin i [[stage_in]], constant Globals &g [[buffer(0)]]) {
    float3 n = normalize(i.normal), v = float3(g.view[0].z, g.view[1].z, g.view[2].z);
    float shade = i.color.a < 1 ? 1 : mix(0.72, 1.0, saturate(abs(dot(n, v)) * 1.3));   // just enough to read the form
    return float4(i.color.rgb * shade * i.color.a, i.color.a);
}

#if !defined(SURFACE_ONLY) && !defined(OWN_THROUGH)
// ---------------------------------------------------------------- lines and the grid

struct Flat { float4 at [[position]]; float4 color; };

vertex Flat vs_line(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], constant Segment *all [[buffer(1)]]) {
    constant Segment &s = all[n];
    float4 a = g.clip * float4(s.a.xyz, 1), b = g.clip * float4(s.b.xyz, 1);
    Flat o;
    o.at = float4(2, 2, 2, 1); o.color = 0;
    if ((a.z < 0 && b.z < 0) || s.a.w <= 0) return o;
    if (a.z < 0) a = mix(a, b, a.z / (a.z - b.z)); else if (b.z < 0) b = mix(b, a, b.z / (b.z - a.z));
    a.w = max(a.w, 1e-6); b.w = max(b.w, 1e-6);
    float2 along = (b.xy / b.w - a.xy / a.w) * g.size.xy;
    along = dot(along, along) > 1e-8 ? normalize(along) : float2(1, 0);
    float2 side = float2(-along.y, along.x);
    float thick = s.a.w * g.share.x, w = max(thick, 1.0f);
    bool end = k == 1 || k == 2 || k == 4;
    float across = (k == 0 || k == 1 || k == 3) ? -1 : 1;
    o.at = end ? b : a;
    o.at.xy += (side * across * w + along * (end ? 0.5 : -0.5)) * g.size.zw * o.at.w;
    o.color = s.color * float4(1, 1, 1, min(thick, 1.0f));
    return o;
}
fragment float4 fs_line(Flat i [[stage_in]]) { return float4(i.color.rgb / (1 + max3(i.color.rgb)), i.color.a); }
fragment float4 fs_line_top(Flat i [[stage_in]]) { return float4(i.color.rgb * i.color.a, i.color.a); }

struct Floor { float4 at [[position]]; float3 world; float reach [[flat]]; };

vertex Floor vs_grid(uint k [[vertex_id]], constant Globals &g [[buffer(0)]]) {
    bool flat_view = g.eye.w == 0;
    float3 back = -g.view[3].xyz;                            // the camera's place is the inverse of the view
    float3 mid = float3(dot(g.view[0].xyz, back), dot(g.view[1].xyz, back), dot(g.view[2].xyz, back));
    Floor o;
    o.reach = 70 + 14 * abs(mid.y);
    float far = flat_view ? 5000 + 20 * abs(mid.y) : o.reach * 3;
    float2 corner = float2((k == 1 || k == 2 || k == 4) ? 1 : -1, (k == 2 || k == 4 || k == 5) ? 1 : -1);
    o.world = float3(mid.x + corner.x * far, 0, mid.z + corner.y * far);
    // A little farther than a floor at the same height, which therefore hides it.
    float3 q = flat_view ? o.world - g.eye.xyz * 0.004 : mix(mid, o.world, 1.001);
    o.at = g.clip * float4(q, 1);
    return o;
}

// One family of parallel lines: how much of this pixel they cover. Lines fade before their cells get dense, and every
// tenth line is stronger as long as the nine between are there.
static float lines(float p, float w) {
    float sum = 0, finer = 0, cell = 1;
    for (int k = 0; k < 4; k++) {
        float wide = cell / w, there = k == 0 ? smoothstep(12.0, 40.0, wide) : smoothstep(8.0, 24.0, wide);
        float d = abs(fract(p / cell - 0.5) - 0.5) * wide;
        sum = max(sum, saturate(1.2 - d) * there * mix(0.3, 0.62, finer));
        finer = there;
        cell *= 10;
    }
    return sum;
}
fragment float4 fs_grid(Floor i [[stage_in]], constant Globals &g [[buffer(0)]]) {
    float2 p = i.world.xz, w = max(sqrt(dfdx(p) * dfdx(p) + dfdy(p) * dfdy(p)), 1e-6);
    float a = max(lines(p.x, w.x), lines(p.y, w.y));
    // Lines a little lighter than what is below the horizon, or darker when that is bright.
    float under = dot(g.ground.rgb, float3(0.2126, 0.7152, 0.0722));
    float3 c = float3(under < 0.4 ? 0.035 + under * 1.7 : under * 0.45);
    float2 axis = saturate(1.25 - abs(p) / w) * 0.5;         // x: on the z axis. y: on the x axis
    float glow = mix(0.3, 1.0, saturate(under * 8));
    if (axis.x > 0) { c = mix(c, float3(0.09, 0.28, 0.85) * glow, axis.x * 2); a = max(a, axis.x); }
    if (axis.y > 0) { c = mix(c, float3(0.80, 0.07, 0.09) * glow, axis.y * 2); a = max(a, axis.y); }
    if (g.eye.w > 0) {
        float3 to = g.eye.xyz - i.world;
        float d = length(to);
        a *= exp(-pow(d / i.reach, 2.0)) * saturate(abs(to.y) / d * 14);
        if (g.horizon.w > 0) a *= exp2(-d / g.horizon.w);
    } else a *= saturate(abs(g.eye.y) * 14);
    if (a < 0.002) discard_fragment();
    return float4(c / (1 + max3(c)), a);
}

// ---------------------------------------------------------------- whole-picture passes

vertex Full vs_full(uint k [[vertex_id]]) {
    float2 p = float2(k == 1 ? 3 : -1, k == 2 ? 3 : -1);
    return { float4(p, 1, 1), p };
}

// Tables that hold for every scene, drawn once: reflections of the sky by height and roughness (row 32: soft light)...
fragment float4 fs_around(Full i [[stage_in]]) {
    float y = clamp((i.at.x) / 128 * 2 - 1, -1.0, 1.0);
    int row = int(i.at.y);
    float3 n = float3(sqrt(1 - y * y), y, 0), up = abs(n.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0);
    float3 x = normalize(cross(up, n)), z = cross(n, x), sum = 0;
    float total = 0, r = max(row / 31.0, 0.03), a = r * r;
    for (uint k = 0; k < 2048; k++) {
        float2 u = float2((k + 0.5) / 2048, reverse_bits(k) * 2.3283064e-10);
        float phi = 2 * M_PI_F * u.y, c = row >= 32 ? sqrt(1 - u.x) : sqrt((1 - u.x) / (1 + (a * a - 1) * u.x)), s = sqrt(max(1 - c * c, 0.0));
        float3 h = x * (s * cos(phi)) + z * (s * sin(phi)) + n * c;
        float3 l = row >= 32 ? h : 2 * dot(n, h) * h - n;
        float w = row >= 32 ? 1 : dot(n, l);
        if (w > 0) { sum += sky_weights(clamp(l.y, -1.0, 1.0)) * w; total += w; }
    }
    return float4(sum / total, 1);
}
// ...and how much a surface reflects, by angle and roughness.
fragment float4 fs_brdf(Full i [[stage_in]]) {
    float nv = clamp(i.at.x / 64, 0.004, 0.9999), r = i.at.y / 64, a = r * r, x = 0, y = 0;
    float3 v = float3(sqrt(1 - nv * nv), 0, nv);
    for (uint k = 0; k < 1024; k++) {
        float2 u = float2((k + 0.5) / 1024, reverse_bits(k) * 2.3283064e-10);
        float phi = 2 * M_PI_F * u.y, c = sqrt((1 - u.x) / (1 + (a * a - 1) * u.x)), s = sqrt(max(1 - c * c, 0.0));
        float3 h = float3(s * cos(phi), s * sin(phi), c), l = 2 * dot(v, h) * h - v;
        float nl = l.z, vh = saturate(dot(v, h));
        if (nl <= 0) continue;
        float vis = 2 * nl / (nl * sqrt(nv * nv * (1 - a * a) + a * a) + nv * sqrt(nl * nl * (1 - a * a) + a * a));
        float w = vis * vh / max(c, 1e-4), f = pow(1 - vh, 5.0);
        x += (1 - f) * w; y += f * w;
    }
    return float4(x / 1024, y / 1024, 0, 1);
}

// ---------------------------------------------------------------- soft shade in corners

constant float REACH = 0.8, CREASE = 0.16;                   // metres

// How open the half ball over each pixel is, from the depths around it (after "Practical Realtime Strategies for
// Accurate Indirect Occlusion", Jimenez and others, 2016). 16 turns of the search lines repeat every 4 by 4 pixels.

// One line alone comes out above 1 or below it, depending on how the surface lies: only the average over many is right, so it may be cut at 1 only afterwards.
// `t` has the depth of every `step`th pixel, the first of them at `by`. c and n: the place and its normal, as the camera has them.
template <int SLICES, int STEPS, typename T> static float open_at(constant Globals &g, T t, int2 p, int step, int2 by, float3 c, float3 n) {
    int2 end = (int2(g.size.xy) - 1 - by) / step;
    bool flat_view = g.eye.w == 0;
    float3 v = flat_view ? float3(0, 0, 1) : normalize(-c);
    float wide = REACH * 0.5 * g.size.y / (g.unproject[1][1] * (flat_view ? 1 : max(-c.z, 0.01)));
    float limit = g.size.y * 0.16, reach = REACH * min(1.0, limit / wide);
    wide = min(wide, limit) / step;
    if (wide < 1.5) return 1;
    float turn = fract(float((((p.x + p.y) & 3) << 2) + (p.x & 3)) / 16 + g.shift.w), start = fract((float((p.y - p.x) & 3) + 0.5) / 4 + g.shift.w * 7.3), crease = max(CREASE, 3 * reach / wide);
    float2 sum = 0;
    const float3 across = normalize(float3(v.z, 0, -v.x)), upright = cross(v, across);
    LOOP for (int k = 0; k < SLICES; k++) {
        // Evenly around the way to the eye, not on the screen: towards the edges of a picture that is not the same, and a bare wall would look half shut.
        float a = (k + turn) * M_PI_F / SLICES;
        float3 along = across * cos(a) + upright * sin(a), side = cross(along, v), flat_n = n - side * dot(n, side);
        float2 way = normalize(flat_view ? along.xy : along.xy * -c.z + c.xy * along.z) * float2(1, -1);
        float len = max(length(flat_n), 1e-4), cn = clamp(dot(flat_n, v) / len, -1.0, 1.0);
        float bend = sign(dot(flat_n, along)) * acos(cn);
        float2 top = float2(cos(bend + M_PI_2_F), cos(bend - M_PI_2_F)), close = top;
        LOOP for (int s = 0; s < STEPS; s++) {
            float at = (s + start) / STEPS;
            int2 off = int2(round(way * max(at * at * wide, s + 1.0)));
            LOOP for (int e = 0; e < 2; e++) {
                const int2 to_q = p + (e ? -off : off), q = clamp(to_q, int2(0), end);
                float3 to = seen_from(g, q * step + by, deep_of(t, q)) - c;
                float far = length(to);
                // Pixels beside the line would make a surface that is seen from a flat angle hide itself: only what stands out of it counts.
                float h = dot(to, v) / max(far, 1e-5), counts = all(q == to_q) ? saturate(dot(to, n) / max(far, 1e-5) * 25 - 0.5) : 0.0;
                top[e] = max(top[e], mix(top[e], h, saturate(2 - 2 * far / reach) * counts));
                close[e] = max(close[e], mix(close[e], h, saturate(2 - 2 * far / crease) * counts));
            }
        }
        // Twice: how open it is, and how much of that is taken by what is very near. Light that goes round in a room hardly reaches into a crease.
        for (int e = 0; e < 2; e++) {
            float2 up = acos(clamp(e ? close : top, -1.0, 1.0));
            float h1 = bend + min(up.x - bend, M_PI_2_F), h2 = bend + max(-up.y - bend, -M_PI_2_F);
            sum[e] += len * 0.25 * ((-cos(2 * h1 - bend) + cn + 2 * h1 * sin(bend)) + (-cos(2 * h2 - bend) + cn + 2 * h2 * sin(bend)));
        }
    }
    sum /= SLICES;
    return sum.x * mix(1.0, min(sum.y, 1.0), 0.75);
}

fragment float4 fs_open(Full i [[stage_in]], constant Globals &g [[buffer(0)]], depth2d<float> t [[texture(0)]]) {
    int2 p = int2(i.at.xy), end = int2(g.size.xy) - 1;
    if (t.read(uint2(p)) >= 1) return 0.5;
    float3 c = seen_at(g, t, p);
    float3 r = seen_at(g, t, p + int2(1, 0)) - c, l = c - seen_at(g, t, p - int2(1, 0));
    float3 d = seen_at(g, t, p + int2(0, 1)) - c, u = c - seen_at(g, t, p - int2(0, 1));
    bool right = p.x == 0 || (p.x < end.x && abs(r.z) < abs(l.z)), below = p.y == 0 || (p.y < end.y && abs(d.z) < abs(u.z));
    return 0.5 * open_at<2, 7>(g, t, p, 1, int2(0), c, normalize(cross(below ? d : u, right ? r : l)));
}

// ---- the quick way for pictures of which many are put together: both at half the size. Each picture looks at another pixel of every 2 by 2,
// so the ones that were left out come later.
fragment float4 fs_small(Full i [[stage_in]], constant Globals &g [[buffer(0)]], depth2d<float> t [[texture(0)]]) {
    return t.read(uint2(min(int2(i.at.xy) * 2 + int2(g.share.zw), int2(g.size.xy) - 1)));
}
struct Quick { float4 b [[color(0)]]; float4 soft [[color(1)]]; float4 sharp [[color(2)]]; float4 a [[color(3)]]; };
struct QuickSun { float4 b [[color(0)]]; float4 soft [[color(1)]]; float4 sharp [[color(2)]]; };
struct QuickIn {
    texture2d<float> t [[texture(0)]];
    texture2d<float> ways [[texture(1)]];
    depth2d_array<float> atlas [[texture(2)]];
    texture2d<float> base [[texture(3)]];
    texture2d<float> soft [[texture(4)]];
    texture2d<float> sharp [[texture(5)]];
    texture2d<float> far [[texture(6)]];
    texture2d<uint> what [[texture(7)]];
    sampler s [[sampler(2)]];
    sampler clamp [[sampler(3)]];
};
// Shadows, how open the place is, and the light of the probes. fs_lit_quick puts them together again.
template <bool LAMPS> static Quick quick_at(float2 at, constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, thread const QuickIn &m) {
    texture2d<float> t = m.t, ways = m.ways;
    int2 h = int2(at), by = int2(g.share.zw), p = min(h * 2 + by, int2(g.size.xy) - 1);
    float z = t.read(uint2(h)).r;
    if (z >= 1) return { float4(1, 1, 1, 0.5), float4(0), float4(0), float4(1) };
    float4 w = ways.read(uint2(p));
    float3 seen = seen_from(g, p, z), n = unfold(w.zw), world = world_at(g, seen);
    float out[7] = { 1, 1, 1, 1, 1, 1, 1 };
    float wide = 1e9;
    if (LAMPS) shades_at<6, 8>(g, lamps, shadows, m.atlas, m.s, t, 2, by, world, n, m.what.read(uint2(p)).r >> 20 & 63, pattern(g, h), out, wide);
    Quick o = { float4(out[4], out[5], out[6], 0.5 * open_at<1, 6>(g, t, h, 2, by, seen, normalize((g.view * float4(n, 0)).xyz))), float4(0), float4(0), float4(out[0], out[1], out[2], out[3]) };
    if (g.field.x > 0) {
        float3 fine = unfold(w.xy), v = normalize(g.eye.xyz - world * g.eye.w);
        float rough = m.base.read(uint2(p)).a;
        ProbeMaps maps = { m.soft, m.sharp, m.far, m.clamp };
        Arriving c = probe_light(g, maps, world, n, fine, lobe(reflect(-v, fine), fine, rough * rough), shines(rough));
        o.soft = c.soft; o.sharp = c.sharp;
    }
    // In pixels of this size, up to 4, for fs_quick_smooth.
    o.sharp.w = min(wide / (4 * g.unproject[1][1] * g.size.w * (g.eye.w > 0 ? max(-seen.z, 1e-3) : 1)), 4.0);
    return o;
}
fragment Quick fs_quick(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lamp *lamps [[buffer(1)]], constant Shadow *shadows [[buffer(2)]], QuickIn m) {
    return quick_at<true>(i.at.xy, g, lamps, shadows, m);
}
fragment QuickSun fs_quick_sun(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lamp *lamps [[buffer(1)]], constant Shadow *shadows [[buffer(2)]], QuickIn m) {
    Quick q = quick_at<false>(i.at.xy, g, lamps, shadows, m);
    return { q.b, q.soft, q.sharp };
}
// The average over one 4 by 4 pattern, like fs_shades_smooth. Where the edge of a shadow is narrower than that, over less: the pictures that follow
// have the rest of the pattern.
fragment Shades fs_quick_smooth(Full i [[stage_in]], constant Globals &g [[buffer(0)]], texture2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]],
                                texture2d<float> a [[texture(2)]], texture2d<float> b [[texture(3)]], texture2d<float> sharp [[texture(4)]]) {
    int2 h = int2(i.at.xy), by = int2(g.share.zw), last = (int2(g.size.xy) - 1 - by) / 2;
    float own = t.read(uint2(h)).r;
    if (own >= 1) return { float4(1), float4(1) };
    float3 c = seen_from(g, h * 2 + by, own), n = (g.view * float4(unfold(ways.read(uint2(min(h * 2 + by, int2(g.size.xy) - 1))).zw), 0)).xyz;
    float slack = 0.004 * abs(c.z) + 0.004, total = 0, wide = sharp.read(uint2(h)).w / 4, narrow = 1.6 * (1 - wide) * (1 - wide), sums = 0;
    float4 sa = 0, sb = 0;
    for (int y = -2; y < 2; y++) for (int x = -2; x < 2; x++) {
        int2 q = clamp(h + int2(x, y), int2(0), last);
        float w = saturate(1.5 - abs(dot(n, seen_from(g, q * 2 + by, t.read(uint2(q)).r) - c)) / slack) + 1e-3;
        float v = w * exp(-narrow * float(x * x + y * y));
        sa += a.read(uint2(q)) * v; sb += b.read(uint2(q)) * float4(v, v, v, w); total += w; sums += v;
    }
    return { sa / sums, float4(sb.rgb / sums, saturate(2 * sb.a / total)) };
}
// The same without lamps: only how open the place is. Four numbers with one look each.
fragment float4 fs_quick_open(Full i [[stage_in]], constant Globals &g [[buffer(0)]], texture2d<float> t [[texture(0)]], texture2d<float> ways [[texture(1)]], texture2d<float> b [[texture(2)]]) {
    const int2 h = int2(i.at.xy), by = int2(g.share.zw), last = (int2(g.size.xy) - 1 - by) / 2;
    const float own = t.read(uint2(h)).r;
    if (own >= 1) return 1;
    const float3 c = seen_from(g, h * 2 + by, own), n = (g.view * float4(unfold(ways.read(uint2(min(h * 2 + by, int2(g.size.xy) - 1))).zw), 0)).xyz;
    const float slack = 0.004 * abs(c.z) + 0.004;
    const float2 one = 1 / float2(t.get_width(), t.get_height());
    float total = 0, sum = 0;
    for (int k = 0; k < 4; k++) {
        const int2 q = clamp(h + int2(k & 1, k >> 1) * 2 - 2, int2(0), max(last - 1, 0));
        const float2 uv = float2(q + 1) * one;
        const float4 z = t.gather(EXACT, uv), open = b.gather(EXACT, uv, int2(0), component::w);
        const int2 off[4] = { int2(0, 1), int2(1, 1), int2(1, 0), int2(0, 0) };             // in the order that gather has
        for (int j = 0; j < 4; j++) {
            const float w = saturate(1.5 - abs(dot(n, seen_from(g, (q + off[j]) * 2 + by, z[j]) - c)) / slack) + 1e-3;
            sum += open[j] * w; total += w;
        }
    }
    return float4(0, 0, 0, saturate(2 * sum / total));
}
// ---------------------------------------------------------------- many pictures into one

// Each picture is moved by a part of a pixel. What the last ones found is kept in the size of the finished picture and followed as the camera and
// the objects move; so edges get smooth and a picture with fewer pixels still gets all its detail.
struct Settle {
    float4x4 last_clip;                                      // of the last picture, not moved
    float4 rows, last_rows;                                  // from depth to metres
    float4 size;                                             // of the finished picture
    float4 last_size;                                        // pixels of the last picture. z: 1 when the memo says what shows as in its file. w: as how many pictures the past counts when it came from upscale.m, else 0
    float4 how;                                              // x: 1 when nothing moved, so all counts the same. y: the most that the past may count. z: 1 when there is a past. w: 1 when objects moved
};
struct Move { float4 rows[3]; };                             // from where an object is to where it was

static float4 many_moved(device const uint *raw, uint item, uint4 many);      // many.metal

// Where each pixel was one picture before. xy: from here to there, as a part of the picture, without the shift. z: how many metres in front of the camera it
// was then, 0 for the sky. w: 0 when it was behind the camera, else how much its past may count, 1 for what is stiff. It takes everything for stiff. What bends (water, bones) draws over it afterwards.
static float4 moved(Full i, constant Globals &g, constant Settle &k, constant Move *moves, device const uint *members, depth2d<float> near, texture2d<uint> what) {
    const uint2 at = uint2(i.at.xy);
    const float2 ndc = i.at.xy * g.size.zw * float2(2, -2) + float2(-1, 1);
    const float z = near.read(at);
    const float4 q = g.unproject * float4(ndc, z, 1);
    float3 world = z < 1 ? world_at(g, q.xyz / q.w) : world_way(g, q.xyz / q.w) * 1e4 + g.eye.xyz * g.eye.w;
    const uint id = z < 1 && (k.how.w > 0 || g.many.y) ? what.read(at).r & 0xfffff : 0;
    float trust = 1;
    if (g.many.y && id > g.many.x) { const float4 m = many_moved(members, id - 1, g.many); world -= m.xyz; trust = m.w; }
    else if (id > 0 && k.how.w > 0) { constant Move &m = moves[id - 1]; float4 h = float4(world, 1); world = float3(dot(m.rows[0], h), dot(m.rows[1], h), dot(m.rows[2], h)); }
    const float4 l = k.last_clip * float4(world, 1);
    if (l.w <= 0) return 0;
    return float4((l.xy / max(l.w, 1e-6) - ndc + g.shift.xy) * float2(0.5, -0.5), z < 1 ? clamp(metres(k.last_rows, l.z / l.w), 1e-3, 6e4) : 0, trust);
}
fragment float4 fs_move(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]], constant Move *moves [[buffer(2)]], device const uint *members [[buffer(3)]],
                        depth2d<float> near [[texture(0)]], texture2d<uint> what [[texture(1)]]) { return moved(i, g, k, moves, members, near, what); }
#endif
