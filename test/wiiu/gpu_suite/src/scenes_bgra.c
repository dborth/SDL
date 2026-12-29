/* B8G8R8A8 as a render target: every way the GPU writes such a texture must leave blue in the first byte, as uploads do.
 * Checks compare the raw bytes of a download (B, G, R, A). Included from scenes.c. */

#define BGRA SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM
#define RGBA SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM

/* b0..b2 are the expected first three bytes in memory */
static void bgra_expect(SDL_GPUTexture *t, int x, int y, int b0, int b1, int b2)
{
    Uint8 *img = download_rt(t, 16, 16);
    if (!img) {
        return;
    }
    int c0, c1, c2, a;
    px_get(img, 16, x, y, &c0, &c1, &c2, &a);
    CK(SDL_abs(c0 - b0) <= 3 && SDL_abs(c1 - b1) <= 3 && SDL_abs(c2 - b2) <= 3, "bytes (%d,%d,%d), expected (%d,%d,%d)", c0, c1, c2, b0,
       b1, b2);
    SDL_free(img);
}

static void bgra_clear(SDL_GPUTexture *rt, float r, float g, float b)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_EndGPURenderPass(begin_pass(cb, rt, r, g, b, 1.0f));
    submit_wait(cb);
}

/* Draws a solid quad over x0..x1 (NDC) keeping what the target had. */
static void bgra_draw(SDL_GPUTexture *rt, SDL_GPUTextureFormat fmt, float x0, float x1, float r, float g, float b, float a, bool blend)
{
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.cfmt[0] = fmt;
    c.blend = blend;
    c.sfac = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    c.dfac = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    c.bop = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[6] = {{x0, -1, 0.5f, r, g, b, a}, {x1, -1, 0.5f, r, g, b, a}, {x1, 1, 0.5f, r, g, b, a},
                {x0, -1, 0.5f, r, g, b, a}, {x1, 1, 0.5f, r, g, b, a},  {x0, 1, 0.5f, r, g, b, a}};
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
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void bgra_blit(SDL_GPUTexture *src, Uint32 src_mip, Uint32 src_size, SDL_GPUTexture *dst)
{
    SDL_GPUBlitInfo bi;
    SDL_zero(bi);
    bi.source.texture = src;
    bi.source.mip_level = src_mip;
    bi.source.w = bi.source.h = src_size;
    bi.destination.texture = dst;
    bi.destination.w = bi.destination.h = 16;
    bi.load_op = SDL_GPU_LOADOP_DONT_CARE;
    bi.filter = SDL_GPU_FILTER_NEAREST;
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_BlitGPUTexture(cb, &bi);
    submit_wait(cb);
}

/* The colour used everywhere is (204,102,51): in memory a BGRA texture must hold 51,102,204. */
static void sc_bgra(void)
{
    const float R = 204 / 255.0f, G = 102 / 255.0f, B = 51 / 255.0f;
    SDL_GPUTexture *rt = mk_rt(16, 16, BGRA, 0);
    SDL_GPUTexture *rt2 = mk_rt(16, 16, BGRA, 0);
    SDL_GPUTexture *rgba = mk_rt(16, 16, RGBA, 0);
    if (!rt || !rt2 || !rgba) {
        return;
    }

    begin_test("B01 BGRA CLEAR");
    bgra_clear(rt, R, G, B);
    bgra_expect(rt, 8, 8, 51, 102, 204);

    begin_test("B02 BGRA DRAW");
    bgra_clear(rt, 0, 0, 0);
    bgra_draw(rt, BGRA, -1, 1, R, G, B, 1, false);
    bgra_expect(rt, 8, 8, 51, 102, 204);

    begin_test("B03 BGRA TARGET SAMPLED");
    bgra_blit(rt, 0, 16, rgba);   /* the blit samples the source */
    bgra_expect(rgba, 8, 8, 204, 102, 51);

    begin_test("B04 RGBA BLIT TO BGRA");
    bgra_clear(rgba, R, G, B);
    bgra_blit(rgba, 0, 16, rt2);
    bgra_expect(rt2, 8, 8, 51, 102, 204);

    begin_test("B05 BGRA BLEND");
    bgra_clear(rt, 1, 0, 0);
    bgra_draw(rt, BGRA, -1, 1, 0, 0, 1, 0.5f, true);
    bgra_expect(rt, 8, 8, 128, 0, 127);

    begin_test("B06 BGRA UPLOAD THEN DRAW");
    {
        Uint8 data[16 * 16 * 4];
        for (int i = 0; i < 16 * 16; i++) {
            data[4 * i] = 51;
            data[4 * i + 1] = 102;
            data[4 * i + 2] = 204;
            data[4 * i + 3] = 255;
        }
        SDL_GPUTexture *up = mk_rt(16, 16, BGRA, 0);
        SDL_GPUTransferBufferCreateInfo tbi = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeof(data), 0};
        SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &tbi);
        SDL_memcpy(SDL_MapGPUTransferBuffer(S.dev, tb, false), data, sizeof(data));
        SDL_UnmapGPUTransferBuffer(S.dev, tb);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTextureTransferInfo src = {tb, 0, 16, 16};
        SDL_GPUTextureRegion dst;
        SDL_zero(dst);
        dst.texture = up;
        dst.w = dst.h = 16;
        dst.d = 1;
        SDL_UploadToGPUTexture(cp, &src, &dst, false);
        SDL_EndGPUCopyPass(cp);
        submit_wait(cb);
        SDL_ReleaseGPUTransferBuffer(S.dev, tb);
        bgra_draw(up, BGRA, 0, 1, B, R, G, 1, false);   /* right half: (51,204,102) */
        bgra_expect(up, 4, 8, 51, 102, 204);
        bgra_expect(up, 12, 8, 102, 204, 51);
        SDL_ReleaseGPUTexture(S.dev, up);
    }

    begin_test("B07 BGRA COPY");
    {
        bgra_clear(rt, R, G, B);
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
        bgra_expect(rt2, 8, 8, 51, 102, 204);
    }

    begin_test("B08 BGRA MIPMAPS");
    {
        SDL_GPUTextureCreateInfo ti;
        SDL_zero(ti);
        ti.type = SDL_GPU_TEXTURETYPE_2D;
        ti.format = BGRA;
        ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        ti.width = ti.height = 32;
        ti.layer_count_or_depth = 1;
        ti.num_levels = 2;
        ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
        SDL_GPUTexture *mip = SDL_CreateGPUTexture(S.dev, &ti);
        if (!mip) {
            fail("CreateTexture: %s", SDL_GetError());
        } else {
            bgra_clear(mip, R, G, B);
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GenerateMipmapsForGPUTexture(cb, mip);
            submit_wait(cb);
            bgra_blit(mip, 1, 16, rgba);
            bgra_expect(rgba, 8, 8, 204, 102, 51);
            SDL_ReleaseGPUTexture(S.dev, mip);
        }
    }

    begin_test("B09 BGRA AND RGBA TARGETS IN ONE PASS");
    {
        SDL_GPUColorTargetInfo ct[2];
        SDL_zeroa(ct);
        ct[0].texture = rt;
        ct[1].texture = rgba;
        for (int i = 0; i < 2; i++) {
            ct[i].clear_color = (SDL_FColor){R, G, B, 1};
            ct[i].load_op = SDL_GPU_LOADOP_CLEAR;
            ct[i].store_op = SDL_GPU_STOREOP_STORE;
        }
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, ct, 2, NULL));
        submit_wait(cb);
        bgra_expect(rt, 8, 8, 51, 102, 204);
        bgra_expect(rgba, 8, 8, 204, 102, 51);
    }

    begin_test("B10 BGRA SRGB CLEAR");
    {
        SDL_GPUTexture *srgb = mk_rt(16, 16, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB, 0);
        if (srgb) {
            bgra_clear(srgb, 1.0f, 0.2158605f, 0.0f);   /* linear 0.2158605 is stored as 128 */
            bgra_expect(srgb, 8, 8, 0, 128, 255);
            SDL_ReleaseGPUTexture(S.dev, srgb);
        }
    }

    SDL_ReleaseGPUTexture(S.dev, rt);
    SDL_ReleaseGPUTexture(S.dev, rt2);
    SDL_ReleaseGPUTexture(S.dev, rgba);
}

#undef BGRA
#undef RGBA
