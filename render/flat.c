/* Flat pictures in the world: sprites, letters, the tiles of a map. Part of gpu.c, which includes it. The shaders are in flat.metal, what Blood hands over is in flat.blood.

   Each is a rectangle with a part of a picture on it. Those in front of the camera come in one list, from far to near, and are drawn with the see-through things in the order of their
   distance: records of the kind FLAT_KIND stand between the others and say how many of the list come next. They lie on top of what is there and leave their depth behind, so that
   smoke, blur and the pictures after this one know them. A second list has all that throw a shadow, also those that the camera does not see.

   Up to PICTURES different pictures are at hand for one call to the graphics card, and each rectangle says which is its own. */

#include "letters.h"

enum { PICTURES = 12, FLAT_WORDS = 28 };                     /* in a Draw of the kind FLAT_KIND `order` is the first of the list and `copies` how many */
enum { FLAT_LIT = 1, FLAT_LETTERS = 8 };                     /* as in flat.metal */
typedef struct { float mid[4], right[4], up[4], uv[4], color[4], more[4]; uint32_t flags, picture, tag, mark; } FlatIs;
typedef struct { uint32_t first, n, pictures[PICTURES], pictures_n; } FlatRun;
typedef struct { float mid[4], right[4], up[4]; } FlatWas;
/* What a view whose pictures follow each other knows of the last one. */
typedef struct FlatPast { FlatWas *was; uint32_t *tags; float *uv; uint32_t n, room; } FlatPast;

typedef struct Flats {
    SDL_GPUGraphicsPipeline *card, *deep, *deep_only, *tag, *mark, *move, *shadow[2];
    SDL_GPUSampler *sampler;
    FlatIs *is; FlatWas *was;                                /* the list as it goes to the card, `seen` for the camera and then those that throw shadows */
    uint32_t n, seen, room;
    FlatRun *runs; uint32_t runs_n, runs_room, seen_runs;
    float once;                                              /* metres across one pixel when only flat pictures are drawn and nothing has to settle, else 0 */
    bool as_file, marked, moving;
    uint64_t number;
    uint32_t letters, letters_are;                           /* the sheet of all letters as a picture, and which version of it that is */
    SDL_GPUBuffer *list, *before; uint32_t list_size, before_size;
    SDL_GPUTransferBuffer *send; uint32_t send_size;
} Flats;

static const char FLAT_SHADERS[] = {
#embed "common.metal"
    ,
#embed "sky.metal"
    ,
#embed "trace.metal"
    ,
#embed "soft.metal"
    ,
#embed "air.metal"
    ,
#embed "shaders.metal"
    ,
#embed "flat.metal"
    , 0 };

