/* The finished picture: many looks put together into one with smooth edges, exposure, glow and the curve of the film. Part of gpu.c, which includes it.
   What the numbers mean is in film.blood, what the shaders do in film.metal. */

#define PACE SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT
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
    FULL(l->cube, "fs_cube", .fs_uniforms = 1, .fs_textures = 1, .color = HDR);
    FULL(l->finish, "fs_finish", .fs_uniforms = 2, .fs_textures = 8, .color = LDR);
    return ok;
}
/* What a lens and motion blur need. Made in the background too, so that nothing stops when a film cuts to its first lens. */
static bool film_more(Gpu *g) {
    FilmLooks *l = &g->films;
    bool ok = true;
    FULL(l->finish_smear, "fs_finish_smear", .fs_uniforms = 3, .fs_textures = 10, .color = LDR);
    FULL(l->finish_rich, "fs_finish_rich", .fs_uniforms = 3, .fs_textures = 10, .color = LDR);
    FULL(l->flare, "fs_flare", .fs_uniforms = 3, .fs_textures = 4, .color = SPILL);
    FULL(l->line[0], "fs_line_from", .fs_uniforms = 3, .fs_textures = 2, .color = PACE);
    FULL(l->line[1], "fs_line_piece", .fs_uniforms = 3, .fs_textures = 1, .color = PACE);
    FULL(l->line[2], "fs_line_long", .fs_uniforms = 3, .fs_textures = 2, .color = PACE);
    FULL(l->finish_lens, "fs_finish_lens", .fs_uniforms = 3, .fs_textures = 10, .color = LDR);
    FULL(l->focus, "fs_focus", .fs_uniforms = 3, .fs_textures = 2, .color = NUMBER);
    FULL(l->settle_lens, "fs_settle_lens", .fs_uniforms = 4, .fs_textures = 8, .color = HDR, .more = { PLAIN, HDR });
    FULL(l->small, "fs_lens_small", .fs_uniforms = 3, .fs_textures = 4, .color = HDR, .more = { HDR });
    FULL(l->reach, "fs_lens_reach", .fs_uniforms = 1, .fs_textures = 2, .color = PACE);
    FULL(l->reached, "fs_lens_reached", .fs_uniforms = 1, .fs_textures = 1, .color = PACE);
    FULL(l->hole, "fs_lens_hole", .fs_uniforms = 1, .fs_textures = 1, .color = HDR);
    FULL(l->wide, "fs_lens_wide", .fs_uniforms = 1, .fs_textures = 1, .color = PACE);
    FULL(l->blur, "fs_lens_blur", .fs_uniforms = 1, .fs_textures = 3, .color = HDR, .more = { HDR });
    FULL(l->fill, "fs_lens_fill", .fs_uniforms = 1, .fs_textures = 9, .color = HDR, .more = { HDR });
    FULL(l->lens, "fs_lens", .fs_uniforms = 1, .fs_textures = 3, .color = HDR);
    FULL(l->crisp, "fs_crisp", .fs_uniforms = 3, .fs_textures = 3, .color = HDR);
    FULL(l->fastest, "fs_fastest", .fs_uniforms = 1, .fs_textures = 1, .color = HDR);
    FULL(l->faster, "fs_faster", .fs_uniforms = 1, .fs_textures = 1, .color = HDR);
    FULL(l->nearby, "fs_nearby", .fs_uniforms = 1, .fs_textures = 1, .color = HDR);
    FULL(l->smear, "fs_smear", .fs_uniforms = 1, .fs_textures = 3, .color = HDR);
    return ok;
}
static void film_close(Gpu *g) {
    FilmLooks *l = &g->films;
    for (SDL_GPUGraphicsPipeline **p = &l->settle; p <= &l->lens; p++) if (*p) SDL_ReleaseGPUGraphicsPipeline(g->device, *p);
}
static void film_drop(Gpu *g, FilmTargets *t) {
    for (SDL_GPUTexture **k = &t->memo[0]; k <= &t->cube; k++) drop(g, k);
    t->cube_there = t->crisp_there = t->up_last = false;
    upscale_free(t->up);
    t->up = NULL; t->up_run = 0;
}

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
    const float part_ = brighter < 1 && g->film.pull > 0 ? 1 - SDL_powf(1 - brighter, 1.5f / g->film.pull) : 1;
    const bool past = m->focus[0] && m->focus[1] && part_ < 1;
    if (!room_for(g, &m->focus[0], NUMBER, 1, 1) || !room_for(g, &m->focus[1], NUMBER, 1, 1)) return false;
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
/* Upscaling, see upscale.m. Only for the window while things move: what stands still gets better with every picture, which fs_settle does without an end. A lens has to know
   what is sharp, and pixel games what shows as in a file: that too only fs_settle tells. A large one takes a while to be made, so not for every size of a window that
   is being dragged. */
