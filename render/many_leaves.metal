// ---------------------------------------------------------------- leaves
// A tree has more leaves than anything else in a picture has triangles, so its leaves are no part of its forms. The model has a list of them: where
// each is and how it lies. They lie in up to 64 cells of the crown, and the first ones of a cell are an even sample of it. For every crown that
// somebody sees, many_crown goes through the cells: is it in sight, can it be seen, and how large is a leaf there? So many are drawn that each is a
// few pixels large, in batches of 16, and where some are left out the others are larger, so that the crown stays as dense. Nothing jumps, as both
// change little by little. From far away the whole tree is one card with a picture of it (`many_card`).

struct ManyLeaf { packed_float3 place; packed_short4 turn; half length; packed_uchar2 bough; ushort phase; packed_char2 out; packed_uchar2 deep; ushort spare; };   // bough: and how loose it is. deep: and its hue
struct ManyCell { packed_float3 middle; float r; uint first, count; float length, spare; };     // of the leaves in it. length: the middle one's, of a twig how thick
struct ManyBatch { uint slot, first, how, list; };          // how: leaves in it, gust in bits 8 to 15, and above that how much larger they are, as half. list: and in its last 8 bits how far a spray has opened
constant uint MANY_CROWN = 129, MANY_CELLS_EACH = 64;       // cells for one model: one with how many there are, 64 for leaves and 64 for twigs
constant uint MANY_BATCHES = 12, MANY_LEAF_NEXT = 13;       // more places in the counters
constant uint MANY_KINDS = 8;                               // lists per crown and view: leaves in 4 shapes, twigs in 3, and the card

// In shadows small leaves are sprays: up to four on the same twig, which share two corners. So the shape of the smallest has a first tip, corner 2, and three more. The smaller
// it gets, they grow one after the other while whole sprays go, so nothing jumps. For the eye they are single leaves: four from one place would look like one large star.
constant uint MANY_SPRAY = 3;                               // which shape that is
static float many_opened(uint list, uint tip) { return saturate(float(list >> 24) / 85 - float(tip - 1)); }

static uint many_leaf_list(constant ManyAll &a, uint view, uint crown, uint kind) { return (view * a.leaves.z + crown) * MANY_KINDS + kind; }

// How far the wind takes a point of a plant that knows its boughs. `q`: where it is in the model. The trunk leans, the boughs swing, leaves flutter.
static float many_lean(device const ManySwarm &m, float3 foot) { return saturate(many_gust(foot.xz * 0.35, m.how.x * 0.7, 0.0)); }
static float3 many_sway(device const ManySwarm &m, float lean, float3 foot, float3 q, float bough, float phase, float loose, float size) {
    const float t = m.how.x, tall = max(m.ball.y + m.ball.w, 0.01), high = saturate(q.y / tall), own = foot.x * 0.71 + foot.z * 0.53;
    // Two speeds, the same for all of it: with one that follows the phase the wood would tear after some minutes.
    const float a = t * TURN * 0.62 + phase * 12 + own, b = t * TURN * 1.03 + phase * 19 + own * 1.7, swing = 0.022 * tall * bough * (0.25 + 0.75 * lean);
    const float along = 0.62 * sin(a) + 0.38 * sin(b);
    float3 off = float3(MANY_WIND.x, 0, MANY_WIND.y) * (0.045 * tall * high * high * lean);
    off += float3(MANY_WIND.x * along, 0.35 * sin(a + 1.7) + 0.25 * sin(b + 0.6), MANY_WIND.y * along) * swing;
    if (loose > 0) {
        const float f = t * TURN * (4 + 3 * fract(q.x * 5 + q.z * 3)) + q.y * 21;
        off += float3(sin(f), cos(f * 1.13), sin(f * 0.9 + 2)) * (0.018 * loose * (0.2 + 0.8 * lean));
    }
    return off * (m.foot.w * size);
}

