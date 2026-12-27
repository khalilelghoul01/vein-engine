/* Meshes whose corners are somewhere else in every picture: cloth, ropes, jelly. Part of gpu.c, which includes it.

   `render_bend` only takes the numbers. They go to the graphics card with the next picture that needs them, into buffers that SDL changes for
   others while they are still in use, so nobody waits. For the window's pictures, which follow each other, the places in the one before go
   along, see `bent_moves`. */

typedef struct Bent {
    float *now, *was;                                        /* as last given, twelve numbers a corner; and the places in the window's last picture, three */
    uint32_t *corners;
    uint32_t room, corners_room;                             /* corners and indices that there is memory for, here and on the graphics card */
    SDL_GPUBuffer *before;                                   /* `was`, for the present picture */
    uint64_t look, was_look;                                 /* the places as a number, now and in the window's last picture; 0: it was not in there */
    bool fresh, torn, moves;                                 /* `now` or `corners` still have to be sent; it is not where it was in the last picture */
    /* A figure has a skin instead of corners of its own, see skin.c. Its bones now and in the window's last picture, twelve numbers each. */
    uint32_t skin, holds; float *rows, *rows_was; bool due, opens;
    /* How many of its corners the views of this picture need, from the first one, and up to which index: 0 when nobody sees it. Which indices the camera sees. How many
       corners were moved last, and how many there is a place for. */
    uint32_t reach, last_index, seen, seen_n, moved, place;
} Bent;

static void bent_free(Gpu *g, Bent *b) {
    if (!b) return;
    if (b->before) SDL_ReleaseGPUBuffer(g->device, b->before);
    SDL_free(b->now); SDL_free(b->was); SDL_free(b->corners); SDL_free(b->rows); SDL_free(b->rows_was); SDL_free(b);
}

static bool bent_borrows(const Bent *b) { return b && b->skin; }

static bool bent_room(Gpu *g, Mesh *m, uint32_t count, uint32_t corners) {
    Bent *b = m->bent;
    if (count > b->room) {
        const uint32_t room = b->room ? count + count / 4 : count;
        SDL_free(b->now); SDL_free(b->was);
        if (m->vertices) SDL_ReleaseGPUBuffer(g->device, m->vertices);
        if (b->before) SDL_ReleaseGPUBuffer(g->device, b->before);
        b->now = SDL_malloc((size_t)room * 48); b->was = SDL_malloc((size_t)room * 12);
        m->vertices = buffer(g, room * 48, SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ); b->before = buffer(g, room * 12, SDL_GPU_BUFFERUSAGE_VERTEX);
        b->room = b->now && b->was && m->vertices && b->before ? room : 0;
        if (!b->room) return false;
    }
    if (corners > b->corners_room) {
        const uint32_t room = b->corners_room ? corners + corners / 4 : corners;
        SDL_free(b->corners);
        if (m->indices) SDL_ReleaseGPUBuffer(g->device, m->indices);
        b->corners = SDL_malloc((size_t)room * 4);
        m->indices = buffer(g, room * 4, SDL_GPU_BUFFERUSAGE_INDEX | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ);
        b->corners_room = b->corners && m->indices ? room : 0;
        if (!b->corners_room) return false;
    }
    return true;
}

