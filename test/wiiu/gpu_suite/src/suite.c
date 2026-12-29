/* gpu_suite: ayudantes comunes. */
#include "suite.h"

Suite S;
bool g_no_readback;   /* calibrated in S01: some emulators (Cemu) do not return to the CPU what the GPU writes into a render target */

Result *begin_test(const char *fmt, ...)
{
    if (S.nres >= MAX_RESULTS) {
        /* never hide results: the extra tests go to a spare slot and the last recorded one reports it as a failure */
        static Result spare;
        SDL_zero(spare);
        spare.pass = true;
        Result *last = &S.res[MAX_RESULTS - 1];
        last->pass = false;
        last->skipped = false;
        SDL_snprintf(last->msg, sizeof(last->msg), "more tests than MAX_RESULTS: the rest were not recorded");
        S.cur = &spare;
        return &spare;
    }
    Result *r = &S.res[S.nres++];
    SDL_zerop(r);
    r->pass = true;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(r->name, sizeof(r->name), fmt, ap);
    va_end(ap);
    S.cur = r;
    SDL_Log("== SCENE %s", r->name);   /* if the console or emulator hangs, the log says in which one */
#ifndef GPU_SUITE_CEMU   /* Cemu is sensitive to the memory layout and crashes later on with these file writes */
    dump_results(r->name);             /* and on the console, the SD card does: the last line is the running scene */
#endif
    return r;
}

void dump_results(const char *running)
{
    FILE *f = fopen("fs:/vol/external01/gpu_suite.txt", "w");
    if (!f) {
        return;
    }
    int failed = 0, skipped = 0;
    for (int i = 0; i < S.nres; i++) {
        const Result *r = &S.res[i];
        failed += !r->pass;
        skipped += r->skipped;
        fprintf(f, "%s %s%s%s\n", r->skipped ? "SKIP" : r->pass ? "PASS" : "FAIL", r->name, r->msg[0] ? ": " : "", r->msg);
    }
    fprintf(f, "%d results, %d failed, %d skipped\n%s\n", S.nres, failed, skipped, running);
    fclose(f);
}

void fail(const char *fmt, ...)
{
    if (!S.cur || !S.cur->pass) {
        return;   /* the first failure is kept */
    }
    S.cur->pass = false;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(S.cur->msg, sizeof(S.cur->msg), fmt, ap);
    va_end(ap);
}

void skip(const char *fmt, ...)
{
    if (!S.cur) {
        return;
    }
    S.cur->skipped = true;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(S.cur->msg, sizeof(S.cur->msg), fmt, ap);
    va_end(ap);
}

SDL_GPUShader *mk_shader(const unsigned char *code, size_t len, SDL_GPUShaderStage st, Uint32 nsamp, Uint32 nubo)
{
    SDL_GPUShaderCreateInfo ci;
    SDL_zero(ci);
    ci.code = code;
    ci.code_size = len;
    ci.entrypoint = "main";
    ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    ci.stage = st;
    ci.num_samplers = nsamp;
    ci.num_uniform_buffers = nubo;
    SDL_GPUShader *s = SDL_CreateGPUShader(S.dev, &ci);
    if (!s) {
        fail("CreateShader: %s", SDL_GetError());
    }
    return s;
}

SDL_GPUBuffer *mk_buffer(SDL_GPUBufferUsageFlags usage, const void *data, Uint32 size)
{
    SDL_GPUBufferCreateInfo bi;
    SDL_zero(bi);
    bi.usage = usage;
    bi.size = size;
    SDL_GPUBuffer *b = SDL_CreateGPUBuffer(S.dev, &bi);
    SDL_GPUTransferBufferCreateInfo ti;
    SDL_zero(ti);
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = size;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &ti);
    if (!b || !tb) {
        fail("CreateBuffer: %s", SDL_GetError());
        return b;
    }
    void *p = SDL_MapGPUTransferBuffer(S.dev, tb, false);
    SDL_memcpy(p, data, size);
    SDL_UnmapGPUTransferBuffer(S.dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation src = {tb, 0};
    SDL_GPUBufferRegion dst = {b, 0, size};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (f) {
        SDL_WaitForGPUFences(S.dev, true, &f, 1);
        SDL_ReleaseGPUFence(S.dev, f);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    return b;
}

SDL_GPUTexture *mk_rt(Uint32 w, Uint32 h, SDL_GPUTextureFormat fmt, SDL_GPUTextureUsageFlags extra)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = fmt;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER | extra;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    if (!t) {
        fail("CreateTexture(RT): %s", SDL_GetError());
    }
    return t;
}