static bool upscales(const Gpu *g) { return g->o == &g->own[1] && !g->live.hurry && g->film.upscales > 0 && g->film.edges == EDGES_BEST && !has_lens(g) && file_from(g) == 0; }
static bool upscale_there(Frame *f, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    FilmTargets *m = &t->film;
    const bool wanted = upscales(g) && w >= 256 && h >= 256;
    if (!wanted) w = h = 0;
    m->up_same = m->up_w == w && m->up_h == h ? m->up_same + 1 : 0;
    m->up_w = w; m->up_h = h;
    if (!wanted && m->up_same > 600) { upscale_free(m->up); m->up = NULL; }              /* a hundred megabytes and more */
    const int is = wanted ? upscale_ready(&m->up, (UpscaleSize){ t->w, t->h, w, h }, !m->up_ever || m->up_same > 12) : UPSCALE_NONE;
    m->up_ever |= is != UPSCALE_NONE;
    if (is != UPSCALE_THERE) m->up_run = 0;
    return is == UPSCALE_THERE;
}
/* The picture in `hdr`, put to those before it, in `into`. */
static bool enlarge(Frame *f, const Settle *k, SDL_GPUTexture *into) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    FilmTargets *m = &t->film;
    if (!target(g, &t->move, HDR, false)) return false;
    if (k->how[0] > 0) {                                     /* nothing moves, and nobody said so in `move` */
        SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, &(SDL_GPUColorTargetInfo){ .texture = t->move, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE }, 1, NULL);
        if (!r) return false;
        SDL_EndGPURenderPass(r);
    }
    const float *now = f->globals, *shift = ((const Field *)(now + GIVEN / 4))->shift;
    const UpscaleGiven all = { .light = t->hdr, .near = seen_depth(g), .move = t->move, .out = into, .iw = (uint32_t)now[52], .ih = (uint32_t)now[53], .x = shift[0] * now[52] / 2, .y = shift[1] * now[53] / 2,
        .anew = k->how[2] == 0 || m->up_run == 0 };
    bool done = true;
    for (int n = TIMES(g, SETTLING); n > 0 && done; n--) done = upscale(m->up, f->c, &all);
    m->up_run = done ? m->up_run + 1 : 0;
    return done;
}
/* The memory of thin things is as if nothing had been seen. */
static bool forget_thin(Frame *f) {
    const Targets *t = &f->g->o->t;
    SDL_GPUColorTargetInfo all[2];
    for (int n = 0; n < 2; n++) all[n] = (SDL_GPUColorTargetInfo){ .texture = t->film.memo[n], .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE };
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, all, 2, NULL);
    if (!r) return fail("settling");
    SDL_EndGPURenderPass(r);
    return true;
}
enum { BESIDE = 8, AS_MANY = 8 };                            /* pictures that upscaling makes unseen before it takes over, and how many one of its pictures counts for afterwards */
/* Puts the picture in `hdr` to those before it. */
static bool settle(Frame *f, const Settle *k, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const uint32_t old = t->now ^ 1;
    if (g->film.edges != EDGES_BEST) return alone(f, k, w, h);
    for (int n = 0; n < 2; n++) {                            /* upscaling writes into them too */
        if (!t->settled[n]) t->settled[n] = texture(g, HDR, t->w, t->h, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE, false);
        if (!t->settled[n] || !target(g, &t->film.memo[n], PLAIN, false)) return fail("no memory for a picture of this size");
    }
    if (!target(g, &t->near[old], DEPTH, false)) return false;
    const bool still = k->how[0] > 0, up = upscale_there(f, w, h);
    if (up && !still && (t->film.up_run >= BESIDE || k->how[2] == 0) && enlarge(f, k, t->settled[t->now])) {
        if (!t->film.up_last && !forget_thin(f)) return false;
        t->film.up_last = true;
        t->film.up_run = SDL_max(t->film.up_run, (uint32_t)BESIDE);
        return part(f, "settling");
    }
    Settle how = *k;
    how.last_size[3] = t->film.up_last ? AS_MANY : 0;
    t->film.up_last = false;
    how.last_size[2] = file_from(g) > 0;                      /* who has the last place of the memo, see MEMO in film.metal */
    if (has_lens(g)) {
        if (!target(g, &t->film.crisp[0], HDR, false) || !target(g, &t->film.crisp[1], HDR, false)) return false;
        if (!t->film.crisp_there) how.how[2] = 0;            /* the lens is new: begin again */
        t->film.crisp_there = true;
    }
    push(f, f->globals);
    SDL_PushGPUFragmentUniformData(f->c, 1, &how, sizeof how);
    if (has_lens(g)) push_lens(f, w, h, 2, 3, 1, true);
    for (int n = TIMES(g, SETTLING); --n;) if (!settle_once(f, w, h)) return false;
    if (!settle_once(f, w, h)) return false;
    if (up && t->film.up_run < BESIDE) enlarge(f, k, t->settled[old]);                 /* which nobody reads any more in this picture */
    return part(f, "settling");
}


