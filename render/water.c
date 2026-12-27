/* Water. The waves are sums of thousands of sines, done with Fourier transforms on the graphics card (water_waves.metal) for four sizes of tiles.
   A fan of triangles from the eye to the horizon is moved by them; every pixel of it writes down its slope, how much slope is too small to be seen, and foam.
   Then all light is worked out once for each pixel, with what the picture shows below the water (water.metal). */
#include <math.h>
#include <string.h>
#include "water.h"

static const char WAVES[] = {
#embed "water_waves.metal"
    , 0 };
static const char BASIN_WAVES[] = {
#embed "water_pool.metal"
    , 0 };

enum { SIDE = 256, LAYERS = 4, LEVELS = 9, SKY = 256, FOAM = 512, ACROSS = 224, ROWS = 336, ROWS_POOL = 200, MOST = 16, NUMBERS = 48, STEPS = 9,
    BASINS = 4, GRID = 512, RUNS = 8, RUN_ACROSS = 96, RUN_ALONG = 256 /* as in water_run.blood */, STIR = 12 /* and which water */, STIRS_MOST = 8192, AT_ONCE = 256 };
enum { HDR = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, NUMBER = SDL_GPU_TEXTUREFORMAT_R32_FLOAT, WHAT = SDL_GPU_TEXTUREFORMAT_R32_UINT, DEPTH = SDL_GPU_TEXTUREFORMAT_D32_FLOAT };
static const float LOOP = 1024, PI = 3.14159265f, G = 9.81f;

/* What water.blood sends for each water. */
enum { KIND, TAG, PLACE, TURNED = 5, HALF = 6, SIZE = 8, TURN = 12, LOW = 16, HIGH = 20, STRENGTH = 24, PEAK, PEAK_NUMBER, DEEP, POINTED, WIND, BLOWS, SEED, COLOR = 32, CLEAR = 35, AMOUNT, HEIGHT, TIME, FLOW, RUN /* from 1, 0 for none */, RUN_NUMBER, RAIN };
enum { POOL, SEA, RIVER };
enum { FLAT_EYE = 1, RAYS = 2, BASIN = 4, NEARLY = 8, RUNNING = 16, WAKES = 32, WAKES_NEW = 64 };
static const float WINDOW = 64;                             /* half as wide is the square of the sea around the eye in which things leave wakes */
static const float REMEMBERS = 6;                            /* so many seconds back a pool is worked out again when there is no picture before */

/* As in water_waves.metal and water.metal. */
typedef struct { float size[4], cos_turn[4], sin_turn[4], low[4], high[4], wind[4], sea[4], fold[4], edge[4], foam[4]; uint32_t how[4]; } WaterField;
typedef struct { float place[4], size[4], cos_turn[4], sin_turn[4], steep[LEVELS][4], color[4], waves[4], fan[4], span[4], breaks[4], wind[4], rect[4], pool[4], rain[4]; uint32_t mesh[4]; } WaterLook;
typedef struct { float size[4], how[4], from[4]; } WaterBasin;

/* The waves of one moment: once for pictures that follow each other, once for those that stand for themselves. */
typedef struct {
    SDL_GPUTexture *lift[2], *tilt;                          /* how far each point is moved and its foam, now and before; slopes */
    SDL_GPUBuffer *begun, *half;
    uint32_t now;
    uint64_t made_from;                                      /* a number made of what they depend on, 0 when they hold nothing */
    float time; bool there, moved;                           /* moved: `lift` of before is that of the picture before */
    float steep[LEVELS][4], fine, breaks, tall;
    WaterField f;
} Waves;
/* The waves that were made in up to four pools, see water_pool.metal. */
typedef struct {
    SDL_GPUBuffer *swings[BASINS][2], *half, *sum;
    SDL_GPUTexture *shown[2];                                /* the surface, now and before */
    uint32_t at[BASINS], now, room;                          /* for how many pools there is one */
    /* The square of the sea that has waves of its own: 1 and which picture they are in, or 0; its middle; until when it is needed; whether it lies where it did. */
    uint32_t sea; float sea_x, sea_z, sea_until; bool sea_stays;
    SDL_GPUBuffer *white[2]; uint32_t white_at;              /* how white each place of it is; shown in the picture after its waves */
    uint64_t made_from;
    float time; bool there, moved;
} Basins;
/* How the water of a river goes, see water_run.blood. `flow`: how fast it ran in when that was worked out. */
typedef struct { bool there; uint32_t number; float low, high, flow, level[RUN_ACROSS * RUN_ALONG]; } Running;
typedef struct { Waves sea, breeze; Basins basins; SDL_GPUTexture *sky; uint64_t sky_from; } Moment;    /* sky: as it is mirrored */

struct WaterView { uint32_t w, h; SDL_GPUTexture *wet, *face, *far, *lit, *mirror, *since, *steps; };

struct Water {
    SDL_GPUDevice *device;
    float at[MOST][NUMBERS]; uint32_t n;
    float (*stirs)[STIR + 1]; uint32_t stirs_n, stirs_room;
    uint64_t number;
    SDL_GPUComputePipeline *begins, *rows, *columns, *foam_made, *sky, *mirror, *steps, *swings, *pool_rows, *pool_columns, *shows, *whitens, *whitened;
    SDL_GPUGraphicsPipeline *face, *glass, *bed, *lit, *tag;
    SDL_GPUBuffer *fan;
    SDL_GPUTexture *foam; bool foam_there;
    SDL_GPUSampler *smooth, *still;                          /* both soft; the second does not repeat */
    SDL_GPUBuffer *stirred; SDL_GPUTransferBuffer *carries;
    SDL_GPUTexture *runs; Running *running; uint32_t runs_made;   /* two pictures for each river, made with the first one */
    Moment moments[2];                                       /* for pictures that stand for themselves, and for those that follow each other */
};

static bool refuse(const char *what) { return render_refuse(what); }

enum { BEAM_ROWS = 8 };                                     /* as in water.metal, see cs_water_steps */

enum { READ_AND_WRITTEN = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE };

static uint64_t mix(uint64_t h, const void *data, size_t n) {
    for (size_t k = 0; k < n / 4; k++) { uint32_t w; memcpy(&w, (const char *)data + k * 4, 4); h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    return h;
}

/* ---- making things ---- */

static SDL_GPUComputePipeline *computer(Water *w, const char *code, size_t size, const char *entry, uint32_t uniforms, uint32_t textures, uint32_t reads, uint32_t writes, uint32_t texture_writes, uint32_t tx, uint32_t ty) {
    return SDL_CreateGPUComputePipeline(w->device, &(SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)code, .code_size = size, .entrypoint = entry, .format = SDL_GPU_SHADERFORMAT_MSL,
        .num_samplers = textures, .num_readonly_storage_buffers = reads, .num_readwrite_storage_buffers = writes, .num_readwrite_storage_textures = texture_writes,
        .num_uniform_buffers = uniforms, .threadcount_x = tx, .threadcount_y = ty, .threadcount_z = 1 });
}
static SDL_GPUGraphicsPipeline *drawer(Water *w, const char *code, size_t size, const char *vs, const char *fs, uint32_t vs_uniforms, uint32_t vs_textures, uint32_t fs_textures, uint32_t fs_buffers, const SDL_GPUTextureFormat *to, bool depth) {
    SDL_GPUShaderCreateInfo i = { .code = (const Uint8 *)code, .code_size = size, .entrypoint = vs, .format = SDL_GPU_SHADERFORMAT_MSL, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_uniform_buffers = vs_uniforms, .num_samplers = vs_textures };
    SDL_GPUShader *v = SDL_CreateGPUShader(w->device, &i);
    i.entrypoint = fs; i.stage = SDL_GPU_SHADERSTAGE_FRAGMENT; i.num_uniform_buffers = fs_buffers ? 3 : 2; i.num_samplers = fs_textures; i.num_storage_buffers = fs_buffers;
    SDL_GPUShader *p = SDL_CreateGPUShader(w->device, &i);
    SDL_GPUColorTargetDescription ct[4] = { { .format = to[0] }, { .format = to[1] }, { .format = to[2] }, { .format = to[3] } };
    uint32_t n = 0;
    const bool bed = depth && !vs_uniforms;                  /* only the depth of what is dry */
    while (n < 4 && to[n]) ct[n++].blend_state = (SDL_GPUColorTargetBlendState){ .enable_color_write_mask = bed };
    /* No clipping at the far end: the last ring lies at the horizon, behind everything. */
    SDL_GPUGraphicsPipeline *made = v && p ? SDL_CreateGPUGraphicsPipeline(w->device, &(SDL_GPUGraphicsPipelineCreateInfo){ .vertex_shader = v, .fragment_shader = p, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .rasterizer_state = { .cull_mode = SDL_GPU_CULLMODE_NONE, .enable_depth_clip = false },
        .depth_stencil_state = { .compare_op = bed ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_LESS_OR_EQUAL, .enable_depth_test = depth, .enable_depth_write = depth },
        .target_info = { .color_target_descriptions = ct, .num_color_targets = n, .depth_stencil_format = DEPTH, .has_depth_stencil_target = depth } }) : NULL;
    if (v) SDL_ReleaseGPUShader(w->device, v);
    if (p) SDL_ReleaseGPUShader(w->device, p);
    return made;
}
/* With 0 layers it is a row of pictures with only one in it. */
static SDL_GPUTexture *picture(Water *w, SDL_GPUTextureFormat f, uint32_t width, uint32_t height, uint32_t layers, uint32_t levels, SDL_GPUTextureUsageFlags use) {
    return SDL_CreateGPUTexture(w->device, &(SDL_GPUTextureCreateInfo){ .type = layers != 1 ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D, .format = f, .usage = use | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = width, .height = height, .layer_count_or_depth = SDL_max(layers, 1), .num_levels = levels, .sample_count = SDL_GPU_SAMPLECOUNT_1 });
}
static SDL_GPUBuffer *memory(Water *w, uint32_t size, SDL_GPUBufferUsageFlags use) { return SDL_CreateGPUBuffer(w->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = size }); }

