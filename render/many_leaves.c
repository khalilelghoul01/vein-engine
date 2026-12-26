/* The leaves and twigs of plants: lists of small shapes that the graphics card thins out, see many_leaves.metal. */
#include "many_own.h"
#include <math.h>
#include <string.h>

void many_crown_free(Many *m, Crown *k) {
    SDL_GPUBuffer *b[] = { k->leaves, k->shapes, k->pattern };
    for (int i = 0; i < 3; i++) if (b[i]) SDL_ReleaseGPUBuffer(m->device, b[i]);
    *k = (Crown){ 0 };
}

/* A plant that comes in slices. `words`: how many of them each of its lists has: places, looks, indices, leaves, points and the pattern, as asset/packed.blood makes them. `shapes`: how many
   indices a batch of each of the 8 shapes has. Nobody may draw it before all of it was sent. Room for `members` things in one picture as in render_many_put. Answers an id, or 0. */
uint32_t render_many_begin(uint64_t gpu, const uint32_t *words, size_t n, const uint32_t *shapes, size_t sn, uint32_t members) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m) return 0;
    uint64_t sum = 0;
    for (size_t k = 0; k < sn; k++) { if (shapes[k] % (3 * BATCH) || shapes[k] > POINTS * 3 * BATCH) return render_refuse("the leaves of the plant do not fit together"); sum += shapes[k]; }
    if (n != 6 || sn != LEAF_KINDS || !words[0] || words[0] % 3 || (uint64_t)words[1] * 3 != (uint64_t)words[0] * 4 || !words[2] || words[2] % 3 || words[3] % 8
        || (words[3] ? words[4] != LEAF_KINDS * POINTS * 5 || !sum || words[5] != sum : words[4] + words[5])) return render_refuse("the forms of the plant do not fit together");
    for (int i = 0; i < 6; i++) if (words[i] > 1u << 28) return render_refuse("the plant is too large");
    if (!many_make_room(m, members)) return render_refuse("memory for so many things");
    Model k = { .vertices = words[0] / 3, .index_count = words[2] };
    SDL_GPUBuffer **b[6] = { &k.places, &k.looks, &k.indices, &k.crown.leaves, &k.crown.shapes, &k.crown.pattern };
    bool ok = true;
    for (int i = 0; i < 6 && ok; i++) if (words[i]) ok = (*b[i] = SDL_CreateGPUBuffer(m->device, &(SDL_GPUBufferCreateInfo){ .usage = i % 3 == 2 ? SDL_GPU_BUFFERUSAGE_INDEX : MANY_SHOWN, .size = words[i] * 4 })) != NULL;
    if (words[3]) for (uint32_t i = 0, first = 0; i < LEAF_KINDS; first += shapes[i++]) { k.crown.first[i] = first; k.crown.count[i] = shapes[i]; }
    if (ok && words[3]) for (bool taken = true; taken; ) {
        k.crown.slot++; taken = false;
        for (uint32_t i = 0; i < m->models_n; i++) if (m->models[i].crown.slot == k.crown.slot) taken = true;
    }
    const uint32_t id = ok ? many_add(m, &k) : 0;
    if (!id) { many_model_free(m, &k); return render_refuse("memory for the plant"); }
    return id;
}

/* `n` words of list `what` of a plant, from word `at` on, in the order of render_many_begin. 6 are its cells. */
uint32_t render_many_send(uint64_t gpu, uint32_t id, uint32_t what, uint32_t from, const uint32_t *words, size_t n) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m || !id || id > m->models_n || !m->models[id - 1].places || what > 6) return 0;
    Model *k = &m->models[id - 1];
    if (!n) return 1;
    const uint32_t least = what == 2 ? k->vertices : what == 5 ? BATCH * POINTS : 0;
    if (least) for (size_t i = 0; i < n; i++) if (words[i] >= least) return render_refuse("a corner of the plant that is not there");
    if (what == 6 && (from || n != CROWN_CELLS * 8 || !k->crown.slot)) return render_refuse("the cells of the plant do not fit together");
    const uint32_t bytes = (uint32_t)n * 4;
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(m->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = bytes });
    void *to = t ? SDL_MapGPUTransferBuffer(m->device, t, false) : NULL;
    SDL_GPUCommandBuffer *c = NULL;
    if (to) { memcpy(to, words, bytes); SDL_UnmapGPUTransferBuffer(m->device, t); c = SDL_AcquireGPUCommandBuffer(m->device); }
    bool ok = c != NULL;
    if (c) {
        uint32_t first = from * 4;
        if (what == 6) {
            const bool grew = m->grew;
            ok = many_longer(m, c, CELLS, SDL_max(k->crown.slot, 32) * (uint64_t)bytes);
            m->grew = grew;
            first = (k->crown.slot - 1) * bytes;
        }
        SDL_GPUBuffer *b = (SDL_GPUBuffer *[7]){ k->places, k->looks, k->indices, k->crown.leaves, k->crown.shapes, k->crown.pattern, m->buffers[CELLS] }[what];
        ok = ok && b;
        if (ok) {
            SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
            SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, 0 }, &(SDL_GPUBufferRegion){ b, first, bytes }, false);
            SDL_EndGPUCopyPass(p);
        }
        ok = SDL_SubmitGPUCommandBuffer(c) && ok;
    }
    if (t) SDL_ReleaseGPUTransferBuffer(m->device, t);
    return ok || render_refuse("a part of the plant");
}

