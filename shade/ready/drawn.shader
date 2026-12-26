/// As in a drawn film: two flat tones and a black line around.

/// The tone in the light.
light: #f2a33c
/// The tone away from it.
shade: #8a3b52
/// How wide the line is, in pixels. From 0 to 7.
ink: 2.5
/// A white spot where the light mirrors.
spot: true

Look surface(Look s, Place p, Settings my) {
    s.drawn = true;
    s.color = my.light;
    s.shade = my.shade;
    s.ink = my.ink;
    s.roughness = my.spot ? 0.35 : 1.0;
    s.normal = p.normal;
    return s;
}
