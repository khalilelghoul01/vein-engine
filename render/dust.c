/* Particles on the graphics card.

   A layer of an effect is a row of births at a steady pace: number n is born at a moment that follows from n alone, and everything else about it from n and the seed.
   Its place in the store is n modulo the number of places, of which there are as many as can live at once, so that nobody has to look for a free one and the
   same number and moment always give the same picture. Only where it is and how fast it goes is kept, and taken on in steps of a 60th of a second.

   One picture: `dust_go` takes them to its moment, a thread for each place (dust_go in dust.metal). `dust_find` marks those that are seen (dust_look), counts them so that each
   gets its place in the list in the same order every time (dust_sums, dust_totals), writes the list with the light that reaches each one (dust_put). `dust_draw` draws it.

   Smoke and flames go another way: dust_puff turns them to the camera, dust_shade puts them in order from back to front and lets light fall on them. Their pictures come from a
   small fluid simulation (dust_bake) and are unpacked when the first one is to be seen. Smoke is drawn at half the size each way, or smaller when it fills the picture, and then laid over it. */
#include "dust.h"
#include "dust_unpack.h"
#include "many.h"
#include <math.h>
#include <string.h>

static const char SHADERS[] = {
#embed "common.metal"
    ,
#embed "sky.metal"
    ,
#embed "wet.metal"
    ,
#embed "trace.metal"
    ,
#embed "soft.metal"
    ,
#embed "air.metal"
    ,
#embed "dust.metal"
    , 0 };
static const unsigned char PICTURES[] = {
#embed "dust_pictures.bin"
};

enum { K_GO, K_LOOK, K_SUMS, K_TOTALS, K_PUT, K_PUFF, K_SHADE, K_PIECES, K_SHINE, K_TILES, K_BODY, KERNELS };
enum { SPECKS, FRESH, LAYERS, CHUNKS, TALLY, SUMS, SEEN, ARGS, PUFFS, ORDER, SHINES, TILES, BODIES, BUFFERS };       /* SPECKS: those of the window, which go on. FRESH: those of a picture that knows none before */
enum { CHUNK = 64, BLOCK = 256, STEPS = 60, SPECK = 32, SEEN_SIZE = 32, PUFF_SIZE = 108, SHINE = 32, MOST_SHINES = 64, SHINES_IN = 28, TILE = 32, MOST_PLACES = 1 << 22, WIDEST = 1 << 20, ON_SURFACE = 7, BODY = 1024, MOST_BODIES = 16 };

typedef struct {                                             /* as `DustLayer` in dust.metal */
    uint32_t what[4], born[4], go[4]; int32_t at[4]; float when[4], rows[12], way[4], more[52];
} Layer;
typedef struct { uint32_t tag, seed, rate, places, first; int64_t step; bool on, here; } Kept;    /* `step`: that its places in the store are at */

struct Dust {
    SDL_GPUDevice *device;
    SDL_GPUComputePipeline *kernels[KERNELS];
    SDL_GPUGraphicsPipeline *plain, *rest;
    SDL_GPUGraphicsPipeline *thin, *thick, *lay, *flame, *shine, *shone;
    SDL_GPUTexture *flames, *puffs;                          /* see dust_unpack.h: one sheet, and two for each kind of puff */
    SDL_GPUTexture *prints; bool printed;                    /* pictures of the project; whether any was sent */
    SDL_GPUTexture *half, *light; uint32_t half_w, half_h;   /* smoke at half the size, the light of sparks on things, and how large these pictures are */
    SDL_GPUSampler *smooth;
    SDL_GPUBuffer *buffers[BUFFERS]; uint32_t rooms[BUFFERS];
    SDL_GPUTransferBuffer *send; uint32_t send_size;
    DustIs is[DUST_LAYERS]; uint32_t n;
    uint64_t number;
    Kept kept[DUST_LAYERS]; uint32_t kept_n;
    struct { uint32_t chunks, layers, borders[DUST_CLASSES + 1], solid, shines, per, from; } all;      /* from: where the parts of layers that give light begin among the chunks, each `per` specks */
    int specks;                                              /* the store of this picture: SPECKS or FRESH */
    uint32_t firsts[DUST_LAYERS], places[DUST_LAYERS];       /* where each layer is in it */
};

static bool room(Dust *d, int which, uint64_t need) {
    if (d->buffers[which] && d->rooms[which] >= need) return true;
    need += need / 2 + 4096;
    if (need > UINT32_MAX) return SDL_SetError("too many particles for this graphics card");
    if (d->buffers[which]) SDL_ReleaseGPUBuffer(d->device, d->buffers[which]);
    d->buffers[which] = SDL_CreateGPUBuffer(d->device, &(SDL_GPUBufferCreateInfo){ .size = (uint32_t)need, .usage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE
        | (which == SEEN || which == SHINES || which == TILES || which == PUFFS || which == ORDER ? SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ : which == ARGS ? SDL_GPU_BUFFERUSAGE_INDIRECT | SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ : 0) });
    d->rooms[which] = d->buffers[which] ? (uint32_t)need : 0;
    return d->buffers[which] != NULL;
}

