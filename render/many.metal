// ---------------------------------------------------------------- very many things at once
// A swarm is a few numbers. Where each of its members is, how large, how turned and in which colour, all follows from them, the member's
// number and the time, so nothing is kept and the same moment always looks the same. Each picture goes through all members once
// (many_look), keeps those that somebody sees, and sorts them by who sees them in which form (many_sums, many_args, many_order).
// A member smaller than a few pixels is one dot, a bigger one a form of its model with as few triangles as nobody notices.

struct ManySwarm {        // as in many.blood
    float4 place;         // what they are around, and how far
    float4 moved;         // how far the place moved since the last picture, and the seconds since then
    float4 how;           // seconds since the start, metres per second, size, how much that differs
    float4 color;         // the two colours they are mixed from; metallic, roughness
    float4 other;
    float4 plain;         // the colour of the whole model as one; glow
    float4 ball;          // around the model
    float4 foot;          // how far it reaches down; how many leaves light meets from the middle of its crown to the edge; 1 when a film is made of it; wind
    float4 player;        // its middle, and how wide it is around that
    float4 last_player;   // half its height
    uint4 what;           // members, seed, how they move, flags
    uint4 lists;          // the views that may see some, first group of threads, tag, first place in what is kept
    float errors[8];      // how far each form is from the model, in metres
    uint first[32];       // for every view the first of eight lists, one per form
    float4 area;          // how much of the view the model covers, looked at along x, y and z
    float4 land;          // the corner of its piece of ground, x and z, and squares per metre
    uint4 land_in;        // its first number in `land`, and how many squares wide it is: 0 is none
    uint4 keep;           // 1 when something is known about its members from before (`lists.w`, many_step); its place in `touched`; how often it began again
    float4 tick;          // seconds since the last step of many_step
    uint4 planted;        // with MANY_PLANTED: its first one of all members at given places, and the highest number of its own
    uint4 crown;          // with leaves: its place in `cells` and 1, which crown of this picture it is; from how many pixels on it is a card, as float, or 0
    float4 more[3];       // the last one is flock's
};
// lens: pixels per metre at 1 m; pixels an error may have; how large a square may get, and a disc. how: sides that count; 1 when `many_lit` knows this view, 2 when it will after this picture, and its number there
// eye: where it looks from and 1, or the way back to the sun and 0
struct ManyView { float4x4 clip; float4 sides[6]; float4 lens; uint4 how; float4 eye; };
struct ManyBack { float4x4 back; float4 size; uint4 how; };  // from the clip space of the last depth to the world; its pixels. how: views of the sun, which pixels are looked at
// leaves: room for crowns and for batches, crowns in this picture, lists of leaves. fine: how large a leaf should be at least, in pixels and in those of a shadow; how thick a twig; from which size on a leaf has its finest shape
struct ManyAll { uint4 most; uint4 size; uint4 leaves; float4 fine; };      // room for members seen and for entries, swarms, lists. size: of the picture, arguments, flags: 1 when the last depth is there, 2 when it must come out the same each time
struct ManySeen { packed_float3 place; uint who; packed_half3 moved; half size; packed_short4 turn; };    // who: member, times 512 plus the swarm
struct ManyChaser { packed_float3 at; uint way; };         // way: metres per second along x, y and z, ten bits each, as shares of twice the swarm's speed
struct ManyPlanted { packed_float3 place; packed_ushort2 rise; uint who; };     // rise: from -4 to 4, and with MANY_ALONE its turn and its size. who: its number, or its tag, and above that how much of its size it has
struct ManyStep { uint4 what; float4 last; };               // which swarm, steps, 1 to begin again, members. last: where the player was, and the seconds since
struct ManyList { uint count, first, next, unused; };
struct ManyArg { uint indices, copies, first; int offset; uint first_copy, list, more[2]; };
enum { MANY_STILL, MANY_DRIFT, MANY_FLOCK, MANY_CHASE, MANY_FLEE, MANY_ORBIT, MANY_FALL, MANY_GIVEN };
enum { MANY_GROUND = 1, MANY_ROUND = 2, MANY_GRASS = 4, MANY_COLLECT = 8, MANY_COUNT = 16, MANY_PLANTED = 32, MANY_SWAYS = 64, MANY_ALONE = 128, MANY_BARK = 256, MANY_FOLK = 512 };     // MANY_ALONE: each one is an entity of its own, nothing about it is chance. MANY_BARK: only its leaves are tinted
enum { MANY_DOTS = 0, MANY_OTHERS = 1, MANY_ENTRIES = 2, MANY_SHORT = 3, MANY_NEXT = 4, MANY_CROWNS = 8 };     // places in the counters
constant uint MANY_SQUARE = 8, MANY_DISC = 9;               // besides forms 0 to 7
constant uint MANY_CARD = 7;                                // the form of a plant that is a flat picture, see many_cards.metal
constant float MANY_CARD_ALSO = 1.3;                        // up to so much larger the plant and its picture are both there
constant uint MANY_LISTS = 64;                              // the first ones hold dots: two for each view
constant uint MANY_ORDERED = 1u << 28, MANY_BLOCK = 512;    // from this number on dots of the camera are places in `order`. So many entries are sorted by one group of threads

static uint many_mix(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ x >> 16; }
// Number `n` of the numbers that belong to a member, from 0 up to 1. As `Chance` in many.blood.
static float many_chance(uint s, uint n) { return float(many_mix(s + n * 0x9e3779b9u) >> 8) * 0x1p-24; }
static float3 many_three(uint s, uint n) { return float3(many_chance(s, n), many_chance(s, n + 1), many_chance(s, n + 2)); }
constant float TURN = 2 * M_PI_F;

static float3 many_disc(uint s) { float a = many_chance(s, 0) * TURN; return float3(cos(a), 0, sin(a)) * sqrt(many_chance(s, 1)); }
static float3 many_ball(uint s) {
    float a = many_chance(s, 0) * TURN, y = many_chance(s, 2) * 2 - 1, r = sqrt(1 - y * y);
    return float3(cos(a) * r, y, sin(a) * r) * pow(many_chance(s, 1), 1.0 / 3);
}
// A way that never repeats and stays within 1 m: two waves per axis. `w`: about its speed.
static float3 many_wave(uint s, uint n, float t, float w, thread float3 &way) {
    float3 f = w * (0.7 + 0.6 * many_three(s, n)), g = f * 1.73;
    float3 a = fract(f * t / TURN + many_three(s, n + 3)) * TURN, b = fract(g * t / TURN + many_three(s, n + 6)) * TURN;
    way = 0.65 * f * cos(a) + 0.35 * g * cos(b);
    return 0.65 * sin(a) + 0.35 * sin(b);
}

static float3 flock_way(uint way, float speed);              // flock.metal
static float flock_lean(uint way);
static float4 flock_turn(device const ManySwarm &m, float3 way, float lean);
static float3 flock_foot(device const ManySwarm &m, float3 way, float lean);
struct ManyOne { float3 place, way; float2 rise; float size; uint s; bool jumped; float lean, tip; float4 turn; };    // turn: of a piece of an effect. rise: of the ground there. lean: into its turn, for flocks, and the turn itself of one that stands alone

// ---- the ground
// Seen from straight above, once for what one meets first and once from just above the swarm's own height, so that a crowd in a room stands
// on its floor and not on the roof. Only done again when something of it moved.
fragment float fs_land(Thin i [[stage_in]]) { return i.normal.y >= 0 ? 1 + i.at.z : -1 - i.at.z; }     // 0 is nothing; below 0 one looks at the underside of something, from within it

struct ManyLand { float4 high; uint4 what; };               // high: where the two views begin, and where both end. what: first number, squares each way
constant float MANY_NOWHERE = -1e9;
kernel void many_land(uint2 at [[thread_position_in_grid]], constant ManyLand &l [[buffer(0)]], device float *land [[buffer(1)]], texture2d<float> top [[texture(0)]], texture2d<float> own [[texture(1)]]) {
    if (any(at >= l.what.y)) return;
    const float a = top.read(at).r, b = own.read(at).r;
    const float high = a == 0 ? MANY_NOWHERE : mix(l.high.x, l.high.z, abs(a) - 1);
    // The lowest bit says that at the swarm's own height one is inside of something, and this is its top.
    land[l.what.x + at.y * l.what.y + at.x] = b > 0 ? as_type<float>(as_type<uint>(mix(l.high.y, l.high.z, b - 1)) & ~1u)
        : as_type<float>(b < 0 ? as_type<uint>(high) | 1 : as_type<uint>(high) & ~1u);
}
// How high the ground is there, MANY_NOWHERE when there is none, and how much it rises along x and z.
static float many_ground(device const ManySwarm &m, device const float *land, float2 at, thread float2 &rise, thread bool &inside) {
    rise = 0; inside = false;
    const int n = m.land_in.y;
    const float2 q = (at - m.land.xy) * m.land.z - 0.5;
    const int2 c = int2(floor(q));
    if (any(c < 0) || any(c >= n - 1)) return MANY_NOWHERE;
    device const float *l = land + m.land_in.x + c.y * n + c.x;
    const float4 h = float4(l[0], l[1], l[n], l[n + 1]);
    const float2 f = q - float2(c);
    const uint nearest = uint(f.x >= 0.5) + 2 * uint(f.y >= 0.5);
    inside = as_type<uint>(h[nearest]) & 1;
    // Between a table and the floor there is no slope.
    const float low = min(min(h.x, h.y), min(h.z, h.w)), high = max(max(h.x, h.y), max(h.z, h.w));
    if ((high - low) * m.land.z > 2.5) return h[nearest];
    rise = float2(mix(h.y - h.x, h.w - h.z, f.y), mix(h.z - h.x, h.w - h.y, f.x)) * m.land.z;
    return mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y);
}

static float3 many_begin(device const ManySwarm &m, uint s) { return (m.what.w & MANY_GROUND ? many_disc(s) : many_ball(s)) * m.place.w; }
// `way`: metres per second, none more than twice the swarm's speed. As `ManyChaser.way`.
static uint many_pack_way(device const ManySwarm &m, float3 way) {
    const int3 q = int3(round(clamp(way / max(2 * m.how.y, 1e-4), -1.0, 1.0) * 511));
    return (uint(q.x) & 1023) | (uint(q.y) & 1023) << 10 | (uint(q.z) & 1023) << 20;
}
static float3 many_way(device const ManySwarm &m, uint way) { return float3(int3(way << 22, way << 12, way << 2) >> 22) / 511 * 2 * m.how.y; }

