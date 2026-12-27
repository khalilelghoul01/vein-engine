// ---------------------------------------------------------------- cards
// From some distance on a plant is a flat picture of itself, that turns towards the eye. It was made once from the plant, from eight sides, level and from
// above. The picture holds colours and, beside them, which way the leaves face, how deep in the crown they are and how much light they let through, so that the
// sun lights it like the plant. Both are thinned out by how much of a point they cover, so they stay right in any size.

struct CardView { float4 right, up, front, middle, half_size, tint; uint4 how; };      // half_size: across, up and in depth; w: how much larger leaves are. how: every how manieth leaf, which shape, first leaf
struct CardMade { float4 at [[position]]; float2 uv; float3 normal; float3 crown; float4 look; };     // look: colour, and how deep it is
struct CardThing { float4 color [[color(0)]]; float4 look [[color(1)]]; };
constant float MANY_FILLS = 0.97;                            // of a picture, so that its neighbours do not show
constant float2 MANY_SIDES = float2(8, 2);                  // how many pictures lie side by side, and one above the other
constant float2 MANY_RISE = float2(0.12, 0.72);             // how steeply the rows look down, as the angle

static float4 card_at(constant CardView &v, float3 p) {
    const float3 q = p - v.middle.xyz;
    return float4(dot(q, v.right.xyz) / v.half_size.x * MANY_FILLS, dot(q, v.up.xyz) / v.half_size.y * MANY_FILLS, 0.5 - 0.5 * dot(q, v.front.xyz) / v.half_size.z, 1);
}
static float3 card_in(constant CardView &v, float3 n) { return float3(dot(n, v.right.xyz), dot(n, v.up.xyz), dot(n, v.front.xyz)); }
vertex CardMade vs_card_wood(uint id [[vertex_id]], constant CardView &v [[buffer(0)]], device const packed_float3 *places [[buffer(1)]], device const DetailLook *looks [[buffer(2)]]) {
    const float3 n = card_in(v, unfold(float2(looks[id].normal) / 32767));
    return { card_at(v, float3(places[id])), looks[id].uv, n, n, float4(v.tint.rgb, 0.3) };
}
vertex CardMade vs_card_leaf(uint id [[vertex_id]], uint copy [[instance_id]], constant CardView &v [[buffer(0)]], device const ManyLeaf *leaves [[buffer(1)]], device const float *shapes [[buffer(2)]]) {
    const uint which = v.how.z + (copy * 16 + (id >> 5)) * v.how.x;
    CardMade o;
    if (which >= v.how.w) { o.at = float4(2, 2, 2, 1); o.uv = 0; o.normal = o.crown = 0; o.look = 0; return o; }
    const ManyLeaf l = leaves[which];
    const bool twig = v.how.y >= 4;
    device const float *p = shapes + (v.how.y * 32 + (id & 31)) * 5;
    const float4 lies = float4(short4(l.turn)) / 32767;
    const float3 at = float3(p[0], p[1], p[2]) * float(l.length) * (twig ? float3(v.half_size.w, 1, v.half_size.w) : float3(v.half_size.w));
    o.at = card_at(v, float3(l.place) + many_spin(lies, at));
    o.uv = float2(p[3] + (twig ? 0 : 0.5 * float(which & 1)), p[4]);
    o.normal = card_in(v, many_spin(lies, twig ? normalize(float3(p[0], 0, p[2]) + float3(0, 0, 1e-4)) : normalize(float3(-1.2 * p[0], 0, 1))));
    o.crown = twig ? o.normal : card_in(v, unfold(float2(char2(l.out)) / 127));
    o.look = float4(v.tint.rgb * (twig ? float3(1) : mix(float3(0.84, 0.92, 1.0), float3(1.18, 1.08, 0.8), float(l.deep.y) / 255)), twig ? 0.4 : float(l.deep.x) / 255);
    return o;
}
// `m.x`: 1 for leaves.
fragment CardThing fs_card(CardMade i [[stage_in]], constant float4 &m [[buffer(0)]], texture2d<float> color [[texture(0)]], texture2d<float> relief [[texture(1)]], sampler any [[sampler(0)]]) {
    const float3 c = color.sample(any, i.uv).rgb * i.look.rgb;
    float3 n = normalize(i.normal);
    if (n.z < 0) n = -n;
    n = normalize(n + (m.x > 0 ? normalize(i.crown) : n) + float3(0, 0, 1e-3));
    if (n.z < 0) n = normalize(float3(n.xy, 0));
    return { float4(sqrt(saturate(c)), 1), float4(n.xy * 0.5 + 0.5, i.look.w, m.x > 0 ? relief.sample(any, i.uv).a : 0) };
}

struct CardOut { float4 at [[position]]; float2 uv; half3 right [[flat]]; half3 up [[flat]]; half3 front [[flat]]; half4 color [[flat]]; half4 pick [[flat]]; uint item [[flat]]; };
        // pick: the two sides, where from 0 to 1 between them, and how much of the card is there already. `uv.y` also picks the row, that is in the sign of pick.w