/* `lists`: buffers the vertices read. A fragment shader with `globals` reads those and the first list too. `blends`: over what is there, by the card itself; else the shader does it. */
static SDL_GPUGraphicsPipeline *pipeline_of(SDL_GPUDevice *device, const char *code, size_t size, const char *vs, const char *fs, uint32_t lists, uint32_t pictures, bool globals, uint32_t reads, bool blends) {
    SDL_GPUShaderCreateInfo i = { .code = (const Uint8 *)code, .code_size = size, .format = SDL_GPU_SHADERFORMAT_MSL,
        .entrypoint = vs, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_uniform_buffers = lists > 0, .num_storage_buffers = lists };
    SDL_GPUShader *v = SDL_CreateGPUShader(device, &i);
    i.entrypoint = fs; i.stage = SDL_GPU_SHADERSTAGE_FRAGMENT; i.num_uniform_buffers = globals; i.num_storage_buffers = reads; i.num_samplers = pictures;
    SDL_GPUShader *f = SDL_CreateGPUShader(device, &i);
    const SDL_GPUColorTargetDescription ct = { .format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, .blend_state = { .enable_blend = blends, .src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
        .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, .color_blend_op = SDL_GPU_BLENDOP_ADD, .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
        .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, .alpha_blend_op = SDL_GPU_BLENDOP_ADD } };
    SDL_GPUGraphicsPipeline *p = v && f ? SDL_CreateGPUGraphicsPipeline(device, &(SDL_GPUGraphicsPipelineCreateInfo){ .vertex_shader = v, .fragment_shader = f,
        .primitive_type = lists ? SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .rasterizer_state = { .enable_depth_clip = true },
        .target_info = { .color_target_descriptions = &ct, .num_color_targets = 1 } }) : NULL;
    if (v) SDL_ReleaseGPUShader(device, v);
    if (f) SDL_ReleaseGPUShader(device, f);
    return p;
}
static SDL_GPUGraphicsPipeline *pipeline(Dust *d, const char *vs, const char *fs, uint32_t lists, uint32_t pictures, bool globals, uint32_t reads, bool blends) {
    return pipeline_of(d->device, (const char *)SHADERS, sizeof SHADERS - 1, vs, fs, lists, pictures, globals, reads, blends);
}
SDL_GPUGraphicsPipeline *dust_own(SDL_GPUDevice *device, const char *code) { return pipeline_of(device, code, SDL_strlen(code), "vs_own_dust", "fs_own_dust", 1, 2, true, 1, false); }

uint32_t dust_looks(const Dust *d, uint32_t *out) {
    uint32_t n = 0;
    for (uint32_t k = 0; d && k < d->n; k++) {
        const uint32_t look = d->is[k].flags >> 16;
        uint32_t j = 0;
        while (j < n && out[j] != look) j++;
        if (look && j == n && n < DUST_OWNS) out[n++] = look;
    }
    return n;
}

typedef struct { const DustSheet *s; uint32_t part; uint8_t *out, *line; } Unpacks;
static int unpacks(void *is) { const Unpacks *u = is; dust_unpack(PICTURES, u->s, u->part, u->out, u->line); return 0; }
/* The pictures of smoke and fire: unpacked by some threads side by side, one for each of the four numbers of a sheet. */
static bool pictures_of(Dust *d) {
    if (d->puffs) return true;
    static DustPack head;
    memcpy(&head, PICTURES, sizeof head);
    if (head.mark != DUST_MARK || head.sheets != DUST_SHEETS) return SDL_SetError("the pictures of smoke and fire do not fit to this version");
    const uint32_t kind[2] = { 0, 1 };
    SDL_GPUTexture *made[2] = { 0 };
    uint32_t wide[DUST_SHEETS], high[DUST_SHEETS]; size_t from[DUST_SHEETS], all = 0;
    for (uint32_t k = 0; k < DUST_SHEETS; k++) { const DustSheet *s = &head.all[k]; wide[k] = s->w * s->across; high[k] = (s->frames + s->across - 1) / s->across * s->h; from[k] = all; all += (size_t)wide[k] * high[k] * 4; }
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(d->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = (uint32_t)all });
    uint8_t *at = t ? SDL_MapGPUTransferBuffer(d->device, t, false) : NULL, *lines = SDL_malloc(DUST_SHEETS * 4 * 2048);
    if (!at || !lines) { if (t) SDL_ReleaseGPUTransferBuffer(d->device, t); SDL_free(lines); return false; }
    Unpacks work[DUST_SHEETS * 4]; SDL_Thread *threads[DUST_SHEETS * 4];
    for (uint32_t k = 0; k < DUST_SHEETS * 4; k++) {
        work[k] = (Unpacks){ &head.all[k / 4], k % 4, at + from[k / 4], lines + k * 2048 };
        if (!(threads[k] = SDL_CreateThread(unpacks, "dust pictures", &work[k]))) unpacks(&work[k]);
    }
    for (uint32_t k = 0; k < DUST_SHEETS * 4; k++) if (threads[k]) SDL_WaitThread(threads[k], NULL);
    SDL_UnmapGPUTransferBuffer(d->device, t);
    SDL_free(lines);
    for (int k = 0; k < 2; k++) made[k] = SDL_CreateGPUTexture(d->device, &(SDL_GPUTextureCreateInfo){ .type = k ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = wide[kind[k]], .height = high[kind[k]], .layer_count_or_depth = k ? DUST_SHEETS - 1 : 1, .num_levels = 4 });
    SDL_GPUCommandBuffer *c = made[0] && made[1] ? SDL_AcquireGPUCommandBuffer(d->device) : NULL;
    SDL_GPUCopyPass *p = c ? SDL_BeginGPUCopyPass(c) : NULL;
    if (p) {
        for (uint32_t k = 0; k < DUST_SHEETS; k++) SDL_UploadToGPUTexture(p, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = t, .offset = (uint32_t)from[k], .pixels_per_row = wide[k], .rows_per_layer = high[k] },
            &(SDL_GPUTextureRegion){ .texture = made[k > 0], .layer = k ? k - 1 : 0, .w = wide[k], .h = high[k], .d = 1 }, false);
        SDL_EndGPUCopyPass(p);
        for (int k = 0; k < 2; k++) SDL_GenerateMipmapsForGPUTexture(c, made[k]);
    }
    if (c && !SDL_SubmitGPUCommandBuffer(c)) p = NULL;
    SDL_ReleaseGPUTransferBuffer(d->device, t);
    if (!p) { for (int k = 0; k < 2; k++) if (made[k]) SDL_ReleaseGPUTexture(d->device, made[k]); return false; }
    d->flames = made[0]; d->puffs = made[1];
    return true;
}
static bool half_of(Dust *d, uint32_t w, uint32_t h) {
    if (d->half && d->light && d->half_w >= w && d->half_h >= h) return true;
    if (d->half) SDL_ReleaseGPUTexture(d->device, d->half);
    if (d->light) SDL_ReleaseGPUTexture(d->device, d->light);
    d->half_w = SDL_max(d->half_w, w); d->half_h = SDL_max(d->half_h, h);
    for (int k = 0; k < 2; k++) *(k ? &d->light : &d->half) = SDL_CreateGPUTexture(d->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
        .width = d->half_w, .height = d->half_h, .layer_count_or_depth = 1, .num_levels = 1 });
    return d->half && d->light;
}