// How far above the ground the middle of one is that lies there.
static float many_lies(device const ManySwarm &m) { return max(m.foot.x, 0.0); }

static uint many_seed(uint i, uint seed) { return many_mix(i ^ many_mix(seed)); }

// What the id picture holds where a member shows.
static uint many_tag(device const ManySwarm *swarms, uint who) { device const ManySwarm &m = swarms[who & 511]; return m.what.w & MANY_FOLK ? 0 : m.what.w & MANY_ALONE ? who >> 9 : m.lists.z; }

// Grass is higher here, lower there, but nowhere so low that one looks through it onto the ground.
static float many_higher(float2 q) { return 1.04 + 0.16 * sin(q.x * 0.37 + 1.3 * sin(q.y * 0.21)) + 0.16 * sin(q.y * 0.43 + 1.7 * sin(q.x * 0.17)); }

// One that stands where the processor put it (stage/sown.blood). `i` becomes its number.
static ManyOne many_planted(device const ManySwarm &m, device const ManyPlanted *planted, thread uint &i) {
    const uint at = i;
    const ManyPlanted p = planted[m.planted.x + at];
    ManyOne o;
    o.tip = 0;
    i = p.who & 0xffffff;
    o.s = many_seed(i, m.what.y);
    o.way = 0; o.jumped = false; o.lean = 0;
    o.place = m.place.xyz + float3(p.place);
    if (m.what.w & MANY_ALONE) {
        o.rise = 0;
        o.lean = float(p.rise[0]) / 65536 * TURN;
        o.size = exp2(float(p.rise[1]) / 4096 - 8);
        // The lowest four bits of its size are the finest ones of how far it is tipped over, as a tree that falls. Turned round, so that one that stands has all of them.
        if (!(m.what.w & MANY_FOLK)) o.tip = float((255 - (p.who >> 24)) * 16 + 15 - (p.rise[1] & 15)) / 4095 * (M_PI_F * 2 / 3);
        // Behind the places of a crowd come those of the picture before, see crowd.c.
        if (m.what.w & MANY_FOLK) { o.way = float3(p.place) - float3(planted[m.planted.x + m.what.x + at].place); o.size = p.rise[1] ? o.size : 0; }
        return o;
    }
    o.rise = float2(ushort2(p.rise)) / 8191 - 4;
    o.size = m.how.z * (1 + m.how.w * (many_chance(o.s, 3) * 2 - 1)) * float(p.who >> 24) / 255;
    if (m.what.w & MANY_GRASS) o.size *= many_higher(o.place.xz);
    return o;
}

// One piece of an effect, as dust_pieces in dust.metal packs it: its place from that of the effect, its way, how it is turned, and how much of its size it has.
static float3 many_piece(uint4 u, thread ManyOne &o) {
    o.way = float3(int3(u.z << 22, u.z << 12, u.z << 2) >> 22) / 511 * 50;
    const uint big = u.w & 3;
    const float3 s = (float3((u.w >> 2 & 255) | (u.y >> 31) << 8, (u.w >> 10 & 255) | (u.z >> 30 & 1) << 8, (u.w >> 18 & 255) | (u.z >> 31) << 8) / 511 * 2 - 1) / M_SQRT2_F;
    o.turn[(big + 1) & 3] = s.x; o.turn[(big + 2) & 3] = s.y; o.turn[(big + 3) & 3] = s.z;
    o.turn[big] = sqrt(max(1 - dot(s, s), 0.0));
    o.size *= float(u.w >> 26) / 63;
    return float3(u.x & 2097151, u.x >> 21 | (u.y & 1023) << 11, u.y >> 10 & 2097151) / 4096 - 256;
}

static ManyOne many_one(device const ManySwarm &m, device const float *land, device const ManyChaser *chase, uint i) {
    ManyOne o;
    const uint s = many_seed(i, m.what.y);
    const float t = m.how.x, v = m.how.y, around = m.place.w;
    const bool ground = m.what.w & MANY_GROUND;
    o.s = s; o.way = 0; o.rise = 0; o.jumped = false; o.lean = 0; o.tip = 0;
    o.size = m.how.z * (1 + m.how.w * (many_chance(s, 3) * 2 - 1));
    float3 p = 0;
    switch (m.what.z) {
    case MANY_FLOCK: {
        const uint per = clamp(m.what.x / 12, 24u, 240u);
        const uint flock = many_seed(i / per, m.what.y ^ 0x5bd1e995u);
        const float far = around * 0.6, wide = min(pow(float(per), 1.0 / 3) * max(o.size * 2.2, 0.25), around * 0.3);
        float3 off = many_ball(s) * float3(1, ground ? 0 : 0.5, 1), own, lead;
        // Those behind fly where the first ones were a moment ago.
        p = many_wave(flock, 0, t - many_chance(s, 4) * wide * 1.5 / max(v, 0.01), v / far, lead) * far * float3(1, ground ? 0 : 0.5, 1);
        float3 swing = many_wave(s, 8, t, v * 0.35 / wide, own) * wide * 0.4;
        p += off * wide + swing;
        o.way = lead * far * float3(1, 0.5, 1) + own * wide * 0.4;
        break;
    }
    case MANY_ORBIT: {
        const float r = around * sqrt(mix(0.05, 1.0, many_chance(s, 1))), a = fract(many_chance(s, 0) + t * v / (r * TURN)) * TURN;
        const float3 h = many_three(s, 4);
        const float tilt = ground ? 0 : (h.x + h.y - 1) * 0.12;
        p = float3(cos(a), tilt * sin(a + h.z * TURN), sin(a)) * r;
        o.way = float3(-sin(a), tilt * cos(a + h.z * TURN), cos(a)) * v;
        break;
    }
    case MANY_FALL: {
        const float down = v * (0.7 + 0.6 * many_chance(s, 4)), high = 2 * around, u = fract(many_chance(s, 2) + t * down / high);
        const float2 w = 0.6 + 1.2 * float2(many_chance(s, 5), many_chance(s, 6));
        const float sway = min(v * 0.25, 0.5);
        p = many_disc(s) * around;
        // It comes to rest on the ground, and lies there until it begins again at the top.
        float2 rise; bool in;
        const float low = m.land_in.y ? many_ground(m, land, m.place.xz + p.xz, rise, in) + many_lies(m) * o.size - m.place.y : MANY_NOWHERE;
        const float lies = max(u * high - (around - low), 0.0);
        const float2 a = fract(w * (t - lies / max(down, 1e-3)) / TURN + float2(many_chance(s, 7), many_chance(s, 8))) * TURN;
        p += float3(sin(a.x) * sway, max(around - u * high, low), sin(a.y) * sway);
        o.way = lies > 0 ? 0 : float3(cos(a.x) * w.x * sway, -down, cos(a.y) * w.y * sway);
        o.size *= smoothstep(1.0, 0.97, u);
        o.jumped = u * high < down * m.moved.w;              // up again since the last picture
        break;
    }
    case MANY_GIVEN:                                         // where flock.c brought it, see many_given in many.h, or dust.c
        if (uint(m.more[2].x) & 64) {
            if (m.keep.x) p = many_piece(((device const uint4 *)chase)[m.lists.w + i], o); else o.size = 0;
            break;
        }
        p = many_begin(m, s);
        if (m.keep.x) {
            const ManyChaser c = chase[m.lists.w + i];
            o.way = flock_way(c.way, m.how.y); o.lean = flock_lean(c.way);
            p = float3(c.at) + flock_foot(m, o.way, o.lean) * o.size - m.place.xyz;
        }
        break;
    case MANY_CHASE:                                         // where many_step brought it
        p = many_begin(m, s);
        if (m.keep.x) {
            const ManyChaser c = chase[m.lists.w + i];
            o.way = many_way(m, c.way);
            p = float3(c.at) + o.way * m.tick.x - m.place.xyz;
        }
        break;
    case MANY_STILL:
        p = (ground ? many_disc(s) : many_ball(s)) * around;
        if (m.what.w & MANY_GRASS) {                         // higher here, lower there
            o.size *= many_higher(m.place.xz + p.xz);
        }
        break;
    default: {                                               // drift, and what flees starts from there too
        const float far = min(around * 0.3, v * 2.5 + 0.01);
        p = (ground ? many_disc(s) : many_ball(s)) * (around - far) + many_wave(s, 8, t, v / far, o.way) * far;
        o.way *= far;
    }
    }
    if (ground) p.y = o.way.y = 0;
    o.place = m.place.xyz + p;
    if (m.what.z == MANY_FLEE && m.player.w > 0) {
        const float wide = 2 + v;
        float3 a = o.place - m.player.xyz, b = o.place - m.last_player.xyz;
        if (ground) a.y = b.y = 0;
        const float la = length(a), lb = length(b);
        const float3 was = o.place + (lb < wide ? b / max(lb, 1e-3) * (wide - lb) * 0.75 : 0);
        o.place += la < wide ? a / max(la, 1e-3) * (wide - la) * 0.75 : 0;
        o.way += (o.place - was) / max(m.moved.w, 1e-3);
    }
    if (m.land_in.y && m.what.z != MANY_FALL && m.what.z != MANY_GIVEN) {
        float2 rise; bool inside;
        const float high = many_ground(m, land, o.place.xz, rise, inside), low = high + many_lies(m) * o.size;
        if (ground) {
            // What runs does not run up walls: it is gone while it is inside of something.
            if (high <= MANY_NOWHERE * 0.5 || (inside && m.what.z != MANY_STILL)) o.size = 0;
            o.place.y = high;
            o.way.y = dot(rise, o.way.xz);
            o.rise = rise;
            if (m.what.z == MANY_STILL) {                    // nothing grows on a cliff
                const float steep = length(rise);
                if (m.what.w & MANY_GRASS) o.size *= smoothstep(1.5, 0.9, steep); else if (steep > 1.5) o.size = 0;
                o.place.y -= min(steep, 1.0) * m.ball.w * o.size * 0.06;
            }
        } else if (o.place.y < low) {                        // what flies turns back up before it
            if (inside) o.size = 0;
            o.place.y = 2 * low - o.place.y;
            o.way.y = 2 * dot(rise, o.way.xz) - o.way.y;
        }
    }
    if (ground) o.place.y += m.foot.x * o.size;
    return o;
}

