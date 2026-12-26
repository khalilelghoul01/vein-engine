// ---------------------------------------------------------------- flocks
// Birds, fish and others that look at each other. Unlike the other swarms (many.metal) each of them has a place and a way that are kept. They live in steps
// of a 30th of a second. For each step all are sorted into a grid of cells (flock_count, flock_sums, flock_put, flock_sort), so that everybody finds those
// around them, and then everybody decides where to go (flock_move). That is spread over the pictures between two steps, a share in each. What is shown lies
// between the last two steps that are done (flock_show). The order in a cell does not depend on who came first, so the same start always gives the same flight.

struct Flock {            // as `Numbers` in flock.c
    float4 home;          // around what they live, and how far from it
    float4 how;           // metres per second, metres between two neighbours, seconds of a step, seconds since the start
    float4 rules;         // how much they keep apart, go the same way, stay together, follow the leaders
    float4 turns;         // the hardest turn in m/s2, how fast one leans in radians per second, how level they stay, how much each goes its own way
    float4 wave;          // alarm: seconds until the neighbours take it up, seconds it lasts, seconds of rest after it, how hard they swerve in m/s2
    float4 limits;        // the lowest and the highest place, how flat the flock is, how large one of them is
    float4 pace;          // the slowest and the fastest, as a share of its speed; how far it sees what is in the way, in metres; how high a step it climbs
    float4 cell;          // how wide a cell is, and one over it; the radius around a leader that has room for its share of them
    uint4 what;           // members, seed, flags, leaders
    uint4 grid;           // its first cell, bits of the cell's number along x, y and z
    float4 leads[4];      // leaders that nobody sees, and how many follow them
    float4 calls[4];      // a noise in this step, how far it is heard
    float4 hunts[16];     // whom they flee from: where, and from how far, then its way in metres per second and how near it catches somebody. Those that there are come first
    float4 path[4];       // where the leaders were some seconds ago: only for the beginning, but for lines always, and then it is half a second
};
constant uint FLOCK_CHASES = 1, FLOCK_WALKS = 2, FLOCK_CLIMBS = 4, FLOCK_LINES = 8;     // flags, as in flock.h
struct FlockAt { packed_float3 at; uint who; };                            // who: its number, and above that which flock
struct FlockGo { packed_half3 way; half lean, reach, calm, loud, side; };   // reach: how far it looks for neighbours. calm: seconds since the last alarm; loud: how strong that was; side: where to it swerves
constant uint FLOCK_NONE = 0xffffffff, FLOCK_BLOCK = 512;
// Whoever was caught lies this deep. It keeps its place in the lists, but nobody meets, counts or sees it any more.
constant float FLOCK_CAUGHT = -1e5;
static bool flock_caught(float3 p) { return p.y < FLOCK_CAUGHT * 0.5; }

static uint flock_cell(device const Flock &f, int3 c) {
    const uint3 b = f.grid.yzw, k = uint3(c) & ((uint3(1) << b) - 1);
    return f.grid.x + (((k.z << b.y) | k.y) << b.x | k.x);
}
static int3 flock_in(device const Flock &f, float3 p) { return int3(floor(p * f.cell.y)); }

// ---- sorting them into cells
struct FlockAll { uint4 n; };                               // n: how many there are in the list, cells, the first of this step's flocks

