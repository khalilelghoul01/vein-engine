/// A fish bends as it swims: a wave runs through it from the head to the tail, and grows on its way. For a model that looks along negative z.

/// How long the fish is, in metres. From 0.05 to 40.
size: 2.6
/// How far its tail goes to each side, as a part of its length. From 0 to 0.3.
sweep: 0.085
/// How often it beats in a second. From 0 to 8.
beats: 0.8
/// How many waves lie along the body. From 0.2 to 2.
waves: 0.85
/// Where the beat begins, from 0 to 1, so that two of them do not swim in step.
begins: 0
/// Whether the tail beats up and down, as with whales, and not from side to side.
up: false

Look surface(Look s, Place p, Settings my) {
    return s;
}

float3 shape(float3 at, Place p, Settings my) {
    float along = at.z / my.size + 0.45;                                   // 0 at the snout, 1 at the end of the tail
    float much = 0.10 + 0.05 * along + 0.85 * along * along;
    float turn = (along * my.waves - p.time * my.beats - my.begins) * 6.2832;
    float way = my.size * my.sweep * (much * sin(turn) - 0.10 * sin(-(p.time * my.beats + my.begins) * 6.2832));
    if (my.up) at.y += way; else at.x += way;
    return at;
}
