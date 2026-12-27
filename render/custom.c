/* Surfaces that people write themselves, in files `shaders/NAME.shader`. Part of gpu.c, which includes it.

   A shader is one version of such a file: a changed file is another shader. A look is a shader with values for its settings, in a small buffer of its own that also
   holds the time. A material may wear a look. Then `draws` takes pipelines from here in place of the usual ones and binds that buffer behind what the usual ones read.
   They are compiled one by one when something is first drawn with them, on a thread of their own. Until one is there, and when the file has a mistake, the usual one
   is taken. Only `draw`, whose pictures must repeat, waits. macOS keeps what was compiled, so the next start of the program finds it within a millisecond. */
#include <stdlib.h>
#include "custom.h"

static const char OWN_BEFORE[] = {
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
#embed "shaders.metal"
    , 0 };
static const char OWN_DETAILED[] = {
#embed "detail.metal"
    , 0 };
static const char OWN_SWARMS[] = {
#embed "many.metal"
    ,
#embed "many_leaves.metal"
    ,
#embed "flock.metal"
    , 0 };
static const char OWN_WORDS[] = {
#embed "custom_words.metal"
    , 0 };
static const char OWN_BEHIND[] = {
#embed "custom.metal"
    , 0 };
static const char OWN_DUST[] = {                             /* for particles, see dust.c */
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
static const char OWN_SPECKS[] = {
#embed "custom_dust.metal"
    , 0 };

enum { BENDS = 1, MOVES_ON = 2, SEEN_THROUGH = 4, HOLES = 8, BEHIND = 16, INSIDE = 32 };  /* what a file does, as in custom.blood: moves corners, uses the time, is see-through, has holes, looks at what is behind, lets light into it */
enum { AS_THING, AS_THROUGH, AS_MARK, AS_TAG, AS_SUN, AS_LAMP, AS_MOVE, AS_DUST, AS_ALL };
enum { AS_MEAN = AS_ALL * KINDS, MEAN_THREADS = 64 };         /* the last job: what it is like on the whole */
enum { WAITS, READY, WRONG };
enum { TRIES = 3 };
enum { OWN_NUMBERS = 32 * 4 };                               /* of one look, the first four for the time */

typedef struct {
    char *code; uint32_t flags;
    void *pipe[AS_ALL * KINDS];                              /* SDL_GPUGraphicsPipeline, set by the thread */
    void *mean;                                              /* SDL_GPUComputePipeline, set by the thread */
    bool asked[AS_ALL * KINDS + 1];
    SDL_AtomicInt state, jobs;                               /* `jobs`: still to be done for it, so it cannot go yet */
    char *wrong;                                             /* what the compiler says. Set before the state */
    bool gone;
} OwnShader;
typedef struct {
    uint32_t shader, n, version; float numbers[OWN_NUMBERS]; SDL_GPUBuffer *buffer; bool sent;
    /* On the whole: its colour on a black thing, on a white one, and its light. `meant`: of which version, or on its way while there is a fence. */
    float mean[9]; bool known, stiff; uint32_t meant, turn;                 /* `stiff`: neither its holes nor its bulges follow the time */
    SDL_GPUBuffer *means; SDL_GPUTransferBuffer *back; SDL_GPUFence *fence;
} Worn;
typedef struct { OwnShader *s; uint32_t slot; } OwnJob;
struct Custom {
    List shaders, looks;                                     /* of OwnShader *, and of Worn * */
    float time;
    SDL_Thread *thread; SDL_Semaphore *work; SDL_Mutex *lock;
    OwnJob *jobs; uint32_t jobs_n, jobs_room;
    SDL_AtomicInt end, made;                                 /* `made`: how many were finished, well or not */
    SDL_GPUTransferBuffer *upload; uint32_t upload_size;
    uint32_t *worn, worn_n, worn_room, turn;                  /* which things wear a look: their place among all, and the look */
};

static OwnShader *own_shader(Gpu *g, uint32_t id) { OwnShader **s = g->custom ? list_at(&g->custom->shaders, id) : NULL; return s && *s && !(*s)->gone ? *s : NULL; }
static Worn *worn_at(Gpu *g, uint32_t id) { Worn **w = g->custom ? list_at(&g->custom->looks, id) : NULL; return w ? *w : NULL; }

/* The look of a material, or 0. */
static uint32_t custom_of(Gpu *g, uint32_t material) {
    if (!g->custom) return 0;
    const Material *m = list_at(&g->materials, material);
    return m && m->used ? m->look : 0;
}

/* ---- making them ---- */

/* Only what this way of being drawn needs is in the source: everything would take five times as long. */
static char *custom_source(const OwnShader *s, uint32_t as, uint32_t kind) {
    const bool detail = kind & DETAIL && !(kind & MANY), many = kind & MANY;
    char *all = NULL;
    if (as == AS_DUST) { SDL_asprintf(&all, "%s%s%s%s", OWN_DUST, OWN_WORDS, s->code, OWN_SPECKS); return all; }
    SDL_asprintf(&all, "%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s", as == AS_ALL ? "#define OWN_MEAN\n" : "", as == AS_THING && s->flags & INSIDE ? "#define OWN_INSIDE\n" : "", as == AS_MOVE ? "#define OWN_MOVES\n" : "", as == AS_THROUGH ? "#define OWN_THROUGH\n" : "#define SURFACE_ONLY\n", as == AS_THROUGH && s->flags & BEHIND ? "#define OWN_BEHIND\n" : "", s->flags & BENDS ? "#define OWN_BENDS\n" : "", s->flags & HOLES ? "#define OWN_HOLES\n" : "",
        detail ? "#define OWN_DETAIL\n" : "", many ? "#define OWN_MANY\n" : "", OWN_BEFORE, detail || many ? OWN_DETAILED : "", many ? OWN_SWARMS : "", OWN_WORDS, s->code, OWN_BEHIND);
    return all;
}

/* `text`: it is the text that is wrong, so another try would say the same. */
static SDL_GPUGraphicsPipeline *custom_make(Gpu *g, const OwnShader *s, uint32_t slot, char **wrong, bool *text) {
    const uint32_t as = slot / KINDS, k = slot % KINDS;
    const bool many = k & MANY, detail = !many && k & DETAIL, cut = k & CUT, holes = s->flags & HOLES;
    const SDL_GPUCompareOp LESS = SDL_GPU_COMPAREOP_LESS, SAME = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    char *code = custom_source(s, as, k);
    if (!code) return NULL;
    char *said = custom_wrong(code);
    if (said) { *wrong = SDL_strdup(said); *text = true; free(said); SDL_free(code); return NULL; }
    if (as == AS_DUST) { SDL_GPUGraphicsPipeline *made = dust_own(g->device, code); if (!made) *wrong = SDL_strdup(SDL_GetError()); SDL_free(code); return made; }
    Look l = { .code = code, .vs = "vs_own_thin", .vs_uniforms = 1, .vs_buffers = many ? MANY_SLOT + MANY_BUFFERS : detail ? DETAIL_SLOT + DETAIL_BUFFERS + 1 : 4, .mesh = !detail && !many,
        .cull = k & TWO_SIDED || s->flags & HOLES ? 0 : k & MIRRORED && !many ? 2 : 1, .compare = LESS, .depth_write = true };
    /* As the usual ones in `pipelines` and `many_pipelines`, with one more buffer. */
    if (as == AS_THING) {
        l.vs = "vs_own"; l.fs = cut ? "fs_own_cut" : "fs_own"; l.fs_uniforms = 2; l.fs_buffers = s->flags & INSIDE ? 4 : 1; l.fs_textures = s->flags & INSIDE ? 6 : 4;
        l.color = HDR; l.more[0] = PLAIN; l.more[1] = WHAT; l.more[2] = SPILL;
    } else if (as == AS_THROUGH) {
        l.vs = "vs_own"; l.fs = "fs_own_through"; l.fs_uniforms = 3; l.fs_buffers = 4; l.fs_textures = s->flags & BEHIND ? 15 : 13; l.blend = l.counted = true; l.color = HDR; l.compare = SAME; l.depth_write = false;
    } else if (as == AS_MARK) {
        l.fs = cut ? "fs_mark_cut" : "fs_mark"; l.fs_uniforms = 2; l.fs_textures = 2; l.many = true; l.color = LDR; l.more[0] = LDR; l.no_depth = true; l.max_blend = true; l.depth_write = false; l.compare = 0;
    } else if (as == AS_TAG) {
        l.fs = cut ? "fs_tag_cut" : "fs_tag"; l.fs_uniforms = l.fs_textures = cut; l.color = WHAT;
    } else if (as == AS_MOVE) {
        l.vs = "vs_own_moves"; l.fs = "fs_own_moves"; l.fs_uniforms = 2; l.fs_buffers = l.fs_textures = 1; l.color = HDR; l.no_depth = true; l.depth_write = false; l.compare = 0;
    } else {
        l.vs = holes ? "vs_own_holes" : many ? "vs_own_shade" : "vs_own_thin"; l.fs = holes ? "fs_own_depth" : cut ? "fs_depth_cut" : "fs_depth";
        l.fs_uniforms = l.fs_textures = !holes && cut; l.fs_buffers = holes; l.bias = 1; l.slope = 1.2f; l.clamp = as == AS_SUN; l.cull = many ? 1 : 0;
    }
    SDL_ClearError();
    SDL_GPUGraphicsPipeline *made = pipeline(g, &l);
    if (!made) *wrong = SDL_strdup(SDL_GetError());
    SDL_free(code);
    return made;
}

/* What it is like on the whole. When a file uses something that only a picture has, it cannot be made: then the thing's own colour stays. */
static void custom_mean_make(Gpu *g, OwnShader *s) {
    char *code = custom_source(s, AS_ALL, 0), *said = code ? custom_wrong(code) : NULL;
    if (code && !said) SDL_SetAtomicPointer(&s->mean, SDL_CreateGPUComputePipeline(g->device, &(SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)code, .code_size = SDL_strlen(code), .entrypoint = "cs_own_mean",
        .format = SDL_GPU_SHADERFORMAT_MSL, .num_uniform_buffers = 1, .num_readwrite_storage_buffers = 1, .threadcount_x = MEAN_THREADS, .threadcount_y = 1, .threadcount_z = 1 }));
    free(said); SDL_free(code);
}

