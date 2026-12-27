/* What lies over the painted sky: clouds, or a picture of a sky, in one texture. See sky_map.metal. Of clouds the map says what they do with light and not how
   they look, so colours may change with every picture for nothing. Only another place of the sun or more clouds need a new map, and that is as much work as ten
   pictures. A window does it in small pieces, one with every picture, and then lets the old map fade into the new one. When all is another at once, as behind
   a door, a coarse map is there in no time until the fine one is. */
#include <stdlib.h>

enum { MAP_WIDE = 4096, MAP_HIGH = 1024, FOOT = 256, TABLE = 64, PIECE_WIDE = 256, PIECE_HIGH = 64, PIECES = (MAP_WIDE / PIECE_WIDE) * (MAP_HIGH / PIECE_HIGH), NOISE = 128 };
enum { QUICK = 2, QUICK_AT = 1024, QUICK_WIDE = 1024, LOOKS_ALONG = 320, QUICK_LOOKS = 96, FADING = 48 };       /* FADING: pictures that one map takes to fade into the other */
enum { PLACED = 51, CLOUDS = 59, SUN_AT = 68, TURNED = 75, OVER = 79 };      /* where Globals has them */
enum { OVER_CLOUDS = 1, OVER_PICTURE = 2 };

/* All that a map depends on: where the sun is for clouds that may be turned, and how many clouds there are. */
static void sky_numbers(const float *plain, float *out) {
    const float *sun = plain + SUN_AT, c = SDL_cosf(plain[TURNED]), s = SDL_sinf(plain[TURNED]);
    float x = 0, y = 1, z = 0;
    if (sun[3] > 0) { x = sun[0] * c - sun[2] * s; y = SDL_max(sun[1], 0.03f); z = sun[2] * c + sun[0] * s; }
    const float l = SDL_sqrtf(x * x + y * y + z * z);
    out[0] = x / l; out[1] = y / l; out[2] = z / l; out[3] = SDL_min(plain[CLOUDS], 1.0f);
}
static float sky_angle(const float *a, const float *b) { const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2]; return SDL_sqrtf(x * x + y * y + z * z); }
/* A sun that wanders does not need a new map for every step. */
static bool sky_near(const float *a, const float *b) { return sky_angle(a, b) < 0.006f && SDL_fabsf(a[3] - b[3]) < 0.003f; }
/* So different that what is there would be wrong. When the moon takes over from a sun that went down there is hardly any light on the clouds, that can fade. */
static bool sky_other(const float *a, const float *b) { return (sky_angle(a, b) > 0.6f && a[1] > 0.15f && b[1] > 0.15f) || SDL_fabsf(a[3] - b[3]) > 0.3f; }

static SDL_GPUTexture *map_new(Gpu *g, uint32_t high) {
    SDL_GPUTexture *t = texture(g, HDR, MAP_WIDE, high + FOOT, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE, false);
    if (!t) fail("no memory for the sky");
    return t;
}
/* The table of fs_brdf comes along, as the map stands where that is bound: there is no room for one more texture. */
static bool map_table(Gpu *g, SDL_GPUCommandBuffer *c, SDL_GPUTexture *to, uint32_t high) {
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    if (!p) return fail("sky");
    SDL_CopyGPUTextureToTexture(p, &(SDL_GPUTextureLocation){ .texture = g->brdf }, &(SDL_GPUTextureLocation){ .texture = to, .y = high }, TABLE, TABLE, 1, false);
    SDL_EndGPUCopyPass(p);
    return true;
}

