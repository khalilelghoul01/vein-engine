/* Crowds of figures with bones. A crowd is a swarm of many.c whose members come from the processor anew with every picture: where each one stands, and between
   which poses of its kind it is. The graphics card has all poses of a kind from the beginning. It mixes them once per figure (cs_folk in crowd.metal), and finds
   out who is seen, in which form, and in which shadow, as for every swarm. For the processor a figure is a few numbers that it copies. */
#include "many_own.h"
#include <math.h>
#include <string.h>

enum { WORDS = 14, MIXES = 16, ONE = 48, HOLD_ROWS = 48, MOST_KEYS = 4096, MOST_POSES = 511, MOST_HOLDS = 255, REGIONS = 3 };
enum { FOLK_IN = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, FOLK_OUT = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, FOLK_SHOWN = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ };

/* As `Person` in crowd.blood lays them out. */
typedef struct { uint32_t key; float place[3], turn, size, a, b, mix; uint32_t colors[4], tag; } Person;
/* Where one was in the last picture of the window: `turn` tells which picture that was. */
typedef struct { uint64_t turn; float place[3]; uint16_t yaw, size; uint32_t rows; } Before;
/* As in crowd.metal and many.metal. */
typedef struct { float a, b, mix; uint32_t to; } FolkMix;
typedef struct { float was[3]; uint16_t turn, size; uint32_t rows, rows_was, tag, unused, colors[4]; } FolkOne;
typedef struct { float place[3]; uint16_t turn, size; uint32_t who; } Planted;

/* One list of people. The same model may have several in a picture: `nth` tells them apart. */
typedef struct { uint32_t model, nth, list, used; Before *before; uint32_t before_n; } FolkList;
typedef struct { uint32_t list, first, count, keys; } Given;

struct Folks {
    FolkList lists[FOLK_LISTS]; uint32_t lists_n, begun;
    Given given[FOLK_LISTS]; uint32_t given_n;
    Person *people; uint32_t people_n, people_room, keys;
    uint64_t look, turn;                                    /* a number made of all people; which picture of the window this is */
    SDL_GPUBuffer *ones, *mixes, *rows; uint32_t ones_room, mixes_room, rows_room;      /* `rows`: for the window two by turns, and one for all else, `rows_room` figures' holds each */
    SDL_GPUTransferBuffer *send; uint32_t send_room;
};

/* ---- the kinds ---- */

static uint32_t few(uint32_t x, uint32_t most) { return x < most ? x : most; }

