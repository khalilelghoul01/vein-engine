// ---------------------------------------------------------------- the sky, and the air in front of far things

static float luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

// How much of top, horizon and ground is seen in a direction with this height.
static float3 sky_weights(float y) {
    if (y >= 0) { float t = 1 - pow(1 - y, 3.2); return float3(t, 1 - t, 0); }
    float t = 1 - pow(1 + y, 14.0);
    return float3(0, 1 - t, t);
}
// 0 by night, 1 by day. Straight above it is already dark at sunset: as long as the horizon is bright, it is still day, without stars and without a moon.
static float sky_day(constant Globals &g) { return max(smoothstep(0.008, 0.075, luma(g.top.rgb)), smoothstep(0.16, 0.34, luma(g.horizon.rgb))); }
// How low the sun is, 1 near the horizon, 0 high up and by night: its light goes through far more air then, and all of that throws it on, most of it straight ahead.
static float sun_low(constant Globals &g) { return g.sun_dir.w <= 0 ? 0 : smoothstep(-0.10, 0.02, g.sun_dir.y) * (1 - smoothstep(0.10, 0.45, g.sun_dir.y)) * sky_day(g); }
// The same as sky_weights for a direction. A low sun warms only a narrow band over the horizon, and that most on its own side: beside it the blue from above comes further down.
static float3 sky_beside(constant Globals &g, float3 w, float3 d) {
    const float low = sun_low(g);
    if (low <= 0) return w;
    if (d.y > 0) { const float t = pow(1 - d.y, mix(3.2, 7.0, low)); w = float3(1 - t, t, 0); }
    const float turned = dot(d.xz, g.sun_dir.xz) / max(length(d.xz) * length(g.sun_dir.xz), 1e-4), blue = w.y * 0.7 * low * (1 - smoothstep(0.55, 1.0, turned));
    return float3(w.x + blue, w.y - blue, w.z);
}
static float3 sky_color(constant Globals &g, float3 w) { return g.top.rgb * w.x + g.horizon.rgb * w.y + g.ground.rgb * w.z; }

static float hash31(float3 p) { p = fract(p * float3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yzx + 33.33); return fract((p.x + p.y) * p.z); }
static float wave(float2 p) {
    float2 i = floor(p), f = p - i;
    f = f * f * f * (f * (f * 6 - 15) + 10);
    return mix(mix(hash31(float3(i, 7)), hash31(float3(i + float2(1, 0), 7)), f.x), mix(hash31(float3(i + float2(0, 1), 7)), hash31(float3(i + 1, 7)), f.x), f.y);
}
// Several sizes of one noise, each turned against the last, so that no grid shows.
static float cloud_noise(float2 p, int sizes) {
    float sum = 0, k = 0.5;
    for (int n = 0; n < sizes; n++) { sum += wave(p) * k; k *= 0.5; p = float2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y) * 2.03 + 17.7; }
    return sum;
}

// Light of streets and windows that the haze sends back: most of it low, where one looks through more air.
static float3 lamplight(constant Globals &g, float y) { return g.lamplight.rgb * (y > 0 ? mix(1.7, 0.75, sqrt(y)) : 1.7 * exp(y * 6)); }

constant uint OVER_CLOUDS = 1, OVER_PICTURE = 2;               // the two lowest bits of counts.w, see `sky_over` in sky.c

// The soft light of the picture of a sky, as nine colours: what is even, what differs from side to side, and from quarter to quarter. The sun in it is taken out, that shines as a
// lamp does. See `sky_parted` in sky.c, which also multiplied them with the constants of these functions.
static float3 pictured_sum(constant Globals &g, float3 d, float3 bands) {
    const float turned = g.pictured[0].w, side = g.pictured[1].w;
    d = float3(d.x * turned - d.z * side, d.y, d.z * turned + d.x * side);
    constant float4 *c = g.pictured;
    return max(c[0].rgb * bands.x + (c[1].rgb * d.y + c[2].rgb * d.z + c[3].rgb * d.x) * bands.y
        + (c[4].rgb * (d.x * d.y) + c[5].rgb * (d.y * d.z) + c[6].rgb * (3 * d.z * d.z - 1) + c[7].rgb * (d.x * d.z) + c[8].rgb * (d.x * d.x - d.y * d.y)) * bands.z, 0.0) * g.top.w;
}
// From one direction, a little softened, or there would be dark rings around what is bright. And from the whole half ball around n.
static float3 pictured_light(constant Globals &g, float3 d) { return pictured_sum(g, d, float3(1, 0.85, 0.5)); }
static float3 pictured_soft(constant Globals &g, float3 n) { return pictured_sum(g, n, float3(1, 2.0 / 3, 0.25)); }
// What a rough mirror shows: the rougher, the more of the sides run into each other.
static float3 pictured_rough(constant Globals &g, float3 r, float rough) {
    const float a = rough * rough;
    return pictured_sum(g, r, float3(1, max(exp(-a * a), 2.0 / 3) * 0.95, max(exp(-4 * a * a), 0.25) * 0.8));
}

