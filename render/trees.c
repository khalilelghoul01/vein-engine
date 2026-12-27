/* What rays find: a tree for every model, all in two buffers, and the things of a scene with a tree over them. Part of gpu.c, which includes it.

   A model keeps its place in the buffers as long as it lives, and the place of one that went is used again. So a piece of land that somebody digs in costs
   one piece, not the whole land. */

static uint32_t stamp(Gpu *g, Mesh *m) { return m->stamp ? m->stamp : (m->stamp = ++g->stamps); }

/* Gives `size` places from `at` on back. Without memory for the list they are lost, which harms nobody. */
static void place_back(Places *p, uint32_t at, uint32_t size) {
    if (!size) return;
    uint32_t k = 0;
    while (k < p->gaps_n && p->gaps[k].at < at) k++;
    const bool before = k > 0 && p->gaps[k - 1].at + p->gaps[k - 1].size == at, after = k < p->gaps_n && at + size == p->gaps[k].at;
    if (before && after) {
        p->gaps[k - 1].size += size + p->gaps[k].size;
        memmove(p->gaps + k, p->gaps + k + 1, (--p->gaps_n - k) * sizeof *p->gaps);
    } else if (before) p->gaps[k - 1].size += size;
    else if (after) { p->gaps[k].at = at; p->gaps[k].size += size; }
    else {
        if (p->gaps_n == p->gaps_room) {
            Gap *more = SDL_realloc(p->gaps, (p->gaps_room * 2 + 16) * sizeof *more);
            if (!more) return;
            p->gaps = more; p->gaps_room = p->gaps_room * 2 + 16;
        }
        memmove(p->gaps + k + 1, p->gaps + k, (p->gaps_n++ - k) * sizeof *p->gaps);
        p->gaps[k] = (Gap){ at, size };
    }
    const Gap last = p->gaps[p->gaps_n - 1];
    if (last.at + last.size == p->end) { p->end = last.at; p->gaps_n--; }
}
/* The smallest gap that is large enough, or the end. */
static uint32_t place_for(Places *p, uint32_t size) {
    uint32_t best = UINT32_MAX;
    for (uint32_t k = 0; k < p->gaps_n; k++) if (p->gaps[k].size >= size && (best == UINT32_MAX || p->gaps[k].size < p->gaps[best].size)) best = k;
    if (best == UINT32_MAX) { p->end += size; return p->end - size; }
    Gap *q = &p->gaps[best];
    const uint32_t at = q->at;
    q->at += size; q->size -= size;
    if (!q->size) memmove(q, q + 1, (--p->gaps_n - best) * sizeof *q);
    return at;
}

/* The tree of a model goes, as the model does or gets another one. */
static void tree_goes(Gpu *g, Mesh *m) {
    if (m->placed) { place_back(&g->places[0], m->nodes, m->tree.nodes_n); place_back(&g->places[1], m->triangles, m->tree.triangles_n); }
    m->placed = m->sent = false;
    m->stamp = 0;
    tree_free(&m->tree);
    g->changed = true;
}