/* Which corners a triangle has, its size included, looked at from the three sides. */
static void side_of(const float *a, const float *b, const float *c, float *area) {
    const float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, w[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
    /* Half of the triangle, and half of that again, as every closed body has a front and a back. */
    area[0] += fabsf(u[1] * w[2] - u[2] * w[1]) * 0.25f; area[1] += fabsf(u[2] * w[0] - u[0] * w[2]) * 0.25f; area[2] += fabsf(u[0] * w[1] - u[1] * w[0]) * 0.25f;
}

static void posed(const float *p, uint32_t on, uint32_t by, const float *rows, float *out) {
    out[0] = out[1] = out[2] = 0;
    for (int k = 0; k < 4; k++) {
        const float w = (float)(by >> (k * 8) & 255) / 255;
        if (w <= 0) continue;
        const float *r = rows + (on >> (k * 8) & 255) * 12;
        for (int i = 0; i < 3; i++) out[i] += (r[i * 4] * p[0] + r[i * 4 + 1] * p[1] + r[i * 4 + 2] * p[2] + r[i * 4 + 3]) * w;
    }
}

/* The hold that counts most comes first, and all of them together count 255. The last byte is for the colour. */
static void sorted_hold(uint32_t on, uint32_t by, uint32_t part, uint32_t *out) {
    uint32_t w[4], h[4], sum = 0;
    for (int k = 0; k < 4; k++) { w[k] = by >> (k * 8) & 255; h[k] = on >> (k * 8) & 255; sum += w[k]; }
    if (!sum) { w[0] = 255; sum = 255; }
    for (int i = 1; i < 4; i++) for (int k = i; k && w[k] > w[k - 1]; k--) { const uint32_t a = w[k], b = h[k]; w[k] = w[k - 1]; h[k] = h[k - 1]; w[k - 1] = a; h[k - 1] = b; }
    if (sum != 255) { uint32_t left = 255; for (int k = 1; k < 4; k++) { w[k] = w[k] * 255 / sum; left -= w[k]; } w[0] = left; }
    out[0] = h[0] | h[1] << 8 | h[2] << 16 | h[3] << 24;
    out[1] = w[0] | w[1] << 8 | w[2] << 16 | part << 24;
}

/* A kind of figure: `forms_n` forms, the finest first, one after another in `v` and `ix`, with `parts_n` pairs each in `parts`: the first index and how many. `errors`: how far each
   form is from the first, in metres; what is not said is guessed and written back. `poses`: `holds` times 12 numbers each. `about`: the middle of all poses, how
   far they reach around it, their lowest point, and how much they cover from three sides. Answers the model's id for `render_many_set`, or 0. */
uint32_t render_folk_make(uint64_t gpu, const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *on, size_t on_n, const uint32_t *by, size_t by_n, const uint32_t *parts, size_t pn,
                          uint32_t forms_n, uint32_t holds, const float *poses, size_t posn, uint32_t *table, size_t tn, float *errors, size_t en, float *about, size_t an) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return 0;
    const size_t n = vn / STRIDE, parts_n = forms_n ? pn / (2 * forms_n) : 0, poses_n = holds ? posn / (holds * 12ull) : 0;
    if (!forms_n || forms_n > 8 || !n || vn % STRIDE || on_n != n || by_n != n || !parts_n || pn != parts_n * 2 * forms_n || tn != pn || en < forms_n || an < 8) return render_refuse("the forms of the figure do not fit together");
    if (!holds || holds > MOST_HOLDS || !poses_n || poses_n > MOST_POSES || posn != poses_n * holds * 12) return render_refuse("the poses of the figure do not fit together");
    for (size_t k = 0; k < in; k++) if (ix[k] >= n) return render_refuse("the forms of the figure do not fit together");
    for (size_t k = 0; k < pn; k += 2) if ((uint64_t)parts[k] + parts[k + 1] > in || parts[k + 1] % 3) return render_refuse("the parts of the figure do not fit together");
    for (size_t k = 0; k < n; k++) for (int i = 0; i < 4; i++) if ((by[k] >> (i * 8) & 255) && (on[k] >> (i * 8) & 255) >= holds) return render_refuse("a corner of the figure hangs on nothing");
    for (size_t k = 0; k < posn; k++) if (!isfinite(poses[k])) return render_refuse("a pose of the figure is no pose");

    /* A corner that two parts share becomes two, as each knows its colour. In the order in which they are needed, so that neighbours lie together. */
    size_t total = 0;
    for (size_t k = 0; k < pn; k += 2) total += parts[k + 1];
    float *fv = SDL_malloc((total ? total : 1) * STRIDE * 4);
    uint32_t *fi = SDL_malloc((total ? total : 1) * 4), *fh = SDL_malloc((total ? total : 1) * 8), *as = SDL_malloc(n * 4);
    uint32_t id = 0;
    if (!total) { render_refuse("a figure without triangles"); goto out; }
    if (!fv || !fi || !fh || !as) { render_refuse("memory for the figure"); goto out; }
    uint32_t vs = 0, is = 0, last_v = 0, last_i = 0;
    float area[3] = { 0 };
    for (uint32_t f = 0; f < forms_n; f++) {
        last_v = vs; last_i = is;
        float edge = 0;
        for (size_t p = 0; p < parts_n; p++) {
            const uint32_t *run = parts + (f * parts_n + p) * 2;
            memset(as, 0xff, n * 4);
            table[(f * parts_n + p) * 2] = is; table[(f * parts_n + p) * 2 + 1] = run[1];
            for (uint32_t k = run[0]; k < run[0] + run[1]; k++) {
                const uint32_t c = ix[k];
                if (as[c] == UINT32_MAX) {
                    as[c] = vs;
                    memcpy(fv + (size_t)vs * STRIDE, v + (size_t)c * STRIDE, STRIDE * 4);
                    sorted_hold(on[c], by[c], few((uint32_t)p, 4), fh + (size_t)vs * 2);
                    vs++;
                }
                fi[is++] = as[c];
            }
        }
        for (uint32_t k = last_i; k + 2 < is; k += 3) {
            const float *a = fv + (size_t)fi[k] * STRIDE, *b = fv + (size_t)fi[k + 1] * STRIDE;
            edge += hypotf(a[0] - b[0], hypotf(a[1] - b[1], a[2] - b[2]));
        }
        /* A form with longer edges is as far from the first as its flat sides are from something round: a small part of an edge. */
        if (!f) errors[f] = 0;
        else if (!(errors[f] > 0)) errors[f] = is > last_i ? edge / (float)((is - last_i) / 3) * 0.12f : 0;
        if (f && !(errors[f] > errors[f - 1])) errors[f] = errors[f - 1] + 1e-4f;
    }

    if (SDL_getenv("RENDER_DRAWS")) for (uint32_t f = 0; f < forms_n; f++) {
        SDL_Log("figure form %u of %u, error %.4f m:", f, forms_n, (double)errors[f]);
        for (size_t p = 0; p < parts_n; p++) SDL_Log("   part %u: %u triangles", (uint32_t)p, table[(f * parts_n + p) * 2 + 1] / 3);
    }
    /* Around everything it does. The coarsest form is close enough to all others for that, and it is quick. */
    float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY }, reach = 0;
    if (is == last_i) last_v = last_i = 0;                   /* a last form without triangles */
    const uint32_t some = 1 + (uint32_t)((uint64_t)(vs - last_v) * poses_n / 200000);
    for (int round = 0; round < 2; round++) for (size_t q = 0; q < poses_n; q++) for (uint32_t k = last_v + (uint32_t)(q % some); k < vs; k += some) {
        uint32_t c[2] = { fh[(size_t)k * 2], fh[(size_t)k * 2 + 1] & 0xffffff };
        c[1] |= (255 - (c[1] & 255) - (c[1] >> 8 & 255) - (c[1] >> 16 & 255)) << 24;
        float p[3];
        posed(fv + (size_t)k * STRIDE, c[0], c[1], poses + q * holds * 12, p);
        if (!round) for (int i = 0; i < 3; i++) { low[i] = fminf(low[i], p[i]); high[i] = fmaxf(high[i], p[i]); }
        else reach = fmaxf(reach, hypotf(p[0] - about[0], hypotf(p[1] - about[1], p[2] - about[2])));
        if (!round) for (int i = 0; i < 3; i++) about[i] = (low[i] + high[i]) * 0.5f;
    }
    for (uint32_t k = last_i; k + 2 < is; k += 3) {
        float p[3][3];
        for (int i = 0; i < 3; i++) {
            const uint32_t w = fi[k + (uint32_t)i], h = fh[(size_t)w * 2 + 1] & 0xffffff;
            posed(fv + (size_t)w * STRIDE, fh[(size_t)w * 2], h | (255 - (h & 255) - (h >> 8 & 255) - (h >> 16 & 255)) << 24, poses, p[i]);
        }
        side_of(p[0], p[1], p[2], area);
    }
    about[3] = reach * 1.03f + errors[forms_n - 1]; about[4] = low[1];
    memcpy(about + 5, area, 12);

    id = render_many_put(gpu, fv, (size_t)vs * STRIDE, fi, is, m->members > MOST_KEYS ? (uint32_t)m->members : MOST_KEYS);
    if (!id) goto out;
    Model *k = &m->models[id - 1];
    k->holds_n = holds; k->poses_n = (uint32_t)poses_n;
    const uint32_t sizes[2] = { vs * 8, (uint32_t)(posn * 4) };
    k->holds = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = FOLK_SHOWN, .size = sizes[0] });
    k->poses = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = FOLK_IN, .size = sizes[1] });
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = sizes[0] + sizes[1] });
    char *to = t && k->holds && k->poses ? SDL_MapGPUTransferBuffer(m->device, t, false) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (to) {
        memcpy(to, fh, sizes[0]); memcpy(to + sizes[0], poses, sizes[1]);
        SDL_UnmapGPUTransferBuffer(m->device, t);
        c = SDL_AcquireGPUCommandBuffer(m->device);
    }
    bool ok = false;
    if (c) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, 0 }, &(SDL_GPUBufferRegion){ k->holds, 0, sizes[0] }, false);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, sizes[0] }, &(SDL_GPUBufferRegion){ k->poses, 0, sizes[1] }, false);
        SDL_EndGPUCopyPass(p);
        ok = SDL_SubmitGPUCommandBuffer(c);
    }
    if (t) SDL_ReleaseGPUTransferBuffer(m->device, t);
    if (!ok) { render_many_free(gpu, id); id = 0; render_refuse("memory for the poses"); }
