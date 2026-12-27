// ---------------------------------------------------------------- heavy models in clusters
// A picture asks for clusters in three steps, each a list for the next: items to groups, groups to clusters, clusters to
// indices. What was hidden in the last picture waits, and is asked again once this picture has some depth of its own.

struct DetailView {
    float4 sides[6];      // of what is seen; outside is negative
    float4 eye;           // w = 1: the place it is seen from. w = 0: the direction towards a flat view
    float4 lens;          // pixels per metre at 1 m, or anywhere in a flat view; the error allowed in pixels; the nearest distance
    uint4 how;            // sides that count, 1: backs are not drawn and 2: may be hidden
};
struct DetailJob { uint item, first, bin, how; };                  // first group. how: view, times 256 the number of groups, bit 31: one bin for all parts
struct DetailGroup { float4 ball; float4 sphere; float error; uint first, count, round; };
struct DetailCluster { float4 ball; float4 sphere; float error; uint cone, vertices, triangles, counts, part, more[2]; };
struct DetailSeen { uint item, vertices, triangles, count; };      // count: triangles, times 256 the bin
struct DetailBin { uint indices, copies, first; int vertex_offset; uint first_copy, next, more[2]; };
struct DetailLook { short2 normal; ushort2 tangent; float2 uv; };
struct DetailPast {
    float4x4 clip;        // of the depth in `pyramid`
    float4 size;          // pixels of that picture
    uint4 levels;         // columns and rows of the finest, how many, 1 when it is there
    uint4 most;           // room for groups, clusters, indices; bins before the second turn
    uint4 turn;           // 0 or 1, bins of the camera
};
enum { DETAIL_GROUPS = 0, DETAIL_INDEX = 6, DETAIL_WAIT_GROUPS = 12, DETAIL_WAIT_CLUSTERS = 15, DETAIL_HID_GROUPS = 18, DETAIL_HID_CLUSTERS = 19,
       DETAIL_SEEN = 20, DETAIL_DONE = 21, DETAIL_USED = 22, DETAIL_SHORT = 23, DETAIL_FROM = 24 };

// How much longer than in the model something can get, at most. Exact for forms that keep their angles.
static float detail_scale(device const Instance &i) {
    float3 a = float3(i.world[0].x, i.world[1].x, i.world[2].x), b = float3(i.world[0].y, i.world[1].y, i.world[2].y), c = float3(i.world[0].z, i.world[1].z, i.world[2].z);
    float ab = abs(dot(a, b)), bc = abs(dot(b, c)), ca = abs(dot(c, a));
    return sqrt(max3(float3(dot(a, a) + ab + ca, dot(b, b) + ab + bc, dot(c, c) + bc + ca)));
}
static float3 detail_place(device const Instance &i, float3 p) {
    float4 q = float4(p, 1);
    return float3(dot(i.world[0], q), dot(i.world[1], q), dot(i.world[2], q));
}
// Whether an error may be seen: more pixels than allowed.
static bool detail_coarse(device const DetailView &v, device const Instance &i, float scale, float4 sphere, float error) {
    float d = v.eye.w > 0 ? max(distance(detail_place(i, sphere.xyz), v.eye.xyz) - sphere.w * scale, v.lens.z) : 1;
    return error * scale * v.lens.x > v.lens.y * d;
}
static bool detail_outside(device const DetailView &v, float3 at, float r) {
    for (uint k = 0; k < v.how.x; k++) if (dot(v.sides[k], float4(at, 1)) < -r) return true;
    return false;
}

