/// Snow on whatever looks upwards, over the surface that the thing has. It lies thicker the longer it snows.

/// How much of it there is. From 0 to 1.
snow: 0.6
/// How thick it lies, in metres. From 0 to 1.
deep: 0.06
/// How much it glitters. From 0 to 1.
glitter: 0.5

// How much lies here, and in w how much there would be without an end: xyz is the way in which it grows.
float4 lies(float3 normal, float3 world, float snow) {
    float4 a = hills(world * 2.7), b = hills(world * 8.3 + 4);
    float up = normal.y, sum = up + a.w * 0.16 + b.w * 0.05;
    // None on a wall, however much of it falls.
    float least = max(1.0 - snow * 1.05, 0.3);
    float3 way = (float3(0, 1, 0) - normal * up) * 1.4 + a.xyz * 0.43 + b.xyz * 0.41;
    return float4(way, (sum - least) / 0.12);
}

float3 shape(float3 at, Place p, Settings my) {
    float l = lies(p.normal, p.world, my.snow).w;
    // It ends with a round rim, not with a slope.
    float thick = sqrt(saturate(l * 0.45)) * (0.85 + 0.15 * noise(p.world * 1.7));
    return at + on_thing(p, normalize(float3(0, 1, 0) + 0.35 * p.normal)) * my.deep * thick * saturate(p.normal.y * 1.6);
}

Look surface(Look s, Place p, Settings my) {
    float4 l = lies(normalize(s.normal * 0.2 + p.normal * 0.8), p.world, my.snow);
    float fine = p.pixel * 60;
    float white = ramp(-0.04 - fine * 0.1, 0.16 + fine * 0.1, l.w), rim = white * ramp(2.4, 0.2, l.w);
    float close = ramp(0.004, 0.001, p.pixel);

    // Rounder than what it lies on, and rolled over at its end.
    float4 drift = mountains(p.world * 3.5, 3, p.pixel * 3.5), grain = hills(p.world * 210);
    float3 n = leaned(normalize(p.normal + float3(0, 0.25, 0)), drift.xyz * 3.5, 0.011);
    n = leaned(n, l.xyz, 0.75 * rim);
    n = leaned(n, grain.xyz * 210, 0.0006 * close);
    // A crystal lies in every little cell, each turned its own way.
    float3 c = chances(floor(p.world * 520));
    float flash = step(0.985, c.x) * pow(saturate(dot(normalize(c * 2 - 1), normalize(p.eye + float3(0.2, 0.9, 0.3)))), 8) * close;

    // The ground is wet where the snow ends, and the rim keeps the light off it.
    float edge = ramp(-0.9, 0.0, l.w) * (1 - white);
    s.color *= 1 - 0.5 * edge;
    s.roughness = mix(s.roughness, 0.45, edge * 0.6);
    s.color = mix(s.color, float3(0.545, 0.565, 0.60) * (1 + 0.10 * drift.w), white);
    s.metallic *= 1 - white;
    s.roughness = mix(s.roughness, 0.9, white);
    s.normal = normalize(mix(s.normal, n, white));
    s.open = mix(s.open * (1 - 0.45 * edge), 1.0, white);
    // Light goes a little way through it, and comes out blue: its shadows are never black.
    s.inside = white * float3(0.30, 0.40, 0.52);
    s.reach = 0.05;
    s.glow = s.glow * (1 - white) + white * flash * my.glitter * 1.6;
    return s;
}