kernel void flock_count(uint i [[thread_position_in_grid]], constant FlockAll &a [[buffer(0)]], device const Flock *flocks [[buffer(1)]], device const FlockAt *at [[buffer(2)]],
                        device atomic_uint *cells [[buffer(3)]], device uint *slot [[buffer(4)]]) {
    if (i >= a.n.x) return;
    device const Flock &f = flocks[a.n.z + (at[i].who >> 24)];
    slot[i] = f.what.x == 0 ? FLOCK_NONE : atomic_fetch_add_explicit(&cells[flock_cell(f, flock_in(f, at[i].at))], 1, memory_order_relaxed);
}
// Where each cell begins: first within blocks, then the blocks, then both together.
kernel void flock_sums(uint k [[thread_index_in_threadgroup]], uint block [[threadgroup_position_in_grid]], uint lane [[thread_index_in_simdgroup]], uint group [[simdgroup_index_in_threadgroup]],
                       uint groups [[simdgroups_per_threadgroup]], constant FlockAll &a [[buffer(0)]], device uint *cells [[buffer(1)]], device uint *first [[buffer(2)]], device uint *blocks [[buffer(3)]]) {
    threadgroup uint sums[FLOCK_BLOCK / 4];
    const uint c = block * FLOCK_BLOCK + k, n = c < a.n.y ? cells[c] : 0;
    const uint before = simd_prefix_exclusive_sum(n);
    if (lane == 0) sums[group] = 0;
    const uint all = simd_sum(n);
    if (lane == 0) sums[group] = all;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint from = before;
    for (uint g = 0; g < group; g++) from += sums[g];
    if (c < a.n.y) { first[c] = from; cells[c] = 0; }
    if (k == 0) { uint sum = 0; for (uint g = 0; g < groups; g++) sum += sums[g]; blocks[block] = sum; }
}
kernel void flock_blocks(uint lane [[thread_index_in_simdgroup]], uint together [[threads_per_simdgroup]], uint group [[simdgroup_index_in_threadgroup]], constant FlockAll &a [[buffer(0)]],
                         device uint *blocks [[buffer(1)]]) {
    if (group) return;
    const uint all = (a.n.y + FLOCK_BLOCK - 1) / FLOCK_BLOCK;
    uint sum = 0;
    for (uint k = 0; k < all; k += together) {
        const uint n = k + lane < all ? blocks[k + lane] : 0, before = simd_prefix_exclusive_sum(n);
        if (k + lane < all) blocks[k + lane] = sum + before;
        sum += simd_sum(n);
    }
    if (lane == 0) blocks[all] = sum;
}
kernel void flock_firsts(uint c [[thread_position_in_grid]], constant FlockAll &a [[buffer(0)]], device const uint *blocks [[buffer(1)]], device uint *first [[buffer(2)]]) {
    if (c > a.n.y) return;
    first[c] = c == a.n.y ? blocks[(a.n.y + FLOCK_BLOCK - 1) / FLOCK_BLOCK] : first[c] + blocks[c / FLOCK_BLOCK];
}
kernel void flock_put(uint i [[thread_position_in_grid]], constant FlockAll &a [[buffer(0)]], device const Flock *flocks [[buffer(1)]], device const FlockAt *at [[buffer(2)]],
                      device const uint *slot [[buffer(3)]], device const uint *first [[buffer(4)]], device uint2 *order [[buffer(5)]]) {
    if (i >= a.n.x || slot[i] == FLOCK_NONE) return;
    device const Flock &f = flocks[a.n.z + (at[i].who >> 24)];
    order[first[flock_cell(f, flock_in(f, at[i].at))] + slot[i]] = uint2(at[i].who, i);
}
// Whoever has the lower number comes first in its cell.
kernel void flock_sort(uint j [[thread_position_in_grid]], constant FlockAll &a [[buffer(0)]], device const Flock *flocks [[buffer(1)]], device const FlockAt *at [[buffer(2)]], device const FlockGo *go [[buffer(3)]],
                       device const uint *first [[buffer(4)]], device const uint2 *order [[buffer(5)]], device FlockAt *at_next [[buffer(6)]], device FlockGo *go_next [[buffer(7)]]) {
    if (j >= first[a.n.y]) return;
    const uint2 me = order[j];
    device const Flock &f = flocks[a.n.z + (me.x >> 24)];
    const uint c = flock_cell(f, flock_in(f, at[me.y].at)), from = first[c], to = first[c + 1];
    uint rank = from;
    for (uint k = from; k < to; k++) rank += order[k].x < me.x;
    at_next[rank] = at[me.y];
    go_next[rank] = go[me.y];
}

// ---- one step
// Where the leaders pull it. Between two of them the flock gets thin, and may split.
static float3 flock_led(device const Flock &f, float3 p, thread float &far) {
    float3 sum = 0;
    float all = 1e-9, r = f.cell.z;
    const float3 flat = float3(1, f.limits.z, 1);
    for (uint k = 0; k < f.what.w; k++) {
        const float3 d = (f.leads[k].xyz - p) * flat;
        const float w = f.leads[k].w / pow(dot(d, d) + r * r, 2);
        sum += d * w; all += w;
    }
    sum /= all;
    const float l = length(sum);
    far = l / r;
    return sum / max(l, 1e-4) * (smoothstep(0.35, 1.6, far) + smoothstep(1.4, 3.0, far)) * flat;
}