// How it is turned, as a quaternion.
static float4 many_after(float4 a, float4 b) { return float4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
static float3 many_spin(float4 q, float3 v) { return v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
static float4 many_turn(device const ManySwarm &m, ManyOne o) {
    const bool ground = m.what.w & MANY_GROUND;
    if (m.what.w & MANY_ROUND) return float4(0, 0, 0, 1);
    if (m.what.z == MANY_GIVEN) return uint(m.more[2].x) & 64 ? o.turn : flock_turn(m, o.way, o.lean);
    float yaw = m.what.w & MANY_ALONE ? o.lean : many_chance(o.s, 11) * TURN, pitch = m.what.w & MANY_ALONE ? -o.tip : 0;
    if (!ground && (m.what.z == MANY_STILL || m.what.z == MANY_FALL || m.what.z == MANY_ORBIT)) {      // stones, leaves: any way up, and tumbling
        const float3 h = many_three(o.s, 11), a = float3(h.x, h.y, 0) * TURN;
        const float4 any = float4(sin(a.x) * sqrt(1 - h.z), cos(a.x) * sqrt(1 - h.z), sin(a.y) * sqrt(h.z), cos(a.y) * sqrt(h.z));
        if (m.what.z == MANY_STILL) return any;
        const float turn = fract(m.how.x * (0.05 + 0.25 * many_chance(o.s, 14))) * M_PI_F * 2;
        return many_after(any, float4(0, sin(turn * 0.5), 0, cos(turn * 0.5)));
    }
    if (m.what.z != MANY_STILL) {                            // along its way, as models look along -z
        if (m.what.z == MANY_CHASE && m.player.w > 0) o.way += 0.3 * m.how.y * normalize(m.player.xyz - o.place + 1e-4);      // those that arrived look at the player
        yaw = atan2(-o.way.x, -o.way.z);
        pitch = atan2(o.way.y, length(o.way.xz)) * 0.7;
    }
    if (m.what.w & (MANY_GRASS | MANY_PLANTED) && pitch == 0) {            // it stands across the slope
        const float3 n = normalize(float3(-o.rise.x, 1, -o.rise.y));
        return many_after(normalize(float4(n.z, 0, -n.x, 1 + n.y)), float4(0, sin(yaw * 0.5), 0, cos(yaw * 0.5)));
    }
    const float4 h = float4(sin(yaw * 0.5), cos(yaw * 0.5), sin(pitch * 0.5), cos(pitch * 0.5));
    return float4(h.y * h.z, h.w * h.x, -h.x * h.z, h.y * h.w);
}

// A thing far away is as large as an ellipsoid that covers as much as the model along each of its axes, and is lit like it: a bird seen
// from below shows its dark belly, and from the side next to nothing. `to`: from it to who looks, 1 m long, as the model sees it.
static float many_side(device const ManySwarm &m, float3 to) { return sqrt(length(m.area.xyz * to)); }
static float3 many_back(float4 turn, float3 v) { return many_spin(float4(-turn.xyz, turn.w), v); }

// ---- what has to be remembered of them: where those are that chase the player, and which ones the player touched
constant uint MANY_RING = 132, MANY_RINGS = 64;              // in `touched`: how many ever; from 4 on two numbers per swarm, how often it began again and how many were touched; then the last 64

// One step of a chase. Everybody has an own place around the player, so that they stand around the player and not in one point.
static void many_chase(device const ManySwarm &m, device const float *land, uint s, float3 player, thread float3 &at, thread float3 &way) {
    const bool ground = m.what.w & MANY_GROUND;
    const float v = m.how.y * (0.7 + 0.5 * many_chance(s, 5)), dt = 1.0 / 60, around = m.place.w;
    float3 to = m.place.xyz + many_begin(m, s);
    if (m.player.w > 0 && length((player - m.place.xyz).xz) < around * 1.25 + 2) {
        const uint own = many_mix(s ^ 0x9e3779b9u);
        const float n = float(m.what.x);
        to = player + (ground ? many_disc(own) * min(sqrt(n) * m.how.z * 0.6, around) : many_ball(own) * min(pow(n, 1.0 / 3) * m.how.z * 0.8, around));
        float3 swarm; to += many_wave(s, 8, m.how.x, 3, swarm) * m.how.z * (ground ? 0.2 : 0.6);
        const float3 off = to - m.place.xyz;                 // it stays about where the swarm is
        to = m.place.xyz + off * min(1.0, (around * 1.25 + 2) / max(length(off), 1e-3));
    }
    float3 d = to - at;
    if (ground) d.y = 0;
    const float far = length(d);
    way += (d / max(far, 1e-3) * v * min(far / max(v * 0.25, 0.05), 1.0) - way) * (1 - exp(-5 * dt));
    if (ground) way.y = 0;
    float3 next = at + way * dt;
    if (ground && m.land_in.y) {                             // along a wall and not through it
        float2 rise; bool in, was;
        const float here = many_ground(m, land, at.xz, rise, was), step = max(0.5, 0.6 * m.how.z);
        if (!was && here > MANY_NOWHERE * 0.5) for (uint k = 0; k < 3; k++) {
            const float3 q = k == 0 ? next : k == 1 ? float3(next.x, next.y, at.z) : float3(at.x, next.y, next.z);
            const float h = many_ground(m, land, q.xz, rise, in);
            if (!in && h > MANY_NOWHERE * 0.5 && h - here < step) { next = q; break; }
            if (k == 2) next = at;
        }
        way.xz = (next.xz - at.xz) / dt;
    }
    at = next;
}

kernel void many_step(uint i [[thread_position_in_grid]], constant ManyStep &u [[buffer(0)]], device const ManySwarm *swarms [[buffer(1)]], device const float *land [[buffer(2)]],
                      device atomic_uint *kept [[buffer(3)]], device ManyChaser *chase [[buffer(4)]], device atomic_uint *touched [[buffer(5)]]) {
    if (i >= u.what.w) return;
    device const ManySwarm &m = swarms[u.what.x];
    const uint at = m.lists.w + i, s = many_seed(i, m.what.y), slot = m.keep.y;
    if (u.what.z) {
        if (i == 0) {
            atomic_store_explicit(&touched[4 + slot * 2], m.keep.z, memory_order_relaxed);
            atomic_store_explicit(&touched[5 + slot * 2], 0, memory_order_relaxed);
        }
        if ((i & 15) == 0) atomic_store_explicit(&kept[at >> 4], 0, memory_order_relaxed);
        if (m.what.z == MANY_CHASE) chase[at] = ManyChaser { packed_float3(m.place.xyz + many_begin(m, s)), 0 };
        return;
    }
    if (m.what.z == MANY_CHASE && u.what.y) {
        ManyChaser c = chase[at];
        float3 p = float3(c.at), way = many_way(m, c.way);
        for (uint k = 1; k <= u.what.y; k++) many_chase(m, land, s, mix(u.last.xyz, m.player.xyz, float(k) / float(u.what.y)), p, way);
        c.at = p;
        c.way = many_pack_way(m, way);
        chase[at] = c;
    }
    if (!(m.what.w & (MANY_COLLECT | MANY_COUNT)) || m.player.w <= 0) return;
    const uint bit = (m.what.w & MANY_COLLECT ? 1u : 2u) << ((i & 15) * 2), before = atomic_load_explicit(&kept[at >> 4], memory_order_relaxed);
    if (m.what.w & MANY_COLLECT && before & bit) return;
    ManyOne o = many_one(m, land, chase, i);
    const float r = m.ball.w * o.size, tall = max(m.last_player.w - m.player.w, 0.0);
    float3 now = o.place - m.player.xyz;
    // Both moved since the last step: how near did they come?
    float3 was = o.jumped ? now : now - o.way * u.last.w + m.player.xyz - u.last.xyz;
    const float reach = m.player.w + m.last_player.w + r + length(m.ball.xyz) * o.size + length(now - was);
    bool hit = false;
    if (o.size > 0 && dot(now, now) < reach * reach) {
        const float3 off = m.what.w & MANY_ROUND ? m.ball.xyz * o.size : many_spin(many_turn(m, o), m.ball.xyz) * o.size;
        now += off; was += off;
        const float3 d = now - was;
        float3 c = was + d * saturate(-dot(was.xz, d.xz) / max(dot(d.xz, d.xz), 1e-8));
        c.y -= clamp(c.y, -tall, tall);
        hit = length(c) < m.player.w + r * 0.9;
    }
    if (!hit) {
        if (before & bit) atomic_fetch_and_explicit(&kept[at >> 4], ~bit, memory_order_relaxed);
        return;
    }
    if (atomic_fetch_or_explicit(&kept[at >> 4], bit, memory_order_relaxed) & bit) return;
    atomic_fetch_add_explicit(&touched[5 + slot * 2], 1, memory_order_relaxed);
    const uint to = MANY_RING + atomic_fetch_add_explicit(&touched[0], 1, memory_order_relaxed) % MANY_RINGS * 4;
    atomic_store_explicit(&touched[to], slot | (m.keep.z & 3) << 6 | i << 8, memory_order_relaxed);
    for (uint k = 0; k < 3; k++) atomic_store_explicit(&touched[to + 1 + k], as_type<uint>(o.place[k]), memory_order_relaxed);
}

// ---- which of them are seen, by whom and how large

static bool many_hidden(constant DetailPast &past, device const float *pyramid, float3 at, float r) {
    const float4 q = past.clip * float4(at, 1);
    const float3 across = float3(past.clip[0].x, past.clip[1].x, past.clip[2].x), up = float3(past.clip[0].y, past.clip[1].y, past.clip[2].y),
        deep = float3(past.clip[0].z, past.clip[1].z, past.clip[2].z), away = float3(past.clip[0].w, past.clip[1].w, past.clip[2].w);
    const float w = q.w - r * length(away), z = q.z - r * length(deep);
    if (w <= 0 || z <= 0) return false;
    const float2 mid = (float2(q.x, -q.y) / q.w * 0.5 + 0.5) * past.size.xy, half_size = r * float2(length(across), length(up)) / w * 0.5 * past.size.xy + 1;
    const float2 lo = mid - half_size, hi = mid + half_size;
    if (any(lo < 0) || any(hi >= past.size.xy)) return false;
    uint2 a = uint2(lo) / 4, b = uint2(hi) / 4;
    uint level = 0, from = 0, wide = past.levels.x, high = past.levels.y;
    while (any(b - a > 1)) {
        if (++level >= past.levels.z) return false;
        from += wide * high; wide /= 2; high /= 2; a /= 2; b /= 2;
    }
    const float near = z / w;
    return near > pyramid[from + a.y * wide + a.x] && near > pyramid[from + a.y * wide + b.x] && near > pyramid[from + b.y * wide + a.x] && near > pyramid[from + b.y * wide + b.x];
}

// How much of a ball one could see in the last picture past everything that was nearer than its front: 0 to 1, from 16 places in it. Unlike
// `many_hidden` this may be wrong by a little, so it only decides how fine something is and never whether it is there.
static float many_shows(constant DetailPast &past, device const float *pyramid, float3 at, float r) {
    const float4 q = past.clip * float4(at, 1);
    const float3 across = float3(past.clip[0].x, past.clip[1].x, past.clip[2].x), up = float3(past.clip[0].y, past.clip[1].y, past.clip[2].y),
        deep = float3(past.clip[0].z, past.clip[1].z, past.clip[2].z), away = float3(past.clip[0].w, past.clip[1].w, past.clip[2].w);
    const float w = q.w - r * length(away), z = q.z - r * length(deep);
    if (w <= 0 || z <= 0) return 1;
    const float near = z / w;
    const float2 mid = (float2(q.x, -q.y) / q.w * 0.5 + 0.5) * past.size.xy, wide = r * float2(length(across), length(up)) / q.w * 0.5 * past.size.xy;
    uint open = 0;
    for (uint i = 0; i < 16; i++) {
        const float a = float(i) * 2.39996, far = 0.85 * sqrt((float(i) + 0.5) / 16);
        const float2 p = mid + wide * far * float2(cos(a), sin(a));
        if (any(p < 0) || any(p >= past.size.xy)) { open++; continue; }
        const uint2 c = uint2(p) / 4;
        open += near <= pyramid[c.y * past.levels.x + c.x];
    }
    return float(open) / 16;
}

// ---- where shadows can be seen
// Of the last picture every fourth pixel each way says in which picture of the sun it looks for its shadow, and where. A square of 32
// of the sun's texels remembers the pixel farthest from the sun. Where nothing looks, nothing needs to throw a shadow.
constant uint MANY_CELLS = 64, MANY_SUNS = 6;

static void many_lit_mark(device atomic_uint *lit, uint c, float3 q) {
    const uint2 cell = uint2(clamp((q.xy * 0.5 + 0.5) * float(MANY_CELLS), 0.0, float(MANY_CELLS) - 1));
    atomic_fetch_max_explicit(&lit[(c * MANY_CELLS + cell.y) * MANY_CELLS + cell.x], uint(saturate(q.z) * 65535) + 1, memory_order_relaxed);
}
// Fog shows shafts of light, so there the air looks for shadows too, all along the way to what a pixel sees, and in the same pictures as air_sunny in air.metal.
static void many_lit_air(constant ManyBack &b, device const ManyView *views, device atomic_uint *lit, float2 at, float z, float turn) {
    const float4 n = b.back * float4(at, 0, 1), e = b.back * float4(at, min(z, 0.99999), 1);
    const float3 from = n.xyz / n.w, all_ = e.xyz / e.w - from, way = all_ * min(as_type<float>(b.how.w) / max(length(all_), 1e-4), 1.0);
    float since = 0;
    for (uint c = 0; c < b.how.x && since < 1; c++) {
        float3 o = (views[c + 1].clip * float4(from, 1)).xyz, d = (views[c + 1].clip * float4(way, 0)).xyz;
        const float3 out = (select(float3(-0.985, -0.985, 0.0), float3(0.985, 0.985, 0.995), d > 0) - o) / select(d, float3(1e-9), abs(d) < 1e-9);
        const float until = min(min(out.x, min(out.y, out.z)), 1.0);
        if (until <= since) continue;
        uint in = c;
        if (c + 1 < b.how.x && 2 / length(float3(views[c + 2].clip[0].x, views[c + 2].clip[1].x, views[c + 2].clip[2].x)) < 0.035 * 2048) {
            const float3 o1 = (views[c + 2].clip * float4(from, 1)).xyz, d1 = (views[c + 2].clip * float4(way, 0)).xyz, p = o1 + d1 * since, q = o1 + d1 * until;
            if (all(max(abs(p.xy), abs(q.xy)) < 0.985) && min(p.z, q.z) > 0 && max(p.z, q.z) < 0.995) { in = c + 1; o = o1; d = d1; }
        }
        for (uint k = 0; k < 4; k++) many_lit_mark(lit, in, o + d * mix(since, until, (float(k) + turn) * 0.25));
        since = until;
    }
}

kernel void many_lit(uint2 at [[thread_position_in_grid]], constant ManyBack &b [[buffer(0)]], device const ManyView *views [[buffer(1)]], device atomic_uint *lit [[buffer(2)]],
                     texture2d<float> depth [[texture(0)]], sampler any [[sampler(0)]]) {
    const uint2 p = at * 4 + b.how.yz;
    if (float(p.x) >= b.size.x || float(p.y) >= b.size.y) return;
    const float z = depth.read(p).r;
    if (b.how.w != 0 && ((at.x | at.y) & 1) == 0)
        many_lit_air(b, views, lit, (float2(p) + 0.5) / b.size.xy * float2(2, -2) + float2(-1, 1), z, fract(dot(float2(at >> 1), float2(0.7548777, 0.5698403))));
    if (z >= 1) return;
    const float4 w = b.back * float4((float2(p) + 0.5) / b.size.xy * float2(2, -2) + float2(-1, 1), z, 1);
    for (uint c = 0; c < b.how.x; c++) {                     // as in sun_soft
        const float3 q = (views[c + 1].clip * float4(w.xyz / w.w, 1)).xyz;
        const float edge = 1 - max(abs(q.x), abs(q.y));
        if (edge < 0.012 || q.z > 0.99) continue;
        many_lit_mark(lit, c, q);
        if (edge > 0.14) break;
    }
}
// And around it, for soft edges and for a camera that moves.
kernel void many_lit_around(uint2 at [[thread_position_in_grid]], constant ManyBack &b [[buffer(0)]], device uint *lit [[buffer(1)]]) {
    const uint c = at.y / MANY_CELLS, y = at.y % MANY_CELLS;
    uint most = 0;
    for (uint v = max(y, 1u) - 1; v <= min(y + 1, MANY_CELLS - 1); v++) for (uint u = max(at.x, 1u) - 1; u <= min(at.x + 1, MANY_CELLS - 1); u++)
        most = max(most, lit[(c * MANY_CELLS + v) * MANY_CELLS + u]);
    lit[((c + MANY_SUNS) * MANY_CELLS + y) * MANY_CELLS + at.x] = most;
}

// Whether anybody looks for the shadow of a ball. What is larger than a tenth of the picture always throws one.
static bool many_looked_for(device const ManyView &v, float3 middle, float r, device const uint *lit) {
    const float4 q = v.clip * float4(middle, 1);
    const float wide = r * 0.5 * float(MANY_CELLS) * length(float3(v.clip[0].x, v.clip[1].x, v.clip[2].x)), most = float(MANY_CELLS) - 1;
    const float2 mid = (q.xy * 0.5 + 0.5) * float(MANY_CELLS);
    const uint2 lo = uint2(clamp(mid - wide, 0.0, most)), hi = uint2(clamp(mid + wide, 0.0, most));
    if (any(hi - lo > 6)) return true;
    const float front = q.z - r * length(float3(v.clip[0].z, v.clip[1].z, v.clip[2].z));
    for (uint y = lo.y; y <= hi.y; y++) for (uint x = lo.x; x <= hi.x; x++) {
        const uint far = lit[((v.how.z + MANY_SUNS) * MANY_CELLS + y) * MANY_CELLS + x];
        if (far != 0 && float(far) / 65535 > front) return true;
    }
    return false;
}
// Whether a view may see anything of a ball full of members. `false` only when `many_form` would say 0 for each of them.
static bool many_any(device const ManyView &v, float3 mid, float r, device const uint *lit) {
    const float4 away = float4(v.clip[0].w, v.clip[1].w, v.clip[2].w, v.clip[3].w);
    const float room = r + max(dot(away, float4(mid, 1)) + r * length(away.xyz), 1e-3) / v.lens.x;
    for (uint k = 0; k < v.how.x; k++) if (dot(v.sides[k], float4(mid, 1)) < -room) return false;
    return v.how.y != 1 || many_looked_for(v, mid, r, lit);
}
// 1 + the form in which a view sees it, or 0. A form is 0 to 7, or MANY_SQUARE, or MANY_DISC.
// `grow`: so much larger it is drawn, in sixteenths, for others that are left out. `share`: how many of the pixels of the finished picture are drawn, each way.
// Half the width and half the height of a plant.
static float2 many_half(device const ManySwarm &m) { return float2(m.crown.w & 0xffff, m.crown.w >> 16) / 256; }
static uint many_form(device const ManyView &v, device const ManySwarm &m, float3 middle, float4 turn, float size, float chance, float loose, float share, device const uint *lit, thread uint &grow) {
    grow = 0;
    const float r = m.ball.w * size, w = max(dot(float4(v.clip[0].w, v.clip[1].w, v.clip[2].w, v.clip[3].w), float4(middle, 1)), 1e-3), per = v.lens.x / w;
    const float room = r + 1 / per;
    for (uint k = 0; k < v.how.x; k++) if (dot(v.sides[k], float4(middle, 1)) < -room) return 0;
    float side = r * per;
    if (side < 24) {
        const float3 to = normalize(v.eye.xyz - middle * v.eye.w);
        side = many_side(m, m.what.w & MANY_ROUND ? to : many_back(turn, to)) * size * per;
    }
    if (v.how.y == 1 && r * per >= 24 && !many_looked_for(v, middle, r, lit)) return 0;
    if (v.how.y && r * per < 24) {
        const float4 q = v.clip * float4(middle, 1);
        const uint2 cell = uint2(clamp((q.xy * 0.5 + 0.5) * float(MANY_CELLS), 0.0, float(MANY_CELLS) - 1));
        const uint far = lit[((v.how.z + MANY_SUNS) * MANY_CELLS + cell.y) * MANY_CELLS + cell.x];
        const float steep = length(float3(v.clip[0].z, v.clip[1].z, v.clip[2].z)), away = float(far) / 65535 - q.z + r * steep;
        // The first picture knows nothing yet. It gets few and large ones, so that a game does not begin with a jerk.
        const bool first = v.how.y == 2;
        if (!first && (far == 0 || away <= 0)) return 0;
        // The sun is not a point: far behind a small thing its shadow is wider than itself. There a few larger ones look the same as many small ones.
        const float soft = first ? 8.0 : min(away / steep * 0.011 * per, 5.0);
        if (side < soft) {
            if (side * side <= chance * soft * soft) return 0;
            grow = uint(min((soft / side - 1) * 16, 255.0));
            return 1 + MANY_SQUARE;
        }
    }
    if (side < 1) return side * side > chance ? 1 + MANY_SQUARE : 0;       // too small for a pixel: fewer of them, but whole ones
    if (side < v.lens.z) return 1 + MANY_SQUARE;
    if (m.what.w & MANY_ROUND && side < v.lens.w) return 1 + MANY_DISC;
    if (!v.how.y && v.eye.w >= 0 && m.crown.z) {
        const float high = 2 * many_half(m).y * size * per / (share * as_type<float>(m.crown.z));
        if (high < 1) return 1 + MANY_CARD;
        if (high < MANY_CARD_ALSO) grow = 1;
    }
    const float room_for_error = v.lens.y * loose / (size * per);
    uint f = 0;
    while (f < 7 && m.errors[f + 1] <= room_for_error) f++;
    return 1 + f;
}

kernel void many_look(uint at [[threadgroup_position_in_grid]], uint k [[thread_index_in_threadgroup]], constant ManyAll &a [[buffer(0)]], constant DetailPast &past [[buffer(1)]],
                      device const ManySwarm *swarms [[buffer(2)]], device const ManyView *views [[buffer(3)]], device const float *pyramid [[buffer(4)]], device const uint *lit [[buffer(5)]], device const float *land [[buffer(6)]],
                      device const uint *kept [[buffer(7)]], device const ManyChaser *chase [[buffer(8)]], device const ManyPlanted *planted [[buffer(9)]],
                      device atomic_uint *count [[buffer(10)]], device ManySeen *seen [[buffer(11)]], device uint2 *entries [[buffer(12)]], device ManyList *lists [[buffer(13)]],
                      device uint2 *crowns [[buffer(14)]]) {
    uint which = 0;
    while (which + 1 < a.most.z && at >= swarms[which + 1].lists.y) which++;
    device const ManySwarm &m = swarms[which];
    uint i = (at - m.lists.y) * 256 + k;
    const bool there = i < m.what.x;
    ManyOne o;
    if (!(m.what.w & MANY_PLANTED)) o = many_one(m, land, chase, i);
    else if (there) o = many_planted(m, planted, i);
    else o = { float3(0), float3(0), float2(0), 0, 0, false, 0 };
    if (m.keep.x && m.what.w & MANY_COLLECT && kept[(m.lists.w + i) >> 4] >> ((i & 15) * 2) & 1) o.size = 0;      // the player has it
    const float chance = many_chance(o.s, 10);
    // Neighbours in a list stand beside each other (render_many_plant), so most of them can be answered for together: who could see any of these at all?
    uint views_left = 0;
    {
        const bool counts = there && o.size > 0;
        const float3 low = simd_min(counts ? o.place : float3(1e9)), high = simd_max(counts ? o.place : float3(-1e9));
        const float over = simd_max(counts ? (m.ball.w + length(m.ball.xyz)) * o.size : 0.0);
        const bool stays = simd_all(!counts || (!o.jumped && all(o.way == 0)));
        if (low.x > high.x) return;
        const float3 mid = (low + high) * 0.5;
        const float r = length(high - low) * 0.5 + over;
        for (uint left = m.lists.x; left; left &= left - 1) {
            const uint v = ctz(left);
            if (!many_any(views[v], mid, r, lit)) continue;
            if (v == 0 && stays && a.size.w & 1 && many_hidden(past, pyramid, mid - m.moved.xyz, r)) continue;
            views_left |= 1u << v;
        }
        if (!views_left) return;
    }
    float4 turn = 0;
    float3 middle = o.place;
    if (!(m.what.w & MANY_ROUND)) { turn = many_turn(m, o); middle += many_spin(turn, m.ball.xyz) * o.size; }
    const float3 moved = o.jumped ? float3(3e4) : o.way * m.moved.w + m.moved.xyz;

    uint4 forms = 0; uint grown = 0;                            // four bits for every view, and a byte for those of the sun
    uint wants = 0, also = 0;                               // also: the camera also sees its flat picture
    if (there && o.size > 0) for (uint left = views_left; left; left &= left - 1) {
        uint grow;
        const uint v = ctz(left);
        // What stands behind others and shows through a few gaps does well with a coarser form.
        float loose = 1;
        if (v == 0 && a.size.w & 1) {
            if (many_hidden(past, pyramid, middle - moved, m.ball.w * o.size)) continue;
            // Only for those that are more than a dot, others have no coarser form.
            device const float4x4 &c = views[0].clip;
            if (m.ball.w * o.size * views[0].lens.x > views[0].lens.z * max(dot(float4(c[0].w, c[1].w, c[2].w, c[3].w), float4(middle, 1)), 1e-3))
                loose = mix(2.5, 1.0, smoothstep(0.0, 0.7, many_shows(past, pyramid, middle - moved, m.ball.w * o.size)));
        }
        const uint f = many_form(views[v], m, middle, turn, o.size, chance, loose, v == 0 ? views[0].lens.y : 1, lit, grow);
        if (f == 0) continue;
        wants |= 1u << v;
        forms[v >> 3] |= (f - 1) << ((v & 7) * 4);
        if (v < 5) grown |= v ? grow << ((v - 1) * 8) : 0;
        if (v == 0) also = grow;
    }
    const uint together = simd_or(wants);
    if (!together) return;
    // Dots of the camera come first in `seen` and need no list. The others come from its end.
    const bool front = wants & 1 && (forms.x & 15) == MANY_SQUARE && !(a.size.w & 2), back = wants && !front;
    const uint fronts = simd_sum(uint(front)), backs = simd_sum(uint(back)), mine = popcount(wants) - uint(front) + also, entry_n = simd_sum(mine);
    uint first_front = 0, first_back = 0, first_entry = 0;
    if (simd_is_first()) {
        if (fronts) first_front = atomic_fetch_add_explicit(&count[MANY_DOTS], fronts, memory_order_relaxed);
        if (backs) first_back = atomic_fetch_add_explicit(&count[MANY_OTHERS], backs, memory_order_relaxed);
        if (entry_n) first_entry = atomic_fetch_add_explicit(&count[MANY_ENTRIES], entry_n, memory_order_relaxed);
    }
    first_front = simd_broadcast_first(first_front) + simd_prefix_exclusive_sum(uint(front));
    first_back = simd_broadcast_first(first_back) + simd_prefix_exclusive_sum(uint(back));
    first_entry = simd_broadcast_first(first_entry) + simd_prefix_exclusive_sum(mine);
    const uint slot = front ? first_front : a.most.x - 1 - first_back;
    if (m.crown.x) for (uint left = wants; left; left &= left - 1) {
        const uint v = ctz(left);
        if ((forms[v >> 3] >> ((v & 7) * 4) & 15) >= MANY_CARD) continue;
        const uint to = atomic_fetch_add_explicit(&count[MANY_CROWNS], 1, memory_order_relaxed);
        if (to < a.leaves.x) crowns[to] = uint2(slot | 255u << 24, v); else atomic_fetch_or_explicit(&count[MANY_SHORT], 1, memory_order_relaxed);
    }
    if (wants) {
        ManySeen s;
        s.place = o.place; s.who = which | i << 9;
        s.moved = packed_half3(half3(moved)); s.size = half(o.size);
        // The last bit says whether wind moves it right now, see many_trust.
        s.turn = packed_short4(short4(round(turn * 32767)) & short4(-1, -1, -1, -2) | short4(0, 0, 0, m.foot.w > 0 && m.moved.w != 0));
        seen[slot] = s;
    }
    const bool fits = first_entry + mine <= a.most.y;
    if (!fits) {                                             // what is left of the room must not hold old numbers
        atomic_fetch_or_explicit(&count[MANY_SHORT], 1, memory_order_relaxed);
        for (uint n = first_entry; n < a.most.y; n++) entries[n] = uint2(0, 0xffffffff);
    }
    if (also && fits) {
        entries[first_entry++] = uint2(slot, m.first[0] + MANY_CARD);
        atomic_fetch_add_explicit((device atomic_uint *)&lists[m.first[0] + MANY_CARD].count, 1, memory_order_relaxed);
    }
    for (uint left = together; left; left &= left - 1) {
        const uint v = ctz(left), f = forms[v >> 3] >> ((v & 7) * 4) & 15;
        const bool here = wants >> v & 1 && fits && !(v == 0 && front);
        const uint list = f >= MANY_SQUARE ? v * 2 + f - MANY_SQUARE : m.first[v] + f;
        // How much larger it is in a picture of the sun goes along above the number of its place, for dots only: all others take the whole as the number.
        if (here) entries[first_entry++] = uint2(slot | (v && v < 5 && f >= MANY_SQUARE ? grown >> ((v - 1) * 8) << 24 : 0), list);
        for (uint d = 0; d < 2; d++) {
            const uint n = simd_sum(uint(here && f == MANY_SQUARE + d));
            if (n && simd_is_first()) atomic_fetch_add_explicit((device atomic_uint *)&lists[v * 2 + d].count, n, memory_order_relaxed);
        }
        if (here && f < MANY_SQUARE) atomic_fetch_add_explicit((device atomic_uint *)&lists[list].count, 1, memory_order_relaxed);
    }
}

// Gives every list its place.
kernel void many_sums(constant ManyAll &a [[buffer(0)]], device uint *count [[buffer(1)]], device ManyList *lists [[buffer(2)]]) {
    uint sum = 0;
    for (uint b = 0; b < a.most.w; b++) { lists[b].first = lists[b].next = sum; sum += lists[b].count; }
    const uint block = a.size.w & 2 ? MANY_BLOCK : 64;
    count[MANY_NEXT] = (min(count[MANY_ENTRIES], a.most.y) + block - 1) / block;
}
kernel void many_args(uint n [[thread_position_in_grid]], constant ManyAll &a [[buffer(0)]], device const uint *count [[buffer(1)]], device const ManyList *lists [[buffer(2)]],
                      device ManyArg *args [[buffer(3)]]) {
    if (n >= a.size.z) return;
    if (n >= MANY_LISTS) { args[n].copies = lists[args[n].list].count; args[n].first_copy = lists[args[n].list].first; return; }
    // Dots are drawn without indices: how many, 1, the first, 0.
    const bool front = n == 0 && !(a.size.w & 2);
    args[n].indices = front ? count[MANY_DOTS] : lists[n].count;
    args[n].copies = 1;
    args[n].first = front ? 0 : lists[n].first + (n == 0 ? MANY_ORDERED : 0);
    args[n].offset = 0;
}
kernel void many_order(uint n [[thread_position_in_grid]], constant ManyAll &a [[buffer(0)]], device const uint *count [[buffer(1)]], device const uint2 *entries [[buffer(2)]],
                       device ManyList *lists [[buffer(3)]], device uint *order [[buffer(4)]]) {
    const uint2 e = n < min(count[MANY_ENTRIES], a.most.y) ? entries[n] : uint2(0, 0xffffffff);
    // Neighbours mostly want the same list.
    for (bool done = e.y == 0xffffffff; !simd_all(done);) {
        const uint list = simd_min(done ? 0xffffffff : e.y);
        const bool mine = !done && e.y == list;
        const uint many = simd_sum(uint(mine)), before = simd_prefix_exclusive_sum(uint(mine));
        uint first = 0;
        if (simd_is_first()) first = atomic_fetch_add_explicit((device atomic_uint *)&lists[list].next, many, memory_order_relaxed);
        first = simd_broadcast_first(first);
        if (mine) { order[first + before] = e.x; done = true; }
    }
}

// Where two members are equally far away, the one drawn first wins, and many_order puts them as it comes. Pictures that must come out the same
// each time sort their entries by list, member and swarm instead, four bits at a time from the lowest: `how` says of which number and which bits.
// Each round counts how often each of the 16 values comes in every block, adds that up, and brings everybody to their place.
static uint many_digit(constant uint4 &how, uint2 e, device const ManySeen *seen) { return (how.x ? e.y : seen[e.x & 0xffffff].who) >> how.y & 15; }

kernel void many_sort_count(uint k [[thread_index_in_threadgroup]], uint block [[threadgroup_position_in_grid]], constant ManyAll &a [[buffer(0)]], constant uint4 &how [[buffer(1)]],
                            device const uint *count [[buffer(2)]], device const uint2 *entries [[buffer(3)]], device const ManySeen *seen [[buffer(4)]], device uint *sums [[buffer(5)]]) {
    threadgroup atomic_uint here[16];
    if (k < 16) atomic_store_explicit(&here[k], 0, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    const uint n = block * MANY_BLOCK + k;
    if (n < min(count[MANY_ENTRIES], a.most.y)) atomic_fetch_add_explicit(&here[many_digit(how, entries[n], seen)], 1, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (k < 16) sums[k * count[MANY_NEXT] + block] = atomic_load_explicit(&here[k], memory_order_relaxed);
}
// As many numbers at a time as threads go together: one alone would take longer than all the rest.
kernel void many_sort_sum(uint lane [[thread_index_in_simdgroup]], uint together [[threads_per_simdgroup]], uint group [[simdgroup_index_in_threadgroup]],
                          device const uint *count [[buffer(0)]], device uint *sums [[buffer(1)]]) {
    if (group) return;
    const uint all = count[MANY_NEXT] * 16;
    uint sum = 0;
    for (uint k = 0; k < all; k += together) {
        const uint n = k + lane < all ? sums[k + lane] : 0, before = simd_prefix_exclusive_sum(n);
        if (k + lane < all) sums[k + lane] = sum + before;
        sum += simd_sum(n);
    }
}
kernel void many_sort(uint k [[thread_index_in_threadgroup]], uint block [[threadgroup_position_in_grid]], constant ManyAll &a [[buffer(0)]], constant uint4 &how [[buffer(1)]],
                      device const uint *count [[buffer(2)]], device const uint2 *entries [[buffer(3)]], device const ManySeen *seen [[buffer(4)]], device const uint *sums [[buffer(5)]],
                      device uint2 *sorted [[buffer(6)]], device uint *order [[buffer(7)]],
                      uint lane [[thread_index_in_simdgroup]], uint group [[simdgroup_index_in_threadgroup]], uint groups [[simdgroups_per_threadgroup]]) {
    threadgroup ushort many[MANY_BLOCK * 2];                 // for every group of threads that go together: how many of each value
    const uint n = block * MANY_BLOCK + k, all = min(count[MANY_ENTRIES], a.most.y);
    const uint2 e = n < all ? entries[n] : 0;
    const uint d = n < all ? many_digit(how, e, seen) : 16;
    for (uint j = k; j < groups * 16; j += MANY_BLOCK) many[j] = 0;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint same = uint(uint64_t(simd_vote::vote_t(simd_ballot(d < 16))));     // the threads of this group that have the same value
    for (uint b = 0; b < 4; b++) {
        const uint set = uint(uint64_t(simd_vote::vote_t(simd_ballot(d >> b & 1))));
        same &= d >> b & 1 ? set : ~set;
    }
    if (d < 16 && ctz(same) == lane) many[group * 16 + d] = popcount(same);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (n >= all) return;
    uint to = sums[d * count[MANY_NEXT] + block] + popcount(same & ((1u << lane) - 1));      // equal ones stay in their order
    for (uint j = 0; j < group; j++) to += many[j * 16 + d];
    sorted[to] = e;
    order[to] = e.x;
}

// ---- drawing them

// What a pixel remembers of a member, so that the next picture can tell where it came from. As `many_was` reads it.
constant uint MANY_MIDDLE = 0xc0000, MANY_UNKNOWN = 0xffffe;
static uint many_item(uint slot, uint4 many) {
    const uint items = many.x, back = many.y - 1 - slot;
    return items + slot < MANY_MIDDLE ? items + slot : back < MANY_UNKNOWN - MANY_MIDDLE ? MANY_UNKNOWN - 1 - back : MANY_UNKNOWN;
}

#define MANY_ARGS device const uint *order [[buffer(4)]], device const ManySeen *seen [[buffer(5)]], device const ManySwarm *swarms [[buffer(6)]]
#define MANY_CORNERS uint id [[vertex_id]], uint copy [[instance_id]], MANY_ARGS, device const packed_float3 *places [[buffer(7)]], device const DetailLook *looks [[buffer(8)]]

static float3 many_color(device const ManySwarm &m, uint who) { return mix(m.color.rgb, m.other.rgb, many_chance(many_seed(who >> 9, m.what.y), 9)); }

// No two plants of a wood are equally bright.
static float many_light(device const ManySwarm &m, uint who) { return m.what.w & MANY_ALONE ? 1 : mix(0.85, 1.15, many_chance(many_seed(who >> 9, m.what.y), 12)); }

// No two tufts are of the same green, and some are dry.
static float3 many_field(device const ManySwarm &m, uint who) {
    const uint s = many_seed(who >> 9, m.what.y);
    const float dry = many_chance(s, 13);
    return mix(0.78, 1.18, many_chance(s, 12)) * mix(float3(1), float3(1.5, 1.12, 0.7), dry * dry * 0.6);
}

// There are hundreds of thousands of them, most of them a pixel or two large, so a corner says only where and how large, and the pixel looks up itself what it shows.
struct ManyDot { float4 at [[position]]; float size [[point_size]]; float wide [[flat]]; uint slot [[flat]]; };         // wide: the size once more, for the pixel
static float3 many_middle(ManySeen s, device const ManySwarm &m) { return float3(s.place) + many_spin(float4(short4(s.turn)) / 32767, m.ball.xyz) * float(s.size); }
static ManyDot many_dot(uint slot, bool disc, constant Globals &g, device const ManySeen *seen, device const ManySwarm *swarms) {
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 511];
    const float size = s.size;
    float3 p = many_middle(s, m);
    const float3 to = g.eye.xyz - p * g.eye.w;
    const float away = length(to);
    const float side = disc ? 2 * m.ball.w : many_side(m, many_back(float4(short4(s.turn)) / 32767, to / away));
    p += to * min(m.ball.w * size / away, 0.5);              // its front, so that it is lit there and not in its own shadow
    ManyDot o;
    o.at = g.clip * float4(p, 1);
    const float per = 0.5 * g.size.y * length(float3(g.clip[0].y, g.clip[1].y, g.clip[2].y)) / o.at.w;
    o.size = o.wide = max(side * size * per, 1.0);
    o.slot = slot;
    return o;
}
static uint many_front(uint k, device const uint *order) { return k < MANY_ORDERED ? k : order[k - MANY_ORDERED]; }
vertex ManyDot vs_many_dot(uint k [[vertex_id]], MANY_ARGS, constant Globals &g [[buffer(0)]]) { return many_dot(many_front(k, order), false, g, seen, swarms); }
vertex ManyDot vs_many_disc(uint k [[vertex_id]], MANY_ARGS, constant Globals &g [[buffer(0)]]) { return many_dot(order[k], true, g, seen, swarms); }

// c: where on it, from -1 to 1 to the right and down.
static Thing many_thing(ManyDot i, float2 c, constant Globals &g, device const ManySeen *seen, device const ManySwarm *swarms) {
    const ManySeen s = seen[i.slot];
    device const ManySwarm &m = swarms[s.who & 511];
    const float4 turn = float4(short4(s.turn)) / 32767;
    const float3 eye = normalize(g.eye.xyz - many_middle(s, m) * g.eye.w);
    float3 z = eye, x = normalize(cross(float3(g.view[0].y, g.view[1].y, g.view[2].y), z)), y = cross(x, z);              // how its middle faces, to the right, down
    if (m.what.w & MANY_GRASS) { z = normalize(many_spin(turn, float3(0, 1, 0)) + z * 0.35); x *= 0.3; y *= 0.3; }
    else if (!(m.what.w & MANY_ROUND)) { z = many_spin(turn, normalize(m.area.xyz * m.area.xyz * many_back(turn, eye))); x *= 0.6; y *= 0.6; }
    const float3 n = normalize(x * c.x + y * c.y + z * sqrt(max(1 - dot(c, c), 0.02)));
    const float3 color = many_color(m, s.who) * m.plain.rgb * (m.what.w & MANY_GRASS ? many_field(m, s.who) : 1);
    // It is round, so the light on it changes quickly from pixel to pixel: as in `calmer`.
    const float a = max(m.other.w, 0.045) * max(m.other.w, 0.045), rough = sqrt(sqrt(saturate(a * a + min(4 / (i.wide * i.wide), 0.18))));
    return { float4(fold(n), fold(n)), float4(sqrt(saturate(color)), rough), min(many_item(i.slot, g.many) + 1, 0xfffffu) | uint(saturate(m.color.w) * 63 + 0.5) << 20 | 63u << 26,
        float4(min(color * m.plain.w, 500.0), 1) };
}
#define MANY_DOT_ARGS ManyDot i [[stage_in]], float2 at [[point_coord]], constant Globals &g [[buffer(0)]], device const ManySeen *seen [[buffer(1)]], device const ManySwarm *swarms [[buffer(2)]]
fragment Thing fs_many_dot(MANY_DOT_ARGS) { return many_thing(i, (at * 2 - 1) * min(1.0, 0.45 * i.wide), g, seen, swarms); }
fragment Thing fs_many_disc(MANY_DOT_ARGS) {
    const float2 c = at * 2 - 1;
    if (dot(c, c) > 1) discard_fragment();
    return many_thing(i, c, g, seen, swarms);
}
struct ManyTag { float4 at [[position]]; float size [[point_size]]; uint tag [[flat]]; };
vertex ManyTag vs_many_dot_tag(uint k [[vertex_id]], MANY_ARGS, constant Globals &g [[buffer(0)]]) {
    const uint slot = many_front(k, order);
    const ManyDot d = many_dot(slot, false, g, seen, swarms);
    return { d.at, d.size, many_tag(swarms, seen[slot].who) };
}
vertex ManyTag vs_many_disc_tag(uint k [[vertex_id]], MANY_ARGS, constant Globals &g [[buffer(0)]]) {
    const ManyDot d = many_dot(order[k], true, g, seen, swarms);
    return { d.at, d.size, many_tag(swarms, seen[order[k]].who) };
}
fragment uint fs_many_dot_tag(ManyTag i [[stage_in]]) { return i.tag; }
fragment uint fs_many_disc_tag(ManyTag i [[stage_in]], float2 at [[point_coord]]) { if (length(at * 2 - 1) > 1) discard_fragment(); return i.tag; }

// Where the shadow of a member is thrown from: from a little behind it when the sun's picture is too coarse for its leaves, or else far trees
// lie in their own shadow altogether. `per`: the picture's pixels per metre. On the ground this moves nothing.
static float many_behind(device const ManySwarm &m, float size, constant Shadow &v, float per) {
    const float r = m.ball.w * size;
    return m.what.w & MANY_ROUND ? 0 : r * 0.7 * smoothstep(64.0, 16.0, r * per) * length(float3(v.clip[0].z, v.clip[1].z, v.clip[2].z));
}
static float many_per(constant Shadow &v, float w) { return 1 / (v.info.x * w); }

struct ManyShade { float4 at [[position]]; float size [[point_size]]; };
static ManyShade many_shade(uint k, bool disc, constant Shadow &v, device const ManySeen *seen, device const ManySwarm *swarms) {
    const ManySeen s = seen[k & 0xffffff];
    device const ManySwarm &m = swarms[s.who & 511];
    const float size = s.size;
    ManyShade o;
    o.at = v.clip * float4(float3(s.place) + many_spin(float4(short4(s.turn)) / 32767, m.ball.xyz) * size, 1);
    const float per = many_per(v, o.at.w);
    o.at.z += many_behind(m, size, v, per);
    const float side = disc ? 2 * m.ball.w : many_side(m, many_back(float4(short4(s.turn)) / 32767, normalize(float3(v.clip[0].z, v.clip[1].z, v.clip[2].z))));
    o.size = max(side * size * per * (1 + float(k >> 24) / 16), 1.0);
    return o;
}
vertex ManyShade vs_many_dot_shade(uint k [[vertex_id]], MANY_ARGS, constant Shadow &v [[buffer(0)]]) { return many_shade(order[k], false, v, seen, swarms); }
vertex ManyShade vs_many_disc_shade(uint k [[vertex_id]], MANY_ARGS, constant Shadow &v [[buffer(0)]]) { return many_shade(order[k], true, v, seen, swarms); }
fragment void fs_many_disc_shade(ManyShade i [[stage_in]], float2 at [[point_coord]]) { if (length(at * 2 - 1) > 1) discard_fragment(); }

// How far the wind pushes there, from 0 to about 1: long waves that run over the field, and each blade trembles a little in its own time.
constant float2 MANY_WIND = float2(0.8, 0.6);
static float many_gust(float2 at, float t, float own) {
    const float a = dot(at, MANY_WIND), b = dot(at, float2(-MANY_WIND.y, MANY_WIND.x));
    const float wave = sin(a * 0.42 - t * 1.9 + 1.6 * sin(b * 0.23 + t * 0.31)) * 0.5 + sin(a * 0.17 - t * 0.9 + b * 0.09) * 0.5;
    return 0.42 + 0.4 * wave + 0.1 * sin(t * (4.5 + 2.5 * own) + own * 40 + a * 1.7);
}
static float many_lean(device const ManySwarm &m, float3 foot);
static float3 many_sway(device const ManySwarm &m, float lean, float3 foot, float3 q, float bough, float phase, float loose, float size);
static float many_moves(constant Shadow &v, float w);
struct ManyCorner { float3 world, normal; float4 tangent; float2 uv; };
// High plants give way to a camera that follows the player from behind, as if somebody held them aside: in which direction, and how strongly from 0 to 1, for a plant
// that stands at `foot` and reaches up to `top`. `eye`: where the camera is, or the player itself where nothing shall give way, as for shadows.
static float2 many_aside(device const ManySwarm &m, float2 at, float top, float3 eye) {
    const float2 way = eye.xz - m.player.xz;
    const float far = length(way);
    if (m.player.w <= 0 || far < 0.6 || far > 9) return 0;
    const float t = saturate(dot(at - m.player.xz, way) / (far * far));
    const float2 a = at - m.player.xz - way * t;
    // Before the lens of a film it is the middle of the picture that opens, and the edges keep their leaves.
    if (m.foot.z > 0) {
        const float from = far * (1 - t), la = length(a), wide = 0.4 + 0.17 * from;
        if (la >= wide) return 0;
        return a / max(la, 0.01) * smoothstep(1.0, 0.6, la / wide) * smoothstep(-0.16, 0.06, top - mix(m.player.y, eye.y, t) + 0.05 * from) * smoothstep(0.0, 0.3, t);
    }
    const float la = length(a), wide = mix(0.75, 0.85, t);
    if (la >= wide) return 0;
    // Only what stands higher than the way that the camera looks along. Near the player it already bends away from them.
    return a / max(la, 0.01) * smoothstep(1.0, 0.45, la / wide) * smoothstep(-0.12, 0.2, top - mix(m.player.y, eye.y, t)) * smoothstep(0.0, 0.07, t) * smoothstep(9.0, 7.0, far);
}
// Bends something that is so high there to the side. It does not grow by that.
static float3 many_bent(float3 at, float high, float2 push) {
    const float far = length(push), bent = high * 0.92 * far / sqrt(far * far + high * high + 1e-6);
    if (far > 1e-5) { at.xz += push / far * bent; at.y -= high - sqrt(max(high * high - bent * bent, 0.0)); }
    return at;
}
static void flock_bend(device const ManySwarm &m, uint who, float4 turn, thread float3 &at, thread float3 &normal);
static ManyCorner many_corner(uint id, ManySeen s, device const ManySwarm &m, device const packed_float3 *places, device const DetailLook *looks, float moves, float3 eye) {
    const DetailLook l = looks[id];
    const float4 q = float4(short4(s.turn)) / 32767;
    ManyCorner o;
    float3 at = places[id], normal = detail_way(float2(l.normal) / 32767);
    if (m.what.z == MANY_GIVEN) flock_bend(m, s.who, q, at, normal);
    o.world = float3(s.place) + many_spin(q, at) * float(s.size);
    if (m.foot.w > 0 && m.what.w & MANY_SWAYS) {             // see many_leaves.metal
        const float2 w = saturate((fract(l.uv * 1024) - 0.015625) * 1.032258);
        o.world += many_sway(m, many_lean(m, float3(s.place)), float3(s.place), float3(places[id]), w.x, w.y, 0, s.size) * moves;
    } else if (m.foot.w > 0) {                               // a tree sways, the more the higher up
        const float high = max(places[id].y + m.foot.x, 0.0), share = min(high / max(2 * m.ball.w, 1e-3), 1.0);
        o.world.xz += MANY_WIND * (m.foot.w * many_gust(float2(s.place[0], s.place[2]), m.how.x, fract(float(s.who >> 9) * 0.618)) * 0.14 * share * high * float(s.size));
    }
    if (!(m.what.w & MANY_ALONE)) {
        const float top = (m.ball.y + many_half(m).y) * float(s.size), high = max(o.world.y - s.place[1], 0.0);
        if (top < 2.5) o.world = many_bent(o.world, high, many_aside(m, float2(s.place[0], s.place[2]), s.place[1] + top, eye) * high * 5);
    }
    o.normal = many_spin(q, normal);
    o.tangent = float4(many_spin(q, detail_way(float2(l.tangent.x & 0xfffe, l.tangent.y) / 32767 - 1)), l.tangent.x & 1 ? -1 : 1);
    o.uv = l.uv;
    return o;
}
// What a corner of a member tells its pixels. There are millions of them, and all that they tell lies in memory between the two steps, so it is half of `Surface`.
struct ManyThing { float4 at [[position]]; float2 uv; half3 normal; half4 tangent; half3 color [[flat]]; half3 params [[flat]]; uint item [[flat]]; };
static Surface many_surface(ManyThing i) {
    Surface o;
    o.at = i.at; o.world = 0; o.normal = float3(i.normal); o.tangent = float4(i.tangent); o.uv = i.uv; o.color = float3(i.color); o.params = float4(float3(i.params), 1); o.item = i.item; o.own = 0;
    return o;
}
#define MANY_THING_ARGS ManyThing j [[stage_in]], bool front [[front_facing]], constant Globals &g [[buffer(0)]], constant Material &m [[buffer(1)]], texture2d<float> color [[texture(0)]], \
    texture2d<float> normal [[texture(1)]], texture2d<float> orm [[texture(2)]], texture2d<float> glow [[texture(3)]], sampler s [[sampler(0)]]
// The leaves of small plants have their edges in their shape. That something may be cut away from them only says that they are leaves.
fragment Thing fs_many_thing(MANY_THING_ARGS) { return thing(many_surface(j), front, m.glow.w > 0, false, g, m, (color.sample(s, j.uv, bias(g.shift.z)) * m.color).rgb, normal, orm, glow, s); }
fragment Thing fs_many_thing_cut(MANY_THING_ARGS) {
    const float4 c = color.sample(s, j.uv, bias(g.shift.z)) * m.color;
    if (m.glow.w > 0 && cut_away(c.a, m.glow.w, j.uv, float2(color.get_width(), color.get_height()), j.at.xy, g)) discard_fragment();
    return thing(many_surface(j), front, true, false, g, m, c.rgb, normal, orm, glow, s);
}
vertex ManyThing vs_many_thing(MANY_CORNERS, constant Globals &g [[buffer(0)]]) {
    const uint slot = order[copy];
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 511];
    const ManyCorner c = many_corner(id, s, m, places, looks, 1, mix(m.player.xyz, g.eye.xyz, g.eye.w));
    return { g.clip * float4(c.world, 1), c.uv, half3(c.normal), half4(c.tangent), m.what.w & MANY_BARK ? half3(1) : half3(many_color(m, s.who)),
        half3(m.color.w, m.other.w, m.plain.w), many_item(slot, g.many) };
}
// The trunk of a tree between the player and the camera behind it: how far it has faded, from 0 to 1. Trunks do not push that camera away, see `Game.put_posts`. Only
// the part that could hide somebody fades, not what is high above the camera, and shadows know nothing of it.
static float many_fades(device const ManySwarm &m, ManySeen s, float high, float3 eye) {
    const float2 way = eye.xz - m.player.xz, at = float2(s.place[0], s.place[2]) - m.player.xz;
    const float far = length(way);
    if (m.player.w <= 0 || m.foot.z > 0 || far < 0.3 || far > 12) return 0;
    const float along = dot(at, way) / far, wide = 0.3 + 0.036 * many_half(m).y * float(s.size);
    return smoothstep(wide + 0.35, wide, length(at - way * saturate(along / far))) * smoothstep(0.1, 0.5, along) * smoothstep(eye.y + 4.5, eye.y + 2.5, high);
}
vertex ManyThing vs_many_bark(MANY_CORNERS, constant Globals &g [[buffer(0)]]) {
    const uint slot = order[copy];
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 511];
    const float3 eye = mix(m.player.xyz, g.eye.xyz, g.eye.w);
    const ManyCorner c = many_corner(id, s, m, places, looks, 1, eye);
    return { g.clip * float4(c.world, 1), c.uv, half3(c.normal), half4(c.tangent), half3(1 - many_fades(m, s, c.world.y, eye)), half3(m.color.w, m.other.w, m.plain.w), many_item(slot, g.many) };
}
// Bark has no colour of its own but that of its picture, so `color` says how much of it is still there.
fragment Thing fs_many_bark(MANY_THING_ARGS) {
    if (j.color.r < 1 && 1 - float(j.color.r) > pattern(g, int2(j.at.xy))) discard_fragment();
    j.color = 1;
    return thing(many_surface(j), front, m.glow.w > 0, false, g, m, (color.sample(s, j.uv, bias(g.shift.z)) * m.color).rgb, normal, orm, glow, s);
}
vertex Thin vs_thin_many(MANY_CORNERS, constant float4x4 &clip [[buffer(0)]]) {
    const ManySeen s = seen[order[copy]];
    const ManyCorner c = many_corner(id, s, swarms[s.who & 511], places, looks, 1, swarms[s.who & 511].player.xyz);
    Thin o;
    o.at = clip * float4(c.world, 1);
    o.uv = c.uv; o.normal = c.normal; o.color = 0;
    o.tag = many_tag(swarms, s.who);
    return o;
}
vertex Thin vs_shade_many(MANY_CORNERS, constant Shadow &v [[buffer(0)]]) {
    const ManySeen s = seen[order[copy]];
    const ManyCorner c = many_corner(id, s, swarms[s.who & 511], places, looks, many_moves(v, max((v.clip * float4(float3(s.place), 1)).w, 0.1)), swarms[s.who & 511].player.xyz);
    Thin o;
    o.at = v.clip * float4(c.world, 1);
    o.at.z += many_behind(swarms[s.who & 511], s.size, v, many_per(v, o.at.w));
    o.uv = c.uv; o.normal = 0; o.color = 0; o.tag = 0;
    return o;
}

// ---- grass
// `per`: pixels per metre there, so that no blade is thinner than one, which would flicker.
static float3 many_blade(uint id, ManySeen s, device const ManySwarm &m, device const packed_float3 *places, device const DetailLook *looks, float per, float3 eye) {
    const DetailLook l = looks[id];
    const float4 q = float4(short4(s.turn)) / 32767;
    const float size = s.size, h = l.uv.y;
    float3 rest = float3(places[id]);
    const float high = rest.y * size, own = rest.x * 31, thin = 2 * abs(l.uv.x) * size * per;
    if (thin > 0 && thin < 1.15) rest += detail_way(float2(l.tangent.x & 0xfffe, l.tangent.y) / 32767 - 1) * (l.uv.x * (min(1.15 / thin, 4.0) - 1));
    float3 at = float3(s.place) + many_spin(q, rest) * size;
    float2 push = MANY_WIND * (m.foot.w * many_gust(at.xz, m.how.x, fract(float(s.who >> 9) * 0.618 + own)) * 1.5 * h * high);
    if (m.player.w > 0 && m.foot.z == 0 && abs(at.y - m.player.y) < m.last_player.w + 0.3) {
        const float2 a = at.xz - m.player.xz;
        const float la = length(a), wide = m.player.w + 0.3;
        if (la < wide) push += a / max(la, 0.01) * (1 - la / wide) * high * 1.6 * h;
    }
    push += many_aside(m, float2(s.place[0], s.place[2]), s.place[1] + (m.ball.y + many_half(m).y) * size, eye) * high * 5;
    return many_bent(at, high, push);
}
// There are millions of corners here too, so each carries next to nothing: the pixel looks up itself which tuft it shows. `way`: the flat side of the blade, as in the
// model. `across`: from -1 to 1. slot: the highest bit says that the blade is dry.
struct ManyGrass { float4 at [[position]]; half3 way; half2 h; uint slot [[flat]]; };          // h: how high on the blade, and how far across it
vertex ManyGrass vs_many_grass(MANY_CORNERS, constant Globals &g [[buffer(0)]]) {
    const uint slot = order[copy];
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 511];
    const float per = 0.5 * g.size.y * length(float3(g.clip[0].y, g.clip[1].y, g.clip[2].y)) / max((g.clip * float4(float3(s.place), 1)).w, 0.05);
    const DetailLook l = looks[id];
    return { g.clip * float4(many_blade(id, s, m, places, looks, per, mix(m.player.xyz, g.eye.xyz, g.eye.w)), 1), half3(detail_way(float2(l.normal) / 32767)), half2(half(l.uv.y), half(sign(l.uv.x))), slot | uint(l.tangent.x & 1) << 31 };
}
fragment Thing fs_many_grass(ManyGrass i [[stage_in]], constant Globals &g [[buffer(0)]], device const ManySeen *seen [[buffer(1)]], device const ManySwarm *swarms [[buffer(2)]]) {
    const uint slot = i.slot & 0x7fffffff;
    const ManySeen s = seen[slot];
    device const ManySwarm &m = swarms[s.who & 511];
    const float4 q = float4(short4(s.turn)) / 32767;
    const float3 to = g.eye.xyz - world_at(g, seen_from(g, int2(i.at.xy), i.at.z)) * g.eye.w;
    float3 front = many_spin(q, normalize(float3(i.way) + 1e-4));                              // its flat side towards the eye
    // Light that falls through and between the blades makes a field look soft, and its blades alike from both sides.
    const float3 up = many_spin(q, float3(0, 1, 0)), side = normalize(cross(up, front) + 1e-4);
    if (dot(front, to) < 0) front = -front;
    const float3 n = front * 0.5 + side * (0.175 * float(i.h.y)) + up;
    const float h = saturate(float(i.h.x)), open = mix(0.3, 1.0, sqrt(h));
    float3 c = many_color(m, s.who) * m.plain.rgb * many_field(m, s.who);
    if (i.slot >> 31) c = (c.r + c.g) * float3(1.1, 0.78, 0.34);     // straw
    c *= mix(0.3, 1.1, h * (0.35 + 0.65 * h));                       // darker at the foot; how little light gets down there `open` says
    // With the sun behind them blades glow, most of all at their tips, where nothing stands in the way. They are leaves, as dull as a whole field is.
    return { float4(fold(normalize(n)), fold(front)), float4(sqrt(saturate(c)), 0.88), min(many_item(slot, g.many) + 1, 0xfffffu) | LEAF << 20 | uint(open * 63 + 0.5) << 26,
        float4(c * float3(5.2, 4.6, 0.9) * (h * h * h), 1) };
}
vertex Thin vs_many_grass_tag(MANY_CORNERS, constant Globals &g [[buffer(0)]]) {
    const ManySeen s = seen[order[copy]];
    device const ManySwarm &m = swarms[s.who & 511];
    const float per = 0.5 * g.size.y * length(float3(g.clip[0].y, g.clip[1].y, g.clip[2].y)) / max((g.clip * float4(float3(s.place), 1)).w, 0.05);
    Thin o;
    o.at = g.clip * float4(many_blade(id, s, m, places, looks, per, mix(m.player.xyz, g.eye.xyz, g.eye.w)), 1);
    o.uv = 0; o.normal = 0; o.color = 0; o.tag = many_tag(swarms, s.who);
    return o;
}
vertex Thin vs_many_grass_shade(MANY_CORNERS, constant Shadow &v [[buffer(0)]]) {
    const ManySeen s = seen[order[copy]];
    Thin o;
    o.at = v.clip * float4(many_blade(id, s, swarms[s.who & 511], places, looks, many_per(v, 1), swarms[s.who & 511].player.xyz), 1);
    o.uv = 0; o.normal = 0; o.color = 0; o.tag = 0;
    return o;
}

// How far the member that a pixel shows moved since the last picture. `item`: from `what`, without the 1.
// w: how much its past counts. Of a member that sways only the foot is known, so its past counts for half.
static float4 many_moved(device const uint *raw, uint item, uint4 many) {
    if (many.y == 0 || item >= MANY_UNKNOWN) return float4(0, 0, 0, 1);
    device const ManySeen &s = reinterpret_cast<device const ManySeen *>(raw)[item < MANY_MIDDLE ? item - many.x : many.y - 1 - (MANY_UNKNOWN - 1 - item)];
    return float4(float3(half3(s.moved)), short4(s.turn).w & 1 ? 0.5 : 1);
}