/* The triangles between the rings, the farthest first, so that at the horizon, where depth ends, the nearer ones win. */
static bool fan(Water *w) {
    const uint32_t bytes = ACROSS * ROWS * 6 * 4;
    w->fan = memory(w, bytes, SDL_GPU_BUFFERUSAGE_INDEX);
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(w->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = bytes });
    uint32_t *at = w->fan && t ? SDL_MapGPUTransferBuffer(w->device, t, false) : NULL;
    bool ok = at != NULL;
    if (at) {
        for (uint32_t row = ROWS; row-- > 0; ) for (uint32_t x = 0; x < ACROSS; x++) {
            const uint32_t a = row * (ACROSS + 1) + x, b = a + ACROSS + 1, six[6] = { a, b, a + 1, a + 1, b, b + 1 };
            memcpy(at, six, sizeof six); at += 6;
        }
        SDL_UnmapGPUTransferBuffer(w->device, t);
        SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(w->device);
        SDL_GPUCopyPass *p = c ? SDL_BeginGPUCopyPass(c) : NULL;
        if (p) { SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, 0 }, &(SDL_GPUBufferRegion){ w->fan, 0, bytes }, false); SDL_EndGPUCopyPass(p); }
        ok = c && SDL_SubmitGPUCommandBuffer(c) && p;
    }
    if (t) SDL_ReleaseGPUTransferBuffer(w->device, t);
    return ok;
}

Water *water_open(SDL_GPUDevice *device, const char *code, size_t size) {
    Water *w = SDL_calloc(1, sizeof *w);
    if (!w) return NULL;
    w->device = device;
    const size_t own = sizeof WAVES - 1;
    const SDL_GPUTextureFormat face[4] = { HDR, NUMBER, HDR }, lit[4] = { HDR }, tag[4] = { WHAT };
    const SDL_GPUTextureUsageFlags computed = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    bool ok = (w->begins = computer(w, WAVES, own, "water_begins", 1, 0, 0, 1, 0, 8, 8))
        && (w->rows = computer(w, WAVES, own, "water_rows", 1, 0, 1, 1, 0, 64, 1))
        && (w->columns = computer(w, WAVES, own, "water_columns", 1, 1, 1, 0, 8, 64, 1))
        && (w->foam_made = computer(w, WAVES, own, "water_foam", 0, 0, 0, 0, 1, 8, 8))
        && (w->sky = computer(w, code, size, "cs_water_sky", 1, 1, 0, 0, 1, 8, 8))
        && (w->mirror = computer(w, code, size, "cs_water_mirror", 2, 8, 5, 0, 1, 8, 8))
        && (w->steps = computer(w, code, size, "cs_water_steps", 2, 16, 1, 0, 4, 8, 8))
        && (w->swings = computer(w, BASIN_WAVES, sizeof BASIN_WAVES - 1, "pool_swings", 1, 0, 2, 1, 0, 8, 8))
        && (w->pool_rows = computer(w, BASIN_WAVES, sizeof BASIN_WAVES - 1, "pool_rows", 0, 0, 1, 1, 0, 64, 1))
        && (w->pool_columns = computer(w, BASIN_WAVES, sizeof BASIN_WAVES - 1, "pool_columns", 0, 0, 1, 1, 0, 64, 1))
        && (w->shows = computer(w, BASIN_WAVES, sizeof BASIN_WAVES - 1, "pool_shows", 1, 0, 1, 0, 1, 8, 8))
        && (w->whitens = computer(w, BASIN_WAVES, sizeof BASIN_WAVES - 1, "wake_whitens", 1, 0, 2, 1, 0, 8, 8))
        && (w->whitened = computer(w, BASIN_WAVES, sizeof BASIN_WAVES - 1, "wake_whitened", 0, 0, 1, 0, 1, 8, 8))
        && (w->face = drawer(w, code, size, "vs_water", "fs_water_face", 2, 5, 4, 0, face, true))
        && (w->glass = drawer(w, code, size, "vs_water", "fs_water_glass", 2, 5, 4, 0, face, true))
        && (w->tag = drawer(w, code, size, "vs_water", "fs_water_tag", 2, 5, 0, 0, tag, true))
        && (w->bed = drawer(w, code, size, "vs_full", "fs_water_bed", 0, 0, 1, 0, face, true))
        && (w->lit = drawer(w, code, size, "vs_full", "fs_water", 0, 0, 16, 3, lit, false))
        && (w->smooth = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){ .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
            .enable_anisotropy = true, .max_anisotropy = 8, .max_lod = 1000 }))
        && (w->still = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){ .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
            .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .enable_anisotropy = true, .max_anisotropy = 8, .max_lod = 1000 }))
        && (w->foam = picture(w, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, FOAM, FOAM, 1, 10, computed | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET))
        && fan(w);
    if (!ok) { water_close(w); return NULL; }
    return w;
}

static void drop(Water *w, SDL_GPUTexture **t) { if (*t) SDL_ReleaseGPUTexture(w->device, *t); *t = NULL; }
void water_view_close(Water *w, WaterView *v) {
    if (!w || !v) return;
    drop(w, &v->wet); drop(w, &v->face); drop(w, &v->far); drop(w, &v->lit); drop(w, &v->mirror); drop(w, &v->since); drop(w, &v->steps);
    SDL_free(v);
}
static void lose(Water *w, SDL_GPUBuffer **b) { if (*b) SDL_ReleaseGPUBuffer(w->device, *b); *b = NULL; }
void water_close(Water *w) {
    if (!w) return;
    for (int k = 0; k < 2; k++) {
        Moment *m = &w->moments[k];
        for (int n = 0; n < 2; n++) {
            Waves *a = n ? &m->breeze : &m->sea;
            drop(w, &a->lift[0]); drop(w, &a->lift[1]); drop(w, &a->tilt);
            lose(w, &a->begun); lose(w, &a->half);
        }
        for (int n = 0; n < BASINS * 2; n++) lose(w, &m->basins.swings[n / 2][n % 2]);
        lose(w, &m->basins.half); lose(w, &m->basins.sum); lose(w, &m->basins.white[0]); lose(w, &m->basins.white[1]);
        drop(w, &m->basins.shown[0]); drop(w, &m->basins.shown[1]); drop(w, &m->sky);
    }
    drop(w, &w->foam); drop(w, &w->runs);
    SDL_free(w->running);
    lose(w, &w->fan); lose(w, &w->stirred);
    if (w->carries) SDL_ReleaseGPUTransferBuffer(w->device, w->carries);
    if (w->smooth) SDL_ReleaseGPUSampler(w->device, w->smooth);
    if (w->still) SDL_ReleaseGPUSampler(w->device, w->still);
    SDL_GPUComputePipeline *c[] = { w->begins, w->rows, w->columns, w->foam_made, w->sky, w->mirror, w->steps, w->swings, w->pool_rows, w->pool_columns, w->shows, w->whitens, w->whitened };
    for (size_t k = 0; k < SDL_arraysize(c); k++) if (c[k]) SDL_ReleaseGPUComputePipeline(w->device, c[k]);
    SDL_GPUGraphicsPipeline *d[] = { w->face, w->glass, w->bed, w->lit, w->tag };
    for (size_t k = 0; k < SDL_arraysize(d); k++) if (d[k]) SDL_ReleaseGPUGraphicsPipeline(w->device, d[k]);
    SDL_free(w->stirs);
    SDL_free(w);
}
void water_forget(Water *w) {
    if (!w) return;
    for (int k = 0; k < 2; k++) { Moment *m = &w->moments[k]; m->sea.made_from = m->breeze.made_from = m->basins.made_from = m->sky_from = 0; m->sea.there = m->breeze.there = m->basins.there = false; }
    w->foam_there = false;
}

