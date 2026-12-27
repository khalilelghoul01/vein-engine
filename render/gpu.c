/* The thin layer over SDL3's GPU API: holds what is on the graphics card and runs the passes that
   renderer.blood describes. What is drawn where is decided in Blood; every number from there is checked here.

   One picture of one view (`Own`), in this order. Names are those in `Targets`; iw by ih: the pixels that are drawn, fewer than the finished w by h while things move.
     prepare     lists, light probes, heavy models chosen, swarms found, shadow pictures (Shadows.sun, .lamps)
     look        near[now], ways, base, what, glow   what each pixel shows (iw by ih). All alive until the next look
                 open, shade, sunny                  shade in corners, shadows
                 mirror, mirror_fine                 reflections
                 hdr                                 lit, with sky, see-through things and lines. Squeezed: light / (1 + brightest of the three)
     movement    move                                where each pixel was one picture before, see fs_move. Only for a picture that has a past and in which something moves
     settle      settled[now]                        many pictures in one, w by h, squeezed as hdr. settled[now ^ 1] and near[now ^ 1] are those of the last picture
     on_top      mark, seen, over                    outlines and handles, w by h, not yet over the picture
     film        eye, spill, out                     exposure, glow, curve of the film, everything together: the finished colours, w by h
   `draw` does look and settle four times and has no past: no `move`. The window does each once. Textures may be larger than what is drawn into them. */
#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "clock.h"
#include "trace.h"
#include "beside.h"
#include "detail.h"
#include "many.h"
#include "water.h"
#include "water_drops.h"
#include "flock.h"
#include "dust.h"
#include "surface.h"
#include "upscale.h"
#include "film.h"
#include "pictures.h"

static const char SHADERS[] = {
#embed "common.metal"
    ,
#embed "sky.metal"
    ,
#embed "wet.metal"
    ,
#embed "sky_map.metal"
    ,
#embed "trace.metal"
    ,
#embed "soft.metal"
    ,
#embed "air.metal"
    ,
#embed "shaders.metal"
    , '\n',
#embed "drawn.metal"
    ,
#embed "water.metal"
    ,
#embed "water_drops.metal"
    ,
#embed "detail.metal"
    ,
#embed "many.metal"
    ,
#embed "many_leaves.metal"
    ,
#embed "many_cards.metal"
    ,
#embed "flock.metal"
    ,
#embed "onto.metal"
    ,
#embed "bent.metal"
    ,
#embed "skin.metal"
    ,
#embed "crowd.metal"
    ,
#embed "film.metal"
    , 0 };

enum { STEPS = 5 };                                          /* halvings for the light that spills over */
enum { SUN_SIZE = 2048, SUN_VIEWS = 6, LAMP_SIZE = 1024, LAMP_VIEWS = 16, SAMPLES = SDL_GPU_SAMPLECOUNT_4, MAX_SIDE = 8192 };
enum { HDR = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, LDR = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, PLAIN = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, GREY = SDL_GPU_TEXTUREFORMAT_R8_UNORM, PAIR = SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, PAIR16 = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, SPILL = SDL_GPU_TEXTUREFORMAT_R11G11B10_UFLOAT, WHAT = SDL_GPU_TEXTUREFORMAT_R32_UINT, NUMBER = SDL_GPU_TEXTUREFORMAT_R32_FLOAT, DEPTH = SDL_GPU_TEXTUREFORMAT_D32_FLOAT };

/* Which way a part is drawn: the low bits of a draw record. */
enum { CUT = 1, TWO_SIDED = 2, MIRRORED = 4, DETAIL = 8, MANY = 16, KINDS = 32 };     /* DETAIL: a heavy model in clusters, see detail.h. MANY: a swarm, see many.h */
enum { DOT = 4, DISC = 5, GRASS = 6, LEAF = 8, TWIG = 10, CARD = 12, BARK = 14, FOLK = 9, FOLK_HOLES = 4 };                       /* with MANY: not a part of a model */

/* `tree` is for following rays through it; it starts at `nodes` and `triangles` in the buffers that hold all trees. */
typedef struct { SDL_GPUBuffer *base, *holds, *indices; uint32_t count, corners; } Skin;   /* what figures share, see skin.c */
/* A part of a model that glows, for the light it throws on others: how bright, its whole area, the sum of its triangles as arrows as long as their area, and the box around it. */
typedef struct { float light[3], area, way[3], low[3], high[3]; } Glowing;
typedef struct { SDL_GPUBuffer *vertices, *indices; uint32_t vertex_count, index_count, base; Tree tree; uint32_t nodes, triangles; bool placed, sent, glows; struct Bent *bent;
    Beside *making; uint32_t stamp; Glowing glowing[2]; } Mesh;                             /* `stamp`: no other model and no other form of this one ever has the same, see `stamp` in trees.c. `sent`: its tree has been. `making`: it, while it is not there */
/* `small`: the picture at most 64 pixels wide, as linear colours, to know a triangle's colour without the graphics card. */
/* `uses`: how many asked for it, 0 for one that is not shared. `first`, `second`: two different numbers made from its pixels, by which an equal one is found. */
typedef struct { SDL_GPUTexture *texture; float *small; uint32_t w, h, uses, wide, high, srgb; uint64_t first, second; } Picture;
typedef struct { float numbers[12]; uint32_t maps[4], look, stamp; bool used; } Material;       /* `look`: a surface that somebody wrote, see custom.c, or 0 */
typedef struct { void *at; uint32_t count, room; size_t size; } List;
/* Maps of clouds in one texture, up to two and a coarse one: what each was made from, which is shown, which is being made (one more than its number, 0 is none), how many pieces
   of that are there, and for how many pictures it has been fading in. And a picture of a sky, laid out like one. See sky.c. */
typedef struct { SDL_GPUTexture *is; float of[3][4]; int shown, making, done, faded, unused, rows; } SkyMaps;
typedef struct { SDL_GPUTexture *is; float light[9][4]; } SkyPicture;               /* `light`: see `sky_parted` in sky.c */
typedef struct { SDL_GPUBuffer *buffer; uint32_t room; } Store;

enum { INSTANCES, ORDER, TAGS, LAMPS, SHADOWS, MASKS, LINES, SOLIDS, TOP, LIGHTS, WAYS, JOBS, MOVES, STORES };

/* Light that has bounced: probes in up to six grids around the camera, filled by rays in trace.metal. All of it follows from the scene alone. */
enum { GRIDS = 6, SHINES = 256, PROBES_X = 16, PROBES_Y = 8, PROBES_Z = 16, PROBES = PROBES_X * PROBES_Y * PROBES_Z, BOUNCES = 4, FINE = 1024, FEW = 1 << 16, PROBE_SIDE = 8, PROBE_FAR_SIDE = 16, MOST_LIGHTS = 64 };
typedef struct { float level[GRIDS][4]; uint32_t field[4]; int32_t turned[GRIDS][4]; float shift[4], share[4]; uint32_t many[4]; float wet[8], lamplight[4], pictured[9][4]; } Field;    /* the end of Globals in common.metal */
typedef struct { float inverse[12]; uint32_t nodes, triangles, flags; float glow; float color[4]; uint32_t free_glow[2], free_all[2]; } Solid;
typedef struct { float at[3], round, light[3]; uint32_t solid; float way[3], flat, half[3], area; } Shine;    /* a thing that lights its surroundings, see trace.metal */
typedef struct { uint64_t look; float box[6]; bool same; } Thing;     /* a thing as the last picture had it, to find out what is another */
typedef struct {
    SDL_GPUBuffer *hits, *light;
    uint32_t rays_room, version;                            /* `version`: of the models that the lists below were made with */
    SDL_GPUTexture *soft, *sharp, *far, *first_soft, *first_sharp;    /* `first`: without what goes from wall to wall */
    uint64_t objects, lit, scene;                               /* what the lists were made from as a number, the lamps and the sky, and all of it */
    float low[3], high[3];                                  /* the box around the objects */
    float lamps_were[MOST_LIGHTS * 16 + 12]; uint32_t lamps_were_n; bool slowly;             /* the light of the last picture; `slowly`: this one's is another by so little that nobody sees it, as with a sun that goes round */
    float moved[6]; bool moves, changing; uint32_t restless;                             /* the box around those that changed since the last picture, before and after. `moves`: that box says it all.
                                                               `changing`: the light is another than in the last picture. `restless`: for about how many pictures it has been */
    uint32_t close;                                         /* live: which of the probes around that box is the next */
    uint64_t made_for;                                      /* what the probes hold now, as a number made of everything they depend on */
    int32_t cell[GRIDS][3];                                 /* where the grids stand, in steps */
    uint32_t left, lit_left, next;                                  /* live: how many probes are still to be worked out again, and which is the next */
    uint32_t jobs[GRIDS * PROBES], jobs_n, rounds;
    uint32_t picture, hurried, later[GRIDS * PROBES], later_n;       /* how many of the jobs do without FINE rays, and which probes are to get them soon */
    Field field;
    float ways[(384 + FINE + FINE / 2) * 4]; uint32_t ways_n;
    Solid *solids; float *boxes; uint32_t *order, *table; TreeNode *top; Thing *things; uint32_t room, table_n, solids_n, top_n, refits; float worth;
    float glow;                                             /* what everything that glows by itself is multiplied with, see `Frame.glow` */
    Shine *shines; bool *at_lamp; uint32_t shines_room, shines_n, shown_n;      /* all things that glow. Those that matter most stand in front in the buffer, behind the lamps: `lit_by` */
    float lit_by[(MOST_LIGHTS + SHINES) * 16], shown_from[3];
    float kept[6]; uint32_t kept_left, kept_next;           /* live: the box around what came or went lately, and how many probes are still to be looked at for it */
    bool anew; uint32_t mild;                               /* hardly anything is as it was; for how many pictures more the light goes on slowly after a change that `moved` says all about */
} Bounced;

/* Which places of a buffer are free: gaps, and all from `end` on. `room`: how many the buffer has. */
typedef struct { uint32_t at, size; } Gap;
typedef struct { Gap *gaps; uint32_t gaps_n, gaps_room, end, room; } Places;

/* The pictures that depend on the size. They only grow, and shrink after a while of being much too big. */
typedef struct {
    uint32_t w, h, too_big;
    SDL_GPUTexture *near[2];                                /* the depth of solid things, now and in the last picture */
    SDL_GPUTexture *ways, *base, *what, *glow;              /* what each pixel shows, see fs_thing */
    SDL_GPUTexture *behind;                                 /* the picture before see-through things, and coarser and coarser ones of it, see custom.c */
    SDL_GPUTexture *small, *soft, *sharp;                   /* the quick way: depth and the light of the probes at half the size */
    SDL_GPUTexture *sunny;                                  /* the sun's shadow, see fs_sun */
    SDL_GPUTexture *open, *shade[4], *mirror[2], *mirror_fine; /* the shade in corners; shadows, raw and smooth; reflections, at half size and for smooth things */
    SDL_GPUTexture *hdr, *settled[2], *out;                 /* one picture, many of them together, the finished one */
    SDL_GPUTexture *move;                                   /* where each pixel was one picture before, see fs_move */
    SDL_GPUTexture *eye[2];                                 /* one pixel: how much brighter the picture is made, now and before, see fs_eye */
    SDL_GPUTexture *spill[STEPS];                           /* each half the size of the one before, the first a quarter of the picture */
    SDL_GPUTexture *mark4, *seen4, *mark, *seen;            /* outlines */
    SDL_GPUTexture *over4, *over_depth4, *over;             /* handles */
    SDL_GPUTexture *tag, *tag_depth;                        /* the id picture */
    uint32_t now, eye_now;                                  /* which of `near` and `settled`, and which of `eye` */
    FilmTargets film;
} Targets;

typedef struct {
    SDL_GPUTexture *sun, *lamps;
    uint32_t big[2];                                        /* how many there is room for, 0 while there is none */
    uint64_t shown[SUN_VIEWS + LAMP_VIEWS], where[SUN_VIEWS + LAMP_VIEWS];    /* what each picture shows, and from where, see shadow_look */
    /* Of a picture in which something moves, what stands still in it, alone: then only what moves is drawn anew. `still`: what `kept` shows. `met`: what stood
       still there the last time. */
    SDL_GPUTexture *kept[SUN_VIEWS + LAMP_VIEWS];
    uint64_t still[SUN_VIEWS + LAMP_VIEWS], met[SUN_VIEWS + LAMP_VIEWS];
    uint32_t idle[SUN_VIEWS + LAMP_VIEWS], restless[SUN_VIEWS + LAMP_VIEWS];    /* how many pictures it was of no use, and how many times one after another something else stood still there */
} Shadows;

/* What a view whose pictures follow each other knows of those before. */
typedef struct {
    uint64_t frame, now, moved, looked;                     /* what the last frame was, as a number; the time, when something changed last, and when the last picture was begun */
    bool eye_there;                                         /* the eye is where it wants to be */
    uint32_t still, quiet, turns, w, h, iw, ih;             /* pictures since something changed, also while the renderer itself still has work to do; pictures begun; the size of the last one, finished and as drawn */
    float clip[16], rows[4];                                /* the camera of the last picture */
    float *was; uint32_t *was_tag, was_n, was_room;         /* where the objects were: 12 numbers each */
    float eye[4]; bool other;                               /* where the camera was; whether most things are others than before, as in another scene */
    float *moves; uint32_t moves_room;
} Past;

/* What a view has for itself, so that none changes the picture of another: `draw`, the window, and each view into a picture. */
typedef struct Own {
    Store stores[STORES];
    Targets t;
    Bounced b;
    struct Own *lender;                                     /* whose probes and lists for rays it uses, or NULL for its own */
    Shadows *shadows;                                       /* may belong to several */
    int32_t shown[MOST_LIGHTS];                             /* for each lamp of the store LIGHTS, seen or not: its first shadow picture, or -1 */
    float places[(SUN_VIEWS + LAMP_VIEWS) * 24];            /* the store SHADOWS once more, for rays that look into those pictures */
    Past past;
    struct AirView *air;                                    /* the fog in front of it, see air.c */
    bool live;                                              /* its pictures follow each other; without it each is made as if there was none before */
    uint32_t unused;                                        /* pictures of the window since the last one of this view */
    struct FlatPast *flats;                                 /* where its flat pictures were, see flat.c */
    DropsView *drops;
    WaterView *water; SDL_GPUTexture *wet;                  /* for a view with water in it: the depth of the last look with the water, or NULL */
} Own;
/* The view that a view has its probes from. */
static Own *lit(Own *o) { return o->lender ? o->lender : o; }

enum { LATELY = 5 };
/* A picture on its way to the window: memory of SDL, and a Metal texture over it. */
typedef struct Sheet { SDL_GPUTransferBuffer *memory; void *texture; SDL_AtomicInt unused; uint32_t w, h, row; struct Sheet *next; } Sheet;
enum { SHEETS = 4 };
typedef struct {
    Sheet *sheet[SHEETS];
    SDL_GPUFence *fence[SHEETS];
    uint64_t sent[SHEETS], number[SHEETS];                  /* when it was given to the graphics card, and the how manieth picture it is */
    SDL_AtomicInt state[SHEETS];                            /* 0: nothing or old, 1: being drawn, 2: ready */
    Sheet *old;                                             /* of another size; freed when the window has let go of them */
    int shown, shown_before;                                /* what was handed out last, or -1 */
    uint64_t numbers, counted;                              /* pictures begun; the last one whose counters were read */
    bool hurry;                                              /* no time for upscaling */
    SDL_AtomicInt lately[LATELY];                           /* the last few times that `took` had while things moved */
    bool moving[SHEETS]; uint32_t lately_at;
    SDL_Thread *watch; SDL_Semaphore *work; SDL_AtomicInt end, took; /* tells when a picture is done, and how many microseconds that took */
    int pace;                                               /* microseconds of the graphics card that a picture may take while things move, 0 for as long as the screen shows one */
    float share; uint32_t wait;                             /* how many of the pixels are drawn, each way; pictures until that may change again */
    uint32_t since, rest; bool raised, poor;                /* pictures since it changed; how many of them before more are tried; it was more that was tried last; fewer than look good */
    int shows; uint32_t shows_old;                          /* microseconds that the screen shows a picture, and for how many pictures that was not looked up */
} Live;

typedef struct {
    SDL_GPUDevice *device;
    List meshes, pictures, materials, skies;
    SDL_GPUTransferBuffer *upload, *download, *loads;         /* `loads`: for models and pictures, there while some come */
    uint32_t upload_size, download_size, loads_size, loads_rest;
    struct { SDL_GPUTransferBuffer *memory; SDL_GPUFence *fence; uint32_t room; size_t size; } asked;  /* the picture that is fetched later */
    SDL_GPUSampler *wrap, *clamp, *compare;
    SDL_GPUTexture *white, *flat, *around, *brdf;
    SDL_GPUGraphicsPipeline *through[KINDS], *shadow[4], *shadow_detail[4], *shadow_many[2][KINDS - MANY], *land, *marks[KINDS], *tag[KINDS], *handle, *handle_tag,
        *line, *line_top, *grid, *lit, *thing[KINDS], *small, *quick, *quick_sun, *quick_smooth, *quick_open, *lit_quick, *sunny, *sunny_quick, *open, *shades, *shades_smooth, *around_made, *brdf_made, *folk_move, *move_wet, *move;
    SDL_GPUComputePipeline *trace, *first, *bounce, *gather, *distance, *tiles_none, *tiles, *folk, *reflect, *reflect_fine, *sky_noise, *sky_clouds, *sky_opened, *reflect_smooth;
    SkyMaps clouds[2]; SDL_GPUTexture *noise; bool noise_there, sky_making;     /* the clouds: of a picture by itself, and of the window */
    SDL_GPUBuffer *nodes, *triangles;                       /* the trees of all models */
    Places places[2];                                       /* in these two */
    uint32_t version, stamps;
    Store sorted;                                           /* which tiles show something smooth, see cs_tiles */
    bool changed;                                           /* models came or went */
    Own own[2], *o;                                         /* of `draw` and of the window, and the one in use */
    Shadows shadows[3];                                     /* of `draw`, of the window, and of all further views together */
    Live live;
    struct Onto *onto;                                      /* the further views, see onto.c */
    struct Pages *pages;                                    /* what somebody else draws, see sheet.c */
    SDL_GPUTransferBuffer *bending; uint32_t bending_size; SDL_GPUGraphicsPipeline *bent;  /* see bent.c */
    List skins; SDL_GPUBuffer *rows; SDL_GPUTransferBuffer *rows_up; uint32_t rows_room, rows_up_size; SDL_GPUComputePipeline *skinning;  /* see skin.c */
    SDL_GPUBuffer *bodies, *bodies_were; uint32_t bodies_room, due_room, *due; bool bodies_new;
    Detail *detail;                                         /* made with the first heavy model */
    Many *many;                                             /* and with the first model for swarms */
    Water *water;                                           /* and with the first water */
    Drops *drops;                                           /* and with the first liquid */
    Flocks *flocks;                                         /* and with the first flock */
    struct Custom *custom;                                  /* and with the first shader file, see custom.c */
    struct Flats *flats;                                    /* and with the first flat picture, see flat.c */
    Dust *dust;                                             /* and with the first particles */
    FilmGiven film; FilmLooks films;                        /* see film.c */
    struct Air *air;                                        /* and with the first fog, see air.c */
    float shows[72];                                        /* how much each lamp is to be seen in the air and in water */
    SDL_GPUTexture *hollow;                                 /* one cell, for shaders that ask for the fog where there is none */
    struct Ready *ready;                                    /* the shaders that are still being made, see ready.c */
    struct Window *window;                                  /* a finished game's own, see window.c */
    bool times;
} Gpu;

static uint64_t onto_number(Gpu *g);                         /* in onto.c */
static uint64_t pages_number(Gpu *g);                        /* in sheet.c */
static void sky_free(Gpu *g, uint32_t id);                   /* in sky.c */
static bool window_lay(Gpu *g, SDL_GPUCommandBuffer *c, uint32_t w, uint32_t h, bool picture);    /* in window.c */
/* In custom.c: */
typedef struct Custom Custom;
typedef struct Draw Draw;
static uint32_t custom_of(Gpu *g, uint32_t material);
static SDL_GPUGraphicsPipeline *custom_pipeline(Gpu *g, uint32_t look, SDL_GPUGraphicsPipeline *usual);
static void custom_bind(Gpu *g, uint32_t look, SDL_GPURenderPass *r, const Draw *d, bool through);
static bool custom_begin(Gpu *g, SDL_GPUCommandBuffer *c);
static void custom_wait(Gpu *g);
static uint64_t custom_number(Gpu *g, uint64_t h, const Draw *d, uint32_t n, bool shade);
static uint64_t custom_dust_number(Gpu *g, uint64_t h);
static SDL_GPUGraphicsPipeline *custom_dust(void *gpu, uint32_t look, SDL_GPUBuffer **numbers);
static uint64_t custom_shine(Gpu *g, uint64_t h);
static void custom_solid(Gpu *g, uint32_t item, uint32_t *at, Solid *o);
/* In flat.c. FLAT_KIND: in Draw.kind, flat pictures and no model. */
enum { FLAT_KIND = 64 };
typedef struct Frame Frame;
static bool flat_draw(Frame *f, SDL_GPURenderPass *r, const Draw *d, SDL_GPUBuffer *const lamps[3], const SDL_GPUTextureSamplerBinding maps[7]);
static void flat_deep(Frame *f, SDL_GPURenderPass *r);
static bool flat_deep_into(Frame *f, SDL_GPUTexture *near, uint32_t w, uint32_t h);
static void flat_shadow(Frame *f, SDL_GPURenderPass *r, uint32_t atlas);
static void custom_close(Gpu *g);
static void bent_free(Gpu *g, struct Bent *b);               /* in bent.c */
static bool bent_borrows(const struct Bent *b);              /* its corners and indices belong to others, see skin.c */
static uint32_t bent_indices(const struct Bent *b, uint32_t all);   /* so many of its indices are for this picture, from the first one */

static char problem[400];

uint64_t render_worked(void);                                /* in worked.c */
void render_hurry(bool much);

static bool fail(const char *what) {
    const char *e = SDL_GetError();
    SDL_snprintf(problem, sizeof problem, "%s%s%s", what, *e ? ": " : "", e);
    return false;
}

uint32_t render_refuse(const char *what) { return fail(what); }

/* SDL checks its own state with assertions, which would open a dialog or end the program. Here they become errors. */
static SDL_AssertState SDLCALL on_assert(const SDL_AssertData *d, void *user) {
    (void)user;
    SDL_snprintf(problem, sizeof problem, "SDL check failed: %s (%s)", d->condition, d->function);
    return SDL_ASSERTION_IGNORE;
}

uint32_t render_problem(uint8_t *out, size_t n) {
    size_t len = strlen(problem);
    if (len > n) len = n;
    memcpy(out, problem, len);
    return (uint32_t)len;
}

/* ---- lists with ids from 1; 0 is none ---- */

static uint32_t list_add(List *l, const void *item) {
    uint32_t i = 0;
    static const char zero[256] = { 0 };
    while (i < l->count && memcmp((char *)l->at + i * l->size, zero, l->size) != 0) i++;
    if (i == l->count) {
        if (l->count == l->room) {
            uint32_t room = l->room ? l->room * 2 : 32;
            void *at = SDL_realloc(l->at, room * l->size);
            if (!at) return 0;
            l->at = at; l->room = room;
        }
        l->count++;
    }
    memcpy((char *)l->at + i * l->size, item, l->size);
    return i + 1;
}
static void *list_at(List *l, uint32_t id) { return id == 0 || id > l->count ? NULL : (char *)l->at + (id - 1) * l->size; }
static Mesh *mesh_at(Gpu *g, uint32_t id) { Mesh *m = list_at(&g->meshes, id); return m && m->vertices ? m : NULL; }
static SDL_GPUTexture *picture_at(Gpu *g, uint32_t id) { Picture *p = list_at(&g->pictures, id); return p ? p->texture : NULL; }

/* ---- making things ---- */

