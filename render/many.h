/* A great many things at once, swarms of up to a million: the graphics card knows where they are, finds those that are seen
   and draws them. See many.c. */
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The first of the five vertex storage buffers that the `many` vertex shaders read, counted as SDL does. */
enum { MANY_SLOT = 3, MANY_BUFFERS = 5 };

typedef struct Many Many;

/* `code` holds all shaders, and stays where it is. The renderer `gpu` makes the kernels, now or soon. NULL when the card refuses; SDL knows why. */
Many *many_open(uint64_t gpu, SDL_GPUDevice *device, const char *code, size_t size);
/* What makes the pictures of far plants. Takes a moment, and may do so on another thread. */
bool many_cards_open(Many *m);
void many_close(Many *m);

/* What the picture is of. `shadows`: 24 numbers per view, as the shaders read them; `wanted`: one bit for each that is drawn this time. `last`: the depth of the picture before, seen with
   `last_clip` and `last_w` by `last_h` pixels large, or NULL: what was hidden in it is left out. `live`: the pictures follow each other. */
typedef struct {
    const float *clip, *shadows; uint32_t shadows_n, wanted, w, h;
    SDL_GPUTexture *last; const float *last_clip; uint32_t last_w, last_h;
    SDL_GPUSampler *any;
    bool live;
    SDL_GPUComputePipeline *folk;                           /* the kernel of crowd.c, or NULL when no picture had people yet */
    float share;                                             /* how many of the pixels of the finished picture `w` by `h` are, each way: forms are chosen for that one */
    float air;                                               /* so many metres of fog can have shafts of the sun in them, 0 without */
} ManyFor;
/* The ground that swarms stand on, seen from above: gpu.c draws it, as it has the models. For k = 0, 1, ... until `many_land` says no: when `many_land_kept` finds
   that `look`, a number made of all that is drawn there, is another one than last time, both views are drawn between `many_land_look` and `many_land_done`. */
typedef struct { float clip[2][16]; uint32_t draws, draws_n; } ManyLand;
bool many_land(const Many *m, uint32_t k, ManyLand *out);
bool many_land_kept(Many *m, uint32_t k, uint64_t look);
SDL_GPURenderPass *many_land_look(Many *m, SDL_GPUCommandBuffer *c, uint32_t k, int which);
bool many_land_done(Many *m, SDL_GPUCommandBuffer *c, uint32_t k, SDL_GPUSampler *any);
/* After a picture that could not be finished. */
void many_forget(Many *m);
/* Takes what chases to the moment of the swarms, and finds what the player touches. After the ground, before `many_find`; `many_count` and `many_told` bring the answer. */
bool many_step(Many *m, SDL_GPUCommandBuffer *c);
/* `member` UINT32_MAX: `count` more of them, no longer known which. */
typedef struct { uint32_t tag, member, count; float place[3]; } ManyTouch;
/* For a file that moves members itself, on the graphics card (flock.c). It says every picture where they are; which of them are seen, in which form or as a dot, their
   shadows, clicks and colours all stay here.
   1. The frame has a `Many` for them, with its own `tag`, in which `moves` says that the places are given (7, MANY_GIVEN in many.metal).
   2. Once per picture, in the same commands and before `many_find`: `many_given` answers a buffer, and the first member of this swarm in it. Room stays the same as long as
      `count` and `seed` do; `began` is another number when it is new, and then nothing is in it yet.
   3. A compute pass of that file writes a `ManyChaser` for each member there: the place in the world, and the way in metres per second, packed with `many_pack_way`
      as shares of twice the swarm's speed. `time`: the moment that these places are of. Later pictures go on along the way for up to a tenth of a second, so
      60 steps a second are enough.
   Size, colour and the way it looks along follow from the member's number: many_one, many_turn and many_form in many.metal. */
bool many_given(Many *m, SDL_GPUCommandBuffer *c, uint32_t tag, float time, SDL_GPUBuffer **places, uint32_t *first, uint32_t *began);
/* Before anything is drawn. */
bool many_find(Many *m, SDL_GPUCommandBuffer *c, const ManyFor *f);

/* In a render pass. `mesh`: the model of a draw record, 0 for dots. `first` and `count` as in the record. */
void many_bind(Many *m, SDL_GPURenderPass *r);
void many_bind_pixels(Many *m, SDL_GPURenderPass *r);        /* what the pixels of grass look up */
void many_draw(Many *m, SDL_GPURenderPass *r, uint32_t mesh, uint32_t first, uint32_t count);

/* For the pass that looks back at the last picture: the members seen, or NULL, and how many fit. */
SDL_GPUBuffer *many_seen(const Many *m);
uint32_t many_room(const Many *m);
/* After `many_find`: whether wind moved some of them since the last picture, although they stand where they stood. */
bool many_sways(const Many *m);
/* A number made of everything that is to be drawn. */
uint64_t many_number(const Many *m);
/* Whether the next picture has crowds, see crowd.c. */
bool many_folks(const Many *m);

/* Copies the counters back, in the same commands, into place `at` of 5. */
void many_count(Many *m, SDL_GPUCommandBuffer *c, uint32_t at);
/* Once those commands are done. True when a list was too short, so that something is missing. It is longer now: draw again. */
bool many_told(Many *m, uint32_t at);

/* gpu.c has these. */
uint32_t render_refuse(const char *what);
/* What the processor sends for a picture goes together and ahead of it, see gpu.c. */
SDL_GPUCopyPass *render_sends(SDL_GPUCommandBuffer *c);
void render_sent(SDL_GPUCopyPass *p);
/* Waits until all that swarms need is made. */
bool render_many_ready(uint64_t gpu);
/* Makes a kernel, or has it made on another thread, see ready.c. Then `to` is filled before the first picture. */
bool render_kernel(uint64_t gpu, SDL_GPUComputePipeline **to, const SDL_GPUComputePipelineCreateInfo *how);
Many **render_many_of(uint64_t handle);
bool render_material_of(uint64_t gpu, uint32_t id, float *numbers, SDL_GPUTexture **maps, SDL_GPUSampler **wrap);
