/// The thing burns away: holes eat into it, with charred cracks around them and embers at their edge. Turn `gone` from 0 to 1, or let game code do it.

/// How much of it has burnt. From 0 to 1.
gone: 0.4
/// How large the holes are, in metres. From 0.05 to 3.
size: 0.45
/// How bright the embers are. From 0 to 40.
heat: 9
/// How far the fire reaches around a hole. From 0 to 1.
edge: 0.35

Look surface(Look s, Place p, Settings my) {
    float3 q = p.at / my.size;
    float4 a = mountains(q, 5, p.pixel / my.size), b = hills(q * 9 + 5);
    float there = ramp(-0.62, 0.62, a.w + 0.05 * b.w);
    float left = there - mix(-0.02, 1.02, my.gone);          // below 0 it is burnt
    float wide = 0.02 + 0.1 * my.edge;

    // Outwards from a hole: embers, black coal with cracks that still glow, brown, and then as it was.
    float ember = ramp(wide, 0.0, left), coal = ramp(wide * 5, wide * 2, left), brown = ramp(wide * 9, wide * 3, left);
    float3 c = coal > 0 ? cells(q * 11 + b.xyz * 0.12) : float3(1);
    float crack = ramp(0.10, 0.0, c.y) * coal;
    float breath = 0.65 + 0.6 * noise(q * 5 + float3(0, -p.time * 0.9, p.time * 0.4));
    float hot = max(ember * 1.1, crack * ramp(wide * 5, 0.0, left) * 0.85) * breath;

    s.opacity = left > 0 ? 1.0 : 0.0;
    s.color = mix(s.color, s.color * float3(0.35, 0.22, 0.14), brown);
    s.color = mix(s.color, mix(float3(0.012), float3(0.17, 0.16, 0.155), ramp(0.35, 0.9, c.z) * ramp(0.05, 0.35, c.y)), coal);     // some pieces are ash already
    s.metallic *= 1 - brown;
    s.roughness = mix(s.roughness, 0.95, brown);
    s.normal = leaned(s.normal, p, b.xyz * 9 / my.size, my.size * 0.02 * coal);
    s.open = mix(s.open, ramp(0.0, 0.2, c.y), coal * 0.7);
    s.glow = s.glow * (1 - coal) + hot_color(hot) * my.heat;
    return s;
}
