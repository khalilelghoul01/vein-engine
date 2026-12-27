/* A window of its own, for a finished game: the picture goes straight to the screen, in step with it, and what the interface painted lies over it. Part of
   gpu.c, which includes it. The editor does not use any of this: there the picture is a part of a window that somebody else draws.

   A hidden window, for checks, shows nothing to anybody. Then all goes into a picture of the same kind instead, which can be read back. */

enum { OVERS = 3 };
typedef struct Window {
    SDL_Window *at;
    bool hidden, claimed, full;
    float dense;                                             /* pixels to a point, for a hidden one */
    uint32_t w, h;                                           /* in pixels */
    SDL_GPUGraphicsPipeline *lay;
    SDL_GPUTexture *screen; uint32_t screen_w, screen_h;     /* of a hidden one: what would be seen */
    Sheet *into[OVERS]; SDL_GPUFence *busy[OVERS]; int out;  /* memory that the interface is painted into; the one that is being painted, or -1 */
    SDL_GPUTexture *over; uint32_t over_w, over_h, used_w, used_h;
    float ground[3], bright, picture;
    bool fresh;                                              /* something is new since the last time that it was shown */
    uint32_t events;
    float x, y, wheel;
    SDL_Cursor *hand, *arrow; bool pointing;
} Window;

static const char WINDOW_SHADERS[] = {
#embed "window.metal"
    , 0
};

enum { SHOWN_HIDDEN = 1, SHOWN_FULL = 2, SHOWN_NEVER = 4 };      /* the last one is a real window that is never put on the screen, to check the way there */
enum { HAPPENED_QUIT = 1, HAPPENED_ESCAPE = 2, HAPPENED_DOWN = 4, HAPPENED_UP = 8, HAPPENED_FULL = 16, IS_FULL = 32, IS_AWAY = 64, IS_SMALL = 128 };

/* Before `render_open`: this program shows a window of its own and belongs into the Dock. */
void render_in_front(void) { SDL_SetHintWithPriority(SDL_HINT_MAC_BACKGROUND_APP, "0", SDL_HINT_OVERRIDE); }

/* `rect`: width and height in points, and pixels to a point for a hidden one. One window for each renderer. */
uint32_t render_window(uint64_t handle, const uint8_t *title, size_t titlen, const float *rect, size_t rectn, uint32_t how) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    char name[200];
    problem[0] = 0;
    SDL_ClearError();
    if (g->window || rectn != 3 || titlen >= sizeof name) return fail("a window");
    SDL_memcpy(name, title, titlen); name[titlen] = 0;
    Window *n = SDL_calloc(1, sizeof *n);
    if (!n) return fail("memory");
    g->window = n;
    n->out = -1; n->bright = 1; n->fresh = true;
    n->hidden = how & SHOWN_HIDDEN; n->full = !n->hidden && how & SHOWN_FULL;
    n->dense = SDL_clamp(rect[2], 1.0f, 4.0f);
    SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "1");
    SDL_SetHint(SDL_HINT_MAC_CTRL_CLICK_EMULATE_RIGHT_CLICK, "0");
    if (!n->hidden) {
        n->at = SDL_CreateWindow(name, (int)rect[0], (int)rect[1], SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        if (!n->at) return fail("the window cannot be opened");
        SDL_SetWindowMinimumSize(n->at, 480, 300);
        if (!SDL_ClaimWindowForGPUDevice(g->device, n->at)) return fail("the window cannot be drawn into");
        n->claimed = true;
        if (!SDL_SetGPUSwapchainParameters(g->device, n->at, SDL_GPU_SWAPCHAINCOMPOSITION_SDR_LINEAR, SDL_GPU_PRESENTMODE_VSYNC)) return fail("the window's colours");
        n->hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        n->arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
        if (how & SHOWN_NEVER) n->full = false;
        else {
            if (n->full) SDL_SetWindowFullscreen(n->at, true);
            SDL_ShowWindow(n->at);
            SDL_RaiseWindow(n->at);
        }
    } else { n->w = (uint32_t)(rect[0] * n->dense); n->h = (uint32_t)(rect[1] * n->dense); }
    const Look l = { .code = WINDOW_SHADERS, .vs = "window_vertex", .fs = "window_fragment", .fs_uniforms = 1, .fs_textures = 2, .no_depth = true,
        .color = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB };
    if (!(n->lay = look_made(g, &l))) return fail("the window's shader");
    return 1;
}