static SDL_GPUTexture *texture(Gpu *g, SDL_GPUTextureFormat f, uint32_t w, uint32_t h, uint32_t levels, SDL_GPUTextureUsageFlags use, bool many) {
    SDL_GPUTextureCreateInfo t = { .type = SDL_GPU_TEXTURETYPE_2D, .format = f, .usage = use, .width = w, .height = h,
        .layer_count_or_depth = 1, .num_levels = levels, .sample_count = many ? SAMPLES : SDL_GPU_SAMPLECOUNT_1 };
    return SDL_CreateGPUTexture(g->device, &t);
}
/* Depth pictures of one size, each of which can be drawn by itself. */
static SDL_GPUTexture *shadow_pictures(Gpu *g, uint32_t size, uint32_t n) {
    return SDL_CreateGPUTexture(g->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_2D_ARRAY, .format = DEPTH, .width = size, .height = size,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, .layer_count_or_depth = n, .num_levels = 1 });
}

static bool transfer(Gpu *g, SDL_GPUTransferBuffer **b, uint32_t *have, uint64_t need, SDL_GPUTransferBufferUsage use) {
    if (need > UINT32_MAX / 2) return fail("too much data for one picture");
    if (b == &g->loads) g->loads_rest = 0;
    if (*b && *have >= need) return true;
    if (*b) SDL_ReleaseGPUTransferBuffer(g->device, *b);
    uint32_t size = (uint32_t)(need + need / 4 + 65536);
    SDL_GPUTransferBufferCreateInfo i = { .usage = use, .size = size };
    *b = SDL_CreateGPUTransferBuffer(g->device, &i);
    *have = *b ? size : 0;
    return *b || fail("transfer memory");
}

static bool store(Gpu *g, int which, uint32_t need) {
    Store *s = &g->o->stores[which];
    if (s->buffer && s->room >= need) return true;
    if (s->buffer) SDL_ReleaseGPUBuffer(g->device, s->buffer);
    SDL_GPUBufferCreateInfo i = { .usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, .size = need + need / 2 + 1024 };
    s->buffer = SDL_CreateGPUBuffer(g->device, &i);
    s->room = s->buffer ? i.size : 0;
    return s->buffer || fail("graphics memory");
}

typedef struct {
    const char *code, *vs, *fs;                             /* `code`: when it is not in SHADERS */
    uint32_t vs_uniforms, vs_buffers, fs_uniforms, fs_buffers, fs_textures;
    bool mesh, many, blend, no_depth, depth_write;
    SDL_GPUTextureFormat color, more[3];                            /* 0: depth only */
    SDL_GPUCompareOp compare;
    int cull;                                              /* 0 none, 1 back, 2 back of a mirrored one */
    float bias, slope;
    bool clamp, max_blend, add, points, counted;            /* `counted`: the colour is already multiplied with how much it covers */
    uint32_t vs_textures;
} Look;

/* From a program of its own, or with NULL from the engine's. */
static SDL_GPUShader *shader_in(Gpu *g, const char *code, const char *entry, SDL_GPUShaderStage stage, uint32_t uniforms, uint32_t buffers, uint32_t textures) {
    SDL_GPUShaderCreateInfo i = { .code = (const Uint8 *)(code ? code : SHADERS), .code_size = code ? SDL_strlen(code) : sizeof SHADERS - 1, .entrypoint = entry,
        .format = SDL_GPU_SHADERFORMAT_MSL, .stage = stage, .num_samplers = textures, .num_uniform_buffers = uniforms, .num_storage_buffers = buffers };
    return SDL_CreateGPUShader(g->device, &i);
}

static SDL_GPUShader *shader(Gpu *g, const char *entry, SDL_GPUShaderStage stage, uint32_t uniforms, uint32_t buffers, uint32_t textures) { return shader_in(g, NULL, entry, stage, uniforms, buffers, textures); }

/* Says nothing in `problem` when it cannot be made. */
static SDL_GPUGraphicsPipeline *look_made(Gpu *g, const Look *l) {
    SDL_GPUShader *vs = shader_in(g, l->code, l->vs, SDL_GPU_SHADERSTAGE_VERTEX, l->vs_uniforms, l->vs_buffers, l->vs_textures);
    SDL_GPUShader *fs = !vs ? NULL : shader_in(g, l->code, l->fs, SDL_GPU_SHADERSTAGE_FRAGMENT, l->fs_uniforms, l->fs_buffers, l->fs_textures);
    SDL_GPUGraphicsPipeline *made = NULL;
    if (vs && fs) {
        SDL_GPUVertexBufferDescription vb = { .slot = 0, .pitch = 48, .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX };
        SDL_GPUVertexAttribute at[4] = { { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0 }, { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 12 },
            { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 24 }, { 3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 32 } };
        SDL_GPUColorTargetDescription ct[4] = { { .format = l->color }, { .format = l->more[0] }, { .format = l->more[1] }, { .format = l->more[2] } };
        uint32_t colors = l->color ? 1 : 0;
        while (colors && colors < 4 && ct[colors].format) colors++;
        for (int k = 0; k < 4; k++) {
            SDL_GPUColorTargetBlendState *b = &ct[k].blend_state;
            if (l->blend || l->max_blend || l->add) {
                b->enable_blend = true;
                b->src_color_blendfactor = l->color == HDR && !l->counted ? SDL_GPU_BLENDFACTOR_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
                b->dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
                b->src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                b->dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
                b->color_blend_op = b->alpha_blend_op = SDL_GPU_BLENDOP_ADD;
                if (l->add) b->dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                if (l->max_blend) {
                    b->color_blend_op = b->alpha_blend_op = SDL_GPU_BLENDOP_MAX;
                    b->src_color_blendfactor = b->dst_color_blendfactor = b->src_alpha_blendfactor = b->dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                }
            }
        }
        SDL_GPUGraphicsPipelineCreateInfo p = { .vertex_shader = vs, .fragment_shader = fs, .primitive_type = l->points ? SDL_GPU_PRIMITIVETYPE_POINTLIST : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
            .rasterizer_state = { .cull_mode = l->cull ? SDL_GPU_CULLMODE_BACK : SDL_GPU_CULLMODE_NONE,
                .front_face = l->cull == 2 ? SDL_GPU_FRONTFACE_CLOCKWISE : SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE,
                .enable_depth_bias = l->bias != 0 || l->slope != 0, .depth_bias_constant_factor = l->bias, .depth_bias_slope_factor = l->slope,
                .enable_depth_clip = !l->clamp },
            .multisample_state = { .sample_count = l->many ? SAMPLES : SDL_GPU_SAMPLECOUNT_1 },
            .depth_stencil_state = { .compare_op = l->compare, .enable_depth_test = !l->no_depth, .enable_depth_write = l->depth_write },
            .target_info = { .color_target_descriptions = ct, .num_color_targets = colors,
                .depth_stencil_format = DEPTH, .has_depth_stencil_target = !l->no_depth } };
        if (l->mesh) p.vertex_input_state = (SDL_GPUVertexInputState){ &vb, 1, at, 4 };
        made = SDL_CreateGPUGraphicsPipeline(g->device, &p);
    }
    if (vs) SDL_ReleaseGPUShader(g->device, vs);
    if (fs) SDL_ReleaseGPUShader(g->device, fs);
    return made;
}
static SDL_GPUGraphicsPipeline *pipeline(Gpu *g, const Look *l) {
    SDL_GPUGraphicsPipeline *made = look_made(g, l);
    if (!made && !l->code) fail(l->fs);
    return made;
}

/* How a kernel of SHADERS is made: what it reads and writes, and how many threads work together. */
#define KERNEL_IS(entry, reads, textures, writes, texture_writes, tx, ty, uniforms) (SDL_GPUComputePipelineCreateInfo){ .code = (const Uint8 *)SHADERS, .code_size = sizeof SHADERS - 1, .entrypoint = entry, .format = SDL_GPU_SHADERFORMAT_MSL, \
        .num_samplers = textures, .num_readonly_storage_buffers = reads, .num_readwrite_storage_buffers = writes, .num_readwrite_storage_textures = texture_writes, \
        .num_uniform_buffers = uniforms, .threadcount_x = tx, .threadcount_y = ty, .threadcount_z = 1 }
static SDL_GPUComputePipeline *computer(Gpu *g, const char *entry, uint32_t reads, uint32_t textures, uint32_t writes, uint32_t texture_writes, uint32_t tx, uint32_t ty, uint32_t uniforms) {
    SDL_GPUComputePipeline *p = SDL_CreateGPUComputePipeline(g->device, &KERNEL_IS(entry, reads, textures, writes, texture_writes, tx, ty, uniforms));
    if (!p) fail(entry);
    return p;
}
static bool make(Gpu *g, SDL_GPUGraphicsPipeline **to, const Look *l);  /* now, or soon on another thread, see ready.c */
bool render_kernel(uint64_t handle, SDL_GPUComputePipeline **to, const SDL_GPUComputePipelineCreateInfo *how);

static bool pipelines(Gpu *g, bool detail) {
    const SDL_GPUCompareOp LESS = SDL_GPU_COMPAREOP_LESS, SAME = SDL_GPU_COMPAREOP_LESS_OR_EQUAL, ALWAYS = SDL_GPU_COMPAREOP_ALWAYS;
    bool ok = true;
#define MAKE(slot, ...) ok = ok && make(g, &(slot), &(Look){ __VA_ARGS__ })
#define KERNEL(slot, ...) ok = ok && render_kernel((uint64_t)(uintptr_t)g, &(slot), &KERNEL_IS(__VA_ARGS__))
/* The same for heavy models, whose vertices come out of other buffers. */
#define SCENE .vs = detail ? "vs_scene_detail" : "vs_scene", .vs_uniforms = 1, .vs_buffers = detail ? DETAIL_SLOT + DETAIL_BUFFERS : 2, .mesh = !detail
#define THIN .vs = detail ? "vs_thin_detail" : "vs_thin", .vs_uniforms = 1, .vs_buffers = detail ? DETAIL_SLOT + DETAIL_BUFFERS : 3, .mesh = !detail
    if (!detail) {
        /* A small one first, as the others wait for the text that comes with it, then those that take longest. */
        MAKE(g->around_made, .vs = "vs_full", .fs = "fs_around", .no_depth = true, .color = HDR);
        MAKE(g->brdf_made, .vs = "vs_full", .fs = "fs_brdf", .no_depth = true, .color = HDR);
        KERNEL(g->trace, "cs_trace", 7, 2, 1, 0, 32, 1, 3);
        KERNEL(g->bounce, "cs_bounce", 3, 2, 1, 0, 32, 1, 1);
        KERNEL(g->first, "cs_first", 8, 2, 0, 2, 2 * PROBE_SIDE, 2 * PROBE_SIDE, 3);
        KERNEL(g->gather, "cs_gather", 3, 2, 0, 2, PROBE_SIDE, PROBE_SIDE, 1);
        KERNEL(g->distance, "cs_far", 3, 0, 0, 1, PROBE_FAR_SIDE, PROBE_FAR_SIDE, 1);
        KERNEL(g->tiles_none, "cs_tiles_none", 0, 0, 1, 0, 1, 1, 1);
        KERNEL(g->tiles, "cs_tiles", 0, 2, 1, 0, 8, 8, 1);
        KERNEL(g->reflect, "cs_mirror", 6, 9, 0, 1, 4, 8, 3);
        KERNEL(g->reflect_fine, "cs_mirror_fine", 6, 9, 0, 1, 8, 8, 3);
        KERNEL(g->sky_clouds, "cs_sky_clouds", 0, 1, 0, 1, 8, 8, 1);
        KERNEL(g->sky_noise, "cs_sky_noise", 0, 0, 0, 1, 8, 8, 0);
        KERNEL(g->sky_opened, "cs_sky_opened", 0, 1, 0, 1, 8, 8, 1);
        KERNEL(g->reflect_smooth, "cs_mirror_smooth", 1, 4, 0, 1, 8, 8, 2);
        MAKE(g->lit, .vs = "vs_full", .fs = "fs_lit", .fs_uniforms = 1, .fs_buffers = 3, .fs_textures = 16, .no_depth = true, .color = HDR);
        MAKE(g->sunny, .vs = "vs_full", .fs = "fs_sun", .fs_uniforms = 1, .fs_buffers = 2, .fs_textures = 4, .no_depth = true, .color = PAIR);
        MAKE(g->quick, .vs = "vs_full", .fs = "fs_quick", .fs_uniforms = 1, .fs_buffers = 2, .fs_textures = 8, .no_depth = true, .color = PLAIN, .more = { HDR, HDR, PLAIN });
        MAKE(g->quick_sun, .vs = "vs_full", .fs = "fs_quick_sun", .fs_uniforms = 1, .fs_buffers = 2, .fs_textures = 8, .no_depth = true, .color = PLAIN, .more = { HDR, HDR });
        MAKE(g->lit_quick, .vs = "vs_full", .fs = "fs_lit_quick", .fs_uniforms = 1, .fs_buffers = 3, .fs_textures = 16, .no_depth = true, .color = HDR);
        MAKE(g->shades, .vs = "vs_full", .fs = "fs_shades", .fs_uniforms = 1, .fs_buffers = 2, .fs_textures = 4, .no_depth = true, .color = PLAIN, .more = { PLAIN });
        MAKE(g->handle, .vs = "vs_thin", .fs = "fs_handle", .vs_uniforms = 1, .vs_buffers = 3, .fs_uniforms = 1, .mesh = true, .many = true, .blend = true, .color = LDR,
             .compare = SAME, .depth_write = true);
        MAKE(g->handle_tag, .vs = "vs_thin", .fs = "fs_tag", .vs_uniforms = 1, .vs_buffers = 3, .mesh = true, .color = WHAT, .compare = SAME, .depth_write = true);
        MAKE(g->line, .vs = "vs_line", .fs = "fs_line", .vs_uniforms = 1, .vs_buffers = 1, .blend = true, .color = HDR, .compare = SAME);
        MAKE(g->line_top, .vs = "vs_line", .fs = "fs_line_top", .vs_uniforms = 1, .vs_buffers = 1, .many = true, .blend = true, .color = LDR, .compare = ALWAYS);
        MAKE(g->grid, .vs = "vs_grid", .fs = "fs_grid", .vs_uniforms = 1, .fs_uniforms = 1, .blend = true, .color = HDR, .compare = SAME, .clamp = true);
        MAKE(g->move_wet, .vs = "vs_full", .fs = "fs_water_moves", .fs_uniforms = 2, .fs_buffers = 2, .fs_textures = 5, .no_depth = true, .color = HDR);
        MAKE(g->move, .vs = "vs_full", .fs = "fs_move", .fs_uniforms = 2, .fs_buffers = 2, .fs_textures = 2, .no_depth = true, .color = HDR);
        MAKE(g->sunny_quick, .vs = "vs_full", .fs = "fs_sun_quick", .fs_uniforms = 1, .fs_buffers = 2, .fs_textures = 4, .no_depth = true, .color = PAIR);
        MAKE(g->open, .vs = "vs_full", .fs = "fs_open", .fs_uniforms = 1, .fs_textures = 1, .no_depth = true, .color = GREY);
        MAKE(g->small, .vs = "vs_full", .fs = "fs_small", .fs_uniforms = 1, .fs_textures = 1, .no_depth = true, .color = NUMBER);
        MAKE(g->quick_open, .vs = "vs_full", .fs = "fs_quick_open", .fs_uniforms = 1, .fs_textures = 3, .no_depth = true, .color = PLAIN);
        MAKE(g->quick_smooth, .vs = "vs_full", .fs = "fs_quick_smooth", .fs_uniforms = 1, .fs_textures = 5, .no_depth = true, .color = PLAIN, .more = { PLAIN });
        MAKE(g->shades_smooth, .vs = "vs_full", .fs = "fs_shades_smooth", .fs_uniforms = 1, .fs_textures = 5, .no_depth = true, .color = PLAIN, .more = { PLAIN });
    }
    for (int k = detail ? DETAIL : 0; k < (detail ? MANY : DETAIL); k++) {
        int cull = k & TWO_SIDED ? 0 : k & MIRRORED ? 2 : 1;
        bool cut = k & CUT;
        /* A two-sided part of a mirrored object still needs to know its front. */
        if (!detail) MAKE(g->through[k], SCENE, .fs = "fs_through", .fs_uniforms = 3, .fs_buffers = 3, .fs_textures = 13, .blend = true, .color = HDR, .compare = SAME, .cull = cull);
        MAKE(g->marks[k], THIN, .fs = cut ? "fs_mark_cut" : "fs_mark", .fs_uniforms = 2, .fs_textures = 2,
             .many = true, .color = LDR, .more = { LDR }, .no_depth = true, .max_blend = true, .cull = cull);
        MAKE(g->thing[k], SCENE, .fs = cut ? "fs_thing_cut" : "fs_thing", .fs_uniforms = 2, .fs_textures = 4,
             .color = HDR, .more = { PLAIN, WHAT, SPILL }, .compare = LESS, .depth_write = true, .cull = cull);
        MAKE(g->tag[k], THIN, .fs = cut ? "fs_tag_cut" : "fs_tag", .fs_uniforms = cut, .fs_textures = cut,
             .color = WHAT, .compare = LESS, .depth_write = true, .cull = cull);
    }
    /* For the sun, things in front of the picture are pressed onto it, so they still cast. For a lamp they are left out. */
    for (int k = 0; k < 4; k++) {
        bool cut = k & CUT;
        MAKE((detail ? g->shadow_detail : g->shadow)[k], THIN, .fs = cut ? "fs_depth_cut" : "fs_depth", .fs_uniforms = (uint32_t)cut, .fs_textures = (uint32_t)cut,
             .compare = LESS, .depth_write = true, .bias = 1, .slope = 1.2f, .clamp = k < 2);
    }
    return ok;
}

/* For swarms: parts of models as they always are, and dots and discs, which are one point each. */
static bool many_pipelines(Gpu *g) {
    const SDL_GPUCompareOp LESS = SDL_GPU_COMPAREOP_LESS;
    bool ok = true;
    MAKE(g->land, .vs = "vs_thin", .vs_uniforms = 1, .vs_buffers = 3, .mesh = true, .fs = "fs_land", .color = NUMBER, .compare = LESS, .depth_write = true);
#define MEMBERS .vs_uniforms = 1, .vs_buffers = MANY_SLOT + MANY_BUFFERS
    for (int k = 0; k <= GRASS; k++) {
        const bool cut = k & CUT, grass = k == GRASS, dot = k & DOT && !grass, plain = dot || grass;
        const int cull = k & TWO_SIDED || dot ? 0 : 1;
        MAKE(g->thing[MANY | k], MEMBERS, .vs = grass ? "vs_many_grass" : !dot ? "vs_many_thing" : cut ? "vs_many_disc" : "vs_many_dot",
             .fs = grass ? "fs_many_grass" : !dot ? cut ? "fs_many_thing_cut" : "fs_many_thing" : cut ? "fs_many_disc" : "fs_many_dot",
             .fs_uniforms = plain ? 1 : 2, .fs_buffers = plain ? 2 : 0, .fs_textures = plain ? 0 : 4, .color = HDR, .more = { PLAIN, WHAT, SPILL }, .compare = LESS, .depth_write = true, .cull = cull, .points = dot);
        MAKE(g->tag[MANY | k], MEMBERS, .vs = grass ? "vs_many_grass_tag" : !dot ? "vs_thin_many" : cut ? "vs_many_disc_tag" : "vs_many_dot_tag",
             .fs = !dot ? cut ? "fs_tag_cut" : "fs_tag" : cut ? "fs_many_disc_tag" : "fs_many_dot_tag",
             .fs_uniforms = !dot && cut, .fs_textures = !dot && cut, .color = WHAT, .compare = LESS, .depth_write = true, .cull = cull, .points = dot);
        for (int lamp = 0; lamp < 2; lamp++)
            MAKE(g->shadow_many[lamp][k], MEMBERS, .vs = grass ? "vs_many_grass_shade" : !dot ? "vs_shade_many" : cut ? "vs_many_disc_shade" : "vs_many_dot_shade", .fs = !cut ? "fs_depth" : dot ? "fs_many_disc_shade" : "fs_depth_cut",
                 .fs_uniforms = !dot && cut, .fs_textures = !dot && cut, .compare = LESS, .depth_write = true, .bias = 1, .slope = 1.2f, .clamp = !lamp, .cull = cull, .points = dot);
    }
    /* The trunks of trees, as the camera sees them: they fade where they would hide the player. */
    MAKE(g->thing[MANY | BARK], MEMBERS, .vs = "vs_many_bark", .fs = "fs_many_bark", .fs_uniforms = 2, .fs_textures = 4, .color = HDR, .more = { PLAIN, WHAT, SPILL }, .compare = LESS, .depth_write = true, .cull = 1);
    MAKE(g->tag[MANY | BARK], MEMBERS, .vs = "vs_thin_many", .fs = "fs_tag", .color = WHAT, .compare = LESS, .depth_write = true, .cull = 1);
    MAKE(g->thing[MANY | CARD], MEMBERS, .vs = "vs_many_card", .fs = "fs_many_card", .fs_uniforms = 1, .fs_textures = 2, .color = HDR, .more = { PLAIN, WHAT, SPILL }, .compare = LESS, .depth_write = true);
    MAKE(g->tag[MANY | CARD], MEMBERS, .vs = "vs_many_card_tag", .fs = "fs_many_card_tag", .fs_textures = 1, .color = WHAT, .compare = LESS, .depth_write = true);
#define LEAVES .vs_uniforms = 1, .vs_buffers = MANY_SLOT + 5
    for (int k = LEAF; k <= TWIG; k += TWIG - LEAF) {
        MAKE(g->thing[MANY | k], LEAVES, .vs = k == LEAF ? "vs_many_leaf" : "vs_many_twig", .fs = k == LEAF ? "fs_many_leaf" : "fs_many_thing", .fs_uniforms = 2, .fs_buffers = k == LEAF ? 3 : 0, .fs_textures = 4,
             .color = HDR, .more = { PLAIN, WHAT, SPILL }, .compare = LESS, .depth_write = true);
        MAKE(g->tag[MANY | k], LEAVES, .vs = "vs_many_leaf_tag", .fs = "fs_tag", .color = WHAT, .compare = LESS, .depth_write = true);
        for (int lamp = 0; lamp < 2; lamp++)
            MAKE(g->shadow_many[lamp][k], LEAVES, .vs = "vs_many_leaf_shade", .fs = "fs_depth", .compare = LESS, .depth_write = true, .bias = 1, .slope = 1.2f, .clamp = !lamp);
    }
    return ok;
}

static bool is_folk(uint32_t kind), folk_pipelines(Gpu *g);     /* in crowd_draw.c */

static bool submit(SDL_GPUCommandBuffer *c) { return SDL_SubmitGPUCommandBuffer(c) || fail("submit"); }

/* The tables that hold for every scene, and the 1x1 pictures that stand in for missing ones. */
typedef struct { SDL_GPUTexture *to; SDL_FColor color; SDL_GPUGraphicsPipeline *by; } Table;
static bool fill(Gpu *g, const Table two[2]) {
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(g->device);
    if (!c) return fail("command buffer");
    for (int k = 0; k < 2; k++) {
        SDL_GPUColorTargetInfo ct = { .texture = two[k].to, .clear_color = two[k].color, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE };
        SDL_GPURenderPass *r = SDL_BeginGPURenderPass(c, &ct, 1, NULL);
        if (r && two[k].by) { SDL_BindGPUGraphicsPipeline(r, two[k].by); SDL_DrawGPUPrimitives(r, 3, 1, 0, 0); }
        if (r) SDL_EndGPURenderPass(r);
    }
    return submit(c);
}
static bool tables(Gpu *g) {
    const SDL_GPUTextureUsageFlags use = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    g->white = texture(g, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, 1, 1, use, false);
    g->flat = texture(g, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, 1, 1, use, false);
    g->around = texture(g, HDR, 128, 33, 1, use, false);
    g->brdf = texture(g, HDR, 64, 64, 1, use, false);
    if (!g->white || !g->flat || !g->around || !g->brdf) return fail("pictures");
    return fill(g, (Table[2]){ { g->white, { 1, 1, 1, 1 }, NULL }, { g->flat, { 0.5f, 0.5f, 1, 1 }, NULL } });
}
/* Those that need shaders, as soon as there are some. */
static bool tables_draw(Gpu *g) { return fill(g, (Table[2]){ { g->around, { 0 }, g->around_made }, { g->brdf, { 0 }, g->brdf_made } }); }

void render_close(uint64_t handle);
static bool film_open(Gpu *g), film_more(Gpu *g), rich(const Gpu *g);
/* What the shaders are made for, that wanted most often first. */
enum { FOR_PICTURE, FOR_SWARMS, FOR_DETAIL, FOR_FLOCKS, FOR_WATER, FOR_DUST, FOR_FOLKS, FOR_LENS, USES };
enum { MAKERS = 8 };
#include "ready.c"

