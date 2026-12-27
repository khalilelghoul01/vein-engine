/* Swarms on the graphics card. Every picture goes through all members of all swarms once and keeps those that the camera or a lamp
   sees, sorted by view and form. No list of them passes through the processor: it only sends what each swarm is like. */
#include "many_own.h"
#include <math.h>
#include <string.h>

enum { IN = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, OUT = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, SHOWN = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
       WHAT = SDL_GPU_BUFFERUSAGE_INDIRECT };
static const uint32_t USE[BUFFERS] = { [SWARMS] = IN | SHOWN, [VIEWS] = IN, [ARGS] = IN | OUT | WHAT, [LISTS] = IN | OUT, [COUNTERS] = IN | OUT | WHAT,
    [SEEN] = IN | OUT | SHOWN, [ENTRIES] = IN | OUT, [ORDER] = OUT | SHOWN, [PYRAMID] = IN | OUT, [LIT] = IN | OUT, [LAND] = IN | OUT, [KEPT] = IN | OUT, [CHASERS] = IN | OUT, [TOUCHED] = OUT, [SORTED] = IN | OUT, [SUMS] = IN | OUT, [PLANTED] = IN,
    [CROWNS] = IN | OUT, [BATCHES] = IN | OUT, [LEAF_LISTS] = IN | OUT, [LEAF_ARGS] = OUT | WHAT, [LEAVES] = OUT | SHOWN, [CELLS] = IN };

bool many_room_for(Many *m, int which, uint64_t need) {
    if (m->buffers[which] && m->rooms[which] >= need) return true;
    if (need > UINT32_MAX) return SDL_SetError("too many things for this graphics card");
    if (m->buffers[which]) SDL_ReleaseGPUBuffer(m->device, m->buffers[which]);
    m->rooms[which] = (uint32_t)need;
    m->buffers[which] = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = USE[which], .size = (uint32_t)need });
    return m->buffers[which] != NULL;
}
static bool lists(Many *m) {
    const uint64_t n = SDL_max(m->members, 1024);
    if (m->most_entries < n) m->most_entries = (uint32_t)n;
    return many_room_for(m, SEEN, n * 32) && many_room_for(m, ENTRIES, m->most_entries * 8ull) && many_room_for(m, ORDER, m->most_entries * 4ull);
}

Many *many_open(uint64_t gpu, SDL_GPUDevice *device, const char *code, size_t size) {
    Many *m = SDL_calloc(1, sizeof *m);
    if (!m) return NULL;
    m->device = device; m->code = code; m->code_size = size;
    static const struct { const char *name; uint32_t in, out, textures, uniforms, x, y; } make[KERNELS] = {
        [K_LOOK] = { "many_look", 8, 5, 0, 2, 256, 1 }, [K_SUMS] = { "many_sums", 0, 2, 0, 1, 1, 1 }, [K_ARGS] = { "many_args", 2, 1, 0, 1, 64, 1 },
        [K_ORDER] = { "many_order", 2, 2, 0, 1, 64, 1 }, [K_PYRAMID] = { "detail_pyramid", 0, 1, 1, 1, 16, 16 }, [K_PYRAMID_MORE] = { "detail_pyramid_more", 0, 1, 0, 1, 16, 16 },
        [K_SORT_COUNT] = { "many_sort_count", 3, 1, 0, 2, BLOCK, 1 }, [K_SORT_SUM] = { "many_sort_sum", 1, 1, 0, 0, 32, 1 }, [K_SORT] = { "many_sort", 4, 2, 0, 2, BLOCK, 1 },
        [K_LIT] = { "many_lit", 1, 1, 1, 1, 8, 8 }, [K_LIT_AROUND] = { "many_lit_around", 0, 1, 0, 1, 8, 8 },
        [K_CROWN] = { "many_crown", 7, 3, 0, 2, 128, 1 }, [K_LEAF_SUMS] = { "many_leaf_sums", 0, 2, 0, 1, 1, 1 },
        [K_LEAF_ARGS] = { "many_leaf_args", 1, 1, 0, 1, 64, 1 }, [K_LEAF_ORDER] = { "many_leaf_order", 2, 2, 0, 1, 64, 1 },
        [K_LAND] = { "many_land", 0, 1, 2, 1, 8, 8 },
        [K_STEP] = { "many_step", 2, 3, 0, 1, 64, 1 } };
    bool ok = (m->swarms = SDL_malloc(MOST_SWARMS * SWARM * 4)) != NULL;
    for (int k = 0; k < KERNELS && ok; k++) {
        ok = render_kernel(gpu, &m->kernels[k], &(SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)code, .code_size = size, .entrypoint = make[k].name,
            .format = SDL_GPU_SHADERFORMAT_MSL, .num_samplers = make[k].textures, .num_readonly_storage_buffers = make[k].in, .num_readwrite_storage_buffers = make[k].out,
            .num_uniform_buffers = make[k].uniforms, .threadcount_x = make[k].x, .threadcount_y = make[k].y, .threadcount_z = 1 });
    }
    m->most_entries = 1 << 18; m->most_crowns = 1 << 13; m->most_batches = 1 << 16;
    ok = ok && (m->download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = (COUNTS + TOUCHED_N) * 4 * TOLD }));
    if (!ok) { many_close(m); return NULL; }
    return m;
}

void many_model_free(Many *m, Model *k) {
    SDL_GPUBuffer *b[] = { k->places, k->looks, k->indices, k->holds, k->poses };
    for (int i = 0; i < 5; i++) if (b[i]) SDL_ReleaseGPUBuffer(m->device, b[i]);
    many_crown_free(m, &k->crown); many_card_free(m, &k->card);
    *k = (Model){ 0 };
}

void many_close(Many *m) {
    if (!m) return;
    many_cards_close(m);
    folk_close(m);
    for (int k = 0; k < KERNELS; k++) if (m->kernels[k]) SDL_ReleaseGPUComputePipeline(m->device, m->kernels[k]);
    for (int k = 0; k < BUFFERS; k++) if (m->buffers[k]) SDL_ReleaseGPUBuffer(m->device, m->buffers[k]);
    for (uint32_t k = 0; k < m->models_n; k++) many_model_free(m, &m->models[k]);
    for (int k = 0; k < 3; k++) { SDL_GPUTexture *t = k < 2 ? m->above[k] : m->deep; if (t) SDL_ReleaseGPUTexture(m->device, t); }
    if (m->upload) SDL_ReleaseGPUTransferBuffer(m->device, m->upload);
    if (m->download) SDL_ReleaseGPUTransferBuffer(m->device, m->download);
    if (m->send) SDL_ReleaseGPUTransferBuffer(m->device, m->send);
    SDL_free(m->models); SDL_free(m->swarms); SDL_free(m->args); SDL_free(m->lists);
    SDL_free(m);
}

/* ---- the models ---- */

/* A direction as a point on an unfolded octahedron, both from -1 to 1. */
void many_fold(const float *n, float *x, float *y) {
    float l = fabsf(n[0]) + fabsf(n[1]) + fabsf(n[2]);
    if (!(l > 0)) { *x = *y = 0; return; }
    float a = n[0] / l, b = n[1] / l;
    *x = n[2] >= 0 ? a : (1 - fabsf(b)) * (a >= 0 ? 1.0f : -1.0f);
    *y = n[2] >= 0 ? b : (1 - fabsf(a)) * (b >= 0 ? 1.0f : -1.0f);
}
typedef struct { int16_t normal[2]; uint16_t tangent[2]; float uv[2]; } Look;    /* as DetailLook */

bool many_make_room(Many *m, uint32_t members) { if (m->members < members) m->members = members; return lists(m); }