/* Sends the trees of models that are new. */
static bool trees(Gpu *g, SDL_GPUCommandBuffer *c) {
    if (!g->changed && g->nodes) return true;
    uint32_t sends[2] = { 0, 0 };
    for (uint32_t k = 1; k <= g->meshes.count; k++) {
        Mesh *m = mesh_at(g, k);
        if (!m || !m->tree.nodes || m->sent) continue;
        if (!m->placed) { m->nodes = place_for(&g->places[0], m->tree.nodes_n); m->triangles = place_for(&g->places[1], m->tree.triangles_n); m->placed = true; }
        sends[0] += m->tree.nodes_n; sends[1] += m->tree.triangles_n;
    }
    SDL_GPUBuffer **all[2] = { &g->nodes, &g->triangles };
    static const uint32_t unit[2] = { sizeof(TreeNode), sizeof(TreeTriangle) };
    SDL_GPUCopyPass *p = NULL;
    for (int k = 0; k < 2; k++) {
        const uint32_t room = g->places[k].room, need = g->places[k].end;
        if (*all[k] && room >= need) continue;
        if ((uint64_t)need * 3 / 2 * unit[k] > UINT32_MAX / 2) return fail("too many models for the light");
        const uint32_t more = need + need / 2 + 64;
        SDL_GPUBuffer *b = buffer(g, more * unit[k], SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
        if (!b) return fail("no memory for the light");
        if (*all[k]) {
            if (!p) p = SDL_BeginGPUCopyPass(c);
            SDL_CopyGPUBufferToBuffer(p, &(SDL_GPUBufferLocation){ *all[k], 0 }, &(SDL_GPUBufferLocation){ b, 0 }, room * unit[k], false);
            SDL_ReleaseGPUBuffer(g->device, *all[k]);        /* freed once the copy is done */
        }
        *all[k] = b; g->places[k].room = more;
    }
    if (p) SDL_EndGPUCopyPass(p);                            /* on its own, so that it is over before new trees are written into the same buffer */
    const uint32_t first = sends[0] * unit[0], rest = sends[1] * unit[1];
    if (first + rest) {
        SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(g->device, &(SDL_GPUTransferBufferCreateInfo){ .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = first + rest });
        char *at = t ? SDL_MapGPUTransferBuffer(g->device, t, false) : NULL;
        if (!at) { if (t) SDL_ReleaseGPUTransferBuffer(g->device, t); return fail("transfer memory"); }
        uint32_t off[2] = { 0, first };
        p = SDL_BeginGPUCopyPass(c);
        for (uint32_t k = 1; k <= g->meshes.count; k++) {
            Mesh *m = mesh_at(g, k);
            if (!m || !m->tree.nodes || m->sent) continue;
            const struct { const void *data; uint32_t at, n; } part[2] = { { m->tree.nodes, m->nodes, m->tree.nodes_n }, { m->tree.triangles, m->triangles, m->tree.triangles_n } };
            for (int i = 0; i < 2; i++) {
                const uint32_t size = part[i].n * unit[i];
                if (!size) continue;
                memcpy(at + off[i], part[i].data, size);
                SDL_UploadToGPUBuffer(p, &(SDL_GPUTransferBufferLocation){ t, off[i] }, &(SDL_GPUBufferRegion){ *all[i], part[i].at * unit[i], size }, false);
                off[i] += size;
            }
            m->sent = true;
        }
        SDL_EndGPUCopyPass(p);
        SDL_UnmapGPUTransferBuffer(g->device, t);
        SDL_ReleaseGPUTransferBuffer(g->device, t);          /* freed once the copy is done */
    }
    g->changed = false;
    g->version++;
    return true;
}
/* What was sent may never have arrived. */
static void trees_forget(Gpu *g) {
    for (uint32_t k = 1; k <= g->meshes.count; k++) { Mesh *m = mesh_at(g, k); if (m) m->sent = false; }
    g->changed = true;
}

static void widen(float *box, const float *by) { for (int k = 0; k < 3; k++) { box[k] = SDL_min(box[k], by[k]); box[k + 3] = SDL_max(box[k + 3], by[k + 3]); } }

/* What is in only one of two pictures came, went, moved or changed its look: `moved` is the box around all of that, as far as probes stand around it, and `anew` is set when hardly
   anything is as it was. Things have no names here, so each is known by how it looks. */
static void compare(Bounced *b, uint32_t made, bool models) {
    Thing *was = b->things, *now = b->things + b->room;
    const uint32_t before = b->solids_n, both = SDL_min(before, made);
    uint32_t stays = 0;
    for (uint32_t i = 0; i < before; i++) was[i].same = i < both && was[i].look == now[i].look;    /* mostly each has its old place in the list */
    for (uint32_t i = 0; i < made; i++) stays += now[i].same = i < both && was[i].same;
    if (stays < both) {
        const uint32_t mask = b->table_n - 1;
        memset(b->table, 0, b->table_n * 4);
        for (uint32_t i = 0; i < before; i++) if (!was[i].same) {
            uint32_t q = (uint32_t)(was[i].look >> 32) & mask;
            while (b->table[q]) q = (q + 1) & mask;
            b->table[q] = i + 1;
        }
        for (uint32_t i = 0; i < made; i++) if (!now[i].same) for (uint32_t q = (uint32_t)(now[i].look >> 32) & mask; b->table[q]; q = (q + 1) & mask) {
            if (was[b->table[q] - 1].look == now[i].look) { stays += !now[i].same; now[i].same = was[b->table[q] - 1].same = true; }
        }
    }
    float reach[6] = { -1e30f, -1e30f, -1e30f, 1e30f, 1e30f, 1e30f };
    if (b->field.field[0]) {
        static const float size[3] = { PROBES_X + 1, PROBES_Y + 1, PROBES_Z + 1 };
        const float *l = b->field.level[b->field.field[0] - 1];
        for (int k = 0; k < 3; k++) { reach[k] = l[k] - 2 * l[3]; reach[k + 3] = l[k] + size[k] * l[3]; }
    }
    for (int k = 0; k < 3; k++) { b->moved[k] = 1e30f; b->moved[k + 3] = -1e30f; }
    for (int n = 0; n < 2; n++) for (uint32_t i = 0; i < (n ? made : before); i++) {
        const Thing *t = n ? &now[i] : &was[i];
        bool near = !t->same;
        for (int k = 0; k < 3 && near; k++) near = t->box[k] < reach[k + 3] && t->box[k + 3] > reach[k];
        if (near) widen(b->moved, t->box);
    }
    const bool most = stays * 2 >= SDL_max(before, made);
    b->anew = !before || (models && !most);
    b->moves = !b->anew && (made == before || most);
    /* What came or went stays as it is then. The light around it has to get there in the pictures after this one. */
    if (b->moves && (models || made != before) && b->moved[0] <= b->moved[3]) {
        if (!b->kept_left) memcpy(b->kept, b->moved, sizeof b->kept); else widen(b->kept, b->moved);
        b->kept_left = 3 * 2 * PROBES;
    }
    memcpy(was, now, made * sizeof *now);
}

/* A part of a thing that glows, as something that lights its surroundings. Not one so large that a point says little about it: enough rays meet that by themselves. */
static void shine_add(Bounced *b, const Glowing *q, const float *light, const float *w, const float *inverse, float det, uint32_t solid) {
    if (b->shines_n == b->shines_room) {
        const uint32_t room = b->shines_room * 2 + 64;
        Shine *more = SDL_realloc(b->shines, room * sizeof *more);
        if (!more) return;
        b->shines = more;
        bool *marks = SDL_realloc(b->at_lamp, room);
        if (!marks) return;
        b->at_lamp = marks; b->shines_room = room;
    }
    Shine *s = &b->shines[b->shines_n];
    float n[3], size = 0, flat = 0, was = 0;
    for (int k = 0; k < 3; k++) {
        s->at[k] = w[k * 4 + 3]; s->half[k] = 0; n[k] = 0;
        for (int j = 0; j < 3; j++) {
            s->at[k] += w[k * 4 + j] * (q->low[j] + q->high[j]) / 2; s->half[k] += SDL_fabsf(w[k * 4 + j]) * (q->high[j] - q->low[j]) / 2;
            n[k] += inverse[j * 4 + k] * q->way[j] * det;
        }
        size += s->half[k] * s->half[k]; flat += n[k] * n[k]; was += q->way[k] * q->way[k];
    }
    if (size > 16) return;
    flat = SDL_sqrtf(flat); was = SDL_sqrtf(was);
    const float area = was > q->area * 0.3f ? flat * q->area / was : q->area * SDL_powf(det, 2 / 3.f);
    for (int k = 0; k < 3; k++) { s->light[k] = light[k]; s->way[k] = flat > 0 ? n[k] / flat : 0; }
    s->area = area / SDL_PI_F; s->flat = flat; s->round = SDL_max(area - flat, 0.0f) / 4; s->solid = solid;
    b->shines_n++;
}
/* How bright one is, seen from the camera: those that matter most there are asked one by one. */
static float shine_counts(const Shine *s, const float *eye) {
    float far = 400;
    for (int k = 0; k < 3; k++) far += (s->at[k] - eye[k]) * (s->at[k] - eye[k]);
    return (s->light[0] + s->light[1] * 2 + s->light[2]) * (s->flat * 0.6f + s->round) / far;
}
/* Whether the camera is so far from where they were chosen that others may count more. */
static bool shines_far(const Bounced *b, const float *eye) {
    float far = 0;
    for (int k = 0; k < 3; k++) far += (b->shown_from[k] - eye[k]) * (b->shown_from[k] - eye[k]);
    return b->shines_n > SHINES && far > 9;
}
/* Puts the lamps and those of the glowing things that matter most together in `lit_by`. What glows where a lamp is, is that lamp: its light is there already. Rays count
   the glow of all that are left. */
static void shines_choose(Bounced *b, const float *lights, uint32_t lights_n, const float *eye) {
    memcpy(b->lit_by, lights, (size_t)lights_n * 64);
    memcpy(b->shown_from, eye, 12);
    b->shown_n = 0;
    uint32_t free_n = 0;                                     /* how many are not a lamp */
    for (uint32_t i = 0; i < b->solids_n; i++) b->solids[i].flags &= ~4u;
    for (uint32_t i = 0; i < b->shines_n; i++) {
        const Shine *s = &b->shines[i];
        b->at_lamp[i] = false;
        const float size = SDL_sqrtf(s->half[0] * s->half[0] + s->half[1] * s->half[1] + s->half[2] * s->half[2]);
        for (uint32_t k = 0; k < lights_n; k++) {
            const float *l = lights + k * 16;
            if (l[7] < 0.5f || l[4] + l[5] + l[6] <= 0) continue;
            float far = 0;
            for (int a = 0; a < 3; a++) far += (s->at[a] - l[a]) * (s->at[a] - l[a]);
            const float reach = size + 0.15f + SDL_min(l[3] * 0.04f, 0.4f);
            if (size < 1.5f && far < reach * reach) { b->solids[s->solid].flags |= 4; b->at_lamp[i] = true; break; }
        }
        free_n += !b->at_lamp[i];
    }
    float least = -1;
    float *all = free_n > SHINES ? SDL_malloc(free_n * 4) : NULL;
    if (all) {                                               /* the SHINES-th greatest, without sorting the others */
        for (uint32_t i = 0, k = 0; i < b->shines_n; i++) if (!b->at_lamp[i]) all[k++] = shine_counts(&b->shines[i], eye);
        for (uint32_t low = 0, high = free_n - 1; low < high;) {
            const float middle = all[(low + high) / 2];
            uint32_t i = low, j = high;
            while (i <= j) {
                while (all[i] > middle) i++;
                while (all[j] < middle) j--;
                if (i <= j) { const float x = all[i]; all[i++] = all[j]; all[j] = x; if (!j) break; j--; }
            }
            if (SHINES - 1 <= j) high = j; else if (SHINES - 1 >= i) low = i; else break;
        }
        least = all[SHINES - 1];
        SDL_free(all);
    }
    for (uint32_t i = 0; i < b->shines_n && b->shown_n < SHINES; i++) {
        if (b->at_lamp[i] || shine_counts(&b->shines[i], eye) < least) continue;
        b->solids[b->shines[i].solid].flags |= 4;
        memcpy(b->lit_by + ((size_t)lights_n + b->shown_n++) * 16, &b->shines[i], sizeof(Shine));
    }
}

/* The air above a town is never black: what its lamps and windows throw at the ground goes up again, and haze and clouds send a part of it back, over streets that no lamp
   reaches too. Counted from what stands within 120 m, less the farther away, so that nothing jumps while one walks. A few lamps do not make such a sky, however bright they
   are: lanterns along a path leave the night above them blue. So it also counts how many there are, each by its share of all the light. */
static void lamplight(const Bounced *b, const float *lights, uint32_t lights_n, const float *eye, float *out) {
    const float reach = 120, back = 0.12f / (SDL_PI_F * reach * reach / 3);
    float sum = 0, squares = 0;
    out[0] = out[1] = out[2] = out[3] = 0;
    for (uint32_t i = 0; i < lights_n + b->shines_n; i++) {
        const float *l = lights + (size_t)i * 16;
        const Shine *s = i < lights_n ? NULL : &b->shines[i - lights_n];
        if (s && b->at_lamp[i - lights_n]) continue;         /* counted as that lamp */
        const float *at = s ? s->at : l, *light = s ? s->light : l + 4;
        if (!s && l[7] < 0.5f) continue;                     /* a sun */
        /* All of its light: how bright it is in a direction, times how much of the ball around it gets that. */
        const float all = s ? s->flat + 4 * s->round : l[7] < 1.5f ? 4 * SDL_PI_F : 2 * SDL_PI_F * (1 - l[11]);
        float near = 1;
        for (int k = 0; k < 3; k++) near -= (at[k] - eye[k]) * (at[k] - eye[k]) / (reach * reach);
        if (near <= 0) continue;
        const float much = all * near * near * back, own = (light[0] + light[1] + light[2]) * much;
        for (int k = 0; k < 3; k++) out[k] += light[k] * much;
        sum += own; squares += own * own / SDL_max(s ? s->area : 0.0f, 1.0f);      /* a wide window counts as several */
    }
    if (squares <= 0) return;
    const float many = sum * sum / squares, few = 40 / many, street = 1 / (1 + few * few * few);     /* as many as if all were equally bright: 16 give a seventeenth, 40 a half, 150 all but a fiftieth */
    for (int k = 0; k < 3; k++) out[k] *= street;
}

/* The objects as rays see them, and a tree over them. `which`: the mesh of each instance, 0 for none. */
static bool solids(Gpu *g, const float *instances, const uint32_t *which, uint32_t n, float *low, float *high) {
    Bounced *b = &g->o->b;
    if (b->room < n + 1) {
        const uint32_t room = n + n / 2 + 64;
        const uint32_t before = b->solids_n;
        Thing *things = SDL_malloc(room * sizeof(Thing) * 2);
        if (things && before) memcpy(things, b->things, before * sizeof *things);    /* else all light would begin anew */
        solids_free(b);
        b->table_n = 64;
        while (b->table_n < room * 2) b->table_n *= 2;
        b->solids = SDL_malloc(room * sizeof(Solid) * 2); b->boxes = SDL_malloc(room * 24); b->order = SDL_malloc(room * 4); b->top = SDL_malloc(room * sizeof(TreeNode));
        b->things = things; b->table = SDL_malloc(b->table_n * 4);
        if (!b->solids || !b->boxes || !b->order || !b->top || !things || !b->table) { solids_free(b); return fail("memory"); }
        b->room = room; b->solids_n = before; b->refits = 240;
    }
    Solid *raw = b->solids + b->room;
    Thing *now = b->things + b->room;
    uint32_t made = 0, worn = 0;
    b->shines_n = 0;
    for (int k = 0; k < 3; k++) { low[k] = 1e30f; high[k] = -1e30f; }
    for (uint32_t i = 0; i < n; i++) {
        Mesh *m = mesh_at(g, which[i]);
        if (!m || !m->tree.triangles_n) continue;
        const float *w = instances + (size_t)i * 28, *t = m->tree.low;
        float a = w[0], c = w[1], d = w[2], e = w[4], f = w[5], h = w[6], p = w[8], q = w[9], r = w[10];
        float det = a * (f * r - h * q) - c * (e * r - h * p) + d * (e * q - f * p);
        if (!(det > 1e-24f || det < -1e-24f)) continue;
        float s = 1 / det;
        Solid *o = &raw[made];
        float inverse[9] = { (f * r - h * q) * s, (d * q - c * r) * s, (c * h - d * f) * s, (h * p - e * r) * s, (a * r - d * p) * s, (d * e - a * h) * s,
            (e * q - f * p) * s, (c * p - a * q) * s, (a * f - c * e) * s };
        for (int k = 0; k < 3; k++) {
            for (int j = 0; j < 3; j++) o->inverse[k * 4 + j] = inverse[k * 3 + j];
            o->inverse[k * 4 + 3] = -(inverse[k * 3] * w[3] + inverse[k * 3 + 1] * w[7] + inverse[k * 3 + 2] * w[11]);
        }
        o->nodes = m->nodes; o->triangles = m->triangles; o->flags = (det < 0) | (m->tree.clouds ? 2u : 0); o->glow = w[26];
        o->color[0] = w[15]; o->color[1] = w[19]; o->color[2] = w[23]; o->color[3] = 1;
        custom_solid(g, i, &worn, o);
        if (o->glow > 0 || m->glowing[0].area > 0) {
            const Glowing *q = &m->glowing[o->glow > 0];
            float light[3];
            for (int k = 0; k < 3; k++) light[k] = q->area > 0 ? q->light[k] / q->area * (o->glow > 0 ? o->glow * o->color[k] : 1) : 0;
            if (o->glow > 0 && m->glowing[0].area > 0) for (int k = 0; k < 3; k++) light[k] += m->glowing[0].light[k] / q->area;
            for (int k = 0; k < 3; k++) light[k] *= b->glow;
            if (light[0] + light[1] + light[2] > 0) shine_add(b, q, light, w, o->inverse, det < 0 ? -det : det, made);
        }
        now[made].look = mix(mix(mix(mix(1, &(uint32_t){ stamp(g, m) }, 4), o->inverse, sizeof o->inverse), o->color, sizeof o->color), &o->glow, 4);
        float *box = b->boxes + (size_t)made * 6;
        for (int k = 0; k < 3; k++) {                        /* a box with no thickness would be missed by rays along it */
            float mid = w[k * 4 + 3], half = 0, wide = 0;
            for (int j = 0; j < 3; j++) { float x = (t[j] + m->tree.high[j]) / 2, y = (m->tree.high[j] - t[j]) / 2; mid += w[k * 4 + j] * x; half += SDL_fabsf(w[k * 4 + j]) * y; }
            wide = half + SDL_fabsf(mid) * 1e-6f + 1e-5f;
            box[k] = mid - wide; box[k + 3] = mid + wide;
            if (box[k] < low[k]) low[k] = box[k];
            if (box[k + 3] > high[k]) high[k] = box[k + 3];
        }
        memcpy(now[made].box, box, sizeof now[made].box);
        made++;
    }
    const bool models = b->version != g->version;
    b->version = g->version;
    compare(b, made, models);
    /* While things move the tree keeps its form for as long as rays pass through it nearly as well as on the day it was made. Not for `draw`: which of two things in the
       same place a ray meets must not depend on the past. */
    bool keeps = g->o->live && !models && made > 1 && made == b->solids_n && b->refits < 240;
    if (keeps) {
        tree_refit(b->boxes, b->order, b->top, b->top_n);
        b->refits++;
        keeps = tree_worth(b->top, b->top_n) <= b->worth * 1.15f;
    }
    if (!keeps) { b->top_n = tree_build(b->boxes, made, 1, b->order, b->top); b->worth = tree_worth(b->top, b->top_n); b->refits = 0; }
    b->solids_n = made;
    for (uint32_t i = 0; i < made; i++) { b->solids[i] = raw[b->order[i]]; b->table[b->order[i]] = i; }
    for (uint32_t i = 0; i < b->shines_n; i++) b->shines[i].solid = b->table[b->shines[i].solid];
    return true;
}