/* The first one of a shader says whether the file is right. What goes wrong with another one is a fault of the engine; the usual surface is drawn. */
static void custom_do(Gpu *g, OwnShader *s, uint32_t slot) {
    char *wrong = NULL;
    if (slot == AS_MEAN) { if (SDL_GetAtomicInt(&s->state) == READY) custom_mean_make(g, s); SDL_AddAtomicInt(&g->custom->made, 1); return; }
    SDL_GPUGraphicsPipeline *made = NULL;
    bool text = false;
    /* The compiler is another program: with the disk or the memory full it goes away for a moment, and nobody would ask for this one again. */
    for (int k = 0; k < TRIES && !made && !text && SDL_GetAtomicInt(&s->state) != WRONG && !SDL_GetAtomicInt(&g->custom->end); k++) {
        if (k) { SDL_free(wrong); wrong = NULL; SDL_Delay(300); }
        made = custom_make(g, s, slot, &wrong, &text);
    }
    if (made) SDL_SetAtomicPointer(&s->pipe[slot], made);
    if (SDL_GetAtomicInt(&s->state) == WAITS) {
        if (!made) { s->wrong = wrong ? wrong : SDL_strdup("it cannot be compiled"); wrong = NULL; }
        SDL_SetAtomicInt(&s->state, made ? READY : WRONG);
    } else if (wrong) SDL_Log("a shader cannot be drawn in one way (%u): %s", slot, wrong);
    SDL_free(wrong);
    SDL_AddAtomicInt(&g->custom->made, 1);
}

