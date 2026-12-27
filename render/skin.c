/* Figures with bones. Part of gpu.c, which includes it after bent.c.

   A skin is what many figures share: the corners as they are before a bone moves them, and what each of them hangs on. A figure is a mesh that bends
   (bent.c), whose corners the graphics card works out by itself. For each picture it only gets the bones of those that moved, 48 bytes a bone.

   The corners of all figures lie one after the other in one buffer, `Mesh.base` says where, so a crowd is bound once and moved in one call for each skin. */

typedef struct { uint32_t first, count, pad[2]; } SkinJobs;  /* as in skin.metal: which of the figures one call moves */
enum { SKIN_GROUPS = 60000 };                               /* of 64 corners that one call may have */

static Skin *skin_at(Gpu *g, uint32_t id) { Skin *s = list_at(&g->skins, id); return s && s->base ? s : NULL; }

static void skin_free(Gpu *g, Skin *s) {
    if (s->base) SDL_ReleaseGPUBuffer(g->device, s->base);
    if (s->holds) SDL_ReleaseGPUBuffer(g->device, s->holds);
    if (s->indices) SDL_ReleaseGPUBuffer(g->device, s->indices);
    SDL_zerop(s);
}

/* `on` and `by` as in bone/figure.blood: four holds a corner, a byte each, and how much each one counts. */
uint32_t render_skin(uint64_t handle, const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *on, size_t onn, const uint32_t *by, size_t byn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    const size_t count = vn / 12;
    if (!vn || !in || vn % 12 || in % 3 || onn != count || byn != count || vn > (1u << 24) || in > (1u << 24)) { fail("a figure needs its holds for every corner"); return 0; }
    for (size_t k = 0; k < in; k++) if (ix[k] >= count) { fail("an index points past the vertices"); return 0; }
    g->skins.size = sizeof(Skin);
    const uint32_t a = (uint32_t)vn * 4, b = (uint32_t)count * 8, c = (uint32_t)in * 4;
    Skin s = { buffer(g, a, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ), buffer(g, b, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ), buffer(g, c, SDL_GPU_BUFFERUSAGE_INDEX | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ), (uint32_t)count, (uint32_t)in };
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(g->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = a + b + c });
    char *at = t && s.base && s.holds && s.indices ? SDL_MapGPUTransferBuffer(g->device, t, false) : NULL;
    uint32_t id = 0;
    if (at) {
        memcpy(at, v, a);
        uint32_t *h = (uint32_t *)(at + a);
        for (size_t k = 0; k < count; k++) { h[k * 2] = on[k]; h[k * 2 + 1] = by[k]; }
        memcpy(at + a + b, ix, c);
        SDL_UnmapGPUTransferBuffer(g->device, t);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g->device);
        SDL_GPUCopyPass *p = cb ? SDL_BeginGPUCopyPass(cb) : NULL;
        if (p) {
            SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, 0 }, &(SDL_GPUBufferRegion){ s.base, 0, a }, false);
            SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, a }, &(SDL_GPUBufferRegion){ s.holds, 0, b }, false);
            SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, a + b }, &(SDL_GPUBufferRegion){ s.indices, 0, c }, false);
            SDL_EndGPUCopyPass(p);
        }
        if (cb && submit(cb) && p) id = list_add(&g->skins, &s);
    }
    if (t) SDL_ReleaseGPUTransferBuffer(g->device, t);
    if (!id) { skin_free(g, &s); fail("no memory for a figure"); }
    return id;
}

/* Only when no mesh has it any more. */
void render_skin_free(uint64_t handle, uint32_t id) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    Skin *s = skin_at(g, id);
    if (s) skin_free(g, s);
}

/* Makes a figure out of a skin, or with `id` moves that one. `rows`: for each hold the upper three rows of its matrix into the world. */
uint32_t render_pose(uint64_t handle, uint32_t id, uint32_t skin, const float *rows, size_t rn) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    problem[0] = 0;
    const Skin *s = skin_at(g, skin);
    if (!s || !rn || rn % 12 || rn > 256 * 12) return fail("a figure without a skin");
    Mesh made = { 0 }, *m = id ? mesh_at(g, id) : &made;
    if (!m || (id && (!m->bent || !m->bent->skin))) return fail("the mesh has no bones");
    if (!id && !(m->bent = SDL_calloc(1, sizeof(Bent)))) return fail("memory");
    Bent *b = m->bent;
    if (b->skin != skin) {
        if (!b->rows) { b->rows = SDL_malloc(256 * 48); b->rows_was = SDL_malloc(256 * 48); }
        if (!b->rows || !b->rows_was) {
            m->index_count = 0;
            if (!id) bent_free(g, b);
            return fail("no memory for a figure");
        }
        b->skin = skin; b->was_look = b->look = 0;
        m->vertices = s->base;                               /* until `skin_lay` has a place for it */
        m->indices = s->indices; m->vertex_count = s->count; m->index_count = s->corners;
        b->reach = s->count; b->last_index = b->seen_n = s->corners; b->seen = 0; b->moved = b->place = 0;
        g->bodies_new = true;
    }
    const uint64_t look = mix(1, rows, rn * 4) | 1;
    if (look != b->look) { memcpy(b->rows, rows, rn * 4); b->holds = (uint32_t)(rn / 12); b->look = look; b->fresh = true; }
    if (!id && !(id = list_add(&g->meshes, &made))) { bent_free(g, b); return fail("memory"); }
    return id;
}

