/* Fog, mist, and the light in it. Part of gpu.c, which includes it; the shaders are in air.metal, what a fog says in air.blood.
   The space in front of the camera is a grid of cells: AIR_X columns, AIR_Y rows, and AIR_Z steps that get longer with the distance. */

enum { AIR_X = 96, AIR_Y = 60, AIR_Z = 56, AIR_NOISE = 64, MOST_FOGS = 16, FOG_NUMBERS = 32, AIR_SHOWS = 72, AIR_RAYS = 8, MOST_WAKES = 32, WAKE_NUMBERS = 12, MOST_SPECKS = 8000 };

/* As in air.metal. */
typedef struct {
    float last_clip[16], steps[4], last_steps[4], how[4], sun[4], sky[4];
    uint32_t size[4];
    float shows[AIR_SHOWS], dust[4];
    uint32_t more[4];
    float all[MOST_FOGS][FOG_NUMBERS], wakes[MOST_WAKES][WAKE_NUMBERS];
} AirAll;

/* For all views: what the frame says, and what is made once. */
typedef struct Air {
    SDL_GPUComputePipeline *fill, *noise;
    SDL_GPUGraphicsPipeline *sun, *smooth, *over, *dusty;
    SDL_GPUTexture *patches;
    bool there;                                             /* `patches` holds its pattern */
    float fogs[MOST_FOGS][FOG_NUMBERS], shows[AIR_SHOWS], wakes[MOST_WAKES][WAKE_NUMBERS], dust[4], far;
    uint32_t fogs_n, wakes_n, specks;
} Air;
/* For one view. */
typedef struct AirView {
    SDL_GPUTexture *cells[2], *sum, *sunny;                 /* now and in the last picture; see AirMaps */
    SDL_GPUTexture *rays, *rays_smooth; uint32_t w, h;
    uint32_t now, looks;                                    /* which of `cells`, and how many looks are in it, 0: none that counts */
    float clip[16], steps[4];                               /* of the last one */
    SDL_GPUTexture *front;                                  /* the depth of what it is in front of: somebody else's */
    AirAll all;
} AirView;

static void air_close(Gpu *g) {
    Air *a = g->air;
    drop(g, &g->hollow);
    if (!a) return;
    if (a->fill) SDL_ReleaseGPUComputePipeline(g->device, a->fill);
    if (a->noise) SDL_ReleaseGPUComputePipeline(g->device, a->noise);
    SDL_GPUGraphicsPipeline *p[] = { a->sun, a->smooth, a->over, a->dusty };
    for (int k = 0; k < 4; k++) if (p[k]) SDL_ReleaseGPUGraphicsPipeline(g->device, p[k]);
    drop(g, &a->patches);
    SDL_free(a);
    g->air = NULL;
}

static void air_view_close(Gpu *g, Own *o) {
    AirView *v = o->air;
    if (!v) return;
    for (int k = 0; k < 2; k++) drop(g, &v->cells[k]);
    drop(g, &v->sum); drop(g, &v->sunny); drop(g, &v->rays); drop(g, &v->rays_smooth);
    SDL_free(v);
    o->air = NULL;
}

static SDL_GPUTexture *air_cells(Gpu *g, SDL_GPUTextureFormat f, uint32_t x, uint32_t y, uint32_t z) {
    SDL_GPUTexture *t = SDL_CreateGPUTexture(g->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_3D, .format = f, .width = x, .height = y, .layer_count_or_depth = z,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE, .num_levels = 1 });
    if (!t) fail("no memory for the fog");
    return t;
}

/* What the next pictures hold: 32 numbers per fog, see AirOne, how much each lamp shows in the air, 12 numbers per wake, see AirWake, how far specks have
   drifted, their clock and how many there are, from 0 to 1, and how far the cells reach. */