/* `o` is empty before. It stays the view in use. */
static bool own_open(Gpu *g, Own *o, Shadows *shadows, bool live) {
    g->o = o;
    o->shadows = shadows; o->live = live;
    for (int k = 0; k < STORES; k++) if (!store(g, k, 1024)) return false;
    return true;
}

uint64_t render_open(void) {
    problem[0] = 0;
    SDL_ClearError();
    SDL_SetAssertionHandler(on_assert, NULL);
    /* On macOS SDL's GPU layer needs its Cocoa video driver even without a window. This keeps it out of the Dock. */
    SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return fail("SDL");
    Gpu *g = SDL_calloc(1, sizeof *g);
    if (!g) return fail("memory");
    uint64_t handle = (uint64_t)(uintptr_t)g;
    g->times = SDL_getenv("RENDER_TIMES") != NULL;
    clock_draws = SDL_getenv("RENDER_DRAWS") != NULL;
    g->o = g->own;
    g->meshes.size = sizeof(Mesh); g->pictures.size = sizeof(Picture); g->materials.size = sizeof(Material); g->skies.size = sizeof(SkyPicture);
    g->device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL, SDL_getenv("RENDER_DEBUG") != NULL, NULL);
    if (!g->device) { fail("no graphics device"); render_close(handle); return 0; }
    SDL_GPUSamplerCreateInfo s = { .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
        .max_anisotropy = 16, .enable_anisotropy = true, .max_lod = 1000 };
    g->wrap = SDL_CreateGPUSampler(g->device, &s);
    s.enable_anisotropy = false; s.max_anisotropy = 1;
    s.address_mode_u = s.address_mode_v = s.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g->clamp = SDL_CreateGPUSampler(g->device, &s);
    s.enable_compare = true; s.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL; s.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    g->compare = SDL_CreateGPUSampler(g->device, &s);
    if (!g->wrap || !g->clamp || !g->compare) { fail("setup"); render_close(handle); return 0; }
    for (int k = 0; k < 3; k++) {
        g->shadows[k].sun = shadow_pictures(g, 1, 1);
        g->shadows[k].lamps = shadow_pictures(g, 1, 1);
        if (!g->shadows[k].sun || !g->shadows[k].lamps) { fail("setup"); render_close(handle); return 0; }
    }
    for (int n = 1; n >= 0; n--) if (!own_open(g, &g->own[n], &g->shadows[n], n == 1)) { render_close(handle); return 0; }
    g->live.shown = g->live.shown_before = -1;
    g->live.share = 0.75f;
    if (!tables(g) || !ready_begin(g)) { render_close(handle); return 0; }
    return handle;
}

/* ---- models ---- */

Detail **render_detail_of(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->detail) {
        if (!detail_use(g->ready->detail)) { fail("detailed models"); return NULL; }
        g->detail = g->ready->detail; g->ready->detail = NULL;
    }
    return &g->detail;
}

/* What the numbers of `shadow_look` stand for changed. */
static void drop(Gpu *g, SDL_GPUTexture **t) { if (*t) SDL_ReleaseGPUTexture(g->device, *t); *t = NULL; }
static void shadow_old(Shadows *o) { memset(o->shown, 0, sizeof o->shown); memset(o->still, 0, sizeof o->still); memset(o->met, 0, sizeof o->met); }
static void shadows_old(Gpu *g) { for (int k = 0; k < 3; k++) shadow_old(&g->shadows[k]); }
static void shadows_drop(Gpu *g, Shadows *o) {
    drop(g, &o->sun); drop(g, &o->lamps);
    for (int k = 0; k < SUN_VIEWS + LAMP_VIEWS; k++) drop(g, &o->kept[k]);
}

Flocks *render_flock_of(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    if (!g->flocks && ready(g, FOR_FLOCKS)) { g->flocks = g->ready->flocks; g->ready->flocks = NULL; }
    return g->flocks;
}
Dust *render_dust_of(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    if (!g->dust && ready(g, FOR_DUST)) { g->dust = g->ready->dust; g->ready->dust = NULL; }
    return g->dust;
}
Flocks *render_flock_had(uint64_t handle) { return ((Gpu *)(uintptr_t)handle)->flocks; }
Many **render_many_of(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->many) { g->many = g->ready->many; g->ready->many = NULL; }
    return &g->many;
}

bool render_many_ready(uint64_t handle) { return ready((Gpu *)(uintptr_t)handle, FOR_SWARMS); }

/* The numbers of a material and its first two pictures, for the pictures of plants. */
bool render_material_of(uint64_t handle, uint32_t id, float *numbers, SDL_GPUTexture **maps, SDL_GPUSampler **wrap) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    const Material *a = list_at(&g->materials, id);
    if (!a || !a->used) return false;
    memcpy(numbers, a->numbers, sizeof a->numbers);
    for (int k = 0; k < 2; k++) { SDL_GPUTexture *t = picture_at(g, a->maps[k]); maps[k] = t ? t : k ? g->flat : g->white; }
    *wrap = g->wrap;
    return true;
}

Water *render_water_of(uint64_t handle, bool make) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->water && make && ready(g, FOR_WATER)) { g->water = g->ready->water; g->ready->water = NULL; }
    return g->water;
}

Drops *render_drops_of(uint64_t handle, bool make) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->drops && make && !(g->drops = drops_open(g->device, SHADERS, sizeof SHADERS - 1))) fail("liquids");
    return g->drops;
}

uint32_t render_mesh(uint64_t handle, const float *v, size_t vn, const uint32_t *ix, size_t in) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    if (vn == 0 || in == 0 || vn % 12 || in % 3) return fail("a mesh needs 12 numbers per vertex and 3 indices per triangle");
    if (vn > (1u << 28) || in > (1u << 28)) return fail("the mesh is too big");
    uint32_t count = (uint32_t)(vn / 12), vs = (uint32_t)(vn * 4), is = (uint32_t)(in * 4);
    for (size_t k = 0; k < in; k++) if (ix[k] >= count) return fail("an index points past the vertices");
    Mesh m = { .vertex_count = count, .index_count = (uint32_t)in };
    if (!transfer(g, &g->loads, &g->loads_size, (uint64_t)vs + is, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return 0;
    m.vertices = SDL_CreateGPUBuffer(g->device, &(SDL_GPUBufferCreateInfo){ .usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = vs });
    m.indices = SDL_CreateGPUBuffer(g->device, &(SDL_GPUBufferCreateInfo){ .usage = SDL_GPU_BUFFERUSAGE_INDEX, .size = is });
    char *at = m.vertices && m.indices ? SDL_MapGPUTransferBuffer(g->device, g->loads, true) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (at) {
        memcpy(at, v, vs); memcpy(at + vs, ix, is);
        SDL_UnmapGPUTransferBuffer(g->device, g->loads);
        c = SDL_AcquireGPUCommandBuffer(g->device);
    }
    uint32_t id = 0;
    if (c) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ g->loads, 0 }, &(SDL_GPUBufferRegion){ m.vertices, 0, vs }, false);
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ g->loads, vs }, &(SDL_GPUBufferRegion){ m.indices, 0, is }, false);
        SDL_EndGPUCopyPass(p);
        if (submit(c)) id = list_add(&g->meshes, &m);
    }
    if (!id) {
        if (!problem[0]) fail("mesh");
        if (m.vertices) SDL_ReleaseGPUBuffer(g->device, m.vertices);
        if (m.indices) SDL_ReleaseGPUBuffer(g->device, m.indices);
    }
    return id;
}

static void shrink(Picture *p, const uint8_t *rgba, uint32_t w, uint32_t h) {
    static float linear[256];
    if (linear[255] == 0) for (int k = 0; k < 256; k++) { float x = (float)k / 255; linear[k] = x <= 0.04045f ? x / 12.92f : SDL_powf((x + 0.055f) / 1.055f, 2.4f); }
    p->w = w < 64 ? w : 64; p->h = h < 64 ? h : 64;
    p->small = SDL_calloc((size_t)p->w * p->h, 16);
    if (!p->small) return;
    for (uint32_t y = 0; y < p->h; y++) for (uint32_t x = 0; x < p->w; x++) {
        float *o = p->small + (y * p->w + x) * 4;
        for (uint32_t k = 0; k < 16; k++) {
            uint32_t px = (uint32_t)(((float)x + ((float)(k % 4) + 0.5f) / 4) * (float)w / (float)p->w), py = (uint32_t)(((float)y + ((float)(k / 4) + 0.5f) / 4) * (float)h / (float)p->h);
            const uint8_t *c = rgba + ((size_t)(py < h ? py : h - 1) * w + (px < w ? px : w - 1)) * 4;
            for (int i = 0; i < 3; i++) o[i] += linear[c[i]] / 16;
            o[3] += (float)c[3] / 255 / 16;
        }
    }
}

/* Two numbers made from all pixels in two different ways. */
static void picture_numbers(const uint8_t *rgba, size_t n, uint64_t *first, uint64_t *second) {
    uint64_t a = 0x9e3779b97f4a7c15ull ^ n, b = 0xc2b2ae3d27d4eb4full + n;
    for (size_t i = 0; i < n; i += 8) {
        uint64_t x = 0;
        memcpy(&x, rgba + i, n - i < 8 ? n - i : 8);
        a ^= x * 0x9fb21c651e98df25ull; a = (a << 31 | a >> 33) * 0x9e3779b185ebca87ull;
        b += x; b ^= b >> 29; b *= 0xbf58476d1ce4e5b9ull; b ^= b >> 32;
    }
    *first = a ^ a >> 32; *second = b;
}

/* An equal picture that is there already is used once more: the houses of a street wear the same plaster. */
uint32_t render_picture(uint64_t handle, const uint8_t *rgba, size_t n, uint32_t w, uint32_t h, uint32_t srgb) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    if (w == 0 || h == 0 || w > 16384 || h > 16384 || n != (size_t)w * h * 4) return fail("a picture's size does not fit its pixels");
    uint64_t first, second;
    picture_numbers(rgba, n, &first, &second);
    for (uint32_t k = 1; k <= g->pictures.count; k++) {
        Picture *p = list_at(&g->pictures, k);
        if (p->uses && p->first == first && p->second == second && p->wide == w && p->high == h && p->srgb == !!srgb) { p->uses++; return k; }
    }
    uint32_t levels = 1;
    for (uint32_t s = w > h ? w : h; s > 1; s >>= 1) levels++;
    if (!transfer(g, &g->loads, &g->loads_size, n, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return 0;
    SDL_GPUTexture *t = texture(g, srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, w, h, levels,
        SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false);
    void *at = t ? SDL_MapGPUTransferBuffer(g->device, g->loads, true) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (at) {
        memcpy(at, rgba, n);
        SDL_UnmapGPUTransferBuffer(g->device, g->loads);
        c = SDL_AcquireGPUCommandBuffer(g->device);
    }
    uint32_t id = 0;
    if (c) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        SDL_UploadToGPUTexture(p, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = g->loads }, &(SDL_GPUTextureRegion){ .texture = t, .w = w, .h = h, .d = 1 }, false);
        SDL_EndGPUCopyPass(p);
        if (levels > 1) SDL_GenerateMipmapsForGPUTexture(c, t);
        Picture made = { .texture = t, .uses = 1, .wide = w, .high = h, .srgb = !!srgb, .first = first, .second = second };
        if (srgb) shrink(&made, rgba, w, h);
        if (submit(c)) id = list_add(&g->pictures, &made);
        if (!id) SDL_free(made.small);
    }
    if (!id) { if (!problem[0]) fail("picture"); if (t) SDL_ReleaseGPUTexture(g->device, t); }
    return id;
}

/* numbers: colour 4, glow 3 and cutoff, metallic, roughness, has a normal map, two-sided. maps: colour, normal, orm, glow; 0 is none. */
uint32_t render_material(uint64_t handle, const float *numbers, size_t n, const uint32_t *maps, size_t mn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    if (n != 12 || mn != 4) return fail("material");
    Material m = { .used = true };
    memcpy(m.numbers, numbers, sizeof m.numbers);
    memcpy(m.maps, maps, sizeof m.maps);
    m.stamp = ++g->stamps;
    uint32_t id = list_add(&g->materials, &m);
    return id ? id : fail("memory");
}

static void small_color(const Picture *p, float u, float v, float *out) {
    if (!p || !p->small) { out[0] = out[1] = out[2] = out[3] = 1; return; }
    u -= SDL_floorf(u); v -= SDL_floorf(v);
    uint32_t x = (uint32_t)(u * (float)p->w), y = (uint32_t)(v * (float)p->h);
    SDL_memcpy(out, p->small + ((y < p->h ? y : p->h - 1) * p->w + (x < p->w ? x : p->w - 1)) * 4, 16);
}

static void tree_goes(Gpu *g, Mesh *m);

/* One more triangle that glows. `both`: it does so on both sides, so no side counts more than the other. */
static void glows_more(Glowing *w, const float *const q[3], const float *light, bool both) {
    float u[3], v[3];
    for (int i = 0; i < 3; i++) { u[i] = q[1][i] - q[0][i]; v[i] = q[2][i] - q[0][i]; }
    const float n[3] = { (u[1] * v[2] - u[2] * v[1]) / 2, (u[2] * v[0] - u[0] * v[2]) / 2, (u[0] * v[1] - u[1] * v[0]) / 2 }, area = SDL_sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(area > 0)) return;
    for (int i = 0; i < 3; i++) {
        if (!w->area) { w->low[i] = 1e30f; w->high[i] = -1e30f; }
        for (int k = 0; k < 3; k++) { w->low[i] = SDL_min(w->low[i], q[k][i]); w->high[i] = SDL_max(w->high[i], q[k][i]); }
        w->light[i] += light[i] * area * (both ? 2.0f : 1.0f);
        if (!both) w->way[i] += n[i];
    }
    w->area += area * (both ? 2.0f : 1.0f);
}

/* Makes a model known to rays: a tree over its triangles, each with one colour. `parts`: first index, count, material, whether light goes through it, and how many indices belong to a lamp. */
uint32_t render_solid(uint64_t handle, uint32_t id, const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    Mesh *m = mesh_at(g, id);
    if (!m || vn / 12 != m->vertex_count || in > m->index_count || pn % 5) return fail("the model's tree");
    uint32_t *looks = SDL_malloc(in / 3 * 8);
    if (!looks) return fail("memory");
    SDL_memset(looks, 0xff, in / 3 * 8);
    m->glows = false;
    SDL_zeroa(m->glowing);
    for (size_t p = 0; p < pn; p += 5) {
        const bool cloud = parts[p + 3] == 2;                /* see in_cloud in trace.metal */
        if ((parts[p + 3] && !cloud) || (uint64_t)parts[p] + parts[p + 1] > in) continue;
        const Material *a = list_at(&g->materials, parts[p + 2]);
        const Picture *color = a ? list_at(&g->pictures, a->maps[0]) : NULL, *glow = a ? list_at(&g->pictures, a->maps[3]) : NULL;   /* or of rock, see `land` in soft.metal */
        const float plain[12] = { 1, 1, 1, 1 }, *n = a ? a->numbers : plain;
        bool shines = n[4] + n[5] + n[6] > 0;
        m->glows |= shines;
        for (uint32_t t = parts[p] / 3; t < (parts[p] + parts[p + 1]) / 3; t++) {
            float c[4] = { 0 }, e[4] = { 0 };
            const float *q[3];
            for (int k = 0; k < 3; k++) q[k] = v + (size_t)ix[t * 3 + (uint32_t)k] * 12;
            const int looked = in > 300000 && !(n[7] > 0) ? 1 : 4;   /* the middle, and halfway to each corner. Where triangles are many, the middle does */
            for (int k = 0; k < looked; k++) {
                float w[3] = { 1 / 3.f, 1 / 3.f, 1 / 3.f }, one[4];
                if (k) { w[0] = w[1] = w[2] = 1 / 6.f; w[k - 1] = 4 / 6.f; }
                float tu = 0, tv = 0;
                for (int i = 0; i < 3; i++) { tu += q[i][6] * w[i]; tv += q[i][7] * w[i]; }
                small_color(color, tu, tv, one);
                for (int i = 0; i < 4; i++) c[i] += one[i] * n[i] / (float)looked;
                if (shines) { small_color(glow, tu, tv, one); for (int i = 0; i < 3; i++) e[i] += one[i] * n[4 + i] / (float)looked; }
            }
            if (n[4] < 0) {
                const float p[3] = { q[1][0] - q[0][0], q[1][1] - q[0][1], q[1][2] - q[0][2] }, r[3] = { q[2][0] - q[0][0], q[2][1] - q[0][1], q[2][2] - q[0][2] };
                const float x = p[1] * r[2] - p[2] * r[1], y = p[2] * r[0] - p[0] * r[2], z = p[0] * r[1] - p[1] * r[0];
                const float bare = SDL_clamp((SDL_sqrtf(x * x + z * z) / SDL_max(SDL_fabsf(y), 1e-9f) - 0.6f) / 0.42f, 0.f, 1.f);
                float one[4];
                small_color(glow, q[0][6], q[0][7], one);
                for (int i = 0; i < 3; i++) c[i] += (one[i] * -n[4 + i] - c[i]) * bare;
            }
            if (!cloud && n[7] > 0 && c[3] < n[7] * 0.7f) continue;    /* mostly a hole */
            uint32_t packed = (n[11] > 0 ? 1u << 24 : 0) | (cloud ? TREE_CLOUD : 0) | (t * 3 < parts[p] + parts[p + 4] ? 1u << 25 : 0);
            for (int i = 0; i < 3; i++) packed |= (uint32_t)(SDL_sqrtf(SDL_clamp(c[i], 0.f, 1.f)) * 255 + 0.5f) << (8 * i);
            looks[t * 2] = packed;
            looks[t * 2 + 1] = tree_glow(e[0], e[1], e[2]);
            if (cloud) continue;
            if (e[0] + e[1] + e[2] > 0) glows_more(&m->glowing[0], q, e, n[11] > 0);
            glows_more(&m->glowing[1], q, c, n[11] > 0);
        }
    }
    Tree none;
    if (m->making && beside_end(m->making, &none)) tree_free(&none);
    m->making = NULL;
    tree_goes(g, m);
    /* A small one is made at once. */
    if (in > 30000 && (m->making = beside_begin(v, m->vertex_count, ix, (uint32_t)in, looks, 100000))) return 1;
    bool ok = tree_of_mesh(&m->tree, v, m->vertex_count, ix, (uint32_t)in, looks, 100000);
    SDL_free(looks);
    return ok || fail("memory");
}
/* Takes the trees that are ready, or all when `wait`. False while one is still being made. */
static bool trees_made(Gpu *g, bool wait) {
    bool all = true;
    for (uint32_t k = 1; k <= g->meshes.count; k++) {
        Mesh *m = mesh_at(g, k);
        if (!m || !m->making) continue;
        if (!wait && !beside_done(m->making)) { all = false; continue; }
        beside_end(m->making, &m->tree);
        m->making = NULL;
        g->changed = true;
    }
    return all;
}

/* what: 0 mesh, 1 picture, 2 material. */
void render_free(uint64_t handle, uint32_t what, uint32_t id) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    if (what == 0) {
        Mesh *m = mesh_at(g, id);
        if (!m) return;
        if (!bent_borrows(m->bent)) { SDL_ReleaseGPUBuffer(g->device, m->vertices); SDL_ReleaseGPUBuffer(g->device, m->indices); }
        if (m->making) beside_end(m->making, &m->tree);
        tree_goes(g, m);
        bent_free(g, m->bent);
        SDL_zerop(m);
    } else if (what == 1) {
        shadows_old(g);                                      /* it may have had the holes of leaves */
        Picture *p = list_at(&g->pictures, id);
        if (p && p->uses > 1) p->uses--;
        else if (p && p->texture) { SDL_ReleaseGPUTexture(g->device, p->texture); SDL_free(p->small); SDL_zerop(p); }
    } else if (what == 2) {
        Material *m = list_at(&g->materials, id);
        if (m) SDL_zerop(m);
    } else sky_free(g, id);
}

/* Where the triangles of a mesh are among all of them, for particles that begin on its surface. */
static void triangles_of(void *gpu, uint32_t mesh, uint32_t out[2]) {
    const Mesh *m = mesh_at(gpu, mesh);
    out[0] = m && m->sent ? m->triangles : 0; out[1] = m && m->sent ? m->tree.triangles_n : 0;
}

/* The same of one that walks or bends, as it is in this picture. */
static bool body_of(void *gpu, uint32_t mesh, DustBody *out) {
    const Mesh *m = mesh_at(gpu, mesh);
    if (!m || !m->bent || !m->vertices || !m->indices || m->index_count < 3) return false;
    const uint32_t some = bent_indices(m->bent, m->index_count);
    if (some < 3) return false;
    *out = (DustBody){ m->vertices, m->indices, some, m->base };
    return true;
}

/* ---- one frame ---- */

/* Shared by a picture and its id picture. The order of the fields is the order in `Plan.ranges` in renderer.blood. */
typedef struct {
    uint32_t opaque, opaque_n, through, through_n, marks, marks_n, handles, handles_n, lines_n, top_lines_n, grid;
    uint32_t seen_draws, seen_order;                         /* how much of `draws` and `order` is for the camera */
    uint32_t shadows_n;
} Ranges;
typedef struct Draw { uint32_t kind, mesh, first, count, material, order, copies, unused; } Draw;
/* `atlas`: 0 for the sun, 1 for lamps. `layer`: which picture there. `looker`: its number for detail.c, counted from 1. */
/* What throws a shadow in one picture, from `Plan.cast`: the first `still_n` draws are of things that stand still. The two lookers: what looks for clusters, from 1. */
typedef struct { uint32_t atlas, layer, side, looker, draws, draws_n, still_looker, still_n; } ShadowView;
enum { VIEW_WORDS = sizeof(ShadowView) / 4 };
#define GIVEN (3 * 64 + 10 * 16)                               /* of the globals, what Blood sends */
#define GLOBALS (GIVEN + sizeof(Field))

typedef struct Frame {
    Gpu *g;
    SDL_GPUCommandBuffer *c;
    const float *globals, *plain;                           /* of the picture that is drawn, moved by a part of a pixel; and as they came */
    const Draw *draws; uint32_t draws_n;
    uint32_t order_n, instances_n;
    DetailTurn turn;
    const SkyPicture *pictured;                             /* the picture of a sky that this one has over it, or NULL */
    float share;                                             /* how many of the pixels of the finished picture are drawn, each way */
    SDL_GPUTexture *sky; bool draft;                        /* what lies over the sky, or NULL; and whether the rough one is good enough */
    float now[GLOBALS / 4], came[GLOBALS / 4];              /* what the two above point to */
} Frame;
static bool custom_behind(Frame *f, uint32_t w, uint32_t h, SDL_GPUTexture *near, uint32_t first, uint32_t n);   /* in custom.c */

/* What the processor sends for a picture of the window goes in commands of their own, all in one pass, that are handed in just before those of the picture. So it does not
   wait behind a pass of the picture before, and the next picture can begin while that one is still being lit. Everywhere else it goes where it stands. */
static struct { SDL_GPUCommandBuffer *of, *c; SDL_GPUCopyPass *pass; } sending;
SDL_GPUCopyPass *render_sends(SDL_GPUCommandBuffer *c) {
    if (!c || sending.of != c) return SDL_BeginGPUCopyPass(c);
    if (!sending.pass) sending.pass = SDL_BeginGPUCopyPass(sending.c);
    return sending.pass;
}
void render_sent(SDL_GPUCopyPass *p) { if (p != sending.pass) SDL_EndGPUCopyPass(p); }
static bool sends_begin(Gpu *g, SDL_GPUCommandBuffer *c) {
    sending.c = SDL_AcquireGPUCommandBuffer(g->device);
    sending.of = sending.c ? c : NULL;
    return sending.c || fail("command buffer");
}
/* `away`: the picture is given up. */
static bool sends_end(bool away) {
    SDL_GPUCommandBuffer *c = sending.c;
    if (sending.pass) SDL_EndGPUCopyPass(sending.pass);
    SDL_zero(sending);
    return !c || (away ? SDL_CancelGPUCommandBuffer(c) : SDL_SubmitGPUCommandBuffer(c) || fail("submit"));
}

