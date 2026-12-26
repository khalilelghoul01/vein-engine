/// Woven cloth with a fine sheen at its edges, from linen to velvet.

/// The colour of the cloth.
fabric: #6b1420
/// How strongly its edges shine: 0 is linen, 0.4 is wool, 1 is velvet. From 0 to 1.
sheen: 0.6
/// How thick a thread is, in metres. From 0.0005 to 0.02.
threads: 0.002
/// How worn and uneven it is. From 0 to 1.
worn: 0.3

// Over and under on a plane. x, y: how the thread rises there, z: how high it lies, w: which way it runs.
float4 weave(float2 q) {
    float2 cell = floor(q), f = fract(q) - 0.5;
    bool along = fmod(abs(cell.x + cell.y), 2.0) < 0.5;
    float2 g = along ? f : f.yx;
    float high = sqrt(max(1 - 3.2 * g.y * g.y, 0.0)) * cos(g.x * 2.6);
    float2 rise = float2(-0.7 * g.x, -1.7 * g.y);
    return float4(along ? rise : rise.yx, high, along ? 1.0 : 0.0);
}

Look surface(Look s, Place p, Settings my) {
    float3 n = on_thing(p, p.normal), a = abs(n);
    float2 q = a.y > max(a.x, a.z) ? p.at.xz : a.x > a.z ? p.at.zy : p.at.xy;
    q /= my.threads;
    float seen = ramp(0.7, 0.2, p.pixel / my.threads);        // from afar the threads are one surface
    float4 t = weave(q);
    float each = chance(float3(floor(t.w > 0.5 ? q.yx : q), t.w)) - 0.5;
    float4 soft = mountains(p.at * 9, 4, p.pixel * 9);
    // Threads are not all as thick and as dark: seen from afar, that is what tells cloth from plastic.
    float2 far = q * float2(0.11, 0.011);
    float slub = noise(float3(far, 3)) + noise(float3(q * float2(0.011, 0.11), 9));

    float3 rise = a.y > max(a.x, a.z) ? float3(t.x, 0, t.y) : a.x > a.z ? float3(0, t.y, t.x) : float3(t.x, t.y, 0);
    s.normal = leaned(s.normal, p, rise, 0.75 * seen);
    s.normal = leaned(s.normal, p, soft.xyz, 0.02 + 0.03 * my.worn);
    s.color = my.fabric * (1 + seen * (0.6 * (t.z - 0.6) + 0.3 * each)) * (1 + my.worn * 0.5 * soft.w) * (1 + 0.22 * slub * ramp(0.09, 0.03, p.pixel / my.threads * 0.05));
    // Fine hairs stand up from it. Where one looks along the cloth, there are many of them, and they catch the light.
    float hairs = pow(1 - saturate(dot(s.normal, p.eye)), 3);
    s.color = mix(s.color, saturate(my.fabric * 1.8 + 0.05), hairs * my.sheen * 0.8);
    s.color *= mix(1.0, 0.45 + 0.55 * hairs, my.sheen);
    s.metallic = 0;
    s.roughness = 0.88 - 0.12 * my.sheen;
    s.open = mix(1.0, saturate(0.45 + 0.6 * t.z), seen);
    s.glow = 0;
    return s;
}
