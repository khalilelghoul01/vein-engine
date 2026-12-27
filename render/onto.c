/* Further views, each drawn into a picture with a word. Part of gpu.c, which includes it.

   Such a picture is an entry of `g->pictures` like one out of a file, so everything that can wear a picture can wear it. It is plain light before exposure and
   film. There are two textures that take turns: while one is drawn, things in it still wear the other, so a camera sees its own picture as it was before. */

enum { FLATS = 3 };                                          /* one that is shown, the one before it that may still be on the screen, and one to draw into */
typedef struct {
    Own own[2];                                              /* as `draw`, and with a past */
    bool open[2];
    SDL_GPUTexture *made[2]; uint32_t w, h, levels, at;      /* `at`: the one that is worn */
    uint32_t picture;                                        /* its number in `g->pictures`, which stays */
    SDL_GPUFence *busy;                                      /* the picture on its way; there is never a second one */
    SDL_GPUTransferBuffer *mean; float light[3];             /* the last mip step on its way back, and as light: what the whole picture sheds, for rays */
    uint64_t moved, others, shown;                           /* how often what it sees changed, the same of all others when that was last asked, and how often its picture did so that one can see it */
    Sheet *sheet[FLATS]; uint32_t stamp[FLATS], stamps; int now, before, next;    /* finished, for the interface and for files; -1 is none */
} View;
typedef struct Onto { View **at; uint32_t count, room; SDL_GPUGraphicsPipeline *over; } Onto;

static View *view_at(Gpu *g, uint32_t id) { return g->onto && id && id <= g->onto->count ? g->onto->at[id - 1] : NULL; }

uint32_t render_onto_new(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->onto && !(g->onto = SDL_calloc(1, sizeof *g->onto))) return fail("memory");
    Onto *o = g->onto;
    if (!o->over && !(o->over = pipeline(g, &(Look){ .vs = "vs_full", .fs = "fs_onto", .fs_uniforms = 1, .fs_textures = 1, .no_depth = true, .color = HDR }))) return fail("further views");
    uint32_t n = 0;
    while (n < o->count && o->at[n]) n++;
    if (n == o->room) {
        const uint32_t room = o->room * 2 + 8;
        View **at = SDL_realloc(o->at, room * sizeof *at);
        if (!at) return fail("memory");
        o->at = at; o->room = room;
    }
    if (!(o->at[n] = SDL_calloc(1, sizeof(View)))) return fail("memory");
    o->at[n]->now = o->at[n]->before = o->at[n]->next = -1;
    if (n == o->count) o->count++;
    return n + 1;
}

static float from_half(uint16_t h) {
    const uint32_t e = h >> 10 & 31, m = h & 1023;
    return h >> 15 || e == 31 ? 0 : e ? (1 + (float)m / 1024) * (float)(1u << e) / 32768 : (float)m / 16777216;
}

/* Is the last one done? Then it is the one to show. */
static bool view_done(Gpu *g, View *v, bool wait) {
    if (!v->busy) return true;
    if (wait) SDL_WaitForGPUFences(g->device, true, &v->busy, 1);
    else if (!SDL_QueryGPUFence(g->device, v->busy)) return false;
    SDL_ReleaseGPUFence(g->device, v->busy);
    v->busy = NULL;
    if (v->next >= 0) { v->before = v->now; v->now = v->next; v->next = -1; }
    const uint16_t *at = v->mean ? SDL_MapGPUTransferBuffer(g->device, v->mean, false) : NULL;
    if (at) {
        float now[3], most = 0, off = 0;
        for (int k = 0; k < 3; k++) { now[k] = from_half(at[k]); most = SDL_max(most, SDL_max(now[k], v->light[k])); off = SDL_max(off, SDL_fabsf(now[k] - v->light[k])); }
        SDL_UnmapGPUTransferBuffer(g->device, v->mean);
        /* Small changes are kept back: every change makes the light in the room be worked out again. */
        if (off > most * 0.1f) SDL_memcpy(v->light, now, sizeof now);
    }
    return true;
}

static bool view_sized(Gpu *g, View *v, uint32_t w, uint32_t h) {
    if (v->w == w && v->h == h) return true;
    uint32_t levels = 1;
    for (uint32_t s = w > h ? w : h; s > 1; s >>= 1) levels++;
    SDL_GPUTexture *made[2] = { 0 };
    for (int k = 0; k < 2; k++) if (!(made[k] = texture(g, HDR, w, h, levels, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false))) { drop(g, &made[0]); return fail("no memory for a camera's picture"); }
    /* What wears the old one goes on wearing it until the new one is drawn. */
    drop(g, &v->made[v->at ^ 1]);
    SDL_GPUTexture *old = v->made[v->at];
    v->made[v->at] = made[0]; v->made[v->at ^ 1] = made[1];
    if (old) {
        SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(g->device);
        if (c) {
            SDL_BlitGPUTexture(c, &(SDL_GPUBlitInfo){ .source = { .texture = old, .w = v->w, .h = v->h }, .destination = { .texture = made[0], .w = w, .h = h }, .load_op = SDL_GPU_LOADOP_DONT_CARE, .filter = SDL_GPU_FILTER_LINEAR });
            SDL_GenerateMipmapsForGPUTexture(c, made[0]);
            submit(c);
        }
        SDL_ReleaseGPUTexture(g->device, old);
        ((Picture *)list_at(&g->pictures, v->picture))->texture = made[0];
    }
    v->w = w; v->h = h; v->levels = levels;
    if (!v->mean) v->mean = SDL_CreateGPUTransferBuffer(g->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 256 });
    return v->mean || fail("no memory for a camera's picture");
}