static int SDLCALL custom_works(void *user) {
    Gpu *g = user;
    Custom *c = g->custom;
    for (;;) {
        SDL_WaitSemaphore(c->work);
        if (SDL_GetAtomicInt(&c->end)) return 0;
        SDL_LockMutex(c->lock);
        const OwnJob j = c->jobs[0];
        memmove(c->jobs, c->jobs + 1, --c->jobs_n * sizeof *c->jobs);
        SDL_UnlockMutex(c->lock);
        custom_do(g, j.s, j.slot);
        SDL_AddAtomicInt(&j.s->jobs, -1);
    }
}

static void custom_ask(Gpu *g, OwnShader *s, uint32_t slot) {
    Custom *c = g->custom;
    if (s->asked[slot]) return;
    if (!c->thread && !(c->thread = SDL_CreateThread(custom_works, "shaders", g))) return;
    SDL_LockMutex(c->lock);
    if (c->jobs_n == c->jobs_room) {
        OwnJob *more = SDL_realloc(c->jobs, (c->jobs_room * 2 + 16) * sizeof *more);
        if (more) { c->jobs = more; c->jobs_room = c->jobs_room * 2 + 16; }
    }
    const bool ok = c->jobs_n < c->jobs_room;
    if (ok) { c->jobs[c->jobs_n++] = (OwnJob){ s, slot }; SDL_AddAtomicInt(&s->jobs, 1); s->asked[slot] = true; }
    SDL_UnlockMutex(c->lock);
    if (ok) SDL_SignalSemaphore(c->work);
}

/* Until everything that was asked for so far is compiled. A window shows the usual surface meanwhile, a film would keep it for good. */
static void custom_wait(Gpu *g) {
    for (uint32_t k = 1; g->custom && k <= g->custom->shaders.count; k++) {
        OwnShader **s = list_at(&g->custom->shaders, k);
        while (*s && SDL_GetAtomicInt(&(*s)->jobs) > 0) SDL_Delay(1);
    }
}

/* What the compiler has against a shader, without a window or anything drawn. Returns how long that is, 0 when it is fine. */
uint32_t render_custom_check(const uint8_t *code, size_t n, uint32_t flags, uint8_t *out, size_t outn) {
    OwnShader s = { .code = SDL_malloc(n + 1), .flags = flags };
    if (!s.code) return 0;
    memcpy(s.code, code, n);
    s.code[n] = 0;
    char *all = custom_source(&s, flags & SEEN_THROUGH ? AS_THROUGH : AS_THING, 0), *said = all ? custom_wrong(all) : NULL;
    const uint32_t size = said ? (uint32_t)SDL_min(strlen(said), outn) : 0;
    if (size) memcpy(out, said, size);
    free(said); SDL_free(all); SDL_free(s.code);
    return size;
}