// Dispatched once for each crown that a view sees; a thread for each cell of its leaves and of its twigs.
kernel void many_crown(uint group [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant ManyAll &a [[buffer(0)]], constant DetailPast &past [[buffer(1)]],
                       device const uint2 *crowns [[buffer(2)]], device const ManySwarm *swarms [[buffer(3)]], device const ManyView *views [[buffer(4)]], device const float *pyramid [[buffer(5)]],
                       device const uint *lit [[buffer(6)]], device const ManySeen *seen [[buffer(7)]], device const ManyCell *cells [[buffer(8)]],
                       device atomic_uint *count [[buffer(9)]], device ManyBatch *batches [[buffer(10)]], device ManyList *lists [[buffer(11)]]) {
    if (group >= a.leaves.x) return;
    const uint2 e = crowns[group];
    const uint slot = e.x & 0xffffff, view = e.y;
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 511];
    device const ManyView &v = views[view];
    device const ManyCell *all = cells + (m.crown.x - 1) * MANY_CROWN;
    const bool twigs = k >= MANY_CELLS_EACH;
    if (k % MANY_CELLS_EACH >= (twigs ? all->count : all->first)) return;
    const ManyCell c = all[1 + k];
    const float size = s.size, r = c.r * size + m.foot.w * 0.06 * m.ball.w * size;
    const float3 middle = float3(s.place) + many_spin(float4(short4(s.turn)) / 32767, float3(c.middle)) * size;
    const float4 row = float4(v.clip[0].w, v.clip[1].w, v.clip[2].w, v.clip[3].w);
    // Leaves are chosen for the finished picture, of which fewer pixels may be drawn: `lens.y` is how many.
    const float per = v.lens.x / (view == 0 ? v.lens.y : 1) / max(dot(row, float4(middle, 1)) - r * length(row.xyz), 0.1);
    for (uint i = 0; i < v.how.x; i++) if (dot(v.sides[i], float4(middle, 1)) < -r) return;
    if (view == 0 && a.size.w & 1 && many_hidden(past, pyramid, middle - float3(half3(s.moved)), r)) return;
    if (v.how.y == 1 && !many_looked_for(v, middle, r, lit)) return;
    // The leaves on the far side of a crown show only through the gaps between the near ones, so there fewer and larger ones do. Not when the eye is in the crown.
    const float3 heart = float3(s.place) + many_spin(float4(short4(s.turn)) / 32767, float3(m.ball.xyz)) * size, off = middle - heart;
    const float round = m.ball.w * size;
    float behind = 0;
    if (dot(row.xyz, row.xyz) > 1e-6) behind = dot(row.xyz, off) / (length(row.xyz) * round) * saturate(dot(row, float4(heart, 1)) / (length(row.xyz) * round) - 1);
    else { const float3 z = float3(v.clip[0].z, v.clip[1].z, v.clip[2].z); behind = dot(z, off) / max(length(z) * round, 1e-9); }
    // In a wood most crowns stand behind others. What shows of them through gaps needs no fine leaves either.
    const float open = view == 0 && a.size.w & 1 ? many_shows(past, pyramid, middle - float3(half3(s.moved)), r) : 1;
    const float coarser = min((1 + (view ? 1.4 : 0.9) * smoothstep(-0.15, 0.6, behind)) * mix(3.2, 1.0, smoothstep(0.0, 0.7, open)), 4.2);
    // The first picture of the sun is close to the eye. In the others a crown with holes is enough.
    const float is = c.length * size * per, want = twigs ? a.fine.z : (view == 0 ? a.fine.x : v.how.y == 1 && v.how.z == 0 ? a.fine.y : a.fine.y * 3) * coarser;
    float share = min(1.0, is / want);
    // Of twigs that are thinner than a pixel there are quickly fewer.
    share = twigs ? view ? step(1.0, share) : smoothstep(0.45, 1.0, share) : share * share;
    if (share <= 0) return;
    const float larger = twigs ? 1 : 1 / sqrt(share);
    // The outline too is only as fine as one can see it there.
    const float drawn = is * larger / (twigs || view ? 1 : coarser);
    uint shape = twigs ? 4 + (drawn > 6 ? 0 : drawn > 2.5 ? 1 : 2) : drawn > a.fine.w ? 0 : drawn > a.fine.w * 0.4 ? 1 : drawn > a.fine.w * 0.18 ? 2 : 3;
    if (view) shape = twigs ? 6 : drawn > 40 ? 2 : MANY_SPRAY;        // in a shadow nobody sees the outline of a small one
    // From here to half of that size a spray opens.
    const bool spray = view && shape == MANY_SPRAY && all->length > 0;
    const uint open_by = spray ? uint(255 * smoothstep(1.0, 0.5, drawn / 40) + 0.5) : 255;     // 255: every corner is where the shape has it
    const uint n = min(uint(ceil(float(c.count) * share * (float(e.x >> 24) / 255) / (spray ? 1 + float(open_by) / 85 : 1))), c.count), parts = (n + 15) / 16;
    if (n == 0) return;
    const uint list = many_leaf_list(a, view, m.crown.y, shape), first = atomic_fetch_add_explicit(&count[MANY_BATCHES], parts, memory_order_relaxed);
    if (first + parts > a.leaves.y) {
        atomic_fetch_or_explicit(&count[MANY_SHORT], 1, memory_order_relaxed);
        for (uint i = first; i < a.leaves.y; i++) batches[i].list = 0xffffffff;
        return;
    }
    const uint gust = uint(many_lean(m, float3(s.place)) * 255);
    for (uint i = 0; i < parts; i++) batches[first + i] = { slot, c.first + i * 16, min(n - i * 16, 16u) | gust << 8 | (as_type<uint>(half2(0, larger)) & 0xffff0000), list | open_by << 24 };
    atomic_fetch_add_explicit((device atomic_uint *)&lists[list].count, parts, memory_order_relaxed);
}
kernel void many_leaf_sums(constant ManyAll &a [[buffer(0)]], device uint *count [[buffer(1)]], device ManyList *lists [[buffer(2)]]) {
    uint sum = 0;
    for (uint b = 0; b < a.leaves.w; b++) { lists[b].first = lists[b].next = sum; sum += lists[b].count; }
    count[MANY_LEAF_NEXT] = (min(count[MANY_BATCHES], a.leaves.y) + 63) / 64;
}
kernel void many_leaf_args(uint n [[thread_position_in_grid]], constant ManyAll &a [[buffer(0)]], device const ManyList *lists [[buffer(1)]], device ManyArg *args [[buffer(2)]]) {
    if (n >= a.leaves.w) return;
    args[n].copies = lists[n].count; args[n].first_copy = lists[n].first;
}
kernel void many_leaf_order(uint n [[thread_position_in_grid]], constant ManyAll &a [[buffer(0)]], device const uint *count [[buffer(1)]], device const ManyBatch *batches [[buffer(2)]],
                            device ManyList *lists [[buffer(3)]], device ManyBatch *sorted [[buffer(4)]]) {
    if (n >= min(count[MANY_BATCHES], a.leaves.y)) return;
    const ManyBatch b = batches[n];
    if (b.list != 0xffffffff) sorted[atomic_fetch_add_explicit((device atomic_uint *)&lists[b.list & 0xffffff].next, 1, memory_order_relaxed)] = b;
}