/* Keeps a model. Answers its id, or 0: then it still belongs to the caller. */
uint32_t many_add(Many *m, const Model *k) {
    uint32_t id = 0;
    while (id < m->models_n && m->models[id].places) id++;
    if (id == m->models_n) {
        Model *more = SDL_realloc(m->models, (id * 2 + 8) * sizeof *more);
        if (!more) return 0;
        SDL_memset(more + id, 0, (id + 8) * sizeof *more); m->models = more; m->models_n = id * 2 + 8;
    }
    m->models[id] = *k;
    return id + 1;
}

/* All forms of a model, and room for `members` things in one picture: taken now, so that no picture has to wait for it. Answers an id, or 0. */
uint32_t render_many_put(uint64_t gpu, const float *v, size_t vn, const uint32_t *ix, size_t in, uint32_t members) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return 0;
    if (!vn || vn % STRIDE || !in || in % 3 || vn / STRIDE > 1u << 26 || in > 1u << 28) return render_refuse("the forms of the model do not fit together");
    const uint32_t n = (uint32_t)(vn / STRIDE), sizes[3] = { n * 12, n * 16, (uint32_t)in * 4 };
    for (size_t k = 0; k < in; k++) if (ix[k] >= n) return render_refuse("the forms of the model do not fit together");
    if (!many_make_room(m, members)) return render_refuse("memory for so many things");
    Model k = { .vertices = n, .index_count = (uint32_t)in };
    k.places = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = SHOWN, .size = sizes[0] });
    k.looks = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = SHOWN, .size = sizes[1] });
    k.indices = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = SDL_GPU_BUFFERUSAGE_INDEX, .size = sizes[2] });
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = sizes[0] + sizes[1] + sizes[2] });
    char *to = t ? SDL_MapGPUTransferBuffer(m->device, t, false) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (to) {
        float *places = (float *)to;
        Look *looks = (Look *)(to + sizes[0]);
        for (uint32_t i = 0; i < n; i++) {
            const float *p = v + (size_t)i * STRIDE;
            Look l;
            float x, y;
            memcpy(places + i * 3, p, 12);
            many_fold(p + 3, &x, &y);
            l.normal[0] = (int16_t)lrintf(x * 32767); l.normal[1] = (int16_t)lrintf(y * 32767);
            many_fold(p + 8, &x, &y);
            l.tangent[0] = (uint16_t)(((uint32_t)lrintf((x + 1) * 32767) & 0xfffe) | (p[11] < 0)); l.tangent[1] = (uint16_t)lrintf((y + 1) * 32767);
            l.uv[0] = p[6]; l.uv[1] = p[7];
            looks[i] = l;
        }
        memcpy(to + sizes[0] + sizes[1], ix, sizes[2]);
        SDL_UnmapGPUTransferBuffer(m->device, t);
        if (k.places && k.looks && k.indices) c = SDL_AcquireGPUCommandBuffer(m->device);
    }
    bool ok = c != NULL;
    if (c) {
        SDL_GPUBuffer *b[3] = { k.places, k.looks, k.indices };
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        for (uint32_t i = 0, from = 0; i < 3; from += sizes[i++])
            SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, from }, &(SDL_GPUBufferRegion){ b[i], 0, sizes[i] }, false);
        SDL_EndGPUCopyPass(p);
        ok = SDL_SubmitGPUCommandBuffer(c);
    }
    if (t) SDL_ReleaseGPUTransferBuffer(m->device, t);
    const uint32_t id = ok ? many_add(m, &k) : 0;
    if (!id) { many_model_free(m, &k); return render_refuse("the forms of the model"); }
    return id;
}

uint64_t asset_forms_make(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn);
uint32_t asset_afar(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn, const float *looks, size_t ln, float *out, size_t on);
uint64_t asset_detail_size(uint64_t made, uint32_t what);
void asset_detail_take(uint64_t made, uint32_t what, uint32_t *out, size_t n);
void asset_detail_free(uint64_t made);

/* The same, for a model that has no forms yet. `table`: how many forms, 8 errors, then the parts of each form. `far`: as asset_afar. */
uint32_t render_many_cook(uint64_t gpu, const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn, const float *looks, size_t ln, uint32_t members,
                          uint32_t *table, size_t tn, float *far, size_t fn) {
    const uint64_t made = asset_forms_make(v, vn, ix, in, parts, pn);
    if (!made) return render_refuse("the forms of the model");
    uint32_t *all[4] = { 0 }, n[4], id = 0;
    bool ok = true;
    for (uint32_t k = 0; k < 4 && ok; k++) {
        n[k] = (uint32_t)asset_detail_size(made, k);
        ok = (all[k] = SDL_malloc(n[k] * 4 + 4)) != NULL;
        if (ok) asset_detail_take(made, k, all[k], n[k]);
    }
    asset_detail_free(made);
    ok = ok && n[3] && n[3] <= 8 && n[2] == n[3] * pn && tn >= 9 + n[2];
    if (ok) {
        table[0] = n[3];
        memcpy(table + 1, all[3], n[3] * 4);
        memcpy(table + 9, all[2], n[2] * 4);
        asset_afar(v, vn, ix, in, parts, pn, looks, ln, far, fn);
        id = render_many_put(gpu, (const float *)(const void *)all[0], n[0], all[1], n[1], members);
    } else render_refuse("the forms of the model");
    for (int k = 0; k < 4; k++) SDL_free(all[k]);
    return id;
}

void render_many_free(uint64_t gpu, uint32_t id) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (m && id && id <= m->models_n) many_model_free(m, &m->models[id - 1]);
}

/* ---- one picture ---- */

/* What the next picture shows: 128 numbers per swarm and 8 per draw, as in many.metal. The first 64 lists and draws are for dots. */
uint32_t render_many_set(uint64_t gpu, const uint32_t *swarms, size_t sn, const uint32_t *args, size_t an, uint32_t lists_n) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return 0;
    m->swarms_n = 0;
    m->ready = false;
    if (!sn) return 1;
    if (sn % SWARM || sn / SWARM > MOST_SWARMS || an % ARG || an / ARG < DOT_LISTS || lists_n < DOT_LISTS || lists_n > 1u << 16) return render_refuse("the lists of swarms do not fit together");
    for (size_t k = DOT_LISTS; k < an / ARG; k++) if (args[k * ARG + 5] >= lists_n) return render_refuse("the lists of swarms do not fit together");
    if (an > m->args_room) {
        uint32_t *more = SDL_realloc(m->args, an * 8);
        if (!more) return render_refuse("memory");
        m->args = more; m->args_room = (uint32_t)an * 2;
    }
    memcpy(m->swarms, swarms, sn * 4);
    for (size_t k = 0; k < sn; k += SWARM) if (swarms[k + S_PLANTED]) {
        const uint32_t id = swarms[k + S_PLANTED];
        if (id > m->planted_n || m->lists[id - 1].count != swarms[k + S_COUNT]) return render_refuse("a list of places that is not there");
        ((uint32_t *)m->swarms)[k + S_PLANTED] = m->lists[id - 1].first;
    }
    m->crowns_n = 0;
    for (size_t k = 0; k < sn; k += SWARM) if (swarms[k + S_CROWN]) {
        const uint32_t id = swarms[k + S_CROWN];
        if (id > m->models_n || !m->models[id - 1].crown.slot) return render_refuse("a model without leaves");
        const float from = many_card_from();
        ((uint32_t *)m->swarms)[k + S_CROWN] = m->models[id - 1].crown.slot;
        if (m->models[id - 1].card.look[0]) memcpy(m->swarms + k + S_CROWN + 2, &from, 4);
        ((uint32_t *)m->swarms)[k + S_CROWN + 1] = m->crowns_n;
        m->crowned[m->crowns_n++] = id;
    }
    memcpy(m->args, args, an * 4);
    m->swarms_n = (uint32_t)(sn / SWARM); m->args_n = (uint32_t)(an / ARG); m->lists_n = lists_n;
    uint64_t h = 14695981039346656037ull;
    for (size_t k = 0; k < sn; k++) h = (h ^ swarms[k]) * 1099511628211ull;
    m->number = h ^ folk_number(m);
    return 1;
}

