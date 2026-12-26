// Liquids made of drops: up to 200,000 of them that flow, fill things and splash. After common.metal, sky.metal, trace.metal, soft.metal and water.metal.
//
// The drops give their weight and their speed to the points of a grid, the grid says how hard they are pressed together, and the drops take their new speed from it.
// All sums in the grid are whole numbers: those do not depend on the order in which the card adds them up, so the same moment always looks the same.
// One grid square is 1 long and one step lasts 1. DropsLook says how many metres and how many of the 60 moments in a second that is.
struct DropsLook {
    float4 low;                                              // the lower corner of the grid in the world. w: metres of a square
    uint4 room;                                              // squares along x, y and z; how many drops there are
    float4 pull;                                             // what pulls them down in each step; w: how hard they press against being pressed together
    float4 like;                                             // how thick it is; weight in a square at rest; metres from one drop to the next; how far drops keep from walls, in squares
    float4 rows[3];                                          // of the thing they come from: from its own measure to squares
    float4 block;                                            // half the block they begin in, in metres; w: from 0, water, to 1, honey
    float4 comes;                                            // how fast they come out, in squares per step; how many in each moment; how wide the mouth is, in metres; steps in a moment
    uint4 when;                                              // the moment; places in the store; 1: nobody knows what is in the grid; the first drop that comes in this moment
    float4 color;                                            // w: how many metres one sees into it
    float4 glow;                                             // rgb, and which part of a moment has gone on since the last
};
struct Drop { packed_float3 at; float pressed; packed_float3 way; float white; };           // pressed: how much weight is around it, against rest. 0: not there
struct DropTurn { packed_float3 x, y, z, was; };             // how its speed changes from place to place, and where it was when the moment began

constant float DROPS_WHOLE = 2097152;                        // so many to one, in the whole numbers of the grid
constant uint DROPS_GROUP = 256;

static float drops_chance(uint a, uint n) { a = a * 747796405u + n * 2891336453u + 1; a = ((a >> ((a >> 28) + 4)) ^ a) * 277803737u; return float(((a >> 22) ^ a) >> 8) / 16777216.0; }
static bool drops_within(constant DropsLook &l, float3 p) { return all(p >= 1.5) && all(p < float3(l.room.xyz) - 1.5); }
static uint drops_node(constant DropsLook &l, int3 p) { return uint(p.x) + l.room.x * (uint(p.y) + l.room.y * uint(p.z)); }
struct DropsShare { int3 first; float3 w[3]; float3 off; };
static DropsShare drops_share(float3 p) {
    DropsShare o;
    const float3 c = floor(p), d = p - c - 0.5;
    o.first = int3(c) - 1; o.off = -1 - d;                   // from the drop to the first point
    o.w[0] = 0.5 * (0.5 - d) * (0.5 - d); o.w[1] = 0.75 - d * d; o.w[2] = 0.5 * (0.5 + d) * (0.5 + d);
    return o;
}

// New ones: those of the block, before the first moment, and those that came out in this one.
kernel void drops_come(uint at [[thread_position_in_grid]], constant DropsLook &l [[buffer(0)]], constant uint4 &which [[buffer(1)]], device Drop *drops [[buffer(2)]], device DropTurn *turns [[buffer(3)]]) {
    if (at >= which.y) return;
    const uint k = which.x + at, place = k % l.when.y;
    float3 p, v = 0;
    if (which.z) {                                           // the block: row by row, a little beside their places, or they would stand like soldiers for ever
        const uint3 n = max(uint3(round(l.block.xyz * 2 / l.like.z)), 1u);
        const uint3 i = uint3(k % n.x, k / (n.x * n.z), k / n.x % n.z);
        p = (float3(i) + 0.5 + (float3(drops_chance(k, 1), drops_chance(k, 2), drops_chance(k, 3)) - 0.5) * 0.5) * l.like.z - l.block.xyz;
    } else {                                                 // out of a round mouth, along its own negative z
        const float a = drops_chance(k, 1) * 2 * M_PI_F, r = sqrt(drops_chance(k, 2)) * l.comes.z;
        const float part = (float(k - l.when.w) + drops_chance(k, 3)) / max(l.comes.y, 1e-3);                             // of this moment since it came
        p = float3(cos(a) * r, sin(a) * r, 0);
        v = -normalize(float3(l.rows[0].z, l.rows[1].z, l.rows[2].z)) * l.comes.x;
        v += (float3(drops_chance(k, 4), drops_chance(k, 5), drops_chance(k, 6)) - 0.5) * l.comes.x * 0.04;
        const float3 q = float3(dot(l.rows[0], float4(p, 1)), dot(l.rows[1], float4(p, 1)), dot(l.rows[2], float4(p, 1)));
        drops[place] = { packed_float3(q + v * l.comes.w * (1 - saturate(part))), 1.0, packed_float3(v), 0 };
        turns[place] = { packed_float3(0), packed_float3(0), packed_float3(0), packed_float3(q) };
        return;
    }
    const float3 q = float3(dot(l.rows[0], float4(p, 1)), dot(l.rows[1], float4(p, 1)), dot(l.rows[2], float4(p, 1)));
    drops[place] = { packed_float3(q), 1.0, packed_float3(v), 0 };
    turns[place] = { packed_float3(0), packed_float3(0), packed_float3(0), packed_float3(q) };
}