/* With RENDER_TIMES set, says what each part of a picture costs. They then run one after another, so all together takes longer than usual. */
static bool part(Frame *f, const char *what) {
    static uint64_t last;
    if (clock_on) clock_part(what ? what : "handing over");
    if (!f->g->times) return true;
    if (!sends_end(false) || !submit(f->c)) return false;
    SDL_WaitForGPUIdle(f->g->device);
    uint64_t now = SDL_GetTicksNS();
    if (what) SDL_Log("%-12s %6.2f ms", what, (double)(now - last) / 1e6);
    f->c = SDL_AcquireGPUCommandBuffer(f->g->device);
    last = SDL_GetTicksNS();
    return f->c || fail("command buffer");
}

typedef struct { const void *at; size_t bytes; } Bytes;


static void film_drop(Gpu *g, FilmTargets *t);
static void drop_targets(Gpu *g) {
    Targets *t = &g->o->t;
    for (SDL_GPUTexture **k = &t->near[0]; k <= &t->tag_depth; k++) drop(g, k);
    film_drop(g, &t->film);
}

static bool target(Gpu *g, SDL_GPUTexture **t, SDL_GPUTextureFormat f, bool many) {
    if (*t) return true;
    SDL_GPUTextureUsageFlags use = f == DEPTH ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET : SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    if (!many) use |= SDL_GPU_TEXTUREUSAGE_SAMPLER;
    *t = texture(g, f, g->o->t.w, g->o->t.h, 1, use, many);
    return *t || fail("no memory for a picture of this size");
}

static bool fit(Gpu *g, uint32_t w, uint32_t h) {
    Targets *t = &g->o->t;
    bool much = (uint64_t)t->w * t->h > (uint64_t)(w + 128) * (h + 128) * 2;
    t->too_big = much ? t->too_big + 1 : 0;
    if (w <= t->w && h <= t->h && t->too_big < 240) return true;
    drop_targets(g);
    if (t->too_big >= 240) t->w = t->h = 0;
    uint32_t nw = (w + 127) / 128 * 128, nh = (h + 127) / 128 * 128;
    t->w = nw > t->w ? nw : t->w; t->h = nh > t->h ? nh : t->h; t->too_big = 0;
    return true;
}

static void view(SDL_GPURenderPass *r, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    SDL_SetGPUViewport(r, &(SDL_GPUViewport){ (float)x, (float)y, (float)w, (float)h, 0, 1 });
    SDL_SetGPUScissor(r, &(SDL_Rect){ (int)x, (int)y, (int)w, (int)h });
}

static void bind_vertex_stores(Frame *f, SDL_GPURenderPass *r) {
    SDL_GPUBuffer *b[3] = { f->g->o->stores[INSTANCES].buffer, f->g->o->stores[ORDER].buffer, f->g->o->stores[TAGS].buffer };
    SDL_BindGPUVertexStorageBuffers(r, 0, b, 3);
}

/* Draws records first .. first + n. `maps`: 0 none, 1 the colour picture of cut-out parts, 2 the whole material. */
static void draws(Frame *f, SDL_GPURenderPass *r, SDL_GPUGraphicsPipeline **p, uint32_t mask, uint32_t first, uint32_t n, int maps) {
    Gpu *g = f->g;
    SDL_GPUGraphicsPipeline *pipe = NULL;
    uint32_t mesh = 0, material = 0;
    SDL_GPUBuffer *bound = NULL, *corners = NULL;                /* figures of one skin share both */
    for (uint32_t k = first; k < first + n && k < f->draws_n; k++) {
        const Draw *d = &f->draws[k];
        if (d->kind & FLAT_KIND) continue;                       /* see flat.c */
        const bool many = d->kind & MANY, detail = !many && d->kind & DETAIL;
        Mesh *m = detail || many ? NULL : mesh_at(g, d->mesh);
        if (many ? !g->many || f->turn == DETAIL_SECOND : detail ? !g->detail || !(mask & DETAIL) : !m || f->turn == DETAIL_SECOND || d->copies == 0 || d->count == 0 || (uint64_t)d->first + d->count > m->index_count || (uint64_t)d->order + d->copies > f->order_n) continue;
        SDL_GPUGraphicsPipeline *usual = p[many ? d->kind & (KINDS - 1) : d->kind & mask], *want = usual;
        const uint32_t look = custom_of(g, d->material);
        if (look && many && (d->kind & (KINDS - 1)) == (MANY | BARK)) want = usual = p[MANY];
        if (look) want = custom_pipeline(g, look, usual);
        if (want != pipe) {
            SDL_BindGPUGraphicsPipeline(r, want); pipe = want; material = 0;
            if (want == g->thing[MANY | GRASS] || want == g->thing[MANY | DOT] || want == g->thing[MANY | DISC]) many_bind_pixels(g->many, r);
        }
        if (detail) {
            if (mesh != UINT32_MAX) detail_bind(g->detail, r);
            mesh = UINT32_MAX; bound = corners = NULL;
        } else if (many) {
            if (mesh != UINT32_MAX - 1) many_bind(g->many, r);
            mesh = UINT32_MAX - 1; bound = corners = NULL;
        } else if (d->mesh != mesh) {
            if (m->vertices != bound) SDL_BindGPUVertexBuffers(r, 0, &(SDL_GPUBufferBinding){ m->vertices, 0 }, 1);
            if (m->indices != corners) SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ m->indices, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            mesh = d->mesh; bound = m->vertices; corners = m->indices;
        }
        if ((maps == 2 || (maps == 1 && d->kind & CUT)) && d->material != material) {
            Material *a = list_at(&g->materials, d->material);
            if (!a || !a->used) continue;
            SDL_PushGPUFragmentUniformData(f->c, maps == 2 ? 1 : 0, a->numbers, sizeof a->numbers);
            SDL_GPUTextureSamplerBinding t[4];
            for (int i = 0; i < 4; i++) {
                SDL_GPUTexture *pic = picture_at(g, a->maps[i]);
                t[i] = (SDL_GPUTextureSamplerBinding){ pic ? pic : i == 1 ? g->flat : g->white, g->wrap };
            }
            SDL_BindGPUFragmentSamplers(r, 0, t, maps == 2 ? 4 : 1);
            material = d->material;
        }
        if (want != usual) custom_bind(g, look, r, d, p == g->through);
        if (clock_draws) clock_draw(d->kind, d->mesh);
        if (many) many_draw(g->many, r, d->mesh, d->first, d->count);
        else if (detail) detail_draw(g->detail, r, d->first, f->turn);
        else SDL_DrawGPUIndexedPrimitives(r, d->count, d->copies, d->first, (int32_t)m->base, d->order);
        if (many && (want != usual || is_folk(d->kind))) bind_vertex_stores(f, r);
    }
}

static bool upload(Gpu *g, SDL_GPUCommandBuffer *c, const Bytes *data) {
    uint64_t total = 0;
    for (int k = 0; k < STORES; k++) total += data[k].bytes;
    if (!transfer(g, &g->upload, &g->upload_size, total, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return false;
    for (int k = 0; k < STORES; k++) if (!store(g, k, (uint32_t)data[k].bytes)) return false;
    if (!total) return true;
    char *at = SDL_MapGPUTransferBuffer(g->device, g->upload, true);
    if (!at) return fail("transfer memory");
    uint32_t off = 0;
    for (int k = 0; k < STORES; k++) if (data[k].bytes) { memcpy(at + off, data[k].at, data[k].bytes); off += (uint32_t)data[k].bytes; }
    SDL_UnmapGPUTransferBuffer(g->device, g->upload);
    SDL_GPUCopyPass *p = render_sends(c);
    off = 0;
    for (int k = 0; k < STORES; k++) if (data[k].bytes) {
        uint32_t n = (uint32_t)data[k].bytes;
        SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ g->upload, off }, &(SDL_GPUBufferRegion){ g->o->stores[k].buffer, 0, n }, false);
        off += n;
    }
    render_sent(p);
    return true;
}

/* ---- light that has bounced ---- */

/* One number for all of `data`, going on from `h`. Four numbers side by side for much of it, as one alone has to wait for itself. What is read is copied first: read as another
   type in place, the compiler may read it before it was written. */
static uint64_t mix(uint64_t h, const void *data, size_t n) {
    const char *at = data;
    const uint64_t by = 0x9E3779B97F4A7C15ull;
    if (n >= 64) {
        uint64_t q[4] = { h, h ^ 0xD1B54A32D192ED03ull, h ^ 0x8CB92BA72F3D8DD7ull, h ^ 0xAAAAAAAAAAAAAAABull };
        for (; n >= 32; n -= 32, at += 32) {
            uint64_t w[4];
            memcpy(w, at, 32);
            for (int k = 0; k < 4; k++) { q[k] = (q[k] ^ w[k]) * by; q[k] ^= q[k] >> 29; }
        }
        for (int k = 1; k < 4; k++) { h = (q[0] ^ q[k]) * by; q[0] = h ^ h >> 29; }
        h = q[0];
    }
    for (; n >= 8; n -= 8, at += 8) { uint64_t w; memcpy(&w, at, 8); h = (h ^ w) * by; h ^= h >> 29; }
    if (n >= 4) { uint32_t w; memcpy(&w, at, 4); h = (h ^ w) * by; h ^= h >> 29; }
    return h;
}

static SDL_GPUBuffer *buffer(Gpu *g, uint32_t size, SDL_GPUBufferUsageFlags use) { return SDL_CreateGPUBuffer(g->device, &(SDL_GPUBufferCreateInfo){ .usage = use, .size = size }); }

static void solids_free(Bounced *b) {
    SDL_free(b->solids); SDL_free(b->boxes); SDL_free(b->order); SDL_free(b->top); SDL_free(b->things); SDL_free(b->table); SDL_free(b->shines); SDL_free(b->at_lamp);
    b->solids = NULL; b->boxes = NULL; b->order = b->table = NULL; b->top = NULL; b->things = NULL; b->shines = NULL; b->at_lamp = NULL; b->shines_n = b->shines_room = b->shown_n = 0;
    b->room = b->solids_n = b->objects = 0;
}

#include "trees.c"

/* Where the grids of probes stand. A small scene gets one that covers it all and stays where it is. Around a big one the finest follows the camera in
   whole steps, so that its probes stay at the same places of the world, and coarser ones reach farther. */
static void place_grids(Field *f, int32_t cell[GRIDS][3], const float *low, const float *high, const float *eye) {
    const float cells[3] = { PROBES_X - 1, PROBES_Y - 1, PROBES_Z - 1 };
    float need = 0;
    for (int k = 0; k < 3; k++) need = SDL_max(need, (high[k] - low[k]) / (cells[k] - 1));
    float gap = 0.5f;
    if (need < gap) { gap = 0.08f; while (gap < need) gap *= 1.25f; }
    uint32_t n = 0;
    for (; n < GRIDS; n++) {
        for (int k = 0; k < 3; k++) {
            float wide = gap * cells[k], from;
            if (high[k] - low[k] <= wide - gap) from = SDL_floorf(((low[k] + high[k]) / 2 - wide / 2) / gap + 0.5f) * gap;
            else from = SDL_clamp(SDL_floorf((eye[k] - wide / 2) / gap + 0.5f) * gap, SDL_floorf((low[k] - gap / 2) / gap) * gap, SDL_ceilf((high[k] + gap / 2 - wide) / gap) * gap);
            cell[n][k] = (int32_t)SDL_floorf(from / gap + 0.5f);
            f->level[n][k] = from + gap * 0.37f * (k == 1);  /* floors like to be at whole numbers, and probes should not be in them */
        }
        f->level[n][3] = gap;
        if (need <= gap) { n++; break; }
        gap *= 2;
    }
    f->field[0] = n; f->field[2] = n == 1 ? 256 : n == 2 ? 192 : 128;     /* rays per probe: about as much work for every scene */
}

static SDL_GPUComputePass *computing(Frame *f, SDL_GPUComputePipeline *p, SDL_GPUTexture *t0, SDL_GPUTexture *t1, SDL_GPUBuffer *out, SDL_GPUBuffer *const *in, uint32_t n) {
    SDL_GPUStorageTextureReadWriteBinding t[2] = { { .texture = t0, .cycle = false }, { .texture = t1, .cycle = false } };
    SDL_GPUStorageBufferReadWriteBinding b = { .buffer = out, .cycle = false };
    SDL_GPUComputePass *c = SDL_BeginGPUComputePass(f->c, t, (t0 != NULL) + (t1 != NULL), &b, out != NULL);
    if (!c) { fail("computing"); return NULL; }
    SDL_BindGPUComputePipeline(c, p);
    if (n) SDL_BindGPUComputeStorageBuffers(c, 0, in, n);
    return c;
}

/* Whether no number of the light is another by more than a little. */
static bool slowly(Bounced *b, const float *lights, uint32_t n, const float *sky) {
    n = SDL_min(n, MOST_LIGHTS);
    bool little = b->lamps_were_n == n;
    for (uint32_t k = 0; k < n * 16 + 12; k++) {
        const float now = k < 12 ? sky[k] : lights[k - 12], was = b->lamps_were[k];
        little &= SDL_fabsf(now - was) <= 0.003f * (1 + SDL_fabsf(was));
        b->lamps_were[k] = now;
    }
    b->lamps_were_n = n;
    return little;
}

/* Takes up to `most` of the `near` finest probes that stand around a box to be filled again, looking at no more than `looks` of them. Returns at how many it looked. */
static uint32_t around(Bounced *b, const Field *f, const float *box, uint32_t *next, uint32_t near, uint32_t most, uint32_t looks) {
    static const int32_t SIZE[3] = { PROBES_X, PROBES_Y, PROBES_Z };
    uint32_t k = 0;
    for (; k < looks && most && b->jobs_n < SDL_arraysize(b->jobs); k++) {
        const uint32_t q = (*next)++ * 1237u % near, l = q / PROBES, p = q % PROBES;
        const int32_t kept[3] = { p % PROBES_X, p / PROBES_X % PROBES_Y, p / (PROBES_X * PROBES_Y) };
        bool in = true;
        for (int a = 0; a < 3; a++) {
            const float gap = f->level[l][3], at = f->level[l][a] + (float)((kept[a] - f->turned[l][a]) & (SIZE[a] - 1)) * gap, by = gap * (l ? 1.5f : 2.5f);
            in &= at > box[a] - by && at < box[a + 3] + by;
        }
        if (in) { b->jobs[b->jobs_n++] = q; most--; }
    }
    return k;
}

/* Works out which probes are to be filled, and says what to send to the graphics card for it. `lights`: all lamps, seen or not.
   For `draw` all or none, so that the same scene always gets the same light. For `live` those that came in view, and after a change
   some of all in every picture, until the change has gone round. */
static bool bounced(Frame *f, bool live, const uint32_t *which, const float *lights, uint32_t lights_n, const float *instances, uint32_t n, Bytes *data) {
    Gpu *g = f->g;
    Bounced *b = &g->o->b;
    const float *eye = f->plain + 48;
    b->jobs_n = 0;
    if (!trees(g, f->c)) return false;
    uint64_t h = 0x1234567;
    for (uint32_t i = 0; i < n; i++) if (which[i]) {
        Mesh *m = mesh_at(g, which[i]);
        h = mix(h, (uint32_t[3]){ which[i], m ? stamp(g, m) : 0, m ? m->tree.triangles_n : 0 }, 12); h = mix(h, instances + (size_t)i * 28, 112);
    }
    h = custom_shine(g, h);
    b->glow = f->came[83];
    h = mix(h, &b->glow, 4);
    b->moves = false;
    if (h != b->objects) {
        b->objects = 0;
        if (!solids(g, instances, which, n, b->low, b->high)) return false;
        b->objects = h;
        if (b->anew) b->made_for = 0;
    }
    h = mix(h, lights, (size_t)lights_n * 64);
    h = mix(mix(h, f->plain + 56, 48), f->plain + 71, 4);    /* the sky's three colours, and how much it lights */
    const uint64_t lit = mix(mix(mix(0x1234567, lights, (size_t)lights_n * 64), f->plain + 56, 48), f->plain + 71, 4);
    b->slowly = slowly(b, lights, lights_n, f->plain + 56) && lit != b->lit;
    b->moves &= lit == b->lit;
    b->lit = lit;
    Field want = { 0 };
    int32_t cell[GRIDS][3] = { 0 };
    float at[3] = { eye[0], eye[1], eye[2] };
    if (b->solids_n) {
        if (eye[3] == 0) for (int k = 0; k < 3; k++) at[k] = (b->low[k] + b->high[k]) / 2;
        place_grids(&want, cell, b->low, b->high, at);
    }
    want.field[1] = SDL_min(lights_n, MOST_LIGHTS);
    const uint32_t all = want.field[0] * PROBES;
    const bool scene = h != b->scene || !b->made_for;
    h = mix(h, &want, sizeof want);
    const uint64_t place = h;
    bool fresh = !b->made_for || !live;
    if (!all) { lamplight(b, lights, want.field[1], at, want.lamplight); b->field = want; b->made_for = 0; b->left = 0; return true; }
    static const int32_t SIZE[3] = { PROBES_X, PROBES_Y, PROBES_Z };
    if (live && !fresh) {
        fresh = want.field[0] != b->field.field[0];
        for (uint32_t l = 0; l < want.field[0] && !fresh; l++) fresh = want.level[l][3] != b->field.level[l][3];
    }
    if (live) for (uint32_t l = 0; l < want.field[0]; l++) for (int k = 0; k < 3; k++) want.turned[l][k] = cell[l][k] & (SIZE[k] - 1);
    if (!fresh && place != b->made_for) {                    /* the grids moved: those that came in at the front have nothing yet */
        for (uint32_t l = 0; l < want.field[0]; l++) for (int32_t p = 0; p < PROBES; p++) {
            const int32_t at[3] = { p % PROBES_X, p / PROBES_X % PROBES_Y, p / (PROBES_X * PROBES_Y) };
            bool known = true;
            for (int k = 0; k < 3; k++) { int32_t old = at[k] + cell[l][k] - b->cell[l][k]; known &= old >= 0 && old < SIZE[k]; }
            if (known) continue;
            const int32_t q[3] = { (at[0] + want.turned[l][0]) & 15, (at[1] + want.turned[l][1]) & 7, (at[2] + want.turned[l][2]) & 15 };
            b->jobs[b->jobs_n++] = l * PROBES + (uint32_t)(q[0] + q[1] * PROBES_X + q[2] * PROBES_X * PROBES_Y);
        }
        if (b->jobs_n > all / 2) fresh = true;
    }
    const bool moved = place != b->made_for;
    b->rounds = 1; b->hurried = live ? b->jobs_n : 0;
    if (fresh ? !live && place == b->made_for : !scene && !b->left && !b->later_n && !b->jobs_n) { b->field = want; b->field.many[3] = b->shown_n; lamplight(b, lights, want.field[1], at, b->field.lamplight); b->made_for = place; b->jobs_n = 0; return true; }
    if (fresh) {
        for (uint32_t k = 0; k < all; k++) b->jobs[k] = k;
        b->jobs_n = all; b->rounds = BOUNCES + 1; b->later_n = 0; b->hurried = b->left = live ? all : 0;
    } else {
        /* The two finest grids get two of three, as what is near counts most. So few that a picture stays in time even when all of them need FINE rays. */
        const uint32_t near = SDL_min(all, 2 * PROBES), far = all - near;
        const uint32_t most = all / (want.field[0] * 8 + 12);
        /* Lamps and the sky change the light everywhere. A thing that moves changes it around itself first of all: those probes get two of three, and
           fewer are enough. Once it stands still the others follow. */
        /* A lamp that was switched on should light the room at once. When the light changes in one picture after another, more would only cost more. */
        b->restless = scene ? SDL_min(b->restless + 1, 16u) : b->restless / 2;
        /* When nothing moves there is time, and the sooner all is done the sooner nothing has to be drawn any more. */
        const bool resting = live && g->o->past.quiet > 8;
        b->changing = scene;
        if (scene) { b->lit_left = b->moves ? b->lit_left : all; b->mild = b->moves ? 30 : 0; } else if (b->mild) b->mild--;
        uint32_t room = SDL_min(b->moves ? most / 8 : b->slowly ? most / 4 : b->restless > 8 ? most * 3 / 8 : scene || b->lit_left || resting ? most : most / (b->mild ? 4 : 2), all - b->jobs_n);
        if (b->moves) (void)around(b, &want, b->moved, &b->close, near, most / 4, near);
        if (b->kept_left) b->kept_left -= around(b, &want, b->kept, &b->kept_next, near, most / (b->moves ? 8 : 4), SDL_min(b->kept_left, near));
        b->lit_left -= SDL_min(b->lit_left, room);
        /* One of three goes to the far ones. Twice is enough for them, what a third time brings nobody sees from so far away. */
        if (scene) b->left = far ? SDL_max(far * 3 * 2, near * 3 / 2 * BOUNCES) : near * BOUNCES;
        for (uint32_t k = 0; k < b->hurried && b->later_n < SDL_arraysize(b->later); k++) b->later[b->later_n++] = b->jobs[k];
        for (; room && b->later_n; room--) b->jobs[b->jobs_n++] = b->later[--b->later_n];
        /* Not one after another, so that a change does not walk through the room. */
        for (; room && b->left; room--, b->left--) {
            const uint32_t k = b->next++;
            b->jobs[b->jobs_n++] = !far ? k * 1237u % near : k % 3 < 2 ? (k / 3 * 2 + k % 3) * 1237u % near : near + k / 3 * 1237u % far;
        }
    }
    b->made_for = place;
    b->field = want;
    memcpy(b->cell, cell, sizeof cell);
    data[JOBS] = (Bytes){ b->jobs, b->jobs_n * 4 };
    const bool other = scene || fresh || (moved && shines_far(b, eye));
    if (other) shines_choose(b, lights, want.field[1], eye);
    b->field.many[3] = b->shown_n;
    lamplight(b, lights, want.field[1], at, b->field.lamplight);
    if (other) {
        for (uint32_t i = 0; i < b->solids_n; i++) {         /* as Plan.cast decides it for the shadow pictures */
            Solid *s = &b->solids[i];
            const float *box = b->boxes + (size_t)b->order[i] * 6;
            SDL_zeroa(s->free_glow); SDL_zeroa(s->free_all);
            for (uint32_t k = 0; k < want.field[1]; k++) {
                const float *l = lights + k * 16;
                if (l[7] < 0.5f) continue;
                float close = SDL_min(l[3] * 0.04f, 0.4f);
                bool around = true, next_to = true;
                for (int a = 0; a < 3; a++) {
                    around &= l[a] >= box[a] && l[a] <= box[a + 3];
                    next_to &= box[a] >= l[a] - close && box[a + 3] <= l[a] + close;
                }
                if (around) s->free_glow[k / 32] |= 1u << (k % 32);
                if (next_to) s->free_all[k / 32] |= 1u << (k % 32);
            }
        }
        data[SOLIDS] = (Bytes){ b->solids, b->solids_n * sizeof(Solid) };
        data[TOP] = (Bytes){ b->top, b->top_n * sizeof(TreeNode) };
        data[LIGHTS] = (Bytes){ b->lit_by, (want.field[1] + b->shown_n) * 64 };
    }
    uint64_t now = 0x1234567;                                /* the scene alone, without where the grids are */
    now = mix(b->objects, lights, (size_t)lights_n * 64);
    b->scene = mix(mix(now, f->plain + 56, 48), f->plain + 71, 4);
    if (b->ways_n != want.field[2]) {
        b->ways_n = want.field[2];
        for (uint32_t k = 0; k < b->ways_n + FINE + FINE / 2; k++) {      /* three sets, each even over the ball by itself */
            const uint32_t from = k < b->ways_n ? 0 : k < b->ways_n + FINE ? b->ways_n : b->ways_n + FINE, of = !from ? b->ways_n : from == b->ways_n ? FINE : FINE / 2, i = k - from;
            float z = 1 - (2 * (float)i + 1) / (float)of, r = SDL_sqrtf(SDL_max(1 - z * z, 0.f)), a = (float)i * 2.39996323f, x = SDL_cosf(a) * r, y = SDL_sinf(a) * r;
            float *o = b->ways + k * 4;
            o[0] = 0.8f * x - 0.36f * y + 0.48f * z; o[1] = 0.6f * x + 0.48f * y - 0.64f * z; o[2] = 0.8f * y + 0.6f * z; o[3] = 0;    /* turned, so that no ray runs along a wall */
        }
        data[WAYS] = (Bytes){ b->ways, (b->ways_n + FINE + FINE / 2) * 16 };
    }
    return true;
}