// ---- the world around them, which is the one that light is worked out in (trace.metal)
// The nearest thing on that way: how far, or -1, and which way its surface looks.
static float flock_meets(World w, float3 o, float3 d, float far, thread float3 &n) {
    const Found h = follow(w, o, d, far, false, false);
    if (h.solid == 0xffffffff) return -1;
    const device Solid &s = w.solids[h.solid];
    const device TreeTriangle &t = w.triangles[h.triangle];
    n = cross(float3(t.u), float3(t.v));
    n = normalize(s.inverse[0].xyz * n.x + s.inverse[1].xyz * n.y + s.inverse[2].xyz * n.z);
    if (dot(n, d) > 0) n = -n;
    return h.t;
}
// Whoever climbs has its back to the wall's outside. That is kept as an angle around its way, 0 as it would be on the ground.
static float3 flock_right(float3 way) { const float2 q = way.xz; return dot(q, q) < 1e-10 ? float3(1, 0, 0) : normalize(float3(-q.y, 0, q.x)); }
static float3 flock_up(float3 way, float lean) {
    const float3 a = normalize(way + float3(0, 0, -1e-7)), r = flock_right(a);
    return cross(r, a) * cos(lean) + r * sin(lean);
}
static float flock_leans(float3 way, float3 up) {
    const float3 a = normalize(way + float3(0, 0, -1e-7)), r = flock_right(a);
    return atan2(dot(up, r), dot(up, cross(r, a)));
}
// One step on the ground, or on anything for those that climb: from `p` to `to`.
static void flock_walk(device const Flock &f, World w, float3 p, float3 up, bool climbs, thread float3 &to, thread float3 &way, thread half &lean) {
    const float size = f.limits.w, high = f.pace.w, dt = f.how.z;
    const float3 d = to - p;
    const float far = length(d);
    const float3 ahead = d / max(far, 1e-5);
    float3 n;
    float l = flock_meets(w, p + up * high, ahead, far + size * 0.5, n);
    if (l >= 0 && (climbs || n.y < 0.6)) {                   // a wall
        if (climbs) {
            to = p + up * high + ahead * l;
            way = length(way) * normalize(up - n * dot(up, n) + ahead * 1e-3);
            lean = flock_leans(way, n);
            return;
        }
        n = normalize(float3(n.x, 0, n.z) + 1e-5);
        to = p + ahead * max(l - size * 0.5, 0.0);
        way -= n * min(dot(way, n), 0.0) * 1.1;
    }
    l = flock_meets(w, to + up * high, -up, high * 2 + (climbs ? 0.0 : 9 * dt), n);
    if (l >= 0 && (climbs || n.y > 0.5)) {
        to += up * (high - l);
        if (climbs) { way = normalize(way - n * dot(way, n) + 1e-5) * length(way); lean = flock_leans(way, n); }
        return;
    }
    if (climbs) {                                            // over an edge: what was behind it is under its feet now
        l = flock_meets(w, to - up * high, -ahead, far + high * 2, n);
        if (l >= 0) {
            to = to - up * high - ahead * l;
            way = length(way) * normalize(-up - n * dot(-up, n) + 1e-5);
            lean = flock_leans(way, n);
        } else { to = p; way = -way; lean = flock_leans(way, up); }
        return;
    }
    if (l >= 0) { to = p; way = -way; return; }              // too steep
    if (to.y < f.limits.x) { to.y = f.limits.x; return; }
    to.y -= 9 * dt;                                          // nothing under it: it falls
}

// Crowns of trees and the like, see flock_crowns in flock.c: which way leads out of them and past them, and how much that matters, from 0 to 1.
static float3 flock_past(device const float4 *all, float3 p, float3 ahead, float sees, float size) {
    device const uint *first = (device const uint *)(all + 1);
    device const float4 *balls = all + uint(all[0].y);
    const float per = all[0].x;
    const int2 c = int2(floor((p.xz + ahead.xz * min(sees * 0.5, 0.4 / per)) * per - 0.5));
    float3 out = 0;
    for (int k = 0; k < 4; k++) {
        const uint2 q = uint2(c + int2(k & 1, k >> 1));
        const uint cell = (q.x * 73856093u ^ q.y * 19349663u) & 4095;
        for (uint i = first[cell], end = min(first[cell + 1], i + 8); i < end; i++) {
            const float4 b = balls[i];
            const float3 d = p - b.xyz;
            const float t = clamp(-dot(d, ahead), 0.0, sees), r = b.w + size;
            const float3 e = d + ahead * t;                  // where it passes the middle
            const float l = length(e);
            if (l < r) out += normalize(e + float3(0, 0.4 * b.w, 0)) * ((1 - 0.6 * t / sees) * smoothstep(r, r * 0.6, l));
        }
    }
    return out / max(length(out), 1.0);
}

// Its place in a V behind a leader, and how fast that goes. 25 make a V, with one arm longer than the other, and more of them follow behind.
static float3 flock_slot(device const Flock &f, uint n, thread float3 &its) {
    const uint group = n / 25, k = n % 25, lead = group % f.what.w, row = group / f.what.w, s = many_mix(group * 31 + f.what.y);
    const float rank = k <= 18 ? (k + 1) / 2 : k - 9, side = (k <= 18 ? k & 1 : s & 1) ? 1 : -1, space = f.how.y;
    its = (f.leads[lead].xyz - f.path[lead].xyz) * 2;
    const float3 way = normalize(its + float3(1e-6, 0, 0)), right = flock_right(way);
    const uint own = many_mix(n ^ many_mix(f.what.y));
    const float3 loose = float3(sin(f.how.w * 0.31 + many_chance(own, 1) * TURN), sin(f.how.w * 0.43 + many_chance(own, 2) * TURN), sin(f.how.w * 0.27 + many_chance(own, 3) * TURN)) * float3(0.16, 0.12, 0.2) * min(rank, 2.0f);
    const float open = 0.62 + 0.16 * many_chance(s, 4);      // no two are equally wide
    return f.leads[lead].xyz + (right * (side * rank * open + loose.x + (row & 1 ? 9.0 : 0.0) * (row & 2 ? -1 : 1)) + float3(0, loose.y + 0.05 * rank, 0) - way * (rank * 0.78 + loose.z + row * 15.0)) * space;
}