/* ---- what is to be drawn ---- */

/* All water of the next picture, 48 numbers each, and what moved in it lately, 8 numbers each: which water, where it is now and how wide, when, where
   it was, and how much water it took then and takes now. Without any water, nothing is made. */
uint32_t render_water_set(uint64_t handle, const float *numbers, size_t n, const float *stirs, size_t m) {
    if (n % NUMBERS || n > MOST * NUMBERS) return refuse("too much water, at most 16");
    if (m % (STIR + 1)) return refuse("water");
    Water *w = render_water_of(handle, n > 0);
    if (!w) return n == 0;
    if (n) memcpy(w->at, numbers, n * 4);
    w->n = (uint32_t)(n / NUMBERS);
    /* A river that nobody has worked out stands still. The number makes a picture differ from one that was made before the water ran another way. */
    for (uint32_t k = 0; k < w->n; k++) {
        float *s = w->at[k];
        const uint32_t which = (uint32_t)s[RUN];
        const Running *of = which && which <= RUNS && w->running ? &w->running[which - 1] : NULL;
        if (s[KIND] != RIVER || !of || !of->there) s[RUN] = 0;
        s[RUN_NUMBER] = s[RUN] > 0 ? (float)of->number : 0;
    }
    const uint32_t all = (uint32_t)(m / (STIR + 1));
    if (all > w->stirs_room) {
        SDL_free(w->stirs);
        w->stirs_room = all + all / 2 + 64;
        if (!(w->stirs = SDL_malloc((size_t)w->stirs_room * sizeof *w->stirs))) { w->stirs_room = w->stirs_n = 0; return refuse("memory"); }
    }
    w->stirs_n = all;
    if (all) memcpy(w->stirs, stirs, m * 4);
    w->number = n ? mix(mix(1, w->at, n * 4), stirs, m * 4) | 1 : 0;
    return 1;
}
/* The two pictures of a river (`Run.pictures`), in the place of `old` or, when that is 0, in one that is free. Says which, from 1, or 0 when it cannot. */
uint32_t render_water_run(uint64_t handle, uint32_t old, const float *numbers, size_t n, float flow) {
    enum { POINTS = RUN_ACROSS * RUN_ALONG };
    if (n != POINTS * 8 || old > RUNS) return refuse("river");
    Water *w = render_water_of(handle, true);
    if (!w) return 0;
    if (!w->running && !(w->running = SDL_calloc(RUNS, sizeof *w->running))) return refuse("memory");
    if (!w->runs && !(w->runs = picture(w, HDR, RUN_ACROSS, RUN_ALONG, RUNS * 2, 1, 0))) return refuse("no memory for a river");
    uint32_t at = old;
    if (!at) for (uint32_t k = RUNS; k > 0; k--) if (!w->running[k - 1].there) at = k;
    if (!at) return refuse("too many rivers, at most 8");
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(w->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = POINTS * 16 });
    __fp16 *to = t ? SDL_MapGPUTransferBuffer(w->device, t, false) : NULL;
    if (!to) { if (t) SDL_ReleaseGPUTransferBuffer(w->device, t); return refuse("a river"); }
    for (size_t k = 0; k < n; k++) to[k] = (__fp16)SDL_clamp(numbers[k], -6e4f, 6e4f);
    SDL_UnmapGPUTransferBuffer(w->device, t);
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(w->device);
    SDL_GPUCopyPass *p = c ? SDL_BeginGPUCopyPass(c) : NULL;
    if (p) {
        for (uint32_t k = 0; k < 2; k++)
            SDL_UploadToGPUTexture(p, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = t, .offset = k * POINTS * 8, .pixels_per_row = RUN_ACROSS, .rows_per_layer = RUN_ALONG },
                &(SDL_GPUTextureRegion){ .texture = w->runs, .layer = (at - 1) * 2 + k, .w = RUN_ACROSS, .h = RUN_ALONG, .d = 1 }, false);
        SDL_EndGPUCopyPass(p);
    }
    const bool ok = c && SDL_SubmitGPUCommandBuffer(c) && p;
    SDL_ReleaseGPUTransferBuffer(w->device, t);
    if (!ok) return refuse("a river");
    Running *r = &w->running[at - 1];
    r->there = true; r->number = ++w->runs_made % 16000000; r->flow = flow; r->low = 1e9f; r->high = -1e9f;
    for (size_t k = 0; k < POINTS; k++) {
        r->level[k] = numbers[k * 4];
        if (numbers[(POINTS + k) * 4 + 2] <= 0) continue;    /* dry */
        r->low = SDL_min(r->low, r->level[k]); r->high = SDL_max(r->high, r->level[k]);
    }
    if (r->low > r->high) r->low = r->high = 0;
    return at;
}
void render_water_dry(uint64_t handle, uint32_t at) {
    Water *w = render_water_of(handle, false);
    if (w && w->running && at && at <= RUNS) w->running[at - 1].there = false;
}
uint64_t water_number(const Water *w) { return w ? w->number : 0; }
static const float *first_of(const Water *w, bool sea) { for (uint32_t k = 0; k < w->n; k++) if ((w->at[k][KIND] == SEA) == sea) return w->at[k]; return NULL; }

/* ---- waves ---- */

static float energy(float wave, float peak, float strength) {
    float q = peak / wave, side = wave > peak ? 0.09f : 0.07f, d = (wave - peak) / (side * peak);
    q *= q;
    return strength * G * G / powf(wave, 5) * expf(-1.25f * q * q) * powf(3.3f, expf(-0.5f * d * d));
}
/* How many standard deviations are exceeded that rarely (Abramowitz and Stegun 26.2.23). */
static float rarely(float p) {
    p = SDL_clamp(p, 1e-7f, 0.5f);
    const float t = sqrtf(-2 * logf(p));
    return t - (2.515517f + 0.802853f * t + 0.010328f * t * t) / (1 + 1.432788f * t + 0.189269f * t * t + 0.001308f * t * t * t);
}
/* From what the waves are like: the numbers for the shaders. */
static void describe(Waves *a, const float *s) {
    WaterField *f = &a->f;
    SDL_zerop(f);
    memcpy(f->size, s + SIZE, 16); memcpy(f->low, s + LOW, 16); memcpy(f->high, s + HIGH, 16);
    f->wind[0] = cosf(s[WIND]); f->wind[1] = sinf(s[WIND]);
    f->sea[0] = s[STRENGTH]; f->sea[1] = s[PEAK]; f->sea[2] = s[DEEP]; f->sea[3] = s[POINTED];
    f->how[0] = (uint32_t)s[SEED];
    /* A breath of wind makes no small ripples: calm water is smooth. */
    const float calm = 1 - SDL_min(s[HEIGHT] / 0.25f, 1.0f), smooth = 1.6e-5f + 3.8e-4f * calm * calm;
    f->foam[2] = smooth;
    /* How much of the sea is white (Monahan and O'Muircheartaigh, 1980). */
    const float blows = s[BLOWS], white = SDL_min(3.84e-6f * powf(blows, 3.41f) * (1 + SDL_clamp((blows - 11) / 5, 0.0f, 1.2f)), 0.30f) * SDL_min(s[AMOUNT] / 0.4f, 1.0f);
    float all = 0, large = 0;
    for (int k = 0; k < LAYERS; k++) {
        f->cos_turn[k] = cosf(s[TURN + k]); f->sin_turn[k] = sinf(s[TURN + k]);
        const float from = SDL_max(f->low[k], s[PEAK_NUMBER] * 0.4f), to = f->high[k], cell = f->size[k] / SIDE;
        for (int m = 0; m < LEVELS; m++) a->steep[m][k] = 0;
        float sum = 0;
        const int n = 200;
        const float step = to > from ? logf(to / from) / (float)n : 0;
        for (int j = 0; j < n; j++) {
            const float q = from * expf(step * ((float)j + 0.5f)), o = sqrtf(G * q), part = q * q * energy(o, s[PEAK], s[STRENGTH]) * 0.5f * sqrtf(G / q) * expf(-q * q * smooth) * q * step;
            sum += part;
            for (int m = 0; m < LEVELS; m++) { const float wide = q * cell * (float)(1 << m); a->steep[m][k] += part * (1 - expf(-wide * wide / 12)); }
        }
        const float one = sqrtf(sum) * s[POINTED] + 1e-4f;
        if (k < 3) large += sum;
        f->fold[k] = k == 0 || k == 3 || s[AMOUNT] <= 0 ? -100 : 1 - rarely(white * (k == 1 ? 0.8f : 0.35f)) * one;
        f->edge[k] = 1 / (0.45f * one);
        all += sum;
    }
    a->breaks = 1 - rarely(white) * sqrtf(large) * s[POINTED];
    a->tall = SDL_max(s[HEIGHT], 0.01f);
    a->fine = SDL_clamp((0.003f + 0.00512f * blows - all) * 0.5f, 0.0006f, 0.012f) * (1 - 0.8f * calm);    /* what is missing to the slopes that Cox and Munk measured, 1954 */
}

