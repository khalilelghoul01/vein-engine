/* Liquids made of drops, on the graphics card: see water_drops.metal for how they move.

   Time goes in moments, 60 in a second, and each is cut into some steps, more for small drops, as those fall through more squares of the grid in the same time.
   The store keeps the drops of each liquid from one picture to the next. A picture that comes later takes them on from there; one that shows an earlier moment begins anew.
   Either way the same moment looks the same, as long as the things that they bump into stood in the same places. */
#include "water_drops.h"
#include <math.h>
#include <string.h>

enum { LIQUIDS = 8, MOST_DROPS = 200000, MOST_SQUARES = 1 << 20, GROUP = 256, CATCH_UP = 300, DROP_SIZE = 32, TURN_SIZE = 48 };
enum { COME, OPEN, EMPTY, GIVE, GRID, TAKE, MEET, SMOOTH, KERNELS };

/* What Plan.liquids holds for each. */
typedef struct { float tag, moment, part, flow, block[3], drop, speed, thick, color[3], glow[3], clear, wide, rows[12]; } DropsIs;
typedef struct { float low[4]; uint32_t room[4]; float pull[4], like[4], rows[12], block[4], comes[4]; uint32_t when[4]; float color[4], glow[4]; } DropsLook;
typedef struct {
    DropsIs is; bool on;                                     /* `is`: what it was made for */
    DropsLook look;
    uint32_t block, places, steps; int64_t moment;           /* that its drops are at, -1: none has come yet */
    SDL_GPUBuffer *drops, *turns, *walls; uint32_t space, squares;
} Kept;

struct Drops {
    SDL_GPUDevice *device;
    SDL_GPUComputePipeline *kernels[KERNELS];
    SDL_GPUGraphicsPipeline *near, *lit;
    SDL_GPUBuffer *grid, *used; uint32_t squares; bool known;    /* the grid serves one after the other. `known`: `used` says where it is not empty */
    Kept kept[2][LIQUIDS];                                   /* those of pictures that stand alone, and those of the window */
    DropsIs is[LIQUIDS]; uint32_t n;
    uint64_t number;
};
struct DropsView { uint32_t w, h; SDL_GPUTexture *seen[2], *much, *lit, *deep[2]; };

static SDL_GPUGraphicsPipeline *drawn(Drops *d, const char *code, size_t size, const char *vs, const char *fs, uint32_t lists, uint32_t pictures, uint32_t reads, const SDL_GPUColorTargetDescription *to, uint32_t n, bool depth) {
    SDL_GPUShaderCreateInfo i = { .code = (const Uint8 *)code, .code_size = size, .entrypoint = vs, .format = SDL_GPU_SHADERFORMAT_MSL, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_uniform_buffers = lists ? 2 : 0, .num_storage_buffers = lists };
    SDL_GPUShader *v = SDL_CreateGPUShader(d->device, &i);
    i.entrypoint = fs; i.stage = SDL_GPU_SHADERSTAGE_FRAGMENT; i.num_uniform_buffers = 2; i.num_storage_buffers = reads; i.num_samplers = pictures;
    SDL_GPUShader *f = SDL_CreateGPUShader(d->device, &i);
    SDL_GPUGraphicsPipeline *p = v && f ? SDL_CreateGPUGraphicsPipeline(d->device, &(SDL_GPUGraphicsPipelineCreateInfo){ .vertex_shader = v, .fragment_shader = f,
        .primitive_type = lists ? SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .rasterizer_state = { .enable_depth_clip = true },
        .depth_stencil_state = { .compare_op = SDL_GPU_COMPAREOP_ALWAYS, .enable_depth_test = depth, .enable_depth_write = depth },
        .target_info = { .color_target_descriptions = to, .num_color_targets = n, .depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT, .has_depth_stencil_target = depth } }) : NULL;
    if (v) SDL_ReleaseGPUShader(d->device, v);
    if (f) SDL_ReleaseGPUShader(d->device, f);
    return p;
}