/* For rays that take shadows from the pictures: which are whose, and where they are. `known`: look into them. Else every lamp counts as one without
   a picture, and a ray finds out. */
static void push_pictures(Frame *f, bool known) {
    int32_t none[MOST_LIGHTS];
    for (uint32_t k = 0; k < MOST_LIGHTS; k++) none[k] = -1;
    SDL_PushGPUComputeUniformData(f->c, 1, known ? f->g->o->shown : none, sizeof none);
    SDL_PushGPUComputeUniformData(f->c, 2, f->g->o->places, sizeof f->g->o->places);
}

static bool fill_probes(Frame *f) {
    Gpu *g = f->g;
    Bounced *b = &g->o->b;
    const uint32_t w = PROBES_X * PROBES_Z, h = PROBES_Y * GRIDS, each = b->field.field[2], rays = b->jobs_n * each;
    const bool all = b->rounds > 1;
    if (!rays) return true;
    if (!b->far) {
        const SDL_GPUTextureUsageFlags use = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
        b->soft = texture(g, HDR, w * PROBE_SIDE, h * PROBE_SIDE, 1, use, false);
        b->sharp = texture(g, HDR, w * PROBE_SIDE, h * PROBE_SIDE, 1, use, false);
        b->far = texture(g, SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT, w * PROBE_FAR_SIDE, h * PROBE_FAR_SIDE, 1, use, false);
        b->first_soft = texture(g, HDR, w * PROBE_SIDE, h * PROBE_SIDE, 1, use, false);
        b->first_sharp = texture(g, HDR, w * PROBE_SIDE, h * PROBE_SIDE, 1, use, false);
        if (!b->soft || !b->sharp || !b->far || !b->first_soft || !b->first_sharp) return fail("no memory for the light");
    }
    if (b->rays_room < rays) {
        if (b->hits) SDL_ReleaseGPUBuffer(g->device, b->hits);
        if (b->light) SDL_ReleaseGPUBuffer(g->device, b->light);
        const SDL_GPUBufferUsageFlags use = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
        b->hits = buffer(g, rays * 16, use); b->light = buffer(g, rays * 4, use);
        b->rays_room = b->hits && b->light ? rays : 0;
        if (!b->rays_room) return fail("no memory for the light");
    }
    float globals[GLOBALS / 4];
    memcpy(globals, f->plain, GLOBALS);
    Field *field = (Field *)(globals + GIVEN / 4);
    SDL_PushGPUComputeUniformData(f->c, 0, globals, GLOBALS);
    SDL_GPUComputePass *c;
    Store *s = g->o->stores;
    SDL_GPUBuffer *ways = s[WAYS].buffer, *jobs = s[JOBS].buffer, *scene[8] = { s[SOLIDS].buffer, s[TOP].buffer, g->nodes, g->triangles, s[LIGHTS].buffer, ways, jobs, b->hits },
        *hits[3] = { b->hits, ways, jobs }, *light[3] = { b->light, ways, jobs };
    const SDL_GPUTextureSamplerBinding pictures[2] = { { g->o->shadows->sun, g->compare }, { g->o->shadows->lamps, g->compare } };
    /* The pictures of the sun follow the camera, and what `draw` draws may not depend on what was drawn before. */
    push_pictures(f, g->o->live);
    if (!(c = computing(f, g->trace, NULL, NULL, b->hits, scene, 7))) return false;
    SDL_BindGPUComputeSamplers(c, 0, pictures, 2);
    SDL_DispatchGPUCompute(c, each / 32, b->jobs_n, 1);
    SDL_EndGPUComputePass(c);
    if (!(c = computing(f, g->distance, b->far, NULL, NULL, hits, 3))) return false;
    SDL_DispatchGPUCompute(c, b->jobs_n, 1, 1);
    SDL_EndGPUComputePass(c);
    b->picture = (b->picture + 1) & 0x1fff;
    const int32_t few = b->changing && !all ? FEW | (int32_t)b->picture << 17 : 0;
    field->field[3] = b->hurried | few;
    SDL_PushGPUComputeUniformData(f->c, 0, globals, GLOBALS);
    push_pictures(f, g->o->live);
    if (!(c = computing(f, g->first, b->first_soft, b->first_sharp, NULL, scene, 8))) return false;
    SDL_BindGPUComputeSamplers(c, 0, pictures, 2);
    SDL_DispatchGPUCompute(c, b->jobs_n, 1, 1);
    SDL_EndGPUComputePass(c);
    /* The first round of a new scene has only what lamps, the sky and glowing things give at once; each further one adds a bounce. */
    for (uint32_t k = 0; k < b->rounds; k++) {
        field->field[3] = all ? k : 1;
        SDL_PushGPUComputeUniformData(f->c, 0, globals, GLOBALS);
        if (field->field[3]) {
            if (!(c = computing(f, g->bounce, NULL, NULL, b->light, hits, 3))) return false;
            SDL_BindGPUComputeSamplers(c, 0, (SDL_GPUTextureSamplerBinding[2]){ { b->soft, g->clamp }, { b->far, g->clamp } }, 2);
            SDL_DispatchGPUCompute(c, each / 32, b->jobs_n, 1);
            SDL_EndGPUComputePass(c);
        }
        if (!(c = computing(f, g->gather, b->soft, b->sharp, NULL, light, 3))) return false;
        SDL_BindGPUComputeSamplers(c, 0, (SDL_GPUTextureSamplerBinding[2]){ { b->first_soft, g->clamp }, { b->first_sharp, g->clamp } }, 2);
        SDL_DispatchGPUCompute(c, b->jobs_n, 1, 1);
        SDL_EndGPUComputePass(c);
    }
    return true;
}

/* `from`, `n`: which of its draws. `to`: another picture than its own. `more`: over what is there already. `flats`: with the flat things. */
static bool shadow_view(Frame *f, const ShadowView *v, const float *clip, uint32_t from, uint32_t n, SDL_GPUTexture *to, bool more, bool flats) {
    SDL_GPUGraphicsPipeline *shadow[KINDS] = { 0 };
    for (int k = 0; k < 2; k++) { shadow[k] = f->g->shadow[v->atlas * 2 + k]; shadow[DETAIL + k] = f->g->shadow_detail[v->atlas * 2 + k]; }
    memcpy(shadow + MANY, f->g->shadow_many[v->atlas], sizeof f->g->shadow_many[v->atlas]);
    SDL_GPUDepthStencilTargetInfo d = { .texture = to ? to : v->atlas ? f->g->o->shadows->lamps : f->g->o->shadows->sun, .clear_depth = 1, .load_op = more ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR,
        .store_op = SDL_GPU_STOREOP_STORE, .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE, .layer = to ? 0 : (uint8_t)v->layer };
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, NULL, 0, &d);
    if (!r) return fail("shadows");
    bind_vertex_stores(f, r);
    view(r, 0, 0, v->side, v->side);
    SDL_PushGPUVertexUniformData(f->c, 0, clip, 96);
    draws(f, r, shadow, CUT | DETAIL, from, n, 1);
    if (flats) flat_shadow(f, r, v->atlas);
    SDL_EndGPURenderPass(r);
    return true;
}

/* Which of the shadow pictures are made, a bit for each: all that are, those that begin with what is kept, and those whose kept part is made too. */
typedef struct { uint32_t wanted, laid, made; } ShadowWork;

static bool shadow_views(Frame *f, const ShadowView *v, const float *places, uint32_t n, ShadowWork work) {
    Shadows *o = f->g->o->shadows;
#define AT(k) (v[k].atlas * SUN_VIEWS + v[k].layer)
    for (uint32_t k = 0; k < n; k++) if (work.made >> k & 1 && !shadow_view(f, v + k, places + (size_t)k * 24, v[k].draws, v[k].still_n, o->kept[AT(k)], false, false)) return false;
    if (work.laid) {
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(f->c);
        if (!p) return fail("shadows");
        for (uint32_t k = 0; k < n; k++) if (work.laid >> k & 1) SDL_CopyGPUTextureToTexture(p, &(SDL_GPUTextureLocation){ .texture = o->kept[AT(k)] },
            &(SDL_GPUTextureLocation){ .texture = v[k].atlas ? o->lamps : o->sun, .layer = v[k].layer }, v[k].side, v[k].side, 1, false);
        SDL_EndGPUCopyPass(p);
    }
#undef AT
    for (uint32_t k = 0; k < n; k++) if (work.wanted >> k & 1) {
        const uint32_t past = work.laid >> k & 1 ? v[k].still_n : 0;
        if (!shadow_view(f, v + k, places + (size_t)k * 24, v[k].draws + past, v[k].draws_n - past, NULL, past > 0, true)) return false;
    }
    return true;
}

static SDL_GPUColorTargetInfo colour(SDL_GPUTexture *many, SDL_GPUTexture *one) {
    return (SDL_GPUColorTargetInfo){ .texture = many, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = one ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE,
        .resolve_texture = one, .cycle = false, .cycle_resolve_texture = false };
}
static SDL_GPUDepthStencilTargetInfo depth(SDL_GPUTexture *t, bool load, bool keep) {
    return (SDL_GPUDepthStencilTargetInfo){ .texture = t, .clear_depth = 1, .load_op = load ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR,
        .store_op = keep ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE, .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE,
        .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE, .cycle = false };
}

typedef struct { SDL_GPUTexture *to[4]; uint32_t w, h; SDL_GPUGraphicsPipeline *how; const SDL_GPUTextureSamplerBinding *in; uint32_t in_n; SDL_GPUBuffer *const *buffers; uint32_t buffers_n; bool add; void (*then)(Frame *f, SDL_GPURenderPass *r); } Whole;

/* A pass that covers w by h pixels of a picture, or of up to four. */
static bool whole(Frame *f, const Whole *a) {
    SDL_GPUColorTargetInfo ct[4];
    uint32_t n = 0;
    for (; n < 4 && a->to[n]; n++) ct[n] = colour(a->to[n], NULL);
    for (uint32_t k = 0; k < n; k++) if (a->add) { ct[k].load_op = SDL_GPU_LOADOP_LOAD; ct[k].cycle = false; } else ct[k].load_op = SDL_GPU_LOADOP_DONT_CARE;
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, ct, n, NULL);
    if (!r) return fail("pass");
    view(r, 0, 0, a->w, a->h);
    if (a->buffers_n) SDL_BindGPUFragmentStorageBuffers(r, 0, a->buffers, a->buffers_n);
    SDL_BindGPUGraphicsPipeline(r, a->how);
    SDL_BindGPUFragmentSamplers(r, 0, a->in, a->in_n);
    SDL_DrawGPUPrimitives(r, 3, 1, 0, 0);
    if (a->then) a->then(f, r);
    SDL_EndGPURenderPass(r);
    return true;
}
#define WHOLE(...) whole(f, &(Whole){ __VA_ARGS__ })
#define IN(...) .in = (SDL_GPUTextureSamplerBinding[]){ __VA_ARGS__ }, .in_n = SDL_arraysize(((SDL_GPUTextureSamplerBinding[]){ __VA_ARGS__ }))

static void push(Frame *f, const float *globals) {
    SDL_PushGPUVertexUniformData(f->c, 0, globals, GLOBALS);
    SDL_PushGPUFragmentUniformData(f->c, 0, globals, GLOBALS);
}

/* Points spread evenly over a pixel, from -0.5 to 0.5. */
static float spread(uint32_t k, uint32_t base) {
    float r = 0, part = 1;
    for (; k; k /= base) { part /= (float)base; r += part * (float)(k % base); }
    return r - 0.5f;
}

#include "air.c"
#include "sky.c"

/* One picture with one look per pixel, w by h, into `hdr`: first what each pixel shows, then all light on it, once. */
/* Which tiles show something smooth, then rays for those only. The graphics card counts them itself: a wood has none, and costs next to nothing. */
static bool reflections(Frame *f, uint32_t w, uint32_t h, SDL_GPUTextureSamplerBinding depths, SDL_GPUTextureSamplerBinding ways, SDL_GPUTextureSamplerBinding base,
                        SDL_GPUTextureSamplerBinding soft, SDL_GPUTextureSamplerBinding far) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const Own *lent = lit(g->o);
    const uint32_t need = (8 + 2 * ((w + 15) / 16) * ((h + 15) / 16)) * 4;
    if (!g->sorted.buffer || g->sorted.room < need) {
        if (g->sorted.buffer) SDL_ReleaseGPUBuffer(g->device, g->sorted.buffer);
        g->sorted.room = need + need / 2;
        if (!(g->sorted.buffer = buffer(g, g->sorted.room, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_BUFFERUSAGE_INDIRECT))) return fail("no memory for reflections");
    }
    SDL_GPUBuffer *sorted = g->sorted.buffer, *scene[6] = { lent->stores[SOLIDS].buffer, lent->stores[TOP].buffer, g->nodes, g->triangles, lent->stores[LIGHTS].buffer, sorted };
    const SDL_GPUTextureSamplerBinding what = { t->what, g->clamp }, sun = { g->o->shadows->sun, g->compare }, views = { g->o->shadows->lamps, g->compare };
    SDL_PushGPUComputeUniformData(f->c, 0, f->globals, GLOBALS);
    for (uint32_t k = 0; k < 2; k++) {
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(f->c, NULL, 0, &(SDL_GPUStorageBufferReadWriteBinding){ .buffer = sorted, .cycle = false }, 1);
        if (!c) return fail("computing");
        SDL_BindGPUComputePipeline(c, k ? g->tiles : g->tiles_none);
        if (k) SDL_BindGPUComputeSamplers(c, 0, (SDL_GPUTextureSamplerBinding[2]){ base, what }, 2);
        SDL_DispatchGPUCompute(c, k ? (w + 15) / 16 : 1, k ? (h + 15) / 16 : 1, 1);
        SDL_EndGPUComputePass(c);
    }
    /* Where no ray starts, there is none: less than 0 in the fourth number. */
    SDL_GPUColorTargetInfo none[2] = { colour(t->mirror[0], NULL), colour(t->mirror[1], NULL) };
    none[0].clear_color.a = none[1].clear_color.a = -1;
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, none, 2, NULL);
    if (!r) return fail("reflections");
    SDL_EndGPURenderPass(r);
    if (!part(f, "reflections, where")) return false;

    for (uint32_t k = 0; k < 4; k++) {                       /* for smooth things, for rough ones, and those spread out twice */
        SDL_PushGPUComputeUniformData(f->c, 0, f->globals, GLOBALS);
        SDL_GPUTexture *to = k == 0 ? t->mirror_fine : t->mirror[(k - 1) & 1];
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(f->c, &(SDL_GPUStorageTextureReadWriteBinding){ .texture = to, .cycle = false }, 1, NULL, 0);
        if (!c) return fail("computing");
        SDL_BindGPUComputePipeline(c, k == 0 ? g->reflect_fine : k == 1 ? g->reflect : g->reflect_smooth);
        SDL_BindGPUComputeStorageBuffers(c, 0, k < 2 ? scene : &sorted, k < 2 ? 6 : 1);
        if (k < 2) push_pictures(f, true); else SDL_PushGPUComputeUniformData(f->c, 1, (uint32_t[4]){ k - 2 }, 16);
        SDL_BindGPUComputeSamplers(c, 0, (SDL_GPUTextureSamplerBinding[9]){ depths, ways, base, k < 2 ? soft : (SDL_GPUTextureSamplerBinding){ t->mirror[k & 1], g->clamp }, far, what, sun, views, { f->sky ? f->sky : g->brdf, g->clamp } }, k < 2 ? 9 : 4);
        SDL_DispatchGPUComputeIndirect(c, sorted, k ? 16 : 0);
        SDL_EndGPUComputePass(c);
        if (!part(f, (const char *[4]){ "reflections, smooth things", "reflections, rough things", "reflections spread", "reflections spread again" }[k])) return false;
    }
    return true;
}

static bool look(Frame *f, const Ranges *n, uint32_t w, uint32_t h, bool first) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const Own *lent = lit(g->o);
    const Bounced *b = &lent->b;
    SDL_GPUTexture **near = &t->near[t->now];
    if (!target(g, near, DEPTH, false) || !target(g, &t->open, GREY, false) || !target(g, &t->ways, HDR, false) || !target(g, &t->base, PLAIN, false)
        || !target(g, &t->what, WHAT, false) || !target(g, &t->glow, SPILL, false) || !target(g, &t->hdr, HDR, false)) return false;
    for (int k = 0; k < 4; k++) if (!target(g, &t->shade[k], PLAIN, false)) return false;
    const SDL_GPUTextureUsageFlags computed = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    for (int k = 0; k < 2; k++) if (!t->mirror[k] && !(t->mirror[k] = texture(g, HDR, (t->w + 1) / 2, (t->h + 1) / 2, 1, computed | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, false))) return fail("no memory for a picture of this size");
    if (!t->mirror_fine && !(t->mirror_fine = texture(g, HDR, t->w, t->h, 1, computed, false))) return fail("no memory for a picture of this size");

    /* Heavy models: the second time only what the last picture hid wrongly. For `draw` once more with what this picture shows, so that
       the picture before leaves no trace, and with that also its other looks. */
    const bool again = first && !g->o->live && g->detail && detail_waits(g->detail);
    for (f->turn = first ? DETAIL_FIRST : DETAIL_ALL; ; ) {
        const bool more = f->turn == DETAIL_SECOND;
        if (more && !detail_again(g->detail, f->c, g->o->stores[INSTANCES].buffer, *near, g->clamp)) return fail("detailed models");
        push(f, f->globals);
        SDL_GPUDepthStencilTargetInfo dt = depth(*near, more, true);
        SDL_GPUColorTargetInfo ct[4] = { colour(t->ways, NULL), colour(t->base, NULL), colour(t->what, NULL), colour(t->glow, NULL) };
        for (int k = 0; k < 4; k++) if (more) { ct[k].load_op = SDL_GPU_LOADOP_LOAD; ct[k].cycle = false; }
        SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, ct, 4, &dt);
        if (!r) return fail("depth");
        view(r, 0, 0, w, h);
        bind_vertex_stores(f, r);
        draws(f, r, g->thing, KINDS - 1, n->opaque, n->opaque_n, 2);
        SDL_EndGPURenderPass(r);
        if (f->turn == DETAIL_FIRST && detail_waits(g->detail)) f->turn = DETAIL_SECOND;
        else if (f->turn == DETAIL_SECOND && again) {
            if (!detail_afresh(g->detail, f->c, g->o->stores[INSTANCES].buffer, *near, g->clamp)) return fail("detailed models");
            f->turn = DETAIL_ALL;
        } else break;
    }
    if (!part(f, "things")) return false;

    const bool quick = ((const Field *)(f->globals + GIVEN / 4))->share[1] > 0;
    if (quick && (!target(g, &t->small, NUMBER, false) || !target(g, &t->soft, HDR, false) || !target(g, &t->sharp, HDR, false))) return false;
    Field *own[2] = { (Field *)(f->now + GIVEN / 4), (Field *)(f->came + GIVEN / 4) };
    const bool covered = water_covers(g->water, f->globals, own[0]->wet);
    memcpy(own[1]->wet, own[0]->wet, sizeof own[0]->wet);
    if (covered) f->now[63] = f->came[63] = 0;               /* no haze of the air under water either */
    push(f, f->globals);
    Store *s = g->o->stores;
    const SDL_GPUTextureSamplerBinding depths = { *near, g->clamp }, ways = { t->ways, g->clamp }, base = { t->base, g->clamp };
    SDL_GPUBuffer *lamps[3] = { s[LAMPS].buffer, s[SHADOWS].buffer, s[MASKS].buffer };
    SDL_GPUTexture *none = g->white;
    const SDL_GPUTextureSamplerBinding sun = { g->o->shadows->sun, g->compare }, atlas = { g->o->shadows->lamps, g->compare }, around = { g->around, g->clamp }, brdf = { f->sky ? f->sky : g->brdf, g->clamp },
        soft = { b->far ? b->soft : none, g->clamp }, sharp = { b->far ? b->sharp : none, g->clamp }, far = { b->far ? b->far : none, g->clamp }, small = { t->small, g->clamp };
    const bool shaded = ((const uint32_t *)f->globals)[78] > 0, lamps_seen = ((const uint32_t *)f->globals)[77] > 0;    /* the sun has shadow pictures */
    if (shaded && (!target(g, &t->sunny, PAIR, false) || !WHOLE({ t->sunny }, quick ? (w + 1) / 2 : w, h, quick ? g->sunny_quick : g->sunny, IN(depths, ways, sun, { t->what, g->clamp }), .buffers = lamps, .buffers_n = 2) || !part(f, "sun"))) return false;
    const SDL_GPUTextureSamplerBinding sunny = { shaded ? t->sunny : none, g->clamp };
    if (quick) {
        const uint32_t hw = (w + 1) / 2, hh = (h + 1) / 2;
        if (!WHOLE({ t->small }, hw, hh, g->small, IN(depths))
            || (lamps_seen ? !WHOLE({ t->shade[1], t->soft, t->sharp, t->shade[0] }, hw, hh, g->quick, IN(small, ways, atlas, base, soft, sharp, far, { t->what, g->clamp }), .buffers = lamps, .buffers_n = 2)
                || !WHOLE({ t->shade[2], t->shade[3] }, hw, hh, g->quick_smooth, IN(small, ways, { t->shade[0], g->clamp }, { t->shade[1], g->clamp }, { t->sharp, g->clamp }))
                : !WHOLE({ t->shade[1], t->soft, t->sharp }, hw, hh, g->quick_sun, IN(small, ways, atlas, base, soft, sharp, far, { t->what, g->clamp }), .buffers = lamps, .buffers_n = 2)
                || !WHOLE({ t->shade[3] }, hw, hh, g->quick_open, IN(small, ways, { t->shade[1], g->clamp })))
            || !part(f, "quick shades")) return false;
    } else if (!WHOLE({ t->open }, w, h, g->open, IN(depths)) || !part(f, "corners")
        || !WHOLE({ t->shade[0], t->shade[1] }, w, h, g->shades, IN(depths, ways, atlas, { t->what, g->clamp }), .buffers = lamps, .buffers_n = 2)
        || !WHOLE({ t->shade[2], t->shade[3] }, w, h, g->shades_smooth, IN(depths, ways, { t->shade[0], g->clamp }, { t->shade[1], g->clamp }, { t->open, g->clamp }))
        || !part(f, "soft shadows")) return false;

    if (b->field.field[0] && !reflections(f, w, h, depths, ways, base, soft, far)) return false;

    /* Water covers what has light already, so the air comes after it. */
    const bool wet = water_number(g->water) || drops_number(g->drops);
    if (!wet && !air_look(f, w, h, first, *near)) return false;
    push(f, f->globals);
    const SDL_GPUTextureSamplerBinding what = { t->what, g->clamp }, glow = { t->glow, g->clamp }, mirror = { t->mirror[0], g->clamp }, fine = { t->mirror_fine, g->clamp };
    if (quick ? !WHOLE({ t->hdr }, w, h, g->lit_quick, IN(depths, ways, base, what, glow, { t->shade[2], g->clamp }, { t->shade[3], g->clamp }, mirror, fine,
                { t->soft, g->clamp }, { t->sharp, g->clamp }, small, atlas, around, brdf, sunny), .buffers = lamps, .buffers_n = 3, .then = wet ? NULL : air_over)
            : !WHOLE({ t->hdr }, w, h, g->lit, IN(depths, ways, base, what, glow, { t->shade[2], g->clamp }, { t->shade[3], g->clamp }, mirror, fine,
                sunny, atlas, around, brdf, soft, sharp, far), .buffers = lamps, .buffers_n = 3, .then = wet ? NULL : air_over)) return false;
    if (!part(f, "light")) return false;

    /* From here on the water is in front of what is under it. `near` still knows that: nothing under water counts as hidden. */
    SDL_GPUTexture *front = *near;
    g->o->wet = NULL;
    if (wet) {
        const bool rays = b->field.field[0] > 0;
        const WaterFor over = { f->globals, GLOBALS, w, h, t->w, t->h, g->o->live, &t->hdr, *near, t->what, t->base, soft.texture, far.texture, sun.texture,
            g->shows, s[SHADOWS].buffer, s[LAMPS].buffer, s[MASKS].buffer, { rays ? lent->stores[SOLIDS].buffer : NULL, lent->stores[TOP].buffer, g->nodes, g->triangles, lent->stores[LIGHTS].buffer }, g->clamp, g->wrap, g->compare };
        if (water_number(g->water)) {
            front = water_draw(g->water, f->c, &g->o->water, &over);
            if (!front || !part(f, "water")) return false;
            g->o->wet = front;
        }
        if (drops_number(g->drops) && (!(front = drops_draw(g->drops, f->c, &g->o->drops, &over, front)) || !part(f, "liquids"))) return false;
        if (covered) { if (g->o->air) g->o->air->looks = 0; }        /* no fog under water */
        else if (!air_look(f, w, h, first, front) || !air_after(f, w, h)) return false;
    }

    if (!n->grid && !n->through_n && !n->lines_n) return true;
    if (n->through_n && !custom_behind(f, w, h, *near, n->through, n->through_n)) return false;
    push(f, f->globals);
    SDL_GPUColorTargetInfo ct = colour(t->hdr, NULL);
    ct.load_op = SDL_GPU_LOADOP_LOAD; ct.cycle = false;
    SDL_GPUDepthStencilTargetInfo dt = depth(front, true, true);
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, &ct, 1, &dt);
    if (!r) return fail("see-through things");
    view(r, 0, 0, w, h);
    f->turn = DETAIL_ALL;
    if (n->grid) { SDL_BindGPUGraphicsPipeline(r, g->grid); SDL_DrawGPUPrimitives(r, 6, 1, 0, 0); }
    if (n->through_n) {
        const SDL_GPUTextureSamplerBinding maps[7] = { sun, atlas, around, brdf, soft, sharp, far };
        for (uint32_t k = n->through, end = SDL_min(k + n->through_n, f->draws_n), next; k < end; k = next) {
            next = k + 1;
            if (f->draws[k].kind & FLAT_KIND) { if (!flat_draw(f, r, &f->draws[k], lamps, maps)) return false; continue; }
            while (next < end && !(f->draws[next].kind & FLAT_KIND)) next++;
            SDL_BindGPUGraphicsPipeline(r, g->through[0]);
            bind_vertex_stores(f, r);
            SDL_BindGPUFragmentStorageBuffers(r, 0, lamps, 3);
            SDL_BindGPUFragmentSamplers(r, 4, maps, 7);
            if (!air_bind(f, r, 2, 11)) return false;
            draws(f, r, g->through, KINDS - 1, k, next - k, 2);
        }
        flat_deep(f, r);
    }
    if (n->lines_n) {
        SDL_BindGPUGraphicsPipeline(r, g->line);
        SDL_BindGPUVertexStorageBuffers(r, 0, &s[LINES].buffer, 1);
        SDL_DrawGPUPrimitives(r, 6, n->lines_n, 0, 0);
    }
    SDL_EndGPURenderPass(r);
    return (front == *near || flat_deep_into(f, *near, w, h)) && part(f, "see-through");
}