static SDL_GPUTexture *prints_for(Dust *d, uint32_t side, uint32_t n) {
    return SDL_CreateGPUTexture(d->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_2D_ARRAY, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = side, .height = side, .layer_count_or_depth = n, .num_levels = side > 1 ? 7 : 1 });
}
/* A picture of the project, `at` below DUST_PRINTS. 0 when that cannot be. */
uint32_t render_dust_print(uint64_t gpu, uint32_t at, const uint8_t *rgba, size_t n) {
    Dust *d = render_dust_of(gpu);
    if (!d) return 0;
    if (at >= DUST_PRINTS || n != DUST_PRINT * DUST_PRINT * 4) return render_refuse("a picture for particles has the wrong size");
    if (!d->printed) {
        SDL_GPUTexture *all = prints_for(d, DUST_PRINT, DUST_PRINTS);
        if (!all) return render_refuse("pictures for particles");
        SDL_ReleaseGPUTexture(d->device, d->prints);
        d->prints = all; d->printed = true;
    }
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(d->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = (uint32_t)n });
    void *to = t ? SDL_MapGPUTransferBuffer(d->device, t, false) : NULL;
    if (to) { memcpy(to, rgba, n); SDL_UnmapGPUTransferBuffer(d->device, t); }
    SDL_GPUCommandBuffer *c = to ? SDL_AcquireGPUCommandBuffer(d->device) : NULL;
    SDL_GPUCopyPass *p = c ? SDL_BeginGPUCopyPass(c) : NULL;
    if (p) {
        SDL_UploadToGPUTexture(p, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = t, .pixels_per_row = DUST_PRINT, .rows_per_layer = DUST_PRINT },
            &(SDL_GPUTextureRegion){ .texture = d->prints, .layer = at, .w = DUST_PRINT, .h = DUST_PRINT, .d = 1 }, false);
        SDL_EndGPUCopyPass(p);
        SDL_GenerateMipmapsForGPUTexture(c, d->prints);
    }
    if (c && !SDL_SubmitGPUCommandBuffer(c)) p = NULL;
    if (t) SDL_ReleaseGPUTransferBuffer(d->device, t);
    d->number ^= 0x9e3779b97f4a7c15ull * (at + 1);           /* what is there looks another way now */
    return p ? 1 : render_refuse("pictures for particles");
}

Dust *dust_open(SDL_GPUDevice *device) {
    Dust *d = SDL_calloc(1, sizeof *d);
    if (!d) return NULL;
    d->device = device;
    static const struct { const char *name; uint32_t in, out, x, pictures; } make[KERNELS] = {
        [K_GO] = { "dust_go", 7, 1, CHUNK, 0 }, [K_LOOK] = { "dust_look", 3, 1, CHUNK, 0 }, [K_SUMS] = { "dust_sums", 0, 2, BLOCK, 0 }, [K_TOTALS] = { "dust_totals", 1, 2, 1, 0 },
        [K_PUT] = { "dust_put", 7, 1, CHUNK, 8 },
        [K_PUFF] = { "dust_puff", 5, 2, CHUNK, 0 }, [K_SHADE] = { "dust_shade", 3, 2, CHUNK, 8 }, [K_PIECES] = { "dust_pieces", 2, 1, CHUNK, 0 }, [K_SHINE] = { "dust_shine", 3, 1, CHUNK, 0 }, [K_TILES] = { "dust_tiles", 1, 1, CHUNK, 1 }, [K_BODY] = { "dust_body", 2, 1, CHUNK, 0 } };
    for (int k = 0; k < KERNELS; k++) {
        d->kernels[k] = SDL_CreateGPUComputePipeline(device, &(SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)SHADERS, .code_size = sizeof SHADERS - 1, .entrypoint = make[k].name,
            .format = SDL_GPU_SHADERFORMAT_MSL, .num_samplers = make[k].pictures, .num_readonly_storage_buffers = make[k].in, .num_readwrite_storage_buffers = make[k].out,
            .num_uniform_buffers = k == K_PUT || k == K_SHADE ? 3 : k == K_LOOK || k == K_PUFF ? 2 : 1, .threadcount_x = make[k].x, .threadcount_y = 1, .threadcount_z = 1 });
        if (!d->kernels[k]) { dust_close(d); return NULL; }
    }
    d->smooth = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){ .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .max_lod = 8 });
    d->prints = prints_for(d, 1, 1);
    d->thin = pipeline(d, "vs_dust_thin", "fs_dust_thin", 1, 2, true, 0, false);
    d->plain = pipeline(d, "vs_dust_plain", "fs_dust_plain", 1, 1, false, 0, false);
    d->rest = pipeline(d, "vs_dust_rest", "fs_dust_thin", 1, 2, true, 0, false);
    d->thick = pipeline(d, "vs_dust_smoke", "fs_dust_thick", 3, 2, true, 1, true);
    d->flame = pipeline(d, "vs_dust_sheet", "fs_dust_flame", 2, 2, true, 1, false);
    d->lay = pipeline(d, "vs_dust_whole", "fs_dust_lay", 0, 2, true, 1, false);
    d->shine = pipeline(d, "vs_dust_shine", "fs_dust_shine", 1, 2, true, 1, true);
    d->shone = pipeline(d, "vs_dust_shone", "fs_dust_shone", 1, 4, true, 0, false);
    if (!d->smooth || !d->prints || !d->shine || !d->shone || !d->thin || !d->plain || !d->rest || !d->thick || !d->flame || !d->lay) { dust_close(d); return NULL; }
    return d;
}
void dust_close(Dust *d) {
    if (!d) return;
    for (int k = 0; k < KERNELS; k++) if (d->kernels[k]) SDL_ReleaseGPUComputePipeline(d->device, d->kernels[k]);
    SDL_GPUGraphicsPipeline *const drawn[] = { d->plain, d->rest, d->thin, d->thick, d->lay, d->flame, d->shine, d->shone };
    for (int k = 0; k < 6; k++) if (drawn[k]) SDL_ReleaseGPUGraphicsPipeline(d->device, drawn[k]);
    SDL_GPUTexture *const pictures[] = { d->flames, d->puffs, d->half, d->light, d->prints };
    for (int k = 0; k < 5; k++) if (pictures[k]) SDL_ReleaseGPUTexture(d->device, pictures[k]);
    if (d->smooth) SDL_ReleaseGPUSampler(d->device, d->smooth);
    for (int k = 0; k < BUFFERS; k++) if (d->buffers[k]) SDL_ReleaseGPUBuffer(d->device, d->buffers[k]);
    if (d->send) SDL_ReleaseGPUTransferBuffer(d->device, d->send);
    SDL_free(d);
}
void dust_forget(Dust *d) { if (d) d->kept_n = 0; }
uint64_t dust_number(const Dust *d) { return d && d->n ? d->number : 0; }