Drops *drops_open(SDL_GPUDevice *device, const char *code, size_t size) {
    Drops *d = SDL_calloc(1, sizeof *d);
    if (!d) return NULL;
    d->device = device;
    static const struct { const char *name; uint32_t uniforms, in, out, pictures, x, y; } make[KERNELS] = {
        [COME] = { "drops_come", 2, 0, 2, 0, GROUP, 1 }, [OPEN] = { "drops_open_all", 1, 0, 1, 0, GROUP, 1 },
        [EMPTY] = { "drops_empty", 1, 0, 2, 0, GROUP, 1 }, [GIVE] = { "drops_give", 1, 2, 2, 0, GROUP, 1 }, [GRID] = { "drops_grid", 1, 1, 2, 0, GROUP, 1 },
        [TAKE] = { "drops_take", 1, 1, 2, 0, GROUP, 1 }, [MEET] = { "drops_meet", 1, 4, 3, 0, GROUP, 1 }, [SMOOTH] = { "drops_smooth", 2, 0, 0, 1, 8, 8 } };
    for (int k = 0; k < KERNELS; k++) {
        d->kernels[k] = SDL_CreateGPUComputePipeline(device, &(SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)code, .code_size = size, .entrypoint = make[k].name, .format = SDL_GPU_SHADERFORMAT_MSL,
            .num_samplers = make[k].pictures, .num_readonly_storage_buffers = make[k].in, .num_readwrite_storage_buffers = make[k].out, .num_readwrite_storage_textures = k == SMOOTH, .num_uniform_buffers = make[k].uniforms,
            .threadcount_x = make[k].x, .threadcount_y = make[k].y, .threadcount_z = 1 });
        if (!d->kernels[k]) { drops_close(d); return NULL; }
    }
    /* The nearest of all drops, and the sum of how thick they are. */
    const SDL_GPUColorTargetDescription both[2] = {
        { .format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT, .blend_state = { .enable_blend = true, .src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .color_blend_op = SDL_GPU_BLENDOP_MIN,
            .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .alpha_blend_op = SDL_GPU_BLENDOP_MIN } },
        { .format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, .blend_state = { .enable_blend = true, .src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .color_blend_op = SDL_GPU_BLENDOP_ADD,
            .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .alpha_blend_op = SDL_GPU_BLENDOP_ADD } } };
    const SDL_GPUColorTargetDescription light = { .format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT };
    d->near = drawn(d, code, size, "vs_drops", "fs_drops_near", 1, 1, 0, both, 2, false);
    d->lit = drawn(d, code, size, "vs_full", "fs_drops", 0, 8, 6, &light, 1, true);
    if (!d->near || !d->lit) { drops_close(d); return NULL; }
    return d;
}

static void lose(Drops *d, SDL_GPUBuffer **b) { if (*b) SDL_ReleaseGPUBuffer(d->device, *b); *b = NULL; }
static void drop(Drops *d, SDL_GPUTexture **t) { if (*t) SDL_ReleaseGPUTexture(d->device, *t); *t = NULL; }
static void free_kept(Drops *d, Kept *k) { lose(d, &k->drops); lose(d, &k->turns); lose(d, &k->walls); *k = (Kept){ 0 }; }
void drops_view_close(Drops *d, DropsView *v) {
    if (!d || !v) return;
    drop(d, &v->seen[0]); drop(d, &v->seen[1]); drop(d, &v->much); drop(d, &v->lit); drop(d, &v->deep[0]); drop(d, &v->deep[1]);
    SDL_free(v);
}
void drops_close(Drops *d) {
    if (!d) return;
    for (int k = 0; k < KERNELS; k++) if (d->kernels[k]) SDL_ReleaseGPUComputePipeline(d->device, d->kernels[k]);
    if (d->near) SDL_ReleaseGPUGraphicsPipeline(d->device, d->near);
    if (d->lit) SDL_ReleaseGPUGraphicsPipeline(d->device, d->lit);
    for (int l = 0; l < 2; l++) for (int k = 0; k < LIQUIDS; k++) free_kept(d, &d->kept[l][k]);
    lose(d, &d->grid); lose(d, &d->used);
    SDL_free(d);
}
void drops_forget(Drops *d) { if (d) for (int l = 0; l < 2; l++) for (int k = 0; k < LIQUIDS; k++) d->kept[l][k].on = false; if (d) d->known = false; }
uint64_t drops_number(const Drops *d) { return d && d->n ? d->number : 0; }