/* As in shaders.metal. */
typedef struct { float last_clip[16], rows[4], last_rows[4], size[4], last_size[4], how[4]; } Settle;
/* What the camera sees first: the water, or what is there without it. For whoever draws behind a picture that knows the water. */
static SDL_GPUTexture *in_front(const Gpu *g) { return g->o->wet ? g->o->wet : g->o->t.near[g->o->t.now]; }
static bool custom_moves(Frame *f, uint32_t first, uint32_t n, const Settle *k, uint32_t iw, uint32_t ih);   /* in custom.c */
#include "bent.c"
#include "skin.c"
#include "crowd_draw.c"
#include "flat.c"

/* From a depth to metres in front of the camera, four numbers out of the matrix from clip space to the camera. */
static void rows_of(const float *globals, float *out) { const float *u = globals + 32; out[0] = u[10]; out[1] = u[14]; out[2] = u[11]; out[3] = u[15]; }

/* The same view moved by a part of a pixel, for a picture of w by h. `turn`: how the patterns of shadows are turned. */
static void moved(const float *from, float *to, uint32_t w, uint32_t h, uint32_t full, float x, float y, float turn) {
    memcpy(to, from, GLOBALS);
    x *= 2 / (float)w; y *= 2 / (float)h;
    for (int k = 0; k < 16; k += 4) { to[k] += x * to[k + 3]; to[k + 1] += y * to[k + 3]; }
    float *u = to + 32;
    for (int k = 0; k < 4; k++) u[12 + k] -= x * u[k] + y * u[4 + k];
    to[52] = (float)w; to[53] = (float)h; to[54] = 1 / (float)w; to[55] = 1 / (float)h;
    Field *f = (Field *)(to + GIVEN / 4);
    f->share[0] = (float)w / (float)full;
    f->shift[0] = x; f->shift[1] = y; f->shift[2] = SDL_logf(f->share[0]) / 0.6931472f - 0.5f; f->shift[3] = turn - SDL_floorf(turn);
}

/* Where each pixel was one picture before. Parts whose things bend draw into `move` here, behind this pass, with the depth of `near`. */
static bool movement(Frame *f, const Ranges *n, const Settle *k, uint32_t iw, uint32_t ih) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    if (k->how[2] == 0 || k->how[0] > 0 || flat_once(g)) return true;        /* no past, or nothing moved */
    if (!target(g, &t->move, HDR, false)) return false;
    push(f, f->globals);
    SDL_PushGPUFragmentUniformData(f->c, 1, k, sizeof *k);
    /* Water is in front of what is under it: the parts behind this one find it in the depth. */
    SDL_GPUTexture *water[3] = { t->near[t->now], t->near[t->now], t->near[t->now] };
    const bool wet = g->o->wet && water_moves(g->o->water, water);
    for (int times = TIMES(g, MOVEMENT); times > 0; times--) if (!WHOLE({ t->move }, iw, ih, wet ? g->move_wet : g->move,
            IN({ t->near[t->now], g->clamp }, { t->what, g->clamp }, { water[0], g->clamp }, { water[1], g->clamp }, { water[2], g->clamp }),
            .buffers = (SDL_GPUBuffer *[2]){ g->o->stores[MOVES].buffer, many_seen(g->many) ? many_seen(g->many) : g->o->stores[MOVES].buffer }, .buffers_n = 2)) return false;
    return bent_moves(f, k, iw, ih) && folk_moves(f, n, k, iw, ih) && flat_moves(f, k, iw, ih) && part(f, "movement");
}

/* Particles, over all the light. */
static bool flying(Frame *f, uint32_t iw, uint32_t ih) {
    Gpu *g = f->g;
    if (!dust_number(g->dust)) return true;
    const Own *o = g->o;
    const Targets *t = &o->t;
    const Bounced *b = &lit(g->o)->b;
    const AirGiven air = air_given(g);
    if (!air.sum) return fail("memory for the air");
    const DustFor all = { .globals = f->globals, .globals_bytes = GLOBALS, .w = iw, .h = ih, .hdr = t->hdr, .near = t->near[t->now], .ways = t->ways, .base = t->base, .what = t->what,
        .lamps = o->stores[LAMPS].buffer, .shadows = o->stores[SHADOWS].buffer, .sun = o->shadows->sun, .views = o->shadows->lamps, .soft = b->far ? b->soft : g->white, .sharp = b->far ? b->sharp : g->white,
        .far = b->far ? b->far : g->white, .around = g->around, .clamp = g->clamp, .compare = g->compare,
        .air = air.numbers, .air_bytes = air.bytes, .air_sum = air.sum, .air_sunny = air.sunny, .own = custom_dust, .gpu = g };
    return (dust_find(g->dust, f->c, &all) || fail("particles")) && part(f, "particles found") && (dust_draw(g->dust, f->c, &all) || fail("particles")) && part(f, "particles drawn");
}

/* Outlines and handles, in the size of the finished picture. `film` lays them over it. */
static bool on_top(Frame *f, const Ranges *n, uint32_t w, uint32_t h, uint32_t iw, uint32_t ih) {
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    const bool marks = n->marks_n > 0 || flat_marked(g), over = n->handles_n > 0 || n->top_lines_n > 0;
    if (marks && (!target(g, &t->mark4, LDR, true) || !target(g, &t->seen4, LDR, true) || !target(g, &t->mark, LDR, false) || !target(g, &t->seen, LDR, false))) return false;
    if (over && (!target(g, &t->over4, LDR, true) || !target(g, &t->over_depth4, DEPTH, true) || !target(g, &t->over, LDR, false))) return false;
    ((Field *)(f->plain + GIVEN / 4))->share[0] = 1;         /* from here on in the size of the finished picture: lines on top get their full width */
    push(f, f->plain);
    f->turn = DETAIL_ALL;
    if (marks) {
        SDL_GPUColorTargetInfo two[2] = { colour(t->mark4, t->mark), colour(t->seen4, t->seen) };
        SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, two, 2, NULL);
        if (!r) return fail("outlines");
        view(r, 0, 0, w, h);
        bind_vertex_stores(f, r);
        float behind[8] = { 0, 0, 0, 0, (float)iw / (float)w, (float)ih / (float)h, (float)iw - 1, (float)ih - 1 };
        rows_of(f->plain, behind);
        SDL_PushGPUFragmentUniformData(f->c, 1, behind, sizeof behind);
        SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ { g->white, g->clamp }, { t->near[t->now], g->clamp } }, 2);
        draws(f, r, g->marks, KINDS - 1, n->marks, n->marks_n, 1);
        flat_marks(f, r, behind);
        SDL_EndGPURenderPass(r);
        push(f, f->plain);
    }
    if (over) {
        SDL_GPUColorTargetInfo ct = colour(t->over4, t->over);
        SDL_GPUDepthStencilTargetInfo dt = depth(t->over_depth4, false, false);
        SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, &ct, 1, &dt);
        if (!r) return fail("handles");
        view(r, 0, 0, w, h);
        if (n->top_lines_n) {
            SDL_BindGPUGraphicsPipeline(r, g->line_top);
            SDL_BindGPUVertexStorageBuffers(r, 0, &g->o->stores[LINES].buffer, 1);
            SDL_DrawGPUPrimitives(r, 6, n->top_lines_n, 0, n->lines_n);
        }
        bind_vertex_stores(f, r);
        draws(f, r, &g->handle, 0, n->handles, n->handles_n, 0);
        SDL_EndGPURenderPass(r);
    }
    return true;
}

#include "film.c"

static bool tags(Frame *f, const Ranges *n, uint32_t w, uint32_t h) {
    Gpu *g = f->g;
    if (!target(g, &g->o->t.tag, WHAT, false) || !target(g, &g->o->t.tag_depth, DEPTH, false)) return false;
    SDL_PushGPUVertexUniformData(f->c, 0, f->plain, GLOBALS);
    /* First the scene, then what the last picture hid of it wrongly, then the handles. */
    for (int pass = 0; pass < 3; pass++) {
        if ((pass == 1 && !detail_waits(g->detail)) || (pass == 2 && !n->handles_n)) continue;
        if (pass == 1) {
            if (!detail_again(g->detail, f->c, g->o->stores[INSTANCES].buffer, g->o->t.tag_depth, g->clamp)) return fail("detailed models");
            SDL_PushGPUVertexUniformData(f->c, 0, f->plain, GLOBALS);
        }
        SDL_GPUColorTargetInfo ct = colour(g->o->t.tag, NULL);
        SDL_GPUDepthStencilTargetInfo dt = depth(g->o->t.tag_depth, pass == 1, pass == 0 && detail_waits(g->detail));
        if (pass) { ct.load_op = SDL_GPU_LOADOP_LOAD; ct.cycle = false; }
        SDL_GPURenderPass *r = SDL_BeginGPURenderPass(f->c, &ct, 1, &dt);
        if (!r) return fail("id picture");
        view(r, 0, 0, w, h);
        bind_vertex_stores(f, r);
        f->turn = pass == 0 ? DETAIL_FIRST : pass == 1 ? DETAIL_SECOND : DETAIL_ALL;
        if (pass == 2) draws(f, r, &g->handle_tag, 0, n->handles, n->handles_n, 0);
        else {
            draws(f, r, g->tag, KINDS - 1, n->opaque, n->opaque_n, 1);
            draws(f, r, g->tag, KINDS - 1, n->through, n->through_n, 1);
            flat_tag(f, r);
            if (water_number(g->water) && (pass == 1 || !detail_waits(g->detail))) water_tag(g->water, f->c, r, g->o->live, f->plain, GLOBALS);
        }
        SDL_EndGPURenderPass(r);
    }
    return true;
}

void render_words(const uint8_t *bytes, size_t n, uint32_t *out, size_t outn) {
    if (n && n == outn * 4) memcpy(out, bytes, n);
}

/* What Blood describes a picture with. */
typedef struct {
    const float *globals; size_t globals_n; const float *instances; size_t instances_n; const uint32_t *tags; size_t tags_n; const uint32_t *order; size_t order_n;
    const uint32_t *draws; size_t draws_n; const uint32_t *ranges; size_t ranges_n; const float *lamps; size_t lamps_n; const float *shadows; size_t shadows_n;
    const uint32_t *views; size_t views_n; const uint32_t *masks; size_t masks_n; const float *lines; size_t lines_n; const uint32_t *which; size_t which_n; const float *lights; size_t lights_n;
} Given;
#define GIVEN_ARGS const float *globals, size_t gn, const float *instances, size_t in, const uint32_t *tag, size_t tn, const uint32_t *order, size_t on, const uint32_t *draw, size_t dn, \
    const uint32_t *ranges, size_t rn, const float *lamps, size_t ln, const float *shadows, size_t sn, const uint32_t *views, size_t vn, const uint32_t *masks, size_t mn, \
    const float *lines, size_t linen, const uint32_t *which, size_t wn, const float *lights, size_t lightn
#define GIVEN_LIST { globals, gn, instances, in, tag, tn, order, on, draw, dn, ranges, rn, lamps, ln, shadows, sn, views, vn, masks, mn, lines, linen, which, wn, lights, lightn }

static bool fits(const Given *a, uint32_t w, uint32_t h) {
    if (w == 0 || h == 0 || w > MAX_SIDE || h > MAX_SIDE) return fail("the picture's size is not possible");
    const Ranges *n = (const Ranges *)a->ranges;
    if (a->globals_n * 4 != GIVEN || a->which_n != a->tags_n || a->lights_n % 16 || a->instances_n % 28 || a->tags_n != a->instances_n / 28 || a->draws_n % 8 || a->ranges_n != sizeof *n / 4
        || a->lamps_n % 16 || a->shadows_n % 24 || a->views_n % VIEW_WORDS || a->views_n / VIEW_WORDS > a->shadows_n / 24 || a->views_n / VIEW_WORDS > SUN_VIEWS + LAMP_VIEWS || n->seen_draws > a->draws_n / 8 || n->seen_order > a->order_n || a->lines_n % 12
        || (size_t)n->lines_n + n->top_lines_n != a->lines_n / 12) return fail("the frame's lists do not fit together");
    for (size_t k = 0; k < a->order_n; k++) if ((a->order[k] & 0x3fffffff) >= a->tags_n) return fail("the frame's lists do not fit together");
    return true;
}

/* What a shadow picture will show, as a number: its place, and all that casts into it. */
static uint64_t shadow_look(const Frame *f, const Given *a, uint32_t from, uint32_t many, uint32_t looker, uint64_t h, bool *swarm) {
    uint32_t list = UINT32_MAX;                              /* lists of heavy models are counted from the first of this view */
    for (uint32_t d = from; d < from + many && d < f->draws_n; d++) {
        const Draw *x = &f->draws[d];
        h = custom_number(f->g, h, x, 1, true);
        const Material *worn = x->material ? list_at(&f->g->materials, x->material) : NULL;
        if (worn) h = mix(h, &worn->stamp, 4);
        if (x->kind & MANY) *swarm = true;                   /* only the graphics card knows what of it throws a shadow now */
        if ((x->kind & (DETAIL | MANY)) == DETAIL) {
            if (list == UINT32_MAX) { list = x->first; h = mix(h, &f->g->version, 4); }
            h = mix(h, (uint32_t[3]){ x->kind, x->first - list, x->material }, 12);
            continue;
        }
        h = mix(h, x, 20);
        Mesh *m = x->kind & MANY ? NULL : mesh_at(f->g, x->mesh);
        if (m) h = mix(h, &(uint32_t){ stamp(f->g, m) }, 4);
        if (m && m->bent) h = mix(h, &m->bent->look, 8);
        for (uint32_t c = x->order; c < x->order + x->copies && c < a->order_n; c++) h = mix(h, a->instances + (size_t)(a->order[c] & 0x3fffffff) * 28, 48);
    }
    if (list != UINT32_MAX && looker && f->g->detail) {
        const uint32_t *jobs; const float *numbers;
        const uint32_t n = detail_asked(f->g->detail, looker - 1, &jobs, &numbers);
        if (numbers) h = mix(h, numbers, 36 * 4);
        for (uint32_t k = 0; k < n; k++) {
            const uint32_t *j = jobs + k * 4, item = j[0] & 0x3fffffff;
            h = mix(h, (uint32_t[3]){ j[1], j[2] - list, j[3] >> 8 }, 12);
            if (item < a->instances_n / 28) h = mix(h, a->instances + (size_t)item * 28, 48);
        }
    }
    return h ? h : 1;
}

/* The ground under swarms, seen from above, when something of it changed. */
static bool lands(Frame *f, const Given *a) {
    ManyLand l;
    for (uint32_t k = 0; many_land(f->g->many, k, &l); k++) {
        uint64_t h = mix(1, l.clip, sizeof l.clip);
        for (uint32_t d = l.draws; d < l.draws + l.draws_n && d < f->draws_n; d++) {
            const Draw *x = &f->draws[d];
            Mesh *m = mesh_at(f->g, x->mesh);
            h = mix(h, (uint32_t[4]){ x->mesh, x->first, x->count, m ? stamp(f->g, m) : 0 }, 16);
            for (uint32_t c = x->order; c < x->order + x->copies && c < a->order_n; c++) h = mix(h, a->instances + (size_t)(a->order[c] & 0x3fffffff) * 28, 48);
        }
        if (many_land_kept(f->g->many, k, h)) continue;
        for (int i = 0; i < 2; i++) {
            SDL_GPURenderPass *r = many_land_look(f->g->many, f->c, k, i);
            if (!r) return fail("the ground");
            bind_vertex_stores(f, r);
            SDL_PushGPUVertexUniformData(f->c, 0, l.clip[i], 64);
            draws(f, r, &f->g->land, 0, l.draws, l.draws_n, 0);
            SDL_EndGPURenderPass(r);
        }
        if (!many_land_done(f->g->many, f->c, k, f->g->clamp)) return fail("the ground");
    }
    return true;
}

/* Which of the shadow pictures have to be drawn, one bit each: the others show the right thing already. `turn` is 0 when all must be right. Otherwise things move
   anyway, and what moves in the wide pictures of the sun, far away, is drawn every second, fourth or eighth time. */
/* Swarms and wind change in every picture. In each, one slice of the sun is made anew for that: the nearest in every 2nd, the next in every 4th, and so on, and each side of a lamp in
   every 8th. Leaves sway slowly, so nobody sees it. `moved`: something else moves there too, whose shadow may not stay behind so far. */
static bool swarm_turn(uint32_t turn, uint32_t atlas, uint32_t k, bool moved) {
    static const uint32_t most[SUN_VIEWS] = { 1, 2, 2, 4, 8, 8 }, at[SUN_VIEWS] = { 0, 1, 0, 3, 1, 5 };
    if (atlas) return !turn || moved || turn % 8 == k % 8;
    if (moved && k < SUN_VIEWS) return !turn || turn % most[k] == at[k];
    const uint32_t every = 2u << SDL_min(k, SUN_VIEWS - 2u);
    return !turn || turn % every == (k < SUN_VIEWS - 1u ? every / 2 - 1 : every - 1);
}

static bool shadows_wanted(Frame *f, const Given *a, uint32_t turn, ShadowWork *work) {
    Shadows *o = f->g->o->shadows;
    const ShadowView *v = (const ShadowView *)a->views;
    const uint32_t n = (uint32_t)(a->views_n / VIEW_WORDS);
    bool one = false;                                        /* one of the sun's is drawn in any case, as it moved: the wind in the others waits */
    for (uint32_t k = 0; turn && k < n; k++) one |= !v[k].atlas && v[k].layer < SUN_VIEWS && o->shown[v[k].layer] && o->where[v[k].layer] != mix(1, a->shadows + k * 24, 96);
    uint32_t need[2] = { 0 };
    for (uint32_t k = 0; k < n; k++) if (v[k].atlas <= 1) need[v[k].atlas] = SDL_max(need[v[k].atlas], v[k].atlas ? (v[k].layer / 4 + 1) * 4 : v[k].layer + 1);
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t atlas = v[k].atlas, size = atlas ? LAMP_SIZE : SUN_SIZE, count = atlas ? LAMP_VIEWS : SUN_VIEWS;
        if (atlas > 1 || v[k].layer >= count || v[k].side != size) return fail("the frame's lists do not fit together");
        SDL_GPUTexture **t = atlas ? &o->lamps : &o->sun;
        const uint32_t at = atlas * SUN_VIEWS + v[k].layer;
        if (o->big[atlas] < need[atlas]) {                   /* only as many as a scene needs: each of the sun takes 17 megabytes */
            SDL_GPUTexture *big = shadow_pictures(f->g, size, need[atlas]);
            if (!big) return fail("no memory for shadows");
            SDL_ReleaseGPUTexture(f->g->device, *t);
            *t = big;
            o->big[atlas] = need[atlas];
            memset(o->shown + atlas * SUN_VIEWS, 0, count * sizeof o->shown[0]);
        }
        bool swarm = false;
        const uint32_t still_n = SDL_min(v[k].still_n, v[k].draws_n);
        const uint64_t where = mix(1, a->shadows + k * 24, 96), still = shadow_look(f, a, v[k].draws, still_n, v[k].still_looker, where, &swarm);
        const uint64_t rest = flat_shade(f->g, shadow_look(f, a, v[k].draws + still_n, v[k].draws_n - still_n, v[k].looker, 1, &swarm), a->shadows + k * 24), look = mix(still, &rest, 8);
        const bool before = still == o->met[at];
        o->met[at] = still;
        o->restless[at] = before ? 0 : o->restless[at] + 1;
        if (o->kept[at] && ++o->idle[at] > 600) { drop(f->g, &o->kept[at]); o->still[at] = 0; }
        const bool same = look == o->shown[at], there = o->shown[at] && o->where[at] == where;
        if (same ? !(swarm && (atlas || !one) && swarm_turn(turn, atlas, k, false)) : there && !atlas && (swarm ? !swarm_turn(turn, atlas, k, true) : turn && k >= 3 && (turn + k) % (1u << SDL_min(k - 2, 3u)))) {
            if (f->g->detail) { if (v[k].looker) detail_leave(f->g->detail, v[k].looker - 1); if (v[k].still_looker) detail_leave(f->g->detail, v[k].still_looker - 1); }
            continue;
        }
        o->shown[at] = look; o->where[at] = where;
        work->wanted |= 1u << k;
        if (clock_draws) fprintf(stderr, "shade\t%u\t%u\t%u\tdraws %u still %u\t%s%s%s swarm %d\n", turn, atlas, v[k].layer, v[k].draws_n, still_n, there ? "" : "moved ", before ? "" : "other ", o->kept[at] && o->still[at] == still ? "kept" : "", swarm);
        /* Something moves there. All else is kept, unless it turns out to be another in every picture. */
        if (!turn || !still_n || (still_n == v[k].draws_n && rest == 1)) continue;
        if (o->kept[at] && o->still[at] == still) { if (v[k].still_looker && f->g->detail) detail_leave(f->g->detail, v[k].still_looker - 1); }
        else if (o->restless[at] < 3 && (o->kept[at] || (o->kept[at] = shadow_pictures(f->g, size, 1)))) { o->still[at] = still; work->made |= 1u << k; }
        else continue;
        o->idle[at] = 0;
        work->laid |= 1u << k;
    }
    return true;
}

/* Whatever its colour, as that may flicker. */
static bool same_lamp(const float *a, const float *b) { return !SDL_memcmp(a, b, 4 * 4) && !SDL_memcmp(a + 7, b + 7, 6 * 4); }