/* The pieces of ground under the next picture's swarms, 12 numbers each as in `Land`. */
uint32_t render_many_lands(uint64_t gpu, const uint32_t *lands, size_t n) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return 0;
    m->lands_n = 0;
    if (n % LAND_NUMBERS || n / LAND_NUMBERS > LANDS) return render_refuse("the pieces of ground do not fit together");
    memcpy(m->lands, lands, n * 4);
    uint64_t all = 0;
    for (size_t k = 0; k < n / LAND_NUMBERS; k++) {
        const Land *l = &m->lands[k];
        if (l->side == 0 || l->side > WIDEST || l->first != all) return render_refuse("the pieces of ground do not fit together");
        all += (uint64_t)l->side * l->side;
    }
    if (n && (!m->buffers[LAND] || m->rooms[LAND] < all * 4)) {
        if (!many_room_for(m, LAND, all * 4)) return render_refuse("memory for the ground");
        memset(m->kept, 0, sizeof m->kept);
    }
    for (int k = 0; k < 3 && n; k++) {
        SDL_GPUTexture **t = k < 2 ? &m->above[k] : &m->deep;
        if (*t) continue;
        *t = SDL_CreateGPUTexture(m->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_2D, .format = k < 2 ? SDL_GPU_TEXTUREFORMAT_R32_FLOAT : SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
            .usage = k < 2 ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER : SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,
            .width = WIDEST, .height = WIDEST, .layer_count_or_depth = 1, .num_levels = 1 });
        if (!*t) return render_refuse("memory for the ground");
    }
    m->lands_n = (uint32_t)(n / LAND_NUMBERS);
    return 1;
}

bool many_land(const Many *m, uint32_t k, ManyLand *out) {
    if (!m || !m->swarms_n || k >= m->lands_n) return false;
    const Land *l = &m->lands[k];
    *out = (ManyLand){ .draws = l->draws, .draws_n = l->draws_n };
    const float half = l->wide * 0.5f, x = l->x + half, z = l->z + half;
    for (int i = 0; i < 2; i++) {                            /* along x to the right, along z down, and from `from` down into the picture */
        const float from = i ? l->own : l->top, deep = SDL_max(from - l->low, 0.01f);
        const float c[16] = { 1 / half, 0, 0, 0,  0, 0, -1 / deep, 0,  0, -1 / half, 0, 0,  -x / half, z / half, from / deep, 1 };
        memcpy(out->clip[i], c, sizeof c);
    }
    return true;
}
bool many_land_kept(Many *m, uint32_t k, uint64_t look) {
    const Land *l = &m->lands[k];
    look = (look ^ l->first ^ (uint64_t)l->side << 32) * 1099511628211ull | 1;
    if (m->kept[k] == look) return true;
    m->kept[k] = look;
    if (SDL_getenv("RENDER_MANY")) SDL_Log("many: ground %u looked at, %u squares wide, %u draws", k, l->side, l->draws_n);
    return false;
}
SDL_GPURenderPass *many_land_look(Many *m, SDL_GPUCommandBuffer *c, uint32_t k, int which) {
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(c, &(SDL_GPUColorTargetInfo){ .texture = m->above[which], .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE, .cycle = false }, 1,
        &(SDL_GPUDepthStencilTargetInfo){ .texture = m->deep, .clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_DONT_CARE,
            .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE, .cycle = false });
    const float side = (float)m->lands[k].side;
    if (r) SDL_SetGPUViewport(r, &(SDL_GPUViewport){ 0, 0, side, side, 0, 1 });
    if (r) SDL_SetGPUScissor(r, &(SDL_Rect){ 0, 0, (int)side, (int)side });
    return r;
}
bool many_land_done(Many *m, SDL_GPUCommandBuffer *c, uint32_t k, SDL_GPUSampler *any) {
    const Land *l = &m->lands[k];
    struct { float high[4]; uint32_t what[4]; } u = { { l->top, SDL_max(l->own, l->low + 0.01f), l->low }, { l->first, l->side } };
    SDL_PushGPUComputeUniformData(c, 0, &u, sizeof u);
    SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, &(SDL_GPUStorageBufferReadWriteBinding){ .buffer = m->buffers[LAND] }, 1);
    if (!p) return false;
    SDL_BindGPUComputePipeline(p, m->kernels[K_LAND]);
    SDL_BindGPUComputeSamplers(p, 0, (SDL_GPUTextureSamplerBinding[2]){ { m->above[0], any }, { m->above[1], any } }, 2);
    SDL_DispatchGPUCompute(p, (l->side + 7) / 8, (l->side + 7) / 8, 1);
    SDL_EndGPUComputePass(p);
    return true;
}
void many_forget(Many *m) { if (m) { memset(m->kept, 0, sizeof m->kept); for (int k = 0; k < KEEPS; k++) if (m->keeps[k].fresh || m->grew) m->keeps[k].count = 0; m->was_n = 0; folk_forget(m); } }

bool many_folks(const Many *m) { return m && m->swarms_n && folk_number(m); }
uint64_t many_number(const Many *m) { return m && m->swarms_n ? m->number : 0; }
SDL_GPUBuffer *many_seen(const Many *m) { return m && m->ready ? m->buffers[SEEN] : NULL; }
uint32_t many_room(const Many *m) { return m && m->swarms_n ? m->all.most[0] : 0; }
bool many_sways(const Many *m) { return m && m->swarms_n && m->sways; }

/* A clip matrix as the shader needs it: the sides of what it shows, and how large a metre is. `high`: pixels. */
static void view_of(float *out, const float *clip, uint32_t sides, float high, float error, float dot, float disc) {
    memcpy(out, clip, 64);
    for (int k = 0; k < 6; k++) {                            /* left, right, bottom, top, far, near */
        const int row = k / 2;
        float *s = out + 16 + k * 4, l = 0;
        for (int i = 0; i < 4; i++) {
            const float x = clip[i * 4 + row], w = clip[i * 4 + 3];
            s[i] = k == 5 ? x : k % 2 || k == 4 ? w - x : w + x;
        }
        l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
        for (int i = 0; i < 4; i++) s[i] /= l > 1e-12f ? l : 1;
    }
    out[40] = 0.5f * high * sqrtf(clip[1] * clip[1] + clip[5] * clip[5] + clip[9] * clip[9]);
    out[41] = error; out[42] = dot; out[43] = disc;
    memcpy(out + 44, (uint32_t[4]){ sides }, 16);
    /* Where x, y and w are 0 is the eye. The sun has none: there it is the way against z. */
    const float *c = clip;
    if (c[3] == 0 && c[7] == 0 && c[11] == 0) {
        const float l = sqrtf(c[2] * c[2] + c[6] * c[6] + c[10] * c[10]);
        for (int i = 0; i < 3; i++) out[48 + i] = -c[i * 4 + 2] / (l > 0 ? l : 1);
        out[51] = 0;
        return;
    }
    const float a[3] = { c[0], c[4], c[8] }, b[3] = { c[1], c[5], c[9] }, d[3] = { c[3], c[7], c[11] }, r[3] = { -c[12], -c[13], -c[15] };
    float n[3][3];
    const float *rows[3] = { a, b, d };
    for (int k = 0; k < 3; k++) for (int i = 0; i < 3; i++) {
        const float *p = rows[(k + 1) % 3], *q = rows[(k + 2) % 3];
        n[k][i] = p[(i + 1) % 3] * q[(i + 2) % 3] - p[(i + 2) % 3] * q[(i + 1) % 3];
    }
    const float all = a[0] * n[0][0] + a[1] * n[0][1] + a[2] * n[0][2];
    for (int i = 0; i < 3; i++) out[48 + i] = (r[0] * n[0][i] + r[1] * n[1][i] + r[2] * n[2][i]) / (fabsf(all) > 1e-30f ? all : 1);
    out[51] = 1;
}

