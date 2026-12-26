/// Wax, soap, marble, jade or milk glass: light goes in, spreads, and comes out softer.

/// Its colour.
wax: #e2bf82
/// The colour of the light inside.
inside: #ff9b3d
/// How far light goes in, in metres. From 0 to 0.5.
deep: 0.06
/// How polished it is. From 0 to 1.
polish: 0.5
/// How strong its veins are, as in marble. From 0 to 1.
veins: 0

Look surface(Look s, Place p, Settings my) {
    float4 cloud = mountains(p.at * 5, 4, p.pixel * 5);
    float3 q = p.at * 3.1 + cloud.xyz * 0.16;
    float vein = pow(1 - abs(mountains(q, 5, p.pixel * 3.1).w), 14);
    // Where it is handled it is smoother, elsewhere it has a dull bloom.
    float bloom = ramp(-0.1, 0.45, cloud.w);
    s.color = my.wax * (1 + 0.22 * cloud.w);
    s.color = mix(s.color, s.color * float3(0.33, 0.35, 0.4), vein * my.veins);
    s.metallic = 0;
    s.roughness = 0.6 - 0.45 * my.polish + 0.14 * bloom * (1 - my.polish * 0.5);
    s.normal = leaned(s.normal, p, cloud.xyz * 5, 0.012 * (1 - my.polish * 0.8));
    s.inside = my.inside * (1 - 0.6 * vein * my.veins);
    s.reach = my.deep;
    s.glow = 0;
    return s;
}