static SDL_GPUComputePass *computing(SDL_GPUCommandBuffer *c, SDL_GPUComputePipeline *p, const SDL_GPUStorageTextureReadWriteBinding *t, uint32_t tn, SDL_GPUBuffer *out, SDL_GPUBuffer *in) {
    SDL_GPUComputePass *r = SDL_BeginGPUComputePass(c, t, tn, &(SDL_GPUStorageBufferReadWriteBinding){ .buffer = out, .cycle = false }, out != NULL);
    if (!r) { refuse("water"); return NULL; }
    SDL_BindGPUComputePipeline(r, p);
    if (in) SDL_BindGPUComputeStorageBuffers(r, 0, &in, 1);
    return r;
}

/* The waves `time` seconds after the beginning, `since` seconds after the last ones. 0: there are none before. */
static bool step(Water *w, SDL_GPUCommandBuffer *c, Waves *a, float time, float since) {
    a->f.wind[2] = time; a->f.wind[3] = since;
    a->f.foam[0] = since > 0 ? expf(-since / 3.6f) : 0; a->f.foam[1] = SDL_min(since * 1.5f, 0.5f);
    SDL_PushGPUComputeUniformData(c, 0, &a->f, sizeof a->f);
    SDL_GPUComputePass *r = computing(c, w->rows, NULL, 0, a->half, a->begun);
    if (!r) return false;
    SDL_DispatchGPUCompute(r, SIDE, LAYERS, 1);
    SDL_EndGPUComputePass(r);
    const uint32_t was = a->now;
    a->now ^= 1;
    SDL_GPUStorageTextureReadWriteBinding to[2 * LAYERS];
    for (uint32_t k = 0; k < LAYERS; k++) {
        to[k] = (SDL_GPUStorageTextureReadWriteBinding){ .texture = a->lift[a->now], .layer = k };
        to[LAYERS + k] = (SDL_GPUStorageTextureReadWriteBinding){ .texture = a->tilt, .layer = k };
    }
    if (!(r = computing(c, w->columns, to, 2 * LAYERS, NULL, a->half))) return false;
    SDL_BindGPUComputeSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ a->lift[was], w->smooth }, 1);
    SDL_DispatchGPUCompute(r, SIDE, LAYERS, 1);
    SDL_EndGPUComputePass(r);
    a->time = time;
    return true;
}

static bool waves(Water *w, SDL_GPUCommandBuffer *c, Waves *a, const float *s, bool live) {
    const SDL_GPUTextureUsageFlags use = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    for (int k = 0; k < 2; k++) if (!a->lift[k] && !(a->lift[k] = picture(w, HDR, SIDE, SIDE, LAYERS, LEVELS, use))) return refuse("no memory for waves");
    if (!a->tilt && !(a->tilt = picture(w, HDR, SIDE, SIDE, LAYERS, LEVELS, use))) return refuse("no memory for waves");
    if (!a->begun && !(a->begun = memory(w, SIDE * SIDE * LAYERS * 16, READ_AND_WRITTEN))) return refuse("no memory for waves");
    if (!a->half && !(a->half = memory(w, SIDE * SIDE * LAYERS * 16, READ_AND_WRITTEN))) return refuse("no memory for waves");
    const uint64_t from = mix(mix(1, s + SIZE, (COLOR - SIZE) * 4), s + AMOUNT, 4) | 1;
    if (from != a->made_from) {
        describe(a, s);
        SDL_PushGPUComputeUniformData(c, 0, &a->f, sizeof a->f);
        SDL_GPUComputePass *r = computing(c, w->begins, NULL, 0, a->begun, NULL);
        if (!r) return false;
        SDL_DispatchGPUCompute(r, SIDE / 8, SIDE / 8, LAYERS);
        SDL_EndGPUComputePass(r);
        a->made_from = from; a->there = false;
    }
    const float time = s[TIME];
    if (a->there && a->time == time) { a->moved = false; return true; }
    float since = time - a->time;
    if (since < 0) since += LOOP;
    a->moved = live && a->there && since < 0.3f;
    if (a->moved) { if (!step(w, c, a, time, since)) return false; }
    /* Foam comes from the waves before. */
    else for (int k = 0; k < STEPS; k++) {
        const float apart = 0.45f, back = time - apart * (float)(STEPS - 1 - k);
        if (!step(w, c, a, back < 0 ? back + LOOP : back, k ? apart : 0)) return false;
    }
    a->time = time;
    SDL_GenerateMipmapsForGPUTexture(c, a->lift[a->now]);
    SDL_GenerateMipmapsForGPUTexture(c, a->tilt);
    a->there = true;
    return true;
}

/* What was made in the pools: each picture turns every wave a little further and adds what moved since the last one. Without a last one it is worked out from the
   last few seconds, at once. */