/* Makes a mesh that bends, or with `id` moves the corners of that one. `box`: the corners of the box around it. */
uint32_t render_bend(uint64_t handle, uint32_t id, const float *v, size_t vn, const uint32_t *ix, size_t in, float *box, size_t boxn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    if (vn == 0 || in == 0 || vn % 12 || in % 3 || boxn != 6 || vn > (1u << 24) || in > (1u << 24)) return fail("a mesh needs 12 numbers per vertex and 3 indices per triangle");
    const uint32_t count = (uint32_t)(vn / 12), corners = (uint32_t)in;
    Mesh made = { 0 }, *m = id ? mesh_at(g, id) : &made;
    if (!m || (id && !m->bent)) return fail("the mesh does not bend");
    if (!id && !(m->bent = SDL_calloc(1, sizeof(Bent)))) return fail("memory");
    Bent *b = m->bent;

    uint64_t look = mix(1, &count, 4);
    for (int k = 0; k < 3; k++) { box[k] = 1e30f; box[k + 3] = -1e30f; }
    for (uint32_t c = 0; c < count; c++) {
        const float *p = v + (size_t)c * 12;
        look = mix(look, p, 12);
        for (int k = 0; k < 3; k++) { if (p[k] < box[k]) box[k] = p[k]; if (p[k] > box[k + 3]) box[k + 3] = p[k]; }
    }
    look |= 1;                                               /* 0 is none */
    const bool torn = corners != m->index_count || !b->corners || memcmp(b->corners, ix, in * 4);
    if (torn) for (size_t k = 0; k < in; k++) if (ix[k] >= count) { if (!id) SDL_free(b); return fail("an index points past the vertices"); }
    if (count != m->vertex_count) b->was_look = 0;           /* new corners were nowhere before */
    if (!bent_room(g, m, count, corners)) {
        /* Nothing of it is left to draw, and `render_free` still finds it. */
        if (!id) { if (m->vertices) SDL_ReleaseGPUBuffer(g->device, m->vertices); if (m->indices) SDL_ReleaseGPUBuffer(g->device, m->indices); bent_free(g, b); }
        else m->vertex_count = m->index_count = 0;
        return fail("no memory for what bends");
    }
    m->vertex_count = count; m->index_count = corners;
    if (torn) { memcpy(b->corners, ix, in * 4); b->torn = true; }
    if (torn || look != b->look) { memcpy(b->now, v, vn * 4); b->fresh = true; b->look = torn ? mix(look, &corners, 4) | 1 : look; }
    if (!id && !(id = list_add(&g->meshes, &made))) { SDL_ReleaseGPUBuffer(g->device, made.vertices); SDL_ReleaseGPUBuffer(g->device, made.indices); bent_free(g, b); return fail("memory"); }
    return id;
}

/* All of them as one number, which changes when one moves. */
static uint64_t bent_number(Gpu *g) {
    uint64_t h = 0;
    for (uint32_t k = 1; k <= g->meshes.count; k++) { const Mesh *m = mesh_at(g, k); if (m && m->bent) h = mix(h ? h : 1, &m->bent->look, 8); }
    return h;
}

/* The window's next picture shows it as it is now. */
static void bent_shown(const Mesh *m) {
    Bent *b = m->bent;
    if (b->was_look == b->look) return;
    for (uint32_t c = 0; c < m->vertex_count; c++) memcpy(b->was + (size_t)c * 3, b->now + (size_t)c * 12, 12);
    b->was_look = b->look;
}

/* Sends what is new, before the first pass of a picture that may show it. */
static bool bent_send(Frame *f) {
    Gpu *g = f->g;
    const bool window = g->o == &g->own[1];
    uint64_t need = 0;
    for (uint32_t k = 1; k <= g->meshes.count; k++) {
        const Mesh *m = mesh_at(g, k);
        if (!m || !m->bent || m->bent->skin || !m->index_count) continue;
        Bent *b = m->bent;
        if (window) b->moves = b->was_look && b->was_look != b->look;
        const uint64_t mine = (b->fresh ? (uint64_t)m->vertex_count * 48 : 0) + (b->torn ? (uint64_t)m->index_count * 4 : 0) + (window && b->moves ? (uint64_t)m->vertex_count * 12 : 0);
        if (!mine && window) bent_shown(m);                  /* another view had it sent already */
        need += mine;
    }
    if (!need) return true;
    if (!transfer(g, &g->bending, &g->bending_size, need, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return false;
    char *at = SDL_MapGPUTransferBuffer(g->device, g->bending, true);
    if (!at) return fail("transfer memory");
    SDL_GPUCopyPass *p = NULL;
    for (int turn = 0; turn < 2; turn++) {                   /* all into the shared memory, and then all from there */
        uint32_t off = 0;
        if (turn) { SDL_UnmapGPUTransferBuffer(g->device, g->bending); p = render_sends(f->c); }
        for (uint32_t k = 1; k <= g->meshes.count; k++) {
            const Mesh *m = mesh_at(g, k);
            if (!m || !m->bent || m->bent->skin || !m->index_count) continue;
            Bent *b = m->bent;
            const struct { bool wanted; const void *data; uint32_t size; SDL_GPUBuffer *to; } all[3] = { { window && b->moves, b->was, m->vertex_count * 12, b->before },
                { b->fresh, b->now, m->vertex_count * 48, m->vertices }, { b->torn, b->corners, m->index_count * 4, m->indices } };
            for (int i = 0; i < 3; i++) if (all[i].wanted) {
                if (!turn) memcpy(at + off, all[i].data, all[i].size);
                else SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ g->bending, off }, &(SDL_GPUBufferRegion){ all[i].to, 0, all[i].size }, false);
                off += all[i].size;
            }
            if (!turn) continue;
            b->fresh = b->torn = false;
            if (window) bent_shown(m);
        }
    }
    render_sent(p);
    return true;
}