/* What the next picture shows. */
uint32_t render_dust_set(uint64_t gpu, const uint32_t *layers, size_t n) {
    if (!n) { Dust *had = render_dust_of(gpu); if (had) had->n = 0; return 1; }
    Dust *d = render_dust_of(gpu);
    if (!d) return 0;
    if (n % (sizeof(DustIs) / 4) || n * 4 / sizeof(DustIs) > DUST_LAYERS) return render_refuse("the list of particles does not fit together");
    memcpy(d->is, layers, n * 4);
    d->n = (uint32_t)(n * 4 / sizeof(DustIs));
    for (uint32_t k = 0; k < d->n; k++)
        if (!(d->is[k].rate > 0) || !(d->is[k].longest > 0) || !(d->is[k].part >= 0 && d->is[k].part < 1) || (d->is[k].flags & DUST_CLASS) >= DUST_CLASSES) { d->n = 0; return render_refuse("particles that cannot be"); }
    d->number = 14695981039346656037ull;
    for (size_t k = 0; k < n; k++) d->number = (d->number ^ layers[k]) * 1099511628211ull;
    d->number |= 1;
    return 1;
}

/* Births in one step times 65536, and how many places those need who live at once. */
static uint32_t pace_of(const DustIs *q) { return (uint32_t)SDL_clamp((double)q->rate / STEPS * 65536 + 0.5, 1.0, 2147483647.0); }
static uint32_t places_of(const DustIs *q, uint32_t rate) {
    uint64_t need = (uint64_t)(((double)q->longest * STEPS + 2) * rate / 65536) + 2;
    if (q->most) need = SDL_min(need, q->most);
    return (uint32_t)(SDL_min(need, (uint64_t)WIDEST) + CHUNK - 1) / CHUNK * CHUNK;
}

/* A gap between those that are kept. They are in the order of their places. */
static uint32_t gap(Dust *d, uint32_t places, uint32_t *at) {
    uint32_t from = 0;
    for (*at = 0; *at < d->kept_n; ++*at) {
        if (d->kept[*at].first >= from + places) break;
        from = d->kept[*at].first + d->kept[*at].places;
    }
    return from;
}

static bool upload(Dust *d, SDL_GPUCommandBuffer *c, const Layer *layers, uint32_t n, const uint32_t *chunks, uint32_t chunks_n) {
    const uint32_t a = n * (uint32_t)sizeof *layers, b = chunks_n * 8;
    if (d->send_size < a + b) {
        if (d->send) SDL_ReleaseGPUTransferBuffer(d->device, d->send);
        d->send_size = (a + b) * 3 / 2 + 4096;
        d->send = SDL_CreateGPUTransferBuffer(d->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = d->send_size });
        if (!d->send) { d->send_size = 0; return false; }
    }
    char *at = SDL_MapGPUTransferBuffer(d->device, d->send, true);
    if (!at) return false;
    memcpy(at, layers, a); memcpy(at + a, chunks, b);
    SDL_UnmapGPUTransferBuffer(d->device, d->send);
    SDL_GPUCopyPass *p = render_sends(c);
    if (!p) return false;
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ d->send, 0 }, &(SDL_GPUBufferRegion){ d->buffers[LAYERS], 0, a }, false);
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ d->send, a }, &(SDL_GPUBufferRegion){ d->buffers[CHUNKS], 0, b }, false);
    render_sent(p);
    return true;
}

