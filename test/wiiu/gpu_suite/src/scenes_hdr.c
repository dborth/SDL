/* Internal HDR: render into float targets with values above 1.0, then bring them down to RGBA8. The "tone mapping" is a linear
 * exposure of 0.25 (the tint of the texture shader), so a value that was clamped to 1.0 on the way reads back as 64.
 * Included from scenes.c. */

#define RGBA SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM
#define F16 SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT
#define F32 SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT
#define F11 SDL_GPU_TEXTUREFORMAT_R11G11B10_UFLOAT

/* Samples src at exposure 0.25 into an RGBA8 target and checks its centre. Each test keeps its own target: it is its thumbnail. */
static void hdr_expect(SDL_GPUTexture *src, int r, int g, int b)
{
    SDL_GPUTexture *ldr = mk_rt(16, 16, RGBA, 0);
    if (!ldr) {
        return;
    }
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, ldr, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding bind = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &bind, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 0.25f, 0.25f, 0.25f, 1.0f);
    SDL_GPUTextureSamplerBinding t = {src, g_samp_nearest};
    SDL_BindGPUFragmentSamplers(rp, 0, &t, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    S.cur->thumb = ldr;
    Uint8 *img = download_rt(ldr, 16, 16);
    if (!img) {
        return;
    }
    int cr, cg, cbl, a;
    px_get(img, 16, 8, 8, &cr, &cg, &cbl, &a);
    CK(SDL_abs(cr - r) <= 3 && SDL_abs(cg - g) <= 3 && SDL_abs(cbl - b) <= 3, "got (%d,%d,%d), expected (%d,%d,%d)", cr, cg, cbl, r, g, b);
    SDL_free(img);
}

static void hdr_clear(SDL_GPUTexture *rt, float r, float g, float b)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_EndGPURenderPass(begin_pass(cb, rt, r, g, b, 1.0f));
    submit_wait(cb);
}

