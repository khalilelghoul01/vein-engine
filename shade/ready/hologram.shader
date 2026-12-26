/// A picture made of light: lines run through it, it flickers, and one sees what is behind.

see-through

/// Its colour.
light: #3fd8ff
/// How bright it is. From 0 to 20.
bright: 0.9
/// How far apart its lines are, in metres. From 0.002 to 0.2.
lines: 0.02
/// How much it flickers. From 0 to 1.
flicker: 0.4

Look surface(Look s, Place p, Settings my) {
    float high = p.world.y / my.lines, fine = p.pixel / my.lines;
    // Lines that are finer than a pixel become an even grey instead of a flicker.
    float line = mix(0.5 + 0.5 * cos(high * 6.2832 + p.time * 3), 0.5, ramp(0.25, 0.6, fine));
    float slow = 0.5 + 0.5 * cos((p.world.y * 1.6 - p.time * 0.7) * 6.2832);
    float edge = pow(1 - p.facing, 2.2);
    float jump = chance(floor(p.time * 14) + p.chance * 50);
    float steady = 1 - my.flicker * (0.25 * jump + 0.6 * step(0.94, jump));
    float torn = step(0.985 - 0.03 * my.flicker, chance(float2(floor(p.world.y * 24), floor(p.time * 9))));

    float grey = dot(s.color, float3(0.3, 0.6, 0.1));        // what is drawn on the thing stays readable
    float light = (0.08 + 0.3 * grey) * (0.25 + 0.75 * line) + edge * (0.7 + 0.5 * line) + pow(slow, 12) * 0.25 + torn * 0.5;
    s.glow = my.light * light * steady * my.bright;
    s.color = 0;
    s.opacity = 0.12 * steady;
    s.roughness = 1;
    return s;
}