// ---- drawing them
// Where one leaf stands for several, the shade that they throw on each other is missing. `fewer`: 0 when every leaf is there, near 1 when one stands for very many.
constant float MANY_SHADE = 0.0;
static float many_deeper(float deep, float fewer) { return saturate(deep + MANY_SHADE * fewer * (0.7 + 0.3 * deep)); }

// How much of the sun comes through the crown to a leaf in it: `crown` and `deep` say where the leaf is, as in a ball, and light gets lost on its way through that.
// Near ones have it from the shadow maps, but those are too coarse for far crowns, which would glow against the sun as if they were hollow. `far`: metres to the eye.
// `thick`: how many leaves are in its way from the middle to the edge. The coarse maps still have a part of that shade, so only the rest is taken here.
static float many_sunk(constant Globals &g, float3 crown, float deep, float far, float thick) {
    const float3 p = crown * (1 - deep);
    const float along = dot(p, g.sun_dir.xyz), way = sqrt(max(along * along + 1 - dot(p, p), 0.0)) - along;
    return g.sun_dir.w > 0 ? mix(1.0, exp(-0.45 * thick * way), smoothstep(25.0, 90.0, far)) : 1;
}

#define LEAF_ARGS uint id [[vertex_id]], uint copy [[instance_id]], device const ManyBatch *batches [[buffer(4)]], device const ManySeen *seen [[buffer(5)]], device const ManySwarm *swarms [[buffer(6)]], \
    device const ManyLeaf *leaves [[buffer(7)]], device const float *shapes [[buffer(8)]]
