/* Flocks on the graphics card. They live in steps of a 30th of a second, whatever the window does. The step after the one that is shown is worked out in the
   pictures before it is needed, a share in each, so that no picture takes longer than the others. */
#include "flock.h"
#include "many.h"
#include <math.h>
#include <string.h>

enum { K_COUNT, K_SUMS, K_BLOCKS, K_FIRSTS, K_PUT, K_SORT, K_MOVE, K_BEGIN, K_SHOW, K_TELL, KERNELS };
enum { AT, GO = 4, NUMBERS = 8, CELLS, FIRST, SUMS, SLOT, ORDER, SUMMED, BUFFERS };      /* AT and GO: the beginning and the end of the step that is shown, and of the next */
enum { BLOCK = 512, STEPS = 30, MOST_STEPS = 4, WARM = 6, NONE = 0xffffffff };
enum { TOLD = 5, TOLD_N = 8 };                               /* as in many_own.h, and how many numbers the game gets about each flock */

typedef struct {                                             /* as `Flock` in flock.metal */
    float home[4], how[4], rules[4], turns[4], wave[4], limits[4], pace[4], cell[4];
    uint32_t what[4], grid[4];
    float leads[4][4], calls[4][4], hunts[16][4], path[4][4];
} Numbers;
typedef struct { FlockIs is; bool on, born; uint32_t lived; float time, was_player[3], player_way[3]; } Keep;     /* lived: steps */

struct Flocks {
    SDL_GPUDevice *device;
    SDL_GPUComputePipeline *kernels[KERNELS];
    SDL_GPUBuffer *buffers[BUFFERS]; uint32_t rooms[BUFFERS];
    SDL_GPUTransferBuffer *send; uint32_t send_size;
    Keep keeps[FLOCKS];
    uint32_t now, shown_n, next_n, done, cells_n, set;      /* now: 0 or 2, the pair that is shown; how many are in it and in the next, and how many of those have moved; which numbers those need */
    double clock; int64_t step;                             /* seconds, and the step that the shown pair begins with */
    bool any, live;                                         /* live: they went on picture after picture */
    FlockIs is[FLOCKS]; uint32_t n;                         /* of this picture */
    FlockScare scares[FLOCK_SCARES]; uint32_t scares_n;
    struct { uint32_t id; float place[3], way[3]; } known[FLOCK_SCARES]; uint32_t known_n;      /* where those were, and how they move */
    float (*crowns)[4]; uint32_t crowns_n, crowns_at;       /* the grid of all crowns as the card gets it, how long, and where it lies behind the numbers of this step */
    SDL_GPUBuffer *world[4]; bool solid;                    /* what is in the way, and whether there is anything */
    SDL_GPUTransferBuffer *download;                        /* what is summed up about them, TOLD times */
    struct { bool on; uint32_t tag[FLOCKS]; float home[FLOCKS][4]; } asked[TOLD], summed;       /* whose sums those are; tag 0: nobody */
    struct { uint32_t tag, n[TOLD_N]; } told[FLOCKS]; uint32_t told_n;
    struct Flocks *other; bool lent;                        /* for a picture of other flocks while the window goes on with its own. It has only borrowed the kernels and the crowns */
};

static bool room(Flocks *f, int which, uint64_t need, bool zero) {
    if (f->buffers[which] && f->rooms[which] >= need) return true;
    if (need > UINT32_MAX) return SDL_SetError("too many in a flock for this graphics card");
    if (f->buffers[which]) SDL_ReleaseGPUBuffer(f->device, f->buffers[which]);
    f->rooms[which] = (uint32_t)need;
    f->buffers[which] = SDL_CreateGPUBuffer(f->device, &(SDL_GPUBufferCreateInfo){ .usage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, .size = (uint32_t)need });
    if (!f->buffers[which] || !zero) return f->buffers[which] != NULL;
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(f->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = (uint32_t)need });
    void *at = t ? SDL_MapGPUTransferBuffer(f->device, t, false) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (at) { memset(at, 0, need); SDL_UnmapGPUTransferBuffer(f->device, t); c = SDL_AcquireGPUCommandBuffer(f->device); }
    if (c) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, 0 }, &(SDL_GPUBufferRegion){ f->buffers[which], 0, (uint32_t)need }, false);
        SDL_EndGPUCopyPass(p);
    }
    const bool ok = c && SDL_SubmitGPUCommandBuffer(c);
    if (t) SDL_ReleaseGPUTransferBuffer(f->device, t);
    return ok;
}