static Flats *flats_of(Gpu *g) {
    if (g->flats) return g->flats;
    Flats *f = SDL_calloc(1, sizeof *f);
    if (!f) return NULL;
    g->flats = f;
    static char *code = NULL;                                /* the lines and the grid of shaders.metal are not needed */
    if (!code) SDL_asprintf(&code, "#define OWN_THROUGH\n%s", FLAT_SHADERS);
    bool ok = code != NULL;
    const SDL_GPUCompareOp LESS = SDL_GPU_COMPAREOP_LESS, SAME = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
#define FLAT(slot, ...) ok = ok && ((slot) = pipeline(g, &(Look){ .code = code, __VA_ARGS__ })) != NULL
#define FLAT_THIN .vs = "vs_flat_thin", .vs_uniforms = 1, .vs_buffers = 1, .fs_buffers = 1
    FLAT(f->card, .vs = "vs_flat", .vs_uniforms = 2, .vs_buffers = 1, .vs_textures = 3, .fs = "fs_flat", .fs_uniforms = 3, .fs_buffers = 4, .fs_textures = 16, .color = HDR, .compare = SAME);
    FLAT(f->deep, FLAT_THIN, .fs = "fs_flat_deep", .fs_textures = PICTURES, .color = HDR, .compare = SAME, .depth_write = true);
    FLAT(f->deep_only, FLAT_THIN, .fs = "fs_flat_depth", .fs_textures = PICTURES, .compare = SAME, .depth_write = true);
    FLAT(f->tag, FLAT_THIN, .fs = "fs_flat_tag", .fs_textures = PICTURES, .color = WHAT, .compare = SAME, .depth_write = true);
    FLAT(f->mark, FLAT_THIN, .fs = "fs_flat_mark", .fs_uniforms = 1, .fs_textures = PICTURES + 1, .many = true, .color = LDR, .more = { LDR }, .no_depth = true, .max_blend = true);
    FLAT(f->move, .vs = "vs_flat_move", .vs_uniforms = 2, .vs_buffers = 2, .fs = "fs_flat_move", .fs_uniforms = 2, .fs_buffers = 1, .fs_textures = PICTURES + 1, .color = HDR, .no_depth = true);
    for (int k = 0; k < 2; k++) FLAT(f->shadow[k], FLAT_THIN, .fs = "fs_flat_depth", .fs_textures = PICTURES, .compare = LESS, .depth_write = true, .bias = 1, .slope = 1.2f, .clamp = k == 0);
#undef FLAT
#undef FLAT_THIN
    f->sampler = SDL_CreateGPUSampler(g->device, &(SDL_GPUSamplerCreateInfo){ .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .enable_anisotropy = true, .max_anisotropy = 8, .max_lod = 16 });
    if (!ok || !f->sampler) { fail("flat pictures"); return NULL; }
    return f;
}
static void flats_close(Gpu *g) {
    Flats *f = g->flats;
    if (!f) return;
    SDL_GPUGraphicsPipeline *p[] = { f->card, f->deep, f->deep_only, f->tag, f->mark, f->move, f->shadow[0], f->shadow[1] };
    for (size_t k = 0; k < SDL_arraysize(p); k++) if (p[k]) SDL_ReleaseGPUGraphicsPipeline(g->device, p[k]);
    if (f->sampler) SDL_ReleaseGPUSampler(g->device, f->sampler);
    if (f->list) SDL_ReleaseGPUBuffer(g->device, f->list);
    if (f->before) SDL_ReleaseGPUBuffer(g->device, f->before);
    if (f->send) SDL_ReleaseGPUTransferBuffer(g->device, f->send);
    SDL_free(f->is); SDL_free(f->was); SDL_free(f->runs); SDL_free(f);
    g->flats = NULL;
}
static void flat_past_close(Own *o) { if (o->flats) { SDL_free(o->flats->was); SDL_free(o->flats->tags); SDL_free(o->flats->uv); SDL_free(o->flats); } o->flats = NULL; }

static uint64_t flat_number(const Gpu *g) { return g->flats && g->flats->n ? g->flats->number : 0; }
static bool flat_marked(const Gpu *g) { return g->flats && g->flats->seen && g->flats->marked; }
/* Only flat pictures, each sharp by itself: no picture before this one is needed. */
static bool flat_once(const Gpu *g) { return g->flats && g->flats->seen && g->flats->once > 0 && g->film.shutter <= 0; }
/* Whether something shows as it is in its file, which the curve of the film leaves alone. */
static bool flat_as_file(const Gpu *g) { return g->flats && g->flats->seen && g->flats->as_file; }

/* A picture for them: the colours are multiplied with how much of them is there, so that no colour of what is see-through comes in at the edges. */
uint32_t render_flat_picture(uint64_t handle, const uint8_t *rgba, size_t n, uint32_t w, uint32_t h, uint32_t srgb) {
    bool whole = true;
    for (size_t k = 3; k < n && whole; k += 4) whole = rgba[k] == 255;
    if (whole || !srgb) return render_picture(handle, rgba, n, w, h, srgb);
    static float light[256];
    if (light[255] == 0) for (int k = 0; k < 256; k++) { const float x = (float)k / 255; light[k] = x <= 0.04045f ? x / 12.92f : SDL_powf((x + 0.055f) / 1.055f, 2.4f); }
    static uint8_t back[4096];
    if (back[4095] == 0) for (int k = 0; k < 4096; k++) { const float x = (float)k / 4095; back[k] = (uint8_t)((x <= 0.0031308f ? x * 12.92f : 1.055f * SDL_powf(x, 1 / 2.4f) - 0.055f) * 255 + 0.5f); }
    uint8_t *all = SDL_malloc(n ? n : 1);
    if (!all) return fail("memory");
    for (size_t k = 0; k + 3 < n; k += 4) {
        const float a = (float)rgba[k + 3] / 255;
        for (int i = 0; i < 3; i++) all[k + (size_t)i] = back[(int)(light[rgba[k + (size_t)i]] * a * 4095 + 0.5f)];
        all[k + 3] = rgba[k + 3];
    }
    const uint32_t id = render_picture(handle, all, n, w, h, srgb);
    SDL_free(all);
    return id;
}

