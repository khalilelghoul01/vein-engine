/// Skin: light goes in, turns red from the blood and comes out beside the shadow. With pores and a soft oily shine.

/// The colour of the skin.
skin: #c79a80
/// The colour of the light that comes out of it.
blood: #e0634a
/// How far light goes in, in metres: 0.004 is a real hand, more is seen from farther away. From 0 to 0.2.
deep: 0.012
/// How oily it is. From 0 to 1.
oil: 0.4
/// How large the pores are, in metres. From 0.0005 to 0.02.
pores: 0.003

Look surface(Look s, Place p, Settings my) {
    float fine = p.pixel / my.pores, seen = ramp(0.6, 0.15, fine);
    float3 q = p.at / my.pores;
    float hole = seen > 0 ? ramp(0.25, 0.05, cells(q).x) : 0;
    float4 creases = mountains(q * 0.22 + 7, 3, fine * 0.22);
    float4 flush = mountains(p.at * 7, 3, p.pixel * 7);
    float vein = pow(1 - abs(mountains(p.at * 4 + flush.xyz * 0.05 + 3, 3, p.pixel * 4).w), 18);
    float3 mole = cells(p.at * 24);
    float spot = ramp(0.3, 0.12, mole.x) * step(0.82, mole.z);

    // Blood shows in patches, and between them it is paler.
    float3 red = my.skin * float3(1.0, 0.70, 0.62), pale = my.skin * float3(0.94, 0.95, 0.9);
    s.color = mix(pale, red, saturate(0.42 + 0.7 * flush.w)) * (1 - 0.12 * seen * hole);
    s.color = mix(s.color, s.color * float3(0.82, 0.9, 1.02), vein * 0.4);
    s.color = mix(s.color, s.color * float3(0.72, 0.56, 0.46), spot * 0.45);
    s.metallic = 0;
    // Where it is oily it shines in patches, and the relief of the pores breaks that shine up.
    s.roughness = 0.62 - 0.34 * my.oil * ramp(-0.4, 0.5, flush.w + creases.w) + 0.1 * creases.w;
    s.normal = leaned(s.normal, p, creases.xyz * 0.22 / my.pores, my.pores * 0.5 * seen);
    if (seen > 0) s.normal = leaned(s.normal, p, hills(q * 0.9).xyz * 0.9 / my.pores, my.pores * 0.12 * seen);
    s.inside = my.blood * 0.55 * (0.5 + 0.5 * my.skin);
    s.reach = my.deep;
    s.glow = 0;
    return s;
}
