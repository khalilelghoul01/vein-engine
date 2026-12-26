/// A shield of six-sided cells. It lights up at its edge and where something touches it, and a wave runs over it.

see-through

/// Its colour.
light: #35b8ff
/// How bright it is. From 0 to 20.
bright: 3
/// How wide a cell is, in metres. From 0.02 to 2.
size: 0.16
/// How often a wave runs over it, in waves per second. From 0 to 4.
waves: 0.35

// Lines of cells on a plane, 1 on the line. w: a chance for each cell.
float2 cell_lines(float2 q, float fine) {
    float3 h = hexes(q);
    return float2(ramp(0.05 + fine, 0.012, h.y), h.z);
}

Look surface(Look s, Place p, Settings my) {
    float3 n = abs(on_thing(p, p.normal)), w = pow(n, 6);
    w /= w.x + w.y + w.z;
    float3 q = p.at / my.size;
    float fine = p.pixel / my.size;
    float2 cell = cell_lines(q.yz, fine) * w.x + cell_lines(q.zx, fine) * w.y + cell_lines(q.xy, fine) * w.z;

    float edge = pow(1 - p.facing, 3);
    float touch = ramp(0.14, 0.0, p.behind);
    float wave = fract(p.at.y * 0.45 - p.time * my.waves);
    wave = pow(wave, 9);
    float alive = 0.5 + 0.5 * sin(p.time * 2.4 + cell.y * 40);

    float light = 0.035 + cell.x * (0.16 + 0.75 * wave + 0.5 * edge) + edge * 0.55 + touch * (0.7 + 0.8 * cell.x) + alive * alive * alive * cell.y * 0.1 + wave * 0.08;
    s.color = my.light;
    s.opacity = 0;
    s.roughness = 0.12;
    s.glow = mix(my.light, float3(1), saturate(touch * 0.5 + edge * 0.15)) * light * my.bright;
    s.clear = mix(float3(1), my.light, 0.12);
    s.bend = 0.05 * cell.x;
    return s;
}
