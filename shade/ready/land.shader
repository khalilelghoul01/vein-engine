/// The ground of a Terrain with mountains, as one sees it from near: woods with single crowns, rock in layers with cracks, grass and snow. What lies where stands in the pictures of the land.

/// How wide the crowns of the trees are, in metres. From 2 to 20.
crown: 7
/// How strongly rock, grass and crowns stand out. From 0 to 2.
relief: 1
/// How thick the layers in the rock are, in metres. From 0.5 to 20.
layers: 3

// The crown that is highest there. xyz: which way its leaves look, w: how high, from 0. `kind`: a chance for each tree.
static float4 crown_at(float2 p, thread float& kind) {
    float2 i = floor(p), f = p - i;
    uint2 a = uint2(int2(i)) * OWN_FAR.xy;
    float4 best = float4(0, 1, 0, 0);
    kind = 0.5;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        float3 c = own_three(own_cell((a.x + x * OWN_FAR.x) ^ (a.y + y * OWN_FAR.y)));
        float2 r = f - float2(x, y) - c.xy * 1.1 + 0.05;
        float wide = 0.36 + 0.52 * fract(c.z * 7.3) * fract(c.z * 7.3), d = length(r) / wide;
        if (d >= 1) continue;
        // Firs are cones, and the others are domes.
        float high = 0.3 * c.x + wide * (c.z > 0.66 ? 1.35 * (1 - d) : sqrt(1 - d * d));
        if (high > best.w) { best = float4(r.x / wide, c.z > 0.66 ? 0.55 : sqrt(1 - d * d) + 0.15, r.y / wide, high); kind = c.z; }
    }
    return best;
}