/* The sheet with all letters, for whoever says where they stand: one number to a pixel, how far it is to the edge of a letter. The picture keeps its number when letters come to it. */
uint32_t render_flat_letters(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    uint32_t version, reach;
    const uint8_t *all = letters_sheet(&version, &reach);
    Flats *f = flats_of(g);
    if (!f || !all) return 0;
    if (f->letters && f->letters_are == version) return f->letters;
    const uint32_t side = LETTERS_SIDE;
    if (!transfer(g, &g->upload, &g->upload_size, side * side, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return 0;
    SDL_GPUTexture *t = texture(g, SDL_GPU_TEXTUREFORMAT_R8_UNORM, side, side, 6, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false);
    void *at = t ? SDL_MapGPUTransferBuffer(g->device, g->upload, true) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (at) { memcpy(at, all, (size_t)side * side); SDL_UnmapGPUTransferBuffer(g->device, g->upload); c = SDL_AcquireGPUCommandBuffer(g->device); }
    if (!c) { if (t) SDL_ReleaseGPUTexture(g->device, t); return fail("the sheet of letters"); }
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    SDL_UploadToGPUTexture(p, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = g->upload }, &(SDL_GPUTextureRegion){ .texture = t, .w = side, .h = side, .d = 1 }, false);
    SDL_EndGPUCopyPass(p);
    SDL_GenerateMipmapsForGPUTexture(c, t);
    if (!submit(c)) { SDL_ReleaseGPUTexture(g->device, t); return 0; }
    if (f->letters) { Picture *old = list_at(&g->pictures, f->letters); SDL_ReleaseGPUTexture(g->device, old->texture); old->texture = t; }
    else if (!(f->letters = list_add(&g->pictures, &(Picture){ .texture = t }))) { SDL_ReleaseGPUTexture(g->device, t); return fail("memory"); }
    f->letters_are = version;
    return f->letters;
}

/* The runs of a list: as many as fit together with their pictures. */
static bool flat_runs(Flats *f, uint32_t from, uint32_t to) {
    FlatRun *r = NULL;
    for (uint32_t k = from; k < to; k++) {
        FlatIs *q = &f->is[k];
        uint32_t at = 0;
        while (r && at < r->pictures_n && r->pictures[at] != q->picture) at++;
        if (!r || at == PICTURES) {
            if (f->runs_n == f->runs_room) {
                const uint32_t room = f->runs_room * 2 + 16;
                FlatRun *more = SDL_realloc(f->runs, room * sizeof *more);
                if (!more) return false;
                f->runs = more; f->runs_room = room;
            }
            r = &f->runs[f->runs_n++];
            *r = (FlatRun){ .first = k };
            at = 0;
        }
        if (at == r->pictures_n) r->pictures[r->pictures_n++] = q->picture;
        q->picture = at;
        r->n++;
    }
    return true;
}

/* What the next picture shows: the first `seen` for the camera, from far to near. `once`: see Flats. */
uint32_t render_flat_set(uint64_t handle, const float *all, size_t n, uint32_t seen, float once) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    if (!n) { if (g->flats) g->flats->n = g->flats->seen = g->flats->runs_n = 0; return 1; }
    problem[0] = 0;
    Flats *f = flats_of(g);
    if (!f) return 0;
    if (n % FLAT_WORDS || seen > n / FLAT_WORDS || n / FLAT_WORDS > 1 << 20) return fail("the list of flat pictures does not fit together");
    const uint32_t count = (uint32_t)(n / FLAT_WORDS);
    if (count > f->room) {
        SDL_free(f->is); SDL_free(f->was);
        f->room = count + count / 2 + 64;
        f->is = SDL_malloc(f->room * sizeof *f->is); f->was = SDL_malloc(f->room * sizeof *f->was);
        if (!f->is || !f->was) { f->room = f->n = 0; return fail("memory"); }
    }
    memcpy(f->is, all, n * 4);
    f->n = count; f->seen = seen; f->once = once; f->runs_n = 0; f->as_file = f->marked = f->moving = false;
    f->number = mix(mix(1, &once, 4), all, n * 4) | 1;
    for (uint32_t k = 0; k < seen; k++) { f->marked |= f->is[k].mark != 0; f->as_file |= !(f->is[k].flags & FLAT_LIT) && f->is[k].more[0] <= 0; }
    if (!flat_runs(f, 0, seen)) return fail("memory");
    f->seen_runs = f->runs_n;
    return flat_runs(f, seen, count) || fail("memory");
}