/* A block of noise, which clouds are cut from. Once for a program. */
static bool sky_block(Frame *f) {
    Gpu *g = f->g;
    if (g->noise && g->noise_there) return true;
    if (!g->noise && !(g->noise = SDL_CreateGPUTexture(g->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_3D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .width = NOISE, .height = NOISE,
            .layer_count_or_depth = NOISE, .num_levels = 1, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE }))) return fail("no memory for the sky");
    SDL_GPUComputePass *c = SDL_BeginGPUComputePass(f->c, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = g->noise }, 1, NULL, 0);
    if (!c) return fail("sky");
    SDL_BindGPUComputePipeline(c, g->sky_noise);
    SDL_DispatchGPUCompute(c, NOISE / 8, NOISE / 8, NOISE);
    SDL_EndGPUComputePass(c);
    g->noise_there = true;
    return true;
}
/* `n` pieces of a map, from piece `from` on, or the whole of the coarse one. `many`: how many maps this texture has. */
static bool map_go(Frame *f, SkyMaps *m, int many, int which, int from, int n) {
    Gpu *g = f->g;
    if (!sky_block(f)) return false;
    if (!m->is && (!(m->is = map_new(g, MAP_HIGH * (uint32_t)many)) || !map_table(g, f->c, m->is, MAP_HIGH * (uint32_t)many))) return false;
    const float *of = m->of[which];
    SDL_GPUComputePass *c = SDL_BeginGPUComputePass(f->c, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = m->is }, 1, NULL, 0);
    if (!c) return fail("sky");
    SDL_BindGPUComputePipeline(c, g->sky_clouds);
    SDL_BindGPUComputeSamplers(c, 0, &(SDL_GPUTextureSamplerBinding){ g->noise, g->wrap }, 1);
    struct { uint32_t at[4]; float from[4], sun[4], looks[4]; } p = { .sun = { of[0], of[1], of[2], of[3] } };
    if (which == QUICK) {                                    /* one column more on both sides, as its edges cannot be joined by the sampler */
        const uint32_t at[4] = { QUICK_AT, (uint32_t)(MAP_HIGH * many), QUICK_WIDE + 2, FOOT };
        memcpy(p.at, at, sizeof at);
        p.from[0] = -1; p.from[2] = 1.0f / QUICK_WIDE; p.from[3] = 1.0f / FOOT; p.looks[0] = QUICK_LOOKS;
        SDL_PushGPUComputeUniformData(f->c, 0, &p, sizeof p);
        SDL_DispatchGPUCompute(c, (QUICK_WIDE + 9) / 8, FOOT / 8, 1);
    } else for (int k = from; k < from + n; k++) {
        const uint32_t across = MAP_WIDE / PIECE_WIDE, x = (uint32_t)k % across * PIECE_WIDE, y = (uint32_t)k / across * PIECE_HIGH, at[4] = { x, y + (uint32_t)(MAP_HIGH * which), PIECE_WIDE, PIECE_HIGH };
        memcpy(p.at, at, sizeof at);
        p.from[0] = (float)x; p.from[1] = (float)y; p.from[2] = 1.0f / MAP_WIDE; p.from[3] = 1.0f / MAP_HIGH; p.looks[0] = LOOKS_ALONG;
        SDL_PushGPUComputeUniformData(f->c, 0, &p, sizeof p);
        SDL_DispatchGPUCompute(c, PIECE_WIDE / 8, PIECE_HIGH / 8, 1);
    }
    SDL_EndGPUComputePass(c);
    return true;
}

/* Room for a second map beside the first, for a sun that wanders. Where it stands still there is only one, which is 34 megabytes less. */
static bool map_beside(Frame *f, SkyMaps *m) {
    Gpu *g = f->g;
    if (m->rows == 2) return true;
    SDL_GPUTexture *more = map_new(g, MAP_HIGH * 2);
    SDL_GPUCopyPass *p = more ? SDL_BeginGPUCopyPass(f->c) : NULL;
    if (!p) { drop(g, &more); return fail("no memory for the sky"); }
    SDL_CopyGPUTextureToTexture(p, &(SDL_GPUTextureLocation){ .texture = m->is }, &(SDL_GPUTextureLocation){ .texture = more }, MAP_WIDE, MAP_HIGH, 1, false);
    SDL_CopyGPUTextureToTexture(p, &(SDL_GPUTextureLocation){ .texture = m->is, .y = MAP_HIGH }, &(SDL_GPUTextureLocation){ .texture = more, .y = MAP_HIGH * 2 }, MAP_WIDE, FOOT, 1, false);
    SDL_EndGPUCopyPass(p);
    drop(g, &m->is);
    m->is = more; m->rows = 2;
    return true;
}
/* A window: this picture's part of the work. More of it while only the rough map is there, or nothing else changes and the card has time. */
static bool sky_step(Frame *f, SkyMaps *m, const float *now) {
    const int goal = m->making ? m->making - 1 : m->shown;
    if (!m->is || sky_other(m->of[goal], now)) {
        memcpy(m->of[QUICK], now, sizeof m->of[QUICK]);
        if (!m->is) m->rows = 1;
        if (!map_go(f, m, m->rows, QUICK, 0, 0)) return false;
        m->shown = QUICK; m->making = 1; m->done = m->faded = 0;
        memcpy(m->of[0], now, sizeof m->of[0]);
        return true;
    }
    if (m->making && m->done < PIECES) {
        const int from = m->done, n = SDL_min(m->shown == QUICK || f->g->o->past.quiet > 8 ? 4 : 1, PIECES - from);
        m->done += n;
        return map_go(f, m, m->rows, m->making - 1, from, n);
    }
    if (m->making) { if (++m->faded >= FADING) { m->shown = m->making - 1; m->making = m->faded = 0; } }
    else if (!sky_near(m->of[m->shown], now)) {
        if (m->shown == 0 && !map_beside(f, m)) return false;
        m->making = m->shown == 0 ? 2 : 1; m->done = m->faded = 0;
        memcpy(m->of[m->making - 1], now, sizeof m->of[0]);
    }
    return true;
}