// The light of the sun, but no more than `most` of it. All three colors get less together: each one cut off alone makes a yellow evening sun of an orange one.
static float3 sun_light(constant Globals &g, float most) { return g.sun_color.rgb * min(1.0, most / max(max3(g.sun_color.rgb), 1e-4)); }
// The light around the sun: a wide soft part and narrow ones. Around a low sun it is narrower and brighter, so that there is gold near it and blue above.
static float sun_glow(constant Globals &g, float3 d) {
    if (g.sun_dir.w <= 0) return 0;
    float c = saturate(dot(d, g.sun_dir.xyz) * 0.5 + 0.5);
    const float low = sun_low(g);
    return mix(0.30, 0.05, low) * pow(c, mix(6.0, 9.0, low)) + mix(0.55, 0.8, low) * pow(c, 40.0) + mix(1.1, 6.0, low) * pow(c, mix(420.0, 300.0, low));
}
// What the sky sends down from a direction: like sky_seen, but the clouds are spread evenly, and the narrow light right around the sun, which a few rays
// would hit by chance, is left out. Without clouds and that light the shade would be as blue as the sky straight above, and a third darker than it looks up there.
static float3 cloud_light(constant Globals &g, float glow) {
    float white = luma(g.horizon.rgb);
    return mix(max(g.horizon.rgb, white), float3(white), 0.35) * 1.12 + sun_light(g, 1.5) * (0.05 + 0.5 * glow);
}
// How much of what comes from above comes from clouds.
static float cloud_share(constant Globals &g) { return (g.counts.w & 3) == 2 ? 0 : g.top.w < 0.35 ? g.top.w * 0.17 : 0.06 + (g.top.w - 0.35) * 0.55; }
static float3 sky_light(constant Globals &g, float3 d) {
    if ((g.counts.w & 3) == OVER_PICTURE) return pictured_light(g, d) + lamplight(g, d.y);
    float3 c = sky_color(g, sky_beside(g, sky_weights(d.y), d)) + lamplight(g, d.y);
    if (g.sun_dir.w <= 0) return c;
    float day = sky_day(g), k = saturate(dot(d, g.sun_dir.xyz) * 0.5 + 0.5), low = sun_low(g);
    const float glow = mix(0.30, 0.05, low) * pow(k, mix(6.0, 9.0, low)) + mix(0.55, 0.8, low) * pow(k, 40.0);
    c += sun_light(g, 1.5) * glow * mix(0.10, 0.22 + 0.9 * low, day) * smoothstep(-0.12, 0.10, d.y);
    return mix(c, cloud_light(g, glow), cloud_share(g) * day * smoothstep(0.012, 0.22, d.y));
}
// The same from the whole half ball around n, for places that no probe is near. `c`: what the three colours of the sky give there.
static float3 sky_light_on(constant Globals &g, float3 n, float3 c) {
    if ((g.counts.w & 3) == OVER_PICTURE) return (pictured_soft(g, n) + g.lamplight.rgb * (0.55 + 0.45 * n.y)) * (g.sun_dir.w > 0 ? g.sun_dir.w : 1);
    c += g.lamplight.rgb * (0.55 + 0.45 * n.y);
    if (g.sun_dir.w <= 0) return c;
    float day = sky_day(g), up = 0.5 + 0.5 * n.y, k = 0.5 + 0.5 * dot(n, g.sun_dir.xyz);
    return g.sun_dir.w * mix(c + sun_light(g, 1.5) * (0.045 * k * k * up * mix(0.45, 1.0, day)), cloud_light(g, 0.1), 0.92 * cloud_share(g) * day * up);
}
// The colour of air a long way off, which far things fade into: that of the horizon, brighter towards the sun, with a little of
// the sky above and of the ground below, so that it is never one flat colour.
static float3 haze_color(constant Globals &g, float3 d) {
    float3 c = sky_color(g, sky_beside(g, float3(0, 1, 0), d)) + lamplight(g, max(d.y, 0.0));
    c = mix(c, g.top.rgb, 0.50 * smoothstep(0.0, 0.9, d.y));
    c = mix(c, g.ground.rgb, 0.70 * smoothstep(0.0, 0.95, -d.y));
    float3 tint = g.horizon.rgb / max(max3(g.horizon.rgb), 1e-3);
    return c + sun_light(g, 1.2) * tint * sun_glow(g, normalize(float3(d.x, d.y * 0.75, d.z))) * 0.16;
}