Flocks *flock_open(SDL_GPUDevice *device, const char *code, size_t size) {
    Flocks *f = SDL_calloc(1, sizeof *f);
    if (!f) return NULL;
    f->device = device;
    static const struct { const char *name; uint32_t in, out, x; } make[KERNELS] = {
        [K_COUNT] = { "flock_count", 2, 2, 256 }, [K_SUMS] = { "flock_sums", 0, 3, BLOCK }, [K_BLOCKS] = { "flock_blocks", 0, 1, 32 }, [K_FIRSTS] = { "flock_firsts", 1, 1, 256 },
        [K_PUT] = { "flock_put", 4, 1, 256 }, [K_SORT] = { "flock_sort", 5, 2, 256 }, [K_MOVE] = { "flock_move", 8, 2, 64 }, [K_BEGIN] = { "flock_begin", 5, 2, 64 }, [K_SHOW] = { "flock_show", 4, 1, 256 },
        [K_TELL] = { "flock_tell", 2, 1, 256 } };
    for (int k = 0; k < KERNELS; k++) {
        f->kernels[k] = SDL_CreateGPUComputePipeline(device, &(SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)code, .code_size = size, .entrypoint = make[k].name,
            .format = SDL_GPU_SHADERFORMAT_MSL, .num_readonly_storage_buffers = make[k].in, .num_readwrite_storage_buffers = make[k].out,
            .num_uniform_buffers = 1, .threadcount_x = make[k].x, .threadcount_y = 1, .threadcount_z = 1 });
        if (!f->kernels[k]) { flock_close(f); return NULL; }
    }
    return f;
}
void flock_close(Flocks *f) {
    if (!f) return;
    flock_close(f->other);
    for (int k = 0; k < KERNELS && !f->lent; k++) if (f->kernels[k]) SDL_ReleaseGPUComputePipeline(f->device, f->kernels[k]);
    for (int k = 0; k < BUFFERS; k++) if (f->buffers[k]) SDL_ReleaseGPUBuffer(f->device, f->buffers[k]);
    if (f->send) SDL_ReleaseGPUTransferBuffer(f->device, f->send);
    if (f->download) SDL_ReleaseGPUTransferBuffer(f->device, f->download);
    if (!f->lent) SDL_free(f->crowns);
    SDL_free(f);
}
/* After a picture that could not be finished: all begin again. */
void flock_forget(Flocks *f) { if (f) { memset(f->keeps, 0, sizeof f->keeps); f->any = f->live = f->summed.on = false; f->known_n = f->told_n = 0; } }

/* One kernel over `n` threads. `list`: buffers that are read, then those that are written, -1 at the end of each. */
static bool run(Flocks *f, SDL_GPUCommandBuffer *c, int kernel, const void *uniform, uint32_t bytes, const int *in, const int *out, SDL_GPUBuffer *other, uint32_t groups) {
    if (!groups) return true;
    SDL_GPUStorageBufferReadWriteBinding rw[4] = { 0 };
    SDL_GPUBuffer *ro[8];
    uint32_t outs = 0, ins = 0;
    for (; out[outs] != -1; outs++) rw[outs].buffer = f->buffers[out[outs]];
    if (other) rw[outs++].buffer = other;
    for (; in[ins] != -1; ins++) ro[ins] = f->buffers[in[ins]];
    if (kernel == K_MOVE || kernel == K_BEGIN) for (int k = 0; k < 4; k++) ro[ins++] = f->solid ? f->world[k] : f->buffers[NUMBERS];
    SDL_PushGPUComputeUniformData(c, 0, uniform, bytes);
    SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, rw, outs);
    if (!p) return false;
    SDL_BindGPUComputePipeline(p, f->kernels[kernel]);
    if (ins) SDL_BindGPUComputeStorageBuffers(p, 0, ro, ins);
    SDL_DispatchGPUCompute(p, groups, 1, 1);
    SDL_EndGPUComputePass(p);
    return true;
}
#define LIST(...) (const int[]){ __VA_ARGS__ __VA_OPT__(,) -1 }

/* A number from 0 to 1 that belongs to `seed` and `n`, as many_chance. */
static uint32_t mixed(uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ x >> 16; }
static double chance(uint32_t seed, uint32_t n) { return (mixed(seed + n * 0x9e3779b9u) >> 8) / 16777216.0; }
/* A way that never repeats and stays between -1 and 1. */
static double wander(uint32_t seed, uint32_t n, double t) {
    const double a = 0.7 + 0.6 * chance(seed, n), b = a * 1.618;
    return 0.6 * sin(a * t + chance(seed, n + 1) * 6.2831853) + 0.4 * sin(b * t + chance(seed, n + 2) * 6.2831853);
}