Look surface(Look s, Place p, Settings my) {
    if (any(p.uv < 0) || any(p.uv > 1)) return s;               // gravel and trails have pictures of their own
    float rock = saturate((1 - s.open) * 2.5), wood = saturate(s.roughness / 0.19 - 4);
    float snow = ramp(0.45, 0.68, min(s.color.x, s.color.y));
    float3 q = p.at;
    s.open = 1; s.metallic = 0; s.roughness = 0.95; s.glow = 0;
    float grass = saturate(1 - wood - rock) * (1 - snow);

    if (wood > 0.01) {
        // Crowns as long as one can tell them apart, and after that how dark they are on the whole.
        float seen = saturate(1.6 - 3.2 * p.pixel / my.crown);
        float3 color = s.color, normal = s.normal;
        float open = 0.8;
        if (seen > 0) {
            float4 leaf = mountains(q * 0.9, 4, p.pixel * 0.6), twigs = mountains(q * 0.36 + 9, 3, p.pixel * 0.25);
            float kind;
            float4 c = crown_at((q.xz + twigs.xz * 1.1 + leaf.xz * 0.25) / my.crown, kind);
            float top = saturate(c.w * 1.25);
            float3 tint = kind > 0.66 ? float3(0.62, 0.74, 0.72) : mix(float3(0.82, 0.92, 0.8), float3(1.35, 1.2, 0.8), fract(kind * 11));
            float stand = mountains(q * 0.028 + 40, 3, p.pixel * 0.028).w;
            float3 one = s.color * tint * (0.72 + 0.6 * fract(kind * 23)) * (1 + 0.7 * leaf.w + 0.9 * twigs.w + 0.8 * stand) * (0.42 + 0.72 * top);
            color = mix(color, one, seen);
            float3 up = in_scene(p, normalize(float3(c.x, c.y, c.z)));
            normal = mix(normal, normalize(normal * 0.75 + up * my.relief), seen);
            normal = leaned(normal, p, leaf.xyz * 0.35 + twigs.xyz * 0.36, 0.7 * my.relief * seen);
            open = mix(open, 0.2 + 0.8 * top * saturate(0.8 + leaf.w), seen);
        }
        s.color = mix(s.color, color, wood);
        s.normal = normalize(mix(s.normal, normal, wood));
        s.open = mix(1.0, open, wood);
    }
    if (rock > 0.01) {
        float size = my.layers * 1.6;
        float3 r = q / size;
        float fine = p.pixel / size;
        float4 big = mountains(r * 0.7, 3, fine * 0.7), small = mountains(r * 4.5 + 20, 5, fine * 4.5);
        // Layers lie one on the other, some hard and some soft, and the soft ones step back under a dark edge.
        float seen = saturate(1.5 - 2 * p.pixel / my.layers);
        float at = q.y / my.layers + big.w * 1.1 + noise(r * float3(0.12, 0.1, 0.12)) * 3 + noise(float3(2.5, q.y / my.layers * 0.45, 8.5)) * 1.6 + small.w * 0.09;
        float which = floor(at), in = at - which;
        float hard = own_three(own_cell(uint(int(which)) * OWN_FAR.x)).x;
        float edge = ramp(0.16 + p.pixel / my.layers, 0.0, in) * seen, lip = ramp(0.8, 0.97, in) * seen;
        float thin = noise(float3(at * 6.0, 7.5, 1.5)) * saturate(1.5 - 9 * p.pixel / my.layers);
        float crack = 0;
        if (fine < 0.15) {
            // Upright joints, and a finer net of breaks in between.
            float3 c = cells(r * float3(0.7, 0.2, 0.7) + big.xyz * 0.12 + small.xyz * 0.015), d = cells(r * float3(2.6, 1.9, 2.6) + small.xyz * 0.03);
            crack = max(ramp(0.045 + fine, 0.0, c.y) * ramp(-0.25, 0.3, noise(r * 0.45 + 31)), 0.5 * ramp(0.04 + 2 * fine, 0.0, d.y) * ramp(0.1, 0.5, noise(r * 0.8 + 12))) * saturate(1.5 - fine * 9);
        }
        float stain = ramp(-0.1, 0.55, mountains(r * float3(1.1, 0.16, 1.1) + 60, 3, fine).w);
        float3 color = s.color * mix(0.72, 1.12, mix(0.5, hard, seen)) * (1 + 1.1 * small.w + 0.45 * big.w + 0.22 * thin) * (1 + 0.3 * lip) * (1 - 0.6 * edge * (0.35 + 0.65 * hard)) * (1 - 0.72 * crack);
        color *= mix(float3(1), float3(1.05, 1.0, 0.93), ramp(0.0, 0.5, big.w));
        color = mix(color, color * float3(0.6, 0.6, 0.62), stain * 0.65);
        s.color = mix(s.color, color, rock);
        s.normal = leaned(s.normal, p, big.xyz * 0.7 / size, size * 0.13 * my.relief * rock);
        s.normal = leaned(s.normal, p, small.xyz * 4.5 / size, size * 0.05 * my.relief * rock);
        s.normal = normalize(s.normal + in_scene(p, float3(0, lip * 0.5 - edge * 0.7, 0)) * my.relief * rock);
        s.roughness = mix(s.roughness, 0.86 - 0.1 * small.w, rock);
        s.open *= 1 - rock * (1 - saturate(0.85 + 0.6 * small.w + 0.3 * big.w) * (1 - 0.6 * crack) * (1 - 0.5 * edge));
    }
    if (grass > 0.01) {
        float4 clumps = mountains(q * 0.16, 4, p.pixel * 0.16), tufts = mountains(q * 3.2, 5, p.pixel * 3.2);
        float3 dry = mix(float3(0.88, 0.96, 1.02), float3(1.13, 1.04, 0.95), saturate(0.5 + clumps.w));
        s.color = mix(s.color, s.color * dry * float3(1.2, 1.2, 1.5) * (1 + 0.3 * clumps.w + 1.0 * tufts.w), grass);
        s.normal = leaned(s.normal, p, clumps.xyz * 0.16, 0.3 * my.relief * grass);
        s.normal = leaned(s.normal, p, tufts.xyz * 3.2, 0.07 * my.relief * grass);
        s.open *= 1 - grass * 0.3 * saturate(0.2 - tufts.w);
    }
    if (snow > 0.01) {
        float4 wind = mountains(q * float3(0.35, 0.35, 0.9), 4, p.pixel);
        s.normal = leaned(s.normal, p, wind.xyz * float3(0.35, 0.35, 0.9), 0.22 * my.relief * snow);
        s.roughness = mix(s.roughness, 0.7, snow);
        s.color *= 1 + 0.06 * wind.w * snow;
    }
    return s;
}
