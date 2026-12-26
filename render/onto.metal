// The further views: how their pictures get onto things. See onto.c.

// From what a view has settled on back to plain light, so that a screen, a mirror and what is right beside it are made into the picture of the window in the same way.
// `how`: the width, and 1 when left and right change places.
fragment float4 fs_onto(Full i [[stage_in]], constant uint4 &how [[buffer(0)]], texture2d<float> from [[texture(0)]]) {
    uint2 p = uint2(i.at.xy);
    if (how.y) p.x = how.x - 1 - p.x;
    float3 c = from.read(p).rgb;
    return float4(c / max(1 - max3(c), 0.002), 1);
}