/* One kernel. The lists hold buffers that are read, then those that are written, -1 at the end of each. */
static bool run(Dust *d, SDL_GPUCommandBuffer *c, int kernel, const int *in, SDL_GPUBuffer *const *more, const int *out, const SDL_GPUTextureSamplerBinding *pictures, uint32_t groups) {
    SDL_GPUStorageBufferReadWriteBinding rw[2] = { 0 };
    SDL_GPUBuffer *ro[8];
    uint32_t outs = 0, ins = 0;
    for (; out[outs] != -1; outs++) rw[outs] = (SDL_GPUStorageBufferReadWriteBinding){ .buffer = d->buffers[out[outs]] };
    for (; in[ins] != -1; ins++) ro[ins] = d->buffers[in[ins]];
    for (int k = 0; more && more[k]; k++) ro[ins++] = more[k];
    SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, rw, outs);
    if (!p) return false;
    SDL_BindGPUComputePipeline(p, d->kernels[kernel]);
    if (ins) SDL_BindGPUComputeStorageBuffers(p, 0, ro, ins);
    if (pictures) SDL_BindGPUComputeSamplers(p, 0, pictures, kernel == K_TILES ? 1 : 8);
    SDL_DispatchGPUCompute(p, groups, 1, 1);
    SDL_EndGPUComputePass(p);
    return true;
}
#define LIST(...) (const int[]){ __VA_ARGS__ __VA_OPT__(,) -1 }

/* Whether the window's store holds just what this picture shows. */
static bool there(const Dust *d) {
    uint32_t j = 0;
    for (uint32_t i = 0; i < d->n; i++) {
        const DustIs *q = &d->is[i];
        for (j = 0; j < d->kept_n; j++) if (d->kept[j].tag == q->tag && d->kept[j].seed == q->seed && d->kept[j].rate == pace_of(q) && d->kept[j].step == (int64_t)q->steps + 1) break;
        if (j == d->kept_n) return false;
    }
    return d->n == d->kept_n;
}

/* The way back from the three rows of a place. False when it is flat. */
static bool back_of(const float *m, float *out) {
    const float a = m[5] * m[10] - m[6] * m[9], b = m[6] * m[8] - m[4] * m[10], c = m[4] * m[9] - m[5] * m[8], all = m[0] * a + m[1] * b + m[2] * c;
    if (!(SDL_fabsf(all) > 1e-12f)) return false;
    const float to[9] = { a, m[2] * m[9] - m[1] * m[10], m[1] * m[6] - m[2] * m[5], b, m[0] * m[10] - m[2] * m[8], m[2] * m[4] - m[0] * m[6], c, m[1] * m[8] - m[0] * m[9], m[0] * m[5] - m[1] * m[4] };
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) out[r * 4 + k] = to[r * 3 + k] / all;
        out[r * 4 + 3] = -(out[r * 4] * m[3] + out[r * 4 + 1] * m[7] + out[r * 4 + 2] * m[11]);
    }
    return true;
}