kernel void flock_move(uint n [[thread_position_in_grid]], constant uint4 &part [[buffer(0)]], device const Flock *flocks [[buffer(1)]], device const FlockAt *at [[buffer(2)]], device const FlockGo *go [[buffer(3)]],
                       device const uint *first [[buffer(4)]], device const Solid *solids [[buffer(5)]], device const TreeNode *top [[buffer(6)]], device const TreeNode *nodes [[buffer(7)]],
                       device const TreeTriangle *triangles [[buffer(8)]], device FlockAt *at_next [[buffer(9)]], device FlockGo *go_next [[buffer(10)]]) {
    const uint i = part.x + n;
    if (i >= part.y) return;
    const uint who = at[i].who;
    device const Flock &f = flocks[part.z + (who >> 24)];
    const uint s = many_mix((who & 0xffffff) ^ many_mix(f.what.y));
    const FlockGo was = go[i];
    const float3 p = at[i].at, v = float3(was.way);
    if (flock_caught(p)) { at_next[i] = at[i]; go_next[i] = was; return; }
    const float dt = f.how.z, speed = max(length(v), 1e-3), space = f.how.y;
    const float3 ahead = v / speed;
    const World w = { solids, top, nodes, triangles };
    const bool lines = f.what.z & FLOCK_LINES, walks = f.what.z & FLOCK_WALKS, climbs = f.what.z & FLOCK_CLIMBS;
    const float3 up = climbs ? flock_up(v, was.lean) : float3(0, 1, 0);

    // The neighbours, near ones more than far ones, and hardly those behind it.
    const float reach = was.reach, reach2 = reach * reach, near = space * (0.72 + 0.2 * many_chance(s, 22));
    const int3 c = flock_in(f, p);
    const uint3 bits = f.grid.yzw;
    const int wide = 1 << bits.x;
    float3 way = 0, middle = 0, apart = 0;
    float all = 0, heard = 0, loud = 0, side = 0;
    uint count = 0;
    for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) {
        const float2 low = float2(c.yz + int2(y, z)) * f.cell.x - p.yz, gap = max(max(low, -(low + f.cell.x)), 0.0);
        const float room = reach2 - dot(gap, gap);
        if (room <= 0) continue;
        const float half_row = sqrt(room);
        int x = int(floor((p.x - half_row) * f.cell.y));
        const int end = int(floor((p.x + half_row) * f.cell.y)), base = int(flock_cell(f, int3(0, c.y + y, c.z + z)));
        while (x <= end) {                                   // a row of cells lies together, except where the grid begins again
            const int a = x & (wide - 1), b = min(a + end - x, wide - 1);
            const uint to = first[base + b + 1];
            for (uint k = first[base + a]; k < to; k++) {
                const float3 d = float3(at[k].at) - p;
                const float d2 = dot(d, d);
                if (d2 >= reach2 || k == i) continue;
                const FlockGo o = go[k];
                const float l = sqrt(d2) + 1e-4;
                float much = 1 - d2 / reach2;
                much *= mix(0.25, 1.0, smoothstep(-0.9, -0.3, dot(d, ahead) / l));
                way += float3(o.way) * much; middle += d * much; all += much;
                if (l < near) { const float q = 1 - l / near; apart -= d / l * q * q; }
                if (o.calm >= f.wave.x && o.calm < f.wave.x + dt * 2.5) { heard += 1; loud += o.loud; side += o.side; }
                count++;
            }
            x += b - a + 1;
        }
    }

    float3 push = 0;
    float crowd = 1;                                         // while alarm runs through them they draw together
    FlockGo o = was;
    o.calm = min(float(was.calm) + dt, 60.0);
    const bool rested = was.calm > f.wave.y + f.wave.z;
    if (rested && heard >= 2 && loud / heard > 0.12) { o.calm = 0; o.loud = loud / heard * 0.985; o.side = side < 0 ? -1 : 1; }
    for (uint k = 0; k < 4; k++) if (rested && f.calls[k].w > 0 && distance(p, f.calls[k].xyz) < f.calls[k].w) { o.calm = 0; o.loud = 1; o.side = many_mix(uint(f.how.w * 7) + k) & 1 ? 1 : -1; }

    const float3 right = normalize(cross(ahead, up) + float3(1e-5, 0, 0));
    float sway = 0;
    if (o.calm < f.wave.y) {
        const float t = o.calm / f.wave.y;
        sway = sin(t * TURN) * smoothstep(0.0, 0.1, t) * o.loud * o.side;
        crowd = 1 - 0.5 * o.loud * sin(t * M_PI_F);
        push += right * sway * f.wave.w;
    }
    const float loose = smoothstep(0.3, 0.62, reach * 0.76 / space);      // where they are much too close nothing draws them together
    if (all > 0) {
        way /= all; middle /= all;
        const float edge = saturate(length(middle) / reach * 2.2 - 0.25);        // whoever flies at the edge sees the others on one side only
        push += (way - v) * f.rules.y + middle * (f.rules.z * loose * (1 + 3 * edge) / crowd);
    }
    push += apart * f.rules.x * crowd;

    if (lines) {
        float3 its;
        const float3 slot = flock_slot(f, who & 0xffffff, its);
        push = apart * f.rules.x + (slot - p) * 0.7 + (its - v) * 1.6 + right * sway * f.wave.w;
    } else {
        float far;
        const float3 led = flock_led(f, p, far);
        push += led * (f.rules.w * mix(0.25, 1.0, loose));
        push += ahead * (f.how.x * (1 + 0.12 * (many_chance(s, 20) * 2 - 1)) - speed);
    }

    float hurry = 1;
    for (uint k = 0; k < 16 && f.hunts[k].w > 0; k += 2) {   // away from where it will be soonest
        const float3 d = p - f.hunts[k].xyz, rel = v - f.hunts[k + 1].xyz;
        const float t = clamp(-dot(d, rel) / max(dot(rel, rel), 1e-3), 0.0, 1.0);
        const float3 e = d + rel * t;
        const float l = length(d), q = saturate(1 - l / f.hunts[k].w);
        push += (d / max(l, 1e-3) + e / max(length(e), 1e-3)) * (q * f.turns.x * 1.6);
        hurry = max(hurry, 1 + 0.6 * smoothstep(0.0, 0.5, q));
        if (q > 0.25 && rested) { o.calm = 0; o.loud = 1; o.side = dot(right, d) < 0 ? -1 : 1; }
    }

    // What is in the way: one look in every step, somewhere ahead. Whoever sees something turns along it.
    const uint look = many_mix(s + uint(f.how.w * 30 + 0.5) * 0x9e3779b9u);
    float hit = -1;
    float3 wall = 0;
    if (part.w & 1 && !climbs) {
        float3 d = ahead + (many_three(look, 3) - 0.5) * float3(0.9, walks ? 0.0 : 0.9, 0.9);
        if (walks) d.y = max(d.y, 0.0);
        d = normalize(d);
        const float sees = f.pace.z;
        hit = flock_meets(w, p + up * f.pace.w, d, sees, wall);
        if (hit >= 0 && !(walks && wall.y > 0.6)) {
            float3 along = wall - ahead * dot(wall, ahead);  // the way that leads out, seen from how it flies
            if (dot(along, along) < 0.09) along += right * (many_chance(s, 23) < 0.5 ? -0.5 : 0.5);
            // In front of a wall birds go up. So they do not all wait there for the others to make room.
            const float steep = walks ? 0.0 : 1 - smoothstep(0.3, 0.7, abs(wall.y)), q = sqrt(1 - hit / sees);
            along += up * steep * 0.9;
            push *= 1 - 0.8 * q;                             // where the others go matters less now
            push += normalize(along) * (f.turns.x * 3 * q) + wall * (f.turns.x * 2 * q * q);
        }
    }

    if (part.w >> 1 && !walks) {
        const float3 past = flock_past((device const float4 *)flocks + (part.w >> 1), p, ahead, f.pace.z, f.limits.w);
        push = push * (1 - 0.8 * length(past)) + past * (f.turns.x * 3);
    }

    const uint own = many_mix(s + uint(f.how.w * 2 + many_chance(s, 21)) * 0x9e3779b9u);
    push += (many_three(own, 1) - 0.5) * (2 * f.turns.w);
    if (!walks) {
        push.y -= v.y * f.turns.z;
        push.y += 4 * (max(f.limits.x + 2 * f.limits.w - p.y, 0.0) - max(p.y - f.limits.y + 2 * f.limits.w, 0.0)) * max(f.turns.x * 0.1, 1.0);
    }
    push -= up * (walks ? dot(push, up) : 0.0);

    // It turns much better than it gets faster or slower.
    const float most = f.turns.x * (o.calm < f.wave.y ? 1.5 : 1.0) * hurry;
    float on = clamp(dot(push, ahead), -0.5 * most, 0.5 * most);
    float3 turn = push - ahead * dot(push, ahead);
    turn *= min(1.0, most / max(length(turn), 1e-4));
    float3 next = v + (ahead * on + turn) * dt;
    const float l = length(next);
    next *= clamp(l, f.how.x * f.pace.x, f.how.x * f.pace.y * hurry) / max(l, 1e-4);
    o.reach = clamp(reach * clamp(pow(9.5 / (float(count) + 1), 1.0 / 3), 0.75, 1.3), space * 0.3, f.cell.x);

    float3 to = p + (v + next) * (0.5 * dt);
    if (walks) {
        o.lean = 0;
        if (part.w & 1) flock_walk(f, w, p, up, climbs, to, next, o.lean);
    } else {
        const float lean = atan2(dot(turn, right), 9.8 + turn.y) + sway * 0.7;
        o.lean = was.lean + clamp(lean - float(was.lean), -f.turns.y * dt, f.turns.y * dt);
        if (hit >= 0) {                                      // nobody gets into it
            const float3 d = to - p;
            const float far = length(d) + f.limits.w * 0.4, m = flock_meets(w, p, d / max(length(d), 1e-5), far, wall);
            if (m >= 0) {
                to = p + d / max(length(d), 1e-5) * max(m - f.limits.w * 0.4, 0.0) + wall * f.limits.w * 0.05;
                next -= wall * min(dot(next, wall), 0.0) * 1.2;
                next *= max(f.how.x * f.pace.x / max(length(next), 1e-3), 1.0);
            }
        }
    }
    for (uint k = 0; k < 16 && f.hunts[k].w > 0; k += 2) if (distance(to, f.hunts[k].xyz) < f.hunts[k + 1].w) { to.y = FLOCK_CAUGHT; next = 0; }
    o.way = packed_half3(half3(next));
    at_next[i] = { packed_float3(to), who };
    go_next[i] = o;
}

