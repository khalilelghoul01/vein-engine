// The last step to a window: the picture, and what stands on the screen over it. Not part of the text that all other shaders share, so that a window
// has something to show while those are still being made.
#include <metal_stdlib>
using namespace metal;
struct Over { float4 at [[position]]; float2 uv; };
struct How { float2 share; float2 share_over; float4 ground; float bright; float picture; float over; float unused; };   // which part of each texture is used; the colour where there is no picture, as light

vertex Over window_vertex(uint k [[vertex_id]]) {
    float2 p = float2(k == 1 ? 3 : -1, k == 2 ? -3 : 1);
    return { float4(p, 0, 1), float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5) };
}
static float3 to_light(float3 c) { return select(pow((c + 0.055) / 1.055, 2.4), c / 12.92, c <= 0.04045); }

fragment float4 window_fragment(Over o [[stage_in]], texture2d<float> picture [[texture(0)]], texture2d<float> over [[texture(1)]], sampler s [[sampler(0)]], sampler t [[sampler(1)]], constant How &k [[buffer(0)]]) {
    float3 c = k.ground.rgb;
    if (k.picture > 0) {
        c = picture.sample(s, o.uv * k.share).rgb;
        // As the wheel on a screen does it: black stays black and white stays white.
        if (k.bright != 1) c = pow(c, 1 / k.bright);
        c = mix(k.ground.rgb, to_light(c), k.picture);
    }
    const float4 u = k.over > 0 ? over.sample(t, o.uv * k.share_over) * k.over : 0;
    return float4(c * (1 - u.a) + u.rgb, 1);
}
