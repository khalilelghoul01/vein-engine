/// Timber that has lain in the sea for a long time: grey and brown along its grain, split and eaten by worms, with weed on what looks up and rust where nails were.

/// The wood itself.
wood: #5a4632
/// How much weed and crust lies on it. From 0 to 1.
covered: 0.5
/// How large the patches are, in metres. From 0.05 to 5.
size: 0.5
/// How bright it is. From 0 to 2.
bright: 1
/// Whether the model is a heap of planks that says how each of them lies.
heap: false

Look surface(Look s, Place p, Settings my) {
    // The model gives the way across a plank in uv.x and along it in uv.y, both in metres. In a heap it says how each plank lies: how far it is turned, and how steep it is.
    float2 g = p.uv;
    float3 across = 0;
    if (my.heap) {
        float3 along = float3(cos(p.uv.x) * cos(p.uv.y), sin(p.uv.y), sin(p.uv.x) * cos(p.uv.y));
        across = float3(-sin(p.uv.x), 0, cos(p.uv.x));
        g = float2(dot(p.at, across) + dot(p.at, cross(along, across)), dot(p.at, along));
    }
    float fine = ramp(0.012, 0.002, p.pixel);
    float3 q = p.at / my.size + p.chance * 37;
    float4 big = mountains(q, 3, p.pixel / my.size), small = mountains(q * 6 + 20, 4, 6 * p.pixel / my.size);
    float bend = 0.03 * small.w;
    float grain = noise(float3((g.x + bend) * 70, g.y * 2.2, p.chance * 9 + floor(g.y / 3.1))) * 0.6 + noise(float3((g.x + bend) * 190, g.y * 5, 4)) * 0.4;
    float split = 0, hole = 0, ridge = 0;
    if (fine > 0) {
        split = ramp(0.16, 0.05, abs(noise(float3((g.x + bend) * 26, g.y * 0.8, 7 + p.chance * 5)) * 2 - 1)) * ramp(0.45, 0.7, noise(q * 2 + 9)) * fine;
        float3 worm = cells(q * float3(14, 14, 14) * my.size);
        hole = ramp(0.22, 0.10, worm.x) * step(0.7, worm.z) * fine;
        // Its grain stands out a little, so that light from the side finds it.
        float left = noise(float3((g.x + bend - 0.0012) * 70, g.y * 2.2, p.chance * 9 + floor(g.y / 3.1)));
        ridge = (noise(float3((g.x + bend + 0.0012) * 70, g.y * 2.2, p.chance * 9 + floor(g.y / 3.1))) - left) / 0.0024 * fine;
    }

    float3 c = my.wood * (0.62 + 0.30 * big.w + 0.35 * small.w);
    c *= mix(1.0, 0.55 + 0.95 * grain, 0.35 + 0.65 * fine);
    c = mix(c, float3(dot(c, float3(0.33))) * float3(1.02, 1.02, 0.95), 0.35 * ramp(0.3, 0.8, noise(q * 0.9 + 5)));

    float up = s.normal.y;
    float weed = ramp(0.95 - my.covered, 1.35 - my.covered, 0.42 + 0.42 * up + 0.6 * big.w + 0.45 * small.w);
    float crust = ramp(1.05 - my.covered, 1.13 - my.covered, 0.65 * noise(q * 2.3 + 41) + 0.5 * small.w + 0.12);
    float rust = ramp(1.12 - my.covered, 1.3 - my.covered, 0.8 * noise(q * float3(1.5, 0.8, 1.5) + 90) + 0.4 * small.w + 0.05);
    c = mix(c, float3(0.16, 0.055, 0.020) * (0.6 + 0.9 * grain), rust * 0.75);
    c = mix(c, float3(0.17, 0.155, 0.12) * (0.7 + 0.9 * small.w), crust * 0.7);
    c = mix(c, mix(float3(0.030, 0.034, 0.012), float3(0.115, 0.115, 0.038), saturate(0.45 + 1.2 * small.w)), weed * 0.9);
    c *= (1 - 0.85 * split) * (1 - 0.8 * hole);

    s.color = max(c, 0) * my.bright;
    s.normal = leaned(s.normal, p, big.xyz / my.size, my.size * 0.03);
    s.normal = leaned(s.normal, p, small.xyz * 6 / my.size, my.size * (0.022 + 0.06 * weed));
    s.normal = leaned(s.normal, p, across * ridge, 0.004 * (1 - 0.7 * weed));
    s.roughness = 0.92;
    s.metallic = 0;
    s.open = saturate(0.8 + 0.4 * small.w) * (1 - 0.6 * split);
    return s;
}
