/* Pictures of plants from all sides, for those that are far away. See many_cards.metal. */
#include "many_own.h"
#include <math.h>
#include <string.h>

enum { SIDES = 8, ROWS = 2, TILE = 128, FINER = 4, LEVELS = 5 };         /* FINER: so much larger each point is worked out first */
static const float RISE[ROWS] = { 0.12f, 0.72f };                         /* as MANY_RISE */
typedef struct { float right[4], up[4], front[4], middle[4], half_size[4], tint[4]; uint32_t how[4]; } CardView;

void many_card_free(Many *m, Card *k) {
    for (int i = 0; i < 2; i++) if (k->look[i]) SDL_ReleaseGPUTexture(m->device, k->look[i]);
    *k = (Card){ 0 };
}

void many_cards_close(Many *m) {
    for (int k = 0; k < 2; k++) if (m->card_makers[k]) SDL_ReleaseGPUGraphicsPipeline(m->device, m->card_makers[k]);
    if (m->smooth) SDL_ReleaseGPUSampler(m->device, m->smooth);
    for (int k = 0; k < 3; k++) { if (m->large[k]) SDL_ReleaseGPUTexture(m->device, m->large[k]); m->large[k] = NULL; }
}

static SDL_GPUGraphicsPipeline *maker(Many *m, const char *vs) {
    SDL_GPUShaderCreateInfo i = { .code = (const Uint8 *)m->code, .code_size = m->code_size, .entrypoint = vs, .format = SDL_GPU_SHADERFORMAT_MSL, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_uniform_buffers = 1, .num_storage_buffers = 2 };
    SDL_GPUShader *v = SDL_CreateGPUShader(m->device, &i);
    i = (SDL_GPUShaderCreateInfo){ .code = (const Uint8 *)m->code, .code_size = m->code_size, .entrypoint = "fs_card", .format = SDL_GPU_SHADERFORMAT_MSL, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT, .num_uniform_buffers = 1, .num_samplers = 2 };
    SDL_GPUShader *f = SDL_CreateGPUShader(m->device, &i);
    SDL_GPUColorTargetDescription ct[2] = { { .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM }, { .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM } };
    SDL_GPUGraphicsPipeline *p = v && f ? SDL_CreateGPUGraphicsPipeline(m->device, &(SDL_GPUGraphicsPipelineCreateInfo){ .vertex_shader = v, .fragment_shader = f, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .rasterizer_state = { .cull_mode = SDL_GPU_CULLMODE_NONE, .enable_depth_clip = true }, .depth_stencil_state = { .compare_op = SDL_GPU_COMPAREOP_LESS, .enable_depth_test = true, .enable_depth_write = true },
        .target_info = { .color_target_descriptions = ct, .num_color_targets = 2, .depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT, .has_depth_stencil_target = true } }) : NULL;
    if (v) SDL_ReleaseGPUShader(m->device, v);
    if (f) SDL_ReleaseGPUShader(m->device, f);
    return p;
}

bool many_cards_open(Many *m) {
    for (int i = 0; i < 2; i++) if (!(m->card_makers[i] = maker(m, i ? "vs_card_leaf" : "vs_card_wood"))) return false;
    m->smooth = SDL_CreateGPUSampler(m->device, &(SDL_GPUSamplerCreateInfo){ .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .max_lod = 1000 });
    return m->smooth != NULL;
}

static SDL_GPUTexture *sheet(Many *m, uint32_t w, uint32_t h, uint32_t levels, bool deep) {
    return SDL_CreateGPUTexture(m->device, &(SDL_GPUTextureCreateInfo){ .type = SDL_GPU_TEXTURETYPE_2D, .format = deep ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = deep ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET : SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = w, .height = h, .layer_count_or_depth = 1, .num_levels = levels, .sample_count = SDL_GPU_SAMPLECOUNT_1 });
}

/* Makes one of the 16 pictures of model `id`: `view` counts through its sides, and then through them once more from higher up. One for each call, so that no picture of the game waits for all of
   them. `shape`: the middle of its box, half its width and half its height. `wood`: first index and how many, for the material of the wood and then for that of the leaves. `materials`: of wood and
   leaves, the second may be 0. `leaves`, `twigs`: how many it has. */
