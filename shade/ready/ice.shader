/// A block of ice: clear and blue inside, with white cracks and bubbles in it, and frost where it is old.

see-through

/// The colour deep inside.
tint: #8fcfe6
/// How many cracks there are. From 0 to 1.
cracks: 0.5
/// How much frost lies on it. From 0 to 1.
frost: 0.25
/// How large the pieces between the cracks are, in metres. From 0.05 to 2.
size: 0.4

Look surface(Look s, Place p, Settings my) {
    float3 q = p.at / my.size;
    float fine = p.pixel / my.size;
    float4 worn = mountains(q * 1.4, 2, fine * 1.4), grain = mountains(q * 11, 1, fine * 11) * 1.4;

    // The look goes on inside, bent as ice bends it, and meets cracks at two depths. The deeper, the more the ice has taken away of them.
    float3 way = normalize(on_thing(p, refract(-p.eye, normalize(p.normal), 1 / 1.31)));
    float white = 0;
    for (int k = 0; k < 2; k++) {
        float3 r = q * 1.15 + way * (0.08 + 0.5 * k) + k * 5.3;
        float4 h = hills(r + worn.xyz * 0.06);
        // A crack is a sheet that one sees at a slant: a veil with feathers in it, bright at its rim and gone further in, and it ends somewhere.
        float far = h.w / max(length(h.xyz), 0.5);
        if (far < -0.02 || far > 0.34) continue;
        float there = ramp(-0.05, 0.4, noise(r * 1.3 + 8));
        float feather = 0.45 + 0.55 * saturate(0.5 + 1.6 * noise(r * float3(7, 19, 7) + far * 9));
        float rim = ramp(0.006 + fine, 0.0, abs(far)) * (0.15 + 0.5 * feather);
        float veil = far > 0 ? square(1 - far / 0.34) * 0.55 * feather : 0;
        white += (rim + veil) * there * (1.0 - 0.3 * k);
    }
    // Air that froze last is a milky cloud of fine bubbles in the middle.
    float3 inside = q + way * 0.55;
    float cloud = ramp(0.0, 0.75, noise(inside * 1.3 + 3) * 0.6 + 0.1 * grain.w + 0.42 - 0.5 * length(inside) * my.size / 0.5 * 0.55);
    float bubble = 0;
    if (cloud > 0.02 && fine < 0.03) {
        // Air rises while it freezes, so the bubbles are long. At most one in every little box, away from its walls.
        float3 b = (q + way * 0.25) * float3(14, 6, 14), c = chances(b);
        bubble = ramp(0.2, 0.1, length(b - floor(b) - 0.25 - 0.5 * c)) * step(0.55, fract(c.x * 37)) * ramp(0.03, 0.01, fine);
    }
    white = my.cracks * (1.5 * white + 0.55 * cloud + 0.5 * bubble);

    float up = in_scene(p, on_thing(p, p.normal)).y;
    float cold = ramp(0.95 - my.frost, 1.45 - my.frost, 0.5 + worn.w * 0.6 + grain.w * 0.35 + 0.3 * up);
    float solid = saturate(white + cold * 0.8);

    s.color = mix(my.tint, float3(0.9, 0.95, 0.98), saturate(solid * 1.6));
    s.metallic = 0;
    s.roughness = mix(0.07 + 0.05 * saturate(worn.w + 0.4), 0.7, cold);
    // Water ran over it: soft waves, and grain only where frost is.
    s.normal = leaned(s.normal, p, worn.xyz * 1.4 / my.size, my.size * 0.05);
    s.normal = leaned(s.normal, p, grain.xyz * 11 / my.size, my.size * (0.0004 + 0.016 * cold));
    s.opacity = 0.04 + 0.86 * solid;
    // Thick ice keeps red light, thin edges let all of it through.
    s.clear = mix(float3(0.93, 0.97, 1.0), my.tint, 0.25 + 0.6 * p.facing);
    s.bend = my.size * 0.9;
    s.blur = 0.2 + 0.5 * cold + 0.2 * cloud;
    s.glow = 0;
    return s;
}