/* What this picture has over its sky. Says so in `plain`, where the frame has put the number of a picture of a sky. */
static bool sky_over(Frame *f, float *plain) {
    Gpu *g = f->g;
    uint32_t *over = (uint32_t *)plain + OVER;
    const SkyPicture *p = list_at(&g->skies, *over);
    const bool window = g->o == &g->own[1];
    *over = 0;
    f->sky = NULL; f->pictured = NULL;
    if (window) g->sky_making = false;
    if (plain[PLACED] == 0) return true;                     /* a flat view sees one colour */
    if (p && p->is) { f->sky = p->is; f->pictured = p; *over = OVER_PICTURE; return true; }
    if (!(plain[CLOUDS] > 0)) return true;
    float now[4];
    sky_numbers(plain, now);
    SkyMaps *m = g->clouds + 1;
    if (g->o->live) {
        if ((window || !m->is) && !sky_step(f, m, now)) return false;
        if (window) g->sky_making = m->making;
    } else if (f->draft || !m->is || m->making || m->shown == QUICK || memcmp(m->of[m->shown], now, sizeof now)) {
        m = g->clouds;                                       /* a picture by itself has the whole of its own sky, and a draft the rough one, which takes a 30th of the time */
        m->shown = f->draft ? QUICK : 0;
        m->unused = 0;
        if (f->draft) {
            const bool there = !memcmp(m->of[QUICK], now, sizeof now);
            memcpy(m->of[QUICK], now, sizeof now);
            if (!there && !map_go(f, m, 1, QUICK, 0, 0)) return false;
        } else if (!m->is || !m->done || memcmp(m->of[0], now, sizeof now)) {
            memcpy(m->of[0], now, sizeof now);
            m->done = 0;
            if (!map_go(f, m, 1, 0, 0, PIECES)) return false;
            m->done = PIECES;
        }
    }
    f->sky = m->is;
    *over = OVER_CLOUDS | (uint32_t)m->shown << 2;
    if (m->faded) *over |= (uint32_t)(m->making - 1) << 4 | (uint32_t)(m->faded * 255 / FADING) << 8;
    return true;
}
/* After a picture that was not finished nobody knows what the maps hold. */
static void sky_forget(Gpu *g) {
    g->noise_there = false;
    for (int k = 0; k < 2; k++) { drop(g, &g->clouds[k].is); g->clouds[k] = (SkyMaps){ 0 }; }
}
static void sky_free(Gpu *g, uint32_t id) { SkyPicture *p = list_at(&g->skies, id); if (p) drop(g, &p->is); }
static void sky_close(Gpu *g) {
    sky_forget(g);
    drop(g, &g->noise);
    for (uint32_t k = 1; k <= g->skies.count; k++) sky_free(g, k);
    SDL_free(g->skies.at);
}

/* ---- a picture of a sky ---- */