/* What the next picture shows. */
uint32_t render_drops_set(uint64_t gpu, const float *all, size_t n) {
    Drops *d = render_drops_of(gpu, n > 0);
    if (!d) return n == 0;
    d->n = 0;
    if (n % (sizeof(DropsIs) / 4)) return render_refuse("the list of liquids does not fit together");
    const uint32_t many = (uint32_t)(n * 4 / sizeof(DropsIs));
    if (many > LIQUIDS) return render_refuse("more than 8 liquids at once");
    memcpy(d->is, all, n * 4);
    for (uint32_t k = 0; k < many; k++) {
        const DropsIs *q = &d->is[k];
        if (!(q->drop > 0) || !(q->moment >= 0) || !(q->part >= 0 && q->part <= 1) || !(q->flow >= 0) || !(q->block[0] >= 0 && q->block[1] >= 0 && q->block[2] >= 0)) return render_refuse("a liquid that cannot be");
    }
    d->n = many;
    d->number = 14695981039346656037ull;
    for (size_t k = 0; k < n; k++) { uint32_t x; memcpy(&x, all + k, 4); d->number = (d->number ^ x) * 1099511628211ull; }
    d->number |= 1;
    return 1;
}

/* How many drops the block holds. */
static uint32_t held(const DropsIs *q, float drop) {
    if (!(q->block[0] > 0 && q->block[1] > 0 && q->block[2] > 0)) return 0;
    double n = 1;
    for (int k = 0; k < 3; k++) n *= SDL_max(1.0, floor(q->block[k] / drop + 0.5));
    return (uint32_t)SDL_min(n, 1e9);
}

/* Everything about a liquid that stays as it is while it flows. */
static void begin(Kept *k, const DropsIs *q) {
    *k = (Kept){ .is = *q, .on = true, .moment = -1, .drops = k->drops, .turns = k->turns, .walls = k->walls, .space = k->space, .squares = k->squares };
    float drop = q->drop;
    /* More drops than the card moves in time become fewer and larger ones. */
    while (held(q, drop) > MOST_DROPS) drop *= 1.02f;
    k->block = held(q, drop);
    k->places = (uint32_t)SDL_clamp((double)k->block + q->flow * 20.0, 1.0, (double)MOST_DROPS);
    DropsLook *l = &k->look;
    const float square = drop * 1.587f;                      /* four drops in each square at rest */
    const float *r = q->rows, side = SDL_max(q->block[0], q->block[2]) * 0.5f, reach = side + 2.0f + (q->flow > 0 ? q->speed * 0.7f : 0) + q->block[1];
    const float up = q->flow > 0 ? -r[6] * q->speed : 0, high = q->block[1] * 0.5f + 0.4f + (up > 0 ? up * up / 19.62f : 0);
    const float most = cbrtf((float)MOST_SQUARES);
    const uint32_t across = (uint32_t)SDL_clamp(ceilf(2 * reach / square / 8) * 8, 24.0f, floorf(most * 1.26f / 8) * 8);
    uint32_t tall = (uint32_t)SDL_clamp(ceilf((high + 3.0f + q->block[1] * 0.5f) / square / 8) * 8, 24.0f, 256.0f);
    while (tall * across * across > MOST_SQUARES) tall -= 8;
    const float ahead = q->flow > 0 ? q->speed * 0.35f : 0;
    l->low[0] = r[3] - r[2] * ahead - across * square * 0.5f; l->low[2] = r[11] - r[10] * ahead - across * square * 0.5f;
    l->low[1] = r[7] + high - tall * square; l->low[3] = square;
    l->room[0] = l->room[2] = across; l->room[1] = tall;
    /* In one step gravity adds little enough, and nothing goes farther than half a square. */
    k->steps = (uint32_t)SDL_clamp(ceilf(SDL_max(sqrtf(9.81f / square / 0.0085f), q->speed / square / 0.45f) / 60), 2.0f, 8.0f);
    l->pull[1] = -9.81f / square / (3600.0f * k->steps * k->steps);
    l->pull[3] = 0.15f;
    l->like[0] = 0.008f + 0.16f * q->thick; l->block[3] = q->thick; l->like[1] = 4; l->like[2] = drop; l->like[3] = 0.30f;
}