/* Whether the finished picture is bent, sharpened or gets light of its own. Then it has to be there as a whole before the last step. */
static bool rich(const Gpu *g) {
    const FilmGiven *a = &g->film;
    return a->raw <= 0 && (a->bend != 0 || a->fringe > 0 || a->breathes > 0 || a->sharpen > 0 || a->flare > 0 || a->rays > 0);
}

/* What a lens makes of `light`: sharp at one distance, and softer the farther something is from there. When nothing is smeared after it, the finish does the last step: `last` is
   then the part of the light that is sharp. */
/* The background of the lens in smaller and smaller pictures. The numbers of the lens are told again afterwards. */
static bool holes(Frame *f, uint32_t full_w, uint32_t full_h, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    FilmTargets *m = &g->o->t.film;
    for (int k = 0; k < BEHINDS; k++) {
        SDL_PushGPUFragmentUniformData(f->c, 0, (float[4]){ (float)w, (float)h }, 16);
        w = (w + 1) / 2; h = (h + 1) / 2;
        if (!WHOLE({ m->hole[k] }, w, h, g->films.hole, IN({ k ? m->hole[k - 1] : m->far[0], g->clamp }))) return false;
    }
    push_lens(f, full_w, full_h, 0, 0, 1, true);
    return true;
}
static bool through_lens(Frame *f, SDL_GPUTexture **light, SDL_GPUTexture **last, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    FilmTargets *m = &t->film;
    FilmLooks *l = &g->films;
    if (!has_lens(g)) return true;
    const bool joins = (m->open > 0 && t->move) || rich(g);   /* who comes next wants the whole picture */
    const uint32_t hw = (w + 1) / 2, hh = (h + 1) / 2, most_w = (t->w + 1) / 2, most_h = (t->h + 1) / 2;
    if (!room_for(g, &m->small, HDR, most_w, most_h) || !room_for(g, &m->ahead, HDR, most_w, most_h)
        || !room_for(g, &m->reach, PACE, most_w / 4 + 1, most_h / 4 + 1) || !room_for(g, &m->reached, PACE, most_w / 16 + 1, most_h / 16 + 1) || !room_for(g, &m->wide, PACE, most_w / 16 + 1, most_h / 16 + 1)
        || (joins && !target(g, &m->drawn, HDR, false))) return false;
    for (int k = 0; k < BEHINDS; k++) if (!room_for(g, &m->hole[k], HDR, (most_w >> (k + 1)) + 1, (most_h >> (k + 1)) + 1)) return false;
    for (int k = 0; k < 2; k++) if (!room_for(g, &m->far[k], HDR, most_w, most_h) || !room_for(g, &m->close[k], HDR, most_w, most_h)) return false;
    SDL_GPUTexture *near = seen_depth(g), *crisp = m->crisp[t->now];
    if (g->film.edges != EDGES_BEST) {                       /* one picture alone: its sharp part is worked out here */
        if (!target(g, &m->crisp[t->now], HDR, false)) return false;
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
    if (!WHOLE({ m->reach }, (hw + 3) / 4, (hh + 3) / 4, l->reach, IN({ m->small, g->clamp }, { m->ahead, g->clamp }))
        || !WHOLE({ m->reached }, (hw + 15) / 16, (hh + 15) / 16, l->reached, IN({ m->reach, g->clamp })) || !WHOLE({ m->wide }, (hw + 15) / 16, (hh + 15) / 16, l->wide, IN({ m->reached, g->clamp }))
        || !WHOLE({ m->far[0], m->close[0] }, hw, hh, l->blur, IN({ m->small, g->clamp }, { m->ahead, g->clamp }, { m->wide, g->clamp }))
        || !holes(f, w, h, hw, hh) || !WHOLE({ m->far[1], m->close[1] }, hw, hh, l->fill, IN({ m->far[0], g->clamp }, { m->close[0], g->clamp }, { m->small, g->clamp }, { m->wide, g->clamp },
            { m->hole[0], g->clamp }, { m->hole[1], g->clamp }, { m->hole[2], g->clamp }, { m->hole[3], g->clamp }, { m->hole[4], g->clamp }))
        || (joins && !WHOLE({ m->drawn }, w, h, l->lens, IN({ crisp, g->clamp }, { m->far[1], g->clamp }, { m->close[1], g->clamp })))) return false;
    }
    if (joins) *light = m->drawn;
    else *last = crisp;
    return part(f, "lens");
}

