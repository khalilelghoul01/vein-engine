/// A brain coral: ridges that wind over it, with a groove along the top of each and dark valleys between.

/// The colour of the ridges.
ridge: #b9a24e
/// The colour of the valleys.
valley: #3f6b3a
/// How far apart the ridges are, in metres. From 0.005 to 0.5.
apart: 0.021
/// How deep the valleys are. From 0 to 2.
relief: 1

float winding(float3 q, float fine) {
    float4 a = mountains(q * 0.34, 2, fine * 0.34);
    return a.w * 9.0;
}

Look surface(Look s, Place p, Settings my) {
    float3 q = p.at / my.apart + p.chance * 91;
    float fine = p.pixel / my.apart;
    float far = ramp(0.75, 0.25, fine);                                     // from far away the ridges are one even colour
    float h = winding(q, fine), step_ = max(0.08, fine);
    float3 slope = float3(winding(q + float3(step_, 0, 0), fine), winding(q + float3(0, step_, 0), fine), winding(q + float3(0, 0, step_), fine)) - h;
    float wave = cos(h * 3.1416), up = 0.5 + 0.5 * wave;                    // 1 on a ridge, 0 in a valley
    float top = ramp(0.2, 0.75, up), groove = ramp(0.93, 0.995, up) * 0.5;
    float4 grain = mountains(q * 2.2, 2, fine * 2.2);
    float3 c = mix(my.valley, my.ridge, top) * (0.9 + 0.35 * grain.w) * (1 - groove * 0.5);
    float3 even = mix(my.valley, my.ridge, 0.55);
    s.color = mix(even, c, far) * (0.8 + 0.3 * noise(p.at * 3 + 5));
    s.normal = leaned(s.normal, p, -sin(h * 3.1416) * slope / step_ * 1.57 / my.apart * 0.5, my.apart * 0.42 * my.relief * far);
    s.open = mix(0.8, 0.35 + 0.65 * top, far);
    s.roughness = 0.65;
    s.metallic = 0;
    return s;
}
