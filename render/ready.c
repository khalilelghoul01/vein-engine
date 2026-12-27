/* The engine's programs for the graphics card get ready on threads of their own, from the moment the renderer opens. A new build of a program has to
   turn the text of the shaders into them once, which takes seconds; later starts take a fraction of one. Nobody waits for more than what is used:
   a picture for its own looks, a scene with swarms for those of the swarms. What nobody has asked for yet comes last. Part of gpu.c, which includes it.

   The lists of what there is stay where they are, in `pipelines`, `many_pipelines`, `film_open` and `many_open`. While `taking_down` is set
   they only write down what they want and where it goes; at any other time they make it at once. */

typedef struct {
    void **to;                                              /* where it goes, for a look or a kernel */
    bool (*open)(Gpu *g);                                   /* or a whole part of the engine, that makes its own */
    Look look;
    SDL_GPUComputePipelineCreateInfo kernel;                /* with an entry point it is a kernel */
} Making;

struct Ready {
    SDL_Mutex *lock;
    SDL_Condition *news;
    SDL_Thread *makers[MAKERS];
    Making *all; uint32_t n, room;
    uint32_t next[USES], end[USES];                         /* those of one use stand together */
    SDL_AtomicInt left[USES];
    char wrong[USES][200];                                  /* what the first one that could not be made was, and why */
    int wanted;                                             /* somebody waits for these, they go first */
    int taking_down;                                        /* the use whose list is being written, or -1 */
    bool text;                                              /* the first one is made: then the text is known, which all others need too */
    bool end_all, tabled;
    Many *many, *cards; Detail *detail; Flocks *flocks; Water *water; Dust *dust;  /* until somebody uses them */
};

/* Without a word to the outside: also for other threads. */
static bool make_one(Gpu *g, const Making *m) {
    SDL_ClearError();
    if (m->open) return m->open(g);
    return (*m->to = m->kernel.entrypoint ? (void *)SDL_CreateGPUComputePipeline(g->device, &m->kernel) : (void *)look_made(g, &m->look)) != NULL;
}

static bool take_down(struct Ready *r, const Making *m) {
    if (r->n == r->room) {
        Making *more = SDL_realloc(r->all, (r->room * 2 + 64) * sizeof *more);
        if (!more) return fail("memory");
        r->all = more; r->room = r->room * 2 + 64;
    }
    r->all[r->n++] = *m;
    r->end[r->taking_down] = r->n;
    SDL_AddAtomicInt(&r->left[r->taking_down], 1);
    return true;
}

static bool make(Gpu *g, SDL_GPUGraphicsPipeline **to, const Look *l) {
    if (g->ready && g->ready->taking_down >= 0) return take_down(g->ready, &(Making){ .to = (void **)to, .look = *l });
    return (*to = pipeline(g, l)) != NULL;
}
bool render_kernel(uint64_t handle, SDL_GPUComputePipeline **to, const SDL_GPUComputePipelineCreateInfo *how) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    if (g->ready && g->ready->taking_down >= 0) return take_down(g->ready, &(Making){ .to = (void **)to, .kernel = *how });
    return (*to = SDL_CreateGPUComputePipeline(g->device, how)) != NULL;
}

/* Makes the next one of `only`, or with -1 the next that is wanted most. False: there is none to be had now. The lock is held before and after. */
static bool make_next(Gpu *g, int only) {
    struct Ready *r = g->ready;
    int use = -1;
    if (r->end_all) return false;
    if (only >= 0 || r->wanted >= 0) { const int first = only >= 0 ? only : r->wanted; if (r->next[first] < r->end[first]) use = first; }
    for (int k = 0; use < 0 && only < 0 && k < USES; k++) if (r->next[k] < r->end[k]) use = k;
    /* The very first one brings the text with it. Until then the others would only read all of it as well. */
    if (use < 0 || (!r->text && r->next[FOR_PICTURE] > 0)) return false;
    if (!r->text) use = FOR_PICTURE;
    const uint32_t at = r->next[use]++;
    const Making m = r->all[at];
    SDL_UnlockMutex(r->lock);
    const bool ok = make_one(g, &m);
    char why[200] = "";
    if (!ok) SDL_snprintf(why, sizeof why, "%s: %s", m.open ? "setup" : m.kernel.entrypoint ? m.kernel.entrypoint : m.look.fs, SDL_GetError());
    SDL_LockMutex(r->lock);
    if (!ok && !r->wrong[use][0]) SDL_strlcpy(r->wrong[use], why, sizeof r->wrong[use]);
    r->text = true;
    SDL_AddAtomicInt(&r->left[use], -1);
    SDL_BroadcastCondition(r->news);
    return true;
}

static int SDLCALL making(void *user) {
    Gpu *g = user;
    struct Ready *r = g->ready;
    SDL_LockMutex(r->lock);
    for (;;) {
        /* What nobody waits for yet leaves the program itself more room. */
        render_hurry(r->next[FOR_PICTURE] < r->end[FOR_PICTURE] || r->wanted >= 0);
        if (make_next(g, -1)) continue;
        bool more = false;
        for (int k = 0; k < USES; k++) more = more || r->next[k] < r->end[k];
        if (!more || r->end_all) break;
        SDL_WaitCondition(r->news, r->lock);
    }
    SDL_UnlockMutex(r->lock);
    return 0;
}

