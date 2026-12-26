/* The tree in which rays find a model takes up to 0.15 s for a large one, much longer than a picture may. So it is made on a thread of its own; until it is there, rays pass through the model. */
#ifndef BLOOD_BESIDE_H
#define BLOOD_BESIDE_H
#include "trace.h"

typedef struct Beside Beside;
/* As tree_of_mesh, from copies of the first two lists. It takes `looks`, made with SDL_malloc. NULL when that was not possible, and then `looks` stays with the caller. */
Beside *beside_begin(const float *vertices, uint32_t vertices_n, const uint32_t *indices, uint32_t indices_n, uint32_t *looks, uint32_t most);
bool beside_done(Beside *b);
/* Waits for it, frees everything else and gives the tree. False when there was no memory for it. */
bool beside_end(Beside *b, Tree *out);
#endif
