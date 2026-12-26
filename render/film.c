/* The finished picture: many looks put together into one with smooth edges, exposure, glow and the curve of the film. Part of gpu.c, which includes it.
   What the numbers mean is in film.blood, what the shaders do in film.metal. */

static bool film_open(Gpu *g) {
    FilmLooks *l = &g->films;
    bool ok = true;
#define FULL(slot, name, ...) ok = ok && make(g, &(slot), &(Look){ .vs = "vs_full", .fs = name, .no_depth = true, __VA_ARGS__ })
    FULL(l->settle, "fs_settle", .fs_uniforms = 2, .fs_textures = 6, .color = HDR, .more = { PLAIN });
    FULL(l->alone, "fs_alone", .fs_uniforms = 2, .fs_textures = 1, .color = HDR);
    FULL(l->plain, "fs_plain", .fs_uniforms = 2, .fs_textures = 1, .color = HDR);
    FULL(l->eye, "fs_eye", .fs_uniforms = 1, .fs_textures = 2, .color = NUMBER);
    FULL(l->down, "fs_down", .fs_uniforms = 1, .fs_textures = 3, .color = SPILL);
    FULL(l->up, "fs_up", .fs_uniforms = 1, .fs_textures = 1, .color = SPILL, .add = true);
    FULL(l->cube, "fs_cube", .fs_uniforms = 1, .color = HDR);
    FULL(l->finish, "fs_finish", .fs_uniforms = 2, .fs_textures = 8, .color = LDR);
    return ok;
}
static void film_close(Gpu *g) {
    FilmLooks *l = &g->films;
    for (SDL_GPUGraphicsPipeline **p = &l->settle; p <= &l->lens; p++) if (*p) SDL_ReleaseGPUGraphicsPipeline(g->device, *p);
}
static void film_drop(Gpu *g, FilmTargets *t) { for (SDL_GPUTexture **k = &t->memo[0]; k <= &t->cube; k++) drop(g, k); t->cube_there = t->crisp_there = false; }

/* How far away everything is that one sees, water too. */
static SDL_GPUTexture *seen_depth(Gpu *g) { return g->o->wet ? g->o->wet : g->o->t.near[g->o->t.now]; }

/* For the next picture that is begun. */
void render_film(uint64_t handle, const float *numbers, size_t n) {
    FilmGiven *a = &((Gpu *)(uintptr_t)handle)->film;
    SDL_zerop(a);
    if (n * 4 == sizeof *a) memcpy(a, numbers, sizeof *a);
    for (size_t k = 0; k < sizeof *a / 4; k++) if (!SDL_isinff(((float *)a)[k]) && !SDL_isnanf(((float *)a)[k])) continue; else ((float *)a)[k] = 0;
}

/* The picture in `hdr` in the size of the screen, with nothing of those before it. */
static bool alone(Frame *f, const Settle *k, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    if (!target(g, &t->settled[t->now], HDR, false)) return false;
    push(f, f->globals);
    SDL_PushGPUFragmentUniformData(f->c, 1, k, sizeof *k);
    return WHOLE({ t->settled[t->now] }, w, h, g->film.edges == EDGES_FAST ? g->films.alone : g->films.plain, IN({ t->hdr, g->clamp })) && part(f, "edges");
}