/* What may change from one moment to the next. */
static void now(Kept *k, const DropsIs *q) {
    DropsLook *l = &k->look;
    const float square = l->low[3];
    for (int row = 0; row < 3; row++) for (int c = 0; c < 4; c++) l->rows[row * 4 + c] = (q->rows[row * 4 + c] - (c == 3 ? l->low[row] : 0)) / square;
    for (int c = 0; c < 3; c++) l->block[c] = q->block[c] * 0.5f;
    l->comes[0] = q->speed / square / (60.0f * k->steps); l->comes[1] = q->flow / 60; l->comes[3] = (float)k->steps;
    /* A mouth as wide as so many drops need that come out side by side. */
    l->comes[2] = q->wide > 0 ? q->wide * 0.5f : sqrtf(q->flow * l->like[2] * l->like[2] * l->like[2] / SDL_max(q->speed, 0.2f) / SDL_PI_F) * 0.9f;
    memcpy(l->color, q->color, 12); l->color[3] = q->clear; memcpy(l->glow, q->glow, 12); l->glow[3] = 0;
    l->when[1] = k->places;
}

static uint64_t came(const DropsIs *q, int64_t moment) { return moment < 0 ? 0 : (uint64_t)floor((double)q->flow * (double)(moment + 1) / 60.0); }

static bool run(Drops *d, SDL_GPUCommandBuffer *c, int kernel, const DropsLook *l, SDL_GPUBuffer *const *in, uint32_t ins, SDL_GPUBuffer *a, SDL_GPUBuffer *b, SDL_GPUBuffer *e, uint32_t threads) {
    SDL_PushGPUComputeUniformData(c, 0, l, sizeof *l);
    SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, (SDL_GPUStorageBufferReadWriteBinding[3]){ { .buffer = a }, { .buffer = b }, { .buffer = e } }, e ? 3 : b ? 2 : 1);
    if (!p) return false;
    SDL_BindGPUComputePipeline(p, d->kernels[kernel]);
    if (ins) SDL_BindGPUComputeStorageBuffers(p, 0, in, ins);
    SDL_DispatchGPUCompute(p, (threads + GROUP - 1) / GROUP, 1, 1);
    SDL_EndGPUComputePass(p);
    return true;
}
static bool come(Drops *d, SDL_GPUCommandBuffer *c, Kept *k, uint32_t first, uint32_t count, bool block) {
    if (!count) return true;
    SDL_PushGPUComputeUniformData(c, 1, (uint32_t[4]){ first, count, block }, 16);
    return run(d, c, COME, &k->look, NULL, 0, k->drops, k->turns, NULL, count);
}

static bool room(Drops *d, Kept *k) {
    const SDL_GPUBufferUsageFlags use = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    if (k->space < k->places || !k->drops) {
        lose(d, &k->drops); lose(d, &k->turns);
        k->drops = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = k->places * DROP_SIZE });
        k->turns = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = k->places * TURN_SIZE });
        k->space = k->drops && k->turns ? k->places : 0;
        if (!k->space) return false;
    }
    const uint32_t squares = k->look.room[0] * k->look.room[1] * k->look.room[2];
    if (d->squares < squares) {
        lose(d, &d->grid); lose(d, &d->used);
        d->grid = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = squares * 16 });
        d->used = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = (squares / GROUP + 1) * 4 });
        d->squares = d->grid && d->used ? squares : 0; d->known = false;
        if (!d->squares) return false;
    }
    if (k->squares < squares) {
        lose(d, &k->walls);
        k->walls = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = squares * 4 });
        k->squares = k->walls ? squares : 0;
        if (!k->walls) return false;
    }
    return true;
}

/* Whether it is still the one that is kept: the same but for its place, its moment and its looks. */
static bool same(const DropsIs *a, const DropsIs *b) {
    return a->tag == b->tag && a->flow == b->flow && !memcmp(a->block, b->block, 12) && a->drop == b->drop && a->speed == b->speed && a->thick == b->thick;
}

