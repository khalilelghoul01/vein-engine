/// Stone that has lain in the sea for a long time: what lives on it covers it in patches, pink crusts, orange sponge and green weed, and bare stone shows between.

/// The bare stone.
stone: #8c8371
/// How much of it is covered. From 0 to 1.
covered: 0.5
/// How large the patches are, in metres. From 0.05 to 5.
size: 0.32
/// How bright what grows on it is. From 0 to 2.
bright: 1
/// How colourful what grows on it is: 0 is mud, rust and dull weed, 1 the pink and orange of a reef in the sun. From 0 to 1.
colourful: 1
/// How deep its relief is. From 0 to 2.
relief: 1

Look surface(Look s, Place p, Settings my) {
    float3 q = p.at / my.size + p.chance * 37;
    float fine = p.pixel / my.size;
    float4 big = mountains(q * 0.9, 3, fine * 0.9), small = mountains(q * 5 + 20, 4, fine * 5), grain = 0;
    // What is finer than a pixel is not worked out at all.
    if (fine * 26 < 0.9) grain = mountains(q * 26 + 7, 3, fine * 26);
    float up = s.normal.y;

    // Holes that mussels and worms have made.
    float hole = 0;
    if (fine < 0.12) {
        float3 pits = cells(q * 6 + small.xyz * 0.03);
        hole = ramp(0.34, 0.12, pits.x) * step(0.45, pits.z) * ramp(0.12, 0.02, fine);
    }

    float3 c = my.stone * (0.55 + 0.8 * small.w + 0.45 * big.w + 0.9 * grain.w);
    c = mix(c, c * float3(0.55, 0.62, 0.42), ramp(0.1, 0.6, big.w + 0.5 * small.w + 0.25));

    float wobble = 0.5 * small.w + 0.22 * grain.w, edge = 0.10 + fine, less = 1.05 - 1.25 * my.covered;
    float turf  = ramp(less, less + 0.45, 0.50 + 0.45 * up + 0.7 * big.w + wobble);
    float crust = ramp(less + 0.10, less + 0.10 + edge, 0.62 * noise(q * 0.8 + 41) + wobble + 0.38);
    float pale  = ramp(less + 0.30, less + 0.30 + edge, 0.75 * noise(q * 1.3 + 73) + wobble + 0.30);
    float wine  = ramp(less + 0.24, less + 0.24 + edge, 0.8 * noise(q * 1.1 + 11) + wobble + 0.30 - 0.25 * up);
    float fire  = ramp(less + 0.38, less + 0.38 + edge, 0.9 * noise(q * 1.5 + 97) + wobble + 0.28 - 0.30 * up);
    c = mix(c, mix(float3(0.045, 0.05, 0.015), float3(0.21, 0.19, 0.06), saturate(0.5 + grain.w + 0.5 * small.w)), turf * 0.85);
    c = mix(c, mix(float3(0.13, 0.062, 0.050), float3(0.33, 0.14, 0.19), my.colourful) * (0.7 + 1.3 * grain.w + 0.7 * small.w), crust * 0.9);
    c = mix(c, mix(float3(0.17, 0.155, 0.105), float3(0.31, 0.27, 0.19), my.colourful) * (0.75 + 1.2 * grain.w), pale * 0.9);
    c = mix(c, mix(float3(0.075, 0.030, 0.028), float3(0.19, 0.045, 0.075), my.colourful) * (0.8 + 0.8 * grain.w), wine * 0.95);
    c = mix(c, mix(float3(0.23, 0.085, 0.025), float3(0.58, 0.17, 0.03), my.colourful) * (0.8 + 0.7 * grain.w), fire * 0.95);
    float grown = max(max(crust, pale), max(wine, fire));

    s.color = max(c, 0) * my.bright * (1 - 0.8 * hole);
    s.normal = leaned(s.normal, p, big.xyz * 0.9 / my.size, my.size * 0.10 * my.relief);
    s.normal = leaned(s.normal, p, small.xyz * 5 / my.size, my.size * 0.075 * my.relief);
    s.normal = leaned(s.normal, p, grain.xyz * 26 / my.size, my.size * 0.016 * my.relief * (1 + grown));
    s.roughness = 0.9 - 0.25 * max(fire, wine);
    s.metallic = 0;
    s.open = saturate(0.75 + 0.55 * small.w + 0.3 * big.w) * (1 - 0.7 * hole);
    return s;
}