/* A picture of w by h that is made when it is first used. */
static bool room_for(Gpu *g, SDL_GPUTexture **t, SDL_GPUTextureFormat f, uint32_t w, uint32_t h) {
    if (!*t) *t = texture(g, f, w, h, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false);
    return *t || fail("no memory for a picture of this size");
}
/* A lens draws only what lies at one distance as a point, see film.metal. */
#define WIDEST 0.08f                                         /* the largest radius of a blurred point, in heights of the picture */
static bool has_lens(const Gpu *g) { return g->film.length > 0 && g->film.opening > 0 && g->film.sensor > 0; }
static float most_soft(uint32_t h) { return SDL_max(WIDEST * (float)h / 2, 4.0f); }
/* Tells the shaders about it, in the places `at` and, if there is one, the depth in `rows_at`. `part`: how far the focus gets with this picture. */
static void push_lens(Frame *f, uint32_t w, uint32_t h, uint32_t at, uint32_t rows_at, float part_, bool past) {
    Gpu *g = f->g;
    const FilmGiven *a = &g->film;
    const float N = a->opening, wide = SDL_clamp(2.8f / N - 0.7f, 0.0f, 1.0f);       /* wide open the blades are out of the way, and the opening is round */
    const float how[16] = { (float)w, (float)h, 1 / (float)w, 1 / (float)h,
        a->length * a->length / (2 * N) / a->sensor * (float)h / 2, a->length, most_soft(h), (float)(g->o->past.turns % 64),
        a->blades, 0.3f, wide, a->squeeze > 0 ? a->squeeze : 1, a->focus > 0 ? 1 / a->focus : -1, part_, !past, a->raw > 0 ? 0 : 0.6f * SDL_min(1.4f / N, 1.0f) };       /* not when it is compared with the truth, which has no tube */
    float rows[4];
    rows_of(f->globals, rows);
    SDL_PushGPUFragmentUniformData(f->c, at, how, sizeof how);
    if (rows_at) SDL_PushGPUFragmentUniformData(f->c, rows_at, rows, sizeof rows);
}
/* Where the focus is, before the pictures are put together. `brighter`: how much time went by, see film(). */
static bool focus_on(Frame *f, uint32_t w, uint32_t h, float brighter) {
    Gpu *g = f->g;
    FilmTargets *m = &g->o->t.film;
    if (!has_lens(g)) { m->crisp_there = false; return true; }
    bool ok = true;
    if (!g->films.focus) FULL(g->films.focus, "fs_focus", .fs_uniforms = 3, .fs_textures = 2, .color = NUMBER);
    const float part_ = brighter < 1 && g->film.pull > 0 ? 1 - SDL_powf(1 - brighter, 1.5f / g->film.pull) : 1;
    const bool past = m->focus[0] && m->focus[1] && part_ < 1;
    if (!ok || !room_for(g, &m->focus[0], NUMBER, 1, 1) || !room_for(g, &m->focus[1], NUMBER, 1, 1)) return false;
    SDL_GPUTexture *old = m->focus[0];
    m->focus[0] = m->focus[1]; m->focus[1] = old;            /* the newest one is always the first */
    push(f, f->globals);
    push_lens(f, w, h, 1, 2, part_, past);
    return WHOLE({ m->focus[0] }, 1, 1, g->films.focus, IN({ seen_depth(g), g->clamp }, { m->focus[1], g->clamp }));
}

