/// Glass that bends what is behind it. For balls, bottles, lenses and windows.

see-through

/// The colour that thick glass has.
tint: #cfeee2
/// How thick it is, in metres. A ball has its diameter, a window has 0.01. From 0 to 3.
thick: 1.2
/// 0 is clear, 1 is milky, as in a bathroom window. From 0 to 1.
milky: 0

Look surface(Look s, Place p, Settings my) {
    // Through the middle of a round thing the way is the longest, and glass keeps it from getting short at the edge.
    float way = my.thick * (0.55 + 0.45 * p.facing);
    s.color = my.tint;
    s.metallic = 0;
    s.roughness = 0.05 + 0.45 * my.milky;
    s.opacity = 0.35 * my.milky * my.milky;
    s.clear = pow(max(my.tint, 0.001), way * 1.5);
    s.bend = way;
    s.blur = my.milky * 0.75;
    s.glow = 0;
    return s;
}
