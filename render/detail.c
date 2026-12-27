/* Heavy models in clusters, on the graphics card. All of them share five big buffers, and all views of a picture, the
   camera and every shadow, are looked through together. What is drawn ends as one list of indices per view, model and
   material, whose number is an index of `seen` (which cluster of which item) and a vertex of that cluster. */
#include "detail.h"
#include <math.h>
#include <string.h>

enum { JOB = 4, VIEW = 36, BIN = 8, CLUSTER = 16, GROUP = 12, STRIDE = 12, COUNTS = 32, TOLD = 64 };
enum { PLACES, LOOKS, TRIANGLES, CLUSTERS, GROUPS, HEAPS };
static const uint32_t UNIT[HEAPS] = { 12, 16, 4, CLUSTER * 4, GROUP * 4 };
enum { LISTED, WAITING, SEEN, INDICES, PYRAMID, COUNTERS, BINS, JOBS, VIEWS, BUFFERS };
enum { K_GROUPS, K_GROUPS_AGAIN, K_CLUSTERS, K_CLUSTERS_AGAIN, K_SUMS, K_INDICES, K_PYRAMID, K_PYRAMID_MORE, KERNELS };
/* Places in the counters, as in detail.metal. */
enum { C_GROUPS = 0, C_INDEX = 6, C_WAIT_GROUPS = 12, C_WAIT_CLUSTERS = 15, C_USED = 22, C_SHORT = 23 };

typedef struct { uint32_t at, size; } Piece;
typedef struct { SDL_GPUBuffer *buffer; uint32_t room; Piece *free; uint32_t free_count, free_room; } Heap;
typedef struct { Piece in[HEAPS]; bool used; } Held;
typedef struct { float clip[16], size[4]; uint32_t levels[4], most[4], turn[4]; } Past;

struct Detail {
    SDL_GPUDevice *device;
    SDL_GPUComputePipeline *kernels[KERNELS];
    Heap heaps[HEAPS];
    Held *held; uint32_t held_count;
    SDL_GPUBuffer *buffers[BUFFERS]; uint32_t rooms[BUFFERS];
    SDL_GPUTransferBuffer *upload, *download; uint32_t upload_size;
    uint32_t most_groups, most_clusters, most_indices;
    uint32_t *jobs; float *views; uint32_t job_count, job_room, view_count, view_room, bins, camera_bins;
    Past past;                                              /* the depth that is in the pyramid */
    bool waits, counted, ready;                             /* a second turn comes; the counters come back; the lists of this picture are there */
};

static bool fresh_buffer(Detail *d, int which, uint32_t need, SDL_GPUBufferUsageFlags use) {
    if (d->buffers[which] && d->rooms[which] >= need) return true;
    if (d->buffers[which]) SDL_ReleaseGPUBuffer(d->device, d->buffers[which]);
    d->rooms[which] = need;
    d->buffers[which] = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = need });
    return d->buffers[which] != NULL;
}

enum { IN = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, OUT = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, SHOWN = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
       WHAT = SDL_GPU_BUFFERUSAGE_INDIRECT };

static bool lists(Detail *d) {
    return fresh_buffer(d, LISTED, d->most_groups * 2 * 16, IN | OUT) && fresh_buffer(d, WAITING, (d->most_groups + d->most_clusters) * 16, IN | OUT)
        && fresh_buffer(d, SEEN, d->most_clusters * 16, IN | OUT | SHOWN) && fresh_buffer(d, INDICES, d->most_indices * 4, OUT | SDL_GPU_BUFFERUSAGE_INDEX);
}