// Metres of air as thick as at height 0 on a way of `far` metres that begins at the height of the eye and rises by `rise` per metre, when it gets thinner to a third every `high` metres.
static float air_way(float y, float rise, float far, float high) {
    const float x = rise * far / high;
    return exp(clamp(-y / high, -20.0, 2.0)) * far * (abs(x) < 1e-3 ? 1 - 0.5 * x : (1 - exp(-clamp(x, -20.0, 20.0))) / x);
}
// What the air between the eye and a thing does to its light: how much of it is `left`, and what the air itself throws in from the sun and the sky. Air takes more of the blue than
// of the red and is thin high up, the dust in it takes all alike and lies low, and fog lies as somebody wants. All of it ends in the colour of the horizon, so that nothing has an edge
// against the sky.
constant float3 AIR = float3(5.8e-6, 13.5e-6, 33.1e-6);
static float3 air_left(constant Globals &g, float3 d, float far) {
    float3 lost = 0;
    if (g.air.x > 0 && g.wet[0].w <= 0) lost = AIR * (g.air.y * air_way(g.eye.y, d.y, far, 8000)) + g.air.x * air_way(g.eye.y, d.y, far, 1200);
    if (g.horizon.w > 0) lost += 0.6931 / g.horizon.w * (g.air.z > 0 ? air_way(g.eye.y, d.y, far, g.air.z * 1.4427) : far);
    return exp(-lost);
}
static bool airy(constant Globals &g, float far) { return g.eye.w > 0 && (g.horizon.w > 0 || (g.air.x > 0 && far > 8)); }
// `d`: from the eye to the thing, length 1.
static float3 through_air(constant Globals &g, float3 light, float3 d, float far) {
    if (!airy(g, far)) return light;
    return mix(haze_color(g, d), light, air_left(g, d, far));
}
// The same as one number, for what is thin itself: how much is lost.
static float fogged(constant Globals &g, float3 d, float far) { return airy(g, far) ? 1 - air_left(g, d, far).g : 0; }

// Stars: at most one in each cell of a grid on the ball, a few of them bright, none of them blinking.
static float3 stars(float3 d, float pixel) {
    float3 q = d * 90, cell = floor(q), side = select(float3(-1), float3(1), fract(q) > 0.5), sum = 0;
    for (int n = 0; n < 8; n++) {
        float3 at = cell + side * float3(n & 1, (n >> 1) & 1, n >> 2);
        float r = hash31(at);
        if (r < 0.93) continue;
        float3 away = d - normalize(at + 0.25 + 0.5 * float3(hash31(at + 11.3), hash31(at + 27.1), hash31(at + 51.9)));
        float bright = 0.05 + 0.95 * pow((r - 0.93) / 0.07, 5.0), wide = max(pixel * 0.75, 0.0007);
        sum += bright * exp(-dot(away, away) / (wide * wide)) * min(1.0, 0.0015 / wide) * mix(float3(1.08, 0.95, 0.82), float3(0.82, 0.92, 1.1), hash31(at + 83.7));
    }
    return sum;
}

// ---- what lies over it, see sky_map.metal

constant float SKY_FOOT = 256, SKY_TABLE = 64, SKY_HIGH = 1024, QUICK_AT = 1024, QUICK_WIDE = 1024, QUICK_HIGH = 256;
constexpr sampler ALL_AROUND(filter::linear, s_address::repeat, t_address::clamp_to_edge);