static bool flat_buffer(Gpu *g, SDL_GPUBuffer **b, uint32_t *size, uint32_t need) {
    if (*b && *size >= need) return true;
    if (*b) SDL_ReleaseGPUBuffer(g->device, *b);
    *size = need + need / 2 + 4096;
    *b = buffer(g, *size, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
    return *b || (*size = 0, fail("memory for flat pictures"));
}

/* Where each was in the last picture of this view, by its tag and by how many with that tag came before it. */
static bool flat_past(Gpu *g, Flats *f) {
    Own *o = g->o;
    if (!o->flats && !(o->flats = SDL_calloc(1, sizeof *o->flats))) return fail("memory");
    FlatPast *p = o->flats;
    bool same = p->n == f->seen, moving = false;
    for (uint32_t k = 0; same && k < f->seen; k++) same = p->tags[k] == f->is[k].tag;
    uint32_t room = 16, *table = NULL, *next = NULL;
    #define SLOT(tag) uint32_t at = (tag) * 2654435761u & (room - 1); while (table[at * 2] && table[at * 2] != (tag) + 1) at = (at + 1) & (room - 1)
    if (!same && p->n) {
        while (room < p->n * 2) room *= 2;
        table = SDL_calloc((size_t)room * 2 + p->n, 4);
        if (!table) return fail("memory");
        next = table + (size_t)room * 2;
        for (uint32_t k = p->n; k-- > 0; ) { SLOT(p->tags[k]); next[k] = table[at * 2 + 1]; table[at * 2] = p->tags[k] + 1; table[at * 2 + 1] = k + 1; }
    }
    for (uint32_t k = 0; k < f->seen; k++) {
        const FlatIs *q = &f->is[k];
        uint32_t from = 0;
        if (same) from = k + 1;
        else if (table) { SLOT(q->tag); from = table[at * 2 + 1]; if (from) table[at * 2 + 1] = next[from - 1]; }
        FlatWas *w = &f->was[k];
        memcpy(w, q, sizeof *w);
        w->mid[3] = 0;
        if (from) {
            const FlatWas *old = &p->was[from - 1];
            moving |= memcmp(old->mid, q->mid, 12) || memcmp(old->right, q->right, 12) || memcmp(old->up, q->up, 12);
            *w = *old;
            w->mid[3] = memcmp(p->uv + (size_t)(from - 1) * 4, q->uv, 16) ? 0.35f : 1;      /* another picture of the same: what was there before counts little */
            moving |= w->mid[3] < 1;
        } else moving = true;
    }
    #undef SLOT
    SDL_free(table);
    if (p->room < f->seen) {
        SDL_free(p->was); SDL_free(p->tags); SDL_free(p->uv);
        p->room = f->seen + f->seen / 2 + 64;
        p->was = SDL_malloc(p->room * sizeof *p->was); p->tags = SDL_malloc(p->room * 4); p->uv = SDL_malloc((size_t)p->room * 16);
        if (!p->was || !p->tags || !p->uv) { p->room = p->n = 0; return fail("memory"); }
    }
    for (uint32_t k = 0; k < f->seen; k++) { memcpy(&p->was[k], &f->is[k], sizeof *p->was); p->tags[k] = f->is[k].tag; memcpy(p->uv + (size_t)k * 4, f->is[k].uv, 16); }
    p->n = f->seen;
    f->moving = moving;
    return true;
}

/* Sends the list. `past`: the pictures of this view follow each other. */
static bool flat_send(Frame *f, bool past) {
    Gpu *g = f->g;
    Flats *t = g->flats;
    if (g->o->flats && (!t || !t->seen)) g->o->flats->n = 0;
    if (!t || !t->n) return true;
    past = past && !flat_once(g);
    if (past && !flat_past(g, t)) return false;
    const uint32_t a = t->n * (uint32_t)sizeof *t->is, b = past ? t->seen * (uint32_t)sizeof *t->was : 0;
    if (!flat_buffer(g, &t->list, &t->list_size, a) || (b && !flat_buffer(g, &t->before, &t->before_size, b)) || !transfer(g, &t->send, &t->send_size, (uint64_t)a + b, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return false;
    char *at = SDL_MapGPUTransferBuffer(g->device, t->send, true);
    if (!at) return fail("flat pictures");
    memcpy(at, t->is, a);
    if (b) memcpy(at + a, t->was, b);
    SDL_UnmapGPUTransferBuffer(g->device, t->send);
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(f->c);
    if (!p) return fail("flat pictures");
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t->send, 0 }, &(SDL_GPUBufferRegion){ t->list, 0, a }, true);
    if (b) SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t->send, a }, &(SDL_GPUBufferRegion){ t->before, 0, b }, true);
    SDL_EndGPUCopyPass(p);
    return true;
}