/* Who tells how much of a pixel shows as it is in a file, see as_in_file in film.metal. */
static float file_from(const Gpu *g) { return !flat_as_file(g) ? 0 : g->film.edges == EDGES_BEST ? 2 : 1; }
static SDL_GPUTexture *file_in(const Gpu *g) { const Targets *t = &g->o->t; return file_from(g) == 2 ? t->film.memo[t->now] : g->white; }
static bool settle_once(Frame *f, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const uint32_t old = t->now ^ 1;
    if (has_lens(g)) return WHOLE({ t->settled[t->now], t->film.memo[t->now], t->film.crisp[t->now] }, w, h, g->films.settle_lens, IN({ t->hdr, g->clamp }, { seen_depth(g), g->clamp },
        { t->move ? t->move : g->white, g->clamp }, { t->settled[old], g->clamp }, { t->near[old], g->clamp }, { t->film.memo[old], g->clamp }, { t->film.crisp[old], g->clamp },
        { t->film.focus[0], g->clamp }));
    return WHOLE({ t->settled[t->now], t->film.memo[t->now] }, w, h, g->films.settle, IN({ t->hdr, g->clamp }, { seen_depth(g), g->clamp }, { t->move ? t->move : g->white, g->clamp },
        { t->settled[old], g->clamp }, { t->near[old], g->clamp }, { t->film.memo[old], g->clamp }));
}
/* Puts the picture in `hdr` to those before it. */
static bool settle(Frame *f, const Settle *k, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const uint32_t old = t->now ^ 1;
    if (g->film.edges != EDGES_BEST) return alone(f, k, w, h);
    for (int n = 0; n < 2; n++) if (!target(g, &t->settled[n], HDR, false) || !target(g, &t->film.memo[n], PLAIN, false)) return false;
    if (!target(g, &t->near[old], DEPTH, false)) return false;
    Settle how = *k;
    how.last_size[2] = file_from(g) > 0;                      /* who has the last place of the memo, see MEMO in film.metal */
    if (has_lens(g)) {
        bool ok = true;
        if (!g->films.settle_lens) FULL(g->films.settle_lens, "fs_settle_lens", .fs_uniforms = 4, .fs_textures = 8, .color = HDR, .more = { PLAIN, HDR });
        for (int n = 0; n < 2; n++) ok = ok && target(g, &t->film.crisp[n], HDR, false);
        if (!ok) return false;
        if (!t->film.crisp_there) how.how[2] = 0;            /* the lens is new: begin again */
        t->film.crisp_there = true;
    }
    push(f, f->globals);
    SDL_PushGPUFragmentUniformData(f->c, 1, &how, sizeof how);
    if (has_lens(g)) push_lens(f, w, h, 2, 3, 1, true);
    for (int n = TIMES(g, SETTLING); --n;) if (!settle_once(f, w, h)) return false;
    return settle_once(f, w, h) && part(f, "settling");
}

#define PACE SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT

/* What a lens makes of `light`: sharp at one distance, and softer the farther something is from there. When nothing is smeared after it, the finish does the last step: `last` is
   then the part of the light that is sharp. */