/* Texture with data for level 0 (and the following levels if `levels` > 1, with `data` already concatenated per level). */
SDL_GPUTexture *mk_tex(Uint32 w, Uint32 h, SDL_GPUTextureFormat fmt, Uint32 levels, const void *data, Uint32 data_bytes)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = fmt;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = levels;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    if (!t) {
        fail("CreateTexture: %s", SDL_GetError());
        return NULL;
    }
    SDL_GPUTransferBufferCreateInfo tbi;
    SDL_zero(tbi);
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size = data_bytes;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &tbi);
    void *p = SDL_MapGPUTransferBuffer(S.dev, tb, false);
    SDL_memcpy(p, data, data_bytes);
    SDL_UnmapGPUTransferBuffer(S.dev, tb);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    /* the levels come concatenated in `data` in order; the size of each one is derived from the bytes per texel (4 B) */
    SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
    SDL_GPUTextureRegion dst;
    SDL_zero(dst);
    dst.texture = t;
    dst.w = w;
    dst.h = h;
    dst.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (f) {
        SDL_WaitForGPUFences(S.dev, true, &f, 1);
        SDL_ReleaseGPUFence(S.dev, f);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    return t;
}

Uint8 *download_rt(SDL_GPUTexture *t, Uint32 w, Uint32 h)
{
    SDL_GPUTransferBufferCreateInfo tbi;
    SDL_zero(tbi);
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tbi.size = w * h * 4;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &tbi);
    if (!tb) {
        fail("CreateTransferBuffer(download): %s", SDL_GetError());
        return NULL;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureRegion src;
    SDL_zero(src);
    src.texture = t;
    src.w = w;
    src.h = h;
    src.d = 1;
    SDL_GPUTextureTransferInfo dst = {tb, 0, w, h};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (f) {
        SDL_WaitForGPUFences(S.dev, true, &f, 1);
        SDL_ReleaseGPUFence(S.dev, f);
    }
    Uint8 *out = (Uint8 *)SDL_malloc(w * h * 4);
    void *p = SDL_MapGPUTransferBuffer(S.dev, tb, false);
    if (out && p) {
        SDL_memcpy(out, p, w * h * 4);
    }
    SDL_UnmapGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    if (out && g_no_readback) {
        skip("no render target readback on this emulator (checked with the thumbnail)");
        SDL_free(out);
        return NULL;
    }
    return out;
}

void px_get(const Uint8 *img, Uint32 w, int x, int y, int *r, int *g, int *b, int *a)
{
    const Uint8 *p = img + ((size_t)y * w + (size_t)x) * 4;
    *r = p[0];
    *g = p[1];
    *b = p[2];
    *a = p[3];
}

bool near_px(const Uint8 *img, Uint32 w, int x, int y, int r, int g, int b, int tol)
{
    int pr, pg, pb, pa;
    px_get(img, w, x, y, &pr, &pg, &pb, &pa);
    return SDL_abs(pr - r) <= tol && SDL_abs(pg - g) <= tol && SDL_abs(pb - b) <= tol;
}

/* The scenes and the on-screen layout are written with +Y down. SDL_gpu's NDC has +Y up, so Y is negated here.
   Scenes that test orientation push an identity matrix instead (push_identity in scenes.c). */
void mat_trs(float *m, float tx, float ty, float sx, float sy)
{
    SDL_memset(m, 0, 16 * sizeof(float));
    m[0] = sx;
    m[5] = -sy;
    m[10] = 1.0f;
    m[15] = 1.0f;
    m[12] = tx;
    m[13] = -ty;
}

