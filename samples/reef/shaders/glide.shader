/// A ray beats its wings: slowly up and down, and their tips come after. For a model that looks along negative z, with its wings along x.

/// How wide it is from tip to tip, in metres. From 0.1 to 20.
wide: 4
/// How high the tips go, as a part of the width. From 0 to 0.5.
high: 0.16
/// How often it beats in a second. From 0 to 3.
beats: 0.28
/// Where the beat begins, from 0 to 1.
begins: 0

Look surface(Look s, Place p, Settings my) {
    return s;
}

float3 shape(float3 at, Place p, Settings my) {
    float out = abs(at.x) / my.wide * 2, turn = (p.time * my.beats + my.begins) * 6.2832;
    // The hind edge comes a little later than the front.
    float late = out * 1.5 + at.z / my.wide * 1.2;
    at.y += my.wide * my.high * (pow(out, 1.7) * sin(turn - late) - 0.12 * sin(turn));
    at.x *= 1 - 0.10 * out * out * abs(sin(turn - late));
    return at;
}