static bool through_lens(Frame *f, SDL_GPUTexture **light, SDL_GPUTexture **last, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    FilmTargets *m = &t->film;
    FilmLooks *l = &g->films;
    if (!has_lens(g)) return true;
    bool ok = true;
    const bool joins = m->open > 0 && t->move;                /* the smear wants the whole picture */
    if (!l->small) FULL(l->small, "fs_lens_small", .fs_uniforms = 3, .fs_textures = 4, .color = HDR, .more = { HDR });
    if (!l->reach) FULL(l->reach, "fs_lens_reach", .fs_uniforms = 1, .fs_textures = 2, .color = PACE);
    if (!l->wide) FULL(l->wide, "fs_lens_wide", .fs_uniforms = 1, .fs_textures = 1, .color = PACE);
    if (!l->blur) FULL(l->blur, "fs_lens_blur", .fs_uniforms = 1, .fs_textures = 3, .color = HDR, .more = { HDR });
    if (!l->fill) FULL(l->fill, "fs_lens_fill", .fs_uniforms = 1, .fs_textures = 4, .color = HDR, .more = { HDR });
    if (joins && !l->lens) FULL(l->lens, "fs_lens", .fs_uniforms = 1, .fs_textures = 3, .color = HDR);
    if (!ok) return false;
    const uint32_t hw = (w + 1) / 2, hh = (h + 1) / 2, most_w = (t->w + 1) / 2, most_h = (t->h + 1) / 2;
    const uint32_t tile = (uint32_t)most_soft(h) + 1, tw = (hw + tile - 1) / tile, th = (hh + tile - 1) / tile;
    if (!room_for(g, &m->small, HDR, most_w, most_h) || !room_for(g, &m->ahead, HDR, most_w, most_h)
        || !room_for(g, &m->reach, PACE, most_w / 5 + 1, most_h / 5 + 1) || !room_for(g, &m->wide, PACE, most_w / 5 + 1, most_h / 5 + 1)
        || (joins && !target(g, &m->drawn, HDR, false))) return false;
    for (int k = 0; k < 2; k++) if (!room_for(g, &m->far[k], HDR, most_w, most_h) || !room_for(g, &m->close[k], HDR, most_w, most_h)) return false;
    SDL_GPUTexture *near = seen_depth(g), *crisp = m->crisp[t->now];
    if (g->film.edges != EDGES_BEST) {                       /* one picture alone: its sharp part is worked out here */
        if (!l->crisp) FULL(l->crisp, "fs_crisp", .fs_uniforms = 3, .fs_textures = 3, .color = HDR);
        if (!ok || !target(g, &m->crisp[t->now], HDR, false)) return false;
        crisp = m->crisp[t->now];
        m->crisp_there = false;
        push(f, f->globals);
        push_lens(f, w, h, 1, 2, 1, true);
        if (!WHOLE({ crisp }, w, h, l->crisp, IN({ *light, g->clamp }, { near, g->clamp }, { m->focus[0], g->clamp }))) return false;
    }
    for (int n = TIMES(g, LENS); n--;) {
    push(f, f->globals);
    push_lens(f, w, h, 1, 2, 1, true);
    if (!WHOLE({ m->small, m->ahead }, hw, hh, l->small, IN({ *light, g->clamp }, { near, g->clamp }, { m->focus[0], g->clamp }, { crisp, g->clamp }))) return false;
    push_lens(f, w, h, 0, 0, 1, true);
    if (!WHOLE({ m->reach }, tw, th, l->reach, IN({ m->small, g->clamp }, { m->ahead, g->clamp })) || !WHOLE({ m->wide }, tw, th, l->wide, IN({ m->reach, g->clamp }))
        || !WHOLE({ m->far[0], m->close[0] }, hw, hh, l->blur, IN({ m->small, g->clamp }, { m->ahead, g->clamp }, { m->wide, g->clamp }))
        || !WHOLE({ m->far[1], m->close[1] }, hw, hh, l->fill, IN({ m->far[0], g->clamp }, { m->close[0], g->clamp }, { m->small, g->clamp }, { m->wide, g->clamp }))
        || (joins && !WHOLE({ m->drawn }, w, h, l->lens, IN({ crisp, g->clamp }, { m->far[1], g->clamp }, { m->close[1], g->clamp })))) return false;
    }
    if (joins) *light = m->drawn;
    else *last = crisp;
    return part(f, "lens");
}

/* Smears what moves while the shutter is open: `light` is the settled picture before and the smeared one after. Needs where everything was one picture before. */
#define TILE 16                                              /* the smallest side of a tile, in pixels */
static bool smear(Frame *f, SDL_GPUTexture **light, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    FilmTargets *m = &t->film;
    FilmLooks *l = &g->films;
    const float open = m->open;
    m->open = 0;
    if (open <= 0 || !t->move) return true;
    bool ok = true;
    if (!l->fastest) FULL(l->fastest, "fs_fastest", .fs_uniforms = 2, .fs_textures = 1, .color = PACE);
    if (!l->nearby) FULL(l->nearby, "fs_nearby", .fs_uniforms = 2, .fs_textures = 1, .color = PACE);
    if (!l->smear) FULL(l->smear, "fs_smear", .fs_uniforms = 2, .fs_textures = 3, .color = HDR);
    const uint32_t most_w = t->w / TILE + 1, most_h = t->h / TILE + 1, tile = SDL_max(h / 30, TILE), tw = (w + tile - 1) / tile, th = (h + tile - 1) / tile;
    if (!ok || !room_for(g, &m->fastest, PACE, most_w, most_h) || !room_for(g, &m->nearby, PACE, most_w, most_h) || !target(g, &m->smeared, HDR, false)) return false;
    push(f, f->globals);
    SDL_PushGPUFragmentUniformData(f->c, 1, (float[8]){ (float)w, (float)h, 1 / (float)w, 1 / (float)h, open / 2, (float)tile, (float)(g->o->past.turns % 64) }, 32);
    for (int n = TIMES(g, MOTION); n--;) if (!WHOLE({ m->fastest }, tw, th, l->fastest, IN({ t->move, g->clamp })) || !WHOLE({ m->nearby }, tw, th, l->nearby, IN({ m->fastest, g->clamp }))
        || !WHOLE({ m->smeared }, w, h, l->smear, IN({ *light, g->clamp }, { t->move, g->clamp }, { m->nearby, g->clamp }))) return false;
    *light = m->smeared;
    return part(f, "motion blur");
}

