/// A crystal that glows from inside and breathes slowly.

/// The colour of its light.
light: #3aa0ff
/// The colour where it is dark.
deep: #06102c
/// How bright it is. From 0 to 20.
bright: 2.2
/// Breaths in a second. From 0 to 4.
breath: 0.22
/// How many veins run through it. From 0 to 1.
veins: 0.6

Look surface(Look s, Place p, Settings my) {
    // The look goes on inside, bent as glass bends it, and meets two layers.
    float3 way = normalize(on_thing(p, refract(-p.eye, normalize(p.normal), 1 / 1.5)));
    float3 near = p.at + way * 0.05, far = p.at + way * 0.16;
    float fine = p.pixel * 8;

    float veil = 0.5 + 0.5 * noise(far * 5 + float3(0, -p.time * 0.06, 0));
    float thin = ramp(0.05 + fine, 0.0, abs(noise(near * 11))) * 0.5 + ramp(0.07 + fine, 0.0, abs(noise(far * 7 + 4)));
    float core = square(p.facing) * (0.25 + 0.75 * veil);
    float edge = pow(1 - p.facing, 3);

    // The breath goes through a group like a wave.
    float own = p.world.x * 0.35 + p.world.z * 0.2;
    float pulse = 0.72 + 0.28 * sin((p.time * my.breath + own) * 6.283);
    float up = ramp(-0.1, 0.9, p.at.y);                        // the light is in its foot

    s.color = mix(my.deep, my.light, 0.15 + 0.35 * core);
    s.metallic = 0;
    s.roughness = 0.1 + 0.12 * veil;
    s.glow = my.light * my.bright * pulse * (core * (0.75 - 0.5 * up) + my.veins * thin * 0.7 * (1 - 0.5 * up) + edge * 0.35);
    return s;
}