typedef struct { int kernel; int out[8], outs; int in[8], ins; uint32_t from; } Step;     /* from: where in COUNTERS it says how many groups */
static SDL_GPUComputePass *begin(Many *m, SDL_GPUCommandBuffer *c, const Step *s) {
    SDL_GPUStorageBufferReadWriteBinding rw[8] = { 0 };
    SDL_GPUBuffer *in[8];
    for (int i = 0; i < s->outs; i++) rw[i] = (SDL_GPUStorageBufferReadWriteBinding){ .buffer = m->buffers[s->out[i]] };
    for (int i = 0; i < s->ins; i++) in[i] = m->buffers[s->in[i]];
    const bool deep = s->kernel == K_PYRAMID || s->kernel == K_PYRAMID_MORE;
    if (deep) SDL_PushGPUComputeUniformData(c, 0, &m->past, sizeof m->past);
    else if (s->kernel >= K_LIT) SDL_PushGPUComputeUniformData(c, 0, &m->back, sizeof m->back);
    else SDL_PushGPUComputeUniformData(c, 0, &m->all, sizeof m->all);
    if (s->kernel == K_LOOK || s->kernel == K_CROWN) SDL_PushGPUComputeUniformData(c, 1, &m->past, sizeof m->past);
    SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, rw, (Uint32)s->outs);
    if (!p) return NULL;
    SDL_BindGPUComputePipeline(p, m->kernels[s->kernel]);
    if (s->ins) SDL_BindGPUComputeStorageBuffers(p, 0, in, (Uint32)s->ins);
    return p;
}
static bool step(Many *m, SDL_GPUCommandBuffer *c, const Step *s, uint32_t groups) {
    SDL_GPUComputePass *p = begin(m, c, s);
    if (!p) return false;
    if (groups) SDL_DispatchGPUCompute(p, groups, 1, 1); else SDL_DispatchGPUComputeIndirect(p, m->buffers[COUNTERS], (s->from ? s->from : C_NEXT) * 4);
    SDL_EndGPUComputePass(p);
    return true;
}

/* The last depth, halved again and again, each number the farthest of its square. */
static uint32_t bits(uint32_t n) { uint32_t b = 0; while (n) { b++; n >>= 1; } return b; }
/* The same order each time, for pictures that must repeat: many_sort in many.metal. */
static bool sorted(Many *m, SDL_GPUCommandBuffer *c) {
    uint32_t how[16][4], n = 0, most = 1;
    for (uint32_t k = 0; k < m->swarms_n; k++) {
        const uint32_t *u = (const uint32_t *)m->swarms + k * SWARM;
        most = SDL_max(most, SDL_max(u[S_COUNT], u[S_PLANTED + 1] + 1));
    }
    for (uint32_t b = 0; b < bits(m->swarms_n - 1); b += 4) memcpy(how[n++], (uint32_t[4]){ 0, b }, 16);
    for (uint32_t b = 0; b < bits(most - 1); b += 4) memcpy(how[n++], (uint32_t[4]){ 0, 8 + b }, 16);
    for (uint32_t b = 0; b < bits(m->lists_n - 1); b += 4) memcpy(how[n++], (uint32_t[4]){ 1, b }, 16);
    if (!many_room_for(m, SORTED, m->rooms[ENTRIES]) || !many_room_for(m, SUMS, ((m->most_entries + BLOCK - 1) / BLOCK) * 64ull)) return false;
    for (uint32_t k = 0; k < n; k++) {
        SDL_PushGPUComputeUniformData(c, 1, how[k], 16);
        if (!step(m, c, &(Step){ K_SORT_COUNT, { SUMS }, 1, { COUNTERS, ENTRIES, SEEN }, 3, 0 }, 0) || !step(m, c, &(Step){ K_SORT_SUM, { SUMS }, 1, { COUNTERS }, 1, 0 }, 1)
            || !step(m, c, &(Step){ K_SORT, { SORTED, ORDER }, 2, { COUNTERS, ENTRIES, SEEN, SUMS }, 4, 0 }, 0)) return false;
        SDL_GPUBuffer *b = m->buffers[ENTRIES]; m->buffers[ENTRIES] = m->buffers[SORTED]; m->buffers[SORTED] = b;
        const uint32_t r = m->rooms[ENTRIES]; m->rooms[ENTRIES] = m->rooms[SORTED]; m->rooms[SORTED] = r;
    }
    return true;
}

static bool pyramid(Many *m, SDL_GPUCommandBuffer *c, const ManyFor *f) {
    uint32_t wide = 1, high = 1, levels = 1, cells = 0;
    const uint32_t w = f->last ? f->last_w : 4, h = f->last ? f->last_h : 4;
    while (wide * 4 < w) wide *= 2;
    while (high * 4 < h) high *= 2;
    while (levels < 9 && wide >> levels && high >> levels) levels++;
    for (uint32_t k = 0; k < levels; k++) cells += (wide >> k) * (high >> k);
    if (!many_room_for(m, PYRAMID, cells * 4ull)) return false;
    if (!f->last) return true;
    memcpy(m->past.clip, f->last_clip, 64);
    m->past.size[0] = (float)w; m->past.size[1] = (float)h;
    memcpy(m->past.levels, (uint32_t[4]){ wide, high, levels, 1 }, 16);
    SDL_GPUComputePass *p = begin(m, c, &(Step){ K_PYRAMID, { PYRAMID }, 1, { 0 }, 0, 0 });
    if (!p) return false;
    SDL_BindGPUComputeSamplers(p, 0, &(SDL_GPUTextureSamplerBinding){ f->last, f->any }, 1);
    SDL_DispatchGPUCompute(p, (w + 63) / 64, (h + 63) / 64, 1);
    SDL_EndGPUComputePass(p);
    if (levels <= 5) return true;
    p = begin(m, c, &(Step){ K_PYRAMID_MORE, { PYRAMID }, 1, { 0 }, 0, 0 });
    if (!p) return false;
    SDL_DispatchGPUCompute(p, (wide / 16 + 15) / 16, (high / 16 + 15) / 16, 1);
    SDL_EndGPUComputePass(p);
    return true;
}

static bool inverse(const float *a, float *out) {
    double m[4][8] = { 0 };
    for (int r = 0; r < 4; r++) { for (int c = 0; c < 4; c++) m[r][c] = a[c * 4 + r]; m[r][4 + r] = 1; }
    for (int c = 0; c < 4; c++) {
        int best = c;
        for (int r = c + 1; r < 4; r++) if (fabs(m[r][c]) > fabs(m[best][c])) best = r;
        if (fabs(m[best][c]) < 1e-30) return false;
        for (int k = 0; k < 8; k++) { double t = m[c][k]; m[c][k] = m[best][k]; m[best][k] = t; }
        for (int r = 0; r < 4; r++) if (r != c) { const double f = m[r][c] / m[c][c]; for (int k = c; k < 8; k++) m[r][k] -= f * m[c][k]; }
    }
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) out[c * 4 + r] = (float)(m[r][4 + c] / m[r][r]);
    return true;
}

/* Where the last picture looked for shadows of the sun. */
static bool lit(Many *m, SDL_GPUCommandBuffer *c, const ManyFor *f, uint32_t suns) {
    m->back = (Back){ .size = { (float)f->last_w, (float)f->last_h }, .how = { suns, m->turn & 3, (m->turn >> 1 ^ m->turn >> 2) & 3 } };
    m->turn++;
    memcpy(m->back.how + 3, &f->air, 4);
    if (!inverse(f->last_clip, m->back.back)) return false;
    SDL_GPUComputePass *p = begin(m, c, &(Step){ K_LIT, { LIT }, 1, { VIEWS }, 1, 0 });
    if (!p) return false;
    SDL_BindGPUComputeSamplers(p, 0, &(SDL_GPUTextureSamplerBinding){ f->last, f->any }, 1);
    SDL_DispatchGPUCompute(p, (f->last_w + 31) / 32, (f->last_h + 31) / 32, 1);
    SDL_EndGPUComputePass(p);
    p = begin(m, c, &(Step){ K_LIT_AROUND, { LIT }, 1, { 0 }, 0, 0 });
    if (!p) return false;
    SDL_DispatchGPUCompute(p, LIT_CELLS / 8, LIT_CELLS / 8 * SUNS, 1);
    SDL_EndGPUComputePass(p);
    return true;
}