Detail *detail_open(uint64_t gpu, SDL_GPUDevice *device, const char *code, size_t size) {
    Detail *d = SDL_calloc(1, sizeof *d);
    if (!d) return NULL;
    d->device = device;
    static const struct { const char *name; uint32_t in, out, textures, x, y; } make[KERNELS] = {
        [K_GROUPS] = { "detail_groups", 5, 3, 0, 64, 1 }, [K_GROUPS_AGAIN] = { "detail_groups_again", 3, 3, 0, 64, 1 },
        [K_CLUSTERS] = { "detail_clusters", 5, 5, 0, 32, 1 }, [K_CLUSTERS_AGAIN] = { "detail_clusters_again", 3, 4, 0, 64, 1 },
        [K_SUMS] = { "detail_sums", 0, 2, 0, 256, 1 }, [K_INDICES] = { "detail_indices", 3, 2, 0, 128, 1 },
        [K_PYRAMID] = { "detail_pyramid", 0, 1, 1, 16, 16 }, [K_PYRAMID_MORE] = { "detail_pyramid_more", 0, 1, 0, 16, 16 } };
    bool ok = true;
    for (int k = 0; k < KERNELS && ok; k++) {
        ok = render_kernel(gpu, &d->kernels[k], &(SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)code, .code_size = size, .entrypoint = make[k].name,
            .format = SDL_GPU_SHADERFORMAT_MSL, .num_samplers = make[k].textures, .num_readonly_storage_buffers = make[k].in, .num_readwrite_storage_buffers = make[k].out,
            .num_uniform_buffers = 1, .threadcount_x = make[k].x, .threadcount_y = make[k].y, .threadcount_z = 1 });
    }
    /* Enough for a million triangles in view. They grow when a picture needs more. */
    d->most_groups = 1 << 16; d->most_clusters = 1 << 16; d->most_indices = 6 << 20;
    if (!ok) { detail_close(d); return NULL; }
    return d;
}
bool detail_use(Detail *d) {
    return lists(d) && (d->download = SDL_CreateGPUTransferBuffer(d->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = (COUNTS + TOLD * BIN) * 4 }));
}

void detail_close(Detail *d) {
    if (!d) return;
    for (int k = 0; k < KERNELS; k++) if (d->kernels[k]) SDL_ReleaseGPUComputePipeline(d->device, d->kernels[k]);
    for (int k = 0; k < HEAPS; k++) { if (d->heaps[k].buffer) SDL_ReleaseGPUBuffer(d->device, d->heaps[k].buffer); SDL_free(d->heaps[k].free); }
    for (int k = 0; k < BUFFERS; k++) if (d->buffers[k]) SDL_ReleaseGPUBuffer(d->device, d->buffers[k]);
    if (d->upload) SDL_ReleaseGPUTransferBuffer(d->device, d->upload);
    if (d->download) SDL_ReleaseGPUTransferBuffer(d->device, d->download);
    SDL_free(d->held); SDL_free(d->jobs); SDL_free(d->views);
    SDL_free(d);
}

/* ---- the models ---- */

static bool give_back(Heap *h, Piece p) {
    if (p.size == 0) return true;
    uint32_t k = 0;
    while (k < h->free_count && h->free[k].at < p.at) k++;
    bool before = k > 0 && h->free[k - 1].at + h->free[k - 1].size == p.at, after = k < h->free_count && p.at + p.size == h->free[k].at;
    if (before && after) {
        h->free[k - 1].size += p.size + h->free[k].size;
        memmove(h->free + k, h->free + k + 1, (--h->free_count - k) * sizeof *h->free);
    } else if (before) h->free[k - 1].size += p.size;
    else if (after) { h->free[k].at = p.at; h->free[k].size += p.size; }
    else {
        if (h->free_count == h->free_room) {
            Piece *more = SDL_realloc(h->free, (h->free_room * 2 + 16) * sizeof *more);
            if (!more) return false;
            h->free = more; h->free_room = h->free_room * 2 + 16;
        }
        memmove(h->free + k + 1, h->free + k, (h->free_count++ - k) * sizeof *h->free);
        h->free[k] = p;
    }
    return true;
}