// Whether a ball is behind everything in the depth pyramid. Each number there is the farthest depth of its square.
static bool detail_hidden(constant DetailPast &past, device const float *pyramid, float3 at, float r) {
    if (past.levels.w == 0) return false;
    float2 lo = 1e9, hi = -1e9;
    float near = 1;
    for (uint k = 0; k < 8; k++) {
        float4 q = past.clip * float4(at + r * float3(k & 1 ? 1 : -1, k & 2 ? 1 : -1, k & 4 ? 1 : -1), 1);
        if (q.w <= 0 || q.z <= 0) return false;
        float2 p = float2(q.x, -q.y) / q.w * 0.5 + 0.5;
        lo = min(lo, p); hi = max(hi, p); near = min(near, q.z / q.w);
    }
    lo = lo * past.size.xy - 1; hi = hi * past.size.xy + 1;
    if (hi.x < 0 || hi.y < 0 || lo.x >= past.size.x || lo.y >= past.size.y) return false;
    uint2 a = uint2(max(lo, 0.0)) / 4, b = uint2(min(hi, past.size.xy - 1)) / 4;
    uint level = 0, from = 0, wide = past.levels.x, high = past.levels.y;
    while (max(b.x - a.x, b.y - a.y) > 3) {
        if (++level >= past.levels.z) return false;
        from += wide * high; wide /= 2; high /= 2; a /= 2; b /= 2;
    }
    for (uint y = a.y; y <= b.y; y++) for (uint x = a.x; x <= b.x; x++) if (near <= pyramid[from + y * wide + x]) return false;
    return true;
}

static void detail_add(device atomic_uint *count, uint which, uint n, device uint4 *list, uint from, uint room, uint4 what) {
    if (n < room) list[from + n] = what; else atomic_fetch_or_explicit(&count[DETAIL_SHORT], which, memory_order_relaxed);
}

kernel void detail_groups(uint job [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]],
                          constant DetailPast &past [[buffer(0)]], device const DetailJob *jobs [[buffer(1)]], device const DetailGroup *groups [[buffer(2)]],
                          device const Instance *all [[buffer(3)]], device const DetailView *views [[buffer(4)]], device const float *pyramid [[buffer(5)]],
                          device atomic_uint *count [[buffer(6)]], device uint4 *list [[buffer(7)]], device uint4 *waits [[buffer(8)]]) {
    DetailJob j = jobs[job];
    if (k >= (j.how >> 8 & 255)) return;
    device const DetailGroup &g = groups[j.first + k];
    device const Instance &i = all[j.item & INDEX];
    device const DetailView &v = views[j.how & 255];
    float scale = detail_scale(i);
    if (!detail_coarse(v, i, scale, g.sphere, g.error)) return;
    float3 at = detail_place(i, g.ball.xyz);
    if (detail_outside(v, at, g.ball.w * scale)) return;
    uint4 one = uint4(j.item, j.first + k, j.bin, (j.how & 255) | (j.how & 0x80000000));
    if (v.how.y & 2 && detail_hidden(past, pyramid, at, g.ball.w * scale))
        detail_add(count, 1, atomic_fetch_add_explicit(&count[DETAIL_HID_GROUPS], 1, memory_order_relaxed), waits, 0, past.most.x, one);
    else detail_add(count, 1, atomic_fetch_add_explicit(&count[DETAIL_GROUPS], 1, memory_order_relaxed), list, 0, past.most.x, one);
}

kernel void detail_groups_again(uint n [[thread_position_in_grid]], constant DetailPast &past [[buffer(0)]], device const DetailGroup *groups [[buffer(1)]],
                                device const Instance *all [[buffer(2)]], device const float *pyramid [[buffer(3)]],
                                device atomic_uint *count [[buffer(4)]], device uint4 *list [[buffer(5)]], device const uint4 *waits [[buffer(6)]]) {
    if (n >= min(atomic_load_explicit(&count[DETAIL_HID_GROUPS], memory_order_relaxed), past.most.x)) return;
    uint4 one = waits[n];
    device const Instance &i = all[one.x & INDEX];
    if (detail_hidden(past, pyramid, detail_place(i, groups[one.y].ball.xyz), groups[one.y].ball.w * detail_scale(i))) return;
    detail_add(count, 1, atomic_fetch_add_explicit(&count[DETAIL_GROUPS + 3], 1, memory_order_relaxed), list, past.most.x, past.most.x, one);
}