/* Light around bright things: halved again and again, then added up from small to big. Each picture twice as wide gives FADES as much of its light as the one before: a narrow bright part and a wide faint one, as in an eye and in a lens. */
#define FADES 0.55f
#define GLOW 0.08f
static bool spill(Frame *f, SDL_GPUTexture *light, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    uint32_t tw[STEPS + 1] = { t->w }, th[STEPS + 1] = { t->h }, vw[STEPS + 1] = { w }, vh[STEPS + 1] = { h };
    SDL_GPUTexture *all[STEPS + 1] = { light };
    for (int k = 0; k < STEPS; k++) {
        const uint32_t by = k ? 2 : 4;                       /* the first one is a quarter of the picture */
        tw[k + 1] = (tw[k] + by - 1) / by; th[k + 1] = (th[k] + by - 1) / by; vw[k + 1] = (vw[k] + by - 1) / by; vh[k + 1] = (vh[k] + by - 1) / by;
        if (!t->spill[k]) t->spill[k] = texture(g, SPILL, tw[k + 1], th[k + 1], 1, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false);
        if (!t->spill[k]) return fail("no memory for a picture of this size");
        all[k + 1] = t->spill[k];
    }
    for (int n = TIMES(g, GLOW_); n--;) for (int pass = 0; pass < 2 * STEPS - 1; pass++) {
        bool down = pass < STEPS;
        int from = down ? pass : 2 * STEPS - pass, to = down ? pass + 1 : from - 1;
        float per_x = (float)vw[from] / (float)vw[to] / (float)tw[from], per_y = (float)vh[from] / (float)vh[to] / (float)th[from];
        float step[8] = { per_x, per_y, 1.0f / (float)tw[from], 1.0f / (float)th[from],
            ((float)vw[from] - 0.5f) / (float)tw[from], ((float)vh[from] - 0.5f) / (float)th[from], pass == 0 ? SDL_max(g->film.exposure, 1e-4f) : 0, pass == 0 ? file_from(g) : to == 1 ? FADES * FADES / (1 + FADES) : FADES };
        SDL_PushGPUFragmentUniformData(f->c, 0, step, sizeof step);
        if (!WHOLE({ all[to] }, vw[to], vh[to], down ? g->films.down : g->films.up, IN({ all[from], g->clamp }, { t->eye[t->eye_now], g->clamp }, { file_in(g), g->clamp }), .add = !down)) return false;
    }
    return part(f, "glow");
}

/* How much of a day it is outside, from 0 to 1. The sky tells: an overcast day has 0.3, dusk 0.06, a night with a moon 0.02. A scene without a sky of its own gets
   one that is as bright as its sun. */
static float day_of(const float *globals) {
    const float *top = globals + 56, *horizon = globals + 60;
    const float light = (0.21f * (top[0] + horizon[0]) + 0.72f * (top[1] + horizon[1]) + 0.07f * (top[2] + horizon[2])) / 2, x = SDL_clamp((light - 0.06f) / 0.19f, 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}

/* How bright the picture is to be. `darker` and `brighter`: how far it goes there with this picture, from 0 to 1; both 1 for a picture that has no past. */
static bool look_around(Frame *f, SDL_GPUTexture *light, uint32_t w, uint32_t h, float darker, float brighter) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    bool past = darker < 1 && t->eye[0] && t->eye[1];
    for (int k = 0; k < 2; k++) if (!t->eye[k]) t->eye[k] = texture(g, NUMBER, 1, 1, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false);
    if (!t->eye[0] || !t->eye[1]) return fail("memory");
    const uint32_t was = t->eye_now;
    t->eye_now ^= 1;
    SDL_PushGPUFragmentUniformData(f->c, 0, (float[8]){ (float)w / (float)t->w, (float)h / (float)t->h, g->film.eye, day_of(f->came), darker, brighter, !past, g->film.bright }, 32);
    return WHOLE({ t->eye[t->eye_now] }, 1, 1, g->films.eye, IN({ light, g->clamp }, { past ? t->eye[was] : g->white, g->clamp })) && part(f, "eye");
}