/* Draws those from `from` on, `n` of them. The pipeline is bound, and the list. */
static void flat_draws(Gpu *g, SDL_GPURenderPass *r, uint32_t from, uint32_t n) {
    const Flats *t = g->flats;
    for (uint32_t k = 0; k < t->runs_n; k++) {
        const FlatRun *q = &t->runs[k];
        const uint32_t a = SDL_max(from, q->first), b = SDL_min(from + n, q->first + q->n);
        if (a >= b) continue;
        SDL_GPUTextureSamplerBinding all[PICTURES];
        for (uint32_t i = 0; i < PICTURES; i++) {
            SDL_GPUTexture *pic = i < q->pictures_n ? picture_at(g, q->pictures[i]) : NULL;
            all[i] = (SDL_GPUTextureSamplerBinding){ pic ? pic : g->white, t->sampler };
        }
        SDL_BindGPUFragmentSamplers(r, 0, all, PICTURES);
        SDL_DrawGPUPrimitives(r, 6, b - a, 0, a);
    }
}
static void flat_thin(Gpu *g, SDL_GPURenderPass *r, SDL_GPUGraphicsPipeline *how) {
    SDL_BindGPUGraphicsPipeline(r, how);
    SDL_BindGPUVertexStorageBuffers(r, 0, &g->flats->list, 1);
    SDL_BindGPUFragmentStorageBuffers(r, 0, &g->flats->list, 1);
}

/* Those of one record, in the pass of the see-through things. */
static bool flat_draw(Frame *f, SDL_GPURenderPass *r, const Draw *d, SDL_GPUBuffer *const lamps[3], const SDL_GPUTextureSamplerBinding maps[7]) {
    Gpu *g = f->g;
    Flats *t = g->flats;
    if (!t || !t->list) return true;
    const AirGiven air = air_given(g);
    if (!air.sum) return false;
    const float how[4] = { t->once, t->once > 0 ? 0 : ((const Field *)(f->globals + GIVEN / 4))->shift[2] };
    SDL_PushGPUVertexUniformData(f->c, 1, how, sizeof how);
    SDL_PushGPUFragmentUniformData(f->c, 1, air.numbers, air.bytes);
    SDL_PushGPUFragmentUniformData(f->c, 2, how, sizeof how);
    SDL_BindGPUGraphicsPipeline(r, t->card);
    SDL_BindGPUVertexStorageBuffers(r, 0, &t->list, 1);
    SDL_BindGPUVertexSamplers(r, 0, (SDL_GPUTextureSamplerBinding[3]){ maps[4], maps[6], maps[2] }, 3);
    SDL_BindGPUFragmentStorageBuffers(r, 0, (SDL_GPUBuffer *[4]){ lamps[0], lamps[1], lamps[2], t->list }, 4);
    SDL_BindGPUFragmentSamplers(r, PICTURES, (SDL_GPUTextureSamplerBinding[4]){ maps[0], maps[1], { air.sum, g->clamp }, { air.sunny, g->clamp } }, 4);
    flat_draws(g, r, d->order, d->copies);
    return true;
}
/* Behind all see-through things, in the same pass: their depth, for what comes after. */
static void flat_deep(Frame *f, SDL_GPURenderPass *r) { if (f->g->flats && f->g->flats->seen && !(flat_once(f->g) && !f->g->flats->marked)) { flat_thin(f->g, r, f->g->flats->deep); flat_draws(f->g, r, 0, f->g->flats->seen); } }
/* The same into another depth picture, for when water lies over the first. */
static bool flat_deep_into(Frame *f, SDL_GPUTexture *near, uint32_t w, uint32_t h) {
    if (!f->g->flats || !f->g->flats->seen) return true;
    SDL_GPUDepthStencilTargetInfo dt = depth(near, true, true);
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, NULL, 0, &dt);
    if (!r) return fail("flat pictures");
    view(r, 0, 0, w, h);
    flat_thin(f->g, r, f->g->flats->deep_only);
    flat_draws(f->g, r, 0, f->g->flats->seen);
    SDL_EndGPURenderPass(r);
    return true;
}
static void flat_tag(Frame *f, SDL_GPURenderPass *r) { if (f->g->flats && f->g->flats->seen) { flat_thin(f->g, r, f->g->flats->tag); flat_draws(f->g, r, 0, f->g->flats->seen); } }
/* Their outlines. The numbers for `Behind` are there already. */
static void flat_marks(Frame *f, SDL_GPURenderPass *r, const float behind[8]) {
    Gpu *g = f->g;
    if (!flat_marked(g)) return;
    SDL_PushGPUFragmentUniformData(f->c, 0, behind, 32);
    flat_thin(g, r, g->flats->mark);
    SDL_BindGPUFragmentSamplers(r, PICTURES, &(SDL_GPUTextureSamplerBinding){ g->o->t.near[g->o->t.now], g->clamp }, 1);
    flat_draws(g, r, 0, g->flats->seen);
}