/* All that comes before the first look: the lists, the light in the room, the heavy models, the shadow pictures. */
static bool prepare(Frame *f, const Given *a, float *plain, Bytes *data, uint32_t w, uint32_t h, bool ids, uint32_t turn) {
    Gpu *g = f->g;
    ShadowWork work = { 0 };
    Own *o = g->o;
    data[INSTANCES] = (Bytes){ a->instances, a->instances_n * 4 }; data[ORDER] = (Bytes){ a->order, a->order_n * 4 }; data[TAGS] = (Bytes){ a->tags, a->tags_n * 4 };
    for (uint32_t k = 0; k < MOST_LIGHTS; k++) {
        const float *l = a->lights + (size_t)k * 16;
        g->o->shown[k] = -1;
        for (size_t j = 0; k < a->lights_n / 16 && j < a->lamps_n / 16 && g->o->shown[k] < 0; j++) if (same_lamp(l, a->lamps + j * 16)) g->o->shown[k] = (int32_t)a->lamps[j * 16 + 13];
    }
    memcpy(g->o->places, a->shadows, SDL_min(a->shadows_n * 4, sizeof g->o->places));
    data[LAMPS] = (Bytes){ a->lamps, a->lamps_n * 4 }; data[SHADOWS] = (Bytes){ a->shadows, a->shadows_n * 4 }; data[MASKS] = (Bytes){ a->masks, a->masks_n * 4 };
    data[LINES] = (Bytes){ a->lines, a->lines_n * 4 };
    if (!part(f, NULL) || (!ids && (!sky_over(f, plain) || !part(f, "clouds"))) || !custom_begin(g, f->c) || !flat_send(f, o->live && !ids)) return false;
    if (!ids && !o->lender && !bounced(f, o->live, a->which, a->lights, (uint32_t)(a->lights_n / 16), a->instances, (uint32_t)a->tags_n, data)) return false;
    memcpy(plain + GIVEN / 4, &lit(o)->b.field, sizeof(Field));
    sky_shines(f, plain);
    if (!upload(g, f->c, data) || !bent_send(f) || !skin_send(f)) return false;
    if (!ids && !shadows_wanted(f, a, turn, &work)) return false;
    if (g->detail && (!part(f, "sent") || !detail_cull(g->detail, f->c, o->stores[INSTANCES].buffer, plain, w, h, true) || !part(f, "clusters"))) return fail("detailed models");
    if (dust_number(g->dust) && (!dust_go(g->dust, f->c, &(DustWorld){ { lit(o)->b.solids_n ? lit(o)->stores[SOLIDS].buffer : NULL, lit(o)->stores[TOP].buffer, g->nodes, g->triangles }, triangles_of, body_of, g },
            o == &g->own[1] ? DUST_WINDOW : o == &g->own[0] ? DUST_ALONE : DUST_BESIDE) || !part(f, "particles go"))) return fail("particles");
    if (many_number(g->many)) {
        const Targets *t = &o->t;
        /* Only the window moves the swarms on. Others take them as they are. */
        const bool live = o == &g->own[1], past = o->live && o->past.w && t->near[t->now ^ 1];
        if (!lands(f, a)) return false;
        if (live && !many_step(g->many, f->c)) return fail("swarms");
        if (!flock_go(g->flocks, f->c, g->many, &(FlockWorld){ { o->b.solids_n ? o->stores[SOLIDS].buffer : NULL, o->stores[TOP].buffer, g->nodes, g->triangles } }, live) || !part(f, "flocks")) return fail("flocks");
        if (dust_number(g->dust) && !dust_pieces(g->dust, f->c, g->many)) return fail("particles");
        if (!many_find(g->many, f->c, &(ManyFor){ plain, a->shadows, ids ? 0 : (uint32_t)(a->views_n / VIEW_WORDS), work.wanted, w, h, past ? t->near[t->now ^ 1] : NULL, o->past.clip, o->past.iw, o->past.ih, g->clamp, live, g->folk, f->share, air_deep(g) }))
            return fail("swarms");
        memcpy(((Field *)(plain + GIVEN / 4))->many, (uint32_t[3]){ (uint32_t)a->tags_n, many_room(g->many), many_sways(g->many) }, 12);
        if (!part(f, "swarms")) return false;
    }
    if (water_number(g->water) && (!water_waves(g->water, f->c, o->live, plain, GLOBALS, f->sky ? f->sky : g->brdf, g->clamp) || !part(f, "waves"))) return false;
    if (ids) return true;
    if (drops_number(g->drops) && (!drops_go(g->drops, f->c, (SDL_GPUBuffer *[4]){ lit(o)->b.solids_n ? lit(o)->stores[SOLIDS].buffer : NULL, lit(o)->stores[TOP].buffer, g->nodes, g->triangles }, o->live)
        || !part(f, "liquids go"))) return fail("liquids");
    if (!shadow_views(f, (const ShadowView *)a->views, a->shadows, (uint32_t)(a->views_n / VIEW_WORDS), work)) return false;
    if (!part(f, "shadows")) return false;
    /* After the shadow pictures, as the rays look into them. */
    return o->lender || (fill_probes(f) && part(f, "probes"));
}

/* After a picture that could not be finished nothing is known about what the graphics card holds. */
static void forget(Gpu *g) {
    Bounced *b = &g->o->b;
    b->made_for = b->objects = b->scene = 0;
    b->ways_n = b->left = b->later_n = 0;
    shadow_old(g->o->shadows);
    g->o->past.w = 0;
    trees_forget(g);
    sky_forget(g);
    bent_forget(g);
    many_forget(g->many);
    water_forget(g->water);
    drops_forget(g->drops);
    flock_forget(g->flocks);
    dust_forget(g->dust);
    if (g->o->air) g->o->air->looks = 0;
}

enum { LOOKS = 4 };                                          /* for `draw`: how many moved pictures make one, when nobody says otherwise */

/* Shadows, soft light and reflections at half the size for this look. Four turns one after another see every pixel once. */
static void quickly(float *globals, uint32_t turn) {
    Field *field = (Field *)(globals + GIVEN / 4);
    field->share[1] = (float)(1 + turn % 2); field->share[2] = (float)((turn >> 1 ^ turn) & 1); field->share[3] = (float)(turn & 1);
}

/* The commands for one picture, and what its lists hold. */
static bool begin(Frame *f, Gpu *g, const Given *a) {
    SDL_zerop(f);
    if (!ready_to_draw(g)) return false;
    f->g = g; f->globals = f->now; f->plain = f->came;
    f->draws = (const Draw *)a->draws; f->draws_n = (uint32_t)(a->draws_n / 8);
    f->order_n = (uint32_t)a->order_n; f->instances_n = (uint32_t)a->tags_n;
    f->turn = DETAIL_ALL;
    memcpy(f->came, a->globals, GIVEN);
    f->c = SDL_AcquireGPUCommandBuffer(g->device);
    return f->c || fail("command buffer");
}


#define EYE_RESTS 1200000000ull                              /* nanoseconds after everything stands still until the eye has got used to it */
enum { CALM = 7, ENOUGH = 32 };                              /* still pictures until the slower and better way is taken, and until it is as good as it gets */

/* Before every picture whose view has a past: is it still the same? `more` stands for what the lists do not show, `anew`: something changed that
   nothing shows. True when the eye rests too, so that the last picture is as good as it gets once ENOUGH were made. */
static bool notice(Gpu *g, Own *o, const Given *a, uint32_t w, uint32_t h, uint64_t more, bool anew) {
    Past *l = &o->past;
    /* Shadows are not part of it: where they are seen from may change without anything else, see Plan.cascades. */
    const Ranges *seen = (const Ranges *)a->ranges;
    uint64_t frame = mix(1, a->globals, a->globals_n * 4);
    frame = mix(frame, a->instances, a->instances_n * 4); frame = mix(frame, a->which, a->which_n * 4); frame = mix(frame, a->draws, seen->seen_draws * 32); frame = mix(frame, a->order, seen->seen_order * 4);
    frame = mix(frame, a->lamps, a->lamps_n * 4); frame = mix(frame, a->lights, a->lights_n * 4); frame = mix(frame, a->lines, a->lines_n * 4); frame = mix(frame, a->ranges, a->ranges_n * 4);
    frame = mix(frame, (uint32_t[3]){ w, h, g->version }, 12);
    const uint64_t many = many_number(g->many) ^ dust_number(g->dust) ^ flat_number(g) * 3;
    FilmGiven finish = g->film;                              /* all of it but the time that has passed */
    finish.passed = finish.shutter = 0;
    frame = mix(frame, &finish, sizeof finish); frame = mix(frame, &many, 8); frame = mix(frame, &(uint64_t){ water_number(g->water) }, 8); if (water_number(g->water)) frame = mix(frame, g->shows, sizeof g->shows); frame = mix(frame, &(uint64_t){ drops_number(g->drops) }, 8); frame = mix(frame, &more, 8);
    frame = custom_dust_number(g, custom_number(g, frame, (const Draw *)a->draws, seen->seen_draws, false));
    const uint64_t air = air_number(g);
    frame = mix(frame, &air, 8);
    l->now = SDL_GetTicksNS();
    l->quiet = frame == l->frame ? l->quiet + 1 : 0;
    if (frame != l->frame || anew) { l->still = 0; l->moved = l->now; }
    l->frame = frame;
    /* The eye takes longer to get used to a place than the picture needs to settle. It arrives at a fixed time, and then nothing changes any more. */
    return l->now - l->moved > EYE_RESTS && l->eye_there;
}

enum { COLORS, IDS, DRAFT, WINDOW };                         /* what `render_frame` can make; and the next one of pictures that follow each other */

/* As if there was no picture before: a few looks, moved by a part of a pixel, make one. */
static bool from_nothing(Frame *f, const Given *a, uint32_t w, uint32_t h, int way) {
    const Ranges *n = (const Ranges *)a->ranges;
    Gpu *g = f->g;
    Targets *t = &g->o->t;
    Bytes data[STORES] = { 0 };
    /* Four looks at half the pixels are still two for every pixel of a big picture. Small ones are cheap anyway. */
    const float share = way == DRAFT && (uint64_t)w * h > 400000 ? 0.7f : 1;
    const uint32_t iw = SDL_max((uint32_t)((float)w * share + 0.5f), 1u), ih = SDL_max((uint32_t)((float)h * share + 0.5f), 1u);
    f->draft = way == DRAFT;
    f->share = (float)ih / (float)h;
    if (!prepare(f, a, f->came, data, iw, ih, way == IDS, 0)) return false;
    if (way == IDS) return tags(f, n, w, h);
    t->now = 0;                                              /* a picture does not depend on the one before, not even on which memory it used */
    const uint32_t looks = g->film.looks >= 1 ? (uint32_t)SDL_min(g->film.looks, 1024.0f) : LOOKS;
    for (uint32_t k = 0; k < looks; k++) {
        t->now ^= 1;
        const bool many = g->film.edges == EDGES_BEST;       /* as in from_past */
        moved(f->came, f->now, iw, ih, w, many ? spread(k + 1, 2) : 0, many ? spread(k + 1, 3) : 0, many ? (float)k * 0.618034f : 0);
        if (way == DRAFT) quickly(f->now, k);
        const Settle how = { .size = { (float)w, (float)h, 1 / (float)w, 1 / (float)h }, .how = { 1, 1e3f, k > 0 } };
        if (!look(f, n, iw, ih, k == 0) || !flying(f, iw, ih) || (k == 0 && !focus_on(f, w, h, 1)) || !settle(f, &how, w, h)) return false;
    }
    return on_top(f, n, w, h, iw, ih) && film(f, n, w, h, 1, 1);
}

/* Where every object was in the last picture, as a way back from where it is now. False when none moved. */
static bool moves(Past *l, const Given *a, Bytes *data) {
    const uint32_t n = (uint32_t)a->tags_n;
    if (l->was_room < n) {
        SDL_free(l->was); SDL_free(l->was_tag);
        l->was_room = n + n / 2 + 64;
        l->was = SDL_malloc((size_t)l->was_room * 48); l->was_tag = SDL_malloc((size_t)l->was_room * 4);
        l->was_n = 0;
        if (!l->was || !l->was_tag) { l->was_room = 0; return false; }
    }
    if (l->moves_room < n) {
        SDL_free(l->moves);
        l->moves = SDL_malloc((size_t)(n + n / 2 + 64) * 48);
        l->moves_room = l->moves ? n + n / 2 + 64 : 0;
        if (!l->moves) return false;
    }
    /* Mostly the lists are the same as before. Else a table tells where a tag was: the tag, and the first thing with it, from which `next`
       leads to the others. Things with the same tag keep their order. 0 is no tag. */
    const bool same = l->was_n == n && (n == 0 || !memcmp(l->was_tag, a->tags, (size_t)n * 4));
    bool any = false;
    uint32_t room = 16, *table = NULL, *next = NULL;
    #define SLOT(tag) uint32_t at = (tag) * 2654435761u & (room - 1); while (table[at * 2] && table[at * 2] != (tag)) at = (at + 1) & (room - 1)
    if (!same && l->was_n) {
        while (room < l->was_n * 2) room *= 2;
        table = SDL_calloc((size_t)room * 2 + l->was_n, 4);
        if (table) next = table + (size_t)room * 2;
        for (uint32_t k = l->was_n; table && k-- > 0; ) if (l->was_tag[k]) {
            SLOT(l->was_tag[k]);
            next[k] = table[at * 2 + 1];
            table[at * 2] = l->was_tag[k]; table[at * 2 + 1] = k + 1;
        }
    }
    uint32_t tagged = 0, known = 0;
    for (uint32_t i = 0; i < n; i++) {
        const float *w = a->instances + (size_t)i * 28, *was = NULL;
        tagged += a->tags[i] != 0;
        float *o = l->moves + (size_t)i * 12;
        SDL_memset(o, 0, 48); o[0] = o[5] = o[10] = 1;
        if (same) was = l->was + (size_t)i * 12;
        else if (table && a->tags[i]) {
            SLOT(a->tags[i]);
            const uint32_t k = table[at * 2 + 1];
            if (k) { was = l->was + (size_t)(k - 1) * 12; table[at * 2 + 1] = next[k - 1]; known++; }
        }
        if (!was || !memcmp(was, w, 48)) continue;
        float v[9] = { w[5] * w[10] - w[6] * w[9], w[2] * w[9] - w[1] * w[10], w[1] * w[6] - w[2] * w[5], w[6] * w[8] - w[4] * w[10], w[0] * w[10] - w[2] * w[8], w[2] * w[4] - w[0] * w[6],
            w[4] * w[9] - w[5] * w[8], w[1] * w[8] - w[0] * w[9], w[0] * w[5] - w[1] * w[4] };
        float det = w[0] * v[0] + w[1] * v[3] + w[2] * v[6];
        if (!(det > 1e-24f || det < -1e-24f)) continue;
        for (int r = 0; r < 3; r++) {
            const float *q = was + r * 4;
            for (int c = 0; c < 3; c++) o[r * 4 + c] = (q[0] * v[c] + q[1] * v[3 + c] + q[2] * v[6 + c]) / det;
            o[r * 4 + 3] = q[3] - o[r * 4] * w[3] - o[r * 4 + 1] * w[7] - o[r * 4 + 2] * w[11];
        }
        any = true;
    }
    #undef SLOT
    l->other = table && known * 2 < tagged;
    SDL_free(table);
    for (uint32_t i = 0; i < n; i++) memcpy(l->was + (size_t)i * 12, a->instances + (size_t)i * 28, 48);
    if (n) memcpy(l->was_tag, a->tags, (size_t)n * 4);
    l->was_n = n;
    if (any) data[MOVES] = (Bytes){ l->moves, (size_t)n * 48 };
    return any;
}

/* Seconds since the picture before. */
static float since(const Frame *f, const Past *l) { const float said = f->g->film.passed; return said > 0 ? SDL_min(said, 1.0f) : (float)(l->now - l->looked) * 1e-9f; }

/* The next one after those before: one look, put to them. After `notice`. */
static bool from_past(Frame *f, const Given *a, uint32_t w, uint32_t h, float share) {
    const Ranges *n = (const Ranges *)a->ranges;
    Own *o = f->g->o;
    Past *l = &o->past;
    Targets *t = &o->t;
    const Bounced *b = &lit(o)->b;
    Bytes data[STORES] = { 0 };
    const bool still = l->still > 1 && !b->left && !b->later_n;         /* nothing moves, not even the light */
    if (l->still > 1) share = 1;
    const uint32_t iw = SDL_max((uint32_t)((float)w * share + 0.5f), 1u), ih = SDL_max((uint32_t)((float)h * share + 0.5f), 1u);
    const bool any = moves(l, a, data);
    /* After a cut, a door or in another scene nothing of the picture before is mixed in, and the brightness is right at once. Said by who makes the picture, or seen
       here: the camera is somewhere else, or most things are others. */
    const float *at = f->came + 48, way[3] = { at[0] - l->eye[0], at[1] - l->eye[1], at[2] - l->eye[2] };
    if (f->g->film.cut > 0 || l->other || (at[3] > 0 && l->eye[3] > 0 && SDL_sqrtf(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]) > 3 + 100 * since(f, l))) l->w = 0;
    memcpy(l->eye, at, sizeof l->eye);
    const bool past = l->w == w && l->h == h && t->settled[0];
    Settle how = { .size = { (float)w, (float)h, 1 / (float)w, 1 / (float)h }, .last_size = { (float)l->iw, (float)l->ih, 0, 0 },
        .how = { still && past, still ? (float)SDL_max((int)l->still, 4) : 14, past, any } };
    memcpy(how.last_clip, l->clip, 64); memcpy(how.last_rows, l->rows, 16);
    rows_of(f->came, how.rows);
    const uint32_t turn = l->turns % 64 + 1;
    const bool again = l->still >= ENOUGH && past;           /* the same picture once more, only for another eye */
    if (!again) t->now ^= 1;
    f->share = (float)ih / (float)h;
    if (!prepare(f, a, f->came, data, iw, ih, false, l->still ? 0 : turn)) return false;
    const bool many = f->g->film.edges == EDGES_BEST;        /* many pictures make one: each looks from a slightly different place, and its patterns differ */
    moved(f->came, f->now, iw, ih, w, many ? spread(turn, 2) : 0, many ? spread(turn, 3) : 0, many ? (float)turn * 0.618034f : 0);
    if (l->still < CALM) quickly(f->now, turn);              /* until it stands still for a while */
    const float passed = since(f, l), left = (float)EYE_RESTS * 1e-9f - (float)(l->now - l->moved) * 1e-9f, end = l->still == 0 ? 0 : left > passed ? passed / left : 1;
    if (!again && (!look(f, n, iw, ih, true) || !movement(f, n, &how, iw, ih) || !custom_moves(f, n->opaque, n->opaque_n, &how, iw, ih) || !flying(f, iw, ih)
        || !focus_on(f, w, h, past ? SDL_max(end, 1 - SDL_expf(-passed / 0.5f)) : 1) || !settle(f, &how, w, h))) return false;
    t->film.open = !again && how.how[2] > 0 && how.how[0] == 0 ? SDL_min(f->g->film.shutter / SDL_max(passed, 1e-3f), 1.0f) : 0;     /* no shutter is open longer than its picture lasts */
    if (!on_top(f, n, w, h, iw, ih) || !film(f, n, w, h, past ? SDL_max(end, 1 - SDL_expf(-passed / 0.2f)) : 1, past ? SDL_max(end, 1 - SDL_expf(-passed / 0.5f)) : 1)) return false;
    l->eye_there = end >= 1 && l->still >= ENOUGH;
    l->looked = l->now;
    memcpy(l->clip, f->came, 64); rows_of(f->came, l->rows);
    l->w = w; l->h = h; l->iw = iw; l->ih = ih; l->turns++;
    /* A lens may still be on its way to its focus: many pictures make one only when it is there. */
    if (((!b->left && !b->later_n) || l->still < 2) && (l->still == 0 || !has_lens(f->g) || l->now - l->moved > EYE_RESTS)) l->still++;
    return true;
}

/* All of one picture of the view `o`, up to its colours in `o->t.out` or its ids in `o->t.tag`. The light before exposure and film is in
   `o->t.settled[o->t.now]`. `share`: how many of the pixels are drawn while things move, each way, for WINDOW. The commands in `f` are
   not sent off yet. False: they are cancelled. */
static bool view_once(Gpu *g, Own *o, const Given *a, uint32_t w, uint32_t h, int way, float share, Frame *f) {
    g->o = o;
    g->o->unused = 0;
    if (!fit(g, w, h) || !begin(f, g, a)) return false;
    if ((way != WINDOW || sends_begin(g, f->c)) && (way == WINDOW ? from_past(f, a, w, h, share) : from_nothing(f, a, w, h, way))) return true;
    sends_end(true);
    SDL_CancelGPUCommandBuffer(f->c);
    forget(g);
    return false;
}

static uint32_t frame_once(Gpu *g, uint32_t w, uint32_t h, uint32_t what, const Given *a, uint8_t *out, size_t outn) {
    const bool ids = what == IDS;
    const Targets *t = &g->own[0].t;
    Frame f;
    if (!transfer(g, &g->download, &g->download_size, outn, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD) || !view_once(g, &g->own[0], a, w, h, (int)what, 1, &f)) return 0;

    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(f.c);
    SDL_DownloadFromGPUTexture(p, &(SDL_GPUTextureRegion){ .texture = ids ? t->tag : t->out, .w = w, .h = h, .d = 1 },
        &(SDL_GPUTextureTransferInfo){ .transfer_buffer = g->download });
    SDL_EndGPUCopyPass(p);
    if (g->detail) detail_count(g->detail, f.c);
    if (g->many) many_count(g->many, f.c, SHEETS);
    SDL_GPUFence *done = SDL_SubmitGPUCommandBufferAndAcquireFence(f.c);
    if (!done) return fail("submit");
    const bool ok = SDL_WaitForGPUFences(g->device, true, &done, 1);
    SDL_ReleaseGPUFence(g->device, done);
    void *at = ok ? SDL_MapGPUTransferBuffer(g->device, g->download, false) : NULL;
    if (!at) return fail("copy back");
    memcpy(out, at, outn);
    SDL_UnmapGPUTransferBuffer(g->device, g->download);
    return problem[0] == 0;
}

/* Takes the swarms to the moment of the frame without a picture, and waits until it is known what the player touched. */
/* What flocks fly around, when no picture is made that needs the same for its light. */
static bool flock_step(Frame *f, const Given *a, Bytes *data) {
    Bounced *b = &f->g->o->b;
    float low[3], high[3];
    if (!flock_number(f->g->flocks)) return true;
    b->objects = b->made_for = 0;                            /* a picture after this makes its own */
    if (!trees(f->g, f->c) || !solids(f->g, a->instances, a->which, (uint32_t)a->tags_n, low, high)) return false;
    data[SOLIDS] = (Bytes){ b->solids, b->solids_n * sizeof(Solid) }; data[TOP] = (Bytes){ b->top, b->top_n * sizeof(TreeNode) };
    return true;
}
uint32_t render_step(uint64_t handle, GIVEN_ARGS) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    const Given a = GIVEN_LIST;
    problem[0] = 0;
    SDL_ClearError();
    if (!fits(&a, 1, 1)) return 0;
    if (!many_number(g->many)) return 1;
    g->o = &g->own[0];
    g->o->unused = 0;
    Frame f;
    if (!begin(&f, g, &a)) return 0;
    Bytes data[STORES] = { [INSTANCES] = { a.instances, a.instances_n * 4 }, [ORDER] = { a.order, a.order_n * 4 }, [TAGS] = { a.tags, a.tags_n * 4 } };
    if (!flock_step(&f, &a, data) || !upload(g, f.c, data) || !lands(&f, &a) || !many_step(g->many, f.c)
        || !flock_go(g->flocks, f.c, g->many, &(FlockWorld){ { g->own[0].b.solids_n ? g->own[0].stores[SOLIDS].buffer : NULL, g->own[0].stores[TOP].buffer, g->nodes, g->triangles } }, true)) { SDL_CancelGPUCommandBuffer(f.c); forget(g); return fail("swarms"); }
    many_count(g->many, f.c, SHEETS);
    flock_count(g->flocks, f.c, SHEETS);
    SDL_GPUFence *done = SDL_SubmitGPUCommandBufferAndAcquireFence(f.c);
    if (!done) return fail("submit");
    const bool ok = SDL_WaitForGPUFences(g->device, true, &done, 1);
    SDL_ReleaseGPUFence(g->device, done);
    if (ok) { many_told(g->many, SHEETS); flock_told(g->flocks, SHEETS); }
    return ok || fail("swarms");
}
/* Draws and copies back into `out`, four bytes per pixel: the picture, or with `ids` the id picture. */
uint32_t render_frame(uint64_t handle, uint32_t w, uint32_t h, uint32_t what, GIVEN_ARGS, uint8_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    const Given a = GIVEN_LIST;
    problem[0] = 0;
    SDL_ClearError();
    if (!fits(&a, w, h)) return 0;
    if (outn != (size_t)w * h * 4 || what > DRAFT) return fail("the picture's size is not possible");
    trees_made(g, true);
    uint32_t ok = 0;
    /* Heavy models may turn out to need longer lists than there are. */
    for (int turn = 0; turn < 8; turn++) {
        ok = frame_once(g, w, h, what, &a, out, outn);
        const bool longer = ok && many_told(g->many, SHEETS);
        if (!ok || !(longer || (g->detail && detail_short(g->detail)))) break;
        shadows_old(g);
    }
    return ok;
}