/* `side`: of a tile, in 16 pixels of the picture with the movements. */
static float tile_of(const Frame *f, uint32_t h, uint32_t side) { return (float)(16 * side) * (float)h / f->globals[53]; }
static void push_smear(Frame *f, uint32_t w, uint32_t h, uint32_t slot, float open, uint32_t side) {
    const float *shift = ((const Field *)(f->globals + GIVEN / 4))->shift;
    SDL_PushGPUFragmentUniformData(f->c, slot, (float[12]){ (float)w, (float)h, 1 / (float)w, 1 / (float)h, open / 2, tile_of(f, h, side), (float)(f->g->o->past.turns % 64), (float)side,
        shift[0] * 0.5f, shift[1] * -0.5f, f->globals[52], f->globals[53] }, 48);
}
/* Smears what moves while the shutter is open: `light` is the settled picture before and the smeared one after. Needs where everything was one picture before.
   When nobody else wants the smeared picture, `last` is set instead, to the side of a tile, and the finish does it. */
static bool smear(Frame *f, SDL_GPUTexture **light, uint32_t w, uint32_t h, float *opened, uint32_t *last) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    FilmTargets *m = &t->film;
    FilmLooks *l = &g->films;
    const float open = m->open;
    m->open = 0;
    if (open <= 0 || !t->move) return true;
    const uint32_t iw = (uint32_t)f->globals[52], ih = (uint32_t)f->globals[53], side = SDL_clamp((ih / 30 + 8) / 16, 1, 4);
    const uint32_t tw = (iw + 16 * side - 1) / (16 * side), th = (ih + 16 * side - 1) / (16 * side);
    if (!room_for(g, &m->fastest, HDR, (t->w + 3) / 4, (t->h + 3) / 4) || !room_for(g, &m->faster, HDR, (t->w + 15) / 16, (t->h + 15) / 16) || !room_for(g, &m->nearby, HDR, (t->w + 15) / 16, (t->h + 15) / 16)) return false;
    push_smear(f, w, h, 0, open, side);
    for (int n = TIMES(g, MOTION); n--;) if (!WHOLE({ m->fastest }, (iw + 3) / 4, (ih + 3) / 4, l->fastest, IN({ t->move, g->clamp })) || !WHOLE({ m->faster }, (iw + 15) / 16, (ih + 15) / 16, l->faster, IN({ m->fastest, g->clamp }))
        || !WHOLE({ m->nearby }, tw, th, l->nearby, IN({ m->faster, g->clamp }))) return false;
    if (g->film.raw <= 0 && !rich(g)) { *opened = open; *last = side; return part(f, "motion blur"); }
    if (!target(g, &m->smeared, HDR, false)) return false;
    for (int n = TIMES(g, MOTION); n--;) if (!WHOLE({ m->smeared }, w, h, l->smear, IN({ *light, g->clamp }, { t->move, g->clamp }, { m->nearby, g->clamp }))) return false;
    *light = m->smeared;
    return part(f, "motion blur");
}

/* The light that goes astray in a lens or an eye: a twentieth of all there is, most of it close by, the rest farther and farther away. The picture is halved again and
   again, then added up from small to big; each one, twice as wide, gets FADES as much as the one before. What a dark wall sends astray nobody sees; a lamp at night
   gets its glow from it. */