/* Where a direction is in a picture of kind 0, twice as wide as high, 1, a cross that lies, or 2, one that stands. As cs_sky_opened. */
static void sky_place(int kind, const float *d, float *x, float *y) {
    const float a = SDL_fabsf(d[0]), b = SDL_fabsf(d[1]), c = SDL_fabsf(d[2]), P = 3.14159265f;
    if (kind == 0) { *x = 0.5f + SDL_atan2f(d[0], -d[2]) / (2 * P); *y = SDL_acosf(SDL_clamp(d[1], -1.0f, 1.0f)) / P; return; }
    float sx = 1, sy = 1, px, py;
    if (b >= a && b >= c) { sy = d[1] > 0 ? 0 : 2; px = d[0] / b; py = (d[1] > 0 ? -d[2] : d[2]) / b; }
    else if (a >= c) { sx = d[0] > 0 ? 2 : 0; px = (d[0] > 0 ? d[2] : -d[2]) / a; py = -d[1] / a; }
    else if (d[2] < 0) { px = d[0] / c; py = -d[1] / c; }
    else { sx = kind == 1 ? 3 : 1; sy = kind == 1 ? 1 : 3; px = (kind == 1 ? -d[0] : d[0]) / c; py = (kind == 1 ? -d[1] : d[1]) / c; }
    *x = (sx + 0.5f + px * 0.498f) / (kind == 1 ? 4 : 3); *y = (sy + 0.5f + py * 0.498f) / (kind == 1 ? 3 : 4);
}
/* The light it sends down as the three colours that a sky has here: straight up, around the horizon, from below. */
static void sky_colours(const uint16_t *pixels, uint32_t w, uint32_t h, int kind, float *out) {
    float total[3] = { 0 };
    memset(out, 0, 36);
    for (int j = 0; j < 128; j++) for (int i = 0; i < 256; i++) {
        const float up = 1 - ((float)j + 0.5f) / 64, flat = SDL_sqrtf(1 - up * up), turn = ((float)i + 0.5f) / 256 * 6.2831853f, d[3] = { flat * SDL_sinf(turn), up, -flat * SDL_cosf(turn) };
        const int to = up > 0.45f ? 0 : up < -0.35f ? 2 : SDL_fabsf(up) < 0.12f ? 1 : -1;
        if (to < 0) continue;
        float x, y;
        sky_place(kind, d, &x, &y);
        const uint32_t px = SDL_min((uint32_t)(x * (float)w), w - 1), py = SDL_min((uint32_t)(y * (float)h), h - 1);
        const uint16_t *c = pixels + ((size_t)py * w + px) * 4;
        /* A sun in it lights nothing: that is what a Light is for, which throws shadows too. */
        for (int k = 0; k < 3; k++) out[to * 3 + k] += SDL_clamp(picture_half(c[k]), 0.0f, 6.0f);
        total[to]++;
    }
    for (int k = 0; k < 9; k++) out[k] /= SDL_max(total[k / 3], 1.0f);
}

/* Finds the sun in the picture of a sky, takes it out, and gives the rest as nine colours, for `pictured_light` in sky.metal. `own`: a small copy of the picture, three numbers a
   pixel, twice as wide as high. `sun`: the way to it, its light as a lamp has it, that is what comes from a white wall that faces it, the angle it fills, and 1 when there is one. */