/* ---- what is remembered of the members ---- */

/* Like `room`, but what was in there stays. */
bool many_longer(Many *m, SDL_GPUCommandBuffer *c, int which, uint64_t need) {
    SDL_GPUBuffer *old = m->buffers[which];
    const uint32_t had = m->rooms[which];
    if (old && had >= need) return true;
    m->buffers[which] = NULL;
    if (!many_room_for(m, which, SDL_max(need, had))) { m->buffers[which] = old; m->rooms[which] = had; return false; }
    if (!old) return true;
    if (c) {
        m->grew = true;
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        SDL_CopyGPUBufferToBuffer(p, &(SDL_GPUBufferLocation){ old, 0 }, &(SDL_GPUBufferLocation){ m->buffers[which], 0 }, had, false);
        SDL_EndGPUCopyPass(p);
    }
    SDL_ReleaseGPUBuffer(m->device, old);
    return true;
}
uint32_t many_list(Many *m, uint32_t old, uint64_t count) {
    uint32_t id = old;
    if (!id) {
        while (id < m->planted_n && m->lists[id].room) id++;
        if (id++ == m->planted_n) {
            List *more = SDL_realloc(m->lists, (id * 2 + 8) * sizeof *more);
            if (!more) return render_refuse("memory");
            SDL_memset(more + m->planted_n, 0, (id * 2 + 8 - m->planted_n) * sizeof *more);
            m->lists = more; m->planted_n = id * 2 + 8;
        }
    }
    List *l = &m->lists[id - 1];
    if (l->room >= count) return id;
    const List had = *l;                                     /* the first gap that is long enough, with some room to grow */
    *l = (List){ 0 };
    const uint64_t room_for = (count + count / 4 + 255) & ~255ull;
    uint64_t best = UINT64_MAX;
    for (uint32_t k = 0; k <= m->planted_n; k++) {
        if (k < m->planted_n && !m->lists[k].room) continue;
        const uint64_t from = k == m->planted_n ? 0 : (uint64_t)m->lists[k].first + m->lists[k].room, to = from + room_for;
        bool good = from < best;
        for (uint32_t i = 0; i < m->planted_n && good; i++) if (m->lists[i].room && from < (uint64_t)m->lists[i].first + m->lists[i].room && m->lists[i].first < to) good = false;
        if (good) best = from;
    }
    const uint64_t need = (best + room_for) * PLANTED_BYTES;
    if (m->rooms[PLANTED] < need) {                          /* in commands of its own, as those of a picture may be given up */
        SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(m->device);
        const bool grew = m->grew, ok = c && many_longer(m, c, PLANTED, need * 3 / 2);
        m->grew = grew;
        if (!(c && SDL_SubmitGPUCommandBuffer(c) && ok)) { *l = had; return render_refuse("memory for the places"); }
    }
    *l = (List){ (uint32_t)best, 0, (uint32_t)room_for };
    return id;
}

/* Writes the members so that neighbours in the list also stand beside each other, along a line that goes through square after square. many_look can then answer for
   thirty-two of them at once. Nothing else depends on the order: every member brings its own number. */
static uint32_t spread(uint32_t v) { v = (v | v << 8) & 0xff00ff; v = (v | v << 4) & 0xf0f0f0f; v = (v | v << 2) & 0x33333333; return (v | v << 1) & 0x55555555; }
static void in_squares(uint32_t *to, const uint32_t *from, size_t n) {
    typedef struct { uint32_t key, at; } Turn;
    Turn *a = n > 32 ? SDL_malloc(n * 2 * sizeof *a) : NULL, *b = a + (a ? n : 0);
    if (!a) { memcpy(to, from, n * PLANTED_BYTES); return; }
    const float *f = (const float *)from;
    float low[2] = { f[0], f[2] }, high[2] = { f[0], f[2] };
    for (size_t k = 0; k < n; k++) for (int i = 0; i < 2; i++) { const float v = f[k * 5 + (size_t)i * 2]; low[i] = SDL_min(low[i], v); high[i] = SDL_max(high[i], v); }
    const float wide = SDL_max(SDL_max(high[0] - low[0], high[1] - low[1]), 1e-3f), per = 65535 / wide;
    for (size_t k = 0; k < n; k++) {
        const float x = (f[k * 5] - low[0]) * per, z = (f[k * 5 + 2] - low[1]) * per;
        a[k] = (Turn){ spread(x > 0 ? (uint32_t)SDL_min(x, 65535.0f) : 0) | spread(z > 0 ? (uint32_t)SDL_min(z, 65535.0f) : 0) << 1, (uint32_t)k };
    }
    for (int by = 0; by < 32; by += 8) {
        size_t first[257] = { 0 };
        for (size_t k = 0; k < n; k++) first[(a[k].key >> by & 255) + 1]++;
        for (int k = 0; k < 256; k++) first[k + 1] += first[k];
        for (size_t k = 0; k < n; k++) b[first[a[k].key >> by & 255]++] = a[k];
        Turn *was = a; a = b; b = was;
    }
    for (size_t k = 0; k < n; k++) memcpy(to + k * 5, from + (size_t)a[k].at * 5, PLANTED_BYTES);
    SDL_free(a);                                             /* four turns: it is the first half again */
}

/* Members at given places, five numbers each as ManyPlanted, instead of those of list `old`, or as a new one. None at all: `old` is free again. Answers the list's id, or 0. */
uint32_t render_many_plant(uint64_t gpu, uint32_t old, const uint32_t *members, size_t n) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return 0;
    const uint64_t count = n / 5;
    if (n % 5 || count > 1u << 24 || old > m->planted_n) return render_refuse("a list of places that does not fit");
    if (!n) { if (old) m->lists[old - 1] = (List){ 0 }; return 0; }
    const List had = old ? m->lists[old - 1] : (List){ 0 };
    const uint32_t id = many_list(m, old, count), bytes = (uint32_t)count * PLANTED_BYTES;
    if (!id) return 0;
    List *l = &m->lists[id - 1];
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = bytes });
    void *to = t ? SDL_MapGPUTransferBuffer(m->device, t, false) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (to) {
        in_squares(to, members, (size_t)count);
        SDL_UnmapGPUTransferBuffer(m->device, t);
        c = SDL_AcquireGPUCommandBuffer(m->device);
    }
    bool ok = false;
    if (c) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, 0 }, &(SDL_GPUBufferRegion){ m->buffers[PLANTED], l->first * PLANTED_BYTES, bytes }, false);
        SDL_EndGPUCopyPass(p);
        ok = SDL_SubmitGPUCommandBuffer(c);
    }
    if (t) SDL_ReleaseGPUTransferBuffer(m->device, t);
    if (!ok) { *l = had; return render_refuse("memory for the places"); }
    l->count = (uint32_t)count;
    return id;
}

/* Two bits for each member, and 16 bytes for each that chases. */
static bool kept_room(Many *m, SDL_GPUCommandBuffer *c, uint64_t members, uint64_t chasers) { return many_longer(m, c, KEPT, (members + 15) / 16 * 4) && many_longer(m, c, CHASERS, chasers * 16); }

