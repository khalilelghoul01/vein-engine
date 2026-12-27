static float4 smooth_past(texture2d<float> t, sampler s, float2 uv, float2 size, float2 room) {
    // A sharp filter over 4 by 4 pixels in five reads (after Jorge Jimenez, 2016). Every picture is read from the one before, so whatever this takes from a thin
    // line is taken again and again: alone it leaves a moving line two thirds of what it has when it stands. `more` gives that back, most of all half way between two
    // pixels, where most is lost. It adds up to nothing and does not move anything (other cubic filters do, by up to half a pixel once 15 pictures are together).
    float2 p = uv * size, mid = floor(p - 0.5) + 0.5, f = p - mid, more = 0.08 * f * (1 - f);
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)) - more, w1 = 1 + f * f * (-2.5 + 1.5 * f) + more, w2 = f * (0.5 + f * (2.0 - 1.5 * f)) + more, w3 = f * f * (-0.5 + 0.5 * f) - more;
    float2 w12 = w1 + w2, a = (mid - 1) / room, b = (mid + w2 / w12) / room, c = (mid + 2) / room, low = 0.5 / room, high = (size - 0.5) / room;
    a = clamp(a, low, high); b = clamp(b, low, high); c = clamp(c, low, high);
    const float mid_ = w12.x * w12.y, up = w12.x * w0.y, left = w0.x * w12.y, right = w3.x * w12.y, down = w12.x * w3.y;
    const float4 sum = t.sample(s, b, level(0)) * mid_ + t.sample(s, float2(b.x, a.y), level(0)) * up + t.sample(s, float2(a.x, b.y), level(0)) * left
        + t.sample(s, float2(c.x, b.y), level(0)) * right + t.sample(s, float2(b.x, c.y), level(0)) * down;
    return max(sum / (mid_ + up + left + right + down), 0);
}

// What a picture remembers besides its colours. x: how lately something thinner than a pixel was seen here, 1 now, 0 long ago. yz: how it moves against what is behind it,
// in pixels a picture: in steps of 1/63 up to 1.5, as an error adds up over the pictures, and from there to 16 in steps of 7 hundredths, for birds and slow machines. w: how far away it is, in steps of 4 hundredths.
struct Settled { float4 light [[color(0)]]; float4 memo [[color(1)]]; };
// With a lens also the part of the light that is sharp, times how much of the pixel that is (in alpha). A pixel at an edge shows a bit of each side, and only while the
// pictures are put together is it known which light came from which distance. The rest of the light is what gets soft.
struct SettledLens { float4 light [[color(0)]]; float4 memo [[color(1)]]; float4 crisp [[color(2)]]; };
struct Both { float4 light, memo, crisp; };
static bool broken(float4 v) { return any((as_type<uint4>(v) & 0x7f800000u) == 0x7f800000u); }      // the compiler leaves out `isnan`, so the bits are looked at
struct Lens {
    float4 size;                                             // of the finished picture, and 1 over it
    float4 blur;                                             // x: f * f / 2N over the height of the sensor, in halves of the pixels of the picture. y: f. z: the largest radius, in those pixels. w: a number that differs between pictures
    float4 form;                                             // x: blades, 0 for a round opening. y: how it is turned. z: how round the blades make it, 0 to 1. w: squeeze, 1 is a circle
    float4 focus;                                            // x: 1 over the distance wanted, below 0 for what is in the middle. y: how far it gets there with this picture. z: 1 when there is no focus from before. w: how narrow blurred lights get at the edge of the picture
};
static float unsharp(float d, float at, constant Lens &k) {  // the radius for something d metres away. at: 1 over the distance of the focus
    return clamp(k.blur.x * (at - 1 / max(d, 1e-3)) / max(1 - k.blur.y * at, 0.05), -k.blur.z, k.blur.z);
}
// How much of the soft pictures a pixel takes when a point there becomes a disc with this radius, in pixels. A picture of half the size is already as soft as a radius of 2 pixels makes it, so where little is
// blurred it is much less.
template <typename T> static T softness(T r) { return max(r * r / (r * r + 4), smoothstep(T(3), T(8), abs(r))) * smoothstep(T(0.3), T(1), abs(r)); }

static float2 apart_in(float4 memo) {
    const float2 code = memo.yz * 255 - 128, c = abs(code);
    return sign(code) * select(c / 63.5, 1.5 * exp2((c - 95.25) * 0.107), c > 95.25);
}
static float4 memo_of(float lately, float2 apart, float far) {
    const float2 c = abs(apart), code = select(c * 63.5, 95.25 + log2(max(c, 1.0) / 1.5) / 0.107, c > 1.5);
    return float4(any(c > 16) ? 0 : lately, (sign(apart) * min(round(code), 127.0) + 128) / 255, far);      // what is faster still is not remembered: a wrong way would leave a row of dots
}
static float4 far_code(float4 metres) { return saturate((log2(max(metres, 0.05)) + 4.3) * (17.7 / 255)); }
static float4 with(float4 memo, float as_file) { memo.w = as_file; return memo; }
static float light_of(float3 c) { return dot(c, float3(0.25, 0.5, 0.25)); }

// The depth of a place a little behind that of depth z: 2 hundredths of its distance and a centimetre.
static float beyond(float4 rows, float z) {
    const float at = (rows.x * z + rows.y) / (rows.z * z + rows.w), then = at * 1.02 + (at < 0 ? -0.01 : 0.01);
    return (rows.y - then * rows.w) / (then * rows.z - rows.x);
}