/* Where leader `i` is after `t` seconds: they never come by the same way again. */
static void leader(const FlockIs *q, uint32_t i, double t, double far, double r, float *out) {
    const uint32_t seed = mixed(q->seed), s = mixed(seed + i * 77 + 1);
    if (q->flags & FLOCK_LINES) {                            /* a large round, always as fast as they fly, at a height of its own */
        const double wide = q->around * (0.92 - 0.16 * i), a = (chance(seed, 4) + i * 0.23) * 6.2831853 + (chance(seed, 5) < 0.5 ? -t : t) * q->speed / wide;
        const double up = ((i * 0.37 - (int)(i * 0.37)) - 0.4 + 0.25 * sin(t * 0.05 + chance(s, 1) * 6.2831853)) * q->around / SDL_max(q->flat, 1.0f);
        out[0] = q->place[0] + (float)(cos(a) * wide); out[2] = q->place[2] + (float)(sin(a) * wide);
        out[1] = SDL_clamp(q->place[1] + (float)up, q->low + q->space, SDL_max(q->high - q->space, q->low + q->space));
        return;
    }
    const double apart = i ? 0.55 : 0, a = q->speed * 0.36 / far;
    double at[3];
    for (int d = 0; d < 3; d++) at[d] = wander(seed, 10 + (uint32_t)d * 3, t * a) * (1 - apart * 0.6) + apart * wander(s, 20 + (uint32_t)d * 3, t * a * 1.3);
    const double high = q->flags & FLOCK_CLIMBS ? 1 : q->flags & FLOCK_WALKS ? 0 : 0.3, own = SDL_min(r * 0.5 / SDL_max(q->flat, 1.0f), (q->high - q->low) * 0.4);
    for (int d = 0; d < 3; d++) out[d] = q->place[d] + (float)(at[d] * far * (d == 1 ? high : 1));
    if (!(q->flags & FLOCK_WALKS)) out[1] = SDL_clamp(out[1], q->low + (float)own, q->high - (float)own);
}

/* What one flock is like in the step that begins `lived` steps after its beginning. */
static void numbers(const Flocks *f, Numbers *n, const Keep *k, uint32_t *cells) {
    const FlockIs *q = &k->is;
    const double t = (double)k->lived / STEPS;
    const uint32_t seed = mixed(q->seed);
    memset(n, 0, sizeof *n);
    if (!k->on || !k->born) return;
    uint32_t all = 9;
    while (all < 21 && 1u << all < q->count) all++;
    const uint32_t y = (all - 1) / 3, x = (all - y + 1) / 2, z = all - x - y;
    memcpy(n->grid, (uint32_t[4]){ *cells, x, y, z }, 16);
    *cells += 1u << all;
    const bool lines = q->flags & FLOCK_LINES;
    const uint32_t leads = lines ? SDL_min((q->count + 24) / 25, 4) : q->count < 200 ? 1 : 3;
    memcpy(n->what, (uint32_t[4]){ q->count, q->seed, q->flags, leads }, 16);
    memcpy(n->home, (float[4]){ q->place[0], q->place[1], q->place[2], q->around }, 16);
    memcpy(n->how, (float[4]){ q->speed, q->space, 1.0f / STEPS, (float)t }, 16);
    memcpy(n->rules, (float[4]){ q->apart, q->same, q->together, q->follow }, 16);
    memcpy(n->turns, (float[4]){ q->turn, q->roll, q->level, q->own }, 16);
    memcpy(n->wave, (float[4]){ q->passes, q->lasts, q->rests, q->swerves }, 16);
    const bool walks = q->flags & FLOCK_WALKS;
    const float far_off = hypotf(q->player[0] - q->place[0], q->player[2] - q->place[2]);
    const bool chase = q->flags & FLOCK_CHASE && q->player[3] > 0 && far_off < q->around * 1.25f + 2;
    memcpy(n->limits, (float[4]){ q->low, q->high, walks ? 0.05f : q->flat, q->size }, 16);
    memcpy(n->pace, (float[4]){ q->slowest, q->fastest, q->sees, q->size * 0.5f }, 16);
    /* Whom they flee from: the player, and of the others the nearest. */
    uint32_t hunts = 0;
    if (q->player[3] > 0 && !(q->flags & FLOCK_CHASE) && q->near > 0) {
        memcpy(n->hunts[0], (float[4]){ q->player[0], q->player[1], q->player[2], q->near }, 16);
        memcpy(n->hunts[1], k->player_way, 12);
        hunts = 1;
    }
    float beyond = -1e30f;
    int last = -1;
    uint32_t noises = 0;
    for (; hunts < 8; hunts++) {
        int next = -1;
        float nearest = 1e30f;
        for (int i = 0; i < (int)f->scares_n; i++) {
            const FlockScare *x = &f->scares[i];
            const float d = SDL_sqrtf((x->place[0] - q->place[0]) * (x->place[0] - q->place[0]) + (x->place[1] - q->place[1]) * (x->place[1] - q->place[1]) + (x->place[2] - q->place[2]) * (x->place[2] - q->place[2])) - x->far - q->around * 1.5f;
            if (x->noise || d > 0 || d < beyond || (d == beyond && i <= last) || d >= nearest) continue;
            nearest = d; next = i;
        }
        if (next < 0) break;
        beyond = nearest; last = next;
        memcpy(n->hunts[hunts * 2], f->scares[next].place, 16);
        for (uint32_t i = 0; i < f->known_n; i++) if (f->known[i].id == f->scares[next].id) memcpy(n->hunts[hunts * 2 + 1], f->known[i].way, 12);
        n->hunts[hunts * 2 + 1][3] = f->scares[next].takes;
    }
    for (uint32_t i = 0; i < f->scares_n && noises < 3; i++) if (f->scares[i].noise) memcpy(n->calls[1 + noises++], f->scares[i].place, 16);

    const double wide = q->space * 1.6, share = 1.0 / leads;
    const double r = walks ? q->space * sqrt(q->count * share * 0.5) : cbrt(q->count * share * q->space * q->space * q->space * 1.3 * q->flat * 0.2387);
    memcpy(n->cell, (float[4]){ (float)wide, (float)(1 / wide), (float)r }, 16);
    /* The leaders go slower than the others fly, so that these turn, overshoot and come back. */
    const double far = SDL_max(q->around - r * 0.8, q->around * 0.3), ago = lines ? 0.5 : SDL_min(2.2 * r / (0.36 * q->speed), 30.0);
    for (uint32_t i = 0; i < leads; i++) {
        leader(q, i, t, far, r, n->leads[i]);
        if (!k->lived || lines) leader(q, i, t - ago, far, r, n->path[i]);
        if (chase) memcpy(n->leads[i], q->player, 12);
        n->leads[i][3] = (float)share;
    }
    /* Now and then somebody is startled for no reason that one could see, and it runs through all of them. */
    if (q->starts > 0) {
        const uint32_t part = (uint32_t)(q->starts * STEPS), turn = k->lived / part, s = mixed(seed + turn * 131 + 7);
        if (k->lived % part == (uint32_t)(chance(s, 0) * 0.9 * part)) {
            const float *l = n->leads[(uint32_t)(chance(s, 1) * leads)];
            const double a = chance(s, 2) * 6.2831853, out = r * 0.9;
            const float call[4] = { l[0] + (float)(cos(a) * out), l[1] + (float)((chance(s, 3) - 0.5) * out / q->flat), l[2] + (float)(sin(a) * out), (float)(r * 0.3) };
            memcpy(n->calls[0], call, 16);
        }
    }
}