uint32_t render_air_set(uint64_t handle, const float *fogs, size_t n, const float *shows, size_t shows_n, const float *wakes, size_t wakes_n, const float *dust, size_t dust_n, float reach) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    for (uint32_t k = 0; k < AIR_SHOWS; k++) g->shows[k] = k < shows_n ? shows[k] : 1;    /* water asks for them too, without any fog */
    if (!g->air) {
        if (!n) return 1;
        SDL_ClearError();
        Air *a = g->air = SDL_calloc(1, sizeof *a);
        if (!a) return fail("memory");
        bool ok = true;
        MAKE(a->sun, .vs = "vs_full", .fs = "fs_air_sun", .fs_uniforms = 2, .fs_buffers = 1, .fs_textures = 3, .no_depth = true, .color = PAIR16);
        MAKE(a->smooth, .vs = "vs_full", .fs = "fs_air_smooth", .fs_uniforms = 1, .fs_textures = 1, .no_depth = true, .color = PAIR16);
        MAKE(a->over, .vs = "vs_full", .fs = "fs_air", .fs_uniforms = 2, .fs_textures = 5, .no_depth = true, .color = HDR);
        MAKE(a->dusty, .vs = "vs_air_dust", .fs = "fs_air_dust", .vs_uniforms = 2, .vs_buffers = 3, .vs_textures = 3, .no_depth = true, .points = true, .color = HDR);
        ok = ok && (a->noise = computer(g, "cs_air_noise", 0, 0, 0, 1, 8, 8, 0)) && (a->fill = computer(g, "cs_air", 3, 6, 0, 3, 8, 8, 2))
            && (a->patches = air_cells(g, PLAIN, AIR_NOISE, AIR_NOISE, AIR_NOISE));
        if (!ok) { air_close(g); return 0; }
    }
    if (n % FOG_NUMBERS || n > MOST_FOGS * FOG_NUMBERS || wakes_n % WAKE_NUMBERS || wakes_n > MOST_WAKES * WAKE_NUMBERS || dust_n != 5 || !(reach > 0)) return fail("the fog's numbers do not fit together");
    Air *a = g->air;
    a->fogs_n = (uint32_t)(n / FOG_NUMBERS); a->far = reach;
    if (n) memcpy(a->fogs, fogs, n * 4);
    a->wakes_n = (uint32_t)(wakes_n / WAKE_NUMBERS);
    if (wakes_n) memcpy(a->wakes, wakes, wakes_n * 4);
    memcpy(a->dust, dust, sizeof a->dust);
    a->specks = (uint32_t)(SDL_clamp(dust[4], 0.0f, 1.0f) * MOST_SPECKS);
    for (uint32_t k = 0; k < AIR_SHOWS; k++) a->shows[k] = k < shows_n ? shows[k] : 1;
    return 1;
}

/* A number made of everything that is said about the air. */
static uint64_t air_number(const Gpu *g) {
    const Air *a = g->air;
    if (!a || !a->fogs_n) return 0;
    uint64_t n = mix(mix(mix(1, a->fogs, a->fogs_n * sizeof a->fogs[0]), a->shows, sizeof a->shows), &a->far, 4);
    n = mix(n, a->wakes, a->wakes_n * sizeof a->wakes[0]);
    return a->specks ? mix(mix(n, a->dust, sizeof a->dust), &a->specks, 4) : n;
}