static void detail_see(constant DetailPast &past, device const DetailCluster &c, uint item, uint bin, device atomic_uint *count, device uint4 *seen, device DetailBin *bins) {
    uint n = c.counts & 0xffff;
    uint at = atomic_fetch_add_explicit(&count[DETAIL_SEEN], 1, memory_order_relaxed);
    detail_add(count, 2, at, seen, 0, past.most.y, uint4(item, c.vertices, c.triangles, n | bin << 8));
    if (at < past.most.y) atomic_fetch_add_explicit((device atomic_uint *)&bins[bin].indices, n * 3, memory_order_relaxed);
}

kernel void detail_clusters(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]],
                            constant DetailPast &past [[buffer(0)]], device const DetailGroup *groups [[buffer(1)]], device const DetailCluster *clusters [[buffer(2)]],
                            device const Instance *all [[buffer(3)]], device const DetailView *views [[buffer(4)]], device const float *pyramid [[buffer(5)]],
                            device atomic_uint *count [[buffer(6)]], device const uint4 *list [[buffer(7)]], device uint4 *waits [[buffer(8)]],
                            device uint4 *seen [[buffer(9)]], device DetailBin *bins [[buffer(10)]]) {
    if (at >= past.most.x) return;
    uint4 one = list[past.turn.x * past.most.x + at];
    device const DetailGroup &g = groups[one.y];
    if (k >= g.count) return;
    device const DetailCluster &c = clusters[g.first + k];
    device const Instance &i = all[one.x & INDEX];
    device const DetailView &v = views[one.w & 255];
    float scale = detail_scale(i), r = c.ball.w * scale;
    if (detail_coarse(v, i, scale, c.sphere, c.error)) return;
    float3 p = detail_place(i, c.ball.xyz);
    if (detail_outside(v, p, r)) return;
    if (v.how.y & 1 && c.cone >> 24 < 127) {
        // Only where the form keeps its angles.
        float3 x = float3(i.world[0].x, i.world[1].x, i.world[2].x), y = float3(i.world[0].y, i.world[1].y, i.world[2].y), z = float3(i.world[0].z, i.world[1].z, i.world[2].z);
        float s = scale * scale;
        if (min3(dot(x, x), dot(y, y), dot(z, z)) > s * 0.999 && max3(abs(float3(dot(x, y), dot(y, z), dot(z, x)))) < s * 0.001) {
            float3 a = float3(int3(int(c.cone << 24), int(c.cone << 16), int(c.cone << 8)) >> 24);
            a = normalize(float3(dot(i.normal[0].xyz, a), dot(i.normal[1].xyz, a), dot(i.normal[2].xyz, a)));
            float wide = float(c.cone >> 24) / 126;
            float3 to = v.eye.w > 0 ? p - v.eye.xyz : -v.eye.xyz;
            if (dot(to, a) >= wide * length(to) + (v.eye.w > 0 ? r : 0)) return;
        }
    }
    uint bin = one.z + (one.w >> 31 ? 0 : c.part) + past.turn.x * past.most.w;
    if (v.how.y & 2 && detail_hidden(past, pyramid, p, r)) {
        if (past.turn.x == 0) detail_add(count, 1, atomic_fetch_add_explicit(&count[DETAIL_HID_CLUSTERS], 1, memory_order_relaxed), waits, past.most.x, past.most.y, uint4(one.x, g.first + k, bin, 0));
        return;
    }
    detail_see(past, c, one.x, bin, count, seen, bins);
}

kernel void detail_clusters_again(uint n [[thread_position_in_grid]], constant DetailPast &past [[buffer(0)]], device const DetailCluster *clusters [[buffer(1)]],
                                  device const Instance *all [[buffer(2)]], device const float *pyramid [[buffer(3)]], device atomic_uint *count [[buffer(4)]],
                                  device const uint4 *waits [[buffer(5)]], device uint4 *seen [[buffer(6)]], device DetailBin *bins [[buffer(7)]]) {
    if (n >= min(atomic_load_explicit(&count[DETAIL_HID_CLUSTERS], memory_order_relaxed), past.most.y)) return;
    uint4 one = waits[past.most.x + n];
    device const DetailCluster &c = clusters[one.y];
    device const Instance &i = all[one.x & INDEX];
    if (detail_hidden(past, pyramid, detail_place(i, c.ball.xyz), c.ball.w * detail_scale(i))) return;
    detail_see(past, c, one.x, one.z + past.most.w, count, seen, bins);
}