bool drops_go(Drops *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *const world[4], bool live) {
    for (uint32_t n = 0; n < d->n; n++) {
        const DropsIs *q = &d->is[n];
        Kept *k = &d->kept[live][n];
        const int64_t to = (int64_t)q->moment;
        if (!k->on || !same(&k->is, q) || k->moment > to) begin(k, q);
        if (!room(d, k)) { k->on = false; render_refuse("no memory for a liquid"); return false; }
        now(k, q);
        /* After a long while without a picture it does not go through all of it: that would take longer than anybody waits. */
        if (k->moment >= 0 && to - k->moment > CATCH_UP) k->moment = to - CATCH_UP;
        DropsLook *l = &k->look;
        while (k->moment < to) {
            const bool first = k->moment < 0;
            const uint32_t squares = l->room[0] * l->room[1] * l->room[2];
            /* Those that began long before the first picture are not made again one by one. */
            if (first && to > CATCH_UP && !k->block) k->moment = to - CATCH_UP;
            const uint64_t was = came(q, k->moment), is = came(q, ++k->moment), from = first ? is - SDL_min(is, (uint64_t)k->places) : was;
            l->when[0] = (uint32_t)k->moment; l->when[3] = (uint32_t)(k->block + from);
            if (first && (!run(d, c, OPEN, l, NULL, 0, k->walls, NULL, NULL, squares) || !come(d, c, k, 0, k->block, true))) return false;
            if (!come(d, c, k, (uint32_t)(k->block + from), (uint32_t)SDL_min(is - from, (uint64_t)k->places), false)) return false;
            l->room[3] = (uint32_t)SDL_min((uint64_t)k->places, k->block + is);
            for (uint32_t s = 0; s < k->steps && l->room[3]; s++) {
                l->when[2] = !d->known; d->known = true;
                if (!run(d, c, EMPTY, l, NULL, 0, d->grid, d->used, NULL, d->squares) || !run(d, c, GIVE, l, (SDL_GPUBuffer *[2]){ k->drops, k->turns }, 2, d->grid, d->used, NULL, l->room[3])
                    || !run(d, c, GRID, l, &d->used, 1, d->grid, k->walls, NULL, squares) || !run(d, c, TAKE, l, &d->grid, 1, k->drops, k->turns, NULL, l->room[3])) return false;
            }
            if (world[0] && l->room[3] && !run(d, c, MEET, l, world, 4, k->drops, k->turns, k->walls, l->room[3])) return false;
        }
        l->glow[3] = q->part;
    }
    return true;
}

static SDL_GPUTexture *picture(Drops *d, SDL_GPUTextureFormat f, uint32_t w, uint32_t h, SDL_GPUTextureUsageFlags use) {
    return SDL_CreateGPUTexture(d->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_2D, .format = f, .usage = use | SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = w, .height = h, .layer_count_or_depth = 1, .num_levels = 1 });
}