/* The air of one look: fills the cells, and follows the sun's light through its shadows. After those, before `air_over`. `first`: of the looks that make one picture. `near_`: the depth of what it is in front of. */
static bool air_look(Frame *f, uint32_t w, uint32_t h, bool first, SDL_GPUTexture *near_) {
    Gpu *g = f->g;
    Air *a = g->air;
    Own *o = g->o;
    if (!a || !a->fogs_n || f->globals[51] == 0) { if (o->air) o->air->looks = 0; return true; }        /* a flat view has none */
    AirView *v = o->air;
    if (!v && !(v = o->air = SDL_calloc(1, sizeof *v))) return fail("memory");
    if (!v->sum) {
        for (int k = 0; k < 2; k++) if (!(v->cells[k] = air_cells(g, HDR, AIR_X, AIR_Y, AIR_Z))) return false;
        if (!(v->sunny = air_cells(g, HDR, AIR_X, AIR_Y, AIR_Z)) || !(v->sum = air_cells(g, HDR, AIR_X, AIR_Y, AIR_Z))) return false;
    }
    v->front = near_;
    const uint32_t hw = (w + 1) / 2, hh = (h + 1) / 2;
    if (!v->rays || !v->rays_smooth || v->w < hw || v->h < hh) {
        v->w = SDL_max(v->w, (o->t.w + 1) / 2); v->h = SDL_max(v->h, (o->t.h + 1) / 2);
        for (int k = 0; k < 2; k++) {
            SDL_GPUTexture **t = k ? &v->rays_smooth : &v->rays;
            drop(g, t);
            if (!(*t = texture(g, PAIR16, v->w, v->h, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false))) return fail("no memory for the fog");
        }
    }
    if (!a->there) {
        SDL_GPUComputePass *c = computing(f, a->noise, a->patches, NULL, NULL, true, NULL, 0);
        if (!c) return false;
        SDL_DispatchGPUCompute(c, AIR_NOISE / 8, AIR_NOISE / 8, AIR_NOISE);
        SDL_EndGPUComputePass(c);
        a->there = true;
    }
    if (first && !o->live) v->looks = 0;
    AirAll *all = &v->all;
    const float *q = f->globals;
    const Bounced *b = &lit(o)->b;
    memcpy(all->last_clip, v->clip, 64); memcpy(all->last_steps, v->steps, 16);
    const float near = 0.5f;                                 /* one over the metres where the steps begin to grow */
    all->steps[0] = near; all->steps[1] = 1 / SDL_logf(1 + a->far * near); all->steps[2] = o->live; all->steps[3] = 1 / a->far;
    for (int k = 0; k < 3; k++) {
        all->sun[k] = q[71] > 0 ? q[72 + k] * a->shows[0] : 0;
        all->sky[k] = 0.38f * q[56 + k] + 0.155f * q[60 + k] + 0.465f * q[64 + k];      /* the average of sky_color */
    }
    all->sun[3] = o->live ? AIR_RAYS : AIR_RAYS * 3;
    all->size[0] = AIR_X; all->size[1] = AIR_Y; all->size[2] = AIR_Z; all->size[3] = a->fogs_n;
    memcpy(all->shows, a->shows, sizeof all->shows); memcpy(all->all, a->fogs, sizeof all->all);
    memcpy(all->wakes, a->wakes, sizeof all->wakes); memcpy(all->dust, a->dust, sizeof all->dust);
    all->more[0] = a->wakes_n; all->more[1] = a->specks;

    Store *s = o->stores;
    SDL_GPUTexture *none = g->white;
    SDL_PushGPUComputeUniformData(f->c, 0, f->globals, GLOBALS);
    /* Every picture looks at another place in the cells, up to half a cell beyond their edges, all cells at the same one: so nothing crawls, and no edge of a cell shows. */
    for (int n = o->live ? 1 : 4; n > 0; n--) {
        const uint32_t turn = (o->live ? o->past.turns : v->looks) % 16 + 1;
        all->how[0] = v->looks == 0 ? 0 : o->live ? 0.9f : (float)v->looks / (float)(v->looks + 1);
        for (uint32_t k = 0; k < 2; k++) { const float x = spread(turn, 2 + k) * 2; all->how[1 + k] = 0.5f + (x < 0 ? SDL_sqrtf(1 + x) - 1 : 1 - SDL_sqrtf(1 - x)); }
        all->how[3] = spread(turn, 5) + 0.5f;
        v->now ^= 1;
        SDL_PushGPUComputeUniformData(f->c, 1, all, sizeof *all);
        SDL_GPUStorageTextureReadWriteBinding to[3] = { { .texture = v->cells[v->now], .cycle = true }, { .texture = v->sum, .cycle = true }, { .texture = v->sunny, .cycle = true } };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(f->c, to, 3, NULL, 0);
        if (!c) return fail("fog");
        SDL_BindGPUComputePipeline(c, a->fill);
        SDL_BindGPUComputeStorageBuffers(c, 0, (SDL_GPUBuffer *[3]){ s[LAMPS].buffer, s[SHADOWS].buffer, s[MASKS].buffer }, 3);
        SDL_BindGPUComputeSamplers(c, 0, (SDL_GPUTextureSamplerBinding[6]){ { near_, g->clamp }, { o->shadows->lamps, g->compare }, { b->far ? b->soft : none, g->clamp },
            { b->far ? b->far : none, g->clamp }, { a->patches, g->wrap }, { v->cells[v->now ^ 1], g->clamp } }, 6);
        SDL_DispatchGPUCompute(c, (AIR_X + 7) / 8, (AIR_Y + 7) / 8, 1);
        SDL_EndGPUComputePass(c);
        memcpy(all->last_clip, f->plain, 64); memcpy(all->last_steps, all->steps, 16);
        v->looks++;
    }
    memcpy(v->clip, f->plain, 64); memcpy(v->steps, all->steps, 16);
    if (!part(f, "air")) return false;

    if (((const uint32_t *)q)[78] == 0) return true;         /* the sun throws no shadows */
    push(f, f->globals);
    SDL_PushGPUFragmentUniformData(f->c, 1, all, sizeof *all);
    if (!WHOLE({ v->rays }, hw, hh, a->sun, IN({ near_, g->clamp }, { o->shadows->sun, g->compare }, { v->sunny, g->clamp }), .buffers = &s[SHADOWS].buffer, .buffers_n = 1) || !part(f, "air, the sun")) return false;
    push(f, f->globals);                                     /* a part that is measured starts anew without them */
    return WHOLE({ v->rays_smooth }, hw, hh, a->smooth, IN({ v->rays, g->clamp })) && part(f, "air, smooth");
}