// They begin where they would be if they had flown behind their leaders for a while: long, thick here and thin there.
kernel void flock_begin(uint n [[thread_position_in_grid]], constant uint4 &from [[buffer(0)]], device const Flock *flocks [[buffer(1)]], device const Solid *solids [[buffer(2)]], device const TreeNode *top [[buffer(3)]],
                        device const TreeNode *nodes [[buffer(4)]], device const TreeTriangle *triangles [[buffer(5)]], device FlockAt *at [[buffer(6)]], device FlockGo *go [[buffer(7)]]) {
    if (n >= (from.z & 0x7fffffff)) return;                  // from: the first in the list, which flock, how many and above that whether there is a world, the first of this step's flocks
    device const Flock &f = flocks[from.w + from.y];
    const uint s = many_mix(n ^ many_mix(f.what.y));
    float pick = many_chance(s, 5), all = 0;
    for (uint k = 0; k < f.what.w; k++) all += f.leads[k].w;
    uint lead = 0;
    for (pick *= all; lead + 1 < f.what.w && pick > f.leads[lead].w; lead++) pick -= f.leads[lead].w;
    const float3 here = f.leads[lead].xyz, along = here - f.path[lead].xyz;
    const float back = many_chance(s, 6) * 1.5 - 0.35, r = f.cell.z;
    const float a = many_chance(many_mix(f.what.y), 3) * TURN;
    const float3 way = normalize(along + float3(cos(a), 0, sin(a)) * 0.01 * r);
    float3 off = many_ball(s) * r * (0.8 - 0.42 * abs(back - 0.4)) / float3(1, f.limits.z, 1);
    off += sin(off.zxy * (2.6 / r) + float3(0, 2, 4) + a) * float3(0.35, 0.2, 0.35) * r;
    float3 p = here - along * back + off, v = f.how.x * normalize(way + (many_three(s, 6) - 0.5) * 0.2);
    float lean = 0;
    if (f.what.z & FLOCK_LINES) p = flock_slot(f, n, v);
    if (f.what.z & FLOCK_WALKS) {
        const World w = { solids, top, nodes, triangles };
        float3 up = float3(0, 1, 0), q = f.home.xyz;
        const bool climbs = f.what.z & FLOCK_CLIMBS;
        for (uint k = 0; k < 6 && from.z >> 31; k++) {       // onto what is nearest that way
            const uint t = many_mix(s + k * 977);
            const float3 o = f.home.xyz + (climbs ? many_ball(t) * f.home.w * 0.7 : many_disc(t) * f.home.w * 0.8 + float3(0, f.home.w, 0));
            const float3 d = climbs ? normalize(many_three(t, 9) - 0.5) : float3(0, -1, 0);
            float3 normal;
            const float l = flock_meets(w, o, d, f.home.w * (climbs ? 0.8 : 3.0), normal);
            if (l < 0 || (!climbs && normal.y < 0.6)) continue;
            q = o + d * l; up = climbs ? normal : up;
            break;
        }
        p = q;
        v = many_three(s, 8) - 0.5;
        v = normalize(v - up * dot(v, up) + 1e-4) * f.how.x * f.pace.x;
        lean = flock_leans(v, up);
    }
    at[from.x + n] = { packed_float3(p), n | from.y << 24 };
    go[from.x + n] = { packed_half3(half3(v)), half(lean), half(f.how.y * 1.4), 60, 0, 1 };
}

