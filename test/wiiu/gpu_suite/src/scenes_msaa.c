/* Multisample targets resolved into ordinary textures. A slanted edge is what shows the multisampling: at 1x every pixel is either the
 * triangle or the background, with more samples the pixels crossed by the edge get values in between. Included from scenes.c. */

typedef struct
{
    float x0, y0, x1, y1, x2, y2, z;
} Tri;

static const Tri kLowerLeft = {-1, -1, 1, -1, -1, 0.8f, 0.5f};
/* For the edge tests: a shallow slope. Near 45 degrees both samples of 2x can fall on the same side of every pixel. */
static const Tri kShallow = {-1, -1, 1, -1, -1, -0.3f, 0.5f};

static SDL_GPUTexture *ms_target(SDL_GPUTextureFormat fmt, SDL_GPUSampleCount samples, SDL_GPUTextureUsageFlags usage)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = fmt;
    ti.usage = usage;
    ti.width = ti.height = 16;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = samples;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    if (!t) {
        fail("CreateTexture(multisample): %s", SDL_GetError());
    }
    return t;
}

/* One pass over ms (and depth, if given) that draws the triangles in order and resolves into out. */
static void ms_pass(SDL_GPUTexture *ms, SDL_GPUTexture *out, SDL_GPUTexture *depth, SDL_GPUTextureFormat fmt, SDL_GPUSampleCount samples,
                    SDL_GPULoadOp load, const Tri *tris, const SDL_FColor *colors, int count)
{
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.cfmt[0] = fmt;
    c.samples = samples;
    if (depth) {
        c.has_depth = true;
        c.dfmt = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        c.depth_test = c.depth_write = true;
    }
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[12];
    for (int i = 0; i < count; i++) {
        const Tri *t = &tris[i];
        const SDL_FColor *k = &colors[i];
        v[3 * i] = (Vtx){t->x0, t->y0, t->z, k->r, k->g, k->b, k->a};
        v[3 * i + 1] = (Vtx){t->x1, t->y1, t->z, k->r, k->g, k->b, k->a};
        v[3 * i + 2] = (Vtx){t->x2, t->y2, t->z, k->r, k->g, k->b, k->a};
    }
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, (Uint32)(3 * count * sizeof(Vtx)));
    if (!p || !vb) {
        return;
    }
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = ms;
    ct.load_op = load;
    ct.store_op = SDL_GPU_STOREOP_RESOLVE_AND_STORE;
    ct.resolve_texture = out;
    SDL_GPUDepthStencilTargetInfo ds;
    SDL_zero(ds);
    ds.texture = depth;
    ds.clear_depth = 1.0f;
    ds.load_op = SDL_GPU_LOADOP_CLEAR;
    ds.store_op = SDL_GPU_STOREOP_DONT_CARE;
    ds.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    ds.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, depth ? &ds : NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding bind = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &bind, 1);
    push_identity(cb);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, (Uint32)(3 * count), 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void ms_texel(const Uint8 *img, int x, int y, int r, int g, int b, const char *what)
{
    int cr, cg, cbl, a;
    px_get(img, 16, x, y, &cr, &cg, &cbl, &a);
    CK(SDL_abs(cr - r) <= 3 && SDL_abs(cg - g) <= 3 && SDL_abs(cbl - b) <= 3, "%s: got (%d,%d,%d), expected (%d,%d,%d)", what, cr, cg, cbl, r, g, b);
}

/* A red triangle over black: solid inside, clear outside and, when multisampled, intermediate reds along its edge. */
static void ms_edge(const char *name, SDL_GPUSampleCount samples)
{
    const SDL_GPUTextureFormat fmt = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    begin_test("%s", name);
    if (!SDL_GPUTextureSupportsSampleCount(S.dev, fmt, samples)) {
        fail("the driver says it is not supported");
        return;
    }
    SDL_GPUTexture *ms = ms_target(fmt, samples, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    SDL_GPUTexture *out = mk_rt(16, 16, fmt, 0);
    if (!ms || !out) {
        return;
    }
    const SDL_FColor red = {1, 0, 0, 1};
    ms_pass(ms, out, NULL, fmt, samples, SDL_GPU_LOADOP_CLEAR, &kShallow, &red, 1);
    S.cur->thumb = out;
    Uint8 *img = download_rt(out, 16, 16);
    if (img) {
        ms_texel(img, 2, 13, 255, 0, 0, "inside");
        ms_texel(img, 13, 2, 0, 0, 0, "outside");
        int partial = 0;
        bool level[256] = {false};
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                int r, g, b, a;
                px_get(img, 16, x, y, &r, &g, &b, &a);
                if (r > 3 && r < 252) {
                    partial++;
                    level[r] = true;
                }
            }
        }
        CK(partial > 0, "no pixel with an intermediate value: the edge was not antialiased");
        if (S.cur->pass) {   /* for the log: how many pixels and which values (an N-sample target has N-1 of them) */
            int n = SDL_snprintf(S.cur->msg, sizeof(S.cur->msg), "%d partial pixels, levels", partial);
            for (int v = 0; v < 256 && n < (int)sizeof(S.cur->msg) - 5; v++) {
                if (level[v]) {
                    n += SDL_snprintf(S.cur->msg + n, sizeof(S.cur->msg) - n, " %d", v);
                }
            }
        }
        SDL_free(img);
    }
    SDL_ReleaseGPUTexture(S.dev, ms);
}