/* After a picture that could not be finished: nobody knows what the graphics card has. */
static void bent_forget(Gpu *g) {
    for (uint32_t k = 1; k <= g->meshes.count; k++) { const Mesh *m = mesh_at(g, k); if (m && m->bent) { m->bent->fresh = m->bent->torn = true; m->bent->was_look = 0; } }
}

static void bent_close(Gpu *g) {
    if (g->bending) SDL_ReleaseGPUTransferBuffer(g->device, g->bending);
    if (g->bent) SDL_ReleaseGPUGraphicsPipeline(g->device, g->bent);
}

static bool bent_open(Gpu *g) {
    if (g->bent) return true;
    SDL_GPUShader *vs = shader(g, "vs_bent", SDL_GPU_SHADERSTAGE_VERTEX, 2, 0, 0), *fs = shader(g, "fs_bent", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 0, 1);
    if (vs && fs) g->bent = SDL_CreateGPUGraphicsPipeline(g->device, &(SDL_GPUGraphicsPipelineCreateInfo){ .vertex_shader = vs, .fragment_shader = fs,
        .vertex_input_state = { (SDL_GPUVertexBufferDescription[2]){ { .slot = 0, .pitch = 48 }, { .slot = 1, .pitch = 12 } }, 2,
            (SDL_GPUVertexAttribute[2]){ { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0 }, { 1, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0 } }, 2 },
        .rasterizer_state = { .enable_depth_clip = true }, .target_info = { .color_target_descriptions = &(SDL_GPUColorTargetDescription){ .format = HDR }, .num_color_targets = 1 } });
    if (vs) SDL_ReleaseGPUShader(g->device, vs);
    if (fs) SDL_ReleaseGPUShader(g->device, fs);
    return g->bent || fail("things that bend");
}

/* Draws those that moved into `move`, over what `movement` found there for things that keep their form. */
static bool bent_moves(Frame *f, const Settle *k, uint32_t iw, uint32_t ih) {
    Gpu *g = f->g;
    const Targets *t = &g->o->t;
    SDL_GPURenderPass *r = NULL;
    SDL_GPUBuffer *bound = NULL, *corners = NULL;
    for (uint32_t n = 1; n <= g->meshes.count; n++) {
        const Mesh *m = mesh_at(g, n);
        if (!m || !m->bent || !m->bent->moves || !m->index_count || (m->bent->skin && !m->bent->seen_n)) continue;
        if (!r) {
            if (!bent_open(g)) return false;
            push(f, f->globals);
            SDL_PushGPUVertexUniformData(f->c, 1, k, sizeof *k);
            SDL_PushGPUFragmentUniformData(f->c, 1, k, sizeof *k);
            SDL_GPUColorTargetInfo to = colour(t->move, NULL);
            to.load_op = SDL_GPU_LOADOP_LOAD; to.cycle = false;
            r = SDL_BeginGPURenderPass(f->c, &to, 1, NULL);
            if (!r) return fail("pass");
            view(r, 0, 0, iw, ih);
            SDL_BindGPUGraphicsPipeline(r, g->bent);
            SDL_BindGPUFragmentSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ in_front(g), g->clamp }, 1);
        }
        if (m->vertices != bound) SDL_BindGPUVertexBuffers(r, 0, (SDL_GPUBufferBinding[2]){ { m->vertices, 0 }, { m->bent->skin ? g->bodies_were : m->bent->before, 0 } }, 2);
        if (m->indices != corners) SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ m->indices, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        bound = m->vertices; corners = m->indices;
        SDL_DrawGPUIndexedPrimitives(r, m->bent->skin ? m->bent->seen_n : m->index_count, 1, m->bent->skin ? m->bent->seen : 0, (int32_t)m->base, 0);
    }
    if (r) SDL_EndGPURenderPass(r);
    return true;
}
