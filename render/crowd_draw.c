/* How figures of a crowd are drawn, see crowd.c. Part of gpu.c, which includes it.
   A draw record of one has the kind MANY | FOLK, with TWO_SIDED as usual, and FOLK_HOLES when it is cut out: the bit of CUT is taken. */

static bool is_folk(uint32_t kind) { return (kind & (MANY | FOLK)) == (MANY | FOLK); }

/* What the first crowd needs. Nobody else waits for it. */
static bool folk_pipelines(Gpu *g) {
    const SDL_GPUCompareOp LESS = SDL_GPU_COMPAREOP_LESS;
    bool ok = true;
    KERNEL(g->folk, "cs_folk", 2, 0, 1, 0, 64, 1, 1);
    for (int n = 0; n < 4; n++) {
        const bool cut = n & 1;
        const int k = FOLK | (cut ? FOLK_HOLES : 0) | (n & 2 ? TWO_SIDED : 0), cull = n & 2 ? 0 : 1;
        MAKE(g->thing[MANY | k], MEMBERS, .vs = "vs_folk", .fs = cut ? "fs_many_thing_cut" : "fs_many_thing", .fs_uniforms = 2, .fs_textures = 4,
             .color = HDR, .more = { PLAIN, WHAT, SPILL }, .compare = LESS, .depth_write = true, .cull = cull);
        MAKE(g->tag[MANY | k], MEMBERS, .vs = "vs_folk_tag", .fs = cut ? "fs_tag_cut" : "fs_tag", .fs_uniforms = cut, .fs_textures = cut, .color = WHAT, .compare = LESS, .depth_write = true, .cull = cull);
        for (int lamp = 0; lamp < 2; lamp++)
            MAKE(g->shadow_many[lamp][k], MEMBERS, .vs = "vs_folk_shade", .fs = cut ? "fs_depth_cut" : "fs_depth", .fs_uniforms = cut, .fs_textures = cut,
                 .compare = LESS, .depth_write = true, .bias = 1, .slope = 1.2f, .clamp = !lamp, .cull = cull);
    }
    MAKE(g->folk_move, .vs = "vs_folk_move", .vs_uniforms = 2, .vs_buffers = MANY_SLOT + MANY_BUFFERS, .fs = "fs_bent", .fs_uniforms = 2, .fs_textures = 1, .no_depth = true, .color = HDR);
    return ok;
}

/* Arms and legs of those that are near go their own ways. As `bent_moves`, which has drawn before. Only the two finest forms: of a coarser one nobody sees more than where it goes. */
static bool folk_moves(Frame *f, const Ranges *n, const Settle *k, uint32_t iw, uint32_t ih) {
    Gpu *g = f->g;
    const Targets *t = &g->o->t;
    SDL_GPURenderPass *r = NULL;
    for (uint32_t d = n->opaque; d < n->opaque + n->opaque_n && d < f->draws_n; d++) {
        const Draw *x = &f->draws[d];
        if (!is_folk(x->kind)) continue;
        if (!r) {
            push(f, f->globals);
            SDL_PushGPUVertexUniformData(f->c, 1, k, sizeof *k);
            SDL_PushGPUFragmentUniformData(f->c, 1, k, sizeof *k);
            SDL_GPUColorTargetInfo to = colour(t->move, NULL);
            to.load_op = SDL_GPU_LOADOP_LOAD; to.cycle = false;
            if (!(r = SDL_BeginGPURenderPass(f->c, &to, 1, NULL))) return fail("pass");
            view(r, 0, 0, iw, ih);
            SDL_BindGPUGraphicsPipeline(r, g->folk_move);
            SDL_BindGPUFragmentSamplers(r, 0, &(SDL_GPUTextureSamplerBinding){ t->near[t->now], g->clamp }, 1);
            many_bind(g->many, r);
        }
        many_draw(g->many, r, x->mesh, x->first, SDL_min(x->count, 2));
    }
    if (r) SDL_EndGPURenderPass(r);
    return true;
}
