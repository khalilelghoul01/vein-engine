/* Pictures that somebody else draws on the same graphics card, for things in the scene to wear: a screen that shows what the interface painted.
   Part of gpu.c, which includes it.

   They draw into memory that both sides share, and say when they are done. Then it is copied in order with the pictures here, so that none of them ever
   sees half of it. The number in `g->pictures` stays the same for as long as the sheet is there. */

enum { SHEET_TURNS = 2 };
typedef struct {
    Sheet *into[SHEET_TURNS]; SDL_GPUFence *busy[SHEET_TURNS];
    int out;                                                 /* the one that is being drawn into, or -1 */
    SDL_GPUTexture *made; uint32_t w, h, picture;
    uint64_t shown;                                          /* how often there was a new one */
} Page;
typedef struct Pages { Page **at; uint32_t count, room; } Pages;

static float byte_light(uint8_t b) { const float x = (float)b / 255; return x <= 0.04045f ? x / 12.92f : SDL_powf((x + 0.055f) / 1.055f, 2.4f); }

static Page *page_at(Gpu *g, uint32_t id) { return g->pages && id && id <= g->pages->count ? g->pages->at[id - 1] : NULL; }

static void page_let_go(Gpu *g, Sheet **s) {
    if (*s) { surface_free((*s)->texture); (*s)->next = g->live.old; g->live.old = *s; }
    *s = NULL;
}

/* Memory of the right size to draw into, as an id<MTLTexture>. `id` 0 makes a new sheet. `out`: its number, and the texture, or 0 while the
   ones before are still being copied: then ask again with the next picture. */
uint32_t render_sheet(uint64_t handle, uint32_t id, uint32_t w, uint32_t h, uint64_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    /* SDL's copy to a texture on a Mac takes rows as wide as the texture, whatever `pixels_per_row` says. */
    if (outn != 2 || !w || !h || w > 4096 || h > 4096 || w % SURFACE_ROW) return fail("a sheet must be 1 to 4096 pixels high, and as wide as a multiple of 64");
    if (!g->pages && !(g->pages = SDL_calloc(1, sizeof *g->pages))) return fail("memory");
    Page *p = page_at(g, id);
    if (!p) {
        Pages *o = g->pages;
        uint32_t n = 0;
        while (n < o->count && o->at[n]) n++;
        if (n == o->room) {
            const uint32_t room = o->room * 2 + 8;
            Page **at = SDL_realloc(o->at, room * sizeof *at);
            if (!at) return fail("memory");
            o->at = at; o->room = room;
        }
        if (!(p = o->at[n] = SDL_calloc(1, sizeof *p))) return fail("memory");
        p->out = -1;
        if (n == o->count) o->count++;
        id = n + 1;
    }
    out[0] = id; out[1] = 0;
    old_sheets(g);
    int k = p->out;
    for (int i = 0; i < SHEET_TURNS && k < 0; i++) {
        if (p->busy[i] && !SDL_QueryGPUFence(g->device, p->busy[i])) continue;
        if (p->busy[i]) { SDL_ReleaseGPUFence(g->device, p->busy[i]); p->busy[i] = NULL; }
        k = i;
    }
    if (k < 0) return 1;
    if (p->into[k] && (p->into[k]->w != w || p->into[k]->h != h)) page_let_go(g, &p->into[k]);
    if (!p->into[k] && !(p->into[k] = sheet_for(g, w, h, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD))) return 0;
    p->out = k;
    out[1] = (uint64_t)(uintptr_t)p->into[k]->texture;
    return 1;
}

/* What was drawn into it is finished: from the next picture on, things wear it. `out`: the number for `Item.picture`, and the light it sheds as a whole, as the
   bits of three numbers. */