bool dust_go(Dust *d, SDL_GPUCommandBuffer *c, const DustWorld *w, int whose) {
    const bool live = whose == DUST_WINDOW || (whose == DUST_BESIDE && there(d));
    memset(&d->all, 0, sizeof d->all);
    if (!d->n) { if (live) d->kept_n = 0; return true; }
    static Layer layers[DUST_LAYERS];
    struct { DustBody is; struct { float back[12]; uint32_t first, corners, base, unused; } job; } bodies[MOST_BODIES] = { 0 };    /* what walks or bends while something begins on it */
    uint32_t bodies_n = 0;
    uint32_t *const firsts = d->firsts, *const places = d->places, end = 0;
    uint64_t chunks_n = 0;
    bool any = false;
    if (live) for (uint32_t k = 0; k < d->kept_n; k++) d->kept[k].here = false;
    for (uint32_t i = 0; i < d->n; i++) {
        const DustIs *q = &d->is[i];
        Layer *l = &layers[i];
        const uint32_t rate = pace_of(q);
        places[i] = places_of(q, rate);
        const int64_t step = (int64_t)q->steps + 1, life = (int64_t)ceilf(q->longest * STEPS) + 1;     /* one ahead */
        int64_t go = SDL_min(step, life);
        firsts[i] = end;
        if (live) {
            Kept *k = NULL;
            for (uint32_t j = 0; j < d->kept_n && !k; j++) if (d->kept[j].tag == q->tag && !d->kept[j].here) k = &d->kept[j];
            const bool same = k && k->seed == q->seed && k->rate == rate && k->places == places[i];
            if (same && k->step <= step) go = SDL_min(step - k->step, go);
            if (same) { k->step = step; k->here = true; firsts[i] = k->first; }
            else firsts[i] = UINT32_MAX;                     /* it gets its places when those that are gone have left theirs */
        }
        end += places[i];
        chunks_n += places[i] / CHUNK;
        any |= go > 0 || q->more[0] == 5;                    /* rain and snow go with the camera, also while time stands still */

        const uint64_t all = (uint64_t)step * rate, born = all >> 16;
        const int64_t open = q->most ? (int64_t)q->most - (int64_t)born : INT32_MAX;
        *l = (Layer){ .what = { q->seed, q->look, q->flags, 0 }, .born = { (uint32_t)born, (uint32_t)(born % places[i]), (uint32_t)SDL_min(born, (uint64_t)1 << 30), (uint32_t)(all & 65535) },
            .go = { rate, (uint32_t)(int32_t)SDL_clamp(open, -((int64_t)1 << 30), INT32_MAX), (uint32_t)go, places[i] }, .at = { (int32_t)step }, .when = { (1 - q->part) / STEPS } };
        memcpy(l->rows, q->rows, sizeof l->rows + sizeof l->way + sizeof l->more);
        if (l->more[0] == ON_SURFACE) {
            uint32_t mesh, of[2] = { 0, 0 };
            memcpy(&mesh, &l->way[3], 4);
            if (w && w->body_of && bodies_n < MOST_BODIES && w->body_of(w->gpu, mesh, &bodies[bodies_n].is) && back_of(l->rows, bodies[bodies_n].job.back)) {
                of[0] = bodies[bodies_n].job.first = bodies_n * BODY; of[1] = BODY; l->at[1] = 1;
                bodies[bodies_n].job.corners = bodies[bodies_n].is.order_n; bodies[bodies_n].job.base = bodies[bodies_n].is.base; bodies_n++;
            } else if (w && w->in[0] && w->triangles_of) w->triangles_of(w->gpu, mesh, of);
            if (of[1]) memcpy(l->more + 2, of, 8); else { l->more[0] = 1; l->more[2] = l->more[3] = 0; }      /* nothing there: from a ball */
        }
    }
    if (chunks_n * CHUNK > MOST_PLACES) return SDL_SetError("more than %d particles", MOST_PLACES);
    if (live) {
        uint32_t left = 0;
        for (uint32_t k = 0; k < d->kept_n; k++) if (d->kept[k].here) d->kept[left++] = d->kept[k];
        d->kept_n = left;
        end = 0;
        for (uint32_t i = 0; i < d->n; i++) if (firsts[i] == UINT32_MAX) {
            uint32_t at;
            firsts[i] = gap(d, places[i], &at);
            memmove(d->kept + at + 1, d->kept + at, (d->kept_n++ - at) * sizeof *d->kept);
            d->kept[at] = (Kept){ .tag = d->is[i].tag, .seed = d->is[i].seed, .rate = layers[i].go[0], .places = places[i], .first = firsts[i], .step = layers[i].at[0], .on = true, .here = true };
        }
        for (uint32_t i = 0; i < d->n; i++) end = SDL_max(end, firsts[i] + places[i]);
        /* A larger store is empty, so all begin anew in it. */
        if (d->rooms[SPECKS] < (uint64_t)end * SPECK) for (uint32_t i = 0; i < d->n; i++) layers[i].go[2] = (uint32_t)SDL_min((int64_t)layers[i].at[0], (int64_t)ceilf(d->is[i].longest * STEPS) + 1);
    }
    const int specks = d->specks = live ? SPECKS : FRESH;
    if (!room(d, specks, (uint64_t)end * SPECK) || !room(d, LAYERS, d->n * sizeof(Layer)) || !room(d, CHUNKS, (chunks_n + MOST_SHINES) * 8) || !room(d, SHINES, (MOST_SHINES + 1) * SHINE) || !room(d, TALLY, chunks_n * 16)
        || !room(d, SUMS, (chunks_n / BLOCK + 1) * 4) || !room(d, SEEN, chunks_n * CHUNK * SEEN_SIZE) || !room(d, ARGS, (DUST_CLASSES + 1) * sizeof(SDL_GPUIndirectDrawCommand))) return false;
    uint32_t *chunks = SDL_malloc((chunks_n + MOST_SHINES) * 8), n = 0;
    if (!chunks) return false;
    uint32_t looks[DUST_OWNS];
    const uint32_t looks_n = dust_looks(d, looks);
    for (uint32_t way = 0; way <= DUST_CLASSES; way++) {     /* the pieces come last: they are only moved here */
        d->all.borders[way] = n;
        for (uint32_t i = 0; i < d->n; i++) {
            uint32_t own = 0;
            while (own < looks_n && looks[own] != d->is[i].flags >> 16) own++;
            if ((d->is[i].pieces ? DUST_CLASSES : own < looks_n ? DUST_OWN + own : d->is[i].flags & DUST_CLASS) != way) continue;
            layers[i].what[3] = firsts[i];
            for (uint32_t p = 0; p < places[i]; p += CHUNK) { chunks[n * 2] = i; chunks[n++ * 2 + 1] = p; }
        }
    }
    const uint32_t sorted = d->all.borders[DUST_SOLID] * CHUNK;     /* at most so many puffs and flames */
    if (sorted && (!pictures_of(d) || !room(d, PUFFS, (uint64_t)sorted * PUFF_SIZE) || !room(d, ORDER, (uint64_t)sorted * 4))) { SDL_free(chunks); return false; }
    d->all.chunks = n; d->all.layers = d->n; d->all.solid = w && w->in[0];
    /* As few lights as show where they are: the more there are of them, the more go into one. */
    uint64_t glow = 0; uint32_t shines = 0;
    for (uint32_t i = 0; i < d->n; i++) if (d->is[i].more[SHINES_IN - 1] > 0 && !d->is[i].pieces) glow += places[i];
    d->all.from = n; const uint32_t most = 48;
    d->all.per = (uint32_t)SDL_max(16, (glow + most - 1) / most);
    for (uint32_t i = 0; i < d->n; i++) if (d->is[i].more[SHINES_IN - 1] > 0 && !d->is[i].pieces)
        for (uint32_t p = 0; p < places[i] && shines < MOST_SHINES; p += d->all.per, shines++) { chunks[(n + shines) * 2] = i; chunks[(n + shines) * 2 + 1] = p; }
    d->all.shines = shines;
    const bool sent = upload(d, c, layers, d->n, chunks, n + shines);
    SDL_free(chunks);
    if (!sent) return false;
    const uint32_t drawn = d->all.borders[DUST_CLASSES];
    if (!any) { d->all.chunks = drawn; return true; }
    if (bodies_n && !room(d, BODIES, (uint64_t)bodies_n * BODY * 48)) return false;
    for (uint32_t k = 0; k < bodies_n; k++) {
        SDL_PushGPUComputeUniformData(c, 0, &bodies[k].job, sizeof bodies[k].job);
        if (!run(d, c, K_BODY, LIST(), (SDL_GPUBuffer *[]){ bodies[k].is.corners, bodies[k].is.order, NULL }, LIST(BODIES), NULL, BODY / CHUNK)) return false;
    }
    SDL_PushGPUComputeUniformData(c, 0, &d->all, sizeof d->all);
    SDL_GPUBuffer *world[6] = { 0 };
    for (int k = 0; k < 4; k++) world[k] = d->all.solid ? w->in[k] : d->buffers[CHUNKS];
    world[4] = d->buffers[bodies_n ? BODIES : CHUNKS];
    const bool good = run(d, c, K_GO, LIST(LAYERS, CHUNKS), world, LIST(specks), NULL, n);
    d->all.chunks = drawn;
    return good;
}