static void sky_way(int i, int j, int w, int h, float *d) {
    const float t = ((float)i + 0.5f) / (float)w * 6.2831853f - 3.14159265f, p = ((float)j + 0.5f) / (float)h * 3.14159265f;
    d[0] = SDL_sinf(p) * SDL_sinf(t); d[1] = SDL_cosf(p); d[2] = -SDL_sinf(p) * SDL_cosf(t);
}
static float bright(const float *c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }
static void sky_parted(float *own, int w, int h, float *sun, float (*sh)[4]) {
    double mean = 0, all = 0; float most = 0, top[3] = { 0, 1, 0 };
    memset(sun, 0, 32); memset(sh, 0, 144);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        const float *c = own + (j * w + i) * 3, l = bright(c), part = SDL_sinf(((float)j + 0.5f) / (float)h * 3.14159265f);
        mean += SDL_min(l, 6) * part; all += part;
        if (l > most) { most = l; sky_way(i, j, w, h, top); }
    }
    mean /= all;
    const float limit = SDL_min(12.0f * (float)mean, 0.1f * most), rest = 3 * (float)mean, one = 6.2831853f / (float)w * 3.14159265f / (float)h;     /* of what is around the brightest place, all above this is the sun */
    if (most > 40 * mean && top[1] > -0.05f) {
        double e[3] = { 0 }, to[3] = { 0 }, wide = 0;
        for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
            float *c = own + (j * w + i) * 3, d[3], l = bright(c);
            sky_way(i, j, w, h, d);
            if (l < limit || d[0] * top[0] + d[1] * top[1] + d[2] * top[2] < 0.985f) continue;                             /* ten degrees around it */
            const float size = one * SDL_sqrtf(SDL_max(1 - d[1] * d[1], 0)), keep = rest / l;
            for (int k = 0; k < 3; k++) { const float gone = c[k] * (1 - keep); e[k] += gone * size; to[k] += d[k] * bright(c) * size; }
            wide += size;
            for (int k = 0; k < 3; k++) c[k] *= keep;
        }
        sh[2][3] = limit;                                    /* what is brighter than this is the sun */
        const double n = SDL_sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        if (n > 0) { for (int k = 0; k < 3; k++) { sun[k] = (float)(to[k] / n); sun[3 + k] = (float)(e[k] / 3.14159265); } sun[6] = SDL_min(SDL_max(2 * SDL_sqrtf((float)wide / 3.14159265f), 0.0093f), 0.0524f); sun[7] = 1; }
    }
    const float y[9] = { 0.282095f, 0.488603f, 0.488603f, 0.488603f, 1.092548f, 1.092548f, 0.315392f, 1.092548f, 0.546274f };
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        const float *c = own + (j * w + i) * 3; float d[3];
        sky_way(i, j, w, h, d);
        const float size = one * SDL_sqrtf(SDL_max(1 - d[1] * d[1], 0)), f[9] = { 1, d[1], d[2], d[0], d[0] * d[1], d[1] * d[2], 3 * d[2] * d[2] - 1, d[0] * d[2], d[0] * d[0] - d[1] * d[1] };
        for (int k = 0; k < 9; k++) for (int q = 0; q < 3; q++) sh[k][q] += c[q] * f[k] * y[k] * y[k] * size;
    }
}

enum { SMALL_WIDE = 512, SMALL_HIGH = 256 };
/* That small copy. Every pixel of the picture counts, as a sun is only a few of them wide. */
static float *sky_small(const uint16_t *pixels, uint32_t w, uint32_t h, int kind) {
    float *own = SDL_calloc(SMALL_WIDE * SMALL_HIGH, 12);
    if (!own) return NULL;
    if (kind == 0 && w >= SMALL_WIDE && h >= SMALL_HIGH) {
        for (int j = 0; j < SMALL_HIGH; j++) {
            const uint32_t y0 = (uint32_t)j * h / SMALL_HIGH, y1 = (uint32_t)(j + 1) * h / SMALL_HIGH;
            for (int i = 0; i < SMALL_WIDE; i++) {
                const uint32_t x0 = (uint32_t)i * w / SMALL_WIDE, x1 = (uint32_t)(i + 1) * w / SMALL_WIDE;
                float *to = own + (j * SMALL_WIDE + i) * 3;
                for (uint32_t y = y0; y < y1; y++) for (uint32_t x = x0; x < x1; x++) for (int k = 0; k < 3; k++) to[k] += SDL_max(picture_half(pixels[((size_t)y * w + x) * 4 + (size_t)k]), 0.0f);
                for (int k = 0; k < 3; k++) to[k] /= (float)((y1 - y0) * (x1 - x0));
            }
        }
        return own;
    }
    for (int j = 0; j < SMALL_HIGH * 4; j++) for (int i = 0; i < SMALL_WIDE * 4; i++) {
        float d[3], x, y;
        sky_way(i, j, SMALL_WIDE * 4, SMALL_HIGH * 4, d);
        sky_place(kind, d, &x, &y);
        const uint16_t *c = pixels + ((size_t)SDL_min((uint32_t)(y * (float)h), h - 1) * w + SDL_min((uint32_t)(x * (float)w), w - 1)) * 4;
        for (int k = 0; k < 3; k++) own[(j / 4 * SMALL_WIDE + i / 4) * 3 + k] += SDL_max(picture_half(c[k]), 0.0f) / 16;
    }
    return own;
}
/* Tells the shaders of a picture what light the sky gives. */
static void sky_shines(Frame *f, float *plain) {
    Field *to = (Field *)(plain + GIVEN / 4);
    SDL_zero(to->pictured);
    if (!f->pictured) return;
    memcpy(to->pictured, f->pictured->light, sizeof to->pictured);
    to->pictured[0][3] = SDL_cosf(plain[TURNED]); to->pictured[1][3] = SDL_sinf(plain[TURNED]);
}