static bool still_one(const float *s) { return s[KIND] != SEA && s[RUN] <= 0; }
/* Puts the square of the sea around the eye. It stays where it is as long as the eye is well inside: each time it moves, the wakes in it are worked out again. */
static bool window(const Water *w, Basins *b, bool live, const float *eye, float *own) {
    const uint32_t was = b->sea;
    b->sea = 0;
    if (eye[3] <= 0) return false;
    uint32_t which = 0;
    while (which < w->n && w->at[which][KIND] != SEA) which++;
    if (which == w->n) return false;
    memcpy(own, w->at[which], NUMBERS * 4);
    const float time = own[TIME];
    bool any = false;
    for (uint32_t j = w->stirs_n; j-- > 0 && !any; ) {
        const float *o = w->stirs[j], ago = time - o[4];
        any = o[0] == (float)which && ago >= 0 && ago < REMEMBERS && fabsf(o[1] - eye[0]) < WINDOW * 1.4f && fabsf(o[2] - eye[2]) < WINDOW * 1.4f;
    }
    if (any) b->sea_until = time + 15;
    if (!any && !(live && was && time < b->sea_until && b->sea_until - time < 16)) return false;
    const bool near = was && fabsf(eye[0] - b->sea_x) < WINDOW * 0.35f && fabsf(eye[2] - b->sea_z) < WINDOW * 0.35f;
    if (!near) { b->sea_x = roundf(eye[0] / 8) * 8; b->sea_z = roundf(eye[2] / 8) * 8; }
    b->sea_stays = near;
    own[HALF] = own[HALF + 1] = WINDOW; own[DEEP] = SDL_min(own[DEEP], 60);
    b->sea = which + 1;                                      /* `basins` puts the number of the picture here */
    return true;
}
static bool basins(Water *w, SDL_GPUCommandBuffer *c, Basins *b, bool live, const float *eye) {
    const float *of[BASINS];
    float open[NUMBERS];
    uint32_t which[BASINS], n = 0;
    uint64_t from = live ? 1 : w->number;                    /* a picture that stands for itself depends on nothing else */
    for (uint32_t k = 0; k < w->n && n < BASINS; k++) if (still_one(w->at[k])) { which[n] = k; of[n++] = w->at[k]; from = mix(mix(from, w->at[k] + HALF, 8), w->at[k] + DEEP, 4); }
    const uint32_t pools = n;
    if (n == BASINS || !window(w, b, live, eye, open)) b->sea = 0;
    else { which[n] = b->sea - 1; of[n++] = open; b->sea = n; }
    if (!n) return true;                                     /* rivers run, and keep no waves */
    from |= 1;
    const SDL_GPUTextureUsageFlags use = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    const uint32_t layers = pools + (first_of(w, true) && pools < BASINS ? 2 : 0);        /* two for the sea as well, so that the pools need not begin anew with its first wake */
    if (b->room < layers) { drop(w, &b->shown[0]); drop(w, &b->shown[1]); b->room = layers; b->there = false; }
    for (int k = 0; k < 2; k++) if (!b->shown[k] && !(b->shown[k] = picture(w, HDR, GRID, GRID, b->room > 1 ? b->room : 0, 10, use))) return refuse("no memory for a pool");
    for (uint32_t k = 0; k < n * 2; k++) if (!b->swings[k / 2][k % 2] && !(b->swings[k / 2][k % 2] = memory(w, GRID * GRID * 8, READ_AND_WRITTEN))) return refuse("no memory for a pool");
    if (!b->half && !(b->half = memory(w, GRID * GRID * 8, READ_AND_WRITTEN))) return refuse("no memory for a pool");
    if (!b->sum && !(b->sum = memory(w, GRID * GRID * 8, READ_AND_WRITTEN))) return refuse("no memory for a pool");
    if (!w->stirred && !(w->stirred = memory(w, STIRS_MOST * STIR * 4, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ))) return refuse("no memory for a pool");
    if (!w->carries && !(w->carries = SDL_CreateGPUTransferBuffer(w->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = STIRS_MOST * STIR * 4 }))) return refuse("no memory for a pool");

    if (from != b->made_from) { b->made_from = from; b->there = false; }
    const float time = of[0][TIME];
    if (b->there && b->time == time) { b->moved = false; return true; }
    float since = time - b->time;
    if (since < 0) since += LOOP;
    /* After a pause it goes on from where it was, which is as exact, and never dearer than what has moved since. */
    const bool goes_on = live && b->there && since < REMEMBERS;
    b->moved = goes_on && since < 0.3f;
    const uint32_t most = live ? AT_ONCE * 4 : STIRS_MOST;   /* a game must not stand still for waves of long ago */

    uint32_t first[BASINS + 1] = { 0 }, all = 0;
    float (*to)[STIR] = SDL_MapGPUTransferBuffer(w->device, w->carries, true);
    if (!to) return refuse("a pool");
    for (uint32_t k = 0; k < n; k++) {
        const bool sea = k + 1 == b->sea;
        const float back = goes_on && (!sea || b->sea_stays) ? since : REMEMBERS;
        first[k] = all;
        /* The newest are the last ones: when there are too many, the oldest are left out. */
        for (uint32_t j = w->stirs_n; j-- > 0 && all < most * (k + 1) / n; ) {
            const float *o = w->stirs[j];
            float ago = time - o[4];                         /* both rounded the same way: what was new in one picture is not new in the next */
            if (ago < -LOOP / 2) ago += LOOP;
            if (o[0] != (float)which[k] || ago < 0 || ago >= back) continue;
            memcpy(to[all], o + 1, STIR * 4);
            if (sea) {                                       /* these come as places in the world */
                float *q = to[all];
                q[0] += WINDOW - b->sea_x; q[1] += WINDOW - b->sea_z; q[4] += WINDOW - b->sea_x; q[5] += WINDOW - b->sea_z;
                if (SDL_min(SDL_min(q[0], q[1]), SDL_min(q[4], q[5])) < 0 || SDL_max(SDL_max(q[0], q[1]), SDL_max(q[4], q[5])) > WINDOW * 2) continue;
            }
            to[all++][3] = ago;
        }
    }
    first[n] = all;
    SDL_UnmapGPUTransferBuffer(w->device, w->carries);
    if (all) {
        SDL_GPUCopyPass *p = render_sends(c);
        if (!p) return refuse("a pool");
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ w->carries, 0 }, &(SDL_GPUBufferRegion){ w->stirred, 0, all * STIR * 4 }, false);
        render_sent(p);
    }
    b->now ^= 1;
    for (uint32_t k = 0; k < n; k++) {
        const bool sea = k + 1 == b->sea, on = goes_on && (!sea || b->sea_stays);
        WaterBasin u = { { of[k][HALF] * 2, of[k][HALF + 1] * 2, of[k][DEEP], on ? since : 0 }, { sea ? 0.12f : 0.22f, sea ? 4e-3f : 4e-4f, 0, on ? 0 : 1 }, { 0 } };
        SDL_GPUComputePass *r;
        for (uint32_t at = first[k]; ; ) {
            const uint32_t part = SDL_min(first[k + 1] - at, (uint32_t)AT_ONCE);
            u.how[2] = (float)part; u.from[0] = (float)at;
            SDL_PushGPUComputeUniformData(c, 0, &u, sizeof u);
            const uint32_t was = b->at[k];
            b->at[k] ^= 1;
            if (sea) {
                for (int n = 0; n < 2; n++) if (!b->white[n] && !(b->white[n] = memory(w, GRID * GRID * 4, READ_AND_WRITTEN))) return refuse("no memory for wakes");
                b->white_at ^= 1;
                if (!(r = computing(c, w->whitens, NULL, 0, b->white[b->white_at], NULL))) return false;
                SDL_BindGPUComputeStorageBuffers(r, 0, (SDL_GPUBuffer *[2]){ w->stirred, b->white[b->white_at ^ 1] }, 2);
                SDL_DispatchGPUCompute(r, GRID / 8, GRID / 8, 1);
                SDL_EndGPUComputePass(r);
            }
            if (!(r = computing(c, w->swings, NULL, 0, b->swings[k][was ^ 1], NULL))) return false;
            SDL_BindGPUComputeStorageBuffers(r, 0, (SDL_GPUBuffer *[2]){ w->stirred, b->swings[k][was] }, 2);
            SDL_DispatchGPUCompute(r, GRID / 8, GRID / 8, 1);
            SDL_EndGPUComputePass(r);
            u.size[3] = 0; u.how[3] = 0;                     /* what follows is added to the same moment */
            at += part;
            if (at >= first[k + 1]) break;
        }
        if (!(r = computing(c, w->pool_rows, NULL, 0, b->half, b->swings[k][b->at[k]]))) return false;
        SDL_DispatchGPUCompute(r, GRID, 1, 1);
        SDL_EndGPUComputePass(r);
        if (!(r = computing(c, w->pool_columns, NULL, 0, b->sum, b->half))) return false;
        SDL_DispatchGPUCompute(r, GRID, 1, 1);
        SDL_EndGPUComputePass(r);
        SDL_PushGPUComputeUniformData(c, 0, &u, sizeof u);
        if (!(r = computing(c, w->shows, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = b->shown[b->now], .layer = k }, 1, NULL, b->sum))) return false;
        SDL_DispatchGPUCompute(r, GRID / 8, GRID / 8, 1);
        SDL_EndGPUComputePass(r);
        if (!sea) continue;
        if (!(r = computing(c, w->whitened, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = b->shown[b->now], .layer = k + 1 }, 1, NULL, b->white[b->white_at]))) return false;
        SDL_DispatchGPUCompute(r, GRID / 8, GRID / 8, 1);
        SDL_EndGPUComputePass(r);
    }
    SDL_GenerateMipmapsForGPUTexture(c, b->shown[b->now]);
    b->time = time; b->there = true;
    return true;
}

bool water_waves(Water *w, SDL_GPUCommandBuffer *c, bool live, const float *globals, size_t bytes, SDL_GPUTexture *over, SDL_GPUSampler *clamp) {
    const float *sea = first_of(w, true), *pool = first_of(w, false);
    if (!sea && !pool) return true;
    Moment *m = &w->moments[live];
    if (!m->sky && !(m->sky = picture(w, HDR, SKY, SKY, 1, LEVELS, SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET))) return refuse("no memory for waves");
    if (!w->foam_there) {
        SDL_GPUComputePass *r = computing(c, w->foam_made, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = w->foam }, 1, NULL, NULL);
        if (!r) return false;
        SDL_DispatchGPUCompute(r, FOAM / 8, FOAM / 8, 1);
        SDL_EndGPUComputePass(r);
        SDL_GenerateMipmapsForGPUTexture(c, w->foam);
        w->foam_there = true;
    }
    const uint64_t sky = mix(mix(mix(mix(1, globals + 51, 4), globals + 56, 80), globals + 79, 4), &over, sizeof over) | 1;     /* whether the camera is flat; top, horizon, ground and the sun; clouds */
    if (sky != m->sky_from) {
        SDL_PushGPUComputeUniformData(c, 0, globals, (uint32_t)bytes);
        SDL_GPUComputePass *r = computing(c, w->sky, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = m->sky }, 1, NULL, NULL);
        if (!r) return false;
        SDL_BindGPUComputeSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ over, clamp }, 1);
        SDL_DispatchGPUCompute(r, SKY / 8, SKY / 8, 1);
        SDL_EndGPUComputePass(r);
        SDL_GenerateMipmapsForGPUTexture(c, m->sky);
        m->sky_from = sky;
    }
    return (!sea || waves(w, c, &m->sea, sea, live)) && (!pool || waves(w, c, &m->breeze, pool, live)) && basins(w, c, &m->basins, live, globals + 48);
}

/* ---- the picture ---- */

static void way_through(const float *g, float x, float y, float *out) {
    const float *u = g + 32, *v = g + 16;
    float q[4], n = 0;
    for (int k = 0; k < 4; k++) q[k] = u[k] * x + u[4 + k] * y + u[8 + k] + u[12 + k];
    for (int k = 0; k < 3; k++) q[k] /= q[3];
    for (int k = 0; k < 3; k++) { out[k] = v[k * 4] * q[0] + v[k * 4 + 1] * q[1] + v[k * 4 + 2] * q[2]; n += out[k] * out[k]; }
    n = sqrtf(n);
    for (int k = 0; k < 3; k++) out[k] /= n;
}