/* The totals begin at 0. In commands of their own, as those of a picture may be given up. */
static bool totals(Many *m) {
    if (m->buffers[TOUCHED]) return true;
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = TOUCHED_N * 4 });
    void *at = t && many_room_for(m, TOUCHED, TOUCHED_N * 4) ? SDL_MapGPUTransferBuffer(m->device, t, false) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (at) {
        memset(at, 0, TOUCHED_N * 4);
        SDL_UnmapGPUTransferBuffer(m->device, t);
        c = SDL_AcquireGPUCommandBuffer(m->device);
    }
    if (c) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, 0 }, &(SDL_GPUBufferRegion){ m->buffers[TOUCHED], 0, TOUCHED_N * 4 }, false);
        SDL_EndGPUCopyPass(p);
    }
    const bool ok = c && SDL_SubmitGPUCommandBuffer(c);
    if (t) SDL_ReleaseGPUTransferBuffer(m->device, t);
    if (!ok && m->buffers[TOUCHED]) { SDL_ReleaseGPUBuffer(m->device, m->buffers[TOUCHED]); m->buffers[TOUCHED] = NULL; }
    return ok;
}

static Keep *kept(Many *m, const uint32_t *u) {
    for (int k = 0; k < KEEPS; k++) {
        Keep *q = &m->keeps[k];
        if (q->count && q->tag == u[S_TAG] && q->count == u[S_COUNT] && q->seed == u[S_COUNT + 1] && q->moves == u[S_COUNT + 2]) return q;
    }
    return NULL;
}
/* A free place for a swarm's members, between the others or after them. What was not used for 20 seconds makes room. */
static Keep *keep_new(Many *m, const uint32_t *u) {
    Keep *free_one = NULL;
    for (int k = 0; k < KEEPS; k++) {
        Keep *q = &m->keeps[k];
        if (q->count && (q->tag == u[S_TAG] || q->used + 20 * 120 < m->steps)) q->count = 0;
        if (!q->count && !free_one) free_one = q;
    }
    if (!free_one) return NULL;
    uint64_t best = UINT64_MAX;
    for (int k = -1; k < KEEPS; k++) {
        if (k >= 0 && !m->keeps[k].count) continue;
        const uint64_t from = k < 0 ? 0 : (uint64_t)m->keeps[k].first + ((m->keeps[k].count + 255) & ~255u), to = from + u[S_COUNT];
        bool good = from < best;
        for (int i = 0; i < KEEPS && good; i++) if (m->keeps[i].count && from < (uint64_t)m->keeps[i].first + m->keeps[i].count && m->keeps[i].first < to) good = false;
        if (good) best = from;
    }
    if (best + u[S_COUNT] > 1u << 26) return NULL;
    const uint32_t began = free_one->began;
    *free_one = (Keep){ .tag = u[S_TAG], .count = u[S_COUNT], .seed = u[S_COUNT + 1], .moves = u[S_COUNT + 2], .first = (uint32_t)best, .began = began };
    return free_one;
}
/* Tells a swarm's numbers what is known of it. */
static void remember(Many *m, uint32_t k) {
    float *s = m->swarms + k * SWARM;
    uint32_t *u = (uint32_t *)s;
    const Keep *q = u[S_COUNT + 2] == CHASE || u[S_COUNT + 2] == GIVEN || u[S_COUNT + 3] & (COLLECT | COUNT) ? kept(m, u) : NULL;
    const bool good = q && s[S_TIME] >= q->time - 1e-3f;     /* or else it is a picture of the beginning */
    u[S_FIRST] = good ? q->first : 0;
    u[S_KEEP] = good; u[S_KEEP + 1] = good ? (uint32_t)(q - m->keeps) : 0; u[S_KEEP + 2] = good ? q->began : 0;
    s[S_TICK] = !good ? 0 : SDL_clamp(s[S_TIME] - (u[S_COUNT + 2] == GIVEN ? q->time : (float)q->step / STEPS), 0.0f, 0.1f);
}

bool many_step(Many *m, SDL_GPUCommandBuffer *c) {
    typedef struct { uint32_t what[4]; float last[4]; } Go;
    Go go[MOST_SWARMS * 2];
    uint32_t n = 0;
    uint64_t members = m->members, chasers = 0;
    if (!m->swarms_n) return true;
    m->steps++;
    m->grew = false;
    for (int k = 0; k < KEEPS; k++) m->keeps[k].fresh = false;
    for (uint32_t k = 0; k < m->swarms_n; k++) {
        const float *s = m->swarms + k * SWARM;
        const uint32_t *u = (const uint32_t *)s;
        if (u[S_COUNT + 2] != CHASE && !(u[S_COUNT + 3] & (COLLECT | COUNT))) continue;
        Keep *q = kept(m, u);
        const int64_t step = (int64_t)floor((double)s[S_TIME] * STEPS + 1e-3);
        if (!q || s[S_TIME] < q->time - 1e-3f) {
            if (!q && !(q = keep_new(m, u))) return SDL_SetError("too many swarms that chase or can be touched");
            q->began++; q->known = 0; q->step = step; q->fresh = true;
            go[n++] = (Go){ { k, 0, 1, u[S_COUNT] }, { 0 } };
        } else {
            const float dt = s[S_TIME] - q->time;
            Go g = { { k, (uint32_t)SDL_clamp(step - q->step, 0, MOST_STEPS), 0, u[S_COUNT] }, { q->player[0], q->player[1], q->player[2], dt } };
            const float *p = s + S_PLAYER, far = hypotf(hypotf(p[0] - q->player[0], p[1] - q->player[1]), p[2] - q->player[2]);
            if (far > SDL_max(2.0f, 60 * dt)) memcpy(g.last, p, 12);      /* put somewhere else: nothing on the way there is touched */
            if (dt > 0) go[n++] = g;
            q->step = step;
        }
        q->time = s[S_TIME]; q->used = m->steps;
        memcpy(q->player, s + S_PLAYER, 12);
        members = SDL_max(members, (uint64_t)q->first + q->count);
        if (q->moves == CHASE) chasers = SDL_max(members, chasers);
    }
    if (!n) return true;
    const uint32_t bytes = m->swarms_n * SWARM * 4, all = MOST_SWARMS * SWARM * 4;
    if (!many_room_for(m, SWARMS, all) || !many_room_for(m, LAND, 16) || !kept_room(m, c, members, SDL_max(chasers, 1)) || !totals(m) || !many_room_for(m, COUNTERS, COUNTS * 4)) return false;
    if (!m->send) m->send = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = all });
    char *at = m->send ? SDL_MapGPUTransferBuffer(m->device, m->send, true) : NULL;
    if (!at) return false;
    for (uint32_t k = 0; k < m->swarms_n; k++) remember(m, k);
    memcpy(at, m->swarms, bytes);
    SDL_UnmapGPUTransferBuffer(m->device, m->send);
    SDL_GPUCopyPass *p = render_sends(c);
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ m->send, 0 }, &(SDL_GPUBufferRegion){ m->buffers[SWARMS], 0, bytes }, false);
    render_sent(p);
    for (uint32_t k = 0; k < n; k++) {
        SDL_PushGPUComputeUniformData(c, 0, &go[k], sizeof go[k]);
        SDL_GPUComputePass *q = SDL_BeginGPUComputePass(c, NULL, 0, (SDL_GPUStorageBufferReadWriteBinding[3]){ { .buffer = m->buffers[KEPT] }, { .buffer = m->buffers[CHASERS] }, { .buffer = m->buffers[TOUCHED] } }, 3);
        if (!q) return false;
        SDL_BindGPUComputePipeline(q, m->kernels[K_STEP]);
        SDL_BindGPUComputeStorageBuffers(q, 0, (SDL_GPUBuffer *[2]){ m->buffers[SWARMS], m->buffers[LAND] }, 2);
        SDL_DispatchGPUCompute(q, (go[k].what[3] + 63) / 64, 1, 1);
        SDL_EndGPUComputePass(q);
    }
    return true;
}

