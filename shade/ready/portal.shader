/// A whirl of light that leads somewhere else. Put it on a plane: it is round, and there is nothing outside of it.

/// The colour at its edge.
swirl: #ff7a1a
/// The colour in the middle.
inner: #3a0a78
/// How fast it turns. From 0 to 4.
speed: 0.6
/// How bright it is. From 0 to 40.
bright: 5
/// How strongly it is wound up. From 0 to 10.
wound: 4

Look surface(Look s, Place p, Settings my) {
    float2 q = p.uv * 2 - 1;
    float far = length(q), angle = atan2(q.y, q.x), time = p.time * my.speed;
    float2 way = q / max(far, 1e-4);
    // A torn edge that licks outwards.
    float edge = 0.86 + 0.07 * noise(float3(way * 2.2, time * 1.4)) + 0.05 * noise(float3(way * 6, time * 2.6 + 4));

    // The deeper it goes, the faster it turns: arms wind around the middle.
    float fall = log(max(far, 0.02));
    float2 arm = turned(q, my.wound * fall - time * 1.7) / max(far, 0.02);
    float a = mountains(float3(arm * 1.4, fall * 1.6 + time), 4, p.pixel * 2).w;
    float2 arm2 = turned(q, my.wound * 0.6 * fall - time * 1.1 + 2) / max(far, 0.02);
    float b = mountains(float3(arm2 * 3.1, fall * 3 + time * 1.6 + 9), 4, p.pixel * 4).w;
    float light = saturate(0.42 + a * 1.1 + b * 0.55);

    float ring = exp(-square((edge - far) / 0.055)) * 1.3 + exp(-square((edge - far) / 0.16)) * 0.35;
    float hole = ramp(0.0, 0.42, far);                       // the middle is far away
    float2 grid = q * 17, cell = floor(grid);
    float star = chance(cell + 50), wide = length(fract(grid) - 0.3 - 0.4 * chances(float3(cell, 4)).xy);
    float3 stars = float3(step(0.8, star) * ramp(0.09, 0.0, wide)) * (1 - hole) * (0.6 + 0.4 * sin(p.time * 3 + 60 * star));
    float3 body = mix(my.inner, my.swirl, saturate(light * light * 1.2 * hole + ring * 0.6));

    s.opacity = far < edge ? 1.0 : 0.0;
    s.color = 0;
    s.roughness = 1;
    s.glow = (body * (light * light * 1.5 * hole + 0.05) + my.swirl * ring * 1.6 + stars * 0.6) * my.bright;
    return s;
}
