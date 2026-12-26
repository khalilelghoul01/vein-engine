// Everything on the screen is a rectangle with a kind. Colours come in as people write them and leave as light, times how solid they are.
#include <metal_stdlib>
using namespace metal;

struct One {
    float4 box;         // left, top, width, height, in pixels
    float4 uv;          // left, top, right, bottom, for letters and images
    float4 color;       // as written, and how solid
    float4 more;        // by kind
    float4 other;       // a second colour, by kind
    uint kind;
    float turn;         // radians
    float2 about;       // the point it turns and grows around
};
struct Page { float2 size; float2 unused; };

struct Out {
    float4 at [[position]];
    float2 p;                                   // from the middle, in pixels
    float2 uv;
    float2 half_size [[flat]];
    float4 color [[flat]];
    float4 more [[flat]];
    float4 other [[flat]];
    uint kind [[flat]];
};

enum { BOX = 0, LETTER = 1, COLORED = 2, IMAGE = 3, HEART = 4, BAR = 5, COIN = 6, COVER = 7, ARROW = 8, DIM = 9, CHART = 10, RING = 11, SHADE = 12, STAR = 13, VIEW = 14, SIGN = 15, VEIL = 16 };

static float3 light(float3 c) { return select(pow((c + 0.055) / 1.055, 2.4), c / 12.92, c <= 0.04045); }

vertex Out face_vertex(uint v [[vertex_id]], uint i [[instance_id]], constant One *all [[buffer(0)]], constant Page &page [[buffer(1)]]) {
    One o = all[i];
    float2 corner = float2(v & 1, v >> 1);
    // Room for soft edges.
    float extra = o.kind == BOX ? o.more.y + 1.0 : (o.kind == HEART || o.kind == COIN || o.kind == RING || o.kind == STAR) ? o.more.w + 1.0 : o.kind == SIGN ? max(o.more.w, o.more.y) + 1.0 : (o.kind == LETTER || o.kind == COLORED || o.kind == COVER || o.kind == DIM || o.kind == IMAGE) ? 0.0 : 1.0;
    float2 half_size = o.box.zw * 0.5;
    float2 p = (corner * 2.0 - 1.0) * (half_size + extra);
    float2 at = o.box.xy + half_size + p;
    if (o.turn != 0.0) { float s = sin(o.turn), c = cos(o.turn); float2 q = at - o.about; at = o.about + float2(q.x * c - q.y * s, q.x * s + q.y * c); }
    Out r;
    r.at = float4(at.x / page.size.x * 2.0 - 1.0, 1.0 - at.y / page.size.y * 2.0, 0.0, 1.0);
    r.p = p;
    r.uv = mix(o.uv.xy, o.uv.zw, corner);
    r.half_size = half_size;
    r.color = o.color;
    r.more = o.more;
    r.other = o.other;
    r.kind = o.kind;
    return r;
}

static float round_box(float2 p, float2 h, float r) { r = min(r, min(h.x, h.y)); float2 q = abs(p) - h + r; return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r; }
static float edge(float d) { return saturate(0.5 - d); }

// How solid something has to be in light so that it looks as solid as people expect from the number. Without this, dark things would look thin.
static float solid(float a, float3 c) {
    float bright = dot(c, float3(0.3, 0.59, 0.11));
    return mix(1.0 - pow(max(1.0 - a, 0.0), 2.2), pow(max(a, 0.0), 1.45), smoothstep(0.1, 0.75, bright));
}
static float4 give(float3 c, float a) { a = solid(saturate(a), c); return float4(light(c) * a, a); }