/* Finds room for `size` things in heap `k`. A heap that is too small moves to a bigger buffer. */
static bool find_room(Detail *d, int k, uint32_t size, Piece *out) {
    Heap *h = &d->heaps[k];
    for (int turn = 0; turn < 2; turn++) {
        for (uint32_t i = 0; i < h->free_count; i++) if (h->free[i].size >= size) {
            *out = (Piece){ h->free[i].at, size };
            h->free[i].at += size; h->free[i].size -= size;
            if (h->free[i].size == 0) memmove(h->free + i, h->free + i + 1, (--h->free_count - i) * sizeof *h->free);
            return true;
        }
        /* Models come one after another, and each time all that is there is copied: so it grows by a half, and by no more than 8 MB more than is needed. */
        uint64_t room = (uint64_t)h->room + SDL_max(size, SDL_min(h->room / 2, (8u << 20) / UNIT[k]));
        if (room * UNIT[k] > UINT32_MAX) return SDL_SetError("the detailed models are too big for this graphics card");
        SDL_GPUBuffer *more = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .usage = k <= LOOKS ? SHOWN : IN, .size = (uint32_t)room * UNIT[k] });
        SDL_GPUCommandBuffer *c = more ? SDL_AcquireGPUCommandBuffer(d->device) : NULL;
        if (!c) { if (more) SDL_ReleaseGPUBuffer(d->device, more); return false; }
        if (h->buffer) {
            SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
            SDL_CopyGPUBufferToBuffer(p, &(SDL_GPUBufferLocation){ h->buffer, 0 }, &(SDL_GPUBufferLocation){ more, 0 }, h->room * UNIT[k], false);
            SDL_EndGPUCopyPass(p);
        }
        if (!SDL_SubmitGPUCommandBuffer(c)) { SDL_ReleaseGPUBuffer(d->device, more); return false; }
        if (h->buffer) SDL_ReleaseGPUBuffer(d->device, h->buffer);
        h->buffer = more;
        Piece grown = { h->room, (uint32_t)room - h->room };
        h->room = (uint32_t)room;
        if (!give_back(h, grown)) return false;
    }
    return SDL_SetError("no room for a detailed model");
}

/* A direction as a point on an unfolded octahedron, both from -1 to 1. */
static void fold(const float *n, float *x, float *y) {
    float l = fabsf(n[0]) + fabsf(n[1]) + fabsf(n[2]);
    if (!(l > 0)) { *x = *y = 0; return; }
    float a = n[0] / l, b = n[1] / l;
    *x = n[2] >= 0 ? a : (1 - fabsf(b)) * (a >= 0 ? 1.0f : -1.0f);
    *y = n[2] >= 0 ? b : (1 - fabsf(a)) * (b >= 0 ? 1.0f : -1.0f);
}

typedef struct { int16_t normal[2]; uint16_t tangent[2]; float uv[2]; } Look;

static Look look_of(const float *v) {
    Look l;
    float x, y;
    fold(v + 3, &x, &y);
    l.normal[0] = (int16_t)lrintf(x * 32767); l.normal[1] = (int16_t)lrintf(y * 32767);
    fold(v + 8, &x, &y);
    l.tangent[0] = (uint16_t)(((uint32_t)lrintf((x + 1) * 32767) & 0xfffe) | (v[11] < 0)); l.tangent[1] = (uint16_t)lrintf((y + 1) * 32767);
    l.uv[0] = v[6]; l.uv[1] = v[7];
    return l;
}

void detail_pack(const float *v, const uint32_t *refs, size_t n, void *out) {
    float *places = out;
    Look *looks = (Look *)((char *)out + n * UNIT[PLACES]);
    for (size_t i = 0; i < n; i++) { const float *p = v + (size_t)refs[i] * STRIDE; memcpy(places + i * 3, p, 12); looks[i] = look_of(p); }
}