/* Is all of it there? Waits for nothing. */
static bool is_ready(Gpu *g, int use) { return SDL_GetAtomicInt(&g->ready->left[use]) == 0; }

/* Waits until all for one use is there, and helps with it. */
static bool ready(Gpu *g, int use) {
    struct Ready *r = g->ready;
    if (!is_ready(g, use)) {
        SDL_LockMutex(r->lock);
        r->wanted = use;
        while (!is_ready(g, use)) if (!make_next(g, use)) SDL_WaitCondition(r->news, r->lock);
        r->wanted = -1;
        SDL_UnlockMutex(r->lock);
        SDL_ClearError();
    }
    if (!r->wrong[use][0]) return true;
    SDL_strlcpy(problem, r->wrong[use], sizeof problem);
    return false;
}

/* What a picture of what is loaded needs, before its commands begin. */
static bool ready_to_draw(Gpu *g) {
    struct Ready *r = g->ready;
    if (!ready(g, FOR_PICTURE) || (g->many && !ready(g, FOR_SWARMS)) || (many_folks(g->many) && !ready(g, FOR_FOLKS)) || (g->detail && !ready(g, FOR_DETAIL))
        || ((g->film.length > 0 || g->film.shutter > 0 || rich(g)) && !ready(g, FOR_LENS))) return false;
    if (!r->tabled && !(r->tabled = tables_draw(g))) return false;
    return true;
}
uint32_t render_ready(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    return is_ready(g, FOR_PICTURE) && (!g->many || is_ready(g, FOR_SWARMS)) && (!many_folks(g->many) || is_ready(g, FOR_FOLKS)) && (!g->detail || is_ready(g, FOR_DETAIL));
}

/* Whether models can be drawn in clusters without waiting for the shaders. */
uint32_t render_detail_ready(uint64_t handle) { return is_ready((Gpu *)(uintptr_t)handle, FOR_DETAIL); }

static bool flocks_ready(Gpu *g) { return (g->ready->flocks = flock_open(g->device, SHADERS, sizeof SHADERS - 1)) != NULL; }
static bool water_ready(Gpu *g) { return (g->ready->water = water_open(g->device, SHADERS, sizeof SHADERS - 1)) != NULL; }
static bool dust_ready(Gpu *g) { return (g->ready->dust = dust_open(g->device)) != NULL; }

static bool cards_ready(Gpu *g) { return many_cards_open(g->ready->cards); }

static bool ready_begin(Gpu *g) {
    struct Ready *r = g->ready = SDL_calloc(1, sizeof *r);
    if (!r || !(r->lock = SDL_CreateMutex()) || !(r->news = SDL_CreateCondition())) return fail("setup");
    r->wanted = -1;
    bool ok = true;
#define FOR(use, what) r->taking_down = use; r->next[use] = r->end[use] = r->n; ok = ok && (what)
    FOR(FOR_PICTURE, pipelines(g, false) && film_open(g));
    FOR(FOR_SWARMS, (r->many = many_open((uint64_t)(uintptr_t)g, g->device, SHADERS, sizeof SHADERS - 1)) != NULL && many_pipelines(g) && (r->cards = r->many) && take_down(r, &(Making){ .open = cards_ready }));
    FOR(FOR_DETAIL, (r->detail = detail_open((uint64_t)(uintptr_t)g, g->device, SHADERS, sizeof SHADERS - 1)) != NULL && pipelines(g, true));
    FOR(FOR_FLOCKS, take_down(r, &(Making){ .open = flocks_ready }));
    FOR(FOR_WATER, take_down(r, &(Making){ .open = water_ready }));
    FOR(FOR_DUST, take_down(r, &(Making){ .open = dust_ready }));
    FOR(FOR_FOLKS, folk_pipelines(g));
    FOR(FOR_LENS, film_more(g));
#undef FOR
    r->taking_down = -1;
    /* Without a single thread whoever waits makes them. */
    const int most = SDL_clamp(SDL_GetNumLogicalCPUCores() - 2, 1, MAKERS);
    for (int k = 0; ok && k < most; k++) r->makers[k] = SDL_CreateThread(making, "shaders", g);
    return ok || (*problem ? false : fail("setup"));
}

static void ready_close(Gpu *g) {
    struct Ready *r = g->ready;
    if (!r) return;
    if (r->lock) { SDL_LockMutex(r->lock); r->end_all = true; if (r->news) SDL_BroadcastCondition(r->news); SDL_UnlockMutex(r->lock); }
    for (int k = 0; k < MAKERS; k++) if (r->makers[k]) SDL_WaitThread(r->makers[k], NULL);
    many_close(r->many); detail_close(r->detail); flock_close(r->flocks); water_close(r->water); dust_close(r->dust);
    if (r->news) SDL_DestroyCondition(r->news);
    if (r->lock) SDL_DestroyMutex(r->lock);
    SDL_free(r->all); SDL_free(r);
    g->ready = NULL;
}