/* How high a river stands here over the place of its middle. Only for a place in it. */
static float river_level(const Water *w, const float *s, const float *eye) {
    const float x = eye[0] - s[PLACE], z = eye[2] - s[PLACE + 2], c = cosf(s[TURNED]), v = sinf(s[TURNED]), a = (c * x - v * z) / s[HALF] * 0.5f + 0.5f, b = (v * x + c * z) / s[HALF + 1] * 0.5f + 0.5f;
    return w->running[(uint32_t)s[RUN] - 1].level[(size_t)(b * RUN_ALONG) * RUN_ACROSS + (size_t)(a * RUN_ACROSS)];
}

/* Whether the eye is in this water: 2 when it surely is, 1 when it may be, as the waves pass over it. */
static int within(const Water *w, const float *s, const float *eye) {
    if (s[RUN] > 0) {
        const Running *r = &w->running[(uint32_t)s[RUN] - 1];
        const float x = eye[0] - s[PLACE], z = eye[2] - s[PLACE + 2], c = cosf(s[TURNED]), v = sinf(s[TURNED]), a = (c * x - v * z) / s[HALF] * 0.5f + 0.5f, b = (v * x + c * z) / s[HALF + 1] * 0.5f + 0.5f;
        if (eye[3] <= 0 || a < 0 || a >= 1 || b < 0 || b >= 1) return 0;
        const float above = eye[1] - s[PLACE + 1] - r->level[(size_t)(b * RUN_ALONG) * RUN_ACROSS + (size_t)(a * RUN_ACROSS)], room = s[HEIGHT] * 1.5f + 0.35f;
        return above > room || above < -s[DEEP] - 2 ? 0 : above < -room ? 2 : 1;
    }
    const float above = eye[1] - s[PLACE + 1], room = s[HEIGHT] * 1.3f + (s[KIND] == SEA ? 0.15f : 0.35f);
    if (eye[3] <= 0 || above > room || above < -s[DEEP] - 1) return 0;
    if (s[KIND] != SEA) {
        const float x = eye[0] - s[PLACE], z = eye[2] - s[PLACE + 2], c = cosf(s[TURNED]), v = sinf(s[TURNED]);
        if (fabsf(c * x - v * z) > s[HALF] || fabsf(v * x + c * z) > s[HALF + 1]) return 0;
    }
    return above < -room ? 2 : 1;
}

/* For measuring: RENDER_WATER names parts to leave out. m the mirror, l the light, f the surface, a the cheaper lookups. */
static bool without(char part) { static const char *names; if (!names && !(names = SDL_getenv("RENDER_WATER"))) names = ""; return strchr(names, part) != NULL; }

bool water_covers(const Water *w, const float *globals, float wet[8]) {
    memset(wet, 0, 8 * sizeof *wet);
    const float *eye = globals + 48;
    for (uint32_t k = 0; w && k < w->n; k++) {
        const float *s = w->at[k];
        if (within(w, s, eye) != 2) continue;
        memcpy(wet, s + COLOR, 12); wet[3] = SDL_max(s[CLEAR], 0.02f);
        wet[4] = s[PLACE + 1] + (s[RUN] > 0 ? river_level(w, s, eye) : 0); wet[5] = SDL_max(wet[4] - eye[1], 0.0f);
        return true;
    }
    return false;
}

/* Which part of the water the camera may see, and all that the shaders need. False when it sees none. */
/* Whether any of a box may be seen: all of its corners must not lie beyond the same side of the picture. */
static bool in_view(const float *g, const WaterLook *o, float low, float high) {
    int beyond[5] = { 0 };
    for (int k = 0; k < 8; k++) {
        const float x = k & 1 ? o->rect[0] : -o->rect[0], z = k & 2 ? o->rect[1] : -o->rect[1];
        const float p[4] = { o->place[0] + o->rect[2] * x + o->rect[3] * z, o->place[1] + (k & 4 ? high : low), o->place[2] + o->rect[2] * z - o->rect[3] * x, 1 };
        float q[4];
        for (int n = 0; n < 4; n++) q[n] = g[n] * p[0] + g[4 + n] * p[1] + g[8 + n] * p[2] + g[12 + n];
        beyond[0] += q[0] < -q[3]; beyond[1] += q[0] > q[3]; beyond[2] += q[1] < -q[3]; beyond[3] += q[1] > q[3]; beyond[4] += q[3] <= 0;
    }
    for (int k = 0; k < 5; k++) if (beyond[k] == 8) return false;
    return true;
}
static bool looked(const Water *w, const Waves *a, const float *s, const float *g, WaterLook *o) {
    SDL_zerop(o);
    memcpy(o->size, a->f.size, 16); memcpy(o->cos_turn, a->f.cos_turn, 16); memcpy(o->sin_turn, a->f.sin_turn, 16);
    memcpy(o->steep, a->steep, sizeof o->steep);
    memcpy(o->color, s + COLOR, 12); o->color[3] = 1.1f / SDL_max(s[CLEAR], 0.02f);
    const float level = s[PLACE + 1], tall = s[HEIGHT];
    o->place[0] = s[PLACE]; o->place[1] = level; o->place[2] = s[PLACE + 2];
    o->waves[0] = SDL_max(tall, 0.002f); o->waves[1] = a->fine; o->waves[2] = SDL_min(s[AMOUNT] / 0.4f, 1.6f); o->waves[3] = s[TIME];
    const float windy = SDL_clamp((tall - 0.03f) / 0.17f, 0.0f, 1.0f);      /* calm water has no ripples as fine as that */
    o->breaks[3] = sqrtf(a->fine * 0.75f / SDL_max(a->steep[LEVELS - 1][3], 1e-6f)) * windy;
    o->breaks[0] = a->breaks; o->breaks[1] = s[POINTED]; o->breaks[2] = a->moved ? a->f.wind[3] : 0;
    memcpy(o->wind, a->f.wind, 8); o->wind[2] = s[BLOWS]; o->wind[3] = SDL_clamp((s[BLOWS] - 12.5f) / 9, 0.0f, 1.0f) * SDL_min(s[AMOUNT] / 0.4f, 1.5f);
    o->rain[0] = s[RAIN]; o->rain[3] = without('a');
    const bool basin = s[KIND] != SEA;
    /* The wind over a bay blows harder than its waves tell, as they have no room to grow: about 3.3 metres per second more, with the slopes that Cox and Munk measured for that. Calm water
       stays smooth, and pools and rivers lie between their banks. */
    o->rain[1] = 0.00512f * 3.3f * (0.2f + 0.8f * SDL_min(tall / 0.25f, 1.0f)) * (s[KIND] == SEA ? 1 : s[RUN] > 0 ? 0.3f : 0.2f);
    o->rect[0] = s[HALF]; o->rect[1] = s[HALF + 1]; o->rect[2] = cosf(s[TURNED]); o->rect[3] = sinf(s[TURNED]);
    o->mesh[0] = ACROSS; o->mesh[1] = basin ? ROWS_POOL : ROWS; o->mesh[2] = (uint32_t)s[TAG];
    o->mesh[3] = basin ? BASIN : 0;                           /* also when nothing of it is in view: the eye may be in it */
    const float *eye = g + 48;
    if (s[RUN] > 0) {                                        /* an even net over all of it, 256 pieces along and 96 across */
        const Running *r = &w->running[(uint32_t)s[RUN] - 1];
        o->mesh[1] = RUN_ACROSS; o->mesh[3] |= RUNNING;
        o->wind[2] = r->flow > 0 ? SDL_clamp(s[FLOW] / r->flow, 0.0f, 4.0f) : 1;
        o->span[0] = s[DEEP]; o->fan[3] = eye[1] - level; o->place[3] = 1;
        if (!in_view(g, o, r->low - tall * 2 - 0.4f, r->high + tall * 3)) return false;
    }
    if (eye[3] <= 0) {                                        /* flat: the piece of water behind the four corners */
        if (eye[1] < 0.02f) return false;
        float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
        for (int k = 0; k < 4; k++) {
            const float *u = g + 32, *v = g + 16, x = k & 1 ? 1 : -1, y = k & 2 ? 1 : -1;
            float q[3], p[3];
            for (int n = 0; n < 3; n++) q[n] = u[n] * x + u[4 + n] * y + u[12 + n] - v[12 + n];
            for (int n = 0; n < 3; n++) p[n] = v[n * 4] * q[0] + v[n * 4 + 1] * q[1] + v[n * 4 + 2] * q[2];
            const float t = (level - p[1]) / -eye[1], at[2] = { p[0] - eye[0] * t, p[2] - eye[2] * t };
            for (int n = 0; n < 2; n++) { low[n] = SDL_min(low[n], at[n]); high[n] = SDL_max(high[n], at[n]); }
        }
        const float wide[2] = { o->rect[0] * fabsf(o->rect[2]) + o->rect[1] * fabsf(o->rect[3]), o->rect[0] * fabsf(o->rect[3]) + o->rect[1] * fabsf(o->rect[2]) };
        if (basin && s[RUN] <= 0) for (int n = 0; n < 2; n++) {
            low[n] = SDL_max(low[n], o->place[n * 2] - wide[n]); high[n] = SDL_min(high[n], o->place[n * 2] + wide[n]);
            if (low[n] >= high[n]) return false;
        }
        for (int n = 0; n < 2; n++) { o->span[n] = (low[n] + high[n]) / 2; o->span[2 + n] = (high[n] - low[n]) / 2 * 1.02f + tall; }
        o->mesh[3] |= FLAT_EYE;
        return true;
    }
    if (s[RUN] > 0) return true;
    o->span[0] = s[DEEP];
    const float above = eye[1] - level, side = above < 0 ? -1 : 1;
    float ahead[3], widest = 0, flattest = 1e9f;
    way_through(g, 0, 0, ahead);
    const float middle = atan2f(ahead[2], ahead[0]);
    bool sees = false, round = false;
    for (int y = 0; y <= 8; y++) for (int x = 0; x <= 8; x++) {
        float d[3];
        way_through(g, (float)x / 4 - 1, (float)y / 4 - 1, d);
        const float flat = sqrtf(d[0] * d[0] + d[2] * d[2]);
        if (flat < 0.35f) round = true;
        if (d[1] * side > 0.25f) continue;
        sees = true;
        float turn = atan2f(d[2], d[0]) - middle;
        if (turn > PI) turn -= 2 * PI; else if (turn < -PI) turn += 2 * PI;
        widest = SDL_max(widest, fabsf(turn));
        if (d[1] * side < 0) flattest = SDL_min(flattest, flat / -(d[1] * side));
    }
    const int in = within(w, s, eye);
    if (!sees || (above < -tall * 1.5f && !in)) return false;
    const float off = fabsf(above);
    widest += 0.12f + 0.3f * SDL_min(tall / SDL_max(off, 0.1f), 1.0f);
    if (in == 1) round = true;                                /* it goes up and down around the eye */
    if (round || widest > 2.6f) widest = PI;
    o->fan[0] = middle; o->fan[1] = widest;
    o->fan[2] = widest == PI ? 0.02f * SDL_max(off, 1.0f) : SDL_max((off - tall) * SDL_min(flattest, 1e3f) * 0.9f - tall, 0.12f);
    o->fan[3] = above;
    o->place[3] = SDL_max(6000.0f, SDL_max(above, 0.0f) * 400);
    if (basin) {                                             /* only the rings and the directions that the pool lies in */
        const float x = eye[0] - o->place[0], z = eye[2] - o->place[2], own[2] = { o->rect[2] * x - o->rect[3] * z, o->rect[3] * x + o->rect[2] * z };
        float far = 0, near = 0;
        for (int n = 0; n < 2; n++) { const float out = SDL_max(fabsf(own[n]) - o->rect[n], 0.0f), end = fabsf(own[n]) + o->rect[n]; near += out * out; far += end * end; }
        near = sqrtf(near); far = sqrtf(far);
        if (near > 0.3f) {
            const float to = atan2f(-z, -x);
            float low = 9, high = -9;
            for (int k = 0; k < 4; k++) {
                const float a = k & 1 ? o->rect[0] : -o->rect[0], b = k & 2 ? o->rect[1] : -o->rect[1];
                const float turn = remainderf(atan2f(o->rect[2] * b - o->rect[3] * a - z, o->rect[2] * a + o->rect[3] * b - x) - to, 2 * PI);
                low = SDL_min(low, turn); high = SDL_max(high, turn);
            }
            const float apart = remainderf(to - middle, 2 * PI);
            if (widest < PI) { low = SDL_max(low, -widest - apart); high = SDL_min(high, widest - apart); }
            if (low >= high) return false;
            o->fan[0] = to + (low + high) / 2; o->fan[1] = (high - low) / 2 + 0.002f;
            o->fan[2] = SDL_max(o->fan[2], near * 0.98f);
        }
        if (o->fan[2] >= far) return false;
        o->place[3] = far * 1.01f;
        o->fan[2] = SDL_min(o->fan[2], o->place[3] * 0.95f);
        o->mesh[3] = BASIN;
    } else {
        /* From below less than a two thousandth of anything comes through 1.94 times as many metres as one can see, which water_within takes for nothing (see water_left): there the rings end, as
           close to each other as before, and one large one goes on to the horizon. */
        const float end = s[CLEAR] * 1.94f + tall;
        o->fan[2] = SDL_min(o->fan[2], o->place[3] * 0.1f);
        if (in == 2 && end < o->place[3]) {
            const float grow = SDL_logf(o->place[3] / o->fan[2]) / (float)(ROWS - 1);
            o->fan[2] = SDL_min(o->fan[2], end * 0.5f);
            o->mesh[1] = SDL_clamp((uint32_t)SDL_ceilf(SDL_logf(end / o->fan[2]) / grow) + 1, 2, ROWS);
            o->place[3] = end;
        }
    }
    return true;
}

