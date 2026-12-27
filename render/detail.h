/* Heavy models in clusters: which of them a picture needs is decided on the graphics card. See detail.c. */
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The first of the three vertex storage buffers that the `_detail` vertex shaders read, counted as SDL does, without the
   uniform buffers. The same for all of them. DETAIL_BUFFER in detail.metal is one more. */
enum { DETAIL_SLOT = 3, DETAIL_BUFFERS = 3 };

typedef struct Detail Detail;

/* `code` holds all shaders, and stays where it is. The renderer `gpu` makes the kernels, now or soon. NULL when the card refuses; SDL knows why. */
Detail *detail_open(uint64_t gpu, SDL_GPUDevice *device, const char *code, size_t size);
/* Takes the memory for its lists. Before the first model. */
bool detail_use(Detail *d);
void detail_close(Detail *d);

/* The lists of a model: its corners as `detail_pack` has them, and the rest as in asset/detail.blood. `two_sided` has a number per part. */
typedef struct { const void *packed; const uint32_t *triangles, *clusters, *groups, *two_sided; size_t corners_n, triangles_n, clusters_n, groups_n, parts_n; } DetailLists;
/* Bytes of a corner: first all places, then all the rest. */
enum { DETAIL_CORNER = 28 };
/* On any thread. `refs`: which corners of `v`, twelve numbers each. */
void detail_pack(const float *v, const uint32_t *refs, size_t n, void *out);
/* Copies a model to the graphics card. `first_group`: where its groups are. Answers an id for `render_detail_free`, or 0. */
uint32_t detail_send(uint64_t gpu, const DetailLists *l, uint32_t *first_group);

/* What the plan asks for one view: its jobs, how many (four numbers each: item, first group, list, view and more) and its 36 numbers. */
uint32_t detail_asked(const Detail *d, uint32_t view, const uint32_t **jobs, const float **numbers);
/* That view is not drawn this time, so nothing is looked for. Only before `detail_cull`. */
void detail_leave(Detail *d, uint32_t view);

/* Before anything is drawn: finds the clusters for the camera and for all shadows. `instances` is the buffer the vertex
   shaders read too. `clip` is the camera's matrix, `w` and `h` the pixels of the picture. `hide`: there will be a `detail_again`. */
bool detail_cull(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *instances, const float *clip, uint32_t w, uint32_t h, bool hide);
/* After the first depth pass, when `detail_waits`: finds what the last picture hid wrongly. `depth` has one sample, 0 is near.
   Then the depth pass goes on, with `second` in `detail_draw`. */
bool detail_again(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *instances, SDL_GPUTexture *depth, SDL_GPUSampler *any);
bool detail_waits(const Detail *d);
/* After all depth passes: chooses again, by the depth that this picture has now. Then what `detail_draw` draws with `all` does not depend on
   the picture before. That matters when the same scene is drawn a few times, moved by a part of a pixel, and has to look the same each time. */
bool detail_afresh(Detail *d, SDL_GPUCommandBuffer *c, SDL_GPUBuffer *instances, SDL_GPUTexture *depth, SDL_GPUSampler *any);

/* In a render pass. Which clusters: those of the first depth pass, of the second, or all of them (every other pass). */
typedef enum { DETAIL_FIRST, DETAIL_SECOND, DETAIL_ALL } DetailTurn;
void detail_bind(Detail *d, SDL_GPURenderPass *r);
void detail_draw(Detail *d, SDL_GPURenderPass *r, uint32_t bin, DetailTurn turn);

/* Copies the counters back, in the same commands. */
void detail_count(Detail *d, SDL_GPUCommandBuffer *c);
/* Once those commands are done: true when a list was too short, so that something is missing. They are longer now: draw again. */
bool detail_short(Detail *d);

/* gpu.c has these. The first keeps the reason for `render_problem` and answers 0. The second: the part of a renderer that is for heavy models, made with its pipelines when it is first asked for. */
uint32_t render_refuse(const char *what);
/* What the processor sends for a picture goes together and ahead of it, see gpu.c. */
SDL_GPUCopyPass *render_sends(SDL_GPUCommandBuffer *c);
void render_sent(SDL_GPUCopyPass *p);
/* Makes a kernel, or has it made on another thread, see ready.c. Then `to` is filled before the first picture. */
bool render_kernel(uint64_t gpu, SDL_GPUComputePipeline **to, const SDL_GPUComputePipelineCreateInfo *how);
Detail **render_detail_of(uint64_t handle);
