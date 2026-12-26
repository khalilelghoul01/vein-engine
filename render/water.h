/* Water: waves worked out on the graphics card, a mesh from the eye to the horizon, and the light on it. See water.c. */
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Water Water;
/* What a view has for itself: pictures of its size. */
typedef struct WaterView WaterView;

/* `code` holds all shaders, and stays where it is. NULL when the card refuses; SDL knows why. */
Water *water_open(SDL_GPUDevice *device, const char *code, size_t size);
void water_close(Water *w);
void water_view_close(Water *w, WaterView *v);

/* A number made of all water that is to be drawn and its moment. 0: there is none, and nothing below costs anything. */
uint64_t water_number(const Water *w);
/* Once for each picture, before anything is drawn: brings the waves to their moment. `live`: the pictures follow each other, and foam stays from one to the next.
   Without it the same moment always looks the same. `globals`: as the shaders read them, not moved. `over`: what lies
   over the sky, see sky.c. */
bool water_waves(Water *w, SDL_GPUCommandBuffer *c, bool live, const float *globals, size_t bytes, SDL_GPUTexture *over, SDL_GPUSampler *clamp);

/* `hdr`: the light of all that is dry; another picture with the water in it takes its place. `near`: how far away the dry things are, `what`: which object is where.
   `room_w` and `room_h`: how large these pictures are, of which `w` by `h` pixels are used. `scene`: what rays need, or its first is NULL. */
typedef struct {
    const float *globals; size_t bytes;
    uint32_t w, h, room_w, room_h;
    bool live;
    SDL_GPUTexture **hdr, *near, *what, *base, *soft, *far, *sun;
    SDL_GPUBuffer *shadows, *scene[5];
    SDL_GPUSampler *clamp, *wrap, *compare;
} WaterFor;
/* The depth with the water in it, for what is drawn after it, or NULL after a mistake. `near` keeps what is under water. */
SDL_GPUTexture *water_draw(Water *w, SDL_GPUCommandBuffer *c, WaterView **v, const WaterFor *f);
/* Draws into `move`, behind the pass that takes everything for stiff, where the water of this view was one picture before. `from`: the numbers of the settling step.
   Only after water_draw for the same picture. */
bool water_moves(Water *w, SDL_GPUCommandBuffer *c, const WaterView *v, SDL_GPUTexture *move, uint32_t iw, uint32_t ih, const float *globals, size_t bytes, const void *from, size_t from_bytes);
/* Whether the eye is wholly under water: then there is no air before it, and so no fog. */
bool water_covers(const Water *w, const float *globals);
/* In a render pass of the id picture. */
void water_tag(Water *w, SDL_GPUCommandBuffer *c, SDL_GPURenderPass *r, bool live, const float *globals, size_t bytes);
/* After a picture that could not be finished. */
void water_forget(Water *w);

/* gpu.c has these. With `make` the water is made when there is none yet. */
uint32_t render_refuse(const char *what);
Water *render_water_of(uint64_t handle, bool make);