static float heart(float2 p) {                  // about -1 to 1, y upwards, after Inigo Quilez, with round ends
    const float k = 0.66;
    p = p * float2(k, k * 1.04) + float2(0.0, 0.53); p.x = abs(p.x);
    float d;
    if (p.x + p.y > 1.0) d = length(p - float2(0.25, 0.75)) - sqrt(2.0) / 4.0;
    else { float2 a = p - float2(0.0, 1.0), b = p - 0.5 * max(p.x + p.y, 0.0); d = sqrt(min(dot(a, a), dot(b, b))) * sign(p.x - p.y); }
    return d / k - 0.14;
}
// A soft shade in the form of a thing.
static float shade(float d, float soft) { float k = saturate((soft - d) / (soft * 2.0)); return k * k * (3.0 - 2.0 * k); }
static float star(float2 p, float r, float inner) {         // five points
    const float2 k1 = float2(0.809016994375, -0.587785252292), k2 = float2(-k1.x, k1.y);
    p.x = abs(p.x); p -= 2.0 * max(dot(k1, p), 0.0) * k1; p -= 2.0 * max(dot(k2, p), 0.0) * k2; p.x = abs(p.x); p.y -= r;
    float2 ba = inner * float2(-k1.y, k1.x) - float2(0, 1);
    float h = clamp(dot(p, ba) / dot(ba, ba), 0.0, r);
    return length(p - ba * h) * sign(p.y * ba.x - p.x * ba.y);
}
static float three(float2 p, float2 a, float2 b, float2 c) {                                          // a triangle
    float2 e0 = b - a, e1 = c - b, e2 = a - c, v0 = p - a, v1 = p - b, v2 = p - c;
    float2 q0 = v0 - e0 * saturate(dot(v0, e0) / dot(e0, e0)), q1 = v1 - e1 * saturate(dot(v1, e1) / dot(e1, e1)), q2 = v2 - e2 * saturate(dot(v2, e2) / dot(e2, e2));
    float s = sign(e0.x * e2.y - e0.y * e2.x);
    float2 d = min(min(float2(dot(q0, q0), s * (v0.x * e0.y - v0.y * e0.x)), float2(dot(q1, q1), s * (v1.x * e1.y - v1.y * e1.x))), float2(dot(q2, q2), s * (v2.x * e2.y - v2.y * e2.x)));
    return -sqrt(d.x) * sign(d.y);
}
// The signs of Marker, about -1 to 1, y upwards. `cut`: what is open in them, where their dark rim shows through.
static float flat_box(float2 p, float2 h) { float2 q = abs(p) - h; return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)); }
static float symbol(float2 p, int which, thread float &cut) {
    cut = 1e3;
    switch (which) {
    case 1: return star(p, 0.88, 0.5) - 0.1;
    case 2: {                                   // flag
        float2 q = p - float2(0.12, 0.3); q.y -= 0.09 * sin(q.x * 4.6);
        return min(flat_box(p - float2(-0.52, -0.05), float2(0.05, 0.85)) - 0.04, flat_box(q, float2(0.52, 0.4)) - 0.05);
    }
    case 3: return heart(p * 1.08) / 1.08;
    case 4: {                                   // key, leaning
        float2 q = float2(p.x * 0.819 + p.y * 0.574, -p.x * 0.574 + p.y * 0.819);
        cut = length(q - float2(0, 0.5)) - 0.15;
        float shaft = flat_box(q - float2(0, -0.36), float2(0.075, 0.52)) - 0.035;
        float teeth = min(flat_box(q - float2(0.2, -0.76), float2(0.14, 0.06)), flat_box(q - float2(0.17, -0.48), float2(0.11, 0.06))) - 0.03;
        return min(min(length(q - float2(0, 0.5)) - 0.42, shaft), teeth);
    }
    case 5: {                                   // door: round above, with a handle
        cut = length(p - float2(0.24, -0.12)) - 0.1;
        float2 q = p - float2(0, -0.05); q.y = q.y > 0.3 ? q.y - 0.3 : min(q.y + 0.75, 0.0);
        return (p.y > 0.25 ? length(q) - 0.56 : flat_box(p - float2(0, -0.3), float2(0.52, 0.56)) - 0.04);
    }
    case 6: {                                   // person: a head over shoulders
        float body = max(length((p - float2(0, -0.86)) * float2(1, 0.86)) - 0.74, -p.y - 0.8);
        return min(length(p - float2(0, 0.44)) - 0.38, body - 0.03);
    }
    case 7: {                                   // danger: a sign at the road
        cut = min(flat_box(p - float2(0, 0.08), float2(0.035 + 0.04 * saturate(p.y * 2.0 + 0.4), 0.26)) - 0.045, length(p - float2(0, -0.42)) - 0.105);
        return three(p, float2(0, 0.72), float2(0.76, -0.6), float2(-0.76, -0.6)) - 0.16;
    }
    case 8: {                                   // house
        cut = flat_box(p - float2(0, -0.52), float2(0.13, 0.27)) - 0.04;
        float roof = three(p, float2(0, 0.78), float2(0.86, 0.06), float2(-0.86, 0.06)) - 0.09;
        return min(min(roof, flat_box(p - float2(0, -0.32), float2(0.56, 0.42)) - 0.05), flat_box(p - float2(0.48, 0.5), float2(0.09, 0.24)) - 0.02);
    }
    case 9: {                                   // lock
        cut = min(length(p - float2(0, -0.2)) - 0.13, flat_box(p - float2(0, -0.42), float2(0.02, 0.14)) - 0.04);
        float2 q = p - float2(0, 0.24); q.y = max(q.y, 0.0);
        return min(flat_box(p - float2(0, -0.34), float2(0.5, 0.36)) - 0.12, max(abs(length(q) - 0.36) - 0.1, -p.y - 0.1));
    }
    default: return length(p) - 0.62;
    }
}
static float dice(float2 p) { p = fract(p * float2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
// Hides the steps between two almost equal shades.
static float grain(float2 at) { return (fract(52.9829189 * fract(dot(floor(at), float2(0.06711056, 0.00583715)))) - 0.5) / 255.0; }

fragment float4 face_fragment(Out o [[stage_in]], texture2d<float> letters [[texture(0)]], texture2d<float> colored [[texture(1)]], texture2d<float> image [[texture(2)]], texture2d<float> chart [[texture(3)]]) {
    constexpr sampler near_by(filter::linear, coord::pixel, address::clamp_to_zero);
    constexpr sampler smooth(filter::linear, mip_filter::linear, address::clamp_to_edge);
    float2 p = o.p, h = o.half_size;
    float3 c = o.color.rgb;
    float a = o.color.a;
    switch (o.kind) {
    case LETTER: { float2 s = letters.sample(near_by, o.uv).rg; return give(c, a * (o.more.x > 0.5 ? s.g : s.r)); }
    case COLORED: { float4 s = colored.sample(near_by, o.uv); return s * a; }
    case BOX: {
        float d = round_box(p, h, o.more.x);
        float soft = o.more.y;
        if (soft <= 0.0) return give(c, a * edge(d));
        float k = 1.0 - smoothstep(-soft, soft, d);
        return give(c, a * k + grain(o.at.xy) * k);
    }
    case IMAGE: {
        float4 s = image.sample(smooth, o.uv);
        float k = a * edge(round_box(p, h, o.more.x));
        return float4(s.rgb * light(c), s.a) * k;
    }
    case HEART: {                               // more: how full, how thick its shade is
        float r = h.y;
        float2 q = float2(p.x, -p.y) / r;
        float d = heart(q) * r;
        if (o.more.w > 0.0) return give(c, a * shade(d, o.more.w));
        float full = edge((p.x / h.x * 0.5 + 0.5 - o.more.x) * h.x * 2.0 + 0.5);
        if (o.more.x >= 1.0) full = 1.0; else if (o.more.x <= 0.0) full = 0.0;
        float inside = edge(d);
        // A little light from above, so that it is a thing and not a sign.
        float3 warm = mix(c * 0.86, min(c * 1.1 + 0.05, 1.0), smoothstep(-0.7, 0.8, q.y));
        float4 on = give(warm, a * inside), off = give(o.other.rgb, o.other.a * inside);
        return mix(off, on, full);
    }
    case BAR: {                                 // more: how full, how full a moment ago
        float r = h.y;
        float inside = edge(round_box(p, h, r));
        float x = p.x + h.x, w = h.x * 2.0;
        // The end of the filling is as round as the bar.
        float at = max(o.more.x * w, 0.0), was = max(o.more.y * w, 0.0);
        float full = o.more.x <= 0.0 ? 0.0 : edge(round_box(float2(x - at * 0.5, p.y), float2(max(at * 0.5, 0.0), h.y), r)) * saturate(at / r);
        float lost = o.more.y <= o.more.x + 0.002 ? 0.0 : edge(round_box(float2(x - was * 0.5, p.y), float2(max(was * 0.5, 0.0), h.y), r));
        float4 r0 = give(o.other.rgb, o.other.a * inside);
        r0 = mix(r0, give(float3(1.0, 0.93, 0.85), a * 0.85), lost * inside);
        float3 lit = mix(c * 0.9, min(c * 1.08 + 0.03, 1.0), smoothstep(h.y, -h.y, p.y));
        return mix(r0, give(lit, a), full * inside);
    }
    case COIN: {
        float r = h.y, d = length(p) - r;
        if (o.more.w > 0.0) return give(c, a * shade(d, o.more.w));
        float ring = smoothstep(-0.34 * r - 0.7, -0.34 * r + 0.7, d);
        float3 face = mix(c * 0.82, min(c * 1.06 + 0.04, 1.0), ring);
        // A bright edge at the upper left.
        face = mix(face, min(c * 1.15 + 0.2, 1.0), ring * smoothstep(0.35, 0.95, dot(p / r, float2(-0.6, -0.8))) * 0.8);
        return give(face, a * edge(d));
    }
    case RING: {                                // more: how thick, and how much of it from the top on to the right, 0 is all
        if (o.more.y > 0.0) {
            float t = o.more.x * 0.5, r = h.y - t, end = o.more.y * 6.2831853;
            float at = atan2(p.x, -p.y); if (at < 0.0) at += 6.2831853;
            // Round ends.
            float d = at <= end ? abs(length(p) - r) - t : min(length(p - float2(0.0, -r)), length(p - r * float2(sin(end), -cos(end)))) - t;
            return give(c, a * edge(d));
        }
        float d = abs(length(p) - h.y + o.more.x * 0.5) - o.more.x * 0.5; return give(c, a * (o.more.w > 0.0 ? shade(d, o.more.w) : edge(d)));
    }
    case STAR: { float r = h.y; float d = star(float2(p.x, -p.y) / r, 0.88, 0.5) * r - r * 0.1; return give(c, a * (o.more.w > 0.0 ? shade(d, o.more.w) : edge(d))); }
    case ARROW: {                               // points up. more: how wide its dark edge is
        float2 q = p / h.y;
        float d = max(three(q, float2(0.0, -0.78), float2(0.62, 0.68), float2(-0.62, 0.68)), 0.0 - three(q, float2(0.0, 0.34), float2(0.9, 1.1), float2(-0.9, 1.1))) * h.y - h.y * 0.1;
        float4 under = give(o.other.rgb, o.other.a * edge(d - o.more.x));
        float4 top = give(c, a * edge(d));
        return top + under * (1.0 - top.a);
    }
    case SHADE: {                               // darker and darker towards the lower edge
        float k = p.y / h.y * 0.5 + 0.5;
        k = k * k * (3.0 - 2.0 * k);
        return give(c, a * k + grain(o.at.xy) * step(0.004, k));
    }
    case DIM: {                                 // more: how much of it is left in the middle
        float far = length(p / h) / 1.414;
        float k = mix(o.more.x, 1.0, smoothstep(0.0, 0.85, far));
        return give(c, a * k + grain(o.at.xy));
    }
    case COVER: {                               // more: which, how closed from 0 to 1, whether it is opening. other: a point, and a size
        float t = o.more.y;
        bool out = o.more.z > 0.5;
        float2 at = p + h;
        float k = 0.0;
        if (o.more.x < 1.5) { k = t; float x = k * a; float aa = 1.0 - pow(1.0 - x, 2.2); return float4(light(c) * aa, aa); }
        else if (o.more.x < 2.5) {              // circle
            float2 mid = o.other.xy;
            float far = length(max(mid, h * 2.0 - mid));
            k = 1.0 - edge(length(at - mid) - (1.0 - t) * (far + 2.0));
            if (t >= 1.0) k = 1.0;
        } else if (o.more.x < 3.5) {            // wipe: leaning, from left to right, and on to the right
            float lean = h.y * 0.5, w = h.x * 2.0 + lean + 2.0;
            float x = at.x + (at.y / (h.y * 2.0)) * lean;
            k = out ? edge((w * (1.0 - t)) - x) : edge(x - w * t);
        } else if (o.more.x < 4.5) {            // slide: a curtain that comes up from below and goes on upwards
            float tall = h.y * 2.0, bend = h.y * 0.34;
            float m = 1.0 - (p.x / h.x) * (p.x / h.x);
            k = out ? edge(at.y - ((tall + bend) * t - bend * (1.0 - m))) : edge(((tall + bend) * (1.0 - t) - bend * m) - at.y);
            if (t >= 1.0) k = 1.0;
        } else {                                // blocks, one after the other, not all in a row
            float size = o.other.z;
            float2 n = floor(at / size), q = at - (n + 0.5) * size;
            float2 many = ceil(h * 2.0 / size);
            float when = (n.x / many.x * 0.6 + dice(n + 0.5) * 0.4) * 0.72;
            if (out) when = 0.72 - when;
            float grown = saturate((t - when) / 0.28);
            grown = grown * grown * (3.0 - 2.0 * grown);
            k = grown >= 1.0 ? 1.0 : grown <= 0.0 ? 0.0 : edge(max(abs(q.x), abs(q.y)) - grown * size * 0.56);
        }
        return float4(light(c), 1.0) * k * a;
    }
    case VIEW: {                                // what a camera sees, under a map. more: rounding. other: two rows from here to its picture, uv: what is added
        float2 q = p / h, at = float2(dot(q, o.other.xy), dot(q, o.other.zw)) + o.more.zw;
        float4 s = image.sample(smooth, at);
        // A little beyond the picture its edge goes on, for as long as the newer one takes.
        float2 past = max(-at, at - 1.0);
        float in = 1.0 - smoothstep(0.08, 0.2, max(past.x, past.y));
        return float4(mix(light(float3(0.045, 0.05, 0.065)), s.rgb * light(c), in), 1.0) * a * edge(round_box(p, h, o.more.x));
    }
    case SIGN: {                                // more: which one, and how wide its dark rim is. other: the rim's colour
        float cut, r = h.y;
        float d = symbol(float2(p.x, -p.y) / r, int(o.more.x + 0.5), cut) * r;
        if (o.more.w > 0.0) return give(c, a * shade(d, o.more.w));
        float4 under = give(o.other.rgb, o.other.a * edge(d - o.more.y));
        float4 top = give(mix(c * 0.93, min(c * 1.05 + 0.02, 1.0), smoothstep(r, -r, p.y)), a * edge(max(d, -cut * r)));
        return top + under * (1.0 - top.a);
    }
    case VEIL: {                                // dark where nobody has been. more: rounding; the rest of it, other and color: a matrix from here to the picture of what is known
        float3 q = float3(p / h, 1.0);
        float3 at = float3(dot(o.more.yzw, q), dot(o.other.xyz, q), dot(o.color.xyz, q));
        constexpr sampler dark_beyond(filter::linear, address::clamp_to_zero);
        float known = at.z > 0.0 ? smoothstep(0.12, 0.82, image.sample(dark_beyond, at.xy / at.z).r) : 0.0;
        return give(float3(0.078, 0.088, 0.112) + grain(o.at.xy), a * (1.0 - known) * edge(round_box(p, h, o.more.x)));
    }
    case CHART: {                               // the small map. more: rounding
        float4 s = chart.sample(smooth, o.uv);
        float k = a * edge(round_box(p, h, o.more.x));
        return s * k;
    }
    }
    return float4(0.0);
}

// The small map: the scene from above, cut open over the player's head.
struct Lay { float4 a, b, c; float4 color; };   // rows of a matrix from the model to the map, z is depth from 0 at the top to 1. color.a: how deep that is, below 0 for a solid thing that is cut through
struct Seen { float4 at [[position]]; float3 where; float3 color [[flat]]; float cut [[flat]]; };
vertex Seen chart_vertex(uint v [[vertex_id]], const device packed_float3 *points [[buffer(0)]], constant Lay &l [[buffer(1)]]) {
    float4 p = float4(float3(points[v]), 1.0);
    Seen s;
    s.at = float4(dot(l.a, p), dot(l.b, p), dot(l.c, p), 1.0);
    s.where = float3(s.at.x, s.at.y, abs(l.color.a) * s.at.z);
    s.color = l.color.rgb; s.cut = l.color.a < 0.0;
    return s;
}
// cut: metres over the player's feet where the scene is cut open, metres from there to the lowest that is drawn, and how far up it gets lighter and down darker.
struct Cap { float4 color [[color(0)]]; float depth [[depth(any)]]; };
// The shadow of a thing on the ground around the player: everything is laid flat a little over it, to the lower right. The depth lets each place get dark once.
struct Cast { float4 at [[position]]; float high; };
vertex Cast shade_vertex(uint v [[vertex_id]], const device packed_float3 *points [[buffer(0)]], constant Lay &l [[buffer(1)]], constant float4 &cut [[buffer(2)]], constant float2 &by [[buffer(3)]]) {
    float4 p = float4(float3(points[v]), 1.0);
    Cast s;
    s.high = cut.x - dot(l.c, p) * cut.y;
    s.at = float4(dot(l.a, p) + by.x * max(s.high, 0.0), dot(l.b, p) - by.y * max(s.high, 0.0), (cut.x - 0.16) / cut.y, 1.0);
    return s;
}
fragment float4 shade_fragment(Cast s [[stage_in]]) { if (s.high < 0.3) discard_fragment(); return float4(0.0, 0.0, 0.0, 0.4); }
fragment Cap chart_fragment(Seen s [[stage_in]], bool front [[front_facing]], constant float4 &cut [[buffer(0)]]) {
    // Where the scene is cut open, the inner side of a thing can be seen: that is a wall, a trunk, a cupboard, and it is filled evenly and light.
    // It lies where the cut is, so nothing that is lower hides it.
    if (front) return { float4(light(mix(s.color, float3(0.86, 0.88, 0.91), 0.72)), 1.0), s.cut > 0.5 ? 0.0 : s.at.z };
    float3 n = normalize(cross(dfdx(s.where), dfdy(s.where)) + float3(0.0, 0.0, 1e-9));
    float level = abs(n.z);
    // Metres over the player's feet. What stands on the floor is lighter than the floor, and what is far below is dark.
    float up = cut.x - s.at.z * cut.y;
    float tone = up >= 0.0 ? mix(0.62, 1.12, saturate(up / cut.z)) : mix(0.62, 0.3, saturate(-up / cut.w));
    float3 c = s.color * tone;
    c = mix(c * 1.2 + 0.06, c, smoothstep(0.2, 0.7, level));
    return { float4(light(saturate(c)), 1.0), s.at.z };
}