/* What the views of the next picture need, five numbers for each figure and view: its mesh, how many corners, the first index and how many, and 1 for the camera. Who is not
   in it is not seen. */
void render_reach(uint64_t handle, const uint32_t *all, size_t n) {
    Gpu *g = (Gpu *)(uintptr_t)handle;
    for (uint32_t k = 1; k <= g->meshes.count; k++) { Mesh *m = mesh_at(g, k); if (m && m->bent && m->bent->skin) m->bent->reach = m->bent->last_index = m->bent->seen_n = 0; }
    for (size_t k = 0; k + 4 < n; k += 5) {
        Mesh *m = mesh_at(g, all[k]);
        if (!m || !m->bent || !m->bent->skin) continue;
        Bent *b = m->bent;
        b->reach = SDL_max(b->reach, SDL_min(all[k + 1], m->vertex_count));
        b->last_index = SDL_max(b->last_index, SDL_min(all[k + 2] + all[k + 3], m->index_count));
        if (all[k + 4] && (uint64_t)all[k + 2] + all[k + 3] <= m->index_count) { b->seen = all[k + 2]; b->seen_n = all[k + 3]; }
        if (b->reach > b->place) g->bodies_new = true;
        if (b->reach > b->moved) b->fresh = true;
    }
}

static uint32_t bent_indices(const Bent *b, uint32_t all) { return b->skin ? b->last_index : all; }

static bool is_figure(const Mesh *m) { return m && m->bent && m->bent->skin && m->index_count; }

/* A place in the one buffer for every figure that is seen, when somebody came or needs more corners. All of them are moved anew then, which in a crowd they are anyway. */
static bool skin_lay(Gpu *g) {
    if (!g->bodies_new) return true;
    uint32_t all = 0;
    for (uint32_t k = 1; k <= g->meshes.count; k++) { Mesh *m = mesh_at(g, k); if (is_figure(m)) { m->base = all; all += m->bent->place = m->bent->reach; m->bent->fresh = true; } }
    if (all > g->bodies_room) {
        if (g->bodies) SDL_ReleaseGPUBuffer(g->device, g->bodies);
        if (g->bodies_were) SDL_ReleaseGPUBuffer(g->device, g->bodies_were);
        g->bodies_room = all + all / 4;
        g->bodies = buffer(g, g->bodies_room * 48, SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE);
        g->bodies_were = buffer(g, g->bodies_room * 12, SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE);
        if (!g->bodies || !g->bodies_were) { g->bodies_room = 0; return fail("no memory for figures"); }
    }
    if (all) for (uint32_t k = 1; k <= g->meshes.count; k++) { Mesh *m = mesh_at(g, k); if (is_figure(m)) m->vertices = g->bodies; }
    g->bodies_new = false;
    return true;
}