/* `code`: the settings and the person's functions, as custom.blood writes them. It begins to be compiled at once. 0 when there is no memory. */
uint32_t render_custom_shader(uint64_t handle, const uint8_t *code, size_t n, uint32_t flags) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->custom) {
        Custom *c = SDL_calloc(1, sizeof *c);
        if (!c || !(c->work = SDL_CreateSemaphore(0)) || !(c->lock = SDL_CreateMutex())) return fail("shaders");
        c->shaders.size = sizeof(OwnShader *); c->looks.size = sizeof(Worn *);
        g->custom = c;
    }
    OwnShader *s = SDL_calloc(1, sizeof *s);
    if (!s || !(s->code = SDL_malloc(n + 1))) { SDL_free(s); return fail("memory"); }
    memcpy(s->code, code, n);
    s->code[n] = 0; s->flags = flags;
    const uint32_t id = list_add(&g->custom->shaders, &s);
    if (!id) return fail("memory");
    custom_ask(g, s, (flags & SEEN_THROUGH ? AS_THROUGH : AS_THING) * KINDS);
    return id;
}

/* 0: still being compiled, 1: ready, 2: the file has a mistake, and `out` gets what the compiler says. `size` gets how long that is. */
uint32_t render_custom_state(uint64_t handle, uint32_t id, uint32_t wait, uint32_t *size, size_t sizen, uint8_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    OwnShader *s = own_shader(g, id);
    if (!s || !sizen) return WRONG;
    while (wait && SDL_GetAtomicInt(&s->state) == WAITS) SDL_Delay(1);
    const uint32_t state = (uint32_t)SDL_GetAtomicInt(&s->state);
    size[0] = state == WRONG ? (uint32_t)SDL_strlen(s->wrong) : 0;
    if (size[0]) memcpy(out, s->wrong, SDL_min(outn, size[0]));
    return state;
}

/* `numbers`: four for each setting. With `id` that look gets other numbers, else it is a new one. */
uint32_t render_custom_look(uint64_t handle, uint32_t id, uint32_t shader, const float *numbers, size_t n) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!own_shader(g, shader) || n > OWN_NUMBERS - 4) return fail("shader");
    Worn *w = worn_at(g, id);
    if (!w) {
        if (!(w = SDL_calloc(1, sizeof *w)) || !(w->buffer = SDL_CreateGPUBuffer(g->device, &(SDL_GPUBufferCreateInfo){ .usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, .size = sizeof w->numbers })))
            { SDL_free(w); return fail("graphics memory"); }
        if (!(id = list_add(&g->custom->looks, &w))) return fail("memory");
    }
    w->shader = shader; w->n = (uint32_t)n + 4; w->sent = false; w->version++;
    memcpy(w->numbers + 4, numbers, n * 4);
    return id;
}

/* A copy of a material that wears a look. Its pictures still belong to the first one. */
uint32_t render_custom_material(uint64_t handle, uint32_t material, uint32_t look) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    const Material *m = list_at(&g->materials, material);
    if (!m || !m->used || !worn_at(g, look)) return fail("material");
    Material own = *m;
    own.look = look;
    const uint32_t id = list_add(&g->materials, &own);
    shadows_old(g);
    return id ? id : fail("memory");
}

/* `what`: 0 a shader, 1 a look. */
void render_custom_free(uint64_t handle, uint32_t what, uint32_t id) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    if (what == 0) { OwnShader *s = own_shader(g, id); if (s) s->gone = true; return; }
    Worn *w = worn_at(g, id);
    if (!w) return;
    SDL_ReleaseGPUBuffer(g->device, w->buffer);
    if (w->fence) SDL_ReleaseGPUFence(g->device, w->fence);
    if (w->means) SDL_ReleaseGPUBuffer(g->device, w->means);
    if (w->back) SDL_ReleaseGPUTransferBuffer(g->device, w->back);
    SDL_free(w);
    *(Worn **)list_at(&g->custom->looks, id) = NULL;
}

/* The time that looks get, for the next picture. */
void render_custom_time(uint64_t handle, float seconds) { Gpu *g = (Gpu *)(uintptr_t)handle; if (g->custom) g->custom->time = seconds; }
/* Another number whenever one was finished. */
uint32_t render_custom_made(uint64_t handle) { Gpu *g = (Gpu *)(uintptr_t)handle; return g->custom ? (uint32_t)SDL_GetAtomicInt(&g->custom->made) : 0; }

static void custom_drop(Gpu *g, OwnShader *s) {
    for (uint32_t k = 0; k < AS_ALL * KINDS; k++) if (s->pipe[k]) SDL_ReleaseGPUGraphicsPipeline(g->device, s->pipe[k]);
    if (s->mean) SDL_ReleaseGPUComputePipeline(g->device, s->mean);
    SDL_free(s->code); SDL_free(s->wrong); SDL_free(s);
}

static void custom_close(Gpu *g) {
    Custom *c = g->custom;
    if (!c) return;
    if (c->thread) { SDL_SetAtomicInt(&c->end, 1); SDL_SignalSemaphore(c->work); SDL_WaitThread(c->thread, NULL); }
    for (uint32_t k = 1; k <= c->looks.count; k++) render_custom_free((uint64_t)(uintptr_t)g, 1, k);
    for (uint32_t k = 1; k <= c->shaders.count; k++) { OwnShader **s = list_at(&c->shaders, k); if (*s) custom_drop(g, *s); }
    SDL_free(c->shaders.at); SDL_free(c->looks.at); SDL_free(c->jobs); SDL_free(c->worn);
    if (c->upload) SDL_ReleaseGPUTransferBuffer(g->device, c->upload);
    SDL_DestroySemaphore(c->work); SDL_DestroyMutex(c->lock);
    SDL_free(c);
    g->custom = NULL;
}