/* Takes in what happened since the last time. `out`: width and height in pixels, pixels to a point, the pointer in pixels, how far the wheel turned. */
uint32_t render_window_look(uint64_t handle, float *out, size_t outn) {
    Window *n = ((Gpu *)(uintptr_t)handle)->window;
    if (!n || outn != 6) return 0;
    n->events = 0; n->wheel = 0;
    for (SDL_Event e; SDL_PollEvent(&e); ) switch (e.type) {
        case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: n->events |= HAPPENED_QUIT; break;
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: n->full = true; break;
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: n->full = false; break;
        case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_RESTORED: n->fresh = true; break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.repeat) break;
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) n->events |= HAPPENED_ESCAPE;
            if ((e.key.key == SDLK_F && e.key.mod & SDL_KMOD_GUI) || (e.key.key == SDLK_RETURN && e.key.mod & SDL_KMOD_ALT)) n->events |= HAPPENED_FULL;
            break;
        case SDL_EVENT_MOUSE_MOTION: n->x = e.motion.x; n->y = e.motion.y; break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: if (e.button.button == SDL_BUTTON_LEFT) { n->events |= HAPPENED_DOWN; n->x = e.button.x; n->y = e.button.y; } break;
        case SDL_EVENT_MOUSE_BUTTON_UP: if (e.button.button == SDL_BUTTON_LEFT) n->events |= HAPPENED_UP; break;
        case SDL_EVENT_MOUSE_WHEEL: n->wheel += e.wheel.y; break;
        default: break;
    }
    uint32_t is = n->full ? IS_FULL : 0;
    if (!n->hidden) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(n->at, &w, &h);
        if ((uint32_t)w != n->w || (uint32_t)h != n->h) n->fresh = true;
        n->w = (uint32_t)w; n->h = (uint32_t)h;
        n->dense = SDL_GetWindowPixelDensity(n->at);
        const SDL_WindowFlags f = SDL_GetWindowFlags(n->at);
        if (!(f & SDL_WINDOW_INPUT_FOCUS)) is |= IS_AWAY;
        if (f & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) is |= IS_SMALL;
    }
    out[0] = (float)n->w; out[1] = (float)n->h; out[2] = n->dense; out[3] = n->x * n->dense; out[4] = n->y * n->dense; out[5] = n->wheel;
    return n->events | is | 1u << 31;
}

/* `what`: 0 the size in points, 1 full screen or not, 2 whether the pointer is a hand. */
void render_window_set(uint64_t handle, uint32_t what, float a, float b) {
    Window *n = ((Gpu *)(uintptr_t)handle)->window;
    if (!n) return;
    n->fresh = true;
    if (what == 0 && n->hidden) { n->w = (uint32_t)(a * n->dense); n->h = (uint32_t)(b * n->dense); }
    else if (what == 0) SDL_SetWindowSize(n->at, (int)a, (int)b);
    else if (what == 1 && !n->hidden) SDL_SetWindowFullscreen(n->at, a > 0);
    else if (what == 2 && !n->hidden && n->pointing != (a > 0)) { n->pointing = a > 0; SDL_SetCursor(n->pointing ? n->hand : n->arrow); }
}

/* Where the window is and how large, in points: left, top, width, height. For opening it there again. */
uint32_t render_window_size(uint64_t handle, float *out, size_t outn) {
    Window *n = ((Gpu *)(uintptr_t)handle)->window;
    if (!n || n->hidden || outn != 2) return 0;
    int w, h;
    if (!SDL_GetWindowSize(n->at, &w, &h)) return 0;
    out[0] = (float)w; out[1] = (float)h;
    return 1;
}