uint32_t detail_send(uint64_t gpu, const DetailLists *l, uint32_t *first_group) {
    Detail **at = render_detail_of(gpu), *d = at ? *at : NULL;
    if (!d) return 0;
    const size_t rn = l->corners_n, tn = l->triangles_n, cn = l->clusters_n, gn = l->groups_n;
    if (cn % CLUSTER || gn % GROUP || !rn || !tn || !cn || !gn || (rn | tn) > 1u << 28) return render_refuse("the detail does not fit together");
    uint32_t counts[HEAPS] = { (uint32_t)rn, (uint32_t)rn, (uint32_t)tn, (uint32_t)(cn / CLUSTER), (uint32_t)(gn / GROUP) };
    for (uint32_t i = 0; i < counts[CLUSTERS]; i++) {
        const uint32_t *c = l->clusters + (size_t)i * CLUSTER;
        if ((uint64_t)c[10] + (c[12] >> 16) > rn || (uint64_t)c[11] + (c[12] & 0xffff) > tn || (c[12] & 0xffff) > 128 || c[13] >= l->parts_n) return render_refuse("the detail does not fit together");
    }
    for (uint32_t i = 0; i < counts[GROUPS]; i++) if ((uint64_t)l->groups[i * GROUP + 9] + l->groups[i * GROUP + 10] > counts[CLUSTERS]) return render_refuse("the detail does not fit together");
    Held h = { .used = true };
    uint64_t total = 0;
    for (int k = 0; k < HEAPS; k++) total += (uint64_t)counts[k] * UNIT[k];
    if (total > UINT32_MAX) return render_refuse("the detailed model is too big");
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(d->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = (uint32_t)total });
    char *to = t ? SDL_MapGPUTransferBuffer(d->device, t, false) : NULL;
    bool ok = to != NULL;
    for (int k = 0; k < HEAPS && ok; k++) ok = find_room(d, k, counts[k], &h.in[k]);
    if (ok) {
        memcpy(to, l->packed, rn * DETAIL_CORNER);
        char *next = to + rn * DETAIL_CORNER;
        memcpy(next, l->triangles, tn * 4);
        next += tn * 4;
        for (uint32_t i = 0; i < counts[CLUSTERS]; i++, next += CLUSTER * 4) {
            uint32_t c[CLUSTER];
            memcpy(c, l->clusters + (size_t)i * CLUSTER, sizeof c);
            if (l->two_sided[c[13]]) c[9] = 127u << 24;      /* its backs are seen too */
            c[10] += h.in[PLACES].at; c[11] += h.in[TRIANGLES].at;
            memcpy(next, c, sizeof c);
        }
        for (uint32_t i = 0; i < counts[GROUPS]; i++, next += GROUP * 4) {
            uint32_t g[GROUP];
            memcpy(g, l->groups + (size_t)i * GROUP, sizeof g);
            g[9] += h.in[CLUSTERS].at;
            memcpy(next, g, sizeof g);
        }
        /* The two streams of a vertex have to be at the same places. */
        ok = h.in[PLACES].at == h.in[LOOKS].at || SDL_SetError("the detailed models are in disorder");
    }
    if (to) SDL_UnmapGPUTransferBuffer(d->device, t);
    SDL_GPUCommandBuffer *c = ok ? SDL_AcquireGPUCommandBuffer(d->device) : NULL;
    if (c) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        uint32_t from = 0;
        for (int k = 0; k < HEAPS; k++) {
            uint32_t n = counts[k] * UNIT[k];
            SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, from }, &(SDL_GPUBufferRegion){ d->heaps[k].buffer, h.in[k].at * UNIT[k], n }, false);
            from += n;
        }
        SDL_EndGPUCopyPass(p);
        ok = SDL_SubmitGPUCommandBuffer(c);
    } else ok = false;
    if (t) SDL_ReleaseGPUTransferBuffer(d->device, t);
    uint32_t id = 0;
    if (ok) {
        while (id < d->held_count && d->held[id].used) id++;
        if (id == d->held_count) {
            Held *more = SDL_realloc(d->held, (id * 2 + 8) * sizeof *more);
            if (more) { SDL_memset(more + id, 0, (id + 8) * sizeof *more); d->held = more; d->held_count = id * 2 + 8; } else ok = false;
        }
    }
    if (!ok) { for (int k = 0; k < HEAPS; k++) give_back(&d->heaps[k], h.in[k]); return render_refuse("the detailed model"); }
    d->held[id] = h;
    *first_group = h.in[GROUPS].at;
    return id + 1;
}