/* ---- drawing with them ---- */

/* Which way of being drawn a usual pipeline is. */
static uint32_t custom_slot(const Gpu *g, const SDL_GPUGraphicsPipeline *usual) {
    for (uint32_t k = 0; k < KINDS; k++) {
        if (g->thing[k] == usual) return AS_THING * KINDS + k;
        if (g->through[k] == usual) return AS_THROUGH * KINDS + k;
        if (g->marks[k] == usual) return AS_MARK * KINDS + k;
        if (g->tag[k] == usual) return AS_TAG * KINDS + k;
    }
    for (uint32_t k = 0; k < 4; k++) {
        if (g->shadow[k] == usual) return (AS_SUN + k / 2) * KINDS + k % 2;
        if (g->shadow_detail[k] == usual) return (AS_SUN + k / 2) * KINDS + DETAIL + k % 2;
    }
    for (uint32_t lamp = 0; lamp < 2; lamp++) for (uint32_t k = 0; k < KINDS - MANY; k++) if (g->shadow_many[lamp][k] == usual) return (AS_SUN + lamp) * KINDS + MANY + k;
    return UINT32_MAX;
}

/* What to draw a look with, or `usual` while there is nothing of its own. */
static SDL_GPUGraphicsPipeline *custom_pipeline(Gpu *g, uint32_t look, SDL_GPUGraphicsPipeline *usual) {
    const Worn *w = worn_at(g, look);
    OwnShader *s = w && w->sent && usual ? own_shader(g, w->shader) : NULL;
    const uint32_t slot = s ? custom_slot(g, usual) : UINT32_MAX, as = slot / KINDS, k = slot % KINDS;
    if (slot == UINT32_MAX || SDL_GetAtomicInt(&s->state) == WRONG) return usual;
    if (k & MANY && k % MANY >= DOT) return usual;           /* dots, discs, grass and leaves have surfaces of their own kind */
    if ((as == AS_MARK || as == AS_TAG) && !(s->flags & BENDS)) return usual;
    if (as >= AS_SUN && !(s->flags & (BENDS | HOLES))) return usual;
    SDL_GPUGraphicsPipeline *own = SDL_GetAtomicPointer(&s->pipe[slot]);
    if (own) return own;
    custom_ask(g, s, slot);
    if (g->o->live) return usual;
    while (SDL_GetAtomicInt(&s->jobs) > 0 && !(own = SDL_GetAtomicPointer(&s->pipe[slot]))) SDL_Delay(1);
    if (!own) own = SDL_GetAtomicPointer(&s->pipe[slot]);
    return own ? own : usual;
}

/* What draws particles with a look, and its numbers. NULL while there is nothing of its own. */
static SDL_GPUGraphicsPipeline *custom_dust(void *gpu, uint32_t look, SDL_GPUBuffer **numbers) {
    Gpu *g = gpu;
    const Worn *w = worn_at(g, look);
    OwnShader *s = w && w->sent ? own_shader(g, w->shader) : NULL;
    if (!s) return NULL;
    while (!g->o->live && SDL_GetAtomicInt(&s->state) == WAITS) SDL_Delay(1);
    if (SDL_GetAtomicInt(&s->state) != READY) return NULL;
    *numbers = w->buffer;
    SDL_GPUGraphicsPipeline *own = SDL_GetAtomicPointer(&s->pipe[AS_DUST * KINDS]);
    if (own) return own;
    custom_ask(g, s, AS_DUST * KINDS);
    while (!g->o->live && SDL_GetAtomicInt(&s->jobs) > 0 && !SDL_GetAtomicPointer(&s->pipe[AS_DUST * KINDS])) SDL_Delay(1);
    return SDL_GetAtomicPointer(&s->pipe[AS_DUST * KINDS]);
}
/* As `custom_number`, for the looks of particles. */
static uint64_t custom_dust_number(Gpu *g, uint64_t h) {
    uint32_t looks[DUST_OWNS];
    const uint32_t n = g->custom ? dust_looks(g->dust, looks) : 0;
    for (uint32_t k = 0; k < n; k++) { const Worn *w = worn_at(g, looks[k]); if (w) h = mix(h, (uint32_t[2]){ w->version, (uint32_t)SDL_GetAtomicInt(&g->custom->made) }, 8); }
    return h;
}