// Where a corner is in the world. `p`: the corner in the shape, `kind`: which shape, `id`: which corner.
static float3 many_leaf_at(ManyBatch b, ManySeen s, ManyLeaf l, device const ManySwarm &m, device const float *p, uint kind, uint id, float moves) {
    const float larger = as_type<half2>(b.how).y, size = s.size;
    float3 q = float3(p[0], p[1], p[2]);
    const uint corner = id & 31;
    if (kind == MANY_SPRAY && corner > 2) { p -= corner * 5; q = mix(0.5 * float3(p[0] + p[5], p[1] + p[6], p[2] + p[7]), q, many_opened(b.list, corner - 2)); }
    const float3 at = q * float(l.length) * (kind >= 4 ? float3(larger, 1, larger) : float3(larger));
    float3 o = float3(s.place) + many_spin(float4(short4(s.turn)) / 32767, float3(l.place) + many_spin(float4(short4(l.turn)) / 32767, at)) * size;
    // A leaf that is only some pixels large flutters by less than one.
    if (moves > 0) o += many_sway(m, float(b.how >> 8 & 255) / 255, float3(s.place), float3(l.place), float(l.bough.x) / 255, float(l.phase) / 65535, kind < 2 ? float(l.bough.y) / 255 : 0, size) * moves;
    return o;
}
// `there`: false for those of a batch that has fewer leaves.
#define LEAF_OF const ManyBatch b = batches[copy]; const uint n = id >> 5, kind = b.list % MANY_KINDS; const bool there = n < (b.how & 31); \
    const ManySeen s = seen[b.slot]; device const ManySwarm &m = swarms[s.who & 511]; const ManyLeaf l = leaves[b.first + (there ? n : 0)]; device const float *p = shapes + (kind * 32 + (id & 31)) * 5
constant float4 MANY_AWAY = float4(2, 2, 2, 1);              // a corner that is not needed

// There are millions of corners, so each carries next to nothing: a pixel looks up itself which leaf it shows and how that one lies.
struct ManyLeafOut { float4 at [[position]]; half3 uv; uint leaf [[flat]]; uint slot [[flat]]; };          // uv: and how far right of its middle vein. slot: and how many are left out
vertex ManyLeafOut vs_many_leaf(LEAF_ARGS, constant Globals &g [[buffer(0)]]) {
    LEAF_OF;
    if (!there) return { MANY_AWAY, 0, 0, 0 };
    return { g.clip * float4(many_leaf_at(b, s, l, m, p, kind, id, 1), 1), half3(half(p[3] + 0.5 * float(b.first + n & 1)), half(p[4]), half(p[0])), b.first + n, b.slot | min(uint((1 - 1 / float(as_type<half2>(b.how).y)) * 256), 255u) << 24 };
}
#define LEAF_MAPS constant Globals &g [[buffer(0)]], constant Material &m [[buffer(1)]], texture2d<float> color [[texture(0)]], texture2d<float> normal [[texture(1)]], sampler any [[sampler(0)]], \
    device const ManySeen *seen [[buffer(2)]], device const ManySwarm *swarms [[buffer(3)]], device const ManyLeaf *leaves [[buffer(4)]]
