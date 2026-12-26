/* Trees for rays that are made beside the picture. Plain work on numbers, no graphics calls. */
#include "beside.h"
#include <SDL3/SDL.h>

struct Beside { SDL_Thread *thread; SDL_AtomicInt done; float *vertices; uint32_t *indices, *looks; uint32_t vertices_n, indices_n, most; bool ok; Tree tree; };

static int SDLCALL makes(void *of) {
    Beside *b = of;
    b->ok = tree_of_mesh(&b->tree, b->vertices, b->vertices_n, b->indices, b->indices_n, b->looks, b->most);
    SDL_SetAtomicInt(&b->done, 1);
    return 0;
}

static void drop(Beside *b) { SDL_free(b->vertices); SDL_free(b->indices); SDL_free(b->looks); SDL_free(b); }

Beside *beside_begin(const float *vertices, uint32_t vertices_n, const uint32_t *indices, uint32_t indices_n, uint32_t *looks, uint32_t most) {
    Beside *b = SDL_calloc(1, sizeof *b);
    if (!b) return NULL;
    const size_t bytes = (size_t)vertices_n * 48, corners = (size_t)indices_n * 4;
    *b = (Beside){ .vertices = SDL_malloc(bytes + 4), .indices = SDL_malloc(corners + 4), .vertices_n = vertices_n, .indices_n = indices_n, .most = most };
    if (b->vertices && b->indices) {
        SDL_memcpy(b->vertices, vertices, bytes); SDL_memcpy(b->indices, indices, corners);
        b->looks = looks;
        if ((b->thread = SDL_CreateThread(makes, "rays", b))) return b;
        b->looks = NULL;                                     /* still the caller's */
    }
    drop(b);
    return NULL;
}

bool beside_done(Beside *b) { return SDL_GetAtomicInt(&b->done) != 0; }

bool beside_end(Beside *b, Tree *out) {
    SDL_WaitThread(b->thread, NULL);
    const bool ok = b->ok;
    if (ok) *out = b->tree;
    drop(b);
    return ok;
}