/* In the pass that has just put the light into `hdr`: the air in front of it. */
static void air_over(Frame *f, SDL_GPURenderPass *r) {
    Gpu *g = f->g;
    const AirView *v = g->o->air;
    if (!v || !v->looks) return;
    SDL_PushGPUFragmentUniformData(f->c, 1, &v->all, sizeof v->all);
    SDL_BindGPUGraphicsPipeline(r, g->air->over);
    SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[5]){ { v->front, g->clamp }, { v->sum, g->clamp }, { v->sunny, g->clamp },
        { ((const uint32_t *)f->globals)[78] ? v->rays_smooth : g->white, g->clamp }, { f->sky ? f->sky : g->brdf, g->clamp } }, 5);
    SDL_DrawGPUPrimitives(r, 3, 1, 0, 0);
    if (!g->air->specks) return;
    const Store *s = g->o->stores;
    SDL_PushGPUVertexUniformData(f->c, 1, &v->all, sizeof v->all);
    SDL_BindGPUGraphicsPipeline(r, g->air->dusty);
    SDL_BindGPUVertexStorageBuffers(r, 0, (SDL_GPUBuffer *[3]){ s[LAMPS].buffer, s[SHADOWS].buffer, s[MASKS].buffer }, 3);
    SDL_BindGPUVertexSamplers(r, 0, (SDL_GPUTextureSamplerBinding[3]){ { v->front, g->clamp }, { g->o->shadows->sun, g->compare }, { g->o->shadows->lamps, g->compare } }, 3);
    SDL_DrawGPUPrimitives(r, g->air->specks, 1, 0, 0);
}

/* So many metres of the air can have shafts of the sun in them: there every shadow counts, also one that falls on nothing in view. */
static float air_deep(const Gpu *g) { return g->air && g->air->fogs_n ? g->air->far : 0; }

/* The same as a pass of its own, where the light is not the last thing that was drawn. */
static bool air_after(Frame *f, uint32_t w, uint32_t h) {
    const AirView *v = f->g->o->air;
    if (!v || !v->looks) return true;
    SDL_GPUColorTargetInfo ct = colour(f->g->o->t.hdr, NULL);
    ct.load_op = SDL_GPU_LOADOP_LOAD; ct.cycle = false;
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, &ct, 1, NULL);
    if (!r) return fail("fog");
    view(r, 0, 0, w, h);
    push(f, f->globals);
    air_over(f, r);
    SDL_EndGPURenderPass(r);
    return part(f, "air over the picture");
}

/* For what is drawn later still and asks `air_front` or `air_before` in air.metal: the numbers of the air, for uniforms, and its two sums. There is always something. */
typedef struct { const void *numbers; uint32_t bytes; SDL_GPUTexture *sum, *sunny; } AirGiven;
static AirGiven air_given(Gpu *g) {
    static const AirAll none;
    const AirView *v = g->o->air;
    if (v && v->looks) return (AirGiven){ &v->all, sizeof none, v->sum, v->sunny };
    if (!g->hollow) g->hollow = air_cells(g, HDR, 1, 1, 1);
    return (AirGiven){ &none, sizeof none, g->hollow, g->hollow };
}
/* Binds them for a fragment shader: the numbers at one place for uniforms, the sums from one texture on. */
static bool air_bind(Frame *f, SDL_GPURenderPass *r, uint32_t uniform, uint32_t texture) {
    const AirGiven a = air_given(f->g);
    if (!a.sum) return false;
    SDL_PushGPUFragmentUniformData(f->c, uniform, a.numbers, a.bytes);
    SDL_BindGPUFragmentSamplers(r, texture, (SDL_GPUTextureSamplerBinding[2]){ { a.sum, f->g->clamp }, { a.sunny, f->g->clamp } }, 2);
    return true;
}