out:
    SDL_free(fv); SDL_free(fi); SDL_free(fh); SDL_free(as);
    return id;
}

/* ---- one picture ---- */

/* Before the lists of a picture. */
void render_folk_begin(uint64_t gpu) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return;
    if (!m->folks) m->folks = SDL_calloc(1, sizeof *m->folks);
    if (!m->folks) return;
    struct Folks *f = m->folks;
    f->begun++;
    f->given_n = f->people_n = f->keys = 0;
    f->look = 0;
    /* Nobody asked for these for a while. */
    for (uint32_t k = 0; k < f->lists_n;) {
        FolkList *l = &f->lists[k];
        if (f->begun - l->used < 600) { k++; continue; }
        if (l->list) m->lists[l->list - 1] = (List){ 0 };
        SDL_free(l->before);
        *l = f->lists[--f->lists_n];
    }
}

static uint16_t yaw_of(float turn) { const float t = turn / 6.2831853f; return (uint16_t)((uint32_t)((t - floorf(t)) * 65536 + 0.5f) & 0xffff); }
static uint16_t size_of(float s) { return s == 1 ? 32768 : (uint16_t)(fminf(fmaxf((log2f(fminf(fmaxf(s, 0.00391f), 255)) + 8) * 4096, 0), 65535) + 0.5f); }