/* Binds the numbers of a look for the next draw, behind what the usual one reads. Swarms use every place: there they lie where the tags are, which swarms do not read. */
static void custom_bind(Gpu *g, uint32_t look, SDL_GPURenderPass *r, const Draw *d, bool through) {
    const Worn *w = worn_at(g, look);
    SDL_BindGPUVertexStorageBuffers(r, d->kind & MANY ? 2 : d->kind & DETAIL ? DETAIL_SLOT + DETAIL_BUFFERS : 3, &w->buffer, 1);
    SDL_BindGPUFragmentStorageBuffers(r, through ? 3 : 0, &w->buffer, 1);
    const OwnShader *s = own_shader(g, w->shader);
    if (!through && s->flags & INSIDE) {
        SDL_GPUBuffer *lamps[3] = { g->o->stores[SHADOWS].buffer, g->o->stores[LAMPS].buffer, g->o->stores[MASKS].buffer };
        SDL_BindGPUFragmentStorageBuffers(r, 1, lamps, 3);
        SDL_BindGPUFragmentSamplers(r, 4, (SDL_GPUTextureSamplerBinding[2]){ { g->o->shadows->sun, g->clamp }, { g->o->shadows->lamps, g->clamp } }, 2);
    }
    if (through && s->flags & BEHIND) SDL_BindGPUFragmentSamplers(r, 13, (SDL_GPUTextureSamplerBinding[2]){ { g->o->t.behind, g->clamp }, { g->o->t.small, g->clamp } }, 2);
}

/* Before the see-through things: a copy of the picture so far for those that bend it, and coarser ones for milky glass. */
enum { OWN_COARSE = 7 };
static bool custom_behind(Frame *f, uint32_t w, uint32_t h, SDL_GPUTexture *near, uint32_t first, uint32_t n) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    bool wanted = false;
    for (uint32_t k = first; g->custom && k < first + n && k < f->draws_n && !wanted; k++) {
        const Worn *l = worn_at(g, custom_of(g, f->draws[k].material));
        const OwnShader *s = l ? own_shader(g, l->shader) : NULL;
        wanted = s && s->flags & BEHIND;
    }
    if (!wanted) return true;
    if (!t->behind && !(t->behind = texture(g, HDR, t->w, t->h, OWN_COARSE, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, false))) return fail("no memory for a picture of this size");
    const bool quick = ((const Field *)(f->globals + GIVEN / 4))->share[1] > 0;
    if (!quick && (!target(g, &t->small, NUMBER, false) || !WHOLE({ t->small }, (w + 1) / 2, (h + 1) / 2, g->small, IN({ near, g->clamp })))) return false;
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(f->c);
    if (!p) return fail("glass");
    SDL_CopyGPUTextureToTexture(p, &(SDL_GPUTextureLocation){ .texture = t->hdr }, &(SDL_GPUTextureLocation){ .texture = t->behind }, w, h, 1, false);
    SDL_EndGPUCopyPass(p);
    SDL_GenerateMipmapsForGPUTexture(f->c, t->behind);
    return part(f, "behind glass");
}

/* ---- the light that they give to what is around them ---- */

/* Which things of the next picture wear one: their place among all things, in order, and the look. */
void render_custom_worn(uint64_t handle, const uint32_t *pairs, size_t n) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Custom *u = g->custom;
    if (!u) return;
    if (n > u->worn_room) {
        uint32_t *more = SDL_realloc(u->worn, n * 2 * 4);
        if (!more) { u->worn_n = 0; return; }
        u->worn = more; u->worn_room = (uint32_t)n * 2;
    }
    if (n) memcpy(u->worn, pairs, n * 4);
    u->worn_n = (uint32_t)n;
}

/* Measures it when its settings are new. Some pictures later it is there, or at once with `wait`, for `draw`. */
static void custom_mean(Gpu *g, Worn *w, bool wait) {
    OwnShader *s = own_shader(g, w->shader);
    if (!s || (w->meant == w->version && !w->fence)) return;
    while (wait && SDL_GetAtomicInt(&s->state) == WAITS) SDL_Delay(1);
    if (SDL_GetAtomicInt(&s->state) != READY) return;
    if (!s->asked[AS_MEAN]) custom_ask(g, s, AS_MEAN);
    while (wait && SDL_GetAtomicInt(&s->jobs) > 0) SDL_Delay(1);
    SDL_GPUComputePipeline *pipe = SDL_GetAtomicPointer(&s->mean);
    if (!pipe) return;
    const uint32_t size = MEAN_THREADS * 3 * 16;
    for (int k = 0; k < 2; k++) {
        if (w->fence) {
            if (wait) SDL_WaitForGPUFences(g->device, true, &w->fence, 1);
            else if (!SDL_QueryGPUFence(g->device, w->fence)) { SDL_AddAtomicInt(&g->custom->made, 1); return; }
            SDL_ReleaseGPUFence(g->device, w->fence);
            w->fence = NULL;
            const float *in = SDL_MapGPUTransferBuffer(g->device, w->back, false);
            if (!in) return;
            float now[9] = { 0 }, moves = 0;
            for (int t = 0; t < MEAN_THREADS * 3; t++) for (int c = 0; c < 3; c++) now[t % 3 * 3 + c] += in[t * 4 + c];
            for (int t = 0; t < MEAN_THREADS; t++) moves += in[t * 12 + 3];
            w->stiff = moves == 0;
            SDL_UnmapGPUTransferBuffer(g->device, w->back);
            /* A little more or less changes nothing that one sees, and would fill the probes anew. */
            bool other = !w->known;
            for (int c = 0; c < 9; c++) other |= SDL_fabsf(now[c] - w->mean[c]) > 0.03f * SDL_max(w->mean[c], 0.1f);
            if (other) memcpy(w->mean, now, sizeof now);
            w->known = true;
        }
        if (w->meant == w->version) return;
        if (!w->means) w->means = SDL_CreateGPUBuffer(g->device, &(SDL_GPUBufferCreateInfo){ .usage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, .size = size });
        if (!w->back) w->back = SDL_CreateGPUTransferBuffer(g->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = size });
        SDL_GPUCommandBuffer *c = w->means && w->back ? SDL_AcquireGPUCommandBuffer(g->device) : NULL;
        if (!c) return;
        float numbers[OWN_NUMBERS];
        memcpy(numbers, w->numbers, sizeof numbers);
        numbers[0] = numbers[1] = 4;                         /* always the same time, so that a picture can be repeated */
        SDL_PushGPUComputeUniformData(c, 0, numbers, sizeof numbers);
        SDL_GPUComputePass *p = SDL_BeginGPUComputePass(c, NULL, 0, &(SDL_GPUStorageBufferReadWriteBinding){ .buffer = w->means, .cycle = false }, 1);
        if (p) { SDL_BindGPUComputePipeline(p, pipe); SDL_DispatchGPUCompute(p, 1, 1, 1); SDL_EndGPUComputePass(p); }
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(c);
        if (copy) { SDL_DownloadFromGPUBuffer(copy, &(SDL_GPUBufferRegion){ w->means, 0, size }, &(SDL_GPUTransferBufferLocation){ w->back, 0 }); SDL_EndGPUCopyPass(copy); }
        w->fence = SDL_SubmitGPUCommandBufferAndAcquireFence(c);
        w->meant = w->version;
        SDL_AddAtomicInt(&g->custom->made, 1);               /* so that another picture comes, which takes it */
        if (!wait || !w->fence) return;
    }
}