template <bool LENS> static Both settled(Full i, constant Globals &g, constant Settle &k, constant Lens *lens, float4 rows, float focus, texture2d<float> now, depth2d<float> near,
                                        texture2d<float> move, texture2d<float> past, depth2d<float> last_near, texture2d<float> last_memo, texture2d<float> last_crisp, sampler s) {
    float2 uv = i.at.xy * k.size.zw;
    // In the present picture everything is moved by the shift.
    float2 p = (uv + g.shift.xy * float2(0.5, -0.5)) * g.size.xy, per = k.size.xy * g.size.zw;
    int2 at = int2(floor(p)), last = int2(g.size.xy) - 1, closest = clamp(at, int2(0), last);
    float4 sum = 0, wide_sum = 0;                            // sharp, and soft for places without a past
    float3 mean = 0, square = 0, lowest = 1e9, highest = 0;
    float sure = 0, z = 1, trust = 1, deep[9];
    float4 crisp = 0;                                        // the part of the light that the lens draws as points, and how much of the pixel it is
    const float to_soft = LENS ? 2 * lens->blur.x / max(1 - lens->blur.y * focus, 0.05) : 0;
    float as_file = 0, file_low = 1, file_high = 0;          // how much of it shows as it is in a file, see fs_flat
    // The weight of a neighbour is one number for its column times one for its row.
    const float2 mid = (float2(at) + 0.5 - p) * per;
    const float3 dx = mid.x + float3(-1, 0, 1) * per.x, dy = mid.y + float3(-1, 0, 1) * per.y, ex = exp(-2.29 * dx * dx), ey = exp(-2.29 * dy * dy);
    const float soft = -1.1 / (per.x * per.x);
    const float3 sx = exp(soft * dx * dx), sy = exp(soft * dy * dy);
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        int2 q = clamp(at + int2(x, y), int2(0), last);
        const float4 lit = now.read(uint2(q));
        const float3 c = lit.rgb;
        trust = min(trust, lit.a);                           // below 1 where particles fly: the picture before was another one
        const float w = ex[x + 1] * ey[y + 1], w_wide = sx[x + 1] * sy[y + 1];
        sum += float4(c, 1) * (w + 1e-5);
        const float file = saturate(lit.a - 1);
        as_file += file * (w + 1e-5); file_low = min(file_low, file); file_high = max(file_high, file);
        wide_sum += float4(c, 1) * w_wide;
        sure = max(sure, w);
        mean += c; square += c * c; lowest = min(lowest, c); highest = max(highest, c);
        float o = near.read(uint2(q));
        deep[(y + 1) * 3 + x + 1] = o;
        if (o < z) { z = o; closest = q; }
        if (LENS) crisp += float4(c, 1) * ((w + 1e-5) * (1 - softness(to_soft * (focus - abs((rows.z * o + rows.w) / (rows.x * o + rows.y))))));
    }
    // Is there something here only one pixel wide: a wire, a bar, a twig? Then what is on both sides of it is farther away. First the pixel itself, then the nearest
    // one beside it.
    const int2 here = clamp(at, int2(0), last), aside = closest - here;
    float stands = 0;
    int2 back = here;                                        // a pixel of what is behind it
    if (deep[4] < 1) {
        const float behind = beyond(k.rows, deep[4]);
        for (int n = 0; n < 4; n++) if (deep[n] > behind && deep[8 - n] > behind) { stands = 1; closest = here; back = clamp(at + int2(n % 3, n / 3) - 1, int2(0), last); }
    }
    if (stands == 0 && z < 1 && any(aside != 0)) {
        const float behind = beyond(k.rows, z);
        if (deep[4] > behind) for (int n = 0; n < 4 && stands == 0; n++) {
            const int2 o = int2(n % 3, n / 3) - 1;
            stands = near.read(uint2(clamp(closest + o, int2(0), last))) > behind && near.read(uint2(clamp(closest - o, int2(0), last))) > behind;
        }
    }
    float3 c = sum.rgb / sum.a, first = per.x > 1.01 || k.how.x == 0 ? wide_sum.rgb / wide_sum.a : c;
    as_file /= sum.a;
    // The last place of the memo is for one of two: where something shows as it is in its file, for how much of it does; else for how far a thin thing was.
    #define MEMO(lately, apart, far, file) (k.last_size.z > 0 ? with(memo_of(lately, apart, 0), file) : memo_of(lately, apart, far))
    if (LENS) crisp /= sum.a;
    #define CRISP_AS(light) float4(crisp.rgb * (light) / max(c, 1e-4), crisp.a)
    const float4 crisp_first = CRISP_AS(first);
    if (k.how.z == 0) return { float4(first, sure), MEMO(stands, 0, 0, as_file), crisp_first };
    if (k.how.x > 0) {
        float4 old = past.read(uint2(i.at.xy));
        if (k.last_size.w > 0) old.a = k.last_size.w;
        float all = old.a + sure;
        const float4 memo = last_memo.read(uint2(i.at.xy));
        return { float4((old.rgb * old.a + c * sure) / max(all, 1e-5), min(all, k.how.y)), MEMO(max(stands, memo.x - 0.03), 0, memo.w, (memo.w * old.a + as_file * sure) / max(all, 1e-5)),
            LENS ? (last_crisp.read(uint2(i.at.xy)) * old.a + crisp * sure) / max(all, 1e-5) : 0 };
    }
    // Where was this before? Each place goes its own way; taking always the nearest thing would give every leaf a little too much of the way of the camera. Only beside
    // something in front the edge of that decides, so that it stays smooth. What lies behind goes another way then, and gets drawn out by the difference in every
    // picture: so the more the two differ, the fewer pictures count there.
    const float2 room = float2(past.get_width(), past.get_height());
    const bool beside = z < 1 && deep[4] > beyond(k.rows, z);
    float4 m = move.read(uint2(here));
    float few = 64;
    if (beside) {
        const float4 front = move.read(uint2(closest));
        if (m.z > 0 && stands == 0) few = max(3.0, 0.8 / max(length((front.xy - m.xy) * k.size.xy), 1e-3));
        m = front;
    }
    float2 moved = m.xy, apart = (moved - move.read(uint2(back)).xy) * k.size.xy;
    // A wire thinner than a pixel is hit by some of the pictures only. In the others nothing here looks like it, what is behind it moves another way, and what was
    // gathered would be thrown away as wrong. So for some pictures after it was seen last its own way is followed, and the past is believed as it is.
    // Only where nothing but one surface is left: among leaves the past belongs to other leaves, and there the pixels around show what may be. On a flat surface depth
    // goes in a straight line over the picture, however steeply one looks at it.
    bool missed = stands == 0 && m.w > 0;
    for (int n = 0; n < 4; n++) missed = missed && abs(deep[n] + deep[8 - n] - 2 * deep[4]) <= 0.04 * (1 - deep[4]) + 1e-6;
    if (missed) {
        const float4 memo = last_memo.read(uint2(clamp((uv + moved) * k.size.xy, float2(0), k.size.xy - 1)));
        if (memo.x > 0.1) { apart = apart_in(memo); moved += apart * k.size.zw; }
    }
    // The pictures from before may lie in a larger room, and nobody ever drew beyond their edge: what is read there may be anything.
    const float2 was = uv + moved, there = clamp(was * k.size.xy, 0.5, k.size.xy - 0.5) / room, inside = clamp(was * k.size.xy, 1.0, k.size.xy - 1) / room;
    const float expect = m.z, known = last_memo.sample(s, there, level(0)).x;
    // How far away the thin thing is: the one that is here now, or the one that was seen best where this comes from.
    const float4 lately = last_memo.gather(s, inside).wzxy, thins = last_memo.gather(s, inside, int2(0), component::w).wzxy;
    float best = max(max(lately.x, lately.y), max(lately.z, lately.w)), thin = best == lately.x ? thins.x : best == lately.y ? thins.y : best == lately.z ? thins.z : thins.w;
    if (stands > 0 && expect > 0) thin = far_code(float4(expect)).x;
    float4 then = 1e9;                                       // how far away what was there was, in metres
    const int2 last_one = int2(k.last_size.xy) - 1;
    if (expect > 0) { const int2 q = int2(floor(was * k.last_size.xy - 0.5)); for (int n = 0; n < 4; n++) then[n] = metres(k.last_rows, last_near.read(uint2(clamp(q + int2(n & 1, n >> 1), int2(0), last_one)))); }
    if (m.w == 0 || any(was < 0) || any(was > 1)) return { float4(first, sure * 0.5), MEMO(stands > 0 ? 0.35 : 0, apart, thin, as_file), crisp_first };
    // Something nearer was in front of it: that colour must not stay. At an edge the farther one may be found, which is no fault.
    if (max(max(then.x, then.y), max(then.z, then.w)) < expect * 0.97 - 0.03) return { float4(first, sure * 0.5), MEMO(stands > 0 ? 0.35 : 0, apart, thin, as_file), crisp_first };
    float3 old = smooth_past(past, s, was, k.size.xy, room).rgb;
    const float4 flat = past.sample(s, there, level(0));
    float weight = (k.last_size.w > 0 ? k.last_size.w : flat.a) * trust;
    // The same filter as for the light, without reading as often: what the sharp one makes of the light it makes of a part of it too.
    float4 old_crisp = LENS ? last_crisp.sample(s, there, level(0)) : 0;
    if (LENS) old_crisp.rgb *= clamp(old / max(flat.rgb, 1e-4), 0.5, 2.0);
    // One broken number in the past would stay for ever, and the glow would make a black patch of it.
    if (broken(float4(old, weight)) || (LENS && broken(old_crisp))) return { float4(first, sure * 0.5), MEMO(stands > 0 ? 0.35 : 0, apart, thin, as_file), crisp_first };
    // Not where something wide was one picture ago (nearer than what is here now, and not thin itself).
    float hold = missed ? max(known - 0.1, 0.0) * trust : 0;
    if (any(then < expect * 0.97 - 0.03 && (lately < 0.3 || (k.last_size.z == 0 && abs(far_code(then) - thin) > 1.7 / 255)))) { hold = 0; weight *= 0.25; }
    mean /= 9;
    // The past may be what is usual around here, but never darker or brighter than all of it.
    const float3 wide = sqrt(max(square / 9 - mean * mean, 0)) * 1.25 + 0.002, away = old - mean;
    const float3 t = abs(away) / max(select(min(wide, mean - lowest), min(wide, highest - mean), away > 0), 0.002);
    float out = max3(t);
    if (out > 1) {
        float3 kept = old;
        if (hold > 0) {                                      // the sharp filter shoots a little over what it reads, which would add up here
            const int2 q = int2(floor(was * k.size.xy - 0.5)), end = int2(k.size.xy) - 1;
            float3 low = 1e9, high = 0;
            for (int n = 0; n < 4; n++) { const float3 o = past.read(uint2(clamp(q + int2(n & 1, n >> 1), int2(0), end))).rgb; low = min(low, o); high = max(high, o); }
            kept = clamp(old, low, high);
        }
        old = mix(mean + away / out, kept, saturate(hold * 2.5));
        if (LENS) old_crisp = mix(mix(CRISP_AS(mean), old_crisp, 1 / out), old_crisp, saturate(hold * 2.5));
    }
    // The faster it moves, the less the past is worth, as each step blurs it a little. Some things say by themselves that they change (m.w).
    float speed = length(moved * k.size.xy), most = mix(k.how.y, k.how.y * 0.5, saturate(speed / 24)) * m.w;
    weight = min(weight, min(most, few));
    float all = weight + sure;
    // Believed as it is only after it was seen three times: until then the pixels around it clean away what was here before.
    if (file_high > 0) as_file = (clamp(last_memo.sample(s, there, level(0)).w, file_low, file_high) * weight + as_file * sure) / max(all, 1e-5);
    return { float4((old * weight + c * sure) / max(all, 1e-5), all), MEMO(stands > 0 ? min(known + 0.35, 1.0) : hold, apart, thin, as_file), (old_crisp * weight + crisp * sure) / max(all, 1e-5) };
}
fragment Settled fs_settle(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]],
                          texture2d<float> now [[texture(0)]], depth2d<float> near [[texture(1)]], texture2d<float> move [[texture(2)]], texture2d<float> past [[texture(3)]],
                          depth2d<float> last_near [[texture(4)]], texture2d<float> last_memo [[texture(5)]], sampler s [[sampler(3)]]) {
    const Both b = settled<false>(i, g, k, nullptr, 0, 0, now, near, move, past, last_near, last_memo, past, s);
    return { b.light, b.memo };
}
fragment SettledLens fs_settle_lens(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]], constant Lens &lens [[buffer(2)]], constant float4 &rows [[buffer(3)]],
                          texture2d<float> now [[texture(0)]], depth2d<float> near [[texture(1)]], texture2d<float> move [[texture(2)]], texture2d<float> past [[texture(3)]],
                          depth2d<float> last_near [[texture(4)]], texture2d<float> last_memo [[texture(5)]], texture2d<float> last_crisp [[texture(6)]], texture2d<float> focus [[texture(7)]],
                          sampler s [[sampler(3)]]) {
    const Both b = settled<true>(i, g, k, &lens, rows, focus.read(uint2(0)).x, now, near, move, past, last_near, last_memo, last_crisp, s);
    return { b.light, b.memo, b.crisp };
}

// Edges smoothed within one picture (after FXAA by Timothy Lottes, 2011): along an edge both ends of its step are looked for, and the pixel takes as much from
// the other side as the true line covers of it.
static float seen_as(float3 c) { return sqrt(light_of(c)); }
fragment float4 fs_alone(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]], texture2d<float> now [[texture(0)]], sampler s [[sampler(0)]]) {
    const float2 room = float2(now.get_width(), now.get_height()), high = (g.size.xy - 0.5) / room, low = 0.5 / room, px = 1 / room;
    const float2 at = i.at.xy * k.size.zw * g.size.xy * px;
    #define PICK(q) now.sample(s, clamp(q, low, high), level(0)).rgb
    #define SEEN(x, y) seen_as(PICK(at + float2(x, y) * px))
    const float3 c = PICK(at);
    const float m = seen_as(c), n = SEEN(0, -1), o = SEEN(0, 1), e = SEEN(1, 0), w = SEEN(-1, 0);
    const float top = max(max(max(n, o), max(e, w)), m), least = min(min(min(n, o), min(e, w)), m), range = top - least;
    const float as_file = now.read(uint2(min(i.at.xy * k.size.zw * g.size.xy, g.size.xy - 1))).a;
    if (range < max(0.03, top * 0.1)) return float4(c, as_file);
    const float nw = SEEN(-1, -1), ne = SEEN(1, -1), sw = SEEN(-1, 1), se = SEEN(1, 1);
    const bool flat = abs(nw + sw - 2 * w) + 2 * abs(n + o - 2 * m) + abs(ne + se - 2 * e) >= abs(nw + ne - 2 * n) + 2 * abs(w + e - 2 * m) + abs(sw + se - 2 * o);
    const float a = flat ? n : w, b = flat ? o : e;
    const bool first = abs(a - m) >= abs(b - m);
    const float2 across = (flat ? float2(0, px.y) : float2(px.x, 0)) * (first ? -1 : 1), along = flat ? float2(px.x, 0) : float2(0, px.y);
    const float middle = 0.5 * ((first ? a : b) + m), steep = max(abs(a - m), abs(b - m)) * 0.25;
    const float2 from = at + across * 0.5;
    const float steps[10] = { 1, 1, 1, 1, 1.5, 2, 2, 2, 4, 8 };
    float far[2], end[2];
    for (int side = 0; side < 2; side++) {
        far[side] = 0;
        for (int t = 0; t < 10; t++) {
            far[side] += steps[t];
            end[side] = seen_as(PICK(from + along * (side ? far[side] : -far[side]))) - middle;
            if (abs(end[side]) >= steep) break;
        }
    }
    const bool nearer = far[1] < far[0];
    const float span = far[0] + far[1], closer = min(far[0], far[1]);
    float shift = ((nearer ? end[1] : end[0]) < 0) != (m - middle < 0) ? 0.5 - closer / span : 0;
    // A dot or a thin line has no such edge: it takes a little of all around.
    const float round = (2 * (n + o + e + w) + nw + ne + sw + se) / 12, dot = smoothstep(0.0, 1.0, saturate(abs(round - m) / range));
    shift = max(shift, dot * dot * 0.6);
    return float4(PICK(at + across * shift), as_file);
    #undef PICK
    #undef SEEN
}
// Every pixel as it is, large ones when there are fewer of them than the screen has.
fragment float4 fs_plain(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]], texture2d<float> now [[texture(0)]]) {
    return now.read(uint2(min(i.at.xy * k.size.zw * g.size.xy, g.size.xy - 1)));
}