// The lowest rows of a map have the table of fs_brdf, which it takes the place of.
static float2 table_at(constant Globals &g, texture2d<float> t, float2 at) {
    if (g.counts.w == 0) return at;
    const float2 all = float2(t.get_width(), t.get_height());
    return (clamp(at * SKY_TABLE, 0.5, SKY_TABLE - 0.5) + float2(0, all.y - SKY_FOOT)) / all;
}
static float4 pictured_at(texture2d<float> map, float2 uv) {
    const float high = float(map.get_height()), own = high - SKY_FOOT;
    return map.sample(ALL_AROUND, float2(uv.x, clamp(uv.y * own, 0.5, own - 0.5) / high), level(0));
}
// One of up to three maps of clouds that share a texture: 0 and 1 lie below each other, 2 is a small one beside the table, made in no time.
static float4 cloud_at(texture2d<float> map, float2 uv, uint which) {
    const float2 all = float2(map.get_width(), map.get_height());
    if (which < 2) return map.sample(ALL_AROUND, float2(uv.x, (which * SKY_HIGH + clamp(uv.y * SKY_HIGH, 0.5, SKY_HIGH - 0.5)) / all.y), level(0));
    return map.sample(ALL_AROUND, (float2(QUICK_AT + 1 + fract(uv.x) * QUICK_WIDE, all.y - SKY_FOOT + clamp(uv.y * QUICK_HIGH, 0.5, QUICK_HIGH - 0.5))) / all, level(0));
}
// Clouds are only above. Towards the horizon they are small, there the map is finer. Straight ahead, negative z, is in the middle.
static float2 cloud_uv(float3 d, float turn) { return float2(0.5 + (atan2(d.x, -d.z) + turn) / (2 * M_PI_F), pow(asin(clamp(d.y, 0.0, 1.0)) / M_PI_2_F, 0.65)); }
static float2 pictured_uv(float3 d, float turn) { return float2(0.5 + (atan2(d.x, -d.z) + turn) / (2 * M_PI_F), acos(clamp(d.y, -1.0, 1.0)) / M_PI_F); }

constant float EARTH = 6360e3;                                // metres. Clouds follow the bend of the earth, or they would never end
constant float CLOUD_THROWN = 0.22;                           // light that was thrown about once inside a cloud goes so much farther

// The way of a ray to a shell around the earth at this height.
static float cloud_shell(float up, float high) { const float b = EARTH * up; return sqrt(b * b + 2 * EARTH * high + high * high) - b; }
static float cloud_phase(float c, float g) { const float d = 1 + g * g - 2 * g * c; return (1 - g * g) / (d * sqrt(d)); }     // 1 is evenly to all sides

// The light of a cloud, from what the map says of it. rgb: its light, a: how much of the sky behind it comes through.
static float4 clouds_lit(constant Globals &g, float4 m, float3 d) {
    const float there = 1 - m.a;
    if (there < 1e-3) return float4(0, 0, 0, 1);
    float3 light = (g.top.rgb * 0.75 + g.horizon.rgb * 0.35) * m.y + (g.horizon.rgb * 0.38 + g.ground.rgb * 0.35) * m.z;
    if (g.sun_dir.w > 0) {
        // Each time it is thrown about inside, light goes farther, and more evenly to all sides.
        const float c = dot(d, g.sun_dir.xyz), tau = -log(clamp(m.x / there, 1e-4, 1.0)) / CLOUD_THROWN;
        float in = 0, a = 0.30, b = 1, e = 1;
        for (int n = 0; n < 3; n++) { in += a * mix(cloud_phase(c, 0.80 * e), cloud_phase(c, -0.25 * e), 0.45) * exp(-tau * b); a *= 0.55; b *= CLOUD_THROWN; e *= 0.5; }
        in *= mix(1 - exp(-tau * 2.2 - 0.35), 1.0, 0.35 + 0.35 * saturate(c));          // an edge that has nothing behind it throws little back
        light += sun_light(g, 4.0) * (in * there * smoothstep(-0.14, -0.015, g.sun_dir.y) * mix(0.4, 1.0, sky_day(g)));   // by night it is a moon
    }
    // Far ones fade into the air before them.
    const float clear = exp(-max(cloud_shell(d.y, 2400) - 6000, 0.0) / 34000);
    return float4(light * clear + sky_color(g, sky_beside(g, sky_weights(d.y), d)) * (there * (1 - clear)), m.a);
}

// What the clouds in this direction let through and send on, as they are at this moment.
static float4 clouds_now(constant Globals &g, texture2d<float> map, float3 d) {
    const float2 uv = cloud_uv(d, g.sun_color.w);
    const float4 m = cloud_at(map, uv, g.counts.w >> 2 & 3);
    return g.counts.w >> 8 ? mix(m, cloud_at(map, uv, g.counts.w >> 4 & 3), (g.counts.w >> 8) / 255.0) : m;
}
// Shafts: a low sun shines through the gaps between clouds, and behind each cloud its light is missing in the air. How much more or less of it there is in this direction,
// around 1: by what the clouds let through on the line from the sun to there.
static float sun_shafts(constant Globals &g, texture2d<float> map, float3 d) {
    const float low = sun_low(g), near = dot(d, g.sun_dir.xyz);
    if (low <= 0 || near < 0.6 || (g.counts.w & 3) != OVER_CLOUDS) return 1;
    float open = 0, total = 0;
    for (int k = 0; k < 9; k++) {
        const float t = (k + 0.5) / 9;
        const float3 p = normalize(mix(g.sun_dir.xyz, d, t));
        if (p.y > 0.02) { open += clouds_now(g, map, p).a; total += 1; }
    }
    if (total == 0) return 1;
    return mix(1.0, mix(0.55, 1.35, smoothstep(0.1, 0.9, open / total)), low * smoothstep(0.6, 0.85, near));
}