/* The lists of `asset.Detail`. `two_sided` has a number per part. `first_group` is where its groups are. Answers an id, or 0. */
uint32_t render_detail_put(uint64_t gpu, const float *v, size_t vn, const uint32_t *refs, size_t rn, const uint32_t *triangles, size_t tn,
                           const uint32_t *clusters, size_t cn, const uint32_t *groups, size_t gn, const uint32_t *two_sided, size_t sn, uint32_t *first_group, size_t fn) {
    if (vn % STRIDE || !rn || fn != 1) return render_refuse("the detail does not fit together");
    for (size_t i = 0; i < rn; i++) if (refs[i] >= vn / STRIDE) return render_refuse("the detail does not fit together");
    void *packed = SDL_malloc(rn * DETAIL_CORNER);
    if (!packed) return render_refuse("memory for the detailed model");
    detail_pack(v, refs, rn, packed);
    const uint32_t id = detail_send(gpu, &(DetailLists){ packed, triangles, clusters, groups, two_sided, rn, tn, cn, gn, sn }, first_group);
    SDL_free(packed);
    return id;
}

void render_detail_free(uint64_t gpu, uint32_t id) {
    Detail **at = render_detail_of(gpu), *d = at ? *at : NULL;
    if (!d || id == 0 || id > d->held_count || !d->held[id - 1].used) return;
    for (int k = 0; k < HEAPS; k++) give_back(&d->heaps[k], d->held[id - 1].in[k]);
    d->held[id - 1].used = false;
}

/* ---- one picture ---- */

/* What the next `render_frame` looks through. `jobs` and `views` as in detail.metal. The first `camera_bins` bins are the camera's. */
uint32_t render_detail_jobs(uint64_t gpu, const uint32_t *jobs, size_t jn, const float *views, size_t vn, uint32_t bins, uint32_t camera_bins) {
    Detail **at = render_detail_of(gpu), *d = at ? *at : NULL;
    if (!d) return 0;
    d->job_count = 0;
    if (jn % JOB || vn % VIEW || camera_bins > bins || bins >= 1u << 23 || vn / VIEW > 256) return render_refuse("the lists of detail do not fit together");
    if (jn > d->job_room) {
        uint32_t *more = SDL_realloc(d->jobs, jn * 8);
        if (!more) return render_refuse("memory");
        d->jobs = more; d->job_room = (uint32_t)jn * 2;
    }
    if (vn > d->view_room) {
        float *more = SDL_realloc(d->views, vn * 8);
        if (!more) return render_refuse("memory");
        d->views = more; d->view_room = (uint32_t)vn * 2;
    }
    for (size_t k = 0; k < jn; k += JOB) if ((jobs[k + 3] & 255) >= vn / VIEW || (uint64_t)jobs[k + 1] + (jobs[k + 3] >> 8 & 255) > d->heaps[GROUPS].room || jobs[k + 2] >= bins)
        return render_refuse("the lists of detail do not fit together");
    if (jn) memcpy(d->jobs, jobs, jn * 4);
    if (vn) memcpy(d->views, views, vn * 4);
    d->job_count = (uint32_t)(jn / JOB); d->view_count = (uint32_t)(vn / VIEW);
    d->bins = bins; d->camera_bins = camera_bins;
    return 1;
}

typedef struct { int kernel; int out[5], outs; SDL_GPUBuffer *in[5]; int ins; } Step;

static SDL_GPUComputePass *begin(Detail *d, SDL_GPUCommandBuffer *c, const Step *s) {
    SDL_GPUStorageBufferReadWriteBinding rw[5] = { 0 };
    for (int i = 0; i < s->outs; i++) rw[i] = (SDL_GPUStorageBufferReadWriteBinding){ .buffer = d->buffers[s->out[i]] };
    SDL_PushGPUComputeUniformData(c, 0, &d->past, sizeof d->past);
    SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, rw, (Uint32)s->outs);
    if (!p) return NULL;
    SDL_BindGPUComputePipeline(p, d->kernels[s->kernel]);
    if (s->ins) SDL_BindGPUComputeStorageBuffers(p, 0, s->in, (Uint32)s->ins);
    return p;
}
/* `counter`: where in the counters the number of thread groups is, or -1 for `groups` of them. */
static bool step(Detail *d, SDL_GPUCommandBuffer *c, const Step *s, int counter, uint32_t groups) {
    SDL_GPUComputePass *p = begin(d, c, s);
    if (!p) return false;
    if (counter >= 0) SDL_DispatchGPUComputeIndirect(p, d->buffers[COUNTERS], (Uint32)counter * 4); else SDL_DispatchGPUCompute(p, groups, 1, 1);
    SDL_EndGPUComputePass(p);
    return true;
}