/* The numbers for `sets` steps, one after another. */
static bool send(Flocks *f, SDL_GPUCommandBuffer *c, uint32_t sets) {
    const uint32_t own = sets * FLOCKS * (uint32_t)sizeof(Numbers), bytes = own + f->crowns_n * 16;
    if (!room(f, NUMBERS, bytes, false)) return false;
    if (f->send_size < bytes) {
        if (f->send) SDL_ReleaseGPUTransferBuffer(f->device, f->send);
        f->send = SDL_CreateGPUTransferBuffer(f->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = bytes });
        f->send_size = f->send ? bytes : 0;
    }
    Numbers *at = f->send ? SDL_MapGPUTransferBuffer(f->device, f->send, true) : NULL;
    if (!at) return false;
    uint32_t cells = 0;
    for (uint32_t s = 0; s < sets; s++) {
        cells = 0;
        for (int k = 0; k < FLOCKS; k++) {
            Keep q = f->keeps[k];
            q.lived += s;
            numbers(f, at + s * FLOCKS + k, &q, &cells);
        }
    }
    if (f->crowns_n) memcpy((char *)at + own, f->crowns, f->crowns_n * 16);
    f->crowns_at = f->crowns_n ? own / 16 : 0;
    SDL_UnmapGPUTransferBuffer(f->device, f->send);
    f->cells_n = cells;
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ f->send, 0 }, &(SDL_GPUBufferRegion){ f->buffers[NUMBERS], 0, bytes }, true);
    SDL_EndGPUCopyPass(p);
    return room(f, CELLS, cells * 4ull, true) && room(f, FIRST, cells * 4ull + 4, false) && room(f, SUMS, (cells / BLOCK + 2) * 4ull, false);
}

/* Sorts those at the end of the shown step into cells: that is where the next one begins. `n`: how many there are, with those that left the list. */
static bool sorted(Flocks *f, SDL_GPUCommandBuffer *c, uint32_t n) {
    const int from = (int)f->now + 1, to = (int)(f->now ^ 2);
    const uint32_t all[4] = { n, f->cells_n, f->set * FLOCKS };
    #define RUN(k, in, out, groups) run(f, c, k, all, 16, in, out, NULL, groups)
    return RUN(K_COUNT, LIST(NUMBERS, AT + from), LIST(CELLS, SLOT), (n + 255) / 256)
        && RUN(K_SUMS, LIST(), LIST(CELLS, FIRST, SUMS), (f->cells_n + BLOCK - 1) / BLOCK)
        && RUN(K_BLOCKS, LIST(), LIST(SUMS), 1)
        && RUN(K_FIRSTS, LIST(SUMS), LIST(FIRST), f->cells_n / 256 + 1)
        && RUN(K_PUT, LIST(NUMBERS, AT + from, SLOT, FIRST), LIST(ORDER), (n + 255) / 256)
        && RUN(K_SORT, LIST(NUMBERS, AT + from, GO + from, FIRST, ORDER), LIST(AT + to, GO + to), (n + 255) / 256);
}
/* Moves the next ones up to number `end`. */
static bool moved(Flocks *f, SDL_GPUCommandBuffer *c, uint32_t end) {
    const int pair = (int)(f->now ^ 2);
    const uint32_t part[4] = { f->done, SDL_min(end, f->next_n), f->set * FLOCKS, (uint32_t)f->solid | f->crowns_at << 1 };
    if (part[1] <= part[0]) return true;
    f->done = part[1];
    return run(f, c, K_MOVE, part, 16, LIST(NUMBERS, AT + pair, GO + pair, FIRST), LIST(AT + pair + 1, GO + pair + 1), NULL, (part[1] - part[0] + 63) / 64);
}

