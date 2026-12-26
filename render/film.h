/* The finished picture, see film.c, which is part of gpu.c. */
#pragma once

/* What Blood says about it, in the order of `Film.numbers` in film.blood. Anything that is not a number counts as 0. */
typedef struct {
    float edges, detail, passed, looks;
    float shutter, bright, raw, cut;
    float length, opening, sensor, focus;                    /* of the lens. No length: no lens */
    float pull, blades, squeeze, again;
    float exposure, shine, contrast, saturation;
    float warmth, corners, eye, grain;
} FilmGiven;
enum { EDGES_BEST, EDGES_FAST, EDGES_NONE };
/* For measuring: the part named by `again` is worked out six times instead of once. */
enum { MOVEMENT = 1, SETTLING, MOTION, LENS, GLOW_, FINISH };
#define TIMES(g, part) ((g)->film.again == (float)(part) ? 6 : 1)

/* Its own pictures of one view. They depend on the size, as those in Targets. */
typedef struct {
    SDL_GPUTexture *memo[2];                                 /* what stood out here lately, see fs_settle */
    SDL_GPUTexture *fastest, *nearby, *smeared;              /* the fastest movement in each tile and around it, and the picture with all that moves in it smeared */
    SDL_GPUTexture *crisp[2];                                /* with a lens: the part of `settled` that is sharp */
    SDL_GPUTexture *focus[2], *small, *ahead, *reach, *wide, *far[2], *close[2], *drawn;     /* the lens, see film.metal */
    SDL_GPUTexture *cube;                                    /* what the screen shows for each color of the light, for the look `cube_for` */
    float cube_for[4]; bool cube_there, crisp_there;
    float open;                                              /* how much of the way since the last picture falls into the time the shutter is open. 0: nothing is smeared */
} FilmTargets;
typedef struct {
    SDL_GPUGraphicsPipeline *settle, *alone, *plain, *eye, *down, *up, *cube, *finish, *finish_lens;
    SDL_GPUGraphicsPipeline *fastest, *nearby, *smear, *settle_lens, *crisp, *focus, *small, *reach, *wide, *blur, *fill, *lens;       /* made when they are first used */
} FilmLooks;