SDL_GPUGraphicsPipeline *mk_pipe(const PipeCfg *c)
{
    static SDL_GPUVertexBufferDescription vb[2];
    static SDL_GPUVertexAttribute at[4];
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_zero(pi);
    SDL_zero(vb);
    SDL_zero(at);
    pi.vertex_shader = c->vs;
    pi.fragment_shader = c->fs;
    vb[0].slot = 0;
    vb[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    pi.vertex_input_state.vertex_buffer_descriptions = vb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = at;
    switch (c->layout) {
    case 0:
    default:
        vb[0].pitch = sizeof(Vtx);
        at[0] = (SDL_GPUVertexAttribute){0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0};
        at[1] = (SDL_GPUVertexAttribute){1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12};
        pi.vertex_input_state.num_vertex_attributes = 2;
        break;
    case 1:
        vb[0].pitch = sizeof(Vtx);
        vb[1].slot = 1;
        vb[1].pitch = 8;
        vb[1].input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE;
        at[0] = (SDL_GPUVertexAttribute){0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0};
        at[1] = (SDL_GPUVertexAttribute){1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12};
        at[2] = (SDL_GPUVertexAttribute){2, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0};
        pi.vertex_input_state.num_vertex_buffers = 2;
        pi.vertex_input_state.num_vertex_attributes = 3;
        break;
    case 2:
        vb[0].pitch = sizeof(Vtx);
        at[0] = (SDL_GPUVertexAttribute){0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0};
        at[1] = (SDL_GPUVertexAttribute){2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12};
        pi.vertex_input_state.num_vertex_attributes = 2;
        break;
    case 3:
        vb[0].pitch = sizeof(VtxTex);
        at[0] = (SDL_GPUVertexAttribute){0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0};
        at[1] = (SDL_GPUVertexAttribute){1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 12};
        pi.vertex_input_state.num_vertex_attributes = 2;
        break;
    case 4:
        vb[0].pitch = sizeof(VtxU8);
        at[0] = (SDL_GPUVertexAttribute){0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0};
        at[1] = (SDL_GPUVertexAttribute){1, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 12};
        pi.vertex_input_state.num_vertex_attributes = 2;
        break;
    }
    pi.primitive_type = c->prim;
    pi.rasterizer_state.fill_mode = c->fill;
    pi.rasterizer_state.cull_mode = c->cull;
    pi.rasterizer_state.front_face = c->front;
    pi.rasterizer_state.enable_depth_clip = true;
    pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    pi.depth_stencil_state.enable_depth_test = c->depth_test;
    pi.depth_stencil_state.enable_depth_write = c->depth_write;
    pi.depth_stencil_state.compare_op = c->dcmp ? c->dcmp : SDL_GPU_COMPAREOP_LESS;
    pi.depth_stencil_state.enable_stencil_test = c->stencil;
    pi.depth_stencil_state.front_stencil_state = c->sfront;
    pi.depth_stencil_state.back_stencil_state = c->sfront;
    pi.depth_stencil_state.compare_mask = c->smask_c;
    pi.depth_stencil_state.write_mask = c->smask_w;
    SDL_GPUColorTargetDescription cd[4];
    SDL_zero(cd);
    int n = c->ncolor ? c->ncolor : 1;
    for (int i = 0; i < n; i++) {
        cd[i].format = c->cfmt[i] ? c->cfmt[i] : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        cd[i].blend_state.enable_blend = c->blend;
        cd[i].blend_state.src_color_blendfactor = c->sfac;
        cd[i].blend_state.dst_color_blendfactor = c->dfac;
        cd[i].blend_state.color_blend_op = c->bop;
        cd[i].blend_state.src_alpha_blendfactor = c->sfac;
        cd[i].blend_state.dst_alpha_blendfactor = c->dfac;
        cd[i].blend_state.alpha_blend_op = c->bop;
    }
    pi.multisample_state.sample_count = c->samples;
    pi.target_info.color_target_descriptions = cd;
    pi.target_info.num_color_targets = (Uint32)n;
    pi.target_info.has_depth_stencil_target = c->has_depth;
    pi.target_info.depth_stencil_format = c->dfmt;
    SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(S.dev, &pi);
    if (!p) {
        fail("CreateGraphicsPipeline: %s", SDL_GetError());
    }
    return p;
}