// ---- where everybody is in this picture
struct FlockShow { float4 u; uint4 slot[64]; };              // u: how far between the two steps, seconds of a step, how many. slot: per flock the first of its places, and 1 / (2 * speed) as a float; 0xffffffff is not shown
static uint flock_pack(float3 way, float lean, float per) { // direction, 10 bits each way; speed from 0 to 1, 6 bits; lean from 0 to 1, 6 bits
    const float3 d = normalize(way + float3(0, 0, -1e-6));
    float2 e = d.xz / (abs(d.x) + abs(d.y) + abs(d.z));
    if (d.y < 0) e = (1 - abs(e.yx)) * select(float2(-1), float2(1), e >= 0);
    const uint2 q = uint2(round((e * 0.5 + 0.5) * 1023));
    return q.x | q.y << 10 | uint(clamp(round(length(way) * per * 63), 1.0, 63.0)) << 20 | uint(round(saturate(lean) * 63)) << 26;
}
// What the game asks: how many there are, where their middle is, and what goes on around the player. Whole numbers, so that the sums do not depend on who
// comes first. Those that compute together add up among themselves before they touch the common sums.
// u: how many there are in the list, 1 to only empty the sums. you: the player, and metres that are near, 0 without a player. at: around what a flock lives, and units in a metre; so many
// units at most for each of them, so that the sum has room
struct FlockAsk { uint4 u; float4 you; struct { float4 at, most; } of[64]; };
constant uint FLOCK_TOLD = 8;                               // as in flock.c: how many, x, y, z, how many near the player, how many startled, the nearest one in centimetres, nothing
kernel void flock_tell(uint i [[thread_position_in_grid]], constant FlockAsk &w [[buffer(0)]], device const FlockAt *at [[buffer(1)]], device const FlockGo *go [[buffer(2)]], device atomic_int *told [[buffer(3)]]) {
    if (w.u.y) { if (i < 64 * FLOCK_TOLD) atomic_store_explicit(&told[i], i % FLOCK_TOLD == 6 ? INT_MAX : 0, memory_order_relaxed); return; }
    const uint who = i < w.u.x ? at[i].who : FLOCK_NONE;
    const uint k = who == FLOCK_NONE || flock_caught(at[i].at) ? 64 : who >> 24;
    int3 way = 0;
    int near = 0, loud = 0, far = INT_MAX;
    if (k < 64) {
        const float3 p = at[i].at;
        const float d = distance(p, w.you.xyz), most = w.of[k].most.x;
        way = int3(clamp(round((p - w.of[k].at.xyz) * w.of[k].at.w), -most, most));
        if (w.you.w > 0) { near = d < w.you.w; far = int(min(d * 100, 2e9)); }
        loud = go[i].calm < 1;
    }
    for (bool left = k < 64; simd_any(left); ) {
        const uint first = simd_min(left ? k : 64);
        const bool mine = left && k == first;
        const int n = simd_sum(int(mine)), close = simd_sum(mine ? near : 0), startled = simd_sum(mine ? loud : 0), nearest = simd_min(mine ? far : INT_MAX);
        const int3 sum = int3(simd_sum(mine ? way.x : 0), simd_sum(mine ? way.y : 0), simd_sum(mine ? way.z : 0));
        if (simd_is_first()) {
            device atomic_int *to = told + first * FLOCK_TOLD;
            atomic_fetch_add_explicit(to, n, memory_order_relaxed);
            for (int d = 0; d < 3; d++) atomic_fetch_add_explicit(to + 1 + d, sum[d], memory_order_relaxed);
            if (close) atomic_fetch_add_explicit(to + 4, close, memory_order_relaxed);
            if (startled) atomic_fetch_add_explicit(to + 5, startled, memory_order_relaxed);
            if (nearest != INT_MAX) atomic_fetch_min_explicit(to + 6, nearest, memory_order_relaxed);
        }
        left = left && !mine;
    }
}