static const Worn *custom_known(Gpu *g, uint32_t look) { const Worn *w = worn_at(g, look); return w && w->known ? w : NULL; }

/* Another number when a look that is worn has another light. */
static uint64_t custom_shine(Gpu *g, uint64_t h) {
    const Custom *u = g->custom;
    for (uint32_t k = 0; u && k + 1 < u->worn_n; k += 2) { const Worn *w = custom_known(g, u->worn[k + 1]); if (w) { h = mix(h, u->worn + k, 4); h = mix(h, w->mean, sizeof w->mean); } }
    return h;
}

/* A thing for the rays that carry light through the room: it gets the colour and the light of its look on the whole. `at`: how far the list was read, things come in order. */
static void custom_solid(Gpu *g, uint32_t item, uint32_t *at, Solid *o) {
    const Custom *u = g->custom;
    while (u && *at + 1 < u->worn_n && u->worn[*at] < item) *at += 2;
    const Worn *w = u && *at + 1 < u->worn_n && u->worn[*at] == item ? custom_known(g, u->worn[*at + 1]) : NULL;
    if (!w) return;
    float color[3], most = 0, bright = 0, light = 0;
    static const float SEEN[3] = { 0.2126f, 0.7152f, 0.0722f };
    for (int k = 0; k < 3; k++) {
        color[k] = w->mean[k] + (w->mean[3 + k] - w->mean[k]) * SDL_clamp(o->color[k], 0.0f, 1.0f);
        most = SDL_max(most, w->mean[6 + k]); bright += color[k] * SEEN[k]; light += w->mean[6 + k] * SEEN[k];
    }
    const OwnShader *s = own_shader(g, w->shader);
    if (most < 0.01f) { if (s && !(s->flags & SEEN_THROUGH)) memcpy(o->color, color, sizeof color); return; }
    /* A solid gives back light by its colour and shines by its colour times `glow`. This way the light is exact and it gives back as much as it should. From 6 on it would count as light without a thing. */
    o->glow = SDL_clamp(light / SDL_max(bright, 0.02f), SDL_min(most, 5.9f), 5.9f);
    for (int k = 0; k < 3; k++) o->color[k] = SDL_min(w->mean[6 + k] / o->glow, 1.0f);
}