/* Draws count full-target quads of one colour over what the target had; blend: 0 none, 1 additive, 2 alpha. */
static void hdr_draw(SDL_GPUTexture *rt, SDL_GPUTextureFormat fmt, float r, float g, float b, float a, int blend, int count)
{
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.cfmt[0] = fmt;
    c.blend = blend != 0;
    c.sfac = blend == 2 ? SDL_GPU_BLENDFACTOR_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
    c.dfac = blend == 2 ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
    c.bop = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[6] = {{-1, -1, 0.5f, r, g, b, a}, {1, -1, 0.5f, r, g, b, a}, {1, 1, 0.5f, r, g, b, a},
                {-1, -1, 0.5f, r, g, b, a}, {1, 1, 0.5f, r, g, b, a},  {-1, 1, 0.5f, r, g, b, a}};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.load_op = SDL_GPU_LOADOP_LOAD;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding bind = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &bind, 1);
    push_identity(cb);
    push_tint(cb, 1, 1, 1, 1);
    for (int i = 0; i < count; i++) {
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    }
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void hdr_format(const char *name, SDL_GPUTextureFormat fmt)
{
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;

    begin_test("HDR %s CLEAR", name);
    if (!SDL_GPUTextureSupportsFormat(S.dev, fmt, SDL_GPU_TEXTURETYPE_2D, usage)) {
        fail("the driver says it is not supported");
        return;
    }
    SDL_GPUTexture *rt = mk_rt(16, 16, fmt, 0);
    SDL_GPUTexture *rt2 = mk_rt(16, 16, fmt, 0);
    if (!rt || !rt2) {
        return;
    }
    hdr_clear(rt, 2.0f, 3.0f, 0.5f);
    hdr_expect(rt, 128, 191, 32);

    begin_test("HDR %s DRAW", name);
    hdr_clear(rt, 0, 0, 0);
    hdr_draw(rt, fmt, 3.0f, 0.5f, 2.0f, 1.0f, 0, 1);
    hdr_expect(rt, 191, 32, 128);

    begin_test("HDR %s ADDITIVE BLEND", name);
    hdr_clear(rt, 0, 0, 0);
    hdr_draw(rt, fmt, 0.75f, 1.0f, 0.5f, 1.0f, 1, 3);   /* (2.25, 3.0, 1.5) */
    hdr_expect(rt, 143, 191, 96);

    begin_test("HDR %s ALPHA BLEND", name);
    hdr_clear(rt, 4.0f, 0, 0);
    hdr_draw(rt, fmt, 0, 0, 3.0f, 0.5f, 2, 1);          /* (2.0, 0, 1.5) */
    hdr_expect(rt, 128, 0, 96);

    begin_test("HDR %s COPY", name);
    hdr_clear(rt, 1.5f, 2.5f, 3.5f);
    {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTextureLocation from, to;
        SDL_zero(from);
        SDL_zero(to);
        from.texture = rt;
        to.texture = rt2;
        SDL_CopyGPUTextureToTexture(cp, &from, &to, 16, 16, 1, false);
        SDL_EndGPUCopyPass(cp);
        submit_wait(cb);
    }
    hdr_expect(rt2, 96, 159, 223);

    begin_test("HDR %s BLIT", name);
    hdr_clear(rt, 3.5f, 1.5f, 2.5f);
    hdr_clear(rt2, 0, 0, 0);
    {
        SDL_GPUBlitInfo bi;
        SDL_zero(bi);
        bi.source.texture = rt;
        bi.destination.texture = rt2;
        bi.source.w = bi.source.h = bi.destination.w = bi.destination.h = 16;
        bi.load_op = SDL_GPU_LOADOP_DONT_CARE;
        bi.filter = SDL_GPU_FILTER_NEAREST;
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_BlitGPUTexture(cb, &bi);
        submit_wait(cb);
    }
    hdr_expect(rt2, 223, 96, 159);

    SDL_ReleaseGPUTexture(S.dev, rt);
    SDL_ReleaseGPUTexture(S.dev, rt2);
}

/* R11G11B10_UFLOAT, red in the low bits: 2.0 = 0x400 and 3.0 = 0x420 (11 bits), 0.5 = 0x1C0 (10 bits). */
#define F11_PIXEL (0x400u | (0x420u << 11) | (0x1C0u << 22))

static void hdr_packed_layout(void)
{
    begin_test("HDR R11G11B10 UPLOADED BITS");
    if (!SDL_GPUTextureSupportsFormat(S.dev, F11, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        fail("the driver says it is not supported");
        return;
    }
    Uint32 data[16];
    for (int i = 0; i < 16; i++) {
        data[i] = F11_PIXEL;
    }
    SDL_GPUTexture *tex = mk_tex(4, 4, F11, 1, data, sizeof(data));
    if (tex) {
        hdr_expect(tex, 128, 191, 32);
        SDL_ReleaseGPUTexture(S.dev, tex);
    }

    begin_test("HDR R11G11B10 DOWNLOADED BITS");
    SDL_GPUTexture *rt = mk_rt(16, 16, F11, 0);
    if (rt) {
        hdr_clear(rt, 2.0f, 3.0f, 0.5f);
        Uint8 *img = download_rt(rt, 16, 16);
        if (img) {
            Uint32 px;
            SDL_memcpy(&px, img, 4);
            CK(px == F11_PIXEL, "got 0x%08x, expected 0x%08x", (unsigned)px, (unsigned)F11_PIXEL);
            SDL_free(img);
        }
        SDL_ReleaseGPUTexture(S.dev, rt);
    }
}

static void sc_hdr(void)
{
    hdr_format("RGBA16F", F16);
    hdr_format("RGBA32F", F32);
    hdr_format("R11G11B10", F11);
    hdr_packed_layout();
}

#undef RGBA
#undef F16
#undef F32
#undef F11
