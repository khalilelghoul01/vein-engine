/// Kelp, weed and sea grass: they sway in the swell, and light comes through their leaves.

/// How far they sway, in metres. From 0 to 2.
sway: 0.25
/// How high they are, in metres: the top sways most. 0 for weed that hangs. From 0 to 20.
high: 5
/// How much light comes through a leaf. From 0 to 4.
thin: 1.4

Look surface(Look s, Place p, Settings my) {
    s.through = s.color * float3(1.2, 1.0, 0.42) * my.thin;
    s.roughness = 0.5;
    return s;
}

float3 shape(float3 at, Place p, Settings my) {
    float part = my.high > 0 ? saturate(at.y / my.high) : 0.12;
    float t = p.time * 0.7 + p.chance * 20 - part * 2.2;
    float3 small = 0.10 * float3(sin(p.time * 1.7 + at.y * 5 + at.x * 3), 0, cos(p.time * 1.4 + at.y * 4 + at.z * 3));
    return at + my.sway * part * (float3(sin(t) + 0.3 * sin(t * 2.3), -0.15 * part, 0.6 * cos(t * 0.8)) + small);
}