/* Which of those that throw a shadow a shadow picture can show, as a number. */
static uint64_t flat_shade(const Gpu *g, uint64_t h, const float *m) {
    const Flats *t = g->flats;
    if (!t || t->n == t->seen) return h;
    for (uint32_t k = t->seen; k < t->n; k++) {
        const FlatIs *q = &t->is[k];
        const float x = q->mid[0], y = q->mid[1], z = q->mid[2];
        const float far = 0.5f * (SDL_sqrtf(q->right[0] * q->right[0] + q->right[1] * q->right[1] + q->right[2] * q->right[2]) + SDL_sqrtf(q->up[0] * q->up[0] + q->up[1] * q->up[1] + q->up[2] * q->up[2]));
        const float w = m[3] * x + m[7] * y + m[11] * z + m[15];
        bool out = false;
        for (int i = 0; i < 2 && !out; i++) {
            const float a = m[i] * x + m[4 + i] * y + m[8 + i] * z + m[12 + i];
            const float s = far * SDL_sqrtf((m[i] * m[i] + m[4 + i] * m[4 + i] + m[8 + i] * m[8 + i])), sw = far * SDL_sqrtf(m[3] * m[3] + m[7] * m[7] + m[11] * m[11]);
            out = a > w + s + sw || a < -w - s - sw;
        }
        if (!out) h = mix(h, q, sizeof *q);
    }
    return h;
}
static void flat_shadow(Frame *f, SDL_GPURenderPass *r, uint32_t atlas) {
    const Flats *t = f->g->flats;
    if (!t || t->n == t->seen) return;
    flat_thin(f->g, r, t->shadow[atlas != 0]);
    flat_draws(f->g, r, t->seen, t->n - t->seen);
}

/* Where each pixel of them was one picture before. */
static bool flat_moves(Frame *f, const Settle *k, uint32_t iw, uint32_t ih) {
    Gpu *g = f->g;
    Flats *t = g->flats;
    if (!t || !t->seen || !t->moving || !t->before) return true;
    push(f, f->globals);
    SDL_PushGPUVertexUniformData(f->c, 1, k, sizeof *k);
    SDL_PushGPUFragmentUniformData(f->c, 1, k, sizeof *k);
    SDL_GPUColorTargetInfo to = colour(g->o->t.move, NULL);
    to.load_op = SDL_GPU_LOADOP_LOAD; to.cycle = false;
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, &to, 1, NULL);
    if (!r) return fail("pass");
    view(r, 0, 0, iw, ih);
    SDL_BindGPUGraphicsPipeline(r, t->move);
    SDL_BindGPUVertexStorageBuffers(r, 0, (SDL_GPUBuffer *[2]){ t->list, t->before }, 2);
    SDL_BindGPUFragmentStorageBuffers(r, 0, &t->list, 1);
    SDL_BindGPUFragmentSamplers(r, PICTURES, &(SDL_GPUTextureSamplerBinding){ g->o->t.near[g->o->t.now], g->clamp }, 1);
    flat_draws(g, r, 0, t->seen);
    SDL_EndGPURenderPass(r);
    return true;
}