/* Takes the bytes of a picture file. `colours`: nine numbers, see sky_colours, and eight for the sun in it, see sky_parted. Returns its number for a frame, or 0. */
uint32_t render_sky(uint64_t handle, const uint8_t *file, size_t n, float *colours, size_t colours_n) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    uint32_t w = 0, h = 0, id = 0;
    problem[0] = 0;
    SDL_ClearError();
    if (colours_n != 17 || !ready_to_draw(g)) return problem[0] ? 0 : fail("sky");
    uint16_t *pixels = picture_light(file, n, MAP_WIDE, &w, &h);
    if (!pixels) { SDL_SetError("%s", ""); fail("cannot be read as a picture. hdr, exr, png and jpg can"); return 0; }
    const float shape = (float)w / (float)h;
    const int kind = SDL_fabsf(shape - 2) < 0.03f ? 0 : SDL_fabsf(shape - 4 / 3.f) < 0.01f ? 1 : SDL_fabsf(shape - 0.75f) < 0.01f ? 2 : -1;
    const uint32_t bytes = w * h * 8;
    SDL_GPUTexture *from = NULL;
    SkyPicture made = { 0 };
    SDL_GPUTransferBuffer *up = NULL;
    SDL_GPUCommandBuffer *c = NULL;
    void *at = NULL;
    if (kind < 0) fail("has the wrong shape. It must be twice as wide as high, or six squares in a cross");
    else if (!(from = texture(g, HDR, w, h, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER, false)) || !(made.is = map_new(g, MAP_WIDE / 2))
        || !(up = SDL_CreateGPUTransferBuffer(g->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = bytes }))
        || !(at = SDL_MapGPUTransferBuffer(g->device, up, false))) fail("no memory for the sky");
    else {
        memcpy(at, pixels, bytes);
        SDL_UnmapGPUTransferBuffer(g->device, up);
        sky_colours(pixels, w, h, kind, colours);
        float *own = sky_small(pixels, w, h, kind);
        if (own) sky_parted(own, SMALL_WIDE, SMALL_HIGH, colours + 9, made.light);
        SDL_free(own);
        c = SDL_AcquireGPUCommandBuffer(g->device);
        SDL_GPUCopyPass *p = c ? SDL_BeginGPUCopyPass(c) : NULL;
        if (p) {
            SDL_UploadToGPUTexture(p, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = up }, &(SDL_GPUTextureRegion){ .texture = from, .w = w, .h = h, .d = 1 }, false);
            SDL_EndGPUCopyPass(p);
        }
        SDL_GPUComputePass *r = p && map_table(g, c, made.is, MAP_WIDE / 2) ? SDL_BeginGPUComputePass(c, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = made.is }, 1, NULL, 0) : NULL;
        if (r) {
            SDL_BindGPUComputePipeline(r, g->sky_opened);
            SDL_BindGPUComputeSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ from, g->clamp }, 1);
            SDL_PushGPUComputeUniformData(c, 0, (uint32_t[4]){ (uint32_t)kind, MAP_WIDE, MAP_WIDE / 2 }, 16);
            SDL_DispatchGPUCompute(r, MAP_WIDE / 8, MAP_WIDE / 16, 1);
            SDL_EndGPUComputePass(r);
        }
        if (!r) { if (c) SDL_CancelGPUCommandBuffer(c); fail("sky"); }
        else if (submit(c)) id = list_add(&g->skies, &made);
    }
    free(pixels);
    if (up) SDL_ReleaseGPUTransferBuffer(g->device, up);
    drop(g, &from);
    if (!id) drop(g, &made.is);
    return id;
}