kernel void flock_show(uint i [[thread_position_in_grid]], constant FlockShow &w [[buffer(0)]], device const FlockAt *at [[buffer(1)]], device const FlockGo *go [[buffer(2)]],
                       device const FlockAt *at_next [[buffer(3)]], device const FlockGo *go_next [[buffer(4)]], device ManyChaser *places [[buffer(5)]]) {
    if (i >= uint(w.u.z)) return;
    const uint who = at[i].who;
    const uint4 slot = w.slot[who >> 24];
    if (slot.x == FLOCK_NONE) return;
    if (flock_caught(at_next[i].at)) { places[slot.x + (who & 0xffffff)] = { at_next[i].at, 0 }; return; }
    const float u = w.u.x, dt = w.u.y, u2 = u * u, u3 = u2 * u;
    const float3 a = at[i].at, b = at_next[i].at, va = float3(go[i].way) * dt, vb = float3(go_next[i].way) * dt;
    const float3 p = a * (2 * u3 - 3 * u2 + 1) + va * (u3 - 2 * u2 + u) + b * (3 * u2 - 2 * u3) + vb * (u3 - u2);
    const float3 way = ((a - b) * (6 * u2 - 6 * u) + va * (3 * u2 - 4 * u + 1) + vb * (3 * u2 - 2 * u)) / dt;
    const float per = as_type<float>(slot.y);
    uint packed;
    if (slot.z) {                                            // those that climb: how they stand is worked out for the way as it is packed
        const float3 up = flock_up(float3(go[i].way), go[i].lean) * (1 - u) + flock_up(float3(go_next[i].way), go_next[i].lean) * u, still = mix(float3(go[i].way), float3(go_next[i].way), u);
        packed = flock_pack(dot(way, way) < 1e-8 ? still : way, 0, per) & 0x3ffffff;
        packed |= (uint(round(flock_leans(flock_way(packed, 1), up) / TURN * 64 + 32)) & 63) << 26;
    } else packed = flock_pack(way, mix(float(go[i].lean), float(go_next[i].lean), u) / M_PI_F + 0.5, per);
    places[slot.x + (who & 0xffffff)] = { packed_float3(p), packed };
}