constant float4 MANY_CORNERS_OF = float4(-1, 1, 0, 0);
static CardOut many_card(uint k, ManySeen s, uint item, device const ManySwarm &m, constant Globals &g) {
    CardOut o;
    const float size = s.size;
    const float4 turn = float4(short4(s.turn)) / 32767;
    const float2 half_size = many_half(m) * size;
    const float3 middle = float3(s.place) + many_spin(turn, m.ball.xyz) * size, to = g.eye.xyz - middle * g.eye.w, front = normalize(to), own = many_back(turn, front);
    const float3 right = normalize(cross(float3(0, 1, 0), front) + float3(1e-5, 0, 0)), up = cross(front, right);
    const float steep = asin(clamp(front.y, -1.0, 1.0)), around = (atan2(own.x, own.z) / TURN + 1) * MANY_SIDES.x;
    const float2 wide = float2(half_size.x, half_size.y * cos(steep) + half_size.x * abs(sin(steep))) / MANY_FILLS;
    const float2 c = float2(k & 1 ? 1 : -1, k & 2 ? 1 : -1);
    // It stands in front of the plant's middle, as the light finds the leaves there and not the inside of the crown.
    const float far = length(to), before = g.eye.w > 0 ? min(half_size.x * 0.5, far * 0.5) : half_size.x * 0.5;
    float3 at = middle + front * before + (right * c.x * wide.x + up * c.y * wide.y) * (g.eye.w > 0 ? (far - before) / far : 1);
    if (m.foot.w > 0) at += many_sway(m, many_lean(m, float3(s.place)), float3(s.place), float3(0, c.y > 0 ? m.ball.y + m.ball.w : 0, 0), 0, 0.5, 0, size);
    o.at = g.clip * float4(at, 1);
    o.uv = float2(c.x * 0.5 + 0.5, 0.5 - c.y * 0.5);
    o.right = half3(right); o.up = half3(up); o.front = half3(front);
    o.color = half4(half3(many_color(m, s.who) * many_light(m, s.who)), m.foot.y);
    const float first = floor(around), row = saturate((abs(steep) - MANY_RISE.x - 0.2) / 0.2);
    const float w = max(dot(float4(g.clip[0].w, g.clip[1].w, g.clip[2].w, g.clip[3].w), float4(middle, 1)), 1e-3), high = 2 * half_size.y * g.size.y / (g.share.x > 0 ? g.share.x : 1) * 0.5 * length(float3(g.clip[0].y, g.clip[1].y, g.clip[2].y)) / w;
    o.pick = half4(half(uint(first) % 8), half(row), half(smoothstep(0.35, 0.65, around - first)), half(saturate((MANY_CARD_ALSO - high / as_type<float>(m.crown.z)) / (MANY_CARD_ALSO - 1))));
    o.item = item;
    return o;
}
// Where in the picture a pixel looks. `x`: by chance, for what lies between two pictures.
static float2 card_uv(CardOut i, float x) {
    const float side = float(uint(i.pick.x) + (float(i.pick.z) > fract(x * 7.31) ? 1 : 0) & 7), row = float(i.pick.y) > fract(x * 3.17 + 0.37) ? 1 : 0;
    return (float2(side, row) + clamp(i.uv, 0.004, 0.996)) / MANY_SIDES;
}
static bool card_hole(float a, float there, float x) { return saturate(a * 3 - 0.9) * there <= x; }

vertex CardOut vs_many_card(MANY_CORNERS, constant Globals &g [[buffer(0)]]) { const uint slot = order[copy] & 0xffffff; return many_card(id, seen[slot], many_item(slot, g.many), swarms[seen[slot].who & 511], g); }
struct CardTag { float4 at [[position]]; float2 uv; half4 pick [[flat]]; uint tag [[flat]]; };
vertex CardTag vs_many_card_tag(MANY_CORNERS, constant Globals &g [[buffer(0)]]) {
    const uint slot = order[copy] & 0xffffff;
    const CardOut o = many_card(id, seen[slot], 0, swarms[seen[slot].who & 511], g);
    return { o.at, o.uv, o.pick, many_tag(swarms, seen[slot].who) };
}
fragment Thing fs_many_card(CardOut i [[stage_in]], constant Globals &g [[buffer(0)]], texture2d<float> color [[texture(0)]], texture2d<float> look [[texture(1)]], sampler any [[sampler(0)]]) {
    const float x = pattern(g, int2(i.at.xy)), sharp = exp2(g.shift.z);
    const float2 uv = card_uv(i, x);
    const gradient2d slope = gradient2d(dfdx(i.uv) / MANY_SIDES * sharp, dfdy(i.uv) / MANY_SIDES * sharp);
    const float4 c = color.sample(any, uv, slope);
    if (card_hole(c.a, i.pick.w, x)) discard_fragment();
    const float4 q = look.sample(any, uv, slope) / max(c.a, 0.02);
    const float2 t = q.xy * 2 - 1;
    const float3 n = normalize(float3(i.right) * t.x + float3(i.up) * t.y + float3(i.front) * sqrt(max(1 - dot(t, t), 0.01)));
    float3 base = c.rgb / max(c.a, 0.02);
    base *= base * mix(float3(1), float3(i.color.rgb), saturate(q.w * 4));
    return leaf(i.item, n, n, base, leaf_light(base) * (saturate(q.w) * many_sunk(g, n, saturate(q.z), 100, i.color.w)), 0.6, saturate(q.z));
}
fragment uint fs_many_card_tag(CardTag i [[stage_in]], texture2d<float> color [[texture(0)]], sampler any [[sampler(0)]]) {
    const float2 uv = (float2(float(uint(i.pick.x) + (i.pick.z > 0.5 ? 1 : 0) & 7), i.pick.y > 0.5 ? 1 : 0) + clamp(i.uv, 0.004, 0.996)) / MANY_SIDES;
    if (color.sample(any, uv).a < 0.4 || i.pick.w < 0.5) discard_fragment();
    return i.tag;
}