#define FADES 0.75f
#define ALL_FADES 3.0508f                                    /* 1 + FADES + FADES^2 ... for STEPS pictures */
#define ASTRAY 0.05f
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
        float step[12] = { per_x, per_y, 1.0f / (float)tw[from], 1.0f / (float)th[from],
            ((float)vw[from] - 0.5f) / (float)tw[from], ((float)vh[from] - 0.5f) / (float)th[from], pass == 0 ? SDL_max(g->film.exposure, 1e-4f) : 0, pass == 0 ? file_from(g) : FADES };
        SDL_PushGPUFragmentUniformData(f->c, 0, step, sizeof step);
        if (!WHOLE({ all[to] }, vw[to], vh[to], down ? g->films.down : g->films.up, IN({ all[from], g->clamp }, { t->eye[t->eye_now], g->clamp }, { file_in(g), g->clamp }), .add = !down)) return false;
    }
    return part(f, "glow");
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
    /* Under water it gets used to the dark far less: the deep has to stay the deep. */
    const float eye = g->film.eye * (((const Field *)(f->came + GIVEN / 4))->wet[3] > 0 ? 0.3f : 1);
    SDL_PushGPUFragmentUniformData(f->c, 0, (float[8]){ (float)w / (float)t->w, (float)h / (float)t->h, eye, f->came[67], darker, brighter, !past, g->film.bright }, 32);
    return WHOLE({ t->eye[t->eye_now] }, 1, 1, g->films.eye, IN({ light, g->clamp }, { past ? t->eye[was] : g->white, g->clamp })) && part(f, "eye");
}

/* From the settled light to the colours of the screen: exposure, glow, film curve, and what `on_top` made over it. Leaves the finished picture in `out`.
   `darker`, `brighter`: see look_around. `brighter` is worked out for half a second; the focus has to be there, to a twentieth, after `pull` seconds. */