// What is seen where nothing is. `map`: what is bound for the table of fs_brdf. `pixel`: the angle of one pixel. Without `fine`, what is too small for a reflection is left out.
static float3 sky_seen(constant Globals &g, texture2d<float> map, float3 d, float pixel, bool fine) {
    bool hazy = g.horizon.w > 0;
    float3 w = sky_weights(d.y);
    if (d.y < 0 && hazy) { float t = 1 - pow(1 + d.y, 3.0); w = float3(0, 1 - t, t); }
    float3 c = sky_color(g, sky_beside(g, w, d));
    float day = sky_day(g), dark = 1 - day, up = smoothstep(-0.004, 0.02, d.y);
    if (dark > 0 && d.y > 0 && fine) {                       // in the dusk they come one after the other, as it gets dark above
        const float few = 1 - smoothstep(0.004, 0.020, luma(g.top.rgb));
        c += max(stars(d, pixel) - 0.25 * (1 - few), 0.0) * 0.14 * dark * few * smoothstep(0.02, 0.35, d.y);
    }
    if (g.sun_dir.w > 0 && g.eye.w > 0) {
        float3 sun = g.sun_color.rgb, tint = sun / max(max3(sun), 1e-4);
        const float full = saturate(max3(sun) * mix(120.0, 6.0, day));         // a moon that comes out of the dusk
        float r = length(d - g.sun_dir.xyz);                 // about the angle
        if (dark > 0 && fine) {                              // by night the same light comes from a moon
            float size = 0.021, edge = max(pixel, 0.0006), inside = 1 - smoothstep(size - edge, size + edge, r);
            if (inside > 0) {
                float3 x = normalize(cross(float3(0, 1, 0.01), g.sun_dir.xyz)), y = cross(g.sun_dir.xyz, x);
                float2 p = float2(dot(d, x), dot(d, y)) / size;
                float seas = smoothstep(0.42, 0.62, cloud_noise(p * 1.7 + 3.4, 4)), round = sqrt(saturate(1 - dot(p, p)));
                c = mix(c, mix(float3(1), tint, 0.35) * mix(1.0, 0.62, seas) * mix(0.72, 1.0, round) * 1.05, inside * dark * up * full);
            }
            c += tint * full * dark * up * (0.004 * exp(-r * 9) + 0.012 * exp(-max(r - size, 0.0) * 60)) * (1 - inside);
        }
        c += sun * day * up * 14 * smoothstep(0.0155, 0.0135, r);
        c += sun_light(g, 1.5) * sun_glow(g, d) * (fine ? sun_shafts(g, map, d) : 1.0) * mix(0.10, 0.22 + 0.9 * sun_low(g), day) * smoothstep(-0.12, 0.10, d.y);
    }
    const uint over = g.counts.w & 3;
    if (over == OVER_CLOUDS && d.y > 0) {
        const float4 lit = clouds_lit(g, clouds_now(g, map, d), d);
        c = c * lit.a + lit.rgb;
    }
    if (over == OVER_PICTURE) {
        c = pictured_at(map, pictured_uv(d, g.sun_color.w)).rgb;
        if (!fine && g.pictured[2].w > 0) c *= min(1.0, g.pictured[2].w / max(luma(c), 1e-4));       // its sun shines as a lamp does, and what mirrors would have it twice
        c *= g.top.w;
    }
    c += lamplight(g, d.y);
    // Haze lies low: thinner higher up, and at the horizon nothing is seen through it, neither a cloud nor the end of the land, so that no line is left there.
    // Under the horizon lies ground without an end, behind as much air as there is between.
    if (d.y < 0 && !hazy && g.air.x > 0 && over != OVER_PICTURE) return through_air(g, c, d, max(g.eye.y, 2.0) / max(-d.y, 1e-4));
    float low = hazy ? 1 - exp2(-24 / (abs(d.y) * g.horizon.w + 3)) : over == OVER_PICTURE ? 0 : max(exp(-abs(d.y) * 18) * 0.35, g.air.x > 0 ? exp(-abs(d.y) * 90) : 0.0);
    return mix(c, haze_color(g, d), saturate(low));
}