// Most of the grid is empty all the time. `used` knows which rows of 256 squares are not.
kernel void drops_empty(uint at [[thread_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant DropsLook &l [[buffer(0)]], device int4 *grid [[buffer(1)]], device uint *used [[buffer(2)]]) {
    const uint row = at / DROPS_GROUP;
    const bool full = used[row] || l.when.z;
    threadgroup_barrier(mem_flags::mem_device);
    if (!full) return;
    grid[at] = 0;                                           // also beyond the room of this liquid, as another one may have been there
    if (k == 0) used[row] = 0;
}
kernel void drops_open_all(uint at [[thread_position_in_grid]], constant DropsLook &l [[buffer(0)]], device uint *walls [[buffer(1)]]) { if (at < l.room.x * l.room.y * l.room.z) walls[at] = 0; }

// Which squares lie behind a wall, and which way that looks: 16 bits for the moment that a drop was there and saw it, 16 for the way. Of several the largest number counts, so
// that it does not matter who comes first.
constant uint DROPS_KNOWS = 40;                              // moments until it is forgotten
static uint drops_wall(uint moment, float3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const float2 o = n.z >= 0 ? n.xy : (1 - abs(n.yx)) * select(float2(-1), float2(1), n.xy >= 0);
    const uint2 q = uint2(round(saturate(o * 0.5 + 0.5) * 255));
    return ((moment & 0xffff) << 16) | q.x << 8 | q.y;
}
static float3 drops_looks(uint m) {
    const float2 o = float2((m >> 8) & 255, m & 255) / 255 * 2 - 1;
    float3 n = float3(o, 1 - abs(o.x) - abs(o.y));
    if (n.z < 0) n.xy = (1 - abs(n.yx)) * select(float2(-1), float2(1), n.xy >= 0);
    return normalize(n);
}

// What the drops give to the grid.
kernel void drops_give(uint at [[thread_position_in_grid]], constant DropsLook &l [[buffer(0)]], const device Drop *drops [[buffer(1)]], const device DropTurn *turns [[buffer(2)]], device atomic_int *grid [[buffer(3)]], device uint *used [[buffer(4)]]) {
    if (at >= l.room.w) return;
    const device Drop &d = drops[at];
    const float3 p = d.at;
    if (d.pressed <= 0 || !drops_within(l, p)) return;
    const device DropTurn &c = turns[at];
    const float3x3 turn = float3x3(c.x, c.y, c.z);           // columns: what the speed gains along x, y and z
    const float full = d.pressed, two = full * full, press = clamp(l.pull.w * (two * two * full - 1), -0.03 * l.pull.w, 0.3 - 0.27 * l.block.w);     // where new ones come out in the middle of others nothing bursts
    // What presses and what drags, as one matrix.
    const float vol = 4 / max(full * l.like.y, 0.5);
    float3x3 push = -l.like.x * vol * (turn + transpose(turn));
    push[0].x += press * vol; push[1].y += press * vol; push[2].z += press * vol;
    const float3x3 all = turn + push;
    const DropsShare s = drops_share(p);
    for (int z = 0; z < 3; z++) for (int y = 0; y < 3; y++) for (int x = 0; x < 3; x++) {
        const float w = s.w[x].x * s.w[y].y * s.w[z].z;
        const float3 v = (float3(d.way) + all * (s.off + float3(x, y, z))) * w * DROPS_WHOLE;
        uint n = drops_node(l, s.first + int3(x, y, z));
        if (x != 1) used[n / DROPS_GROUP] = 1;
        n *= 4;
        atomic_fetch_add_explicit(&grid[n], int(v.x), memory_order_relaxed);
        atomic_fetch_add_explicit(&grid[n + 1], int(v.y), memory_order_relaxed);
        atomic_fetch_add_explicit(&grid[n + 2], int(v.z), memory_order_relaxed);
        atomic_fetch_add_explicit(&grid[n + 3], int(w * DROPS_WHOLE), memory_order_relaxed);
    }
}

// From sums to speeds.
kernel void drops_grid(uint at [[thread_position_in_grid]], constant DropsLook &l [[buffer(0)]], const device uint *used [[buffer(1)]], device int4 *grid [[buffer(2)]], device uint *walls [[buffer(3)]]) {
    if (at >= l.room.x * l.room.y * l.room.z || !used[at / DROPS_GROUP]) return;
    const int4 q = grid[at];
    if (q.w <= 0) return;
    float3 v = float3(q.xyz) / float(q.w) + l.pull.xyz;
    float full = float(q.w) / DROPS_WHOLE;
    if (const uint wall = walls[at]) {                       // behind a wall there is no room for more, and nothing goes farther into it
        if (((l.when.x - (wall >> 16)) & 0xffff) > DROPS_KNOWS) walls[at] = 0;
        else {
            const float3 n = drops_looks(wall);
            v -= n * min(dot(v, n), 0.0);
            v *= 1 - l.block.w;                              // what is thick sticks to it
            full = max(full, l.like.y);
        }
    }
    grid[at] = as_type<int4>(float4(clamp(v, -0.9, 0.9), full));
}

// What the drops take back, and where that brings them.
static bool drops_cools(constant DropsLook &l) { return l.block.w > 0.3 && max3(l.glow.rgb) > 0; }
kernel void drops_take(uint at [[thread_position_in_grid]], constant DropsLook &l [[buffer(0)]], const device float4 *grid [[buffer(1)]], device Drop *drops [[buffer(2)]], device DropTurn *turns [[buffer(3)]]) {
    if (at >= l.room.w) return;
    device Drop &d = drops[at];
    if (d.pressed <= 0) return;
    const float3 p = d.at;
    if (!drops_within(l, p)) {                               // beyond the grid each one flies alone
        const float3 v = float3(d.way) + l.pull.xyz;
        d.way = v; d.at = p + v; d.pressed = p.y < -float(l.room.y) ? 0 : 0.05;
        return;
    }
    const DropsShare s = drops_share(p);
    float3 v = 0; float full = 0; float3x3 turn = float3x3(0);
    for (int z = 0; z < 3; z++) for (int y = 0; y < 3; y++) for (int x = 0; x < 3; x++) {
        const float w = s.w[x].x * s.w[y].y * s.w[z].z;
        const float4 q = grid[drops_node(l, s.first + int3(x, y, z))];
        const float3 g = q.xyz * w, to = s.off + float3(x, y, z);
        v += g; full += w * q.w;
        turn[0] += g * to.x; turn[1] += g * to.y; turn[2] += g * to.z;
    }
    turn *= 4;
    full = full / l.like.y * clamp(1 - (turn[0].x + turn[1].y + turn[2].z), 0.5, 1.5);
    const float pulled = (length(turn[0]) + length(turn[1]) + length(turn[2])) * 60 * l.comes.w;             // how much it is pulled about in a second
    turn *= 1 - l.block.w * l.block.w * 0.98;               // honey soon forgets that its neighbours went another way
    // It turns white where it is torn apart while it is fast.
    const float fast = length(v) * l.low.w * l.comes.w * 60, torn = saturate(1.05 - full) * smoothstep(1.2, 4.0, fast) + smoothstep(0.10, 0.45, length(v - float3(d.way))) * 0.5;
    const float moment = 1 / (60 * l.comes.w);
    if (drops_cools(l)) {                                    // thick and glowing: `white` is how cold it is. It gets a crust outside, in patches that go with it, and tears open again where it is pulled about
        d.white = saturate(d.white + moment * ((full < 0.95 ? 0.40 : 0.08) * (0.2 + 1.8 * drops_chance(at >> 4, 5)) - min(pulled * 0.05, 0.9) - (fast > 1.5 ? 0.6 : 0.0)));
    } else d.white = saturate(d.white * (1 - 0.9 * moment) + torn * 4 * moment);
    d.pressed = clamp(full, 0.02, 3.0);
    d.way = v; d.at = p + v;
    device DropTurn &c = turns[at];
    c.x = turn[0]; c.y = turn[1]; c.z = turn[2];
}

// Which way the wall looks that was found, towards the one who looked along u.
static float3 drops_faces(const device Solid *solids, const device TreeTriangle *triangles, Found h, float3 u) {
    const device Solid &s = solids[h.solid];
    const device TreeTriangle &t = triangles[h.triangle];
    const float3 c = cross(float3(t.u), float3(t.v)), n = normalize(s.inverse[0].xyz * c.x + s.inverse[1].xyz * c.y + s.inverse[2].xyz * c.z);
    return dot(n, u) > 0 ? -n : n;
}

// Whether anything stood in the way between the beginning of the moment and its end. As each looks along the whole way it went, none comes through a wall, however thin that is.
kernel void drops_meet(uint at [[thread_position_in_grid]], constant DropsLook &l [[buffer(0)]], const device Solid *solids [[buffer(1)]], const device TreeNode *top [[buffer(2)]], const device TreeNode *nodes [[buffer(3)]],
                       const device TreeTriangle *triangles [[buffer(4)]], device Drop *drops [[buffer(5)]], device DropTurn *turns [[buffer(6)]], device atomic_uint *walls [[buffer(7)]]) {
    if (at >= l.room.w) return;
    device Drop &d = drops[at];
    if (d.pressed <= 0) return;
    const World world = { solids, top, nodes, triangles };
    const float size = l.low.w, keep = l.like.w * size;
    float3 from = float3(turns[at].was) * size + l.low.xyz, to = float3(d.at) * size + l.low.xyz, v = d.way;
    bool met = false;
    float3 met_n = 0, met_at = 0;
    for (int turn = 0; turn < 3; turn++) {
        const float3 way = to - from;
        const float far = length(way);
        if (far < 1e-6) break;
        const float3 u = way / far;
        const Found h = follow(world, from, u, far + keep * 1.5, false, false);
        if (h.solid == 0xffffffff) break;
        const float3 n = drops_faces(solids, triangles, h, u), hit = from + u * h.t;
        const float deep = keep - dot(to - hit, n);
        if (deep <= 0) break;
        met = true; met_n = n; met_at = hit;
        from = hit + n * keep * 0.9;
        to += n * deep;
        const float into = dot(v, n);
        if (into < 0) v -= n * into * 1.05;
        // It drags along walls: water hardly, honey a lot, and a drop that is alone wets the wall and stays.
        v *= 1 - max(mix(0.015, 0.5, l.block.w), 0.2 * (1 - smoothstep(0.08, 0.4, d.pressed)));
        if (turn == 2) to = from;                            // in a corner it stays where it is
    }
    if (met) { d.at = (to - l.low.xyz) / size; d.way = v; }
    turns[at].was = d.at;
    // Now and then each looks around for walls, mostly down, and so does whoever just met one. The grid is told which squares lie behind them.
    const float3 p = d.at;
    if (!drops_within(l, p)) return;
    if (!met) {
        const uint when = at + l.when.x, turn = ((at >> 2) * 5 + (when >> 2)) & 7;
        if ((when & 3) || turn == 7) return;
        const float3 u = turn < 3 ? float3(0, -1, 0) : turn < 5 ? float3(turn == 3 ? 1 : -1, 0, 0) : float3(0, 0, turn == 5 ? 1 : -1), o = p * size + l.low.xyz;
        const Found h = follow(world, o, u, size * 1.6, false, false);
        if (h.solid == 0xffffffff) return;
        met_n = drops_faces(solids, triangles, h, u);
        met_at = o + u * h.t;
    }
    const float3 hit = (met_at - l.low.xyz) / size;
    const uint wall = drops_wall(l.when.x, met_n);
    const int3 first = int3(floor(p)) - 1;
    for (int z = 0; z < 3; z++) for (int y = 0; y < 3; y++) for (int x = 0; x < 3; x++) {
        const int3 q = first + int3(x, y, z);
        if (dot(float3(q) + 0.5 - hit, met_n) < 0.05) atomic_fetch_max_explicit(&walls[drops_node(l, q)], wall, memory_order_relaxed);
    }
}

// ---- the picture. First how near the nearest drop is in each pixel and how much liquid there is behind it, then the bumps are smoothed out, and then the light.
struct DropCorner { float4 at [[position]]; float3 seen [[flat]]; float size [[flat]]; float white [[flat]]; };
vertex DropCorner vs_drops(uint id [[vertex_id]], uint k [[instance_id]], constant Globals &g [[buffer(0)]], constant DropsLook &l [[buffer(1)]], const device Drop *drops [[buffer(2)]]) {
    const device Drop &d = drops[k];
    DropCorner o;
    o.at = float4(2, 2, 2, 1); o.white = d.white; o.seen = 0; o.size = 0;
    if (d.pressed <= 0) return o;
    // Inside of the liquid they are so large that they flow together, alone they are drops.
    o.size = l.like.z * mix(0.32, 0.82, smoothstep(0.15, 0.65, d.pressed)) * (d.pressed < 0.3 ? 0.6 + 0.8 * drops_chance(k, 9) : 1.0);
    const float3 p = (float3(d.at) + float3(d.way) * l.glow.w * l.comes.w) * l.low.w + l.low.xyz;
    o.seen = (g.view * float4(p, 1)).xyz;
    if (g.eye.w > 0 && -o.seen.z < o.size + 0.02) return o;
    // A sheet before the ball, a little larger than it, as near the rim of the picture a ball is seen as an egg.
    const float2 on = float2(id & 1 ? 1.0 : -1.0, id & 2 ? 1.0 : -1.0);
    o.at = g.clip * float4(p + world_way(g, float3(on * o.size * 1.12, o.size)), 1);
    return o;
}
// The look through a pixel, 1 long along the middle of the picture, and where it begins.
static void drops_ray(constant Globals &g, float2 at, thread float3 &o, thread float3 &d) {
    const float2 ndc = at * g.size.zw * float2(2, -2) + float2(-1, 1);
    const float4 q = g.unproject * float4(ndc, 0.5, 1);
    const float3 p = q.xyz / q.w;
    if (g.eye.w > 0) { o = 0; d = p / -p.z; } else { o = float3(p.xy, 0); d = float3(0, 0, -1); }
}
struct DropSeen { float near [[color(0)]]; float4 much [[color(1)]]; };
fragment DropSeen fs_drops_near(DropCorner i [[stage_in]], constant Globals &g [[buffer(0)]], constant DropsLook &l [[buffer(1)]], depth2d<float> near [[texture(0)]]) {
    // Where the look through this pixel meets the ball.
    float3 o, ray;
    drops_ray(g, i.at.xy, o, ray);
    const float a = dot(ray, ray), b = dot(ray, i.seen - o), c = dot(i.seen - o, i.seen - o) - i.size * i.size, q = b * b - a * c;
    if (q <= 0) discard_fragment();
    const float root = sqrt(q), z = (b - root) / a, wall = near.read(uint2(i.at.xy));
    if (z < 0.01 || (wall < 1 && z > water_metres(g, wall))) discard_fragment();
    DropSeen s;
    s.near = z;
    // All spheres together hold as much as there is liquid.
    const float share = l.like.z / i.size, thick = 2 * root / a * sqrt(a) * share * share * share * 0.239;
    s.much = float4(thick, thick * i.white, 0, 0);
    return s;
}

// The bumps go, the rims stay: only what lies about as far away counts, and what lies far in front only a little. Along one side of the picture, then along the other.
kernel void drops_smooth(uint2 at [[thread_position_in_grid]], constant Globals &g [[buffer(0)]], constant float4 &how [[buffer(1)]], texture2d<float> from [[texture(0)]], texture2d<float, access::write> to [[texture(1)]]) {
    const uint2 size = uint2(g.size.xy);
    if (any(at >= size)) return;
    const float z = from.read(at).r;
    if (z > 1e5) { to.write(float4(1e6), at); return; }
    const float wide = how.z / (g.unproject[1][1] * (g.eye.w > 0 ? z : 1.0)) * float(size.y) * 0.5;          // metres as pixels
    const int n = clamp(int(wide * 1.6), 1, 24), stride = n > 12 ? 2 : 1;
    const float falls = 1 / (0.35 * float(n * n) + 0.5), range = how.z * 2.6;
    const int2 one = int2(how.xy);
    float sum = z, weight = 1;
    for (int k = stride; k <= n; k += stride) {
        const int2 a = int2(at) + one * k, b = int2(at) - one * k;
        const float p = all(a < int2(size)) ? from.read(uint2(a)).r : 1e6, q = all(b >= 0) ? from.read(uint2(b)).r : 1e6;
        if (p > z + range || q > z + range) continue;        // both sides or none, or slopes would bend at the rim
        const float w = exp(-float(k * k) * falls);
        sum += (max(p, z - range) + max(q, z - range)) * w; weight += 2 * w;
    }
    to.write(float4(sum / weight), at);
}

struct DropsLit { float4 light [[color(0)]]; float near [[depth(any)]]; };
struct DropsMaps {
    texture2d<float> scene [[texture(0)]];                   // the light without the liquid, squeezed
    depth2d<float> near [[texture(1)]];                      // and how far away it is
    texture2d<float> seen [[texture(2)]];                    // how far the liquid is, without its bumps
    texture2d<float> much [[texture(3)]];                    // how thick it is there, and how much of that is white
    texture2d<float> base [[texture(4)]];
    texture2d<float> soft [[texture(5)]];
    texture2d<float> far [[texture(6)]];
    depth2d_array<float> sun [[texture(7)]];
    sampler clamp [[sampler(0)]];
    sampler compare [[sampler(7)]];
};
static float3 drops_place(constant Globals &g, float2 at, float z) { float3 o, d; drops_ray(g, at, o, d); return o + d * z; }
// The slope to the neighbour that lies closer: the other one may be on another splash.
static float3 drops_side(constant Globals &g, texture2d<float> seen, int2 at, int2 one, float z, float3 p, float most) {
    const float a = seen.read(uint2(clamp(at + one, int2(0), int2(g.size.xy) - 1))).r, b = seen.read(uint2(clamp(at - one, int2(0), int2(g.size.xy) - 1))).r;
    const float2 mid = float2(at) + 0.5;
    if (min(abs(a - z), abs(b - z)) > most) return drops_place(g, mid + float2(one), z) - p;
    return abs(a - z) < abs(b - z) ? drops_place(g, mid + float2(one), a) - p : p - drops_place(g, mid - float2(one), b);
}
fragment DropsLit fs_drops(Full i [[stage_in]], constant Globals &g [[buffer(0)]], constant DropsLook &l [[buffer(1)]], constant Shadow *shadows [[buffer(2)]], const device Solid *solids [[buffer(3)]],
                           const device TreeNode *top [[buffer(4)]], const device TreeNode *nodes [[buffer(5)]], const device TreeTriangle *triangles [[buffer(6)]], const device Lamp *lamps [[buffer(7)]], DropsMaps t) {
    const uint2 at = uint2(i.at.xy);
    DropsLit o;
    const float4 dry = t.scene.read(at);
    o.light = dry; o.near = t.near.read(at);
    const float z = t.seen.read(at).r;
    if (z > 1e5) return o;
    const float2 much = t.much.read(at).rg;
    const float3 p = drops_place(g, i.at.xy, z);
    float3 n = cross(drops_side(g, t.seen, int2(at), int2(1, 0), z, p, l.like.z * 2), drops_side(g, t.seen, int2(at), int2(0, 1), z, p, l.like.z * 2));
    n = normalize(dot(n, p) > 0 || g.eye.w <= 0 && n.z < 0 ? -n : n);
    const float3 way = g.eye.w > 0 ? normalize(p) : float3(0, 0, -1), w = world_at(g, p), wn = normalize(world_way(g, n)), wd = world_way(g, way), v = -wd;

    const float3 sky = sky_light(g, float3(0, 1, 0)), ground = sky_light(g, float3(0, -1, 0));
    const bool has_sun = g.sun_dir.w > 0;
    const float lit = has_sun ? water_sun(g, shadows, t.sun, t.compare, w) : 0;
    const float3 sun = has_sun ? g.sun_color.rgb * lit : 0, open = mix(ground, sky, wn.y * 0.5 + 0.5);

    // Through it: what is behind, shifted by the bend, and coloured by as much liquid as lies between.
    const float thick = much.r, far = water_metres(g, min(t.near.read(at), 0.99999));
    const float room = clamp(far - z, 0.0, max(thick * 2, l.like.z * 2.5));                 // behind a drop in the air everything stands on its head
    const float2 pixels = g.size.xy / (g.eye.w > 0 ? z : 1.0) / float2(abs(g.unproject[0][0]), abs(g.unproject[1][1])) * 0.5;
    float2 to = i.at.xy - n.xy * float2(1, -1) * pixels * (room * 0.28 + thick * 0.10);
    to = clamp(to, 0.5, g.size.xy - 0.5);
    if (water_metres(g, min(t.near.read(uint2(to)), 0.99999)) < z) to = i.at.xy;         // something in front of it
    const float3 under = unsqueezed(t.scene.read(uint2(to)).rgb);
    const float3 color = l.color.rgb, takes = (0.7 + 3.2 * pow(saturate(1 - color / max(max3(color), 1e-3)), 1.35)) / max(l.color.w, 0.01);
    const float3 left = exp(-takes * thick);
    const float cloudy = 1 - exp(-thick / max(l.color.w * 2.5, 0.02));
    float3 inside = under * left + color * (open * 0.45 + sun * (0.20 + 0.25 * saturate(dot(wn, g.sun_dir.xyz)))) * (1 - left) * mix(0.35, 1.0, cloudy);
    // Foam and spray.
    const bool cools = drops_cools(l);
    const float white = saturate(much.g / max(thick, 1e-4)) * (cools ? 1.0 : smoothstep(l.like.z * 0.3, l.like.z * 2.5, thick) * 0.65);
    inside = mix(inside, mix(color, float3(1), 0.7) * (open * 0.55 + sun * (0.15 + 0.30 * saturate(dot(wn, g.sun_dir.xyz)))), cools ? 0.0 : white * 0.75);
    float3 glows = l.glow.rgb * (1 - exp(-thick / max(l.like.z, 1e-3)));
    if (cools) {                                             // bright and yellow where it is fresh, then red, then rock
        const float hot = 1 - smoothstep(0.15, 0.85, white), rock = smoothstep(0.55, 0.9, white);
        glows *= float3(1, 0.45 + 0.9 * hot * hot, 1) * (0.012 + 1.3 * hot * hot);
        inside = mix(inside, 0.045 * (open + sun * saturate(dot(wn, g.sun_dir.xyz))), rock);
    }

    // Off it: by a ray, or the sky.
    const float3 d = reflect(wd, wn);
    const float mirrors = 0.02 + 0.98 * pow(1 - saturate(dot(v, wn)), 5.0);
    float3 above = sky_light(g, d);
    if (mirrors > 0.03 && l.pull.w > 0) {
        const float4 c = struck(g, World { solids, top, nodes, triangles }, lamps, t.near, t.base, t.soft, t.far, t.clamp, w + wn * l.like.z * 0.5, d);
        if (c.a < 1e4) above = c.rgb;
    }
    float3 light = mix(inside, above, cools ? mirrors * 0.4 : mirrors) + glows;
    if (has_sun && lit > 0) {
        const float3 h = normalize(v + g.sun_dir.xyz);
        const float nh = saturate(dot(wn, h)), a2 = 0.0016, q = nh * nh * (a2 - 1) + 1;
        light += sun * min(a2 / (M_PI_F * q * q) * (0.02 + 0.98 * pow(1 - saturate(dot(v, h)), 5.0)) * 0.25 * saturate(dot(wn, g.sun_dir.xyz)) / max(dot(v, wn), 0.1), 200.0);
    }
    // Where there is hardly any left it ends softly.
    light = mix(unsqueezed(dry.rgb), light, smoothstep(0.0, l.like.z * 0.25, thick));
    light = min(max(light, 0), 500);
    o.light = float4(light / (1 + max3(light)), 1);
    const float4 q = g.clip * float4(w, 1);
    o.near = min(q.z / q.w, o.near);
    return o;
}
