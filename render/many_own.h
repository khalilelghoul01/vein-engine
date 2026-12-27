/* What many.c and many_leaves.c share. */
#pragma once
#include "many.h"

enum { SWARM = 128, VIEW = 52, ARG = 8, LIST = 4, STRIDE = 12, COUNTS = 256, DOT_LISTS = 64, MOST_VIEWS = 32, MOST_SWARMS = 512, TOLD = 5, LANDS = 64, LAND_NUMBERS = 12, WIDEST = 1024, KEEPS = 64, RING = 132, RINGS = 64, TOUCHED_N = RING + RINGS * 4, STEPS = 60, MOST_STEPS = 8, BLOCK = 512 };
enum { SWARMS, VIEWS, ARGS, LISTS, COUNTERS, SEEN, ENTRIES, ORDER, PYRAMID, LIT, LAND, KEPT, CHASERS, TOUCHED, SORTED, SUMS, PLANTED, CROWNS, BATCHES, LEAF_LISTS, LEAF_ARGS, LEAVES, CELLS, BUFFERS };      /* LEAVES: the batches, sorted */
enum { K_LOOK, K_SUMS, K_ARGS, K_ORDER, K_CROWN, K_LEAF_SUMS, K_LEAF_ARGS, K_LEAF_ORDER, K_SORT_COUNT, K_SORT_SUM, K_SORT, K_PYRAMID, K_PYRAMID_MORE, K_LIT, K_LIT_AROUND, K_LAND, K_STEP, KERNELS };
enum { LIT_CELLS = 64, SUNS = 6 };                               /* of ManyLit */
enum { C_ENTRIES = 2, C_SHORT = 3, C_NEXT = 4, C_CROWNS = 8, C_BATCHES = 12, C_LEAF_NEXT = 13 };             /* places in the counters, as in many.metal */
/* Places in a swarm's numbers, as in many.metal. */
enum { S_PLACE = 0, S_MOVED = 4, S_TIME = 8, S_WIND = 31, S_PLAYER = 32, S_LAST_PLAYER = 36, S_COUNT = 40, S_VIEWS = 44, S_GROUPS = 45, S_TAG = 46, S_FIRST = 47, S_KEEP = 100, S_TICK = 104, S_PLANTED = 108, S_CROWN = 112 };
enum { CHASE = 3, GIVEN = 7, COLLECT = 8, COUNT = 16, FOLK_FLAG = 512, S_FLAGS = 43, FOLK_LISTS = 32, PLANTED_BYTES = 20 };                /* how they move; and flags, as in many.metal */

enum { CROWN_CELLS = 129, EACH = 64, BATCH = 16, POINTS = 32, LEAF_KINDS = 8 };             /* as in many_leaves.metal */
/* `slot`: its cells in CELLS, and 1. For every shape where its indices begin in `pattern`, and how many a batch has. */
typedef struct { SDL_GPUBuffer *leaves, *shapes, *pattern; uint32_t slot, first[LEAF_KINDS], count[LEAF_KINDS]; } Crown;
typedef struct { SDL_GPUTexture *look[2]; } Card;            /* colours, and which way they face, see many_cards.metal */
/* `holds`, `poses`: only with bones, see crowd.c. */
typedef struct { SDL_GPUBuffer *places, *looks, *indices, *holds, *poses; uint32_t vertices, index_count, holds_n, poses_n; Crown crown; Card card; } Model;
typedef struct { float clip[16], size[4]; uint32_t levels[4], most[4], turn[4]; } Past;      /* as DetailPast */
typedef struct { uint32_t most[4], size[4], leaves[4]; float fine[4]; } All;
typedef struct { float back[16], size[4]; uint32_t how[4]; } Back;
typedef struct { uint32_t tag; float place[3], player[3], time; } Was;
typedef struct { float x, z, wide, top, low, own; uint32_t side, first, draws, draws_n, unused[2]; } Land;     /* as in many.blood */

