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
    float shadows[3], sharpen, middle[3], mist, lights[3], rays;    /* the three wheels, 1 1 1 is as it is */
    float bend, fringe, flare, breathes;
    float table, table_n, table_by, upscales;                /* a picture with a table of colours: its number, steps to a side, how much of it. 1 when upscale.m may be used */
} FilmGiven;
enum { EDGES_BEST, EDGES_FAST, EDGES_NONE };
/* For measuring: the part named by `again` is worked out six times instead of once. */
enum { MOVEMENT = 1, SETTLING, MOTION, LENS, GLOW_, FINISH };
#define TIMES(g, part) ((g)->film.again == (float)(part) ? 6 : 1)

/* Its own pictures of one view. They depend on the size, as those in Targets. */
enum { BEHINDS = 5 };                                           /* pictures of the background behind near things in a lens, each half as wide as the one before */
typedef struct {
    SDL_GPUTexture *memo[2];                                 /* what stood out here lately, see fs_settle */
    SDL_GPUTexture *fastest, *faster, *nearby, *smeared;     /* the fastest movement in 4 by 4 pixels, in 16 by 16, and around each tile, and the picture with all that moves in it smeared */
    SDL_GPUTexture *crisp[2];                                /* with a lens: the part of `settled` that is sharp */
    SDL_GPUTexture *focus[2], *small, *ahead, *reach, *reached, *wide, *hole[BEHINDS], *far[2], *close[2], *drawn;     /* the lens, see film.metal */
    SDL_GPUTexture *line[2];                                 /* the blue line of squeezed glass, in a quarter of the size */
    SDL_GPUTexture *extra;                                   /* flare and beams, in a quarter of the size */
    SDL_GPUTexture *cube;                                    /* what the screen shows for each color of the light, for the look `cube_for` */
    float cube_for[24]; bool cube_there, crisp_there;
    Upscale *up;                                             /* what puts the pictures together while things move, see upscale.m, or NULL */
    uint32_t up_run, up_w, up_h, up_same; bool up_last, up_ever;       /* pictures it made in a row; the size asked for last, and for how many pictures; it made the last one; there was one before */
    float open;                                              /* how much of the way since the last picture falls into the time the shutter is open. 0: nothing is smeared */
} FilmTargets;
typedef struct {
    SDL_GPUGraphicsPipeline *settle, *alone, *plain, *eye, *down, *up, *cube, *finish, *finish_lens, *finish_smear, *finish_rich, *flare, *line[3];
    SDL_GPUGraphicsPipeline *fastest, *faster, *nearby, *smear, *settle_lens, *crisp, *focus, *small, *reach, *reached, *wide, *hole, *blur, *fill, *lens;       /* made when they are first used */
} FilmLooks;