// ---- how they are turned, and how they move their wings
static float3 flock_way(uint way, float speed) {
    const float2 e = float2(way & 1023, way >> 10 & 1023) / 1023 * 2 - 1;
    float3 d = float3(e.x, 1 - abs(e.x) - abs(e.y), e.y);
    if (d.y < 0) d.xz = (1 - abs(e.yx)) * select(float2(-1), float2(1), e >= 0);
    return normalize(d) * (float(way >> 20 & 63) / 63 * 2 * speed);
}
static float flock_lean(uint way) { return float(way >> 26) / 63; }
static float4 flock_turn(device const ManySwarm &m, float3 way, float lean) {   // models look along -z
    const bool climbs = uint(m.more[2].x) & 16;              // see `moves` in flock.blood
    const float yaw = atan2(-way.x, -way.z), pitch = atan2(way.y, length(way.xz)) * (climbs ? 1.0 : 0.8), roll = climbs ? (lean * 63 / 64 - 0.5) * TURN : (lean - 0.5) * M_PI_F;
    const float4 h = float4(sin(yaw * 0.5), cos(yaw * 0.5), sin(pitch * 0.5), cos(pitch * 0.5));
    return many_after(float4(h.y * h.z, h.w * h.x, -h.x * h.z, h.y * h.w), float4(0, 0, -sin(roll * 0.5), cos(roll * 0.5)));
}

// The model stands on its feet, which are lower than its middle.
static float3 flock_foot(device const ManySwarm &m, float3 way, float lean) {
    const uint moves = uint(m.more[2].x);
    if (!(moves & 32)) return 0;
    return (moves & 16 ? flock_up(way, (lean * 63 / 64 - 0.5) * TURN) : float3(0, 1, 0)) * m.foot.x;
}

// `at` and `normal`: of the model, before it is turned. The numbers of the kind are in m.more[2], see flock.blood.
static void flock_bend(device const ManySwarm &m, uint who, float4 turn, thread float3 &at, thread float3 &normal) {
    const float4 k = m.more[2];
    if (uint(k.x) & 8) return;
    const uint s = many_seed(who >> 8, m.what.y);
    const float t = m.how.x, phase = fract(t * k.y * (0.9 + 0.2 * many_chance(s, 30)) + many_chance(s, 31)) * TURN;
    if (uint(k.x) & 1) {                                     // a wave that runs from the head to the tail and gets larger on its way. In between they glide
        const float beats = mix(1.0, smoothstep(-0.7, 0.1, sin(t * (1.7 + many_chance(s, 32)) + many_chance(s, 33) * TURN)), k.w);
        const float z = at.z + 0.5, size = 0.08 + z * z, here = phase - z * 4.2;
        const float off = k.z * beats * size * sin(here), slope = k.z * beats * (2 * z * sin(here) - 4.2 * size * cos(here));
        at.x += off;
        normal = normalize(float3(normal.x, normal.y, normal.z - normal.x * slope));
        return;
    }
    if (uint(k.x) & 2) {                                     // stiff wings, as butterflies and bees have. Between some beats they stay open for a moment
        const float hold = smoothstep(k.w * 2 - 1.1, k.w * 2 - 0.7, sin(t * (3.1 + many_chance(s, 32) * 2) + many_chance(s, 33) * TURN)), a = 0.22 + k.z * hold * sin(phase);
        const float side = sign(at.x), w = max(abs(at.x) - 0.02, 0.0), up = w > 0 && abs(normal.y) > 0.8 ? 1 : 0;
        if (up > 0) {
            const float n = normal.x * side;
            normal = float3((n * cos(a) - normal.y * sin(a)) * side, n * sin(a) + normal.y * cos(a), normal.z);
            at = float3((0.02 + w * cos(a)) * side, at.y + w * sin(a), at.z);
        }
        at.y -= 0.12 * k.z * hold * sin(phase) * k.w;        // the body goes down while the wings go up
        return;
    }
    const float3 ahead = many_spin(turn, float3(0, 0, -1));
    // Whoever climbs beats its wings, whoever sinks glides. In between it takes turns.
    const float bout = sin(t * (2.2 + many_chance(s, 32)) + many_chance(s, 33) * TURN), beats = smoothstep(k.w * 2 - 1.2, k.w * 2 - 0.6, bout + ahead.y * 5);
    const float a = k.z * beats, up = 0.1 + 0.1 * (1 - beats);
    const float side = sign(at.x), w = max(abs(at.x) - 0.035, 0.0);
    if (w > 0) {
        const float arm = min(w, 0.175), hand = max(w - 0.175, 0.0);
        const float one = up + a * sin(phase), two = one * 0.6 + a * 1.15 * sin(phase - 0.9) - 0.12;
        const float fold = 1 - 0.3 * beats * max(cos(phase), 0.0);                 // going up it pulls the wing in
        const float x = 0.035 + arm * cos(one) + hand * fold * cos(two), y = at.y + arm * sin(one) + hand * fold * sin(two);
        const float bent = hand > 0 ? two : one;
        const float n = normal.x * side;
        normal = float3((n * cos(bent) - normal.y * sin(bent)) * side, n * sin(bent) + normal.y * cos(bent), normal.z);
        at = float3(x * side, y, at.z + hand * (1 - fold) * 0.5);
    }
    at.y -= 0.035 * a * sin(phase);
}