/* What is remembered of a swarm's members from step to step, at `first` in KEPT and CHASERS. `known`: how many touches of it were told. */
typedef struct { uint32_t tag, count, seed, moves, first, began, known; float time, player[3]; int64_t step; uint64_t used; bool fresh; } Keep;       /* fresh: began in the newest step */

/* A list of members at given places: `room` of them from `first` on in PLANTED. */
typedef struct { uint32_t first, count, room; } List;

struct Many {
    SDL_GPUDevice *device;
    SDL_GPUComputePipeline *kernels[KERNELS];
    Model *models; uint32_t models_n;
    SDL_GPUBuffer *buffers[BUFFERS]; uint32_t rooms[BUFFERS];
    SDL_GPUTransferBuffer *upload, *download; uint32_t upload_size;
    float *swarms; uint32_t swarms_n;
    uint32_t *args, args_n, args_room, lists_n;
    uint64_t number, members;
    uint32_t most_entries, turn;
    All all;
    Past past;
    Back back;
    Was was[MOST_SWARMS]; uint32_t was_n;
    Land lands[LANDS]; uint32_t lands_n; uint64_t kept[LANDS];
    List *lists; uint32_t planted_n;
    struct Folks *folks;                                    /* of crowd.c */
    Keep keeps[KEEPS]; uint64_t steps; uint32_t events;
    bool grew;                                              /* the newest commands move what is remembered into larger buffers */
    ManyTouch touches[256]; uint32_t touches_n;
    SDL_GPUTransferBuffer *send;                            /* swarms, for a step */
    SDL_GPUTexture *above[2], *deep;                        /* one look from above each, and its depth */
    uint32_t crowned[MOST_SWARMS], crowns_n, slots_n;       /* the models of the crowns of this picture; room for cells */
    uint32_t most_crowns, most_batches;
    const char *code; size_t code_size;
    SDL_GPUGraphicsPipeline *card_makers[2]; SDL_GPUSampler *smooth; SDL_GPUTexture *large[3];      /* large: where one side of a plant is drawn first */
    bool leafy;                                             /* the vertex buffers of leaves are bound */
    bool sways;                                             /* wind moved something since the last picture */
    bool ready, counted[TOLD], told_touches[TOLD], drawn[TOLD];
};

bool many_room_for(Many *m, int which, uint64_t need);          /* what was in it is gone */
/* In crowd.c. `mixes`: its kernel. */
bool folk_step(Many *m, SDL_GPUCommandBuffer *c, SDL_GPUComputePipeline *mixes, bool live);
void folk_bind(Many *m, SDL_GPURenderPass *r, const Model *k);
uint64_t folk_number(const Many *m);
void folk_forget(Many *m);
void folk_close(Many *m);
/* Room for `count` members at given places, in list `old` or in a new one. Answers its number, or 0. What was in it is gone when it had less room. */
uint32_t many_list(Many *m, uint32_t old, uint64_t count);
uint32_t render_many_put(uint64_t gpu, const float *v, size_t vn, const uint32_t *ix, size_t in, uint32_t members);
void render_many_free(uint64_t gpu, uint32_t id);

bool many_longer(Many *m, SDL_GPUCommandBuffer *c, int which, uint64_t need);      /* what was in it stays */
void many_fold(const float *n, float *x, float *y);
enum { MANY_SHOWN = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ };
bool many_make_room(Many *m, uint32_t members);
uint32_t many_add(Many *m, const Model *k);
void many_model_free(Many *m, Model *k);
void many_crown_free(Many *m, Crown *k);
void many_card_free(Many *m, Card *k);
void many_cards_close(Many *m);
float many_card_from(void);
bool many_leaves_room(Many *m, uint32_t views);
/* The records of the draws of leaves, `views * crowns * LEAF_KINDS` of them. */
void many_leaves_args(const Many *m, uint32_t *out);
void many_leaves_draw(Many *m, SDL_GPURenderPass *r, uint32_t mesh, uint32_t first, uint32_t what);
