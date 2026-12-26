/// Car paint: metal flakes that sparkle, under a clear coat that mirrors.

/// The colour of the paint.
paint: #a3121c
/// The colour it turns to where one looks along it.
turns: #3a0410
/// How many flakes there are. From 0 to 1.
flakes: 0.6
/// How wide a flake is, in metres. From 0.0005 to 0.02.
flake: 0.004
/// How dusty and scratched the coat is. From 0 to 1.
dust: 0

Look surface(Look s, Place p, Settings my) {
    float fine = p.pixel / my.flake, seen = ramp(1.2, 0.35, fine);
    float3 q = p.at / my.flake, cell = floor(q), c = chances(cell), d = chances(cell + 91.7);
    float round = ramp(0.62, 0.42, length(fract(q) - 0.5 + (d - 0.5) * 0.35));
    float shows = step(1 - my.flakes * 0.55, d.x) * round;

    // Each flake lies a little askew, so another few of them flash with every step one takes.
    float3 askew = normalize(p.normal + (c * 2 - 1) * 0.42);
    float flash = pow(saturate(dot(reflect(-p.eye, askew), normalize(p.normal + float3(0.2, 0.7, 0.1)))), 24);

    float3 base = mix(my.paint * 1.25, my.turns, ramp(0.95, 0.15, p.facing));
    float some = my.flakes * 0.16;                           // what the flakes make together when they are too small to see
    float metal = mix(some, shows * 0.85, seen);
    s.color = mix(base, saturate(base * 1.7 + 0.1), metal) * (1 + seen * shows * flash * 4.0 - seen * 0.25 * shows * (1 - flash) * c.y);
    s.metallic = metal * 0.75;
    s.roughness = 0.075 + 0.3 * my.dust * (0.6 + 0.4 * noise(p.at * 14));
    s.color = mix(s.color, float3(0.32, 0.3, 0.27), my.dust * 0.35 * ramp(-0.3, 0.9, p.normal.y + noise(p.at * 6) * 0.5));
    s.glow = 0;
    return s;
}