/* What the game wants to know about each flock. The card adds it up after every step; `flock_count` and `flock_told` bring it back. */
enum { NEAR = 10 };                                          /* metres */
static bool summed(Flocks *f, SDL_GPUCommandBuffer *c) {
    if (f->lent) return true;
    if (!room(f, SUMMED, FLOCKS * TOLD_N * 4, false)) return false;
    struct { uint32_t u[4]; float you[4]; struct { float at[4], most[4]; } of[FLOCKS]; } ask = { .u = { f->shown_n, 1 } };
    f->summed.on = true;
    for (int k = 0; k < FLOCKS; k++) {
        const Keep *q = &f->keeps[k];
        f->summed.tag[k] = q->on ? q->is.tag : 0;
        if (!q->on) continue;
        const float most = (float)(1 << 30) / (float)q->is.count;
        memcpy(ask.of[k].at, q->is.place, 12);
        ask.of[k].at[3] = most / (q->is.around * 4 + 200); ask.of[k].most[0] = most;
        memcpy(f->summed.home[k], ask.of[k].at, 16);
        if (q->is.player[3] > 0) { memcpy(ask.you, q->is.player, 12); ask.you[3] = NEAR; }
    }
    if (!run(f, c, K_TELL, &ask, sizeof ask, LIST(AT + (int)f->now + 1, GO + (int)f->now + 1), LIST(SUMMED), NULL, FLOCKS * TOLD_N / 256)) return false;
    ask.u[1] = 0;
    return run(f, c, K_TELL, &ask, sizeof ask, LIST(AT + (int)f->now + 1, GO + (int)f->now + 1), LIST(SUMMED), NULL, (f->shown_n + 255) / 256);
}
/* The same way as `many_count` and `many_told`: in the commands of picture `at`, and once that is done. */
void flock_count(Flocks *f, SDL_GPUCommandBuffer *c, uint32_t at) {
    if (!f || at >= TOLD || !f->n || !f->summed.on) return;
    const uint32_t size = FLOCKS * TOLD_N * 4;
    if (!f->download && !(f->download = SDL_CreateGPUTransferBuffer(f->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = size * TOLD }))) return;
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    SDL_DownloadFromGPUBuffer(p, &(SDL_GPUBufferRegion){ f->buffers[SUMMED], 0, size }, &(SDL_GPUTransferBufferLocation){ f->download, at * size });
    SDL_EndGPUCopyPass(p);
    f->asked[at].on = true;
    memcpy(f->asked[at].tag, f->summed.tag, sizeof f->summed.tag);
    memcpy(f->asked[at].home, f->summed.home, sizeof f->summed.home);
}
void flock_told(Flocks *f, uint32_t at) {
    if (!f || at >= TOLD || !f->asked[at].on) return;
    f->asked[at].on = false;
    const int32_t *n = SDL_MapGPUTransferBuffer(f->device, f->download, false);
    if (!n) return;
    n += at * FLOCKS * TOLD_N;
    f->told_n = 0;
    for (int k = 0; k < FLOCKS; k++, n += TOLD_N) {
        if (!f->asked[at].tag[k] || n[0] <= 0) continue;
        const float *home = f->asked[at].home[k];
        float place[3];
        for (int d = 0; d < 3; d++) place[d] = home[d] + (float)n[1 + d] / (float)n[0] / home[3];
        f->told[f->told_n].tag = f->asked[at].tag[k];
        uint32_t *to = f->told[f->told_n++].n;
        to[0] = (uint32_t)n[0]; memcpy(to + 1, place, 12); to[4] = (uint32_t)n[4]; to[5] = (uint32_t)n[5]; to[6] = (uint32_t)n[6]; to[7] = 0;
    }
    SDL_UnmapGPUTransferBuffer(f->device, f->download);
}
/* The newest that is known, nine numbers for each flock: its tag, how many, the middle, how many near the player, how many startled, the nearest one in
   centimetres, nothing. Answers how many flocks. */