SDL_GPUTexture *drops_draw(Drops *d, SDL_GPUCommandBuffer *c, DropsView **of, const WaterFor *f, SDL_GPUTexture *front) {
    DropsView *v = *of;
    if (v && (v->w != f->room_w || v->h != f->room_h)) { drops_view_close(d, v); v = *of = NULL; }
    if (!v) {
        v = *of = SDL_calloc(1, sizeof *v);
        if (!v) { render_refuse("memory"); return NULL; }
        v->w = f->room_w; v->h = f->room_h;
        for (int k = 0; k < 2; k++) {
            v->seen[k] = picture(d, SDL_GPU_TEXTUREFORMAT_R32_FLOAT, v->w, v->h, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE);
            v->deep[k] = picture(d, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, v->w, v->h, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
        }
        v->much = picture(d, SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, v->w, v->h, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        v->lit = picture(d, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, v->w, v->h, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        if (!v->seen[0] || !v->seen[1] || !v->deep[0] || !v->deep[1] || !v->much || !v->lit) { render_refuse("no memory for a picture of this size"); drops_view_close(d, v); *of = NULL; return NULL; }
    }
    const SDL_GPUViewport view = { 0, 0, (float)f->w, (float)f->h, 0, 1 };
    const SDL_Rect part = { 0, 0, (int)f->w, (int)f->h };
    for (uint32_t n = 0; n < d->n; n++) {
        Kept *k = &d->kept[f->live][n];
        if (!k->on || !k->look.room[3]) continue;
        DropsLook look = k->look;
        look.pull[3] = f->scene[0] ? 1 : 0;                  /* while drawing: whether there are rays */
        SDL_GPURenderPass *r = SDL_BeginGPURenderPass(c, (SDL_GPUColorTargetInfo[2]){ { .texture = v->seen[0], .load_op = SDL_GPU_LOADOP_CLEAR, .clear_color = { 1e6f, 0, 0, 0 }, .cycle = false },
            { .texture = v->much, .load_op = SDL_GPU_LOADOP_CLEAR, .cycle = false } }, 2, NULL);
        if (!r) { render_refuse("a liquid"); return NULL; }
        SDL_SetGPUViewport(r, &view); SDL_SetGPUScissor(r, &part);
        SDL_PushGPUVertexUniformData(c, 0, f->globals, (uint32_t)f->bytes); SDL_PushGPUVertexUniformData(c, 1, &look, sizeof look);
        SDL_PushGPUFragmentUniformData(c, 0, f->globals, (uint32_t)f->bytes); SDL_PushGPUFragmentUniformData(c, 1, &look, sizeof look);
        SDL_BindGPUGraphicsPipeline(r, d->near);
        SDL_BindGPUVertexStorageBuffers(r, 0, &k->drops, 1);
        SDL_BindGPUFragmentSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ front, f->clamp }, 1);
        SDL_DrawGPUPrimitives(r, 4, look.room[3], 0, 0);
        SDL_EndGPURenderPass(r);

        for (int s = 0; s < 4; s++) {
            SDL_PushGPUComputeUniformData(c, 0, f->globals, (uint32_t)f->bytes);
            SDL_PushGPUComputeUniformData(c, 1, (float[4]){ s & 1 ? 0 : 1, s & 1 ? 1 : 0, look.like[2] }, 16);
            SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = v->seen[(s & 1) ^ 1], .cycle = false }, 1, NULL, 0);
            if (!p) { render_refuse("a liquid"); return NULL; }
            SDL_BindGPUComputePipeline(p, d->kernels[SMOOTH]);
            SDL_BindGPUComputeSamplers(p, 0, &(SDL_GPUTextureSamplerBinding){ v->seen[s & 1], f->clamp }, 1);
            SDL_DispatchGPUCompute(p, (f->w + 7) / 8, (f->h + 7) / 8, 1);
            SDL_EndGPUComputePass(p);
        }

        SDL_GPUTexture *deep = v->deep[front == v->deep[0]];
        r = SDL_BeginGPURenderPass(c, &(SDL_GPUColorTargetInfo){ .texture = v->lit, .load_op = SDL_GPU_LOADOP_DONT_CARE, .cycle = false }, 1,
            &(SDL_GPUDepthStencilTargetInfo){ .texture = deep, .load_op = SDL_GPU_LOADOP_DONT_CARE, .store_op = SDL_GPU_STOREOP_STORE, .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE, .cycle = false });
        if (!r) { render_refuse("a liquid"); return NULL; }
        SDL_SetGPUViewport(r, &view); SDL_SetGPUScissor(r, &part);
        SDL_BindGPUGraphicsPipeline(r, d->lit);
        SDL_BindGPUFragmentStorageBuffers(r, 0, (SDL_GPUBuffer *[6]){ f->shadows, f->scene[0] ? f->scene[0] : k->drops, f->scene[0] ? f->scene[1] : k->drops, f->scene[0] ? f->scene[2] : k->drops,
            f->scene[0] ? f->scene[3] : k->drops, f->scene[0] ? f->scene[4] : k->drops }, 6);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[8]){ { *f->hdr, f->clamp }, { front, f->clamp }, { v->seen[0], f->clamp }, { v->much, f->clamp }, { f->base, f->clamp }, { f->soft, f->clamp },
            { f->far, f->clamp }, { f->sun, f->compare } }, 8);
        SDL_DrawGPUPrimitives(r, 3, 1, 0, 0);
        SDL_EndGPURenderPass(r);
        SDL_GPUTexture *dry = *f->hdr;
        *f->hdr = v->lit; v->lit = dry;
        front = deep;
    }
    return front;
}