/* A sheet that nobody looks at, of the right size. */
static int view_sheet(Gpu *g, View *v, uint32_t w, uint32_t h) {
    int k = 0;
    while (k == v->now || k == v->before) k++;
    Sheet *s = v->sheet[k];
    if (s && s->w == w && s->h == h) return k;
    if (s) { surface_free(s->texture); s->next = g->live.old; g->live.old = s; }
    old_sheets(g);
    return (v->sheet[k] = sheet_make(g, w, h)) ? k : -1;
}

/* `how`: 1 keeps what the pictures before found, 2 changes left and right, 4 also makes one for the interface and for files.
   `out`: the picture, 1 when the same frame would give the same picture again, and how many were begun: the same as before when the last one is still being drawn and this one was left out;
   then the light it sheds as a whole, as the bits of three numbers. */
uint32_t render_onto(uint64_t handle, uint32_t id, uint32_t w, uint32_t h, uint32_t how, GIVEN_ARGS, uint64_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    const Given a = GIVEN_LIST;
    problem[0] = 0;
    SDL_ClearError();
    View *v = view_at(g, id);
    if (!v || outn != 6 || !fits(&a, w, h)) return problem[0] ? 0 : fail("a camera's picture");
    const bool live = how & 1, flat = how & 4;
    const int n = live;
    uint32_t ok = 1;
    bool settled = false;
    if (view_done(g, v, !live)) {
        Own *o = &v->own[n];
        if (!v->open[n]) {
            v->open[n] = true;                               /* also when it fails half way: then there is something to close */
            if (!own_open(g, o, &g->shadows[2], live)) return 0;
            if (live) o->lender = &g->own[1];
        }
        if (!view_sized(g, v, w, h)) return 0;
        bool rests = false;
        if (live) {
            /* What things in it wear counts too, but only while something really moves: two mirrors that see each other would never come to rest. */
            const uint64_t before = o->past.frame;
            uint64_t others = 0;
            for (uint32_t k = 0; k < g->onto->count; k++) if (g->onto->at[k] && g->onto->at[k] != v) others += g->onto->at[k]->moved;
            others ^= pages_number(g) << 32;
            rests = notice(g, o, &a, w, h, others, g->changed);
            if (o->past.frame != before && others == v->others) v->moved++;
            v->others = others;
        }
        settled = live && rests && o->past.still >= ENOUGH;
        const int to = flat ? view_sheet(g, v, w, h) : -1;
        if (flat && to < 0) return 0;
        Frame frame, *f = &frame;
        if (!settled || (flat && v->now < 0)) {
            const bool much = (uint64_t)w * h > 400000;
            /* Heavy models and swarms may turn out to need longer lists: the window finds that out for a live one, here it is done again. */
            for (int turn = 0; turn < 8; turn++) {
                if (!view_once(g, o, &a, w, h, live ? WINDOW : COLORS, live && much ? 0.75f : 1, f)) return 0;
                const uint32_t next = v->at ^ 1, say[4] = { w, how >> 1 & 1, 0, 0 };
                SDL_PushGPUFragmentUniformData(f->c, 0, say, sizeof say);
                if (!WHOLE({ v->made[next] }, w, h, g->onto->over, IN({ o->t.settled[o->t.now], g->clamp }))) { sends_end(true); SDL_CancelGPUCommandBuffer(f->c); forget(g); return 0; }
                SDL_GenerateMipmapsForGPUTexture(f->c, v->made[next]);
                SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(f->c);
                SDL_DownloadFromGPUTexture(p, &(SDL_GPUTextureRegion){ .texture = v->made[next], .mip_level = v->levels - 1, .w = 1, .h = 1, .d = 1 }, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = v->mean });
                if (flat) {
                    SDL_DownloadFromGPUTexture(p, &(SDL_GPUTextureRegion){ .texture = o->t.out, .w = w, .h = h, .d = 1 },
                        &(SDL_GPUTextureTransferInfo){ .transfer_buffer = v->sheet[to]->memory, .pixels_per_row = v->sheet[to]->row, .rows_per_layer = h });
                }
                SDL_EndGPUCopyPass(p);
                if (!live) {
                    if (g->detail) detail_count(g->detail, f->c);
                    if (g->many) many_count(g->many, f->c, SHEETS);
                }
                /* First what was sent for it, see `sends_begin`: left behind, each picture would keep one of the 64 lists that Metal gives out, and then everything stands still. */
                v->busy = sends_end(false) ? SDL_SubmitGPUCommandBufferAndAcquireFence(f->c) : NULL;
                if (!v->busy) { forget(g); return fail("submit"); }
                if (live) break;
                SDL_WaitForGPUFences(g->device, true, &v->busy, 1);
                const bool longer = many_told(g->many, SHEETS);
                if (!(longer || (g->detail && detail_short(g->detail)))) break;
                shadows_old(g);
                SDL_ReleaseGPUFence(g->device, v->busy); v->busy = NULL;
            }
            v->at ^= 1;
            v->stamps++;
            if (flat) { v->next = to; v->stamp[to] = v->stamps; }
            /* From here on things wear it. */
            Picture *worn = list_at(&g->pictures, v->picture);
            if (worn) worn->texture = v->made[v->at];
            else if (!(v->picture = list_add(&g->pictures, &(Picture){ .texture = v->made[v->at] }))) ok = fail("memory");
            /* While it only gets smoother the window need not begin again for each of them. */
            if (!live || o->past.still <= CALM || o->past.still >= ENOUGH) v->shown++;
            if (!live) { view_done(g, v, true); settled = true; }
        }
    }
    out[0] = v->picture; out[1] = settled;
    out[2] = v->stamps;
    for (int k = 0; k < 3; k++) { uint32_t bits; SDL_memcpy(&bits, &v->light[k], 4); out[3 + k] = bits; }
    return ok && problem[0] == 0;
}