/* Lets the graphics card move those that are new, before the first pass of a picture that may show them. */
static bool skin_send(Frame *f) {
    Gpu *g = f->g;
    const bool window = g->o == &g->own[1];
    if (!skin_lay(g)) return false;
    uint32_t need = 0, many = 0;
    for (uint32_t k = 1; k <= g->meshes.count; k++) {
        const Mesh *m = mesh_at(g, k);
        if (!is_figure(m)) continue;
        Bent *b = m->bent;
        const bool moved = b->moves;
        if (!b->reach) {                                     /* nobody sees it, but the next picture may, and wants to know where it was */
            if (window && b->look) { memcpy(b->rows_was, b->rows, b->holds * 48); b->was_look = b->look; b->moves = true; }
            b->due = false; b->fresh = true;
            continue;
        }
        if (window) b->moves = b->was_look && b->was_look != b->look;
        /* Once more after it stopped: then it is where it was. */
        b->due = b->fresh || (window && (b->moves || moved));
        if (b->due) { need += b->holds * 96 + 32; many++; }
    }
    if (!need) return true;
    if (!g->skinning && !(g->skinning = computer(g, "cs_skin", 3, 0, 2, 0, 64, 1, 1))) return false;
    if (need > g->rows_room) {
        if (g->rows) SDL_ReleaseGPUBuffer(g->device, g->rows);
        g->rows_room = need + need / 2 + 48 * 256;
        g->rows = buffer(g, g->rows_room, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ);
        if (!g->rows) { g->rows_room = 0; return fail("memory for bones"); }
    }
    if (many > g->due_room) {
        SDL_free(g->due);
        g->due_room = many + many / 2 + 16;
        g->due = SDL_malloc(g->due_room * 4);
        if (!g->due) { g->due_room = 0; return fail("memory for bones"); }
    }
    if (!transfer(g, &g->rows_up, &g->rows_up_size, need, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)) return false;
    /* Those with the same skin behind each other. */
    many = 0;
    for (uint32_t k = 1; k <= g->meshes.count; k++) { const Mesh *m = mesh_at(g, k); if (is_figure(m) && m->bent->due) g->due[many++] = k; }
    for (uint32_t from = 0; from < many;) {
        const uint32_t skin = mesh_at(g, g->due[from])->bent->skin;
        uint32_t to = from + 1;
        while (to < many && mesh_at(g, g->due[to])->bent->skin == skin) to++;
        for (uint32_t k = to; k < many; k++) if (mesh_at(g, g->due[k])->bent->skin == skin) { const uint32_t other = g->due[to]; g->due[to++] = g->due[k]; g->due[k] = other; }
        from = to;
    }
    char *at = SDL_MapGPUTransferBuffer(g->device, g->rows_up, true);
    if (!at) return fail("transfer memory");
    /* First two times four numbers for each figure, then their bones. */
    uint32_t off = many * 32, groups = 0, last = 0;
    for (uint32_t k = 0; k < many; k++) {
        const Mesh *m = mesh_at(g, g->due[k]);
        Bent *b = m->bent;
        const uint32_t mine = (b->reach + 63) / 64;
        b->opens = k == 0 || b->skin != last || groups + mine > SKIN_GROUPS;
        if (b->opens) groups = 0;
        const uint32_t job[8] = { groups, m->base, off / 16, off / 16 + b->holds * 3, b->reach, 0, 0, 0 };
        b->moved = b->reach;
        if (clock_draws) fprintf(stderr, "bones\tmesh %u\t%u of %u corners, seen %u\n", g->due[k], b->reach, m->vertex_count, b->seen_n / 3);
        memcpy(at + k * 32, job, 32);
        memcpy(at + off, b->rows, b->holds * 48);
        memcpy(at + off + b->holds * 48, window && b->moves ? b->rows_was : b->rows, b->holds * 48);
        off += b->holds * 96;
        groups += mine;
        last = b->skin;
        b->fresh = false;
        if (window) { memcpy(b->rows_was, b->rows, b->holds * 48); b->was_look = b->look; }
    }
    SDL_UnmapGPUTransferBuffer(g->device, g->rows_up);
    SDL_GPUCopyPass *p = render_sends(f->c);
    if (!p) return fail("pass");
    SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ g->rows_up, 0 }, &(SDL_GPUBufferRegion){ g->rows, 0, need }, false);
    render_sent(p);
    /* Never other buffers in their place: who is not due keeps what is in there. */
    SDL_GPUComputePass *c = SDL_BeginGPUComputePass(f->c, NULL, 0, (SDL_GPUStorageBufferReadWriteBinding[2]){ { .buffer = g->bodies }, { .buffer = g->bodies_were } }, 2);
    if (!c) return fail("pass");
    SDL_BindGPUComputePipeline(c, g->skinning);
    for (uint32_t from = 0; from < many;) {
        const Skin *s = skin_at(g, mesh_at(g, g->due[from])->bent->skin);
        uint32_t to = from, all = 0;
        do { all += (mesh_at(g, g->due[to])->bent->reach + 63) / 64; to++; } while (to < many && !mesh_at(g, g->due[to])->bent->opens);
        if (s) {
            const SkinJobs j = { from, to - from, { 0, 0 } };
            SDL_PushGPUComputeUniformData(f->c, 0, &j, sizeof j);
            SDL_BindGPUComputeStorageBuffers(c, 0, (SDL_GPUBuffer *[3]){ s->base, s->holds, g->rows }, 3);
            SDL_DispatchGPUCompute(c, all, 1, 1);
        }
        from = to;
    }
    SDL_EndGPUComputePass(c);
    return true;
}

static void skin_close(Gpu *g) {
    for (uint32_t k = 1; k <= g->skins.count; k++) { Skin *s = skin_at(g, k); if (s) skin_free(g, s); }
    SDL_free(g->skins.at);
    if (g->bodies) SDL_ReleaseGPUBuffer(g->device, g->bodies);
    if (g->bodies_were) SDL_ReleaseGPUBuffer(g->device, g->bodies_were);
    SDL_free(g->due);
    if (g->rows) SDL_ReleaseGPUBuffer(g->device, g->rows);
    if (g->rows_up) SDL_ReleaseGPUTransferBuffer(g->device, g->rows_up);
    if (g->skinning) SDL_ReleaseGPUComputePipeline(g->device, g->skinning);
}