/* A picture that nobody waits for: asked for now, and fetched some pictures of the window later. One at a time. Whether the lists of swarms and of
   heavy models were long enough is not looked at, that is for those who wait. 1: on its way, 2: not now, as the one before is not fetched yet or the light of a model is still being made, 0: it failed. */
uint32_t render_ask(uint64_t handle, uint32_t w, uint32_t h, uint32_t what, GIVEN_ARGS) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    const Given a = GIVEN_LIST;
    problem[0] = 0;
    SDL_ClearError();
    if (g->asked.fence || !trees_made(g, false)) return 2;
    if (!fits(&a, w, h)) return 0;
    if (what > DRAFT) return fail("there is no such picture");
    const size_t size = (size_t)w * h * 4;
    Frame f;
    if (!transfer(g, &g->asked.memory, &g->asked.room, size, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD) || !view_once(g, &g->own[0], &a, w, h, (int)what, 1, &f)) return 0;
    SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(f.c);
    SDL_DownloadFromGPUTexture(p, &(SDL_GPUTextureRegion){ .texture = what == IDS ? g->own[0].t.tag : g->own[0].t.out, .w = w, .h = h, .d = 1 },
        &(SDL_GPUTextureTransferInfo){ .transfer_buffer = g->asked.memory });
    SDL_EndGPUCopyPass(p);
    g->asked.size = size;
    if (!(g->asked.fence = SDL_SubmitGPUCommandBufferAndAcquireFence(f.c))) return fail("submit");
    return problem[0] == 0;
}
/* 1: `out` has it now, 2: not yet, 0: there is none, or it failed. */
uint32_t render_answer(uint64_t handle, uint8_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    SDL_ClearError();
    if (!g->asked.fence) return fail("nobody asked for a picture");
    if (!SDL_QueryGPUFence(g->device, g->asked.fence)) return 2;
    SDL_ReleaseGPUFence(g->device, g->asked.fence);
    g->asked.fence = NULL;
    if (outn != g->asked.size) return fail("the picture has another size");
    const void *at = SDL_MapGPUTransferBuffer(g->device, g->asked.memory, false);
    if (!at) return fail("copy back");
    memcpy(out, at, outn);
    SDL_UnmapGPUTransferBuffer(g->device, g->asked.memory);
    return 1;
}

/* ---- pictures for the window ---- */

static void sheet_free(Gpu *g, Sheet *s) {
    if (s->memory) SDL_ReleaseGPUTransferBuffer(g->device, s->memory);
    SDL_free(s);
}
/* The window may still show a picture that is no longer needed here. Its memory goes when the last user of the texture says so. */
static void old_sheets(Gpu *g) {
    for (Sheet **at = &g->live.old; *at; ) {
        Sheet *s = *at;
        if (SDL_GetAtomicInt(&s->unused)) { *at = s->next; sheet_free(g, s); } else at = &s->next;
    }
}
static void sheet_unused(void *user) { SDL_SetAtomicInt(&((Sheet *)user)->unused, 1); }

static Sheet *sheet_for(Gpu *g, uint32_t w, uint32_t h, SDL_GPUTransferBufferUsage use) {
    Sheet *s = SDL_calloc(1, sizeof *s);
    if (!s) { fail("memory"); return NULL; }
    s->w = w; s->h = h; s->row = (w + SURFACE_ROW - 1) / SURFACE_ROW * SURFACE_ROW;
    uint32_t size = s->row * h * 4 + 32768;                  /* a little more, as only whole pages can be shared */
    s->memory = SDL_CreateGPUTransferBuffer(g->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = use, .size = size });
    void *at = s->memory ? SDL_MapGPUTransferBuffer(g->device, s->memory, false) : NULL;
    s->texture = at ? surface_over(at, size, w, h, s->row, sheet_unused, s) : NULL;
    if (at) SDL_UnmapGPUTransferBuffer(g->device, s->memory);
    if (!s->texture) { sheet_free(g, s); fail("this Mac cannot show a picture without copying it"); return NULL; }
    return s;
}
static Sheet *sheet_make(Gpu *g, uint32_t w, uint32_t h) { return sheet_for(g, w, h, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD); }

/* Waits for pictures on a thread of its own, as only that way it is known when one was done. */
static int SDLCALL watching(void *user) {
    Gpu *g = user;
    Live *l = &g->live;
    uint64_t last = 0, next = 1;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);  /* it sleeps nearly all the time, but woken late it would tell wrong times */
    for (;;) {
        SDL_WaitSemaphore(l->work);
        if (SDL_GetAtomicInt(&l->end)) return 0;
        int k = -1;
        for (int i = 0; i < SHEETS; i++) if (SDL_GetAtomicInt(&l->state[i]) == 1 && l->number[i] == next) k = i;
        next++;
        if (k < 0) continue;
        while (!SDL_QueryGPUFence(g->device, l->fence[k])) SDL_DelayNS(150000);
        uint64_t now = SDL_GetTicksNS(), from = SDL_max(l->sent[k], last);
        SDL_SetAtomicInt(&l->took, (int)((now - from) / 1000));
        if (l->moving[k]) SDL_SetAtomicInt(&l->lately[l->lately_at++ % LATELY], (int)((now - from) / 1000));
        last = now;
        SDL_SetAtomicInt(&l->state[k], 2);
    }
}
static int waiting(const Live *l) {
    int n = 0;
    for (int k = 0; k < SHEETS; k++) n += SDL_GetAtomicInt((SDL_AtomicInt *)&l->state[k]) == 1;
    return n;
}
/* The newest finished picture, or -1. */
static int newest(const Live *l) {
    int best = -1;
    for (int k = 0; k < SHEETS; k++) if (SDL_GetAtomicInt((SDL_AtomicInt *)&l->state[k]) == 2 && (best < 0 || l->number[k] > l->number[best])) best = k;
    return best;
}

/* How many pixels are drawn, each way. All of them, for as long as the pictures come as fast as the screen shows them. Not to save: a graphics card with time left slows its own
   clock down until a picture takes three quarters of that time, however few pixels it has. Whoever takes that for a card that is too slow draws a quarter of the picture for nothing. */
enum { ENOUGH_PIXELS = 1300000, TOO_SLOW = 20000, AT_FIRST = LATELY + 1, AT_MOST = 1000 };
static void steer(Live *l, bool still, bool upscaled, uint32_t w, uint32_t h) {
    if (l->shows_old++ % 120 == 0) { const float rate = screen_rate(); l->shows = (int)(1e6f / (rate > 0 ? SDL_clamp(rate, 60.0f, 120.0f) : 120.0f)); }     /* the window may be on another screen now */
    if (!l->rest) l->rest = AT_FIRST;
    const float limit = l->pace ? (float)l->pace * 1.2f : (float)l->shows * 0.94f;
    /* Below three quarters each way it looks soft, and with upscaling below two thirds. A small picture has nothing to give away: on a screen where one sees the pixels
       every one of them counts. Only somebody who asked for more pictures in the settings gets fewer there too. */
    const float good = upscaled ? 0.66f : 0.75f, least = l->pace && l->pace < 5000 ? good : SDL_clamp(SDL_sqrtf((float)ENOUGH_PIXELS / ((float)w * (float)h)), good, 1.0f);
    if (!l->poor && l->share < least) { l->share = least; l->wait = AT_FIRST; }
    if (still) return;
    l->since++;
    if (l->wait) { l->wait--; return; }
    /* The middle of the last few: when another program keeps the graphics card for one picture, this one need not get less sharp. */
    int t[LATELY];
    for (int k = 0; k < LATELY; k++) {
        int x = SDL_GetAtomicInt(&l->lately[k]), at = k;
        for (; at > 0 && t[at - 1] > x; at--) t[at] = t[at - 1];
        t[at] = x;
    }
    const float took = (float)t[LATELY / 2];
    if (took <= 0) return;
    /* What it would take with as many as look good. Under 50 pictures a second movement itself gets bad: then, and only then, there are fewer than that. */
    const float there = took * least * least / (l->share * l->share);
    if (!l->poor && l->share <= least + 0.001f && took > TOO_SLOW && took > limit) l->poor = true;
    else if (l->poor && there < TOO_SLOW * 0.8f) { l->poor = false; if (l->share < least) { l->share = least; l->wait = AT_FIRST; l->since = 0; return; } }
    const float lowest = l->poor ? SDL_max(least * 0.7f, 0.5f) : least;
    float want = l->share * SDL_sqrtf(limit * 0.95f / took);
    if (took > limit && l->share > lowest) {
        want = SDL_clamp(want, SDL_max(l->share * 0.7f, lowest), l->share - 1.0f / 32);
        /* More was tried and it was too much: the next try waits longer. */
        l->rest = l->raised && l->since < 60 ? SDL_min(l->rest * 3, (uint32_t)AT_MOST) : AT_FIRST;
        l->raised = false;
    } else if (l->share < 1 && l->since >= (took < limit * 0.85f ? l->rest : l->rest * 8) && took <= limit) {
        want = SDL_clamp(want, l->share + 1.0f / 32, l->share * 1.1f + 1.0f / 32);
        l->raised = true;
    } else return;
    want = SDL_clamp(SDL_roundf(want * 32) / 32, lowest, 1.0f);
    if (want == l->share) return;
    l->share = want; l->wait = AT_FIRST; l->since = 0;       /* two are on their way with the old share */
}

void render_pace(uint64_t handle, uint32_t microseconds) { ((Gpu *)(uintptr_t)handle)->live.pace = microseconds ? (int)SDL_clamp(microseconds, 1000u, 100000u) : 0; }

/* The next picture for a window: starts one, and tells which finished one to show. `out`: the texture, its size, 1 when it will not
   change any more, how long the graphics card took in microseconds, and the thousandths of the pixels that were drawn, each way,
   and 1 while things move. `straight`: it goes to the window in window.c at once instead, and the texture is 1 when it did, or 0 when there was nothing to draw. */
static void still_rests(Gpu *g);
static uint32_t live_next(Gpu *g, uint32_t w, uint32_t h, const Given *a, bool straight, uint64_t *out) {
    if (clock_on) clock_begin();
    trees_made(g, false);
    /* What models and pictures came through is as large as the largest of them, several times. Nothing came for a while: it is given back. */
    if (g->loads && ++g->loads_rest > 60) { SDL_ReleaseGPUTransferBuffer(g->device, g->loads); g->loads = NULL; g->loads_size = 0; }
    if (g->clouds[0].is && ++g->clouds[0].unused > 240) { drop(g, &g->clouds[0].is); g->clouds[0] = (SkyMaps){ 0 }; }        /* the sky of pictures by themselves, when there were none for a while */
    if (++g->own[0].unused == 600) still_rests(g);
    Live *l = &g->live;
    Own *o = &g->own[1];
    Past *p = &o->past;
    if (!l->watch) {
        l->work = SDL_CreateSemaphore(0);
        l->watch = l->work ? SDL_CreateThread(watching, "render", g) : NULL;
        if (!l->watch) return fail("live");
    }
    old_sheets(g);

    /* Lists of heavy models and swarms may have been too short: then they are longer now. */
    const int done = newest(l);
    const bool told = done >= 0 && many_told(g->many, (uint32_t)done), missing = told || (g->detail && done >= 0 && l->number[done] != l->counted && detail_short(g->detail));
    if (done >= 0) { l->counted = l->number[done]; flock_told(g->flocks, (uint32_t)done); }
    if (missing) shadows_old(g);
    const bool rests = notice(g, o, a, w, h, onto_number(g) ^ bent_number(g) ^ pages_number(g), g->changed || missing || g->sky_making);

    /* The newest that is done is handed out, without waiting for the graphics card. Then the next is begun, unless two are on their way already. Of four
       pictures one is always free for it: the window has this one and may still show the one before. */
    int show = newest(l), at = -1;
    if (show >= 0 && show != l->shown) { l->shown_before = l->shown; l->shown = show; }
    if ((p->still < ENOUGH || !rests) && waiting(l) < 2) for (int k = 0; k < SHEETS; k++) if (k != l->shown && k != l->shown_before && SDL_GetAtomicInt(&l->state[k]) != 1) at = k;
    if (at >= 0) {
        Sheet *s = l->sheet[at];
        SDL_SetAtomicInt(&l->state[at], 0);
        if (l->fence[at]) { SDL_ReleaseGPUFence(g->device, l->fence[at]); l->fence[at] = NULL; }
        if (!straight && (!s || s->w != w || s->h != h)) {
            if (s) { surface_free(s->texture); s->next = l->old; l->old = s; }
            l->sheet[at] = s = sheet_make(g, w, h);
            if (!s) return 0;
        }

        const bool moving = p->still < 2;
        steer(l, p->still > 0, o->t.film.up_last, w, h);
        /* In a large picture upscaling takes longer than fs_settle does. Where a picture would not be ready in time anyway it is left out, unless a share was asked for. */
        if (g->film.detail > 0 || (uint64_t)w * h < 2500000 || l->share > 0.7f) l->hurry = false; else if (l->share < 0.6f) l->hurry = true;
        Frame f;
        if (!view_once(g, o, a, w, h, WINDOW, g->film.detail > 0 ? SDL_clamp(g->film.detail, 0.5f, 1.0f) : l->share, &f)) return 0;
        /* What is read back comes before the picture is handed over, as the next one waits for whatever is copied last. */
        if (g->detail) detail_count(g->detail, f.c);
        if (g->many) many_count(g->many, f.c, (uint32_t)at);
        flock_count(g->flocks, f.c, (uint32_t)at);
        if (straight) { if (!window_lay(g, f.c, w, h, true)) { sends_end(true); SDL_CancelGPUCommandBuffer(f.c); forget(g); return 0; } }
        else {
            SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(f.c);
            SDL_DownloadFromGPUTexture(copy, &(SDL_GPUTextureRegion){ .texture = o->t.out, .w = w, .h = h, .d = 1 },
                &(SDL_GPUTextureTransferInfo){ .transfer_buffer = s->memory, .pixels_per_row = s->row, .rows_per_layer = h });
            SDL_EndGPUCopyPass(copy);
        }
        if (clock_on) { clock_part("handing out"); clock_ends(); }
        l->moving[at] = moving;
        l->sent[at] = SDL_GetTicksNS();
        l->fence[at] = sends_end(false) ? SDL_SubmitGPUCommandBufferAndAcquireFence(f.c) : NULL;
        if (!l->fence[at]) { forget(g); return fail("submit"); }
        if (clock_on) clock_part("sending it");
        l->number[at] = ++l->numbers;
        SDL_SetAtomicInt(&l->state[at], 1);
        SDL_SignalSemaphore(l->work);
    }
    if (straight) { out[0] = at >= 0; out[1] = w; out[2] = h; }
    else {
        while (l->shown < 0) { SDL_DelayNS(200000); l->shown = newest(l); }     /* only the very first */
        show = l->shown;
        out[0] = (uint64_t)(uintptr_t)l->sheet[show]->texture; out[1] = l->sheet[show]->w; out[2] = l->sheet[show]->h;
    }
    out[3] = p->still >= ENOUGH && rests && !waiting(l) && show == newest(l); out[4] = (uint64_t)SDL_GetAtomicInt(&l->took); out[5] = p->w ? p->iw * 1000 / p->w : 0;
    out[6] = p->still < CALM;
    return problem[0] == 0;
}

uint32_t render_live(uint64_t handle, uint32_t w, uint32_t h, GIVEN_ARGS, uint64_t *out, size_t outn) {
    const Given a = GIVEN_LIST;
    problem[0] = 0;
    SDL_ClearError();
    if (outn != 7 || !fits(&a, w, h)) return problem[0] ? 0 : fail("live");
    return live_next((Gpu *)(uintptr_t)handle, w, h, &a, false, out);
}

/* Waits until the picture that was begun last is done, and makes it the one that was handed out: for a film, which must have every one of them. Also until
   the shaders are there that it asked for: when `render_custom_made` gives another number than before, it was drawn without one and should be drawn again. */
uint32_t render_live_done(uint64_t handle) {
    Live *l = &((Gpu *)(uintptr_t)handle)->live;
    problem[0] = 0;
    custom_wait((Gpu *)(uintptr_t)handle);
    upscale_wait(((Gpu *)(uintptr_t)handle)->own[1].t.film.up);
    while (waiting(l)) SDL_DelayNS(100000);
    const int show = newest(l);
    if (show < 0) return fail("there is no live picture yet");
    if (show != l->shown) { l->shown_before = l->shown; l->shown = show; }
    return 1;
}

/* Whether the window's pictures are upscaled, see upscale.m: UPSCALE_COMING until the first one is shown, and UPSCALE_NONE where that cannot be, or is not wanted. */
uint32_t render_live_upscaled(uint64_t handle) {
    const FilmTargets *m = &((Gpu *)(uintptr_t)handle)->own[1].t.film;
    const int is = m->up_w ? upscale_state(m->up) : UPSCALE_NONE;
    return (uint32_t)(is == UPSCALE_THERE && m->up_run < BESIDE ? UPSCALE_COMING : is);
}

/* Is there anything for `render_live` to do: a newer picture than the one shown, or room to begin another? */
uint32_t render_live_room(uint64_t handle) {
    const Live *l = &((Gpu *)(uintptr_t)handle)->live;
    return newest(l) != l->shown || waiting(l) < 2;
}

/* Copies the picture that `render_live` handed out last, without the gaps between its rows. With no room in `out` only the size is told. */
uint32_t render_live_read(uint64_t handle, uint32_t *size, size_t sizen, uint8_t *out, size_t outn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Live *l = &g->live;
    problem[0] = 0;
    if (sizen != 2 || l->shown < 0) return fail("there is no live picture yet");
    const Sheet *s = l->sheet[l->shown];
    size[0] = s->w; size[1] = s->h;
    if (outn == 0) return 1;
    if (outn != (size_t)s->w * s->h * 4) return fail("the picture's size is not possible");
    const uint8_t *at = SDL_MapGPUTransferBuffer(g->device, s->memory, false);
    if (!at) return fail("copy back");
    for (uint32_t y = 0; y < s->h; y++) memcpy(out + (size_t)y * s->w * 4, at + (size_t)y * s->row * 4, (size_t)s->w * 4);
    SDL_UnmapGPUTransferBuffer(g->device, s->memory);
    return 1;
}

static void live_close(Gpu *g) {
    Live *l = &g->live;
    if (l->watch) {
        SDL_SetAtomicInt(&l->end, 1);
        SDL_SignalSemaphore(l->work);
        SDL_WaitThread(l->watch, NULL);
    }
    if (l->work) SDL_DestroySemaphore(l->work);
    for (int k = 0; k < SHEETS; k++) {
        if (l->fence[k]) SDL_ReleaseGPUFence(g->device, l->fence[k]);
        if (l->sheet[k]) { surface_free(l->sheet[k]->texture); l->sheet[k]->next = l->old; l->old = l->sheet[k]; }
    }
    old_sheets(g);                                           /* what a window still shows is never freed: better than a picture out of freed memory */
}

/* All but the shadow pictures, which may belong to others too. */
static void own_close(Gpu *g, Own *o) {
    g->o = o;
    for (int k = 0; k < STORES; k++) if (o->stores[k].buffer) SDL_ReleaseGPUBuffer(g->device, o->stores[k].buffer);
    drop_targets(g);
    air_view_close(g, o);
    Bounced *b = &o->b;
    drop(g, &b->soft); drop(g, &b->sharp); drop(g, &b->far); drop(g, &b->first_soft); drop(g, &b->first_sharp);
    if (b->hits) SDL_ReleaseGPUBuffer(g->device, b->hits);
    if (b->light) SDL_ReleaseGPUBuffer(g->device, b->light);
    solids_free(b);
    SDL_free(o->past.was); SDL_free(o->past.was_tag); SDL_free(o->past.moves);
    water_view_close(g->water, o->water);
    drops_view_close(g->drops, o->drops);
    flat_past_close(o);
    o->water = NULL;
}
/* A window goes on and nobody asked for a picture by itself for a while: what those need is over a hundred megabytes, and is there again with the next one. */
static void still_rests(Gpu *g) {
    Own *o = &g->own[0], *now = g->o;
    if (!o->past.w && !o->t.out && !o->b.light) return;
    own_close(g, o);
    Shadows *s = o->shadows;
    *o = (Own){ 0 };
    shadows_drop(g, s);
    *s = (Shadows){ .sun = shadow_pictures(g, 1, 1), .lamps = shadow_pictures(g, 1, 1) };
    own_open(g, o, s, false);
    g->o = now;
}

#include "onto.c"
#include "sheet.c"
#include "custom.c"
#include "window.c"

void render_close(uint64_t handle) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    if (!g) return;
    if (g->device) {
        ready_close(g);
        SDL_WaitForGPUIdle(g->device);
        window_close(g);
        live_close(g);
        onto_close(g);
        pages_close(g);
        custom_close(g);
        bent_close(g);
        skin_close(g);
        film_close(g);
        detail_close(g->detail);
        many_close(g->many);
        flock_close(g->flocks);
        dust_close(g->dust);
        air_close(g);
        flats_close(g);
        sky_close(g);
        for (uint32_t k = 1; k <= g->meshes.count; k++) render_free(handle, 0, k);
        for (uint32_t k = 1; k <= g->pictures.count; k++) { ((Picture *)list_at(&g->pictures, k))->uses = 0; render_free(handle, 1, k); }
        if (g->upload) SDL_ReleaseGPUTransferBuffer(g->device, g->upload);
        if (g->loads) SDL_ReleaseGPUTransferBuffer(g->device, g->loads);
        if (g->download) SDL_ReleaseGPUTransferBuffer(g->device, g->download);
        if (g->asked.fence) SDL_ReleaseGPUFence(g->device, g->asked.fence);
        if (g->asked.memory) SDL_ReleaseGPUTransferBuffer(g->device, g->asked.memory);
        SDL_GPUSampler *s[] = { g->wrap, g->clamp, g->compare };
        for (int k = 0; k < 3; k++) if (s[k]) SDL_ReleaseGPUSampler(g->device, s[k]);
        SDL_GPUTexture **t[] = { &g->white, &g->flat, &g->around, &g->brdf };
        for (int k = 0; k < 4; k++) drop(g, t[k]);
        for (int n = 0; n < 2; n++) own_close(g, &g->own[n]);
        water_close(g->water);
        drops_close(g->drops);
        for (int k = 0; k < 3; k++) shadows_drop(g, &g->shadows[k]);
        if (g->nodes) SDL_ReleaseGPUBuffer(g->device, g->nodes);
        if (g->triangles) SDL_ReleaseGPUBuffer(g->device, g->triangles);
        for (int k = 0; k < 2; k++) SDL_free(g->places[k].gaps);
        if (g->sorted.buffer) SDL_ReleaseGPUBuffer(g->device, g->sorted.buffer);
        for (SDL_GPUComputePipeline **p = &g->trace; p <= &g->reflect_smooth; p++) if (*p) SDL_ReleaseGPUComputePipeline(g->device, *p);
        for (SDL_GPUGraphicsPipeline **p = g->through; p <= &g->move; p++) if (*p) SDL_ReleaseGPUGraphicsPipeline(g->device, *p);
        SDL_DestroyGPUDevice(g->device);
    }
    SDL_free(g->meshes.at); SDL_free(g->pictures.at); SDL_free(g->materials.at);
    SDL_free(g);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