/* Before a picture: looks that move get the time, and changed ones their numbers. */
static bool custom_begin(Gpu *g, SDL_GPUCommandBuffer *c) {
    Custom *u = g->custom;
    if (!u) return true;
    for (uint32_t k = 1; k <= u->shaders.count; k++) {       /* old ones go once nobody works for them */
        OwnShader **s = list_at(&u->shaders, k);
        if (*s && (*s)->gone && SDL_GetAtomicInt(&(*s)->jobs) == 0) { custom_drop(g, *s); *s = NULL; }
    }
    u->turn++;
    for (uint32_t k = 0; k + 1 < u->worn_n; k += 2) {
        Worn *w = worn_at(g, u->worn[k + 1]);
        if (w && w->turn != u->turn) { w->turn = u->turn; custom_mean(g, w, !g->o->live); }
    }
    /* Once more after the time has stopped, so that `custom_moves` sees that nothing moves. */
#define OWN_OLD(w, s) (!(w)->sent || ((s)->flags & MOVES_ON && ((w)->numbers[0] != u->time || (w)->numbers[1] != u->time)))
    uint32_t n = 0;
    for (uint32_t k = 1; k <= u->looks.count; k++) {
        const Worn *w = worn_at(g, k);
        const OwnShader *s = w ? own_shader(g, w->shader) : NULL;
        if (s && OWN_OLD(w, s)) n++;
    }
    if (!n) return true;
    if (!transfer(g, &u->upload, &u->upload_size, (uint64_t)n * OWN_NUMBERS * 4, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return false;
    char *at = SDL_MapGPUTransferBuffer(g->device, u->upload, true);
    if (!at) return fail("transfer memory");
    SDL_GPUCopyPass *p = render_sends(c);
    uint32_t off = 0;
    for (uint32_t k = 1; k <= u->looks.count; k++) {
        Worn *w = worn_at(g, k);
        const OwnShader *s = w ? own_shader(g, w->shader) : NULL;
        if (!s || !OWN_OLD(w, s)) continue;
        w->numbers[1] = w->sent ? w->numbers[0] : u->time;   /* the time of the picture before, for `movement` */
        w->numbers[0] = u->time;
        memcpy(at + off, w->numbers, w->n * 4);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ u->upload, off }, &(SDL_GPUBufferRegion){ w->buffer, 0, w->n * 4 }, false);
        off += OWN_NUMBERS * 4;
        w->sent = true;
    }
    render_sent(p);
    SDL_UnmapGPUTransferBuffer(g->device, u->upload);
    return true;
}

/* `movement` takes everything for stiff. What bends as time goes on draws here where it was one picture before, wherever it is what one sees. */
static bool custom_moves(Frame *f, uint32_t first, uint32_t n, const Settle *k, uint32_t iw, uint32_t ih) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    if (!g->custom || k->how[2] == 0 || k->how[0] > 0) return true;
    SDL_GPURenderPass *r = NULL;
    for (uint32_t i = first; i < first + n && i < f->draws_n; i++) {
        const Draw *d = &f->draws[i];
        const Worn *w = worn_at(g, custom_of(g, d->material));
        OwnShader *s = w && w->sent ? own_shader(g, w->shader) : NULL;
        Mesh *m = !s || d->kind & (MANY | DETAIL) || ~s->flags & (BENDS | MOVES_ON) || w->numbers[0] == w->numbers[1] ? NULL : mesh_at(g, d->mesh);
        if (!m || m->bent || d->copies == 0 || d->count == 0 || (uint64_t)d->first + d->count > m->index_count || (uint64_t)d->order + d->copies > f->order_n || SDL_GetAtomicInt(&s->state) == WRONG) continue;
        const uint32_t slot = AS_MOVE * KINDS + (d->kind & (TWO_SIDED | MIRRORED));
        SDL_GPUGraphicsPipeline *own = SDL_GetAtomicPointer(&s->pipe[slot]);
        if (!own) { custom_ask(g, s, slot); continue; }
        if (!r) {
            r = SDL_BeginGPURenderPass(f->c, &(SDL_GPUColorTargetInfo){ .texture = t->move, .load_op = SDL_GPU_LOADOP_LOAD }, 1, NULL);
            if (!r) return fail("movement");
            view(r, 0, 0, iw, ih);
            push(f, f->globals);
            SDL_PushGPUFragmentUniformData(f->c, 1, k, sizeof *k);
            bind_vertex_stores(f, r);
            SDL_BindGPUFragmentSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ in_front(g), g->clamp }, 1);
            SDL_BindGPUFragmentStorageBuffers(r, 0, &g->o->stores[MOVES].buffer, 1);
        }
        SDL_BindGPUGraphicsPipeline(r, own);
        SDL_BindGPUVertexStorageBuffers(r, 3, &w->buffer, 1);
        SDL_BindGPUVertexBuffers(r, 0, &(SDL_GPUBufferBinding){ m->vertices, 0 }, 1);
        SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ m->indices, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(r, d->count, d->copies, d->first, 0, d->order);
    }
    if (r) SDL_EndGPURenderPass(r);
    return true;
}

/* What draws show that they do not say themselves: the time where a look moves, its numbers, and which looks were finished. `h` when there is none.
   `shade`: only what changes a shadow. */
static uint64_t custom_number(Gpu *g, uint64_t h, const Draw *d, uint32_t n, bool shade) {
    if (!g->custom) return h;
    for (uint32_t k = 0; k < n; k++) {
        const Worn *w = worn_at(g, custom_of(g, d[k].material));
        OwnShader *s = w ? own_shader(g, w->shader) : NULL;
        if (!s || (shade && !(s->flags & (BENDS | HOLES)))) continue;
        h = mix(h, (uint32_t[2]){ w->version, (uint32_t)SDL_GetAtomicInt(&g->custom->made) }, 8);
        if (s->flags & MOVES_ON && !(shade && w->stiff && w->meant == w->version && !w->fence)) h = mix(h, &g->custom->time, 4);
    }
    return h;
}