bool many_given(Many *m, SDL_GPUCommandBuffer *c, uint32_t tag, float time, SDL_GPUBuffer **places, uint32_t *first, uint32_t *began) {
    for (uint32_t k = 0; k < m->swarms_n; k++) {
        const uint32_t *u = (const uint32_t *)m->swarms + k * SWARM;
        if (u[S_TAG] != tag || u[S_COUNT + 2] != GIVEN) continue;
        Keep *q = kept(m, u);
        if (!q) { if (!(q = keep_new(m, u))) return SDL_SetError("too many swarms that move by themselves"); q->began++; }
        q->time = time; q->used = m->steps;
        const uint64_t all = (uint64_t)q->first + q->count;
        if (!kept_room(m, c, SDL_max(all, m->members), all)) return false;
        *places = m->buffers[CHASERS]; *first = q->first; *began = q->began;
        return true;
    }
    return SDL_SetError("there is no such swarm");
}

/* Puts the touches that are new in `t`, as the graphics card kept them, onto the list. */
static void tell(Many *m, const uint32_t *t) {
    uint32_t left[KEEPS] = { 0 };
    for (int k = 0; k < KEEPS; k++) {
        Keep *q = &m->keeps[k];
        if (!q->count || t[4 + k * 2] != q->began || t[5 + k * 2] <= q->known) continue;
        left[k] = t[5 + k * 2] - q->known;
        q->known = t[5 + k * 2];
    }
    uint32_t from = m->events;
    if (t[0] - from > RINGS) from = t[0] - RINGS;
    const uint32_t room_for = SDL_arraysize(m->touches);
    for (uint32_t e = from; e != t[0]; e++) {
        const uint32_t *x = t + RING + e % RINGS * 4, k = x[0] & 63;
        if (!left[k] || (x[0] >> 6 & 3) != (m->keeps[k].began & 3) || m->touches_n >= room_for - KEEPS) continue;
        left[k]--;
        ManyTouch *to = &m->touches[m->touches_n++];
        *to = (ManyTouch){ m->keeps[k].tag, x[0] >> 8, 1, { 0 } };
        memcpy(to->place, x + 1, 12);
    }
    m->events = t[0];
    for (int k = 0; k < KEEPS; k++) if (left[k]) {           /* so many at once that only their number is known */
        ManyTouch *to = NULL;
        for (uint32_t i = 0; i < m->touches_n; i++) if (m->touches[i].tag == m->keeps[k].tag && m->touches[i].member == UINT32_MAX) to = &m->touches[i];
        if (!to && m->touches_n < room_for) { to = &m->touches[m->touches_n++]; *to = (ManyTouch){ m->keeps[k].tag, UINT32_MAX, 0, { 0 } }; }
        if (to) to->count += left[k];
    }
}

/* Six numbers for each touch since the last call: the swarm's tag, the member, how many, and the place. Answers how many touches there are; those that do not fit into `out` stay. */
uint32_t render_many_touched(uint64_t gpu, uint32_t *out, size_t n) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return 0;
    const uint32_t all = m->touches_n, fit = (uint32_t)SDL_min(all, n / 6);
    SDL_COMPILE_TIME_ASSERT(touch, sizeof(ManyTouch) == 24);
    if (fit) memcpy(out, m->touches, fit * sizeof *m->touches);
    memmove(m->touches, m->touches + fit, (all - fit) * sizeof *m->touches);
    m->touches_n -= fit;
    return all;
}

bool many_find(Many *m, SDL_GPUCommandBuffer *c, const ManyFor *f) {
    m->ready = false;
    if (!m->swarms_n) return true;
    if (f->shadows_n + 1 > MOST_VIEWS) return SDL_SetError("too many shadows");
    if (!folk_step(m, c, f->folk, f->live)) return false;
    float *views = SDL_stack_alloc(float, MOST_VIEWS * VIEW);
    view_of(views, f->clip, 6, (float)f->h, f->share, 2.5f * f->share, 24 * f->share);
    uint32_t suns = 0;
    for (uint32_t k = 0; k < f->shadows_n; k++) {
        const float *s = f->shadows + k * 24;
        const bool sun = k == suns && k < SUNS && s[3] == 0 && s[7] == 0 && s[11] == 0;
        view_of(views + (k + 1) * VIEW, s, sun ? 5 : 6, 2 / (s[20] * hypotf(s[1], hypotf(s[5], s[9]))), sun ? 3 : 2, 6, 40);        /* so that `lens` becomes the pixels per metre */
        if (sun) memcpy(views + k * VIEW + VIEW + 45, (uint32_t[2]){ f->last ? 1 : f->live ? 2 : 0, suns++ }, 8);
    }
    uint32_t groups = 0;
    uint64_t members = 0;
    m->sways = false;
    Was now[MOST_SWARMS];
    for (uint32_t k = 0; k < m->swarms_n; k++) {
        float *s = m->swarms + k * SWARM;
        uint32_t *u = (uint32_t *)s;
        u[S_GROUPS] = groups;
        remember(m, k);
        groups += (u[S_COUNT] + 255) / 256;
        members += u[S_COUNT];
        now[k] = (Was){ u[S_TAG], { s[0], s[1], s[2] }, { s[S_PLAYER], s[S_PLAYER + 1], s[S_PLAYER + 2] }, s[S_TIME] };
        const Was *was = NULL;
        for (uint32_t i = 0; f->live && !was && i < m->was_n; i++) if (m->was[i].tag == u[S_TAG]) was = &m->was[i];
        if (!was || was->time > s[S_TIME]) was = &now[k];
        for (int i = 0; i < 3; i++) { s[S_MOVED + i] = s[S_PLACE + i] - was->place[i]; s[S_LAST_PLAYER + i] = was->player[i]; }
        s[S_MOVED + 3] = s[S_TIME] - was->time;
        if (u[S_FLAGS] & FOLK_FLAG) for (int i = 0; i < 4; i++) s[S_MOVED + i] = i == 3;       /* each of them knows how far it went */
        m->sways |= s[S_WIND] > 0 && s[S_MOVED + 3] != 0;
    }
    if (f->live) { memcpy(m->was, now, m->swarms_n * sizeof *now); m->was_n = m->swarms_n; }
    for (uint32_t k = 0; k < m->swarms_n; k++) ((uint32_t *)m->swarms)[k * SWARM + S_VIEWS] &= f->wanted << 1 | 1;
    if (members > 1u << 24) return SDL_SetError("more than 16 million things at once");
    if (m->members < members) m->members = members;
    if (!lists(m) || !many_room_for(m, LAND, 16) || !kept_room(m, NULL, 1, 1) || (!m->buffers[PLANTED] && !many_room_for(m, PLANTED, PLANTED_BYTES)) || !pyramid(m, c, f)) return false;
    memcpy(m->all.most, (uint32_t[4]){ m->rooms[SEEN] / 32, m->most_entries, m->swarms_n, m->lists_n }, 16);
    memcpy(m->all.size, (uint32_t[4]){ f->w, f->h, m->args_n, (f->last ? 1 : 0) | (f->live ? 0 : 2) }, 16);
    if (!many_leaves_room(m, f->shadows_n + 1)) return false;

    const uint32_t leaf_lists = m->all.leaves[3];
    const uint32_t sizes[8] = { m->swarms_n * SWARM * 4, (f->shadows_n + 1) * VIEW * 4, m->args_n * ARG * 4, m->lists_n * LIST * 4, COUNTS * 4, LIT_CELLS * LIT_CELLS * SUNS * 8, leaf_lists * LIST * 4, leaf_lists * ARG * 4 };
    static const int into[8] = { SWARMS, VIEWS, ARGS, LISTS, COUNTERS, LIT, LEAF_LISTS, LEAF_ARGS };
    uint32_t total = 0;
    for (int k = 0; k < 8; total += sizes[k++]) if (m->rooms[into[k]] < sizes[k] && !many_room_for(m, into[k], sizes[k] + sizes[k] / 2)) return false;
    if (m->upload_size < total) {
        if (m->upload) SDL_ReleaseGPUTransferBuffer(m->device, m->upload);
        m->upload_size = total + total / 2 + 65536;
        m->upload = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = m->upload_size });
        if (!m->upload) { m->upload_size = 0; return false; }
    }
    char *at = SDL_MapGPUTransferBuffer(m->device, m->upload, true);
    if (!at) return false;
    memcpy(at, m->swarms, sizes[0]); memcpy(at + sizes[0], views, sizes[1]); memcpy(at + sizes[0] + sizes[1], m->args, sizes[2]);
    at += sizes[0] + sizes[1] + sizes[2];
    memset(at, 0, sizes[3] + sizes[4] + sizes[5] + sizes[6]);
    static const int threes[3] = { C_NEXT, C_CROWNS, C_LEAF_NEXT };
    for (int k = 0; k < 3; k++) ((uint32_t *)(at + sizes[3]))[threes[k] + 1] = ((uint32_t *)(at + sizes[3]))[threes[k] + 2] = 1;
    if (leaf_lists) many_leaves_args(m, (uint32_t *)(at + sizes[3] + sizes[4] + sizes[5] + sizes[6]));
    SDL_UnmapGPUTransferBuffer(m->device, m->upload);
    SDL_stack_free(views);
    SDL_GPUCopyPass *p = render_sends(c);
    for (uint32_t k = 0, from = 0; k < 8; from += sizes[k++]) if (sizes[k])
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ m->upload, from }, &(SDL_GPUBufferRegion){ m->buffers[into[k]], 0, sizes[k] }, false);
    render_sent(p);

    if (f->last && suns && !lit(m, c, f, suns)) return false;
    m->ready = step(m, c, &(Step){ K_LOOK, { COUNTERS, SEEN, ENTRIES, LISTS, CROWNS }, 5, { SWARMS, VIEWS, PYRAMID, LIT, LAND, KEPT, CHASERS, PLANTED }, 8, 0 }, groups)
        && step(m, c, &(Step){ K_SUMS, { COUNTERS, LISTS }, 2, { 0 }, 0, 0 }, 1)
        && step(m, c, &(Step){ K_ARGS, { ARGS }, 1, { COUNTERS, LISTS }, 2, 0 }, (m->args_n + 63) / 64)
        && (!m->crowns_n || (step(m, c, &(Step){ K_CROWN, { COUNTERS, BATCHES, LEAF_LISTS }, 3, { CROWNS, SWARMS, VIEWS, PYRAMID, LIT, SEEN, CELLS }, 7, C_CROWNS }, 0)
            && step(m, c, &(Step){ K_LEAF_SUMS, { COUNTERS, LEAF_LISTS }, 2, { 0 }, 0, 0 }, 1)
            && step(m, c, &(Step){ K_LEAF_ARGS, { LEAF_ARGS }, 1, { LEAF_LISTS }, 1, 0 }, (leaf_lists + 63) / 64)
            && step(m, c, &(Step){ K_LEAF_ORDER, { LEAF_LISTS, LEAVES }, 2, { COUNTERS, BATCHES }, 2, C_LEAF_NEXT }, 0)))
        && (f->live ? step(m, c, &(Step){ K_ORDER, { LISTS, ORDER }, 2, { COUNTERS, ENTRIES }, 2, 0 }, 0) : sorted(m, c));
    return m->ready;
}