/* Memory of at least the window's size as an id<MTLTexture>, for the interface to paint into. */
uint64_t render_window_over(uint64_t handle, uint32_t w, uint32_t h) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Window *n = g->window;
    problem[0] = 0;
    SDL_ClearError();
    if (!n || !w || !h || w > 8192 || h > 8192) return fail("a window's interface");
    old_sheets(g);
    /* The oldest: it is mostly free by now, and if not, it is the next to be. */
    const int k = n->out >= 0 ? n->out : 0;
    if (n->busy[k]) { SDL_WaitForGPUFences(g->device, true, &n->busy[k], 1); SDL_ReleaseGPUFence(g->device, n->busy[k]); n->busy[k] = NULL; }
    const uint32_t row = (w + SURFACE_ROW - 1) / SURFACE_ROW * SURFACE_ROW;
    if (n->into[k] && (n->into[k]->w != row || n->into[k]->h != h)) page_let_go(g, &n->into[k]);
    if (!n->into[k] && !(n->into[k] = sheet_for(g, row, h, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD))) return 0;
    n->out = k; n->used_w = w; n->used_h = h;
    return (uint64_t)(uintptr_t)n->into[k]->texture;
}

/* It is painted, and the graphics card is done with it. In order with the pictures: the next one shown has it. */
uint32_t render_window_over_done(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Window *n = g->window;
    problem[0] = 0;
    if (!n || n->out < 0) return fail("nothing was painted for the window");
    const int k = n->out;
    const Sheet *s = n->into[k];
    if (!n->over || n->over_w != s->w || n->over_h != s->h) {
        SDL_GPUTexture *made = texture(g, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB, s->w, s->h, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER, false);
        if (!made) return fail("no memory for the interface");
        drop(g, &n->over);
        n->over = made; n->over_w = s->w; n->over_h = s->h;
    }
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(g->device);
    if (!c) return fail("command buffer");
    SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(c);
    SDL_UploadToGPUTexture(pass, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = s->memory, .pixels_per_row = s->row, .rows_per_layer = s->h },
        &(SDL_GPUTextureRegion){ .texture = n->over, .w = s->w, .h = s->h, .d = 1 }, false);
    SDL_EndGPUCopyPass(pass);
    if (!(n->busy[k] = SDL_SubmitGPUCommandBufferAndAcquireFence(c))) return fail("submit");
    n->out = (k + 1) % OVERS;
    n->fresh = true;
    return 1;
}
/* Nothing of the interface is to be seen. */
void render_window_bare(uint64_t handle) { Window *n = ((Gpu *)(uintptr_t)handle)->window; if (n && n->used_w) { n->used_w = 0; n->fresh = true; } }

/* The colour where there is no picture, as light; how bright the picture is, 1 as it was made; how much of the picture is there, from 0 to 1. */
void render_window_look_as(uint64_t handle, const float *k, size_t count) {
    Window *n = ((Gpu *)(uintptr_t)handle)->window;
    if (!n || count != 5) return;
    float was[5] = { n->ground[0], n->ground[1], n->ground[2], n->bright, n->picture };
    if (!SDL_memcmp(was, k, sizeof was)) return;
    SDL_memcpy(n->ground, k, sizeof n->ground); n->bright = SDL_clamp(k[3], 0.25f, 4.0f); n->picture = k[4];
    n->fresh = true;
}

/* The last pass. With `picture` it has the size of the window. */
static bool window_lay(Gpu *g, SDL_GPUCommandBuffer *c, uint32_t w, uint32_t h, bool picture) {
    Window *n = g->window;
    const Targets *t = &g->own[1].t;
    SDL_GPUTexture *to = NULL;
    if (n->hidden) {
        if (!n->screen || n->screen_w != n->w || n->screen_h != n->h) {
            drop(g, &n->screen);
            n->screen = texture(g, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB, n->w, n->h, 1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, false);
            if (!n->screen) return fail("no memory for the window");
            n->screen_w = n->w; n->screen_h = n->h;
        }
        to = n->screen;
    } else if (!SDL_WaitAndAcquireGPUSwapchainTexture(c, n->at, &to, NULL, NULL)) return fail("the window's next picture");
    if (!to) return true;                                    /* it cannot be seen now */
    n->fresh = false;
    const bool over = n->over && n->used_w;
    const float how[12] = { t->w ? (float)w / (float)t->w : 1, t->h ? (float)h / (float)t->h : 1, over ? (float)n->used_w / (float)n->over_w : 1, over ? (float)n->used_h / (float)n->over_h : 1,
        n->ground[0], n->ground[1], n->ground[2], 1, n->bright, picture ? n->picture : 0, over, 0 };
    SDL_PushGPUFragmentUniformData(c, 0, how, sizeof how);
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(c, &(SDL_GPUColorTargetInfo){ .texture = to, .load_op = SDL_GPU_LOADOP_DONT_CARE, .store_op = SDL_GPU_STOREOP_STORE, .cycle = n->hidden }, 1, NULL);
    SDL_BindGPUGraphicsPipeline(r, n->lay);
    SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ { picture ? t->out : g->white, g->clamp }, { over ? n->over : g->white, g->clamp } }, 2);
    SDL_DrawGPUPrimitives(r, 3, 1, 0, 0);
    SDL_EndGPURenderPass(r);
    return true;
}