/* From the settled light to the colours of the screen: exposure, glow, film curve, and what `on_top` made over it. Leaves the finished picture in `out`.
   `darker`, `brighter`: see look_around. `brighter` is worked out for half a second; the focus has to be there, to a twentieth, after `pull` seconds. */
static bool film(Frame *f, const Ranges *n, uint32_t w, uint32_t h, float darker, float brighter) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const bool marks = n->marks_n > 0 || flat_marked(g), over = n->handles_n > 0 || n->top_lines_n > 0;
    SDL_GPUTexture *light = t->settled[t->now], *crisp = NULL;
    if (!target(g, &t->out, LDR, false) || !through_lens(f, &light, &crisp, w, h) || !smear(f, &light, w, h) || !look_around(f, light, w, h, darker, brighter) || !spill(f, light, w, h)) return false;
    push(f, f->plain);
    uint32_t sw = (t->w + 3) / 4, sh = (t->h + 3) / 4, pw = (w + 3) / 4, ph = (h + 3) / 4;
    const FilmGiven *a = &g->film;
    const float look[4] = { 1, a->contrast, a->saturation, a->warmth };
    if (!room_for(g, &t->film.cube, HDR, 48 * 48, 48)) return false;
    if (!t->film.cube_there || memcmp(look, t->film.cube_for, sizeof look)) {
        SDL_PushGPUFragmentUniformData(f->c, 0, look, sizeof look);
        if (!WHOLE({ t->film.cube }, 48 * 48, 48, g->films.cube)) return false;
        memcpy(t->film.cube_for, look, sizeof look); t->film.cube_there = true;
        push(f, f->plain);
    }
    struct { uint32_t has[4]; float spill[4], glow[4], look[4], more[4]; } more = { { marks, over, g->film.raw > 0, marks || over || a->grain > 0 }, { (float)pw / (float)w / (float)sw, (float)ph / (float)h / (float)sh,
        ((float)pw - 0.5f) / (float)sw, ((float)ph - 0.5f) / (float)sh }, { GLOW * (1 + FADES) * a->shine, file_from(g) }, { a->exposure, a->contrast, a->saturation, a->warmth }, { a->corners, a->grain, (float)(g->o->past.turns % 64) } };
    SDL_PushGPUFragmentUniformData(f->c, 1, &more, sizeof more);
    if (crisp && !g->films.finish_lens) {
        bool ok = true;
        FULL(g->films.finish_lens, "fs_finish_lens", .fs_uniforms = 3, .fs_textures = 10, .color = LDR);
        if (!ok) return false;
    }
    if (crisp) push_lens(f, w, h, 2, 0, 1, true);
    #define FINISHED { marks ? t->mark : g->white, g->clamp }, { marks ? t->seen : g->white, g->clamp }, { over ? t->over : g->white, g->clamp }, \
        { t->spill[0], g->clamp }, { t->eye[t->eye_now], g->clamp }, { t->film.cube, g->clamp }, { file_in(g), g->clamp }
    for (int n = TIMES(g, FINISH); n--;) if (crisp ? !WHOLE({ t->out }, w, h, g->films.finish_lens, IN({ crisp, g->clamp }, FINISHED, { t->film.far[1], g->clamp }, { t->film.close[1], g->clamp }))
        : !WHOLE({ t->out }, w, h, g->films.finish, IN({ light, g->clamp }, FINISHED))) return false;
    return part(f, "finish");
}