static bool film(Frame *f, const Ranges *n, uint32_t w, uint32_t h, float darker, float brighter) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const bool marks = n->marks_n > 0 || flat_marked(g), over = n->handles_n > 0 || n->top_lines_n > 0;
    SDL_GPUTexture *light = t->settled[t->now], *crisp = NULL;
    uint32_t tile = 0;                                       /* the finish smears too when it is not 0 */
    float open = 0;
    if (!target(g, &t->out, LDR, false) || !through_lens(f, &light, &crisp, w, h) || !smear(f, &light, w, h, &open, &tile) || !look_around(f, light, w, h, darker, brighter) || !spill(f, light, w, h)) return false;
    push(f, f->plain);
    uint32_t sw = (t->w + 3) / 4, sh = (t->h + 3) / 4, pw = (w + 3) / 4, ph = (h + 3) / 4;
    const FilmGiven *a = &g->film;
    SDL_GPUTexture *table = a->table > 0 && a->table_by > 0 && a->table_n >= 2 ? picture_at(g, (uint32_t)a->table) : NULL;
    const float look[24] = { 1, a->contrast, a->saturation, a->warmth, a->shadows[0], a->shadows[1], a->shadows[2], 0, a->middle[0], a->middle[1], a->middle[2], 0,
        a->lights[0], a->lights[1], a->lights[2], 0, table ? a->table_by : 0, a->table_n, 0, 0, a->table };
    if (!room_for(g, &t->film.cube, HDR, 48 * 48, 48)) return false;
    if (!t->film.cube_there || memcmp(look, t->film.cube_for, sizeof look)) {
        SDL_PushGPUFragmentUniformData(f->c, 0, look, 20 * sizeof *look);
        if (!WHOLE({ t->film.cube }, 48 * 48, 48, g->films.cube, IN({ table ? table : g->white, g->clamp }))) return false;
        memcpy(t->film.cube_for, look, sizeof look); t->film.cube_there = true;
        push(f, f->plain);
    }
    const bool flat = f->plain[51] == 0;                     /* drawn, not photographed: no lens and no eye */
    struct { uint32_t has[4]; float spill[4], glow[4], look[4], more[4]; } more = { { marks, over, g->film.raw > 0, marks || over || a->grain > 0 }, { (float)pw / (float)w / (float)sw, (float)ph / (float)h / (float)sh,
        ((float)pw - 0.5f) / (float)sw, ((float)ph - 0.5f) / (float)sh }, { SDL_min(ASTRAY * a->shine * (1 + 5 * a->mist), 0.9f), file_from(g), 1 / ALL_FADES, flat ? 0 : 0.014f }, { a->exposure, a->contrast, a->saturation, a->warmth }, { flat ? a->corners : SDL_min(0.12f + 0.88f * a->corners, 1.0f), a->grain, (float)(g->o->past.turns % 64), flat ? 0 : a->eye } };
    SDL_PushGPUFragmentUniformData(f->c, 1, &more, sizeof more);
    if (rich(g)) {
        const bool shines = a->flare > 0 || a->rays > 0, breathes = a->breathes > 0 && has_lens(g), lines = a->flare > 0 && a->squeeze > 1.1f;
        if (shines && !room_for(g, &t->film.extra, SPILL, sw, sh)) return false;
        for (int n = 0; n < 2; n++) if (lines && !room_for(g, &t->film.line[n], PACE, sw, sh)) return false;
        const float *q = f->plain, *way = q + 68, *lit_ = q + 72, at_w = q[3] * way[0] + q[7] * way[1] + q[11] * way[2];
        const float at_x = q[0] * way[0] + q[4] * way[1] + q[8] * way[2], at_y = q[1] * way[0] + q[5] * way[1] + q[9] * way[2], most = SDL_max(SDL_max(lit_[0], lit_[1]), SDL_max(lit_[2], 1e-4f));
        const float how[16] = { a->bend, a->fringe, breathes ? a->breathes * a->length : 0, (float)w / (float)h, a->sharpen, a->flare, a->rays, a->squeeze,
            at_w > 0.02f ? 0.5f + 0.5f * at_x / at_w : 9, at_w > 0.02f ? 0.5f - 0.5f * at_y / at_w : 9, 0, way[3] > 0 ? SDL_clamp((at_w - 0.1f) / 0.5f, 0.0f, 1.0f) : 0, lit_[0] / most, lit_[1] / most, lit_[2] / most, 0 };
        SDL_PushGPUFragmentUniformData(f->c, 2, how, sizeof how);
        for (int n = TIMES(g, FINISH); n--;) {
            if (lines && (!WHOLE({ t->film.line[0] }, pw, ph, g->films.line[0], IN({ light, g->clamp }, { t->eye[t->eye_now], g->clamp })) || !WHOLE({ t->film.line[1] }, pw, ph, g->films.line[1], IN({ t->film.line[0], g->clamp }))
                || !WHOLE({ t->film.line[0] }, pw, ph, g->films.line[2], IN({ t->film.line[1], g->clamp }, { t->eye[t->eye_now], g->clamp })))) return false;
            if (shines && !WHOLE({ t->film.extra }, pw, ph, g->films.flare, IN({ t->spill[0], g->clamp }, { lines ? t->film.line[0] : g->white, g->clamp }, { seen_depth(g), g->clamp }, { t->eye[t->eye_now], g->clamp }))) return false;
            if (!WHOLE({ t->out }, w, h, g->films.finish_rich, IN({ light, g->clamp }, { marks ? t->mark : g->white, g->clamp }, { marks ? t->seen : g->white, g->clamp }, { over ? t->over : g->white, g->clamp },
                { t->spill[0], g->clamp }, { t->eye[t->eye_now], g->clamp }, { t->film.cube, g->clamp }, { file_in(g), g->clamp }, { breathes ? t->film.focus[0] : g->white, g->clamp }, { shines ? t->film.extra : g->white, g->clamp }))) return false;
        }
        return part(f, "finish");
    }
    if (crisp) push_lens(f, w, h, 2, 0, 1, true);
    if (tile) push_smear(f, w, h, 2, open, tile);
    #define FINISHED { marks ? t->mark : g->white, g->clamp }, { marks ? t->seen : g->white, g->clamp }, { over ? t->over : g->white, g->clamp }, \
        { t->spill[0], g->clamp }, { t->eye[t->eye_now], g->clamp }, { t->film.cube, g->clamp }, { file_in(g), g->clamp }
    for (int n = TIMES(g, FINISH); n--;) if (crisp ? !WHOLE({ t->out }, w, h, g->films.finish_lens, IN({ crisp, g->clamp }, FINISHED, { t->film.far[1], g->clamp }, { t->film.close[1], g->clamp }))
        : tile ? !WHOLE({ t->out }, w, h, g->films.finish_smear, IN({ light, g->clamp }, FINISHED, { t->move, g->clamp }, { t->film.nearby, g->clamp }))
        : !WHOLE({ t->out }, w, h, g->films.finish, IN({ light, g->clamp }, FINISHED))) return false;
    return part(f, "finish");
}