uint32_t render_sheet_done(uint64_t handle, uint32_t id, uint64_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Page *p = page_at(g, id);
    problem[0] = 0;
    if (!p || p->out < 0 || outn != 4) return fail("nothing was drawn into this sheet");
    const int k = p->out;
    const Sheet *s = p->into[k];
    p->out = -1;
    if (!p->made || p->w != s->w || p->h != s->h) {
        uint32_t levels = 1;
        for (uint32_t n = s->w > s->h ? s->w : s->h; n > 1; n >>= 1) levels++;
        SDL_GPUTexture *made = texture(g, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB, s->w, s->h, levels, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false);
        if (!made) return fail("no memory for a sheet");
        drop(g, &p->made);
        p->made = made; p->w = s->w; p->h = s->h;
    }
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(g->device);
    if (!c) return fail("command buffer");
    SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(c);
    /* `cycle`: a picture that is still being drawn keeps the one before. */
    SDL_UploadToGPUTexture(pass, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = s->memory, .pixels_per_row = s->row, .rows_per_layer = s->h },
        &(SDL_GPUTextureRegion){ .texture = p->made, .w = s->w, .h = s->h, .d = 1 }, false);
    SDL_EndGPUCopyPass(pass);
    if (s->w > 1 || s->h > 1) SDL_GenerateMipmapsForGPUTexture(c, p->made);
    if (!(p->busy[k] = SDL_SubmitGPUCommandBufferAndAcquireFence(c))) return fail("submit");
    Picture *worn = list_at(&g->pictures, p->picture);
    if (worn) worn->texture = p->made;
    else if (!(p->picture = list_add(&g->pictures, &(Picture){ .texture = p->made }))) return fail("memory");
    p->shown++;
    /* A few places tell enough of the light. This memory is slow to read. */
    float light[3] = { 0 };
    const uint8_t *at = SDL_MapGPUTransferBuffer(g->device, s->memory, false);
    if (at) {
        for (uint32_t i = 0; i < 128; i++) {
            const uint8_t *q = at + ((size_t)((2 * (i / 16) + 1) * s->h / 16) * s->row + (2 * (i % 16) + 1) * s->w / 32) * 4;
            for (int j = 0; j < 3; j++) light[j] += byte_light(q[2 - j]) / 128;
        }
        SDL_UnmapGPUTransferBuffer(g->device, s->memory);
    }
    out[0] = p->picture;
    for (int j = 0; j < 3; j++) { uint32_t bits; SDL_memcpy(&bits, &light[j], 4); out[1 + j] = bits; }
    return 1;
}

/* Gives a sheet back, and tells which picture is gone. */
uint32_t render_sheet_free(uint64_t handle, uint32_t id) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Page *p = page_at(g, id);
    if (!p) return 0;
    for (int k = 0; k < SHEET_TURNS; k++) {
        if (p->busy[k]) { SDL_WaitForGPUFences(g->device, true, &p->busy[k], 1); SDL_ReleaseGPUFence(g->device, p->busy[k]); }
        page_let_go(g, &p->into[k]);
    }
    Picture *worn = list_at(&g->pictures, p->picture);
    if (worn) SDL_zerop(worn);
    drop(g, &p->made);
    const uint32_t picture = p->picture;
    SDL_free(p);
    g->pages->at[id - 1] = NULL;
    return picture;
}

static void pages_close(Gpu *g) {
    if (!g->pages) return;
    for (uint32_t k = 1; k <= g->pages->count; k++) render_sheet_free((uint64_t)(uintptr_t)g, k);
    old_sheets(g);
    SDL_free(g->pages->at); SDL_free(g->pages);
    g->pages = NULL;
}

/* As onto_number: another one when something in the frame wears a sheet with something new on it. */
static uint64_t pages_number(Gpu *g) {
    uint64_t n = 0;
    if (!g->pages) return 0;
    for (uint32_t k = 0; k < g->pages->count; k++) {
        const Page *p = g->pages->at[k];
        if (!p || !p->picture) continue;
        const Material *m = g->materials.at;
        for (uint32_t i = 0; i < g->materials.count; i++) if (m[i].used && (m[i].maps[0] == p->picture || m[i].maps[3] == p->picture)) { n = n * 31 + p->shown + k; break; }
    }
    return n;
}
