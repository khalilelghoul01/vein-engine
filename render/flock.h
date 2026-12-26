/* Flocks and shoals: up to hundreds of thousands that look at each other, moved by the graphics card. See flock.c. */
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One flock as flock.blood describes it: Plan.flock. */
typedef struct {
    uint32_t tag, count, seed, flags;                       /* see below */
    float place[3], around, time, speed, size, space;       /* space: metres between two neighbours */
    float apart, same, together, follow;                    /* how strong the rules are, see `rules` in flock.metal */
    float turn, roll, level, own;                           /* m/s2, radians per second, 1/s, m/s2 */
    float passes, lasts, rests, swerves;                    /* alarm, see `wave` in flock.metal */
    float flat, low, high, near;                            /* how flat it is, 1 is a ball; heights; how near the player may come */
    float player[4];                                        /* w 0: there is none */
    float starts, slowest, fastest, sees;                   /* seconds between two of them that are startled by nothing, 0 never; shares of `speed`; how far it sees what is in the way */
} FlockIs;
/* Somebody they flee from, or a noise that startles those who hear it. `far` in metres. `id` tells it from others in the picture after.
   `takes`: whoever comes so near to it, in metres, is gone for good. */
typedef struct { float place[3], far; uint32_t id, noise; float takes; } FlockScare;
/* What is in their way, as trace.metal has it: `solids`, the tree over them, the nodes and the triangles of their models. The first is NULL when there is nothing. */
typedef struct { SDL_GPUBuffer *in[4]; } FlockWorld;

/* flags: they go to the player instead of fleeing, they walk on the ground, they walk on walls and ceilings as well, they fly in lines behind their leaders */
enum { FLOCKS = 64, FLOCK_SCARES = 64, FLOCK_CROWNS = 16384, FLOCK_CHASE = 1, FLOCK_WALKS = 2, FLOCK_CLIMBS = 4, FLOCK_LINES = 8 };

typedef struct Flocks Flocks;
typedef struct Many Many;

/* `code` holds all shaders, and stays where it is. NULL when the card refuses; SDL knows why. */
Flocks *flock_open(SDL_GPUDevice *device, const char *code, size_t size);
void flock_close(Flocks *f);
/* Goes on to the time of the flocks and tells the swarms where everybody is, in the commands of a picture before `many_find`. With `on` this is one
   picture after another. Without, it is any moment: they catch up with it, for at most ten seconds, and nothing goes back when it is an earlier one. Other flocks than those of
   the window are flown apart from them. */
bool flock_go(Flocks *f, SDL_GPUCommandBuffer *c, Many *m, const FlockWorld *w, bool on);
/* How many flocks the next picture has. */
uint32_t flock_number(const Flocks *f);
/* Crowns of trees and the like that birds fly around: balls, each with its middle and its radius. They stay until others come. */
bool flock_crowns(Flocks *f, const float (*balls)[4], uint32_t n);
/* How many each flock has around the player and so on: into the commands of picture `at`, and out of them when it is done. `at` as for `many_count`. */
void flock_count(Flocks *f, SDL_GPUCommandBuffer *c, uint32_t at);
void flock_told(Flocks *f, uint32_t at);
/* After a picture that could not be finished. */
void flock_forget(Flocks *f);

/* gpu.c has these. */
Flocks *render_flock_of(uint64_t handle);
Flocks *render_flock_had(uint64_t handle);                  /* NULL when nothing flew yet: asking must not translate the shaders of flocks for a game without any */
uint32_t render_refuse(const char *what);
/* What the processor sends for a picture goes together and ahead of it, see gpu.c. */
SDL_GPUCopyPass *render_sends(SDL_GPUCommandBuffer *c);
void render_sent(SDL_GPUCopyPass *p);