/* All water that the camera may see. */
static uint32_t looks_of(const Water *w, const Moment *m, const float *g, WaterLook *o) {
    uint32_t n = 0, basins = 0, inside = 0;
    bool sea = false, nearly = false;
    for (uint32_t k = 0; k < w->n; k++) {
        const float *s = w->at[k];
        const bool is = s[KIND] == SEA, runs = s[RUN] > 0;
        if (is ? sea : !runs && basins >= BASINS) continue;
        const uint32_t own = is ? 0 : runs ? (uint32_t)s[RUN] - 1 : basins++;
        sea |= is;
        const Waves *a = is ? &m->sea : &m->breeze;
        const int in = within(w, s, g + 48);
        if (!a->there) continue;
        if (!looked(w, a, s, g, &o[n])) { if (!in) continue; o[n].mesh[1] = 0; }
        if (in && !inside) { inside = n + 1; nearly = in == 1; }
        o[n].pool[0] = (float)own; o[n].pool[1] = is ? 1 : s[HEIGHT] / a->tall; o[n].pool[2] = SDL_max(s[HALF], s[HALF + 1]) * 2 / GRID; o[n].pool[3] = (float)(n + 1);
        if (is && m->basins.sea) {
            const Basins *b = &m->basins;
            o[n].mesh[3] |= WAKES | (b->moved && b->sea_stays ? 0 : WAKES_NEW);
            o[n].place[0] = b->sea_x; o[n].place[2] = b->sea_z; o[n].rect[0] = o[n].rect[1] = WINDOW; o[n].rect[2] = 1; o[n].rect[3] = 0;
            o[n].pool[0] = (float)(b->sea - 1); o[n].pool[2] = WINDOW * 2 / GRID;
        }
        if (runs) o[n].pool[2] = SDL_max(s[HALF] * 2 / RUN_ACROSS, s[HALF + 1] * 2 / RUN_ALONG);
        else if (!is && !m->basins.moved) o[n].breaks[2] = 0;
        n++;
    }
    if (n) o[0].mesh[3] |= inside << 8 | n << 16;
    if (nearly) for (uint32_t k = 0; k < n; k++) o[k].mesh[3] |= NEARLY;
    return n;
}


static void draw_fan(Water *w, SDL_GPUCommandBuffer *c, SDL_GPURenderPass *r, SDL_GPUGraphicsPipeline *how, const Moment *m, const WaterLook *look, const float *globals, size_t bytes) {
    const Waves *a = look->mesh[3] & BASIN ? &m->breeze : &m->sea;
    const Basins *b = &m->basins;
    /* Without a pool something else has to be in its place. */
    SDL_GPUTexture *pool = b->shown[b->now] ? b->shown[b->now] : a->tilt, *before = b->shown[b->now ^ 1] ? b->shown[b->now ^ 1] : a->tilt, *runs = w->runs ? w->runs : a->tilt;
    SDL_PushGPUVertexUniformData(c, 0, globals, (uint32_t)bytes); SDL_PushGPUVertexUniformData(c, 1, look, sizeof *look);
    SDL_PushGPUFragmentUniformData(c, 0, globals, (uint32_t)bytes); SDL_PushGPUFragmentUniformData(c, 1, look, sizeof *look);
    SDL_BindGPUGraphicsPipeline(r, how);
    SDL_BindGPUVertexSamplers(r, 0, (SDL_GPUTextureSamplerBinding[5]){ { a->lift[a->now], w->smooth }, { a->lift[a->now ^ 1], w->smooth }, { pool, w->still }, { before, w->still }, { runs, w->still } }, 5);
    if (how != w->tag) SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[4]){ { a->lift[a->now], w->smooth }, { a->tilt, w->smooth }, { pool, w->still }, { runs, w->still } }, 4);
    SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ w->fan, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    const uint32_t rows = look->mesh[1];
    if (rows) SDL_DrawGPUIndexedPrimitives(r, ACROSS * rows * 6, 1, (ROWS - rows) * ACROSS * 6, 0, 0);
}