bool dust_pieces(Dust *d, SDL_GPUCommandBuffer *c, Many *m) {
    for (uint32_t i = 0; i < d->n; i++) {
        const DustIs *q = &d->is[i];
        if (!q->pieces) continue;
        SDL_GPUBuffer *to; uint32_t first, began;
        if (!many_given(m, c, q->swarm, q->time, &to, &first, &began)) return false;
        const struct { uint32_t layer, first, count, places; float from[4]; } w = { i, first, q->pieces, d->places[i], { q->rows[3], q->rows[7], q->rows[11], 0 } };
        SDL_PushGPUComputeUniformData(c, 0, &w, sizeof w);
        SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, &(SDL_GPUStorageBufferReadWriteBinding){ .buffer = to }, 1);
        if (!p) return false;
        SDL_BindGPUComputePipeline(p, d->kernels[K_PIECES]);
        SDL_BindGPUComputeStorageBuffers(p, 0, (SDL_GPUBuffer *[]){ d->buffers[LAYERS], d->buffers[d->specks] }, 2);
        SDL_DispatchGPUCompute(p, (q->pieces + CHUNK - 1) / CHUNK, 1, 1);
        SDL_EndGPUComputePass(p);
    }
    return true;
}

/* As dust_tiled in dust.metal. */
static uint32_t tiles_of(const DustFor *f) { return ((f->w + 1) / 2 + TILE / 2 - 1) / (TILE / 2) * (((f->h + 1) / 2 + TILE / 2 - 1) / (TILE / 2)); }

bool dust_find(Dust *d, SDL_GPUCommandBuffer *c, const DustFor *f) {
    if (!d->n || !d->all.chunks) return true;
    const int specks = d->specks;
    const uint32_t n = d->all.chunks;
    SDL_PushGPUComputeUniformData(c, 0, f->globals, f->globals_bytes);
    SDL_PushGPUComputeUniformData(c, 1, &d->all, sizeof d->all);
    if (!run(d, c, K_LOOK, LIST(LAYERS, CHUNKS, specks), NULL, LIST(TALLY), NULL, n)) return false;
    SDL_PushGPUComputeUniformData(c, 0, &d->all, sizeof d->all);
    if (!run(d, c, K_SUMS, LIST(), NULL, LIST(TALLY, SUMS), NULL, (n + BLOCK - 1) / BLOCK) || !run(d, c, K_TOTALS, LIST(TALLY), NULL, LIST(SUMS, ARGS), NULL, 1)) return false;
    SDL_PushGPUComputeUniformData(c, 0, f->globals, f->globals_bytes);
    SDL_PushGPUComputeUniformData(c, 1, &d->all, sizeof d->all);
    SDL_PushGPUComputeUniformData(c, 2, f->air, f->air_bytes);
    const SDL_GPUTextureSamplerBinding pictures[8] = { { f->sun, f->compare }, { f->views, f->compare }, { f->soft, f->clamp }, { f->sharp, f->clamp }, { f->far, f->clamp }, { f->around, f->clamp },
        { f->air_sum, f->clamp }, { f->air_sunny, f->clamp } };
    if (d->all.shines) {
        SDL_PushGPUComputeUniformData(c, 0, &d->all, sizeof d->all);
        if (!run(d, c, K_SHINE, LIST(LAYERS, CHUNKS, specks), NULL, LIST(SHINES), NULL, d->all.shines + 1)) return false;
        SDL_PushGPUComputeUniformData(c, 0, f->globals, f->globals_bytes);
        const uint32_t tiles = tiles_of(f);
        if (!room(d, TILES, tiles * 8) || !run(d, c, K_TILES, LIST(SHINES), NULL, LIST(TILES), &(SDL_GPUTextureSamplerBinding){ f->near, f->clamp }, tiles)) return false;
    }
    const uint32_t sorted = d->all.borders[DUST_SOLID];
    if (sorted < n && !run(d, c, K_PUT, LIST(LAYERS, CHUNKS, specks, TALLY, SUMS), (SDL_GPUBuffer *[]){ f->lamps, f->shadows, NULL }, LIST(SEEN), pictures, n)) return false;
    return !sorted || (run(d, c, K_PUFF, LIST(LAYERS, CHUNKS, specks, TALLY, SUMS), NULL, LIST(PUFFS, ARGS), NULL, sorted)
        && run(d, c, K_SHADE, LIST(ARGS), (SDL_GPUBuffer *[]){ f->lamps, f->shadows, NULL }, LIST(PUFFS, ORDER), pictures, sorted));
}

static SDL_GPURenderPass *onto(SDL_GPUCommandBuffer *c, SDL_GPUTexture *t, bool keeps, uint32_t w, uint32_t h) {
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(c, &(SDL_GPUColorTargetInfo){ .texture = t, .load_op = keeps ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE }, 1, NULL);
    if (!r) return NULL;
    SDL_SetGPUViewport(r, &(SDL_GPUViewport){ 0, 0, (float)w, (float)h, 0, 1 });
    SDL_SetGPUScissor(r, &(SDL_Rect){ 0, 0, (int)w, (int)h });
    return r;
}
/* All of one class, in the pass that is open. */
static void all_of(Dust *d, SDL_GPURenderPass *r, int which) { SDL_DrawGPUPrimitivesIndirect(r, d->buffers[ARGS], (uint32_t)which * sizeof(SDL_GPUIndirectDrawCommand), 1); }

