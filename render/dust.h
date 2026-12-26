/* Particles: fire, smoke, sparks, rain. They are born, move and die on the graphics card. See dust.c. */
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One layer of an effect, as dust.blood describes it: Plan.dust. What begins with `rows` goes to the card as it is. */
typedef struct {
    uint32_t tag, seed, look, flags;                         /* `tag` is another one for each layer of each effect. From 8 bits up in `flags`: which of its pictures it shows */
    uint32_t steps; float part, rate; uint32_t most;         /* how long it has gone on: whole steps, and a part of one; births per second; how many are born in all, 0 no end */
    float longest;                                           /* seconds that the oldest lives */
    uint32_t pieces, swarm; float time;                      /* those that are models: how many members their swarm has, its tag, and its time */
    float rows[12], way[4];                                  /* where it is; how fast it moves by itself, in metres per second, when that is known */
    float more[52];                                          /* see `DustLayer` in dust.metal */
} DustIs;
/* What they bump into, as trace.metal has it: `solids`, the tree over them, the nodes and the triangles of their models. The first is NULL when there is nothing. */
typedef struct { SDL_GPUBuffer *in[4]; } DustWorld;

enum { DUST_LAYERS = 1024 };
/* In `flags`: how it is drawn. Smoke, flames, solid things such as leaves, and what is so small that it needs no order. */
enum { DUST_THICK, DUST_FLAMES, DUST_SOLID, DUST_THIN, DUST_CLASSES, DUST_CLASS = 3 };
/* Pictures of the project that they can show, squares of so many pixels. */
enum { DUST_PRINTS = 32, DUST_PRINT = 256 };

typedef struct Dust Dust;
typedef struct Many Many;

/* What a picture is of. `globals`: as the shaders read them. */
typedef struct {
    const float *globals; uint32_t globals_bytes, w, h;
    SDL_GPUTexture *hdr, *near;
    SDL_GPUBuffer *lamps, *shadows;
    SDL_GPUTexture *sun, *views, *soft, *sharp, *far, *around;       /* the shadow pictures, the light probes, the sky */
    const void *air; uint32_t air_bytes; SDL_GPUTexture *air_sum, *air_sunny;                    /* the fog, see `air_given` in air.c */
    SDL_GPUSampler *clamp, *compare;
} DustFor;

/* NULL when the card refuses; SDL knows why. */
Dust *dust_open(SDL_GPUDevice *device);
void dust_close(Dust *d);
/* After a picture that could not be finished. */
void dust_forget(Dust *d);
/* A number made of everything that is to be drawn, 0 when there is nothing. */
uint64_t dust_number(const Dust *d);
/* Whose picture it is: one that knows none before, for which all is worked out from the beginning; the window's, whose pictures follow each other; one that is
   made beside the window's, and takes them from there when they are at the same moment. */
enum { DUST_ALONE, DUST_WINDOW, DUST_BESIDE };
/* Takes them to the moment of the frame. */
bool dust_go(Dust *d, SDL_GPUCommandBuffer *c, const DustWorld *w, int whose);
/* Those that are models are drawn as swarms are: tells them where each piece is. After `dust_go` and before `many_find`. */
bool dust_pieces(Dust *d, SDL_GPUCommandBuffer *c, Many *m);
/* Finds those that are seen and the light on them, for this look. Then `dust_draw` draws them over the light, before the picture is put to those before it. */
bool dust_find(Dust *d, SDL_GPUCommandBuffer *c, const DustFor *f);
bool dust_draw(Dust *d, SDL_GPUCommandBuffer *c, const DustFor *f);

/* gpu.c has these. */
Dust *render_dust_of(uint64_t handle);
uint32_t render_refuse(const char *what);