/* Shows the window as it is, with the last picture, or without one as long as there is none. 2: nothing was new. */
uint32_t render_window_again(uint64_t handle, uint32_t picture) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Window *n = g->window;
    const Past *p = &g->own[1].past;
    problem[0] = 0;
    SDL_ClearError();
    if (!n) return fail("there is no window");
    if (!n->fresh) return 2;
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(g->device);
    if (!c) return fail("command buffer");
    if (!window_lay(g, c, p->w, p->h, picture && g->own[1].t.out && p->w)) { SDL_CancelGPUCommandBuffer(c); return 0; }
    return SDL_SubmitGPUCommandBuffer(c) || fail("submit");
}

/* Before what was pressed is read: waits until another picture can be begun, so that the newest is known when it is. */
void render_window_wait(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Window *n = g->window;
    if (!n) return;
    if (n->claimed && !(SDL_GetWindowFlags(n->at) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED))) SDL_WaitForGPUSwapchain(g->device, n->at);
    while (waiting(&g->live) >= 2) SDL_DelayNS(50000);
}

/* The next picture, straight to the window. When nothing in it moves any more only the interface is laid over the last one again. `out` as for `render_live`. */
uint32_t render_window_show(uint64_t handle, uint32_t w, uint32_t h, GIVEN_ARGS, uint64_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    const Given a = GIVEN_LIST;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->window) return fail("there is no window");
    if (outn != 7 || !fits(&a, w, h)) return problem[0] ? 0 : fail("the window's picture");
    if (!live_next(g, w, h, &a, true, out)) return 0;
    return out[0] || render_window_again(handle, 1);
}

/* What a hidden window would show, as `render_frame` lays it out. With no room in `out` only the size is told. */
uint32_t render_window_read(uint64_t handle, uint32_t *size, size_t sizen, uint8_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Window *n = g->window;
    problem[0] = 0;
    if (!n || !n->screen || sizen != 2) return fail("there is no hidden window with a picture");
    size[0] = n->screen_w; size[1] = n->screen_h;
    if (outn == 0) return 1;
    if (outn != (size_t)n->screen_w * n->screen_h * 4) return fail("the picture's size is not possible");
    if (!transfer(g, &g->download, &g->download_size, outn, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD)) return 0;
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(g->device);
    if (!c) return fail("command buffer");
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
    SDL_DownloadFromGPUTexture(p, &(SDL_GPUTextureRegion){ .texture = n->screen, .w = n->screen_w, .h = n->screen_h, .d = 1 }, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = g->download });
    SDL_EndGPUCopyPass(p);
    SDL_GPUFence *done = SDL_SubmitGPUCommandBufferAndAcquireFence(c);
    if (!done) return fail("submit");
    const bool ok = SDL_WaitForGPUFences(g->device, true, &done, 1);
    SDL_ReleaseGPUFence(g->device, done);
    void *at = ok ? SDL_MapGPUTransferBuffer(g->device, g->download, false) : NULL;
    if (!at) return fail("copy back");
    memcpy(out, at, outn);
    SDL_UnmapGPUTransferBuffer(g->device, g->download);
    return 1;
}

static void window_close(Gpu *g) {
    Window *n = g->window;
    if (!n) return;
    for (int k = 0; k < OVERS; k++) { if (n->busy[k]) SDL_ReleaseGPUFence(g->device, n->busy[k]); page_let_go(g, &n->into[k]); }
    drop(g, &n->over); drop(g, &n->screen);
    if (n->lay) SDL_ReleaseGPUGraphicsPipeline(g->device, n->lay);
    if (n->claimed) SDL_ReleaseWindowFromGPUDevice(g->device, n->at);
    if (n->hand) SDL_DestroyCursor(n->hand);
    if (n->arrow) SDL_DestroyCursor(n->arrow);
    if (n->at) SDL_DestroyWindow(n->at);
    SDL_free(n);
    g->window = NULL;
}