uint32_t render_flock_told(uint64_t gpu, uint32_t *out, size_t n) {
    Flocks *f = render_flock_had(gpu);
    if (!f) return 0;
    const uint32_t fit = (uint32_t)SDL_min(f->told_n, n / (TOLD_N + 1));
    SDL_COMPILE_TIME_ASSERT(told, sizeof f->told[0] == (TOLD_N + 1) * 4);
    if (fit) memcpy(out, f->told, fit * sizeof f->told[0]);
    return fit;
}

/* What the next picture shows. */
uint32_t render_flock_set(uint64_t gpu, const uint32_t *flocks, size_t n, const uint32_t *scares, size_t scares_n) {
    if (!n) { Flocks *had = render_flock_had(gpu); if (had) had->n = had->told_n = 0; return 1; }
    Flocks *f = render_flock_of(gpu);
    if (!f) return 0;
    if (n % (sizeof(FlockIs) / 4) || n * 4 / sizeof(FlockIs) > FLOCKS) return render_refuse("the lists of flocks do not fit together");
    memcpy(f->is, flocks, n * 4);
    f->n = (uint32_t)(n * 4 / sizeof(FlockIs));
    if (scares_n % (sizeof(FlockScare) / 4)) return render_refuse("the lists of flocks do not fit together");
    f->scares_n = SDL_min((uint32_t)(scares_n * 4 / sizeof(FlockScare)), FLOCK_SCARES);
    memcpy(f->scares, scares, f->scares_n * sizeof(FlockScare));
    for (uint32_t k = 0; k < f->n; k++) if (!f->is[k].count || f->is[k].count > 1u << 24 || !(f->is[k].space > 0) || !(f->is[k].speed > 0)) return render_refuse("a flock that cannot be");
    return 1;
}

/* A grid from above, each crown in the cell of its middle: how wide a cell is, then where the crowns of each cell begin, then the crowns. */
enum { CROWN_CELLS = 4096 };
static uint32_t crown_cell(const float *b, float per) { return ((uint32_t)(int32_t)floorf(b[0] * per) * 73856093u ^ (uint32_t)(int32_t)floorf(b[2] * per) * 19349663u) & (CROWN_CELLS - 1); }
bool flock_crowns(Flocks *f, const float (*balls)[4], uint32_t n) {
    n = SDL_min(n, FLOCK_CROWNS);
    SDL_free(f->crowns);
    f->crowns = NULL; f->crowns_n = f->crowns_at = 0;
    if (!n) return true;
    const uint32_t head = 1 + CROWN_CELLS / 4 + 1;
    f->crowns = SDL_calloc(head + n, 16);
    if (!f->crowns) return false;
    float wide = 1;
    for (uint32_t i = 0; i < n; i++) wide = SDL_max(wide, balls[i][3]);
    const float per = 1 / (wide * 2.4f);
    memcpy(f->crowns[0], (float[4]){ per, (float)head, wide }, 16);
    uint32_t *first = (uint32_t *)f->crowns[1];
    for (uint32_t i = 0; i < n; i++) first[crown_cell(balls[i], per) + 1]++;
    for (uint32_t k = 0; k < CROWN_CELLS; k++) first[k + 1] += first[k];
    for (uint32_t i = n; i-- > 0; ) memcpy(f->crowns[head + --first[crown_cell(balls[i], per) + 1]], balls[i], 16);
    for (uint32_t k = 0; k < CROWN_CELLS; k++) first[k] = first[k + 1];     /* what is in cell k now begins where the one after it said */
    first[CROWN_CELLS] = n;
    f->crowns_n = head + n;
    return true;
}
uint32_t render_flock_crowns(uint64_t gpu, const float *balls, size_t n) {
    Flocks *f = n ? render_flock_of(gpu) : render_flock_had(gpu);
    if (!n && !f) return 1;
    return f && flock_crowns(f, (const float (*)[4])balls, (uint32_t)(n / 4));
}

/* How those move that flocks flee from, after `dt` seconds. */
static void follow_scares(Flocks *f, double dt) {
    for (uint32_t i = 0, had = f->known_n; i < f->scares_n; i++) {
        const FlockScare *x = &f->scares[i];
        if (x->noise) continue;
        uint32_t k = 0;
        while (k < had && f->known[k].id != x->id) k++;
        if (k == had) {
            if (f->known_n == FLOCK_SCARES) continue;
            k = f->known_n++;
            f->known[k].id = x->id;
            memset(f->known[k].way, 0, 12);
        } else for (int d = 0; d < 3 && dt > 1e-4; d++) f->known[k].way[d] = SDL_clamp((float)((x->place[d] - f->known[k].place[d]) / dt), -60.0f, 60.0f);
        memcpy(f->known[k].place, x->place, 12);
    }
    for (uint32_t k = 0; k < f->known_n; k++) {              /* those that are gone */
        bool here = false;
        for (uint32_t i = 0; i < f->scares_n; i++) here |= !f->scares[i].noise && f->scares[i].id == f->known[k].id;
        if (!here) f->known[k--] = f->known[--f->known_n];
    }
}

