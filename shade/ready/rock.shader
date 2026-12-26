/// Rock on any form, without seams: layers, cracks, dust and moss where it looks up.

/// The colour of the rock.
stone: #7a7067
/// The colour of every other layer.
layer: #43382f
/// How large its forms are, in metres. From 0.1 to 20.
size: 0.8
/// How strongly the layers show. From 0 to 1.
layers: 0.7
/// How much moss grows on it. From 0 to 1.
moss: 0.25
/// How deep its relief is. From 0 to 2.
relief: 1

Look surface(Look s, Place p, Settings my) {
    float3 q = p.at / my.size;
    float fine = p.pixel / my.size;
    float4 big = mountains(q * 1.3, 3, fine * 1.3), small = mountains(q * 7 + 20, 4, fine * 7);

    // Layers lie one on the other, bent by what happened to the mountain since.
    float at = q.y * 5 + big.w * 1.7 + small.w * 0.12;
    float4 sharp = hills(float3(at * 4.1, 7.5, 1.5));
    float lay = saturate(0.5 + noise(float3(at, 0.5, 3.5)) * 1.2 + sharp.w * 0.4) * my.layers;

    float3 c = cells(q * 1.6 + big.xyz * 0.16 + small.xyz * 0.012);
    // Few of the borders between its pieces are open, some are only a fine line, most cannot be seen.
    float opened = ramp(0.05, 0.5, noise(q * 0.9 + 31));
    float crack = ramp(0.02 + 0.07 * opened + fine, 0.0, c.y + small.w * 0.03) * ramp(-0.4, 0.1, noise(q * 1.3 + 12)) * (0.35 + 0.65 * opened);
    float stain = ramp(0.1, 0.7, mountains(q * float3(1.1, 0.35, 1.1) + 60, 2, fine).w + 0.3);     // water runs down it and leaves streaks

    s.color = mix(my.stone, my.layer, lay) * (0.80 + 0.75 * small.w + 0.4 * (c.z - 0.5));
    s.color *= 1 - 0.85 * crack;
    s.color = mix(s.color, s.color * float3(0.62, 0.6, 0.6), stain * 0.6);
    s.color = mix(s.color, s.color * float3(1.2, 1.04, 0.82), ramp(0.1, 0.5, noise(q * 1.7 + 77)) * 0.5);
    s.normal = leaned(s.normal, p, big.xyz * 1.3 / my.size, my.size * 0.05 * my.relief);
    s.normal = leaned(s.normal, p, small.xyz * 7 / my.size, my.size * 0.02 * my.relief);
    s.normal = leaned(s.normal, p, float3(0, sharp.x, 0), my.layers * 0.27 * my.relief);
    s.roughness = 0.88 - 0.12 * small.w;
    s.metallic = 0;
    s.open = saturate(0.72 + 0.5 * small.w + 0.25 * big.w) * (1 - 0.7 * crack);

    float green = ramp(1.05 - my.moss, 1.4 - my.moss, 0.35 + 0.62 * s.normal.y + 0.45 * big.w + 0.45 * small.w + 0.2 * crack) * step(0.001, my.moss);
    if (green > 0) {
        float4 tuft = mountains(q * 26, 3, fine * 26);
        s.color = mix(s.color, mix(float3(0.035, 0.055, 0.012), float3(0.12, 0.13, 0.035), saturate(0.5 + tuft.w + 0.4 * small.w)), green);
        s.normal = leaned(s.normal, p, tuft.xyz * 26 / my.size, my.size * 0.012 * green);
        s.roughness = mix(s.roughness, 1.0, green);
    }
    s.glow = 0;
    return s;
}
