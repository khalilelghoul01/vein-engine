// ---------------------------------------------------------------- things that are painted in two tones with a line around them, as in a drawn film. `drawn` in custom_words.metal
// In `what` of fs_thing stands DRAWN in place of how metallic, and eight times the width of the line in place of how open. `glow` is the tone away from the light.

// How much line there is on a pixel: where something else begins behind it, or the form goes on farther back.
static float drawn_line(constant Globals &g, int2 at, float wide, float3 seen, float3 n, uint item, depth2d<float> near, texture2d<float> ways, texture2d<uint> what) {
    const int2 last = int2(g.size.xy) - 1;
    const float deep = -seen.z, one = deep * g.unproject[1][1] * 2 * g.size.w, slope = max(dot(n, normalize(-seen)), 0.15);
    float line = 0;
    for (int k = 0; k < 8; k++) {
        const float turn = k * 0.785398 + 0.39;
        const int2 q = clamp(at + int2(round(float2(cos(turn), sin(turn)) * wide)), int2(0), last);
        const float z = near.read(uint2(q));
        const float there = z >= 1 ? 1e6 : -seen_from(g, q, z).z, step = there - deep;
        const bool other = (what.read(uint2(q)).r & 0xfffffu) != item;
        // Only the nearer one gets the line, or it would be twice as wide. Where it stands on something, both are equally near.
        if (other ? step > -one * wide * 2 / slope : step > one * wide * 3 / slope + 0.02 * deep) line = 1;
        else if (!other && dot(unfold(ways.read(uint2(q)).zw), n) < 0.6 && step >= -one * wide * 0.5) line = max(line, 0.75);
    }
    return line;
}

static float4 drawn_on(thread const Point &p, uint k, uint2 at, float3 seen, constant Globals &g, constant Lamp *lamps, constant Shadow *shadows, constant uint *masks, thread const LightMaps &t,
                       thread const float *shades, bool known, Arriving c, depth2d<float> near, texture2d<float> ways, texture2d<uint> what) {
    const float3 v = normalize(g.eye.xyz - p.world * g.eye.w), n = p.n, dark = p.glow;
    const float deep = -seen.z, shine = p.rough < 0.6 ? mix(0.995, 0.9, p.rough / 0.6) : 2;
    float3 light = 0, spark = 0;
    float most = 0;
    for (uint q = 0; q < g.counts.x; q++) {
        const float3 to = -lamps[q].dir.xyz;
        const float on = smoothstep(0.02, 0.06, dot(n, to)) * (lamps[q].extra.y >= 0 ? smoothstep(0.35, 0.65, shades[0]) : 1);
        light += lamps[q].color.rgb * on * 0.8; most = max(most, on);
        spark += lamps[q].color.rgb * on * smoothstep(shine, shine + 0.004, dot(n, normalize(to + v)));
    }
    if (g.counts.y > 0) {
        const uint2 tile = min(uint2(float2(at) * g.size.zw * float2(g.tiles.xy)), g.tiles.xy - 1);
        const uint bin = uint(clamp(log2(max(deep, 0.1) * 10) * 4.5, 0.0, float(g.tiles.z - 1)));
        for (uint w = 0; w < 2; w++) {
            uint mask = masks[(g.tiles.z + tile.y * g.tiles.x + tile.x) * 2 + w] & masks[bin * 2 + w];
            while (mask) {
                const uint q = ctz(mask) + w * 32;
                mask &= mask - 1;
                const Lamp l = lamps[g.counts.x + q];
                float3 to; float d;
                float fade = lamp_reach(l, p.world, to, d);
                if (fade <= 0) continue;
                float free = 1;
                if (l.extra.z > 0.5) free = shades[int(l.extra.z)];
                else if (l.extra.y >= 0) free = lamp_shadow(shadows, t.lamps, t.compare, l, p.world, p.flat_n, to, d);
                const float on = smoothstep(0.02, 0.06, dot(n, to)) * smoothstep(0.35, 0.65, free);
                light += l.color.rgb * fade * on * 0.8; most = max(most, on * saturate(fade * 4));
                spark += l.color.rgb * fade * on * smoothstep(shine, shine + 0.004, dot(n, normalize(to + v)));
            }
        }
    }
    // The soft light is the same all over the thing, or there would be a third tone.
    float3 soft = sky_color(g, t.around.sample(t.clamp, float2(0.8, 32.5 / 33), level(0)).rgb);
    if (g.field.x > 0) {
        if (!known) { const ProbeMaps m = { t.soft, t.sharp, t.far, t.clamp }; c = probe_light(g, m, p.world, p.flat_n, n, n, true); }
        soft = mix(soft, c.soft.rgb, c.soft.a);
    }
    float3 all = (p.color * light + mix(dark, p.color, most) * soft + spark * 0.6) * water_day(g, p.world).left;
    const float wide = float(k >> 26) / 8;
    if (wide > 0) all *= 1 - 0.96 * drawn_line(g, int2(at), wide, seen, p.flat_n, k & 0xfffffu, near, ways, what);
    all = min(max(mix(all, haze_color(g, -v), fogged(g, distance(g.eye.xyz, p.world))), 0), 500);
    return float4(all / (1 + max3(all)), 1);
}