/* From groups to indices, for this turn. */
static bool clusters_to_indices(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *instances) {
    SDL_GPUBuffer **b = d->buffers;
    int turn = (int)d->past.turn[0];
    if (!step(d, c, &(Step){ K_CLUSTERS, { COUNTERS, LISTED, WAITING, SEEN, BINS }, 5, { d->heaps[GROUPS].buffer, d->heaps[CLUSTERS].buffer, instances, b[VIEWS], b[PYRAMID] }, 5 },
        C_GROUPS + turn * 3, 0)) return false;
    if (turn && !step(d, c, &(Step){ K_CLUSTERS_AGAIN, { COUNTERS, WAITING, SEEN, BINS }, 4, { d->heaps[CLUSTERS].buffer, instances, b[PYRAMID] }, 3 }, C_WAIT_CLUSTERS, 0)) return false;
    return step(d, c, &(Step){ K_SUMS, { COUNTERS, BINS }, 2, { 0 }, 0 }, -1, 1)
        && step(d, c, &(Step){ K_INDICES, { BINS, INDICES }, 2, { d->heaps[TRIANGLES].buffer, b[COUNTERS], b[SEEN] }, 3 }, C_INDEX + turn * 3, 0);
}

/* The jobs of a view are next to each other. */
uint32_t detail_asked(const Detail *d, uint32_t view, const uint32_t **jobs, const float **numbers) {
    uint32_t from = 0, n = 0;
    while (from < d->job_count && (d->jobs[from * JOB + 3] & 255) != view) from++;
    while (from + n < d->job_count && (d->jobs[(from + n) * JOB + 3] & 255) == view) n++;
    *jobs = n ? d->jobs + from * JOB : NULL;
    *numbers = view < d->view_count ? d->views + view * VIEW : NULL;
    return n;
}

void detail_leave(Detail *d, uint32_t view) {
    const uint32_t *jobs; const float *numbers;
    const uint32_t n = detail_asked(d, view, &jobs, &numbers);
    if (!n) return;
    const size_t from = (size_t)(jobs - d->jobs), rest = (size_t)d->job_count * JOB - from - (size_t)n * JOB;
    memmove(d->jobs + from, d->jobs + from + (size_t)n * JOB, rest * 4);
    d->job_count -= n;
}