/* The people of one kind, 14 numbers each as in `Person`. `out`: the first of their places among all, the highest key, and as floats the lowest and the highest corner around them.
   Answers their list for `render_many_set`, or 0. */
uint32_t render_folk_put(uint64_t gpu, uint32_t model, const uint32_t *people, size_t n, uint32_t *out, size_t on) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    struct Folks *f = m ? m->folks : NULL;
    if (!f) return render_refuse("memory");
    const uint32_t count = (uint32_t)(n / WORDS);
    if (!n || n % WORDS || count > MOST_KEYS || on < 8 || !model || model > m->models_n || !m->models[model - 1].poses) return render_refuse("a list of people that does not fit");
    if (f->given_n == FOLK_LISTS) return render_refuse("too many lists of people");
    uint32_t nth = 0;
    for (uint32_t k = 0; k < f->given_n; k++) nth += f->lists[f->given[k].list].model == model;
    uint32_t w = 0;
    while (w < f->lists_n && (f->lists[w].model != model || f->lists[w].nth != nth)) w++;
    if (w == f->lists_n) {
        if (w == FOLK_LISTS) {                              /* the one that rested longest makes room */
            w = UINT32_MAX;
            for (uint32_t k = 0; k < FOLK_LISTS; k++) if (f->lists[k].used != f->begun && (w == UINT32_MAX || f->lists[k].used < f->lists[w].used)) w = k;
            if (w == UINT32_MAX) return render_refuse("too many lists of people");
            if (f->lists[w].list) m->lists[f->lists[w].list - 1] = (List){ 0 };
            SDL_free(f->lists[w].before);
        } else f->lists_n++;
        f->lists[w] = (FolkList){ .model = model, .nth = nth };
    }
    FolkList *l = &f->lists[w];
    l->used = f->begun;
    if (f->people_n + count > f->people_room) {
        Person *more = SDL_realloc(f->people, (f->people_n + count) * 2ull * sizeof *more);
        if (!more) return render_refuse("memory");
        f->people = more; f->people_room = (f->people_n + count) * 2;
    }
    Person *to = f->people + f->people_n;
    memcpy(to, people, n * 4);
    uint32_t most = 0;
    float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY };
    const float last = (float)(m->models[model - 1].poses_n - 1);
    uint64_t h = f->look ^ model;
    for (uint32_t k = 0; k < count; k++) {
        Person *p = &to[k];
        if (p->key >= MOST_KEYS) return render_refuse("the key of a person must be below 4096");
        for (uint32_t i = 0; i < WORDS; i += 2) h = (h ^ (people[k * WORDS + i] | (uint64_t)people[k * WORDS + i + 1] << 32)) * 0x9e3779b97f4a7c15ull, h ^= h >> 29;
        if (!isfinite(p->place[0] + p->place[1] + p->place[2] + p->turn) || !(p->size > 0)) { p->place[0] = p->place[1] = p->place[2] = p->turn = 0; p->size = -1; }
        else for (int i = 0; i < 3; i++) { low[i] = fminf(low[i], p->place[i]); high[i] = fmaxf(high[i], p->place[i]); }
        /* `min` with a number that is none answers the other one. */
        p->a = fminf(fmaxf(p->a, 0), last); p->b = fminf(fmaxf(p->b, 0), last); p->mix = fminf(fmaxf(p->mix, 0), 1);
        most = p->key > most ? p->key : most;
    }
    f->look = h;
    if (!(low[0] <= high[0])) low[0] = low[1] = low[2] = high[0] = high[1] = high[2] = 0;
    if (l->before_n <= most) {
        Before *more = SDL_realloc(l->before, (most + 1) * 2ull * sizeof *more);
        if (!more) return render_refuse("memory");
        memset(more + l->before_n, 0, ((most + 1) * 2ull - l->before_n) * sizeof *more);
        l->before = more; l->before_n = (most + 1) * 2;
    }
    /* Their places twice: now, and in the picture before. */
    if (!l->list || m->lists[l->list - 1].room < count * 2) {
        const uint32_t id = many_list(m, l->list, count * 2 + count / 2);
        if (!id) return 0;
        l->list = id;
    }
    m->lists[l->list - 1].count = count;
    f->given[f->given_n++] = (Given){ .list = w, .first = f->people_n, .count = count, .keys = f->keys };
    out[0] = f->keys; out[1] = most;
    memcpy(out + 2, low, 12); memcpy(out + 5, high, 12);
    f->people_n += count; f->keys += most + 1;
    return l->list;
}