bool many_leaves_room(Many *m, uint32_t views) {
    /* A leaf is at least so many pixels large, and in a shadow so many of its points, twice as many in the coarser ones; a twig is that thick; from 90 pixels on a leaf has its finest shape.
       Two million triangles take the graphics card of an M4 about 4.5 ms, whatever is drawn with them, so leaves are not finer than one sees. */
    static float fine[4] = { 6, 5, 1.2f, 90 };
    static bool asked;
    if (!asked) { const char *s = SDL_getenv("RENDER_LEAVES"); if (s) SDL_sscanf(s, "%f,%f,%f,%f", fine, fine + 1, fine + 2, fine + 3); asked = true; }
    memcpy(m->all.fine, fine, sizeof fine);
    memcpy(m->all.leaves, (uint32_t[4]){ m->crowns_n ? m->most_crowns : 1, m->most_batches, m->crowns_n, m->crowns_n * views * LEAF_KINDS }, 16);
    if (!many_room_for(m, CROWNS, m->all.leaves[0] * 8ull)) return false;
    return !m->crowns_n || (many_room_for(m, BATCHES, m->most_batches * 16ull) && many_room_for(m, LEAVES, m->most_batches * 16ull));
}

void many_leaves_args(const Many *m, uint32_t *out) {
    memset(out, 0, m->all.leaves[3] * ARG * 4);
    for (uint32_t n = 0; n < m->all.leaves[3]; n++) {
        const Crown *k = &m->models[m->crowned[n / LEAF_KINDS % m->crowns_n] - 1].crown;
        /* The smallest leaves are sprays only in shadows, see asset/packed.blood. */
        const uint32_t shape = n % LEAF_KINDS, pattern = shape == 3 && n < m->crowns_n * LEAF_KINDS && k->count[7] ? 7 : shape;
        out[n * ARG] = k->count[pattern]; out[n * ARG + 2] = k->first[pattern];
    }
}

/* `first`: which crown of the picture, and which view in bits 8 and up. `what`: 0 leaves, 1 twigs. */
void many_leaves_draw(Many *m, SDL_GPURenderPass *r, uint32_t mesh, uint32_t first, uint32_t what) {
    const uint32_t crown = first & 255, list = ((first >> 8) * m->crowns_n + crown) * LEAF_KINDS + (what ? 4 : 0);
    if (crown >= m->crowns_n || !mesh || mesh > m->models_n || m->crowned[crown] != mesh || list + 4 > m->all.leaves[3]) return;
    const Crown *k = &m->models[mesh - 1].crown;
    SDL_BindGPUVertexStorageBuffers(r, MANY_SLOT, (SDL_GPUBuffer *[5]){ m->buffers[LEAVES], m->buffers[SEEN], m->buffers[SWARMS], k->leaves, k->shapes }, 5);
    if (!what) SDL_BindGPUFragmentStorageBuffers(r, 0, (SDL_GPUBuffer *[3]){ m->buffers[SEEN], m->buffers[SWARMS], k->leaves }, 3);
    SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ k->pattern, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    m->leafy = true;
    for (uint32_t i = 0; i < (what ? 3u : 4u); i++) if (k->count[(what ? 4 : 0) + i]) SDL_DrawGPUIndexedPrimitivesIndirect(r, m->buffers[LEAF_ARGS], (list + i) * ARG * 4, 1);
}