static void sc_msaa(void)
{
    const SDL_GPUTextureFormat rgba = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const SDL_GPUSampleCount four = SDL_GPU_SAMPLECOUNT_4;
    const Tri full[2] = {{-1, -1, 1, -1, 1, 1, 0.5f}, {-1, -1, 1, 1, -1, 1, 0.5f}};

    ms_edge("MSAA 4X EDGE", four);
    ms_edge("MSAA 2X EDGE", SDL_GPU_SAMPLECOUNT_2);
    ms_edge("MSAA 8X EDGE", SDL_GPU_SAMPLECOUNT_8);

    begin_test("MSAA 4X LOAD KEEPS THE SAMPLES");
    {
        SDL_GPUTexture *ms = ms_target(rgba, four, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        SDL_GPUTexture *out = mk_rt(16, 16, rgba, 0);
        if (ms && out) {
            const SDL_FColor red = {1, 0, 0, 1}, green = {0, 1, 0, 1};
            const Tri upper_right = {1, 1, -1, 1, 1, -0.8f, 0.5f};
            ms_pass(ms, out, NULL, rgba, four, SDL_GPU_LOADOP_CLEAR, &kLowerLeft, &red, 1);
            ms_pass(ms, out, NULL, rgba, four, SDL_GPU_LOADOP_LOAD, &upper_right, &green, 1);
            S.cur->thumb = out;
            Uint8 *img = download_rt(out, 16, 16);
            if (img) {
                ms_texel(img, 2, 13, 255, 0, 0, "first pass");
                ms_texel(img, 13, 2, 0, 255, 0, "second pass");
                SDL_free(img);
            }
            SDL_ReleaseGPUTexture(S.dev, ms);
        }
    }

    begin_test("MSAA 4X DEPTH TEST");
    {
        SDL_GPUTexture *ms = ms_target(rgba, four, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        SDL_GPUTexture *depth = ms_target(SDL_GPU_TEXTUREFORMAT_D32_FLOAT, four, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
        SDL_GPUTexture *out = mk_rt(16, 16, rgba, 0);
        if (ms && depth && out) {
            /* near green on the left half, then a far red over everything: red only where green is not */
            const Tri t[4] = {{-1, -1, 0, -1, 0, 1, 0.2f}, {-1, -1, 0, 1, -1, 1, 0.2f}, {-1, -1, 1, -1, 1, 1, 0.8f}, {-1, -1, 1, 1, -1, 1, 0.8f}};
            const SDL_FColor k[4] = {{0, 1, 0, 1}, {0, 1, 0, 1}, {1, 0, 0, 1}, {1, 0, 0, 1}};
            ms_pass(ms, out, depth, rgba, four, SDL_GPU_LOADOP_CLEAR, t, k, 4);
            S.cur->thumb = out;
            Uint8 *img = download_rt(out, 16, 16);
            if (img) {
                ms_texel(img, 3, 8, 0, 255, 0, "near");
                ms_texel(img, 12, 8, 255, 0, 0, "far");
                SDL_free(img);
            }
            SDL_ReleaseGPUTexture(S.dev, ms);
            SDL_ReleaseGPUTexture(S.dev, depth);
        }
    }

    begin_test("MSAA 4X BGRA");
    {
        const SDL_GPUTextureFormat bgra = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
        SDL_GPUTexture *ms = ms_target(bgra, four, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        SDL_GPUTexture *out = mk_rt(16, 16, bgra, 0);
        if (ms && out) {
            const SDL_FColor c = {204 / 255.0f, 102 / 255.0f, 51 / 255.0f, 1};
            const SDL_FColor k[2] = {c, c};
            ms_pass(ms, out, NULL, bgra, four, SDL_GPU_LOADOP_CLEAR, full, k, 2);
            S.cur->thumb = out;
            Uint8 *img = download_rt(out, 16, 16);
            if (img) {
                ms_texel(img, 8, 8, 51, 102, 204, "bytes");
                SDL_free(img);
            }
            SDL_ReleaseGPUTexture(S.dev, ms);
        }
    }

    begin_test("MSAA 4X HDR");
    {
        const SDL_GPUTextureFormat f16 = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        SDL_GPUTexture *ms = ms_target(f16, four, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
        SDL_GPUTexture *out = mk_rt(16, 16, f16, 0);
        if (ms && out) {
            const SDL_FColor k[2] = {{2.0f, 3.0f, 0.5f, 1}, {2.0f, 3.0f, 0.5f, 1}};
            ms_pass(ms, out, NULL, f16, four, SDL_GPU_LOADOP_CLEAR, full, k, 2);
            hdr_expect(out, 128, 191, 32);
            SDL_ReleaseGPUTexture(S.dev, ms);
        }
    }
}
