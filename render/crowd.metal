// ---------------------------------------------------------------- crowds of figures with bones, see crowd.c
// A crowd is a swarm (many.metal) whose members the processor places anew in every picture. What is added here is the bones. Every kind of figure has its
// poses once, as rows of matrices. `cs_folk` mixes them once for each figure, and then every look at it, of the camera and of each lamp, only reads the result.

struct FolkJob { uint holds, threads, first, unused; };
struct FolkMix { float a, b, mix; uint to; };                // two moments between poses, and how much of the second one. to: its first row
// was: where it stood in the picture before, how it was turned and how large, as in ManyPlanted. rows: its first row in `rows`, now and in the picture before, ~0 when it was not there.
struct FolkOne { packed_float3 was; ushort turn, size; uint rows, rows_was, tag, unused; uint colors[4]; };

kernel void cs_folk(uint i [[thread_position_in_grid]], constant FolkJob &j [[buffer(0)]], const device FolkMix *mixes [[buffer(1)]], const device float4 *poses [[buffer(2)]], device float4 *rows [[buffer(3)]]) {
    if (i >= j.threads) return;
    const FolkMix p = mixes[j.first + i / j.holds];
    const uint hold = i % j.holds, step = j.holds * 3, a = uint(p.a) * step + hold * 3, b = uint(p.b) * step + hold * 3;
    const float fa = fract(p.a), fb = fract(p.b);
    for (uint k = 0; k < 3; k++) {
        float4 r = poses[a + k];
        if (fa > 0) r = mix(r, poses[a + step + k], fa);
        if (p.mix > 0) {
            float4 q = poses[b + k];
            if (fb > 0) q = mix(q, poses[b + step + k], fb);
            r = mix(r, q, p.mix);
        }
        rows[p.to + hold * 3 + k] = r;
    }
}

// y: how much the first three count, of 255, the largest first; the fourth has what is left. The last byte: which of the colours it wears, 4 for none.
static SkinRows folk_rows(const device float4 *rows, uint first, uint2 hold) {
    SkinRows o = { 0, 0, 0 };
    uint left = 255;
    for (uint k = 0; k < 4 && left; k++) {
        const uint w = k < 3 ? min((hold.y >> (k * 8)) & 255, left) : left;
        const device float4 *r = rows + first + ((hold.x >> (k * 8)) & 255) * 3;
        const float much = float(w) / 255;
        o.x += r[0] * much; o.y += r[1] * much; o.z += r[2] * much;
        left -= w;
    }
    return o;
}
static float3 folk_at(SkinRows m, float3 p) { const float4 q = float4(p, 1); return float3(dot(m.x, q), dot(m.y, q), dot(m.z, q)); }
static float3 folk_way(SkinRows m, float3 n) { return normalize(float3(dot(m.x.xyz, n), dot(m.y.xyz, n), dot(m.z.xyz, n)) + float3(0, 0, 1e-12)); }

// As people write it, 0xRRGGBB, to how light is counted.
static float3 folk_color(uint c) {
    const float3 s = float3((c >> 16) & 255, (c >> 8) & 255, c & 255) / 255;
    return select(pow((s + 0.055) / 1.055, 2.4), s / 12.92, s <= 0.04045);
}

// The first three buffers are not those of things and their order here, `many_draw` binds others.
#define FOLK_CORNERS uint id [[vertex_id]], uint copy [[instance_id]], const device float4 *rows [[buffer(1)]], const device uint2 *holds [[buffer(2)]], const device FolkOne *folk [[buffer(3)]], \
    MANY_ARGS, device const packed_float3 *places [[buffer(7)]], device const DetailLook *looks [[buffer(8)]]

vertex ManyThing vs_folk(FOLK_CORNERS, constant Globals &g [[buffer(0)]]) {
    const uint slot = order[copy];
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 255];
    const device FolkOne &f = folk[m.planted.z + (s.who >> 8)];
    const uint2 hold = holds[id];
    const SkinRows b = folk_rows(rows, f.rows, hold);
    const DetailLook l = looks[id];
    const float4 q = float4(short4(s.turn)) / 32767;
    const uint part = hold.y >> 24;
    ManyThing o;
    o.at = g.clip * float4(float3(s.place) + many_spin(q, folk_at(b, float3(places[id]))) * float(s.size), 1);
    o.uv = l.uv;
    o.normal = half3(many_spin(q, folk_way(b, detail_way(float2(l.normal) / 32767))));
    o.tangent = half4(half3(many_spin(q, folk_way(b, detail_way(float2(l.tangent.x & 0xfffe, l.tangent.y) / 32767 - 1)))), l.tangent.x & 1 ? -1 : 1);
    o.color = part < 4 ? half3(folk_color(f.colors[part])) : half3(1);
    o.params = half3(m.color.w, m.other.w, m.plain.w);
    o.item = many_item(slot, g.many);
    return o;
}

static Thin folk_thin(uint id, ManySeen s, device const ManySwarm *swarms, const device float4 *rows, const device uint2 *holds, const device FolkOne *folk, device const packed_float3 *places,
                      device const DetailLook *looks, float4x4 clip) {
    const device FolkOne &f = folk[swarms[s.who & 255].planted.z + (s.who >> 8)];
    Thin o;
    o.at = clip * float4(float3(s.place) + many_spin(float4(short4(s.turn)) / 32767, folk_at(folk_rows(rows, f.rows, holds[id]), float3(places[id]))) * float(s.size), 1);
    o.uv = looks[id].uv; o.normal = 0; o.color = 0; o.tag = f.tag;
    return o;
}
vertex Thin vs_folk_tag(FOLK_CORNERS, constant float4x4 &clip [[buffer(0)]]) { return folk_thin(id, seen[order[copy]], swarms, rows, holds, folk, places, looks, clip); }
vertex Thin vs_folk_shade(FOLK_CORNERS, constant Shadow &v [[buffer(0)]]) { return folk_thin(id, seen[order[copy]], swarms, rows, holds, folk, places, looks, v.clip); }

// Where its corners are and where they were, for `move`, as vs_bent has it. Only for those that are near: far away only the way of the whole figure can be seen, which fs_move knows.
vertex BentMoved vs_folk_move(uint id [[vertex_id]], uint copy [[instance_id]], constant Globals &g [[buffer(0)]], constant Settle &k [[buffer(1)]],
                              const device float4 *rows [[buffer(2)]], const device uint2 *holds [[buffer(3)]], const device FolkOne *folk [[buffer(4)]], device const uint *order [[buffer(5)]],
                              device const ManySeen *seen [[buffer(6)]], device const ManySwarm *swarms [[buffer(7)]], device const packed_float3 *places [[buffer(8)]], device const DetailLook *looks [[buffer(9)]]) {
    const ManySeen s = seen[order[copy]];
    const device FolkOne &f = folk[swarms[s.who & 255].planted.z + (s.who >> 8)];
    const float3 p = float3(places[id]);
    const float3 now = float3(s.place) + many_spin(float4(short4(s.turn)) / 32767, folk_at(folk_rows(rows, f.rows, holds[id]), p)) * float(s.size);
    float3 was = now;
    if (f.rows_was != ~0u) {
        const float yaw = float(f.turn) / 65536 * TURN, size = exp2(float(f.size) / 4096 - 8);
        was = float3(f.was) + many_spin(float4(0, sin(yaw * 0.5), 0, cos(yaw * 0.5)), folk_at(folk_rows(rows, f.rows_was, holds[id]), p)) * size;
    }
    return { g.clip * float4(now, 1), k.last_clip * float4(was, 1) };
}