uint32_t flock_number(const Flocks *f) { return f ? f->n : 0; }
static const Keep *keep_of(const Flocks *f, const FlockIs *q) {
    for (int k = 0; k < FLOCKS && f->any; k++) if (f->keeps[k].on && f->keeps[k].is.tag == q->tag && f->keeps[k].is.count == q->count && f->keeps[k].is.seed == q->seed) return &f->keeps[k];
    return NULL;
}
static bool gone_on(Flocks *f, SDL_GPUCommandBuffer *c, Many *m);
bool flock_go(Flocks *f, SDL_GPUCommandBuffer *c, Many *m, const FlockWorld *w, bool on) {
    if (!f || !f->n) return true;
    f->solid = w && w->in[0];
    if (f->solid) memcpy(f->world, w->in, sizeof f->world);
    f->live |= on;
    if (on) { flock_close(f->other); f->other = NULL; return gone_on(f, c, m); }
    /* A picture of any moment. */
    bool known = true;
    float behind = 0, all = 0;
    for (uint32_t i = 0; i < f->n; i++) {
        const Keep *q = keep_of(f, &f->is[i]);
        /* Another scene may have one with the same tag and as many in it. */
        known &= q && hypotf(hypotf(q->is.place[0] - f->is[i].place[0], q->is.place[1] - f->is[i].place[1]), q->is.place[2] - f->is[i].place[2]) <= f->is[i].around * 0.5f;
        behind = SDL_max(behind, f->is[i].time - (q ? q->time : 0));
        all = SDL_max(all, f->is[i].time);
    }
    if (known && behind <= 0) return true;
    if (!known && f->live) {                                 /* what the window shows does not begin again for the picture of something else */
        Flocks *o = f->other ? f->other : (f->other = SDL_calloc(1, sizeof *o));
        if (!o) return false;
        flock_forget(o);
        o->device = f->device; o->lent = true;
        memcpy(o->kernels, f->kernels, sizeof o->kernels);
        memcpy(o->is, f->is, sizeof o->is); o->n = f->n;
        memcpy(o->scares, f->scares, sizeof o->scares); o->scares_n = f->scares_n;
        o->crowns = f->crowns; o->crowns_n = f->crowns_n;
        return flock_go(o, c, m, w, false);
    }
    float to[FLOCKS], gap = SDL_min(behind, 10.0f);
    const uint32_t rounds = known ? 0 : 1, more = (uint32_t)ceilf(gap * STEPS / MOST_STEPS);
    for (uint32_t i = 0; i < f->n; i++) to[i] = f->is[i].time;
    if (known) for (int k = 0; k < FLOCKS; k++) f->keeps[k].time = SDL_max(f->keeps[k].time, all - gap);
    bool ok = true;
    for (uint32_t r = 1 - rounds; r <= more && ok; r++) {
        for (uint32_t i = 0; i < f->n; i++) f->is[i].time = to[i] - gap * (float)(more - r) / (float)SDL_max(more, 1);
        ok = gone_on(f, c, m);
    }
    for (uint32_t i = 0; i < f->n; i++) f->is[i].time = to[i];
    return ok;
}
static bool gone_on(Flocks *f, SDL_GPUCommandBuffer *c, Many *m) {
    const FlockIs *is = f->is;
    const uint32_t n = f->n;
    bool here[FLOCKS] = { false };
    int slots[FLOCKS];
    double dt = 0;
    uint64_t total = 0;
    for (uint32_t i = 0; i < n; i++) for (int k = 0; k < FLOCKS; k++)            /* time goes back: all begin again */
        if (f->keeps[k].on && f->keeps[k].is.tag == is[i].tag && is[i].time < f->keeps[k].time - 1e-3f) flock_forget(f);
    for (uint32_t i = 0; i < n; i++) {
        slots[i] = -1;
        for (int k = 0; k < FLOCKS; k++) {
            Keep *q = &f->keeps[k];
            if (!q->on || q->is.tag != is[i].tag || q->is.count != is[i].count || q->is.seed != is[i].seed || here[k]) continue;
            dt = SDL_max(dt, is[i].time - q->time);
            slots[i] = k; here[k] = true;
            break;
        }
    }
    for (int k = 0; k < FLOCKS; k++) if (!here[k]) f->keeps[k].on = false;
    for (uint32_t i = 0; i < n; i++) if (slots[i] < 0) {
        int k = 0;
        while (k < FLOCKS && here[k]) k++;
        if (k == FLOCKS) return SDL_SetError("too many flocks");
        here[k] = true; slots[i] = k;
        f->keeps[k] = (Keep){ .is = is[i], .on = true, .time = is[i].time };
        memcpy(f->keeps[k].was_player, is[i].player, 12);
    }
    for (uint32_t i = 0; i < n; i++) {
        Keep *q = &f->keeps[slots[i]];
        const float passed = is[i].time - q->time;
        for (int d = 0; d < 3 && passed > 1e-4f; d++) { q->player_way[d] = SDL_clamp((is[i].player[d] - q->was_player[d]) / passed, -60.0f, 60.0f); q->was_player[d] = is[i].player[d]; }
        q->is = is[i]; q->time = is[i].time;
        if (!q->born) total += is[i].count;
    }
    const bool young = total > 0;
    follow_scares(f, dt);
    if (f->any) total += SDL_max(f->shown_n, f->next_n);

    /* Room for everybody. When the lists grow, what is in them is lost: they are made longer only while nobody is in them, or all is copied. */
    bool grow = false;
    for (int k = AT; k < NUMBERS; k++) if (f->rooms[k] < total * 16) grow = true;
    if (grow) {
        for (int k = AT; k < NUMBERS; k++) {
            SDL_GPUBuffer *old = f->buffers[k];
            const uint32_t had = f->rooms[k];
            f->buffers[k] = NULL; f->rooms[k] = 0;
            if (!room(f, k, SDL_max(total * 16, 1024), false)) return false;
            if (old && f->any) {
                SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
                SDL_CopyGPUBufferToBuffer(p, &(SDL_GPUBufferLocation){ old, 0 }, &(SDL_GPUBufferLocation){ f->buffers[k], 0 }, had, false);
                SDL_EndGPUCopyPass(p);
            }
            if (old) SDL_ReleaseGPUBuffer(f->device, old);
        }
        if (!room(f, SLOT, total * 4, false) || !room(f, ORDER, total * 8, false)) return false;
    }

    const bool first = !f->any;
    uint32_t steps;
    if (first) {
        f->now = 0; f->shown_n = f->next_n = f->done = 0; f->clock = 0; f->step = 0;
        steps = (uint32_t)SDL_clamp(600000 / total, 1, WARM) + 1;        /* so that they no longer stand as chance put them */
        f->any = true;
    } else {
        f->clock += SDL_min(dt, 0.25);
        const int64_t due = (int64_t)floor(f->clock * STEPS + 1e-6);
        steps = (uint32_t)SDL_clamp(due - f->step, 0, MOST_STEPS);
        f->step = SDL_max(due, f->step);
        if (young && !steps) { steps = 1; f->step++; }                   /* who is new is shown at once: the others are then shown from a little before their step */
    }
    if (steps) {
        if (!first) { if (!moved(f, c, NONE)) return false; f->now ^= 2; f->shown_n = f->next_n; }
        bool new[FLOCKS];
        f->next_n = 0;
        for (int k = 0; k < FLOCKS; k++) { Keep *q = &f->keeps[k]; new[k] = q->on && !q->born; q->born = q->on; if (q->on) f->next_n += q->is.count; }
        if (!send(f, c, steps)) return false;
        uint32_t there = f->shown_n;
        for (uint32_t k = 0; k < FLOCKS; k++) if (new[k]) {
            const uint32_t count = f->keeps[k].is.count, from[4] = { there, k, count | (uint32_t)f->solid << 31, 0 };
            if (!run(f, c, K_BEGIN, from, 16, LIST(NUMBERS), LIST(AT + (int)f->now + 1, GO + (int)f->now + 1), NULL, (count + 63) / 64)) return false;
            there += count;
        }
        for (f->set = 0; ; f->set++) {
            if (!sorted(f, c, there)) return false;
            f->done = 0;
            for (int k = 0; k < FLOCKS; k++) f->keeps[k].lived++;
            if (f->set + 1 == steps) break;
            if (!moved(f, c, NONE)) return false;
            f->now ^= 2; f->shown_n = there = f->next_n;
        }
        if (!summed(f, c)) return false;
    }
    /* So much of the next step that it is done in time. Sorting takes as long as moving a third of them. */
    const double u = SDL_clamp(f->clock * STEPS - (double)f->step, -1.0, 1.0), ahead = SDL_min(u + SDL_max(dt, 1e-3) * STEPS * 1.02, 1.0);
    if (!first && !moved(f, c, (uint32_t)SDL_max((ahead * 1.3 - 0.3) * f->next_n, 0.0))) return false;

    struct { float u[4]; uint32_t slot[FLOCKS][4]; } show = { .u = { (float)u, 1.0f / STEPS, (float)f->shown_n } };
    for (int k = 0; k < FLOCKS; k++) show.slot[k][0] = NONE;
    SDL_GPUBuffer *places = NULL;
    for (uint32_t i = 0; i < n; i++) {
        const float per = 1 / (2 * is[i].speed);
        uint32_t began;
        if (!many_given(m, c, is[i].tag, is[i].time, &places, &show.slot[slots[i]][0], &began)) return false;
        memcpy(&show.slot[slots[i]][1], &per, 4);
        show.slot[slots[i]][2] = is[i].flags & FLOCK_CLIMBS;
    }
    const int pair = (int)f->now;
    return run(f, c, K_SHOW, &show, sizeof show, LIST(AT + pair, GO + pair, AT + pair + 1, GO + pair + 1), LIST(), places, (f->shown_n + 255) / 256);
}