uint64_t folk_number(const Many *m) { return m->folks && m->folks->given_n ? m->folks->look | 1 : 0; }
void folk_forget(Many *m) { if (m->folks) m->folks->turn += 2; }

static bool room(Many *m, SDL_GPUBuffer **b, uint32_t *had, uint64_t need, SDL_GPUBufferUsageFlags use) {
    if (*b && *had >= need) return true;
    need += need / 2;
    if (need > UINT32_MAX) return SDL_SetError("too many people");
    if (*b) SDL_ReleaseGPUBuffer(m->device, *b);
    *had = (uint32_t)need;
    if (!(*b = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = *had }))) *had = 0;
    return *b != NULL;
}

/* Sends the people of this picture and mixes their poses. Before `many_look`. `live`: the pictures follow each other. */
bool folk_step(Many *m, SDL_GPUCommandBuffer *c, SDL_GPUComputePipeline *mixes, bool live) {
    struct Folks *f = m->folks;
    if (!f || !f->given_n) return true;
    if (!mixes) return SDL_SetError("the kernel for people is missing");
    uint64_t rows = 0;
    for (uint32_t k = 0; k < f->given_n; k++) rows += (uint64_t)f->given[k].count * m->models[f->lists[f->given[k].list].model - 1].holds_n;
    const uint32_t had = f->rows_room;
    if (!room(m, &f->ones, &f->ones_room, (uint64_t)f->keys * ONE, FOLK_SHOWN) || !room(m, &f->mixes, &f->mixes_room, (uint64_t)f->people_n * MIXES, FOLK_IN)
        || !room(m, &f->rows, &f->rows_room, rows * HOLD_ROWS * REGIONS, FOLK_OUT | FOLK_SHOWN)) return false;
    if (had != f->rows_room) f->turn += 2;                   /* the rows of the picture before are gone */
    if (live) f->turn++;
    const uint32_t region = f->rows_room / REGIONS / HOLD_ROWS * 3, base = (live ? (uint32_t)(f->turn & 1) : 2) * region;
    const uint32_t places = f->people_n * 2 * PLANTED_BYTES, ones = f->keys * ONE, need = places + ones + f->people_n * MIXES;
    if (f->send_room < need) {
        if (f->send) SDL_ReleaseGPUTransferBuffer(m->device, f->send);
        f->send_room = need + need / 2;
        f->send = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = f->send_room });
        if (!f->send) { f->send_room = 0; return false; }
    }
    char *to = SDL_MapGPUTransferBuffer(m->device, f->send, true);
    if (!to) return false;
    FolkOne *one = (FolkOne *)(void *)(to + places);
    FolkMix *mix = (FolkMix *)(void *)(to + places + ones);
    uint32_t at = base;
    for (uint32_t g = 0; g < f->given_n; g++) {
        const Given *q = &f->given[g];
        const FolkList *l = &f->lists[q->list];
        const uint32_t holds = m->models[l->model - 1].holds_n;
        Planted *now = (Planted *)(void *)(to + q->first * 2 * PLANTED_BYTES), *was = now + q->count;
        for (uint32_t k = 0; k < q->count; k++, at += holds * 3) {
            const Person *p = &f->people[q->first + k];
            const uint16_t yaw = yaw_of(p->turn), size = p->size > 0 ? size_of(p->size) : 0;
            Before *b = &l->before[p->key];
            const bool there = live && b->turn == f->turn - 1 && b->turn && b->size && size;
            now[k] = (Planted){ { p->place[0], p->place[1], p->place[2] }, yaw, size, p->key };
            was[k] = there ? (Planted){ { b->place[0], b->place[1], b->place[2] }, b->yaw, b->size, p->key } : now[k];
            FolkOne o = { { was[k].place[0], was[k].place[1], was[k].place[2] }, was[k].turn, was[k].size, at, there ? b->rows : UINT32_MAX, p->tag, 0, { 0 } };
            memcpy(o.colors, p->colors, sizeof o.colors);
            one[q->keys + p->key] = o;
            mix[q->first + k] = (FolkMix){ p->a, p->b, p->mix, at };
            if (live) *b = (Before){ f->turn, { p->place[0], p->place[1], p->place[2] }, yaw, size, at };
        }
    }
    SDL_UnmapGPUTransferBuffer(m->device, f->send);
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    for (uint32_t g = 0; g < f->given_n; g++) {
        const Given *q = &f->given[g];
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ f->send, q->first * 2 * PLANTED_BYTES },
            &(SDL_GPUBufferRegion){ m->buffers[PLANTED], m->lists[f->lists[q->list].list - 1].first * PLANTED_BYTES, q->count * 2 * PLANTED_BYTES }, false);
    }
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ f->send, places }, &(SDL_GPUBufferRegion){ f->ones, 0, ones }, false);
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ f->send, places + ones }, &(SDL_GPUBufferRegion){ f->mixes, 0, f->people_n * MIXES }, false);
    SDL_EndGPUCopyPass(p);

    SDL_GPUComputePass *r = SDL_BeginGPUComputePass(c, NULL, 0, &(SDL_GPUStorageBufferReadWriteBinding){ .buffer = f->rows, .cycle = false }, 1);
    if (!r) return false;
    SDL_BindGPUComputePipeline(r, mixes);
    for (uint32_t g = 0; g < f->given_n; g++) {
        const Given *q = &f->given[g];
        const Model *k = &m->models[f->lists[q->list].model - 1];
        const uint32_t job[4] = { k->holds_n, q->count * k->holds_n, q->first, 0 };
        SDL_PushGPUComputeUniformData(c, 0, job, sizeof job);
        SDL_BindGPUComputeStorageBuffers(r, 0, (SDL_GPUBuffer *[2]){ f->mixes, k->poses }, 2);
        SDL_DispatchGPUCompute(r, (job[1] + 63) / 64, 1, 1);
    }
    SDL_EndGPUComputePass(r);
    return true;
}

/* The three buffers besides those that all swarms read, for the next draw of a model with bones. */
void folk_bind(Many *m, SDL_GPURenderPass *r, const Model *k) {
    SDL_BindGPUVertexStorageBuffers(r, 0, (SDL_GPUBuffer *[3]){ m->folks->rows, k->holds, m->folks->ones }, 3);
}

void folk_close(Many *m) {
    struct Folks *f = m->folks;
    if (!f) return;
    SDL_GPUBuffer *b[3] = { f->ones, f->mixes, f->rows };
    for (int k = 0; k < 3; k++) if (b[k]) SDL_ReleaseGPUBuffer(m->device, b[k]);
    if (f->send) SDL_ReleaseGPUTransferBuffer(m->device, f->send);
    for (uint32_t k = 0; k < f->lists_n; k++) SDL_free(f->lists[k].before);
    SDL_free(f->people); SDL_free(f);
    m->folks = NULL;
}