void many_bind(Many *m, SDL_GPURenderPass *r) {
    if (!m->ready) return;
    SDL_GPUBuffer *b[3] = { m->buffers[ORDER], m->buffers[SEEN], m->buffers[SWARMS] };
    SDL_BindGPUVertexStorageBuffers(r, MANY_SLOT, b, 3);
    m->leafy = false;
}

/* Blades of grass look up in the pixel what is the same for a whole tuft. */
void many_bind_pixels(Many *m, SDL_GPURenderPass *r) {
    if (m->ready) SDL_BindGPUFragmentStorageBuffers(r, 0, (SDL_GPUBuffer *[2]){ m->buffers[SEEN], m->buffers[SWARMS] }, 2);
}

void many_draw(Many *m, SDL_GPURenderPass *r, uint32_t mesh, uint32_t first, uint32_t count) {
    if (!m->ready) return;
    if (first >> 31) { many_leaves_draw(m, r, mesh, first & 0x7fffffff, count); return; }
    if (m->leafy) many_bind(m, r);
    if (first + count > m->args_n) return;
    if (first < DOT_LISTS) { SDL_DrawGPUPrimitivesIndirect(r, m->buffers[ARGS], first * ARG * 4, 1); return; }
    if (!mesh || mesh > m->models_n || !m->models[mesh - 1].places) return;
    const Model *k = &m->models[mesh - 1];
    for (uint32_t i = first; i < first + count; i++) if ((uint64_t)m->args[i * ARG] + m->args[i * ARG + 2] > k->index_count) return;
    if (k->card.look[0] && count == 1) SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ { k->card.look[0], m->smooth }, { k->card.look[1], m->smooth } }, 2);
    SDL_BindGPUVertexStorageBuffers(r, MANY_SLOT + 3, (SDL_GPUBuffer *[2]){ k->places, k->looks }, 2);
    if (k->poses) folk_bind(m, r, k);
    SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ k->indices, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    for (uint32_t i = first; i < first + count; i++) if (m->args[i * ARG]) SDL_DrawGPUIndexedPrimitivesIndirect(r, m->buffers[ARGS], i * ARG * 4, 1);
}

void many_count(Many *m, SDL_GPUCommandBuffer *c, uint32_t at) {
    if (at >= TOLD || !m->buffers[COUNTERS]) return;
    const uint32_t to = at * (COUNTS + TOUCHED_N) * 4;
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    SDL_DownloadFromGPUBuffer(p, &(SDL_GPUBufferRegion){ m->buffers[COUNTERS], 0, COUNTS * 4 }, &(SDL_GPUTransferBufferLocation){ m->download, to });
    if (m->buffers[TOUCHED]) SDL_DownloadFromGPUBuffer(p, &(SDL_GPUBufferRegion){ m->buffers[TOUCHED], 0, TOUCHED_N * 4 }, &(SDL_GPUTransferBufferLocation){ m->download, to + COUNTS * 4 });
    SDL_EndGPUCopyPass(p);
    m->counted[at] = true;
    m->told_touches[at] = m->buffers[TOUCHED] != NULL;
    m->drawn[at] = m->ready;
}

bool many_told(Many *m, uint32_t at) {
    if (!m || at >= TOLD || !m->counted[at]) return false;
    m->counted[at] = false;
    const uint32_t *n = SDL_MapGPUTransferBuffer(m->device, m->download, false);
    if (!n) return false;
    n += at * (COUNTS + TOUCHED_N);
    if (m->told_touches[at]) tell(m, n + COUNTS);
    if (!m->drawn[at]) { SDL_UnmapGPUTransferBuffer(m->device, m->download); return false; }
    if (SDL_getenv("RENDER_MANY")) SDL_Log("many: %u dots, %u others, %u entries of %u, short %u; %u crowns, %u batches of leaves", n[0], n[1], n[C_ENTRIES], m->most_entries, n[C_SHORT], n[C_CROWNS], n[C_BATCHES]);
    const bool missing = n[C_SHORT] != 0;
    const uint32_t wanted = n[C_ENTRIES], crowns = n[C_CROWNS], batches = n[C_BATCHES];
    SDL_UnmapGPUTransferBuffer(m->device, m->download);
    if (!missing || m->most_entries >= 1u << 27) return false;
    if (wanted > m->most_entries) m->most_entries = wanted + wanted / 4;
    if (crowns > m->most_crowns) m->most_crowns = crowns + crowns / 4;
    if (batches > m->most_batches) m->most_batches = batches + batches / 4;
    return true;
}
