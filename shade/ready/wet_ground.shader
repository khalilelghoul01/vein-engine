/// Asphalt or earth after the rain: puddles that mirror the sky, a wet dark edge around them, and rings where drops fall.

/// The colour of the dry ground.
ground: #6b665f
/// How much of it is under water. From 0 to 1.
water: 0.45
/// How large the puddles are, in metres. From 0.2 to 20.
size: 1.6
/// How hard it rains. From 0 to 1.
rain: 0
/// How coarse its stones are, in metres. From 0.002 to 0.2.
stones: 0.012

// Rings around drops that fall somewhere in every cell, as a slope.
float2 rings(float2 q, float time, float many) {
    float2 sum = 0, cell = floor(q);
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        float2 c = cell + float2(x, y);
        float3 k = chances(float3(c, 3));
        float turn = floor(time * 0.9 + k.z), age = fract(time * 0.9 + k.z);
        float3 r = chances(float3(c, turn + 11));
        if (r.z > many) continue;
        float2 d = q - c - 0.15 - 0.7 * r.xy;
        float far = length(d), wave = far - age * 0.85;
        sum += d / max(far, 0.01) * sin(wave * 48) * exp(-wave * wave * 160) * (1 - age) * (1 - age);
    }
    return sum;
}

Look surface(Look s, Place p, Settings my) {
    float2 q = p.world.xz;
    float flat_ = ramp(0.75, 0.97, p.normal.y);              // water runs off what leans
    float low = mountains(float3(q / my.size, 2.3), 5, p.pixel / my.size).w;
    float level_ = low * 1.1 + 1.02 - 1.5 * my.water;
    float wet = ramp(0.62, 0.12, level_) * mix(0.35, 1.0, flat_);
    float pool = ramp(0.2, 0.13, level_ + 0.02 * noise(float3(q * 40, 1))) * flat_;

    // Dry ground: stones of all sizes in something darker.
    float fine = p.pixel / my.stones, seen = ramp(0.9, 0.3, fine);
    float3 stone = cells(q / my.stones);
    float4 rough = mountains(float3(q * 12, 0.7), 5, p.pixel * 12);
    float3 large = cells(q / my.stones * 0.37 + 9);          // some of the stones are larger and lie free
    float free_ = ramp(0.42, 0.3, large.x) * step(0.55, large.z);
    float tone = mix(stone.z, large.z * 1.3 - 0.4, free_);
    float3 ground = my.ground * (0.62 + 0.7 * mix(0.5, tone, seen) + 0.4 * rough.w) * mix(1.0, ramp(-0.02, 0.2, mix(stone.y, 0.2, free_)), 0.6 * seen);
    ground = mix(ground, ground * float3(1.12, 1.0, 0.86), saturate(0.5 + large.z - 0.5 + noise(float3(q * 0.7, 8))));
    float3 n = leaned(p.normal, float3(rough.x, 0, rough.y) * 12, 0.006);
    float3 bump = float3(noise(float3(q / my.stones * 1.3 + 0.3, 4)) - noise(float3(q / my.stones * 1.3, 4)), 0, noise(float3(q / my.stones * 1.3 + float2(0, 0.3), 4)) - noise(float3(q / my.stones * 1.3, 4)));
    n = leaned(n, bump, 0.45 * seen * (1 - 0.6 * free_));

    // Wet ground is darker, as its light goes round in the water once more, and it shines.
    s.color = mix(ground, ground * ground * 1.1 + ground * 0.16, wet);
    s.roughness = mix(0.92, 0.34, wet);
    s.metallic = 0;
    float2 slope = rings(q * 5, p.time, my.rain) * 0.09 * my.rain;
    float4 wind = hills(float3(q * 7 + p.time * 0.25, p.time * 0.5));
    float3 smooth_ = normalize(p.normal - float3(slope.x, 0, slope.y) - 0.0025 * float3(wind.x, 0, wind.y));
    s.color = mix(s.color, s.color * 0.62, pool);
    s.roughness = mix(s.roughness, 0.05, pool);
    s.normal = normalize(mix(n, smooth_, pool));
    s.open = mix(mix(1.0, saturate(0.5 + 4 * stone.y), seen * 0.6), 1.0, pool);
    s.glow = 0;
    return s;
}