bool dust_draw(Dust *d, SDL_GPUCommandBuffer *c, const DustFor *f) {
    if (!d->n) return true;
    /* Asked for before the first one is born, as compiling takes a while. */
    uint32_t looks[DUST_OWNS];
    const uint32_t looks_n = dust_looks(d, looks);
    SDL_GPUGraphicsPipeline *own[DUST_OWNS] = { 0 };
    SDL_GPUBuffer *numbers[DUST_OWNS] = { 0 };
    for (uint32_t k = 0; k < looks_n && f->own; k++) own[k] = f->own(f->gpu, looks[k], &numbers[k]);
    if (!d->all.chunks) return true;
    const uint32_t *from = d->all.borders, hw = (f->w + 1) / 2, hh = (f->h + 1) / 2;
    const bool smoke = from[DUST_THICK + 1] > from[DUST_THICK], flames = from[DUST_FLAMES + 1] > from[DUST_FLAMES];
    SDL_PushGPUVertexUniformData(c, 0, f->globals, f->globals_bytes);
    SDL_PushGPUFragmentUniformData(c, 0, f->globals, f->globals_bytes);
    const SDL_GPUTextureSamplerBinding near = { f->near, f->clamp };
    const bool shines = d->all.shines && f->ways;
    if ((smoke || shines) && !half_of(d, hw, hh)) return false;
    if (shines) {
        SDL_GPURenderPass *r = onto(c, d->light, false, hw, hh);
        if (!r) return false;
        SDL_BindGPUGraphicsPipeline(r, d->shine);
        SDL_BindGPUVertexStorageBuffers(r, 0, &d->buffers[TILES], 1);
        SDL_BindGPUFragmentStorageBuffers(r, 0, &d->buffers[SHINES], 1);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ near, { f->ways, f->clamp } }, 2);
        SDL_DrawGPUPrimitives(r, 4, tiles_of(f), 0, 0);
        SDL_EndGPURenderPass(r);
    }
    if (smoke) {
        SDL_GPURenderPass *r = onto(c, d->half, false, hw, hh);
        if (!r) return false;
        SDL_BindGPUGraphicsPipeline(r, d->thick);
        SDL_BindGPUVertexStorageBuffers(r, 0, (SDL_GPUBuffer *[]){ d->buffers[PUFFS], d->buffers[ORDER], d->buffers[ARGS] }, 3);
        SDL_BindGPUFragmentStorageBuffers(r, 0, &d->buffers[PUFFS], 1);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ near, { d->puffs, d->smooth } }, 2);
        all_of(d, r, DUST_THICK);
        SDL_EndGPURenderPass(r);
    }
    SDL_GPURenderPass *r = onto(c, f->hdr, true, f->w, f->h);
    if (!r) return false;
    if (shines) {
        SDL_BindGPUGraphicsPipeline(r, d->shone);
        SDL_BindGPUVertexStorageBuffers(r, 0, &d->buffers[TILES], 1);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[4]){ near, { d->light, f->clamp }, { f->base, f->clamp }, { f->what, f->clamp } }, 4);
        SDL_DrawGPUPrimitives(r, 4, tiles_of(f), 0, 0);
    }
    if (smoke) {
        SDL_BindGPUGraphicsPipeline(r, d->lay);
        SDL_BindGPUFragmentStorageBuffers(r, 0, &d->buffers[ARGS], 1);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ near, { d->half, f->clamp } }, 2);
        SDL_DrawGPUPrimitives(r, 3, 1, 0, 0);
    }
    if (flames) {
        SDL_BindGPUGraphicsPipeline(r, d->flame);
        SDL_BindGPUVertexStorageBuffers(r, 0, (SDL_GPUBuffer *[]){ d->buffers[PUFFS], d->buffers[ORDER] }, 2);
        SDL_BindGPUFragmentStorageBuffers(r, 0, &d->buffers[PUFFS], 1);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ near, { d->flames, d->smooth } }, 2);
        all_of(d, r, DUST_FLAMES);
    }
    if (from[DUST_CLASSES] > from[DUST_SOLID]) {
        SDL_BindGPUGraphicsPipeline(r, d->thin);
        SDL_BindGPUVertexStorageBuffers(r, 0, &d->buffers[SEEN], 1);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ near, { d->prints, d->smooth } }, 2);
        all_of(d, r, DUST_SOLID);
        if (from[DUST_THIN + 1] > from[DUST_THIN]) {
            SDL_BindGPUGraphicsPipeline(r, d->plain);
            SDL_BindGPUVertexStorageBuffers(r, 0, &d->buffers[SEEN], 1);
            SDL_BindGPUFragmentSamplers(r, 0, &near, 1);
            all_of(d, r, DUST_THIN);
            SDL_BindGPUGraphicsPipeline(r, d->rest);
            SDL_BindGPUVertexStorageBuffers(r, 0, &d->buffers[SEEN], 1);
            SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ near, { d->prints, d->smooth } }, 2);
            all_of(d, r, DUST_THIN);
        }
        for (uint32_t k = 0; k < looks_n; k++) {
            if (from[DUST_OWN + k + 1] == from[DUST_OWN + k]) continue;
            SDL_BindGPUGraphicsPipeline(r, own[k] ? own[k] : d->thin);
            if (own[k]) SDL_BindGPUFragmentStorageBuffers(r, 0, &numbers[k], 1);
            all_of(d, r, (int)(DUST_OWN + k));
        }
    }
    SDL_EndGPURenderPass(r);
    return true;
}