fragment Thing fs_many_leaf(ManyLeafOut i [[stage_in]], LEAF_MAPS) {
    const uint slot = i.slot & 0xffffff;
    const ManySeen s = seen[slot];
    device const ManySwarm &q = swarms[s.who & 511];
    const ManyLeaf l = leaves[i.leaf];
    const float4 turn = float4(short4(s.turn)) / 32767;
    float3 n = many_spin(turn, many_spin(float4(short4(l.turn)) / 32767, normalize(float3(-1.2 * float(i.uv.z), 0, 1))));
    const float3 to = g.eye.xyz - (float3(s.place) + many_spin(turn, float3(l.place)) * float(s.size)) * g.eye.w, crown = many_spin(turn, unfold(float2(char2(l.out)) / 127));
    if (dot(n, to) < 0) n = -n;
    const float3 tint = many_color(q, s.who) * mix(float3(0.84, 0.92, 1.0), float3(1.18, 1.08, 0.8), float(l.deep.y) / 255) * many_light(q, s.who);
    const float2 uv = float2(i.uv.xy);
    const float3 c = (color.sample(any, uv, bias(g.shift.z)) * m.color).rgb * tint;
    const float deep = many_deeper(float(l.deep.x) / 255, float(i.slot >> 24) / 256);
    const float through = (m.surface.z > 0 ? normal.sample(any, uv, bias(g.shift.z)).a : 1) * many_sunk(g, crown, float(l.deep.x) / 255, g.eye.w > 0 ? length(to) : 100.0, q.foot.y);
    return leaf(many_item(slot, g.many), n, crown, c, leaf_light(c) * through, m.surface.y, deep);
}
vertex ManyThing vs_many_twig(LEAF_ARGS, constant Globals &g [[buffer(0)]]) {
    LEAF_OF;
    const float4 lies = float4(short4(l.turn)) / 32767, turn = float4(short4(s.turn)) / 32767;
    return { there ? g.clip * float4(many_leaf_at(b, s, l, m, p, kind, id, 1), 1) : MANY_AWAY, float2(p[3], p[4]), half3(many_spin(turn, many_spin(lies, normalize(float3(p[0], 0, p[2]) + float3(0, 0, 1e-4))))),
        half4(half3(many_spin(turn, many_spin(lies, float3(1, 0, 0)))), 1), half3(many_color(m, s.who)), half3(m.color.w, m.other.w, m.plain.w), many_item(b.slot, g.many) };
}
vertex Thin vs_many_leaf_tag(LEAF_ARGS, constant Globals &g [[buffer(0)]]) {
    LEAF_OF;
    Thin o;
    o.at = there ? g.clip * float4(many_leaf_at(b, s, l, m, p, kind, id, 1), 1) : MANY_AWAY;
    o.uv = 0; o.normal = 0; o.color = 0; o.tag = many_tag(swarms, s.who);
    return o;
}
// In a coarse picture of the sun far trees stand still, so that their shadows do not flicker.
static float many_moves(constant Shadow &v, float w) { return smoothstep(6.0, 14.0, many_per(v, w)); }
struct ManyDark { float4 at [[position]]; };
vertex ManyDark vs_many_leaf_shade(LEAF_ARGS, constant Shadow &v [[buffer(0)]]) {
    LEAF_OF;
    if (!there) return { MANY_AWAY };
    const float w = (v.clip * float4(float3(s.place), 1)).w;
    float4 at = v.clip * float4(many_leaf_at(b, s, l, m, p, kind, id, many_moves(v, max(w, 0.1))), 1);
    at.z += many_behind(m, s.size, v, many_per(v, at.w));
    return { at };
}