uint32_t render_many_card(uint64_t gpu, uint32_t id, const float *shape, size_t shape_n, const uint32_t *wood, size_t wood_n, const uint32_t *materials, size_t materials_n, uint32_t leaves, uint32_t twigs, uint32_t view) {
    Many **at = render_many_of(gpu), *m = at ? *at : NULL;
    if (!m || !render_many_ready(gpu)) return 0;
    if (!id || id > m->models_n || shape_n != 5 || wood_n != 4 || materials_n != 2 || view >= SIDES * ROWS) return 0;
    Model *k = &m->models[id - 1];
    if (!k->places || (leaves + twigs && !k->crown.leaves) || (uint64_t)wood[0] + wood[1] > k->index_count || (uint64_t)wood[2] + wood[3] > k->index_count) return render_refuse("a plant without its forms has no picture");
    float numbers[2][12] = { { 0 } };
    SDL_GPUTexture *maps[2][2] = { { 0 } };
    SDL_GPUSampler *wrap = NULL;
    if (!render_material_of(gpu, materials[0], numbers[0], maps[0], &wrap)) return render_refuse("the material of a plant");
    const bool green = materials[1] && render_material_of(gpu, materials[1], numbers[1], maps[1], &wrap);
    enum { W = SIDES * TILE, H = ROWS * TILE, LARGE = TILE * FINER };
    bool ok = true;
    for (int i = 0; i < 3; i++) if (!m->large[i]) ok = ok && (m->large[i] = sheet(m, LARGE, LARGE, i < 2 ? LEVELS + 2 : 1, i == 2));
    /* Which way it faces changes slowly from place to place: half as fine is enough. */
    for (int i = 0; i < 2; i++) if (!k->card.look[i]) ok = ok && (k->card.look[i] = sheet(m, W >> i, H >> i, LEVELS - (uint32_t)i, false));
    SDL_GPUCommandBuffer *c = ok ? SDL_AcquireGPUCommandBuffer(m->device) : NULL;
    if (!c) return render_refuse("the pictures of plants");
    SDL_GPUColorTargetInfo ct[2] = { { .texture = m->large[0], .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE }, { .texture = m->large[1], .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE } };
    SDL_GPUDepthStencilTargetInfo d = { .texture = m->large[2], .clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_DONT_CARE, .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE };
    SDL_GPURenderPass *r = SDL_BeginGPURenderPass(c, ct, 2, &d);
    if (r) {
        const uint32_t side = view % SIDES, row = view / SIDES;
        const float a = (float)side / SIDES * 2 * SDL_PI_F, e = RISE[row], ww = shape[3], hh = shape[4];
        CardView v = { .right = { cosf(a), 0, -sinf(a) }, .up = { -sinf(a) * sinf(e), cosf(e), -cosf(a) * sinf(e) }, .front = { sinf(a) * cosf(e), sinf(e), cosf(a) * cosf(e) },
            .middle = { shape[0], shape[1], shape[2] }, .half_size = { ww, hh * cosf(e) + ww * sinf(e), ww + hh, 1 } };
        SDL_BindGPUGraphicsPipeline(r, m->card_makers[0]);
        SDL_BindGPUVertexStorageBuffers(r, 0, (SDL_GPUBuffer *[2]){ k->places, k->looks }, 2);
        SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ k->indices, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        for (int part = 0; part < (green ? 2 : 1); part++) if (wood[part * 2 + 1]) {
            memcpy(v.tint, numbers[part], 16);
            SDL_PushGPUVertexUniformData(c, 0, &v, sizeof v);
            SDL_PushGPUFragmentUniformData(c, 0, (float[4]){ (float)part }, 16);
            SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ { maps[part][0], wrap }, { maps[part][1], wrap } }, 2);
            SDL_DrawGPUIndexedPrimitives(r, wood[part * 2 + 1], 1, wood[part * 2], 0, 0);
        }
        if (leaves + twigs) {
            SDL_BindGPUGraphicsPipeline(r, m->card_makers[1]);
            SDL_BindGPUVertexStorageBuffers(r, 0, (SDL_GPUBuffer *[2]){ k->crown.leaves, k->crown.shapes }, 2);
            SDL_BindGPUIndexBuffer(r, &(SDL_GPUBufferBinding){ k->crown.pattern, 0 }, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        }
        for (int twig = 0; twig < 2; twig++) {
            /* Twigs only show where there are no leaves. */
            const uint32_t n = twig ? leaves ? 0 : twigs : leaves, step = SDL_max(n / 12000, 1u), kind = twig ? 5 : 2;
            if (!n || !k->crown.count[kind] || (!twig && !green)) continue;
            memcpy(v.tint, numbers[twig ? 0 : 1], 16);
            v.half_size[3] = twig ? SDL_max((float)step, 2) : sqrtf((float)step);
            memcpy(v.how, (uint32_t[4]){ step, kind, twig ? leaves : 0, (twig ? leaves : 0) + n }, 16);
            SDL_PushGPUVertexUniformData(c, 0, &v, sizeof v);
            SDL_PushGPUFragmentUniformData(c, 0, (float[4]){ twig ? 0 : 1 }, 16);
            SDL_BindGPUFragmentSamplers(r, 0, (SDL_GPUTextureSamplerBinding[2]){ { maps[!twig][0], wrap }, { maps[!twig][1], wrap } }, 2);
            SDL_DrawGPUIndexedPrimitives(r, k->crown.count[kind], (n / step + BATCH - 1) / BATCH, k->crown.first[kind], 0, 0);
        }
        SDL_EndGPURenderPass(r);
        /* A pixel that is half covered holds half of the colour: the average of smaller pictures comes out right by itself. */
        for (int i = 0; i < 2; i++) SDL_GenerateMipmapsForGPUTexture(c, m->large[i]);
        SDL_GPUCopyPass *p = SDL_BeginGPUCopyPass(c);
        for (uint32_t i = 0; i < 2; i++) for (uint32_t l = 0; l < LEVELS - i; l++) {
            const uint32_t t = TILE >> (l + i);
            SDL_CopyGPUTextureToTexture(p, &(SDL_GPUTextureLocation){ .texture = m->large[i], .mip_level = l + 2 + i }, &(SDL_GPUTextureLocation){ .texture = k->card.look[i], .mip_level = l, .x = side * t, .y = row * t }, t, t, 1, false);
        }
        SDL_EndGPUCopyPass(p);
    }
    ok = SDL_SubmitGPUCommandBuffer(c) && r;
    /* A few megabytes, and mostly no other plant comes for a long time. */
    if (view + 1 == SIDES * ROWS) for (int i = 0; i < 3; i++) { SDL_ReleaseGPUTexture(m->device, m->large[i]); m->large[i] = NULL; }
    return ok || render_refuse("the pictures of plants");
}

/* From how many pixels of height on a plant is a flat picture. */
float many_card_from(void) {
    static float from = -1;
    if (from < 0) { const char *s = SDL_getenv("RENDER_CARDS"); from = s ? (float)SDL_atof(s) : 115; }
    return from;
}
