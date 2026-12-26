// ---------------------------------------------------------------- things that bend, see bent.c

// Where each corner was in the picture before: `move` of fs_move for what has corners that go their own ways.
struct BentIn { float3 place [[attribute(0)]]; float3 was [[attribute(1)]]; };
struct BentMoved { float4 at [[position]]; float4 last; };
vertex BentMoved vs_bent(BentIn v [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]]) {
    BentMoved o;
    o.at = g.clip * float4(v.place, 1);
    o.last = k.last_clip * float4(v.was, 1);
    return o;
}
fragment float4 fs_bent(BentMoved i [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]], depth2d<float> near [[texture(0)]]) {
    // Only where it is what the picture shows: not behind something, and not in its own holes. Folds that lie on each other move alike.
    const float z = near.read(uint2(i.at.xy)), own = metres(k.rows, i.at.z);
    if (abs(metres(k.rows, z) - own) > own * 0.002 + fwidth(own) + 0.001) discard_fragment();
    if (i.last.w <= 0) return 0;
    const float2 ndc = i.at.xy * g.size.zw * float2(2, -2) + float2(-1, 1);
    return float4((i.last.xy / i.last.w - ndc + g.shift.xy) * float2(0.5, -0.5), clamp(metres(k.last_rows, i.last.z / i.last.w), 1e-3, 6e4), 1);
}
