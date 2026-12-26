/* Liquids made of drops that flow, fill things and splash. The graphics card moves them. See water_drops.c. */
#pragma once
#include "water.h"

typedef struct Drops Drops;
/* What a view has for itself: pictures of its size. */
typedef struct DropsView DropsView;

/* `code` holds all shaders, and stays where it is. NULL when the card refuses; SDL knows why. */
Drops *drops_open(SDL_GPUDevice *device, const char *code, size_t size);
void drops_close(Drops *d);
void drops_view_close(Drops *d, DropsView *v);
/* A number made of all liquids and their moment. 0: there is none, and nothing below costs anything. */
uint64_t drops_number(const Drops *d);
/* Once for each picture, before anything is drawn: takes them to their moment. `world`: what they bump into, as trace.metal has it, or its first is NULL. */
bool drops_go(Drops *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *const world[4], bool live);
/* Lays them over the picture, as water_draw. `front`: the depth with the other water in it. What comes back is the depth with these too, or NULL after a mistake. */
SDL_GPUTexture *drops_draw(Drops *d, SDL_GPUCommandBuffer *c, DropsView **v, const WaterFor *f, SDL_GPUTexture *front);
void drops_forget(Drops *d);

/* gpu.c has this. With `make` they are made when there are none yet. */
Drops *render_drops_of(uint64_t handle, bool make);
