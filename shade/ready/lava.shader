/// Glowing rock under a dark crust that breaks open. The crust drifts, and the cracks breathe.

/// How fast it flows, in metres per second. From 0 to 1.
speed: 0.04
/// How wide a piece of crust is, in metres. From 0.1 to 5.
size: 0.5
/// How much of it is open and glows. From 0 to 1.
open: 0.35
/// How bright the hot parts are. From 0 to 20.
heat: 4
/// The colour of the cold crust.
crust: #1c1715

Look surface(Look s, Place p, Settings my) {
    float3 q = p.at / my.size + float3(0, 0, p.time * my.speed / my.size);
    // The pieces are bent out of shape first: nothing in rock is straight.
    float4 bend = mountains(q * 1.7, 3, p.pixel / my.size * 1.7);
    float3 cell = cells(q + bend.xyz * 0.1);
    float4 rough = mountains(q * 5 + 40, 5, p.pixel / my.size * 5);

    float wide = mix(0.01, 0.24, my.open) * (0.65 + 0.7 * noise(q * 0.8 + p.time * 0.05));
    float border = cell.y + rough.w * 0.06;
    float crack = ramp(wide, wide * 0.1, border);            // 1 in the middle of a crack
    float rim = ramp(wide * 3, wide * 0.7, border);          // the edge that is still hot
    float hot = crack * (0.72 + 0.3 * noise(q * 3 + p.time * 0.12)) + rim * rim * 0.22 * (0.6 + rough.w);

    s.color = my.crust * (0.7 + 0.5 * cell.z + 0.6 * rough.w);
    s.color = mix(s.color, float3(0.02), crack);
    s.roughness = mix(0.62 + 0.25 * rough.w, 0.5, crack);
    s.normal = leaned(s.normal, p, rough.xyz * 5 / my.size, 0.045 * my.size * (1 - crack));
    s.open = mix(0.5, 1.0, ramp(0, wide * 4, border));
    s.glow = hot_color(max(hot, 0.0)) * my.heat;
    return s;
}