bool detail_cull(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *instances, const float *clip, uint32_t w, uint32_t h, bool hide) {
    d->waits = d->counted = d->ready = false;
    if (!d->job_count) return true;
    if (!lists(d)) return false;
    /* The pyramid of the last picture still fits when the size is the same. */
    uint32_t wide = 1, high = 1, levels = 1, cells = 0;
    while (wide * 4 < w) wide *= 2;
    while (high * 4 < h) high *= 2;
    while (levels < 9 && wide >> levels && high >> levels) levels++;
    for (uint32_t k = 0; k < levels; k++) cells += (wide >> k) * (high >> k);
    if (d->rooms[PYRAMID] < cells * 4 || d->past.levels[0] != wide || d->past.levels[1] != high) d->past.levels[3] = 0;
    if (!fresh_buffer(d, PYRAMID, cells * 4, IN | OUT)) return false;
    if (d->past.levels[3] == 0) { memcpy(d->past.clip, clip, 64); d->past.size[0] = (float)w; d->past.size[1] = (float)h; }
    d->past.levels[0] = wide; d->past.levels[1] = high; d->past.levels[2] = levels;
    memcpy(d->past.most, (uint32_t[4]){ d->most_groups, d->most_clusters, d->most_indices, d->bins }, 16);
    memcpy(d->past.turn, (uint32_t[4]){ 0, d->camera_bins, 0, 0 }, 16);
    hide = hide && d->camera_bins;

    uint32_t bins = d->bins + d->camera_bins, sizes[4] = { COUNTS * 4, bins * BIN * 4, d->job_count * JOB * 4, d->view_count * VIEW * 4 }, total = 0;
    static const int into[4] = { COUNTERS, BINS, JOBS, VIEWS };
    for (int k = 0; k < 4; k++) {
        total += sizes[k];
        if (d->rooms[into[k]] < sizes[k] && !fresh_buffer(d, into[k], sizes[k] + sizes[k] / 2, IN | (k < 2 ? OUT | WHAT : 0))) return false;
    }
    if (d->upload_size < total) {
        if (d->upload) SDL_ReleaseGPUTransferBuffer(d->device, d->upload);
        d->upload_size = total + total / 2;
        d->upload = SDL_CreateGPUTransferBuffer(d->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = d->upload_size });
        if (!d->upload) { d->upload_size = 0; return false; }
    }
    char *at = SDL_MapGPUTransferBuffer(d->device, d->upload, true);
    if (!at) return false;
    uint32_t counts[COUNTS] = { 0 };
    for (int k = 0; k < 18; k += 3) counts[k + 1] = counts[k + 2] = 1;
    memcpy(at, counts, sizeof counts);
    memset(at + sizes[0], 0, sizes[1]);
    for (uint32_t k = 0; k < bins; k++) ((uint32_t *)(at + sizes[0]))[k * BIN + 1] = 1;
    memcpy(at + sizes[0] + sizes[1], d->jobs, sizes[2]);
    memcpy(at + sizes[0] + sizes[1] + sizes[2], d->views, sizes[3]);
    /* Without a second turn nothing may wait for it. */
    if (!hide) for (uint32_t k = 0; k < d->view_count; k++) ((uint32_t *)(at + sizes[0] + sizes[1] + sizes[2]))[k * VIEW + 33] &= ~2u;
    SDL_UnmapGPUTransferBuffer(d->device, d->upload);
    SDL_GPUCopyPass *p = render_sends(c);
    uint32_t from = 0;
    for (int k = 0; k < 4; k++) {
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ d->upload, from }, &(SDL_GPUBufferRegion){ d->buffers[into[k]], 0, sizes[k] }, false);
        from += sizes[k];
    }
    render_sent(p);

    SDL_GPUBuffer **b = d->buffers;
    if (!step(d, c, &(Step){ K_GROUPS, { COUNTERS, LISTED, WAITING }, 3, { b[JOBS], d->heaps[GROUPS].buffer, instances, b[VIEWS], b[PYRAMID] }, 5 }, -1, d->job_count)) return false;
    if (!clusters_to_indices(d, c, instances)) return false;
    d->ready = true;
    d->waits = hide;
    if (hide) memcpy(d->past.clip, clip, 64), d->past.size[0] = (float)w, d->past.size[1] = (float)h;
    return true;
}

bool detail_waits(const Detail *d) { return d && d->waits; }

static bool pyramid(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUTexture *depth, SDL_GPUSampler *any) {
    d->past.levels[3] = 1;
    SDL_GPUComputePass *p = begin(d, c, &(Step){ K_PYRAMID, { PYRAMID }, 1, { 0 }, 0 });
    if (!p) return false;
    SDL_BindGPUComputeSamplers(p, 0, &(SDL_GPUTextureSamplerBinding){ depth, any }, 1);
    SDL_DispatchGPUCompute(p, ((uint32_t)d->past.size[0] + 63) / 64, ((uint32_t)d->past.size[1] + 63) / 64, 1);
    SDL_EndGPUComputePass(p);
    if (d->past.levels[2] > 5) {
        p = begin(d, c, &(Step){ K_PYRAMID_MORE, { PYRAMID }, 1, { 0 }, 0 });
        if (!p) return false;
        SDL_DispatchGPUCompute(p, (d->past.levels[0] / 16 + 15) / 16, (d->past.levels[1] / 16 + 15) / 16, 1);
        SDL_EndGPUComputePass(p);
    }
    return true;
}