// Gives every bin its place among the indices, and says how much there is to do next. Each of the 256 adds up its share of the bins; the first then says where each
// share begins. DETAIL_USED also counts what found no room, so that the list can grow to what it takes.
kernel void detail_sums(uint k [[thread_index_in_threadgroup]], constant DetailPast &past [[buffer(0)]], device uint *count [[buffer(1)]], device DetailBin *bins [[buffer(2)]]) {
    threadgroup uint begins[256];
    uint from = past.turn.x ? past.most.w : 0, to = from + (past.turn.x ? past.turn.y : past.most.w);
    uint share = (to - from + 255) / 256, a = min(from + k * share, to), b = min(a + share, to), sum = 0;
    for (uint i = a; i < b; i++) sum += bins[i].indices;
    begins[k] = sum;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (k == 0) {
        uint used = count[DETAIL_USED];
        for (uint i = 0; i < 256; i++) { uint n = begins[i]; begins[i] = used; used += n; }
        count[DETAIL_USED] = used;
        uint seen = min(count[DETAIL_SEEN], past.most.y);
        count[DETAIL_FROM] = count[DETAIL_DONE];
        count[DETAIL_INDEX + past.turn.x * 3] = seen - count[DETAIL_DONE];
        count[DETAIL_DONE] = seen;
        count[DETAIL_WAIT_GROUPS] = (min(count[DETAIL_HID_GROUPS], past.most.x) + 63) / 64;
        count[DETAIL_WAIT_CLUSTERS] = (min(count[DETAIL_HID_CLUSTERS], past.most.y) + 63) / 64;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint at = begins[k];
    for (uint i = a; i < b; i++) {
        uint n = bins[i].indices;
        bool fits = at + n <= past.most.z;
        if (!fits) { atomic_fetch_or_explicit((device atomic_uint *)&count[DETAIL_SHORT], 4, memory_order_relaxed); bins[i].indices = 0; }
        bins[i].first = fits ? at : 0;
        bins[i].next = fits ? at : past.most.z;
        at += n;
    }
}

kernel void detail_indices(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant DetailPast &past [[buffer(0)]],
                           device const uint *triangles [[buffer(1)]], device const uint *count [[buffer(2)]], device const DetailSeen *seen [[buffer(3)]],
                           device DetailBin *bins [[buffer(4)]], device packed_uint3 *indices [[buffer(5)]]) {
    threadgroup uint first;
    uint slot = count[DETAIL_FROM] + at;
    DetailSeen s = seen[slot];
    uint n = s.count & 255;
    if (k == 0) first = atomic_fetch_add_explicit((device atomic_uint *)&bins[s.count >> 8].next, n * 3, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (k >= n || first + n * 3 > past.most.z) return;
    uint t = triangles[s.triangles + k];
    indices[first / 3 + k] = (uint3(t, t >> 8, t >> 16) & 255) | slot << 8;
}

// The farthest depth in squares of 4 pixels, then of 8 and so on, five steps at once. Outside the picture nothing hides anything.
static void detail_steps(uint2 at, uint k, constant DetailPast &past, device float *pyramid, threadgroup float *m, uint level, uint levels) {
    uint from = 0, wide = past.levels.x, high = past.levels.y;
    for (uint i = 0; i < level; i++) { from += wide * high; wide /= 2; high /= 2; }
    for (uint side = 8; side > 0 && level < levels; side /= 2, level++) {
        uint2 p = uint2(k % 16, k / 16), q = p * (16 / side);
        uint next = 8 / side;                                // what the step before left stands this far apart
        bool mine = p.x < side && p.y < side;
        float d = 0;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        if (mine) d = max(max(m[q.y * 16 + q.x], m[q.y * 16 + q.x + next]), max(m[(q.y + next) * 16 + q.x], m[(q.y + next) * 16 + q.x + next]));
        threadgroup_barrier(mem_flags::mem_threadgroup);
        if (mine) {
            m[q.y * 16 + q.x] = d;
            uint2 o = at * side + p;
            if (o.x < wide && o.y < high) pyramid[from + o.y * wide + o.x] = d;
        }
        from += wide * high; wide /= 2; high /= 2;
    }
}

kernel void detail_pyramid(uint2 at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant DetailPast &past [[buffer(0)]],
                           device float *pyramid [[buffer(1)]], texture2d<float> depth [[texture(0)]], sampler any [[sampler(0)]]) {
    threadgroup float m[256];
    uint2 p = at * 16 + uint2(k % 16, k / 16), size = uint2(past.size.xy);
    float d = 0;
    if (p.x * 4 < size.x && p.y * 4 < size.y)
        for (uint y = 0; y < 4; y++) for (uint x = 0; x < 4; x++) d = max(d, depth.read(min(p * 4 + uint2(x, y), size - 1)).r);
    m[k] = d;
    if (p.x < past.levels.x && p.y < past.levels.y) pyramid[p.y * past.levels.x + p.x] = d;
    detail_steps(at, k, past, pyramid, m, 1, min(past.levels.z, 5u));
}
kernel void detail_pyramid_more(uint2 at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant DetailPast &past [[buffer(0)]],
                                device float *pyramid [[buffer(1)]]) {
    threadgroup float m[256];
    uint from = 0, wide = past.levels.x, high = past.levels.y;
    for (uint i = 0; i < 4; i++) { from += wide * high; wide /= 2; high /= 2; }
    uint2 p = at * 16 + uint2(k % 16, k / 16);
    m[k] = p.x < wide && p.y < high && p.x * 64 < uint(past.size.x) && p.y * 64 < uint(past.size.y) ? pyramid[from + p.y * wide + p.x] : 0;
    detail_steps(at, k, past, pyramid, m, 5, past.levels.z);
}

// ---- drawing them: an index says which entry of `seen`, and which of that cluster's vertices

#define DETAIL_ARGS uint id [[vertex_id]], device const DetailSeen *seen [[buffer(4)]], device const packed_float3 *places [[buffer(5)]], device const DetailLook *looks [[buffer(6)]]

static float3 detail_way(float2 e) {
    float3 n = float3(e, 1 - abs(e.x) - abs(e.y));
    float t = saturate(-n.z);
    n.xy += select(float2(t), float2(-t), n.xy >= 0);
    return normalize(n);
}
struct DetailVertex { uint item; float3 place, normal; float4 tangent; float2 uv; };
static DetailVertex detail_vertex(uint id, device const DetailSeen *seen, device const packed_float3 *places, device const DetailLook *looks) {
    DetailSeen s = seen[id >> 8];
    uint v = s.vertices + (id & 255);
    DetailLook l = looks[v];
    DetailVertex o;
    o.item = s.item;
    o.place = places[v];
    o.normal = detail_way(float2(l.normal) / 32767);
    // The lowest bit of the tangent is the side of the bitangent.
    o.tangent = float4(detail_way(float2(l.tangent.x & 0xfffe, l.tangent.y) / 32767 - 1), l.tangent.x & 1 ? -1 : 1);
    o.uv = l.uv;
    return o;
}

vertex Surface vs_scene_detail(DETAIL_ARGS, constant Globals &g [[buffer(0)]], constant Instance *all [[buffer(1)]]) {
    DetailVertex v = detail_vertex(id, seen, places, looks);
    return scene_corner(v.place, v.normal, v.uv, v.tangent, v.item, g, all);
}
vertex Thin vs_thin_detail(DETAIL_ARGS, constant float4x4 &clip [[buffer(0)]], constant Instance *all [[buffer(1)]], constant uint *tags [[buffer(3)]]) {
    DetailVertex v = detail_vertex(id, seen, places, looks);
    return thin_corner(v.place, v.normal, v.uv, v.item, clip, all, tags);
}