// ---------------------------------------------------------------- what moves while the shutter is open
// After "Next Generation Post Processing in Call of Duty: Advanced Warfare", Jimenez, 2014, and "A Fast and Stable Feature-Aware Motion Blur Filter", Guertin and
// others, 2014. First the fastest movement in each tile of the picture, then the fastest around each tile, and every pixel looks along that and along its own way for
// what passed over it, or what it uncovered. What stands still in front keeps its edge, as nothing behind it may cover it.

struct Smear { float4 size; float4 how; float4 from; };      // from: how far the picture with the movements is moved, in parts of it, and its size. size: of the finished picture. how: x how far things move on each side of now, in parts of the way since the last picture. y side of a tile, also the longest way. z a number that differs between pictures, w side of a tile in the 16 pixels of fs_faster
static float2 way(float4 move, constant Smear &k) {          // in pixels of the finished picture
    float2 v = move.xy * k.size.xy * k.how.x * (move.w > 0);
    return v * min(1.0, k.how.y / max(length(v), 1e-3));
}
// The fastest movement in 4 by 4 pixels, then in 4 by 4 of those, then in a tile and all around it. In z: how far others in there are from it at most. In one step it
// would take fifteen times as long, as a graphics card is slow with few pixels that read much.
fragment float4 fs_fastest(Full i [[stage_in]], constant Smear &k [[buffer(0)]], texture2d<float> move [[texture(0)]]) {
    const int2 from = int2(i.at.xy) * 4, last = int2(k.from.zw) - 1;
    float2 most = 0, low = 1e4, high = -1e4;
    for (int n = 0; n < 8; n++) {                            // every second one, as on a chess board
        const float2 v = way(move.read(uint2(min(from + int2((n & 1) * 2 + (n >> 1 & 1), n >> 1), last))), k);
        if (dot(v, v) > dot(most, most)) most = v;
        low = min(low, v); high = max(high, v);
    }
    return float4(most, length(max(high - most, most - low)), 0);
}
template <int MOST> static float4 fastest_of(texture2d<float> t, int2 from, int side, int2 last) {
    float3 all[MOST];
    float2 most = 0;
    const int count = min(side * side, MOST);
    for (int n = 0; n < count; n++) {
        all[n] = t.read(uint2(clamp(from + int2(n % side, n / side), int2(0), last))).xyz;
        if (dot(all[n].xy, all[n].xy) > dot(most, most)) most = all[n].xy;
    }
    float apart = 0;
    for (int n = 0; n < count; n++) apart = max(apart, length(all[n].xy - most) + all[n].z);
    return float4(most, apart, 0);
}
fragment float4 fs_faster(Full i [[stage_in]], constant Smear &k [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
    return fastest_of<16>(t, int2(i.at.xy) * 4, 4, int2(ceil(k.from.zw / 4)) - 1);
}
fragment float4 fs_nearby(Full i [[stage_in]], constant Smear &k [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
    const int side = int(k.how.w);                           // of a tile, in those 16 pixels
    return fastest_of<144>(t, (int2(i.at.xy) - 1) * side, side * 3, int2(ceil(k.from.zw / 16)) - 1);
}
static float3 lit(float3 c) { return c / max(1 - max3(c), 1.0 / 64); }        // as it was before it was squeezed. A single hot pixel must not draw a line across all
static float3 squeezed(float3 c) { return c / (1 + max3(c)); }
struct Seen { float3 light; float far, way; };
static float4 moved(texture2d<float> move, float2 uv, constant Smear &k) { return move.read(uint2(clamp((uv + k.from.xy) * k.from.zw, float2(0), k.from.zw - 1))); }
static Seen look_at(texture2d<float> light, texture2d<float> move, sampler s, float2 at, constant Smear &k) {
    const float2 uv = clamp(at, float2(0.5), k.size.xy - 0.5) * k.size.zw;
    const float4 m = moved(move, uv, k);
    return { lit(light.sample(s, uv * k.size.xy / float2(light.get_width(), light.get_height()), level(0)).rgb), m.z > 0 ? m.z : 1e5, length(way(m, k)) };
}
// The same place, but as far along the way d as the middle of the four pixels is. So the points that the four look at lie evenly between each other, without a comb.
static float2 together(float2 at, float2 d) { const float2 off = at - floor(at / 2) * 2 - 1; return at - d * (dot(off, d) / max(dot(d, d), 1e-6)); }
static float3 smeared(float2 at, float3 here, constant Smear &k, texture2d<float> light, texture2d<float> move, texture2d<float> tiles, sampler s) {
    const float2 two = floor(at / 2), in = floor(at) - two * 2;
    // Four pixels side by side begin at four places evenly apart and are put together in the end.
    const float chance = fract(52.9829189 * fract(dot(two + k.how.z * 5.588238, float2(0.06711056, 0.00583715)))), other = fract(chance * 7.31 + 0.37);
    // Beside the border between two tiles one or the other is asked, by chance, so that it never shows.
    const float3 near = tiles.read(uint2(clamp(at / k.how.y + (float2(chance, other) - 0.5) * 0.5, float2(0), ceil(k.size.xy / k.how.y - 0.01) - 1))).xyz;
    const float2 wide = near.xy;
    const float most = length(wide);
    const bool same = near.z < 0.25 * most + 0.5, flat = abs(wide.x) >= abs(wide.y);
    float4 mine = 0;                                         // the light of the way, times how much of this pixel it covers
    if (most >= 0.5) {
        const float4 m = moved(move, at * k.size.zw, k);
        const float2 own = way(m, k);
        const float go = length(own);
        if (same) {
            // All around goes the same way, as when the camera turns: nothing covers or uncovers anything. Two pixels side by side share the work.
            const int n = clamp(int(ceil(go * 0.6)), 2, 16);
            const float turn = 0.25 + (flat ? in.x : in.y) * 0.5 + (chance - 0.5) * saturate(go / n - 2);       // by chance only where gaps would be left
            const float2 per = 1 / float2(light.get_width(), light.get_height()), from = together(at, own);
            for (int t = 0; t < n; t++) mine.rgb += lit(light.sample(s, clamp(from + own * ((t + turn) / n * 2 - 1), float2(0.5), k.size.xy - 0.5) * per, level(0)).rgb);
            mine = float4(mine.rgb / n, 1);
        } else {
            const int pairs = clamp(int(ceil(most * 0.3)), 2, 6);
            const float2 along = together(at, wide), too = together(at, own);
            const float turn = fract(0.125 + in.x * 0.5 + in.y * 0.25 + (chance - 0.5) * saturate(most / pairs / 2 - 1)), far = m.z > 0 ? m.z : 1e5;
            for (int n = 0; n < pairs; n++) {
                const float t = (n + turn) / pairs;
                const bool self = (n & 1) && go > 0.5;
                const float2 d = (self ? own : wide) * t, from = self ? too : along;
                const float away = length(d);
                const Seen a = look_at(light, move, s, from + d, k), b = look_at(light, move, s, from - d, k);
                // Is it in front of this pixel, and does it move far enough to come over it? Or behind, and does this pixel move far enough to uncover it?
                const float2 deep = float2(a.far, b.far), front = saturate(0.5 + (far - deep) / (0.04 * min(deep, float2(far)) + 0.02));
                float2 w = front * saturate(float2(a.way, b.way) - away + 1) + (1 - front) * saturate(go - away + 1);
                // What cannot be seen on one side, as it is covered there, is taken from the other side.
                const bool2 turned = bool2(a.far > b.far, b.way > a.way);
                w = float2(all(turned) ? w.y : w.x, any(turned) ? w.y : w.x);
                mine += float4(a.light, 1) * w.x + float4(b.light, 1) * w.y;
            }
            mine *= 0.5 / pairs;
        }
    }
    // The others have to come by here too, so nobody leaves before. Not with dfdx: that is the same difference for both rows, and gives shares below zero.
    const float4 beside = quad_shuffle_xor(mine, 1), below = quad_shuffle_xor(mine, 2), four = quad_sum(mine), sum = same ? mine + (flat ? beside : below) : four;
    if (mine.a <= 0 || sum.a <= 1e-4) return here;
    return squeezed(sum.rgb / sum.a * mine.a + lit(here) * (1 - mine.a));
}
fragment float4 fs_smear(Full i [[stage_in]], constant Smear &k [[buffer(0)]], texture2d<float> light [[texture(0)]],
                         texture2d<float> move [[texture(1)]], texture2d<float> tiles [[texture(2)]], sampler s [[sampler(0)]]) {
    const float4 here = light.read(uint2(i.at.xy));
    return float4(smeared(i.at.xy, here.rgb, k, light, move, tiles, s), here.a);
}

// ---------------------------------------------------------------- the lens
// A lens draws only what lies at one distance as a point. Everything nearer or farther becomes a small picture of the opening of the lens, the larger the farther it is
// from there. How large follows from the length f, the opening N and the distance s of the focus, all in metres on the sensor:
//     radius = f * f / (2 N) * (1 / s - 1 / d) / (1 - f / s)
// It is positive behind the focus and negative in front of it. After "Next Generation Post Processing in Call of Duty: Advanced Warfare", Jimenez, 2014, and "Life of a
// Bokeh", Abadie, 2018. All of it is worked out at half the size, where a blurred picture loses nothing.

static float metres_at(depth2d<float> near, float2 uv, constant Globals &g, float4 rows) {
    const float2 p = clamp((uv + g.shift.xy * float2(0.5, -0.5)) * g.size.xy, float2(0), g.size.xy - 1);
    const float z = near.read(uint2(p));
    return z >= 1 ? 1e5 : metres(rows, z);
}
// Where the focus is now: 1 over its distance.
fragment float4 fs_focus(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lens &k [[buffer(1)]], constant float4 &rows [[buffer(2)]],
                         depth2d<float> near [[texture(0)]], texture2d<float> was [[texture(1)]]) {
    float want = k.focus.x;
    if (want < 0) {                                          // what is in the middle, and there rather the nearer things
        float sum = 0, all = 0;
        for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) {
            const float2 o = float2(x, y) / 3;
            const float n = 1 / metres_at(near, 0.5 + o * float2(0.045 * k.size.y * k.size.z, 0.045), g, rows), w = exp(-1.5 * dot(o, o)) * (n + 0.02);
            sum += n * w; all += w;
        }
        want = sum / all;
    }
    return k.focus.z > 0 ? want : mix(was.read(uint2(0)).x, want, k.focus.y);
}
// The sharp part of a picture that is not put together from many.
fragment float4 fs_crisp(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lens &k [[buffer(1)]], constant float4 &rows [[buffer(2)]],
                         texture2d<float> light [[texture(0)]], depth2d<float> near [[texture(1)]], texture2d<float> focus [[texture(2)]]) {
    return float4(light.read(uint2(i.at.xy)).rgb, 1) * (1 - softness(2 * unsharp(metres_at(near, i.at.xy * k.size.zw, g, rows), focus.read(uint2(0)).x, k)));
}
// Half the size: the light that is not sharp, once for what is behind the focus and once for what is in front of it. Alpha holds its radius, and how much of the four pixels it
// is; the colors are multiplied with that already. So what is sharp does not shine out over its own edge, and a hair in front of the sky does not get wider than it is.
struct Small { float4 far [[color(0)]]; float4 near [[color(1)]]; };
// Both in one number, as each point of a disc is read once then: the radius in quarters, and the share behind the point.
static float packed(float radius, float share) { return round(radius * 4) + saturate(share) * 0.96; }
static float radius_in(float a) { return floor(a) / 4; }
static float share_in(float a) { return fract(a) / 0.96; }
fragment Small fs_lens_small(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Lens &k [[buffer(1)]], constant float4 &rows [[buffer(2)]],
                              texture2d<float> light [[texture(0)]], depth2d<float> near [[texture(1)]], texture2d<float> focus [[texture(2)]], texture2d<float> crisp [[texture(3)]],
                              sampler s [[sampler(0)]]) {
    const float at = focus.read(uint2(0)).x;
    const int2 p = int2(i.at.xy) * 2, last = int2(k.size.xy) - 1;
    float4 all = 0, one[4];                                  // the light as it is squeezed, and 1
    for (int n = 0; n < 4; n++) { one[n] = float4(light.read(uint2(min(p + int2(n & 1, n >> 1), last))).rgb, 1); all += one[n] / 4; }
    const float4 sharp = crisp.sample(s, min(float2(p) + 1, k.size.xy - 0.5) / float2(crisp.get_width(), crisp.get_height()), level(0));       // the part of it that is sharp
    const float2 middle = min(((float2(p) + 1) * k.size.zw + g.shift.xy * float2(0.5, -0.5)) * g.size.xy, g.size.xy - 0.5);
    const float4 z = near.gather(s, middle / float2(near.get_width(), near.get_height())).wzxy;
    float4 r;
    for (int n = 0; n < 4; n++) r[n] = unsharp(z[n] >= 1 ? 1e5 : metres(rows, z[n]), at, k);
    const float4 softs = softness(2 * r);
    float low = min(min(r.x, r.y), min(r.z, r.w)), high = max(max(r.x, r.y), max(r.z, r.w)), sum = dot(r, softs), weights = dot(softs, float4(1));
    const float soft = saturate(1 - sharp.a);                // how much of it is not sharp
    if (low < -0.15 ? high - low > 0.05 || abs(weights / 4 - soft) > 0.04 : abs(weights / 4 - soft) > 0.04) {
        // At an edge, or where many pictures together know of something that this one does not show: what is around here?
        for (int n = 0; n < 16; n++) if ((n & 3) % 3 == 0 || (n >> 2) % 3 == 0) {
            const float x = unsharp(metres_at(near, (float2(clamp(p + int2(n & 3, n >> 2) - 1, int2(0), last)) + 0.5) * k.size.zw, g, rows), at, k);
            low = min(low, x); high = max(high, x);
            if (weights < 0.2) { sum += x * softness(2 * x); weights += softness(2 * x); }
        }
    }
    float4 behind = 0, before = 0;                           // the light of each that is not sharp, and how much of the pixel it is
    float3 strong = 0;                                       // as real light, added up pixel by pixel: a small lamp must not lose its strength among dark pixels
    for (int n = 0; n < 4; n++) strong += lit(one[n].rgb) / 4;
    const bool two = low < -0.15 && high - low >= 0.3;
    if (!two) {
        // The colors of the soft part alone matter only where a part is sharp and another is not.
        const float3 own = soft > 0.02 && abs(max(softness(2 * low), softness(2 * high)) - soft) > 0.04 ? lit(max(all.rgb - sharp.rgb, 0) / soft) * max(max3(strong) / max(max3(lit(all.rgb)), 1e-4) - 0.5, 1.0) : strong;
        if (low < -0.15) return { float4(0), float4(own * soft, packed(-low, soft)) };
        const float share = max(soft, 0.004);
        return { float4(own * share, packed(weights > 1e-3 ? max(sum / weights, 0.0) : 0, share)), float4(0) };
    }
    // Both. The whole light is one mix of the two, the sharp part another one, and how much each of the two is sharp is known: that gives both colors.
    const float a = softness(2 * low), b = softness(2 * high);
    if (abs(a - b) > 0.12) before = clamp((sharp - all * (1 - b)) / (b - a), 0, all);
    else for (int n = 0; n < 4; n++) if (r[n] - low < high - r[n]) before += one[n] / 4;
    behind = (all - before) * b; before *= a;
    // Where one of them is next to nothing its color is only noise: it cannot be far from those that are here.
    const float3 dark = min(min(one[0].rgb, one[1].rgb), min(one[2].rgb, one[3].rgb)), top = max(max(one[0].rgb, one[1].rgb), max(one[2].rgb, one[3].rgb)), room = (top - dark) * 0.25 + 0.01;
    float3 far_light = lit(clamp(behind.rgb / max(behind.a, 1e-4), dark - room, top + room)) * behind.a;
    const float3 near_light = lit(clamp(before.rgb / max(before.a, 1e-4), dark - room, top + room)) * before.a;
    far_light *= clamp(max3(strong) * soft / max(max3(far_light + near_light), 1e-4) - 0.5, 1.0, 64.0);      // a lamp among the four
    return { float4(far_light, packed(max(high, 0.0), behind.a)), float4(near_light, packed(-low, before.a)) };
}
// The largest radius, x: of what is near, y: of all, in 4 by 4 pixels and then in 4 by 4 of those: small steps, as a graphics card is slow with few pixels that read much.
fragment float4 fs_lens_reach(Full i [[stage_in]], constant Lens &k [[buffer(0)]], texture2d<float> far [[texture(0)]], texture2d<float> near [[texture(1)]]) {
    const int2 from = int2(i.at.xy) * 4, last = int2(ceil(k.size.xy / 2)) - 1;
    float2 most = 0;
    for (int n = 0; n < 8; n++) {                            // every second one, as on a chess board
        const uint2 p = uint2(min(from + int2((n & 1) * 2 + (n >> 1 & 1), n >> 1), last));
        const float x = radius_in(near.read(p).a);
        most = max(most, float2(x, max(x, radius_in(far.read(p).a))));
    }
    return float4(most, 0, 0);
}
fragment float4 fs_lens_reached(Full i [[stage_in]], constant Lens &k [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
    const int2 from = int2(i.at.xy) * 4, last = int2(ceil(ceil(k.size.xy / 2) / 4)) - 1;
    float2 most = 0;
    for (int n = 0; n < 16; n++) most = max(most, t.read(uint2(min(from + int2(n & 3, n >> 2), last))).xy);
    return float4(most, 0, 0);
}
// What comes as far as this tile of 16 by 16 pixels, or is in it.
fragment float4 fs_lens_wide(Full i [[stage_in]], constant Lens &k [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
    const int2 last = int2(ceil(ceil(k.size.xy / 2) / 16)) - 1;
    const int all = int(ceil(k.blur.z / 16));
    float2 most = 0;
    for (int y = -all; y <= all; y++) for (int x = -all; x <= all; x++) {
        const float2 r = t.read(uint2(clamp(int2(i.at.xy) + int2(x, y), int2(0), last))).xy;
        most = max(most, r * float2(r > float(max(abs(x), abs(y)) - 1) * 16));
    }
    return float4(most, 0, 0);
}
// How far the edge of the opening is from its middle at angle a, on the form that the blades make. 1 where it is round.
static float edge_at(float a, constant Lens &k) {
    if (k.form.x <= 2 || k.form.z >= 1) return 1;
    const float each = 6.2831853 / k.form.x, in = fract(a / each) * each - each / 2;
    return mix(cos(each / 2) / cos(in), 1.0, k.form.z);
}
// How many pixels a disc with radius r fills, when its edge is one pixel wide.
static float filled(float r) { return max(3.1415927 * r * r, min(r, 0.5) + 0.5); }
// Nine pixels side by side begin at nine places evenly apart, and `fs_lens_fill` puts them together. The same in every picture, so that nothing flickers.
static float ninth(float2 p) { const int2 q = int2(p) % 3; return float((q.x * 4 + q.y * 7) % 9) / 9 + 1.0 / 18; }
struct Blurred { float4 far [[color(0)]], near [[color(1)]]; };
// The points that are looked at lie on a grid, STEP apart, and fs_lens_fill puts just so many pixels together. So every pixel under the disc is found once, wherever it is: a
// lamp of one pixel gives a full disc, without gaps and without noise.
#define WHOLE 2.6                                            /* up to this radius every pixel under a disc is looked at, and nothing has to be filled */
// How far the points of the grid are apart: farther in very large discs, whose edges may be softer.
static float step_for(float r) { return r <= WHOLE ? 1 : r <= 9 ? 2 : r <= 20 ? 3 : 5; }
// How much smaller the disc is that is looked at, as filling makes it larger again.
static float shrunk(float r, float step) { return sqrt(max(r * r - (step * step - 1) * 0.6666667, 1.0)); }
// How far a point of the opening is from its middle, where 1 is its edge, and by the blades. `aside`: how much the tube cuts off; that is a second circle, moved by so much.
static float2 in_opening(float2 o, float less, bool round_, constant Lens &k) {
    const float2 v = float2(o.x * k.form.w, o.y);
    const float away = length(v);
    return float2(round_ || away == 0 ? away : away / edge_at(atan2(v.y, v.x) - k.form.y + 6.2831853, k), away);
}
// Goes over all points of the grid under a disc: `o` is one of them, `d.x` how far away it counts as. `open`: how much of it the tube lets through.
#define UNDER(less, step, side, body) { const int rows = int((less) / (step) + 0.5); \
        for (int y = -rows; y <= rows; y++) { \
            const float over = (less) + (step) * 0.5, line = y * (step); \
            const int wide = int(sqrt(max(over * over - line * line, 0.0)) / ((step) * k.form.w)); \
            for (int x = -wide; x <= wide; x++) { \
                const float2 o = float2(x, y) * (step), d = in_opening(o, less, round_, k); \
                const float open = tube == 0 ? 1 : saturate(((less) * 1.0 - length(float2(o.x * k.form.w, o.y) + (side) * (less))) / (step) + 0.5); \
                body } } }
fragment Blurred fs_lens_blur(Full i [[stage_in]], constant Lens &k [[buffer(0)]], texture2d<float> behind [[texture(0)]], texture2d<float> before [[texture(1)]],
                              texture2d<float> tiles [[texture(2)]]) {
    const float2 p = i.at.xy, size = ceil(k.size.xy / 2), end = size - 1;
    const float reach = tiles.read(uint2(p / 16)).x, tube = k.focus.w;
    const float4 own = behind.read(uint2(p)), front = reach > 0 ? before.read(uint2(p)) : float4(0);
    const float2 share = float2(share_in(own.a), share_in(front.a));
    // At the edge of the picture the light comes in aslant, and the tube of the lens cuts a part of the opening off.
    const float2 aside = (p - size / 2) / length(size / 2) * tube;
    const bool covers = share.x < 0.003 && front.a > 1, round_ = k.form.x <= 2 || k.form.z >= 1;    // covers: nothing but something near
    float4 far = 0, near = 0;
    const float r = radius_in(own.a);
    if (r >= 0.5 && !covers) {
        const float step = step_for(r), less = step > 1 ? shrunk(r, step) : r, q = less / (r * step), all = filled(less / step);
        UNDER(less, step, aside, {
            const float4 c = behind.read(uint2(clamp(floor(p) + o, float2(0), end)));
            const float u = radius_in(c.a) * q;              // a disc with a smaller radius has its light in fewer pixels; of a larger one only so much is seen past this one
            far += float4(c.rgb, share_in(c.a)) * (saturate(u - d.x / step + 0.5) * open * clamp(all / filled(u), 1.0, 4.0));
        })
    } else if (!covers) far = float4(own.rgb, share.x);
    if (reach >= 0.5) {
        const float step = step_for(reach), less = step > 1 ? shrunk(reach, step) : reach, q = less / (reach * step);
        float seen = 0, count = 0;                           // how much of the light the opening lets through, and how much there was
        UNDER(less, step, -aside, {
            const float w = saturate((less - d.x) / step + 0.5);
            count += w; seen += w * open;
            const float4 c = before.read(uint2(clamp(floor(p) + o, float2(0), end)));
            const float u = radius_in(c.a) * q;
            if (u > 0) near += float4(c.rgb, share_in(c.a)) * (saturate(u - d.x / step + 0.5) * open / filled(u));
        })
        near *= count / max(seen, 1e-3);
    } else near = float4(front.rgb, share.y);
    // What is sharp must not shine out over its edge. What is behind something near is found in the next step.
    if (far.a > 0) far = float4(far.rgb / far.a, 1) * max(share.x, 0.01);
    else far = covers ? float4(0) : float4(own.rgb, share.x) * 0.01;
    near /= max(near.a, 1.0);
    return { far, near };
}
// What is known of the background, in half the size again, five times: where something near covers it, the color behind is taken from these. k: the size of the larger one.
fragment float4 fs_lens_hole(Full i [[stage_in]], constant float4 &k [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
    const int2 p = int2(i.at.xy) * 2, last = int2(k.xy) - 1;
    return (t.read(uint2(min(p, last))) + t.read(uint2(min(p + int2(1, 0), last))) + t.read(uint2(min(p + int2(0, 1), last))) + t.read(uint2(min(p + 1, last)))) / 4;
}
// What was left between the points that were looked at: the mean of nine pixels, in four reads between them. Small discs were seen whole already and stay as they are.
fragment Blurred fs_lens_fill(Full i [[stage_in]], constant Lens &k [[buffer(0)]], texture2d<float> far [[texture(0)]], texture2d<float> near [[texture(1)]],
                              texture2d<float> half_ [[texture(2)]], texture2d<float> tiles [[texture(3)]], texture2d<float> hole0 [[texture(4)]], texture2d<float> hole1 [[texture(5)]],
                              texture2d<float> hole2 [[texture(6)]], texture2d<float> hole3 [[texture(7)]], texture2d<float> hole4 [[texture(8)]], sampler s [[sampler(0)]]) {
    const float2 size = ceil(k.size.xy / 2), per = 1 / float2(far.get_width(), far.get_height());
    const float reach = tiles.read(uint2(i.at.xy / 16)).x, own = half_.read(uint2(i.at.xy)).a, r = radius_in(own);
    Blurred o = { 0, 0 };
    // The pixels up to the next point of the grid, fewer and fewer of each: together exactly one for each point, and no edge of the grid shows.
    #define TOGETHER(t, step, into) if (step <= 1) into = t.read(uint2(i.at.xy)); \
        else if (step <= 2) { for (int n = 0; n < 4; n++) into += t.sample(s, clamp(i.at.xy + float2(n & 1, n >> 1) - 0.5, float2(0.5), size - 0.5) * per, level(0)) / 4; } \
        else if (step <= 3) { for (int n = 0; n < 9; n++) into += t.sample(s, clamp(i.at.xy + float2(n % 3 - 1, n / 3 - 1) * 1.3333333, float2(0.5), size - 0.5) * per, level(0)) / 9; } \
        else for (int n = 0; n < 25; n++) { const int2 q = int2(n % 5, n / 5) - 2, a = abs(q); \
            const float2 by = sign(float2(q)) * float2(a.x == 0 ? 0 : a.x == 1 ? 1.4285714 : 3.3333333, a.y == 0 ? 0 : a.y == 1 ? 1.4285714 : 3.3333333); \
            into += t.sample(s, clamp(i.at.xy + by, float2(0.5), size - 0.5) * per, level(0)) * ((a.x == 0 ? 0.2 : a.x == 1 ? 0.28 : 0.12) * (a.y == 0 ? 0.2 : a.y == 1 ? 0.28 : 0.12)); }
    const float near_step = step_for(reach), far_step = step_for(r);
    if (reach > 0) TOGETHER(near, near_step, o.near)
    if (reach > 0 && share_in(own) < 0.003 && near.read(uint2(i.at.xy)).a > 0.003) {
        // Something near covers all that is behind it, but its soft edge lets it shine through. What is next to it is the best guess: from the finest of the small pictures
        // that knows anything here, and smoothly from there to the next one.
        float3 c = 0;
        #define NEXT(t, times) { const float4 v = t.sample(s, clamp(i.at.xy / times, float2(0.5), max(floor(size / times), 1.0) - 0.5) / float2(t.get_width(), t.get_height()), level(0)); \
            c = mix(c, v.rgb / max(v.a, 1e-6), v.a / (v.a + 0.003)); }
        NEXT(hole4, 32) NEXT(hole3, 16) NEXT(hole2, 8) NEXT(hole1, 4) NEXT(hole0, 2)
        o.far = float4(c, 1) * 0.01;
    } else TOGETHER(far, far_step, o.far)
    return o;
}
// Everything together: the sharp part, what is behind it, and what is near over both. Where something near is a little soft itself, its sharp part and its soft one fill the
// pixel between them. Only what is more than the whole pixel lies behind the near one and is covered by it.
static float3 through(float2 at, constant Lens &k, texture2d<float> crisp, texture2d<float> far, texture2d<float> near, sampler s) {
    const float2 uv = min(at / 2, ceil(k.size.xy / 2) - 0.5) / float2(far.get_width(), far.get_height());
    const float4 sharp = crisp.read(uint2(at)), n = near.sample(s, uv, level(0));
    const float part = saturate(sharp.a), open = 1 - saturate(n.a);
    if (part > 0.998 && open > 0.998) return sharp.rgb;      // that is all of the light
    const float4 f = far.sample(s, uv, level(0));
    const float3 c = (sharp.rgb * (part > open ? open / part : 1) + squeezed(f.rgb / max(f.a, 1e-5)) * max(open - part, 0.0)) / max(open, 1e-3);
    return squeezed(lit(c) * open + n.rgb);
}
fragment float4 fs_lens(Full i [[stage_in]], constant Lens &k [[buffer(0)]], texture2d<float> crisp [[texture(0)]], texture2d<float> far [[texture(1)]],
                        texture2d<float> near [[texture(2)]], sampler s [[sampler(1)]]) {
    return float4(through(i.at.xy, k, crisp, far, near, s), 1);
}

// ---------------------------------------------------------------- light that spills over around bright things

struct Step { float4 from; float4 limit; };                               // from: pixel of this picture to uv of the other, 1 / its size. limit: last uv, first step or not, how much of it goes on

static float3 pick(texture2d<float> t, sampler s, float2 uv, constant Step &k) { return t.sample(s, min(uv, k.limit.xy), level(0)).rgb; }

// How far the picture is opened, in stops: one number for all of it, in a picture of one pixel, as the meter of a camera finds it. What it sees is sorted by brightness. The
// darkest third and the brightest few hundredths do not count, or a black coat and a lamp would decide; the middle counts more than the edges. The mean of the rest
// is to become a middle grey. A night has to stay a night, though: the darker it really is, in candela, the darker the picture stays, a stop for each seven. In the same way
// snow and white walls stay white.
struct Eye { float4 last; float4 how; };                     // last: the place of the last pixel, as uv. z: how much the eye gets used to, 0 to 1. w: how many lux 1.0 stands for
                                                             // how: how much darker and brighter it may get in this step, 0 to 1; 1 when there is no past; a fixed exposure or 0
constant float GREY = 0.22, DAYLIGHT = 250;                  // what the mean becomes on a dull day, and how many candela it has then
fragment float4 fs_eye(Full i [[stage_in]], constant Eye &k [[buffer(0)]], texture2d<float> t [[texture(0)]], texture2d<float> past [[texture(1)]], sampler s [[sampler(0)]]) {
    if (k.how.w > 0) return log2(k.how.w);
    float many[64] = { 0 }, bright[64] = { 0 }, total = 0;   // how much of the picture is how bright, in halves of a stop from -22, and the sum of it
    for (int y = 0; y < 30; y++) for (int x = 0; x < 48; x++) {
        const float2 at = (float2(x, y) + 0.5) / float2(48, 30), mid = at * 2 - 1;
        float3 c = t.sample(s, at * k.last.xy, level(0)).rgb;
        c /= max(1 - max3(c), 0.005);
        const float w = 1 - 0.35 * dot(mid, mid), l = clamp(log2(dot(c, float3(0.2126, 0.7152, 0.0722)) + 2e-7), -22.0, 9.9);
        const int n = int((l + 22) * 2);
        many[n] += w; bright[n] += w * l; total += w;
    }
    float low = total * 0.35, high = total * 0.97, before = 0, sum = 0, part = 0;
    for (int n = 0; n < 64; n++) {
        const float after = before + many[n], in = min(after, high) - max(before, low);
        if (in > 0) { sum += bright[n] / many[n] * in; part += in; }
        before = after;
    }
    // Below two thousandths of a candela eyes see nothing any more, and a camera only its own noise.
    const float unit = max(k.last.w, 1.0), mean = max(sum / max(part, 1e-4), log2(0.002 * M_PI_F / 30)), candela = exp2(mean) * unit / M_PI_F;
    const float want = clamp(log2(GREY) + 0.14 * log2(candela / DAYLIGHT) - mean, -6.0, 8.0) * k.last.z, old = past.read(uint2(0)).r;
    return k.how.z > 0 ? want : mix(old, want, want < old ? k.how.x : k.how.y);
}

// How much of a pixel shows as it is in a file. `from`: 0 nothing does, 1 the light itself says it, 2 what was kept beside it.
static float as_in_file(float from, texture2d<float> light, texture2d<float> memo, uint2 p) { return from == 0 ? 0 : from == 1 ? saturate(light.read(p).a - 1) : memo.read(p).w; }
fragment float4 fs_down(Full i [[stage_in]], constant Step &k [[buffer(0)]], texture2d<float> t [[texture(0)]], texture2d<float> eye [[texture(1)]], texture2d<float> memo [[texture(2)]], sampler s [[sampler(0)]]) {
    float2 uv = i.at.xy * k.from.xy, d = k.from.zw;
    float3 sum = 0;
    float total = 0, bright = k.limit.z > 0 ? exp2(eye.read(uint2(0)).r) * k.limit.z : 1;
    const float as_file = k.limit.z > 0 ? as_in_file(k.limit.w, t, memo, uint2(i.at.xy) * 4 + 1) : 0;       // one of the sixteen pixels it stands for
    if (k.limit.z > 0) bright = mix(bright, 1.0, as_file);
    const float2 where[5] = { float2(0), float2(-1, -1), float2(1, -1), float2(-1, 1), float2(1, 1) };
    // The first step makes it four times smaller at once: four reads, each between four pixels, see all sixteen.
    for (int n = k.limit.z > 0; n < 5; n++) {
        float3 c = pick(t, s, uv + where[n] * d, k);
        float w = n ? 0.125 : 0.5;
        if (k.limit.z > 0) {                                 // all light goes astray a little, that of a lamp just shows more. No single hot pixel, though
            c = c / max(1 - max3(c), 0.005) * bright;
            c = mix(c, max(c - 1, 0.0), as_file);            // a drawn picture stays clean, up to white
            w /= 1 + 0.05 * max3(c);
        }
        sum += c * w; total += w;
    }
    return float4(sum / total, 1);
}
fragment float4 fs_up(Full i [[stage_in]], constant Step &k [[buffer(0)]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {
    float2 uv = i.at.xy * k.from.xy, d = k.from.zw;
    float3 c = pick(t, s, uv, k) * 4;
    c += (pick(t, s, uv + float2(d.x, 0), k) + pick(t, s, uv - float2(d.x, 0), k) + pick(t, s, uv + float2(0, d.y), k) + pick(t, s, uv - float2(0, d.y), k)) * 2;
    c += pick(t, s, uv + d, k) + pick(t, s, uv - d, k) + pick(t, s, uv + float2(d.x, -d.y), k) + pick(t, s, uv + float2(-d.x, d.y), k);
    return float4(c / 16 * k.limit.w, 1);
}

// From light to what a screen can show, like a good film: nothing falls into black, a lamp gets white only slowly, and sixteen stops lie between the two. The form is that of
// AgX by Troy Sobotka, in the fit of Benjamin Wrensch. Alone it lets all colors get pale and turn on their way to white: the glow around a low sun from orange to gold, as it
// should, but a tail lamp to pink. So half of what is not bright yet has exactly the color of the light, as bright as its strongest part may be, and a pure color keeps that longest.
static float3 film(float3 c) {
    c = float3(dot(c, float3(0.842479062253094, 0.0784335999999992, 0.0792237451477643)), dot(c, float3(0.0423282422610123, 0.878468636469772, 0.0791661274605434)), dot(c, float3(0.0423756549057051, 0.0784336, 0.879142973793104)));
    const float3 x = saturate((log2(max(c, 1e-10)) + 12.47393) / 16.5), x2 = x * x, x4 = x2 * x2;
    c = pow(max(15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232, 0.0), 1.20);           // with a little more depth
    c = max(mix(float3(dot(c, float3(0.2126, 0.7152, 0.0722))), c, 1.3), 0.0);            // and color
    c = float3(dot(c, float3(1.19687900512017, -0.0980208811401368, -0.0990297440797205)), dot(c, float3(-0.0528968517574562, 1.15190312990417, -0.0989611768448433)), dot(c, float3(-0.0529716355144438, -0.0980434501171241, 1.15107367264116)));
    return pow(saturate(c), 2.2);
}
// No petal and no paint is as pure as the red of a screen. What comes near to it is pulled in softly, as the dyes of a film do it, or red flowers in a red evening burn like neon:
// colors up to 0.8 of the way from grey stay as they are, the purest there is ends at 0.93. Red goes to orange on that way and not to pink, so it gets less of the blue.
static float3 natural(float3 c) {
    const float most = max(max3(c), 1e-6);
    const float3 far = 1 - c / most, over = max(far - 0.8, 0.0);
    float3 o = most * (1 - (min(far, 0.8) + over / (1 + over * 2.7)));
    if (c.r >= most) o.b = mix(c.b, o.b, 0.35 + 0.65 * smoothstep(0.0, 1.0, c.g / most));
    return o;
}
static float3 tone(float3 c) {
    c = natural(c);
    const float most = max(max3(c), 1e-6), high = film(float3(most)).g;
    const float pure = (1 - min(c.r, min(c.g, c.b)) / most) * (1 - smoothstep(16.0, 48.0, most));   // the light of a tail lamp gets white much later than that of a candle, the sun always
    return mix(film(c), c * (high / most), 0.55 * (1 - smoothstep(0.4, 1.0, high) * (1 - 0.8 * pure * pure)));
}
static float3 srgb(float3 c) { return select(1.055 * pow(max(c, 0.0031308), 1 / 2.4) - 0.055, c * 12.92, c <= 0.0031308); }
static float3 grain(float2 p) { return fract(52.9829189 * fract(p.x * 0.06711056 + p.y * 0.00583715 + float3(0, 0.37, 0.71))); }

// What a person says about the picture as a whole. light: before the curve of the film.
struct Finish { uint4 has; float4 spill, glow, look, more; };
static float3 graded(float3 c, float4 look) {
    const float3 seen = float3(0.2126, 0.7152, 0.0722);
    float3 tint = exp2(look.w * float3(0.42, 0.0, -0.75));                                // as the white of candles is warm, that of shade cold
    c *= tint / dot(tint, seen);
    const float l = max(dot(c, seen), 1e-6);
    c *= pow(l / 0.18, look.y - 1);                                                       // a middle grey stays as it is
    return max(mix(float3(dot(c, seen)), c, look.z), 0.0);
}
static float speck(float2 p, float n) { float3 q = fract(float3(p.xyx) * 0.1031 + n * 0.0973); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
// Grains of silver, of more than one pixel's size and not all alike.
static float silver(float2 p, float n) {
    float sum = 0;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) sum += (speck(p + float2(x, y), n) - 0.5) * (x == 0 && y == 0 ? 1.0 : x == 0 || y == 0 ? 0.42 : 0.18);
    return sum;
}
//    // marks, overlay. glow.x: how much light goes astray, z: what it has to be multiplied with first, w: how uneven the film is. more.w: how much the eye gets used to the dark. spill: pixel to uv, last uv

// From the light to what the screen shows is a long way for a color: grading, curve, the steps of the screen. So it is worked out once for 48 by 48 by 48 colors, side by side
// in one picture, and again only when the look changes. Each step is a third of a stop, from a thousandth of white to 64 times white. Between them the six
// pyramids of a cube are used and not its eight corners: they meet where two of the colors are equal, just where the curve has its bends, so that greys stay grey.
constant float CUBE = 48, STOPS = 16, DEEP = 10;
struct Look { float4 look, shadows, middle, lights, table; };  // table: how much of it, how many steps it has to a side
// A table of colors from a file, laid side by side in one picture as those here.
static float3 from_table(texture2d<float> t, float3 e, float n) {
    const float3 p = saturate(e) * (n - 1), low = min(floor(p), n - 2), f = p - low;
    float3 sum = 0;
    for (int k = 0; k < 8; k++) {
        const float3 o = float3(k & 1, k >> 1 & 1, k >> 2), at = low + o, w = mix(1 - f, f, o);
        sum += t.read(uint2(uint(at.r + at.b * n), uint(at.g))).rgb * (w.r * w.g * w.b);
    }
    return sum;
}
// The three wheels of a colorist: one for the dark parts, one for the middle and one for the bright parts, each going over softly into the next.
static float3 turned(float3 e, constant Look &k) {
    const float l = dot(e, float3(0.2126, 0.7152, 0.0722)), dark = (1 - l) * (1 - l), bright = l * l;
    return saturate(e * (k.shadows.rgb * dark + k.middle.rgb * (1 - dark - bright) + k.lights.rgb * bright) + (k.shadows.rgb - 1) * dark * 0.07);
}
fragment float4 fs_cube(Full i [[stage_in]], constant Look &k [[buffer(0)]], texture2d<float> table [[texture(0)]]) {
    const float2 p = floor(i.at.xy);
    const float3 at = float3(fmod(p.x, CUBE), p.y, floor(p.x / CUBE));
    const float3 e = turned(srgb(saturate(tone(graded(exp2(at / (CUBE - 1) * STOPS - DEEP) - exp2(-DEEP), k.look)))), k);
    return float4(k.table.x > 0 ? mix(e, from_table(table, e, k.table.y), k.table.x) : e, 1);
}
static float3 shown(texture2d<float> cube, float3 c) {
    const float3 p = clamp((log2(c + exp2(-DEEP)) + DEEP) * ((CUBE - 1) / STOPS), 0.0, CUBE - 1.001), low = floor(p), f = p - low;
    const float3 big = f.r >= f.g && f.r >= f.b ? float3(1, 0, 0) : f.g >= f.b ? float3(0, 1, 0) : float3(0, 0, 1);
    const float3 but = f.b <= f.g && f.b < f.r ? float3(1, 1, 0) : f.g < f.r ? float3(1, 0, 1) : f.r < f.g || f.r < f.b ? float3(0, 1, 1) : float3(1, 1, 0);
    const float most = max3(f), least = min(f.r, min(f.g, f.b)), mid = f.r + f.g + f.b - most - least;
    #define AT(o) cube.read(uint2(uint(low.r + (o).r + (low.b + (o).b) * CUBE), uint(low.g + (o).g))).rgb
    return AT(float3(0)) * (1 - most) + AT(big) * (most - mid) + AT(but) * (mid - least) + AT(float3(1)) * least;
    #undef AT
}
static float3 light_from(float3 c) { return select(pow((c + 0.055) / 1.055, 2.4), c / 12.92, c <= 0.04045); }

// Where it gets really dark, below a tenth of a candela, eyes see with their other kind of cells: those know no color, and blue is bright to them and red black. So
// moonlight looks blue, although it is not, and a red car in it black. `unit`: how many candela 1.0 is, 0 for a camera that does not do this.
static float3 by_night(float3 c, float unit) {
    if (unit <= 0) return c;
    const float cells = dot(c, float3(0.05, 0.55, 0.40)), part = 0.85 / (1 + dot(c, float3(0.2126, 0.7152, 0.0722)) * unit * 16);
    return mix(c, cells * float3(0.62, 0.92, 1.42), part);
}
static float4 finished(Full i, float3 c, float3 more, float as_file, constant Globals &g, constant Finish &f, texture2d<float> all, texture2d<float> seen, texture2d<float> over, texture2d<float> spill,
                       texture2d<float> eye, texture2d<float> cube, sampler s) {
    uint2 p = uint2(i.at.xy);
    int2 last = int2(g.size.xy) - 1;
    if (f.has.z) return float4(sqrt(c), 1);                  // the light itself, for measuring
    c /= max(1 - max3(c), 0.002);
    float3 plain = c;                                        // a sprite without light: the colours of its file
    const float open = exp2(eye.read(uint2(0)).r) * f.look.x;
    c *= open;
    if (as_file > 0) plain = graded(plain * f.look.x, f.look);
    if (f.more.x > 0) {
        // Light that comes in aslant has a longer way through the lens and falls on a wider place.
        const float2 mid = (i.at.xy * 2 - g.size.xy) / length(g.size.xy);
        const float dark = 1 + f.more.x * 1.1 * dot(mid, mid);
        c /= dark * dark;
        plain /= dark * dark;
    }
    // What goes astray in the lens is missing where it belongs.
    const float3 spilled = spill.sample(s, min(i.at.xy * f.spill.xy, f.spill.zw), level(0)).rgb * f.glow.z;
    float3 e = shown(cube, by_night(mix(c, spilled, f.glow.x) + more, f.more.w * g.ground.w / (M_PI_F * open)));
    // No film and no sensor is quite even. This is hardly seen, but without it a wall looks like plastic. The other one hides the steps of the screen.
    const float3 fine = (speck(i.at.xy, f.more.z) - 0.5) * f.glow.w * (1.1 - e) + (grain(i.at.xy) - 0.5) / 255;
    if (!f.has.w && as_file <= 0) return float4(e + fine, 1);
    c = light_from(e);                                       // outlines, handles and the grain of a film are laid over the light
    if (as_file > 0) {                                       // up to white as it is, and fire in front of it goes over into white slowly
        plain += max(spilled - plain, 0.0) * f.glow.x;
        const float most = max3(plain);
        if (most > 1) plain = mix(plain / most, float3(1), 1 - 1 / (1 + 0.12 * (most - 1)));
        c = mix(c, plain, as_file);
    }
    if (f.more.y > 0) { const float l = sqrt(dot(c, float3(0.2126, 0.7152, 0.0722))); c = saturate(c + silver(i.at.xy, f.more.z) * f.more.y * 0.22 * l * (1.25 - l) * (0.35 + c)); }
    if (f.has.x) {
        float3 in = all.read(p).rgb, near = 0, open = 0;
        for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) {
            float reach = saturate(3.1 - length(float2(x, y)));
            if (reach <= 0) continue;
            uint2 q = uint2(clamp(int2(p) + int2(x, y), int2(0), last));
            near = max(near, all.read(q).rgb * reach);
            open = max(open, seen.read(q).rgb * reach);
        }
        float3 edge = near * (1 - in) * mix(float3(0.4), float3(1), open);
        c = mix(c, float3(0.90, 0.90, 0.92), edge.b);
        c = mix(c, float3(0.42, 0.16, 0.95), edge.g);
        c = mix(c, float3(1.00, 0.33, 0.03), edge.r);
    }
    if (f.has.y) { float4 o = over.read(p); c = c * (1 - o.a) + o.rgb; }
    e = srgb(saturate(c));
    return float4(e + fine * (1 - as_file), 1);
}
fragment float4 fs_finish(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]],
                          texture2d<float> hdr [[texture(0)]], texture2d<float> all [[texture(1)]], texture2d<float> seen [[texture(2)]],
                          texture2d<float> over [[texture(3)]], texture2d<float> spill [[texture(4)]], texture2d<float> eye [[texture(5)]], texture2d<float> cube [[texture(6)]],
                          texture2d<float> memo [[texture(7)]], sampler s [[sampler(4)]]) {
    const uint2 p = uint2(i.at.xy);
    return finished(i, hdr.read(p).rgb, 0, as_in_file(f.glow.y, hdr, memo, p), g, f, all, seen, over, spill, eye, cube, s);
}
// What moves is smeared here too when nothing else wants the smeared picture.
fragment float4 fs_finish_smear(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]], constant Smear &k [[buffer(2)]],
                          texture2d<float> hdr [[texture(0)]], texture2d<float> all [[texture(1)]], texture2d<float> seen [[texture(2)]],
                          texture2d<float> over [[texture(3)]], texture2d<float> spill [[texture(4)]], texture2d<float> eye [[texture(5)]], texture2d<float> cube [[texture(6)]],
                          texture2d<float> memo [[texture(7)]], texture2d<float> move [[texture(8)]], texture2d<float> tiles [[texture(9)]], sampler s [[sampler(4)]]) {
    const uint2 p = uint2(i.at.xy);
    return finished(i, smeared(i.at.xy, hdr.read(p).rgb, k, hdr, move, tiles, s), 0, as_in_file(f.glow.y, hdr, memo, p), g, f, all, seen, over, spill, eye, cube, s);
}
// What a real lens does wrong, and what is done to the finished picture for its own sake. Only when something of it is wanted.
struct Rich {
    float4 bent;                                             // x: how much it bends, y: how far red and blue are apart, z: how much the picture gets larger with a near focus, times f, w: width over height
    float4 also;                                             // x: sharpen, y: flare, z: rays, w: how much higher than wide the opening is
    float4 sun;                                              // where the sun is in the picture, from 0 to 1. w: how much it faces the camera, 0 is not at all
    float4 color;                                            // of the sun, the strongest of its three colors is 1
};
// Where in the picture this place of the finished one comes from. Never from outside.
static float2 bent(float2 uv, constant Rich &k, float at, float apart) {
    const float a = k.bent.w, corner = a * a + 1;
    const float2 d = uv - 0.5;
    const float r2 = dot(d * float2(a, 1), d * float2(a, 1)) * 4 / corner, by = k.bent.x * 0.35;
    const float most = by > 0 ? 1 + by : 1 + by * min(a * a, 1.0) / corner;               // bulging, the corners stay where they are; drawn in, the middles of the edges do
    return 0.5 + d * ((1 + by * r2) / most * (1 - clamp(k.bent.z * at, 0.0, 0.3)) * (1 + apart * k.bent.y * 0.012 * (r2 - 1)));
}
fragment float4 fs_finish_rich(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]], constant Rich &k [[buffer(2)]],
                          texture2d<float> hdr [[texture(0)]], texture2d<float> all [[texture(1)]], texture2d<float> seen [[texture(2)]],
                          texture2d<float> over [[texture(3)]], texture2d<float> spill [[texture(4)]], texture2d<float> eye [[texture(5)]], texture2d<float> cube [[texture(6)]],
                          texture2d<float> memo [[texture(7)]], texture2d<float> focus [[texture(8)]], texture2d<float> flare [[texture(9)]], sampler s [[sampler(4)]]) {
    const uint2 p = uint2(i.at.xy);
    const float2 whole = g.size.xy, room = float2(hdr.get_width(), hdr.get_height()), uv = i.at.xy / whole;
    float3 c;
    const float at = k.bent.z > 0 ? focus.read(uint2(0)).x : 0;
    const bool moves = any(k.bent.xyz != 0);
    const float2 from = moves ? bent(uv, k, at, 0) : uv;
    if (!moves) c = hdr.read(p).rgb;
    else {
        c = smooth_past(hdr, s, clamp(from, 0.5 / whole, 1 - 0.5 / whole), whole, room).rgb;
        // Glass bends blue light more than red: away from the middle the three colors do not quite meet.
        if (k.bent.y > 0) {
            c.r = smooth_past(hdr, s, clamp(bent(uv, k, at, -1), 0.5 / whole, 1 - 0.5 / whole), whole, room).r;
            c.b = smooth_past(hdr, s, clamp(bent(uv, k, at, 1), 0.5 / whole, 1 - 0.5 / whole), whole, room).b;
        }
    }
    if (k.also.x > 0) {
        // Every pixel gets farther from its four neighbors, but never past what the brightest and the darkest of them leave room for: no bright lines along edges.
        float3 around = 0, low = c, high = c;
        for (int n = 0; n < 4; n++) {
            const float2 q = clamp(from * whole + float2(n == 0 ? -1 : n == 1 ? 1 : 0, n == 2 ? -1 : n == 3 ? 1 : 0), 0.5, whole - 0.5);
            const float3 o = moves ? hdr.sample(s, q / room, level(0)).rgb : hdr.read(uint2(q)).rgb;
            around += sqrt(o); low = min(low, o); high = max(high, o);
        }
        const float w = -sqrt(saturate(min(max3(low), 1 - max3(high)) / max(max3(high), 1e-4))) * mix(0.09, 0.2, saturate(k.also.x)) * saturate(k.also.x * 4);
        const float3 e = max((sqrt(c) + around * w) / (1 + 4 * w), 0.0);
        c = e * e;
    }
    const float3 more = k.also.y > 0 || k.also.z > 0 ? flare.sample(s, min(i.at.xy * f.spill.xy, f.spill.zw), level(0)).rgb : 0;
    return finished(i, c, more, as_in_file(f.glow.y, hdr, memo, p), g, f, all, seen, over, spill, eye, cube, s);
}
// The line that squeezed glass draws through a bright light, in a quarter of the size. First only what is much brighter than white, then a soft piece of line around
// each, and then such pieces one beside the other, as far apart as each is wide, so that the line has no holes however small the light is.
fragment float4 fs_line_from(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]], constant Rich &k [[buffer(2)]],
                             texture2d<float> light [[texture(0)]], texture2d<float> eye [[texture(1)]], sampler s [[sampler(0)]]) {
    const float open = exp2(eye.read(uint2(0)).r) * f.look.x;
    const float2 per = 1 / float2(light.get_width(), light.get_height());
    float sum = 0;
    for (int n = 0; n < 4; n++) sum += clamp(max3(lit(light.sample(s, min((floor(i.at.xy) * 4 + float2(n & 1, n >> 1) * 2 + 1), g.size.xy - 0.5) * per, level(0)).rgb)) * open - 5.0, 0.0, 24.0);     // a lamp, but not a wall beside it
    return float4(sum / 4, 0, 0, 1);
}
fragment float4 fs_line_piece(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]], constant Rich &k [[buffer(2)]],
                              texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {
    const float2 whole = ceil(g.size.xy / 4), per = 1 / float2(t.get_width(), t.get_height());
    float sum = 0;
    for (int n = -8; n < 8; n++) {
        const float x = i.at.x + n * 2 + 0.5;                // between two pixels: both in one read
        if (x > 0.5 && x < whole.x - 0.5) sum += t.sample(s, float2(x, i.at.y) * per, level(0)).r * (1 - abs(n * 2 + 0.5) / 16.0) / 8;
    }
    return float4(sum, 0, 0, 1);
}
fragment float4 fs_line_long(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]], constant Rich &k [[buffer(2)]],
                        texture2d<float> t [[texture(0)]], texture2d<float> eye [[texture(1)]]) {
    const int wide = int(ceil(g.size.x / 4));
    float sum = 0;
    for (int n = -11; n <= 11; n++) {
        const int x = int(i.at.x) + n * 16;
        if (x >= 0 && x < wide) sum += t.read(uint2(x, uint(i.at.y))).r * exp(-abs(n) * 0.3) * (1 - abs(n) / 12.0);
    }
    const float open = exp2(eye.read(uint2(0)).r) * f.look.x;
    return float4(sum * 0.35 / (1 + sum * 0.3) / max(open, 1e-4), 0, 0, 1);         // a strong light does not get a line of the same strength
}
// In a quarter of the size: light that goes back and forth between the glasses of the lens, and beams that come from the sun between leaves and through gaps.
fragment float4 fs_flare(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]], constant Rich &k [[buffer(2)]],
                         texture2d<float> spill [[texture(0)]], texture2d<float> line [[texture(1)]], depth2d<float> near [[texture(2)]], texture2d<float> eye [[texture(3)]], sampler s [[sampler(0)]]) {
    const float2 fit = f.spill.xy * g.size.xy, uv = i.at.xy / ceil(g.size.xy / 4);
    float3 sum = 0;
    if (k.also.y > 0) {
        // Each pair of glasses throws a small picture of all lights, turned around the middle, in the color of its coating.
        const float4 ghosts[7] = { { 1.9, 0.9, 0.55, 0.25 }, { 1.25, 0.35, 0.6, 0.95 }, { 0.75, 0.95, 0.75, 0.4 }, { 0.42, 0.45, 0.85, 0.55 }, { 0.22, 0.85, 0.4, 0.75 }, { -0.35, 0.3, 0.55, 1.0 }, { -0.62, 0.8, 0.65, 0.35 } };
        for (int n = 0; n < 7; n++) for (int c = 0; c < 3; c++) {
            const float2 q = 0.5 - (uv - 0.5) * ghosts[n].x * (1 + (c - 1) * 0.02), away = abs(q - 0.5) * 2;
            if (max(away.x, away.y) >= 1) continue;
            const float edge = saturate(1 - length(q - 0.5) * 1.5);
            sum[c] += max(spill.sample(s, min(q * fit, f.spill.zw), level(0))[c] - 3.0, 0.0) * ghosts[n][c + 1] * edge * edge * 0.045 / (0.3 + abs(ghosts[n].x));
        }
        // A pale ring around the middle, where light grazes the rim of the glass.
        const float2 d = (0.5 - uv) * float2(k.bent.w, 1), way = d / max(length(d), 1e-4) / float2(k.bent.w, 1), q = uv + way * 0.46;
        if (all(q > 0) && all(q < 1)) sum += max(spill.sample(s, min(q * fit, f.spill.zw), level(0)).rgb - 3.0, 0.0) * float3(0.55, 0.75, 1.0) * 0.02 * smoothstep(0.75, 0.35, abs(length(d) - 0.35) * 2.5);
        // Squeezed glass draws bright lights out to blue lines from side to side.
        if (k.also.w > 1.1) sum += line.read(uint2(i.at.xy)).r * float3(0.16, 0.42, 1.0) * saturate((k.also.w - 1) * 1.5);
        sum *= k.also.y;
    }
    if (k.also.z > 0 && k.sun.w > 0) {
        const float open = exp2(eye.read(uint2(0)).r) * f.look.x, chance = fract(52.9829189 * fract(dot(floor(i.at.xy), float2(0.06711056, 0.00583715))));
        const float2 to = k.sun.xy - uv;
        const int steps = 24;
        float got = 0;
        for (int n = 0; n < steps; n++) {
            const float t = (n + chance) / steps;
            const float2 q = uv + to * t;
            if (any(q < 0) || any(q > 1)) continue;
            // Only the open sky around the sun throws beams, and what stands before it takes them away.
            const float2 near_at = (q + g.shift.xy * float2(0.5, -0.5)) * float2(near.get_width(), near.get_height());
            if (near.read(uint2(clamp(near_at, float2(0), float2(near.get_width(), near.get_height()) - 1))) < 1) continue;
            const float2 off = (q - k.sun.xy) * float2(k.bent.w, 1);
            got += exp(-dot(off, off) * 14) * (1 - t * 0.35);
        }
        const float2 off = to * float2(k.bent.w, 1);
        sum += k.color.rgb * (got / steps * k.also.z * k.sun.w * 0.85 * exp(-dot(off, off) * 1.6)) * min(open, 4.0) / max(open, 1e-4) * min(open, 1.0);
    }
    return float4(min(sum, 60.0), 1);
}
// With a lens and nothing smeared: the last step of the lens is done here too, which saves writing a whole picture and reading it again.
fragment float4 fs_finish_lens(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant Finish &f [[buffer(1)]], constant Lens &k [[buffer(2)]],
                          texture2d<float> crisp [[texture(0)]], texture2d<float> all [[texture(1)]], texture2d<float> seen [[texture(2)]],
                          texture2d<float> over [[texture(3)]], texture2d<float> spill [[texture(4)]], texture2d<float> eye [[texture(5)]], texture2d<float> cube [[texture(6)]],
                          texture2d<float> memo [[texture(7)]], texture2d<float> far [[texture(8)]], texture2d<float> near [[texture(9)]], sampler s [[sampler(4)]]) {
    return finished(i, through(i.at.xy, k, crisp, far, near, s), 0, f.glow.y == 2 ? memo.read(uint2(i.at.xy)).w : 0, g, f, all, seen, over, spill, eye, cube, s);
}