bool detail_again(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *instances, SDL_GPUTexture *depth, SDL_GPUSampler *any) {
    if (!d->waits) return true;
    d->past.turn[0] = 1;
    return pyramid(d, c, depth, any) && step(d, c, &(Step){ K_GROUPS_AGAIN, { COUNTERS, LISTED, WAITING }, 3, { d->heaps[GROUPS].buffer, instances, d->buffers[PYRAMID] }, 3 }, C_WAIT_GROUPS, 0)
        && clusters_to_indices(d, c, instances);
}

bool detail_afresh(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *instances, SDL_GPUTexture *depth, SDL_GPUSampler *any) {
    float clip[16];
    memcpy(clip, d->past.clip, 64);
    if (!pyramid(d, c, depth, any) || !detail_cull(d, c, instances, clip, (uint32_t)d->past.size[0], (uint32_t)d->past.size[1], true)) return false;
    d->waits = false;
    return true;
}

void detail_bind(Detail *d, SDL_GPURenderPass *r) {
    if (!d->ready) return;
    SDL_GPUBuffer *b[DETAIL_BUFFERS] = { d->buffers[SEEN], d->heaps[PLACES].buffer, d->heaps[LOOKS].buffer };
    SDL_BindGPUVertexStorageBuffers(r, DETAIL_SLOT, b, DETAIL_BUFFERS);
    SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ d->buffers[INDICES], 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
}

void detail_draw(Detail *d, SDL_GPURenderPass *r, uint32_t bin, DetailTurn turn) {
    if (!d->ready || bin >= d->bins) return;
    if (turn != DETAIL_SECOND) SDL_DrawGPUIndexedPrimitivesIndirect(r, d->buffers[BINS], bin * BIN * 4, 1);
    if (turn != DETAIL_FIRST && bin < d->camera_bins && d->past.turn[0]) SDL_DrawGPUIndexedPrimitivesIndirect(r, d->buffers[BINS], (d->bins + bin) * BIN * 4, 1);
}

static uint32_t told(const Detail *d) { return d->bins + d->camera_bins < TOLD ? d->bins + d->camera_bins : TOLD; }

void detail_count(Detail *d, SDL_GPUCommandBuffer *c) {
    if (!d->ready) return;
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    SDL_DownloadFromGPUBuffer(p, &(SDL_GPUBufferRegion){ d->buffers[COUNTERS], 0, COUNTS * 4 }, &(SDL_GPUTransferBufferLocation){ d->download, 0 });
    if (SDL_getenv("RENDER_DETAIL")) SDL_DownloadFromGPUBuffer(p, &(SDL_GPUBufferRegion){ d->buffers[BINS], 0, told(d) * BIN * 4 }, &(SDL_GPUTransferBufferLocation){ d->download, COUNTS * 4 });
    SDL_EndGPUCopyPass(p);
    d->counted = true;
}

bool detail_short(Detail *d) {
    if (!d->counted) return false;
    d->counted = false;
    const uint32_t *n = SDL_MapGPUTransferBuffer(d->device, d->download, false);
    if (!n) return false;
    const uint32_t missing = n[C_SHORT], need = n[C_USED];
    if (SDL_getenv("RENDER_DETAIL")) {
        SDL_Log("detail: %u jobs, groups %u + %u, hidden groups %u clusters %u, clusters %u, triangles %u, short %u", d->job_count, n[0], n[3], n[18], n[19], n[20], n[22] / 3, missing);
        for (uint32_t k = 0; k < told(d); k++) SDL_Log("  list %u%s: %u triangles", k, k < d->camera_bins ? " camera" : k < d->bins ? "" : " camera again", n[COUNTS + k * BIN] / 3);
    }
    SDL_UnmapGPUTransferBuffer(d->device, d->download);
    bool longer = false;
    if (missing & 1 && d->most_groups < 1u << 22) { d->most_groups *= 2; longer = true; }
    if ((missing & 1 || missing & 2) && d->most_clusters < 1u << 23) { d->most_clusters *= 2; longer = true; }
    /* As many as there would have been and a quarter more, in whole millions. */
    if (missing & 4 && d->most_indices < 192u << 20) { d->most_indices = SDL_clamp((need + need / 4) >> 20, (d->most_indices >> 20) + 1, 192u) << 20; longer = true; }
    return longer;
}
