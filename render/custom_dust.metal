#line 1 "custom_dust.metal"
// ---------------------------------------------------------------- particles with a shader of the project: each is a small square, and its function says how that looks. Behind the
// person's functions and dust.metal, see custom.c

struct OwnSpeck { float4 at [[position]]; float2 q; float3 world; float3 light [[flat]]; float3 normal [[flat]]; float thick [[flat]]; float wide [[flat]]; float age [[flat]]; float chance [[flat]]; uint slot [[flat]]; };
vertex OwnSpeck vs_own_dust(uint k [[vertex_id]], uint n [[instance_id]], constant Globals &g [[buffer(0)]], device const DustSeen *seen [[buffer(1)]]) {
    DustSeen s = seen[n];
    OwnSpeck o;
    o.chance = float(s.look >> 5) / 2047; o.age = float(s.own >> 5) / 2047; o.slot = s.own & 31; o.wide = float(s.wide);
    s.look &= 31;
    const DustThin t = dust_thin(k, s, g, o.world, o.normal);
    o.at = t.at; o.q = t.q; o.light = t.light; o.thick = t.thick;
    return o;
}
fragment DustOut fs_own_dust(OwnSpeck i [[stage_in]], bool front [[front_facing]], float4 was [[color(0)]], constant Globals &g [[buffer(0)]], constant float4 *numbers [[buffer(1)]],
                             depth2d<float> near [[texture(0)]], texture2d_array<float> prints [[texture(1)]], sampler smooth [[sampler(1)]]) {
    if (any(abs(i.q) > 1) || near.read(uint2(i.at.xy)) < i.at.z) discard_fragment();
    const float2 uv = i.q * float2(0.5, -0.5) + 0.5;
    const float4 c = i.slot < 31 ? prints.sample(smooth, uv, i.slot) : float4(1);
    const float3 n = normalize(i.normal), eye = normalize(g.eye.xyz - i.world * g.eye.w);
    Place p = { float3(i.q * i.wide, 0), i.world, n, uv, eye, saturate(dot(n, eye)), g.eye.w > 0 ? distance(g.eye.xyz, i.world) : 1.0, numbers[0].x, i.chance, max(fwidth(i.q.x), fwidth(i.q.y)) * i.wide, !front, 1e5, float4(0, 0, 0, 1), i.age };
    const Look l = own::surface({ c.rgb, 0, 0.6, float3(0), n, c.a, 1, float3(0), float3(0), 0, float3(1), 0, 0, false, float3(0), 0 }, p, own::own_settings(numbers));
    const float there = saturate(l.opacity) * i.thick;
    const bool3 bad = !isfinite(l.color + l.glow);
    if (!(there > 0.002) || any(bad)) discard_fragment();
    return dust_over(was, (i.light * saturate(l.color) + clamp(l.glow, 0.0, 500.0)) * there, there);
}