bool water_moves(const WaterView *v, SDL_GPUTexture *of[3]) {
    if (!v || !v->since) return false;
    of[0] = v->wet; of[1] = v->far; of[2] = v->since;
    return true;
}

void water_tag(Water *w, SDL_GPUCommandBuffer *c, SDL_GPURenderPass *r, bool live, const float *globals, size_t bytes) {
    const Moment *m = &w->moments[live];
    WaterLook looks[MOST];
    const uint32_t n = looks_of(w, m, globals, looks);
    for (uint32_t k = 0; k < n; k++) draw_fan(w, c, r, w->tag, m, &looks[k], globals, bytes);
}

SDL_GPUTexture *water_draw(Water *w, SDL_GPUCommandBuffer *c, WaterView **of, const WaterFor *f) {
    const Moment *m = &w->moments[f->live];
    WaterLook looks[MOST];
    const uint32_t n = looks_of(w, m, f->globals, looks);
    if (!n) return f->near;
    WaterView *v = *of;
    if (v && (v->w != f->room_w || v->h != f->room_h)) { water_view_close(w, v); v = *of = NULL; }
    if (!v) {
        v = *of = SDL_calloc(1, sizeof *v);
        if (!v) { refuse("memory"); return NULL; }
        v->w = f->room_w; v->h = f->room_h;
        const SDL_GPUTextureUsageFlags to = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        v->wet = picture(w, DEPTH, v->w, v->h, 1, 1, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
        v->face = picture(w, HDR, v->w, v->h, 1, 1, to); v->far = picture(w, NUMBER, v->w, v->h, 1, 1, to); v->lit = picture(w, HDR, v->w, v->h, 1, 1, to);
        v->since = picture(w, HDR, v->w, v->h, 1, 1, to);
        v->mirror = picture(w, HDR, (v->w + 1) / 2, (v->h + 1) / 2, 1, 4, SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | to);
        if (!v->wet || !v->face || !v->far || !v->lit || !v->mirror || !v->since) { refuse("no memory for a picture of this size"); water_view_close(w, v); *of = NULL; return NULL; }
    }
    /* The depth is its own: what is under water stays known, both for the light and for finding out what is hidden. */
    SDL_GPUColorTargetInfo ct[3] = { { .texture = v->face, .load_op = SDL_GPU_LOADOP_CLEAR, .cycle = false }, { .texture = v->far, .load_op = SDL_GPU_LOADOP_CLEAR, .cycle = false }, { .texture = v->since, .load_op = SDL_GPU_LOADOP_CLEAR, .cycle = false } };
    SDL_GPUDepthStencilTargetInfo dt = { .texture = v->wet, .clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE, .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE, .cycle = false };
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(c, ct, 3, &dt);
    if (!r) { refuse("water"); return NULL; }
    const SDL_GPUViewport view = { 0, 0, (float)f->w, (float)f->h, 0, 1 };
    const SDL_Rect part = { 0, 0, (int)f->w, (int)f->h };
    SDL_SetGPUViewport(r, &view); SDL_SetGPUScissor(r, &part);
    SDL_BindGPUGraphicsPipeline(r, w->bed);
    SDL_BindGPUFragmentSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ f->near, f->clamp }, 1);
    SDL_DrawGPUPrimitives(r, 3, 1, 0, 0);
    for (uint32_t k = 0; k < n && !without('f'); k++) draw_fan(w, c, r, looks[0].mesh[3] & NEARLY ? w->glass : w->face, m, &looks[k], f->globals, f->bytes);
    SDL_EndGPURenderPass(r);

    const bool rays = f->scene[0] && !without('m');
    if (rays) for (uint32_t k = 0; k < n; k++) looks[k].mesh[3] |= RAYS;
    if (rays) {
        SDL_PushGPUComputeUniformData(c, 0, f->globals, (uint32_t)f->bytes); SDL_PushGPUComputeUniformData(c, 1, looks, n * (uint32_t)sizeof *looks);
        SDL_GPUComputePass *p = computing(c, w->mirror, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = v->mirror, .cycle = false }, 1, NULL, NULL);
        if (!p) return NULL;
        SDL_GPUTexture *any = m->sea.tilt ? m->sea.tilt : m->breeze.tilt;
        SDL_BindGPUComputeStorageBuffers(p, 0, f->scene, 5);
        SDL_BindGPUComputeSamplers(p, 0, (SDL_GPUTextureSamplerBinding[8]){ { f->near, f->clamp }, { v->face, f->clamp }, { v->far, f->clamp }, { f->base, f->clamp }, { f->soft, f->clamp }, { f->far, f->clamp }, { v->since, f->clamp }, { w->runs ? w->runs : any, w->still } }, 8);
        SDL_DispatchGPUCompute(p, ((f->w + 1) / 2 + 7) / 8, ((f->h + 1) / 2 + 7) / 8, 1);
        SDL_EndGPUComputePass(p);
        SDL_GenerateMipmapsForGPUTexture(c, v->mirror);
    }

    if (without('l')) return v->wet;
    SDL_GPUTexture *some = m->sea.tilt ? m->sea.tilt : m->breeze.tilt, *sea = some, *breeze = m->breeze.tilt ? m->breeze.tilt : some, *pool = m->basins.shown[m->basins.now] ? m->basins.shown[m->basins.now] : some;
    /* With the eye in the water and the sun in the sky: the light between, in a small picture. The place for it is made once somebody dives. */
    const bool between = looks[0].mesh[3] >> 8 & 255 && f->globals[71] > 0 && f->globals[69] > 0;
    if (between && !v->steps && !(v->steps = picture(w, HDR, (v->w + 3) / 4, (v->h + 3) / 4 + BEAM_ROWS, 4, 1, SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE))) { refuse("no memory for a picture of this size"); return NULL; }
    SDL_GPUTextureSamplerBinding maps[16] = { { *f->hdr, f->clamp }, { f->near, f->clamp }, { v->face, f->clamp }, { v->far, f->clamp }, { m->sky, f->clamp },
        { v->mirror, w->still }, { w->foam, f->wrap }, { f->sun, f->compare }, { sea, w->smooth }, { v->since, f->clamp }, { breeze, w->smooth }, { pool, w->still },
        { m->sea.lift[0] ? m->sea.lift[m->sea.now] : some, w->smooth }, { m->breeze.lift[0] ? m->breeze.lift[m->breeze.now] : some, w->smooth }, { w->runs ? w->runs : some, w->still }, { some, f->clamp } };
    if (between) {
        SDL_PushGPUComputeUniformData(c, 0, f->globals, (uint32_t)f->bytes); SDL_PushGPUComputeUniformData(c, 1, looks, n * (uint32_t)sizeof *looks);
        SDL_GPUComputePass *p = computing(c, w->steps, (SDL_GPUStorageTextureReadWriteBinding[4]){ { v->steps, 0, 0, true }, { v->steps, 0, 1 }, { v->steps, 0, 2 }, { v->steps, 0, 3 } }, 4, NULL, f->shadows);
        if (!p) return NULL;
        SDL_BindGPUComputeSamplers(p, 0, maps, 16);
        SDL_DispatchGPUCompute(p, ((v->w + 3) / 4 + 7) / 8, ((v->h + 3) / 4 + BEAM_ROWS + 7) / 8, 1);
        SDL_EndGPUComputePass(p);
        maps[15].texture = v->steps;
    }
    SDL_GPUColorTargetInfo to = { .texture = v->lit, .load_op = SDL_GPU_LOADOP_DONT_CARE, .cycle = false };
    if (!(r = SDL_BeginGPURenderPass(c, &to, 1, NULL))) { refuse("water"); return NULL; }
    SDL_SetGPUViewport(r, &view); SDL_SetGPUScissor(r, &part);
    SDL_PushGPUFragmentUniformData(c, 0, f->globals, (uint32_t)f->bytes); SDL_PushGPUFragmentUniformData(c, 1, looks, n * (uint32_t)sizeof *looks);
    SDL_PushGPUFragmentUniformData(c, 2, f->shows, 72 * 4);
    SDL_BindGPUGraphicsPipeline(r, w->lit);
    SDL_BindGPUFragmentStorageBuffers(r, 0, (SDL_GPUBuffer *[3]){ f->shadows, f->lamps, f->masks }, 3);
    SDL_BindGPUFragmentSamplers(r, 0, maps, 16);
    SDL_DrawGPUPrimitives(r, 3, 1, 0, 0);
    SDL_EndGPURenderPass(r);
    SDL_GPUTexture *dry = *f->hdr;
    *f->hdr = v->lit; v->lit = dry;
    return v->wet;
}