/* The newest finished one for the interface, without drawing anything. */
uint32_t render_onto_flat(uint64_t handle, uint32_t id, uint64_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    View *v = view_at(g, id);
    if (!v || outn != 2) return 0;
    view_done(g, v, false);
    if (v->now < 0) return 0;
    out[0] = (uint64_t)(uintptr_t)v->sheet[v->now]->texture; out[1] = v->stamp[v->now];
    return 1;
}

/* Copies that one, blue green red alpha. With no room in `out` only the size is told. */
uint32_t render_onto_read(uint64_t handle, uint32_t id, uint32_t *size, size_t sizen, uint8_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    View *v = view_at(g, id);
    problem[0] = 0;
    if (!v || sizen != 2) return fail("there is no such camera's picture");
    view_done(g, v, true);
    if (v->now < 0) return fail("this camera has no picture yet");
    const Sheet *s = v->sheet[v->now];
    size[0] = s->w; size[1] = s->h;
    if (outn == 0) return 1;
    if (outn != (size_t)s->w * s->h * 4) return fail("the picture's size is not possible");
    const uint8_t *at = SDL_MapGPUTransferBuffer(g->device, s->memory, false);
    if (!at) return fail("copy back");
    for (uint32_t y = 0; y < s->h; y++) memcpy(out + (size_t)y * s->w * 4, at + (size_t)y * s->row * 4, (size_t)s->w * 4);
    SDL_UnmapGPUTransferBuffer(g->device, s->memory);
    return 1;
}

/* Gives a view back, and tells which picture is gone. */
uint32_t render_onto_free(uint64_t handle, uint32_t id) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    View *v = view_at(g, id);
    if (!v) return 0;
    if (v->busy) SDL_ReleaseGPUFence(g->device, v->busy);
    for (int k = 0; k < FLATS; k++) if (v->sheet[k]) { surface_free(v->sheet[k]->texture); v->sheet[k]->next = g->live.old; g->live.old = v->sheet[k]; }
    for (int n = 0; n < 2; n++) if (v->open[n]) own_close(g, &v->own[n]);
    g->o = &g->own[1];
    Picture *p = list_at(&g->pictures, v->picture);
    if (p) SDL_zerop(p);
    drop(g, &v->made[0]); drop(g, &v->made[1]);
    if (v->mean) SDL_ReleaseGPUTransferBuffer(g->device, v->mean);
    const uint32_t picture = v->picture;
    SDL_free(v);
    g->onto->at[id - 1] = NULL;
    return picture;
}

static void onto_close(Gpu *g) {
    if (!g->onto) return;
    for (uint32_t k = 1; k <= g->onto->count; k++) render_onto_free((uint64_t)(uintptr_t)g, k);
    old_sheets(g);
    if (g->onto->over) SDL_ReleaseGPUGraphicsPipeline(g->device, g->onto->over);
    SDL_free(g->onto->at); SDL_free(g->onto);
    g->onto = NULL;
}

/* Stands for what the pictures show that something in the frame wears: when it changes, the window's picture does too. */
static uint64_t onto_number(Gpu *g) {
    uint64_t n = 0;
    if (!g->onto) return 0;
    for (uint32_t k = 0; k < g->onto->count; k++) {
        const View *v = g->onto->at[k];
        if (!v || !v->picture) continue;
        const Material *m = g->materials.at;
        for (uint32_t i = 0; i < g->materials.count; i++) if (m[i].used && (m[i].maps[0] == v->picture || m[i].maps[3] == v->picture)) { n = n * 31 + v->shown + k; break; }
    }
    return n;
}
