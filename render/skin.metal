// ---------------------------------------------------------------- figures with bones, see skin.c

struct SkinJobs { uint first, count, pad0, pad1; };

struct SkinRows { float4 x, y, z; };
static SkinRows skin_rows(const device float4 *rows, uint first, uint2 hold) {
    SkinRows o = { 0, 0, 0 };
    for (uint k = 0; k < 4; k++) {
        const float much = float((hold.y >> (k * 8)) & 255) / 255;
        if (much <= 0) continue;
        const device float4 *r = rows + first + ((hold.x >> (k * 8)) & 255) * 3;
        o.x += r[0] * much; o.y += r[1] * much; o.z += r[2] * much;
    }
    return o;
}

// The corners of many figures with one skin: where their bones bring them now, and where they brought them in the picture before. `rows` begins with two times
// four numbers for each figure: the first group of 64 corners that is its own, its place in `to`, and where its bones are, now and before; and how many corners.
kernel void cs_skin(uint group [[threadgroup_position_in_grid]], uint within [[thread_index_in_threadgroup]], constant SkinJobs &j [[buffer(0)]], const device float *base [[buffer(1)]],
                    const device uint2 *holds [[buffer(2)]], const device float4 *rows [[buffer(3)]], device float *to [[buffer(4)]], device float *were [[buffer(5)]]) {
    const device uint4 *jobs = (const device uint4 *)rows;
    uint low = j.first, high = j.first + j.count;
    while (high - low > 1) { const uint k = (low + high) / 2; if (jobs[k * 2].x <= group) low = k; else high = k; }
    const uint4 mine = jobs[low * 2];
    const uint i = (group - mine.x) * 64 + within;
    if (i >= jobs[low * 2 + 1].x) return;
    const device float *c = base + i * 12;
    const float4 p = float4(c[0], c[1], c[2], 1);
    const float3 n = float3(c[3], c[4], c[5]), t = float3(c[8], c[9], c[10]);
    const SkinRows m = skin_rows(rows, mine.z, holds[i]);
    const float3 at = float3(dot(m.x, p), dot(m.y, p), dot(m.z, p));
    float3 up = float3(dot(m.x.xyz, n), dot(m.y.xyz, n), dot(m.z.xyz, n)), along = float3(dot(m.x.xyz, t), dot(m.y.xyz, t), dot(m.z.xyz, t));
    up /= max(length(up), 1e-12); along /= max(length(along), 1e-12);
    device float *o = to + (mine.y + i) * 12;
    o[0] = at.x; o[1] = at.y; o[2] = at.z; o[3] = up.x; o[4] = up.y; o[5] = up.z; o[6] = c[6]; o[7] = c[7]; o[8] = along.x; o[9] = along.y; o[10] = along.z; o[11] = c[11];
    const SkinRows w = skin_rows(rows, mine.w, holds[i]);
    device float *b = were + (mine.y + i) * 3;
    b[0] = dot(w.x, p); b[1] = dot(w.y, p); b[2] = dot(w.z, p);
}
