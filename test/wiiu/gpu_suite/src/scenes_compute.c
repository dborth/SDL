/* Compute pipelines and passes (included by scenes.c).
 *
 * HARDWARE ONLY. The shaders need the "wiiu" branch of lousyphreak/CafeGLSL (build_compute_shaders.sh). A scene that hung the
 * console the previous run is skipped: the state is kept on the SD card. The "long" scenes use a kernel of tens of milliseconds, so
 * that whatever consumes its output in the same command buffer only passes if the GPU waited for it. */
#include "fill_cs_gsh.h"
#include "scale_cs_gsh.h"
#include "even_cs_gsh.h"
#include "two_cs_gsh.h"
#include "verts_cs_gsh.h"
#include "sample_cs_gsh.h"
#include "copy4_cs_gsh.h"
#include "long_cs_gsh.h"
#include "longverts_cs_gsh.h"
#include "image_cs_gsh.h"
#include "longimage_cs_gsh.h"
#include "post_cs_gsh.h"
#include "packed_cs_gsh.h"
#include "shared_cs_gsh.h"
#include "args_cs_gsh.h"
#include "table_cs_gsh.h"
#include "tableubo_cs_gsh.h"
#include "table256_cs_gsh.h"
#include "rg16f_cs_gsh.h"
#include "rg32f_cs_gsh.h"
#include "r32ui_cs_gsh.h"
#include "rgba32ui_cs_gsh.h"
#include "rgba8sn_cs_gsh.h"
#include "rgba8ui_cs_gsh.h"
#include "rgba8i_cs_gsh.h"
#include "rgba16ui_cs_gsh.h"
#include "rgba16i_cs_gsh.h"
#include "table_gsh.h"
#include "tableubog_gsh.h"

#define CS_STATE "fs:/vol/external01/gpu_suite.state"
#define CS_WORDS 64

static char g_cs_state[2048];   /* what the previous, unfinished run left */

static void cs_mark(const char *what, const char *name)
{
    FILE *f = fopen(CS_STATE, "a");
    if (f) {
        fprintf(f, "%s %s\n", what, name);
        fclose(f);
    }
}

static bool cs_begin(const char *name)
{
    char started[64], ended[64];
    snprintf(started, sizeof(started), "start %s\n", name);
    snprintf(ended, sizeof(ended), "end %s\n", name);
    begin_test("%s", name);
    if (SDL_strstr(g_cs_state, started) && !SDL_strstr(g_cs_state, ended)) {
        skip("hung the previous run");
        return false;
    }
    cs_mark("start", name);
    return true;
}

static SDL_GPUComputePipeline *cs_pipe(const unsigned char *code, size_t len, Uint32 nsamp, Uint32 nro, Uint32 nrw, Uint32 nubo)
{
    SDL_GPUComputePipelineCreateInfo ci;
    SDL_zero(ci);
    ci.code = code;
    ci.code_size = len;
    ci.entrypoint = "main";
    ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    ci.num_samplers = nsamp;
    ci.num_readonly_storage_buffers = nro;
    ci.num_readwrite_storage_buffers = nrw;
    ci.num_uniform_buffers = nubo;
    ci.threadcount_x = 64;
    ci.threadcount_y = ci.threadcount_z = 1;
    SDL_GPUComputePipeline *p = SDL_CreateGPUComputePipeline(S.dev, &ci);
    if (!p) {
        fail("CreateComputePipeline: %s", SDL_GetError());
    }
    return p;
}

#define CS_PIPE(n, ns, nro, nrw, nubo) cs_pipe(n##_cs_gsh, n##_cs_gsh_len, ns, nro, nrw, nubo)

static SDL_GPUBuffer *cs_buffer(Uint32 extra, const Uint32 *data, Uint32 words)
{
    return mk_buffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE | extra, data, words * 4);
}

/* One pass with one dispatch. */
static void cs_run(SDL_GPUCommandBuffer *cb, SDL_GPUComputePipeline *p, SDL_GPUBuffer *const *rw, Uint32 nrw, bool cycle,
                   SDL_GPUBuffer *ro, Uint32 gx, Uint32 gy)
{
    SDL_GPUStorageBufferReadWriteBinding bind[2];
    SDL_zeroa(bind);
    for (Uint32 i = 0; i < nrw; i++) {
        bind[i].buffer = rw[i];
        bind[i].cycle = cycle;
    }
    SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, bind, nrw);
    SDL_BindGPUComputePipeline(cp, p);
    if (ro) {
        SDL_BindGPUComputeStorageBuffers(cp, 0, &ro, 1);
    }
    SDL_DispatchGPUCompute(cp, gx, gy, 1);
    SDL_EndGPUComputePass(cp);
}

static void cs_dispatch(SDL_GPUComputePipeline *p, SDL_GPUBuffer *rw, SDL_GPUBuffer *ro, Uint32 gx, Uint32 gy)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    cs_run(cb, p, &rw, 1, false, ro, gx, gy);
    submit_wait(cb);
}

static SDL_GPUTransferBuffer *cs_transfer(SDL_GPUTransferBufferUsage usage, Uint32 size)
{
    SDL_GPUTransferBufferCreateInfo ti;
    SDL_zero(ti);
    ti.usage = usage;
    ti.size = size;
    return SDL_CreateGPUTransferBuffer(S.dev, &ti);
}

/* Compares a buffer with `expected`, as the CPU sees it (native order). */
static void cs_expect(const char *what, SDL_GPUBuffer *b, Uint32 words, Uint32 (*expected)(Uint32))
{
    SDL_GPUTransferBuffer *tb = cs_transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, words * 4);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUBufferRegion src = {b, 0, words * 4};
    SDL_GPUTransferBufferLocation dst = {tb, 0};
    SDL_DownloadFromGPUBuffer(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    const Uint32 *v = (const Uint32 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
    Uint32 good = 0, first = words;
    for (Uint32 i = 0; i < words; i++) {
        if (v[i] == expected(i)) {
            good++;
        } else if (first == words) {
            first = i;
        }
    }
    if (first < words) {
        fail("%s: %u/%u, [%u]=%08x want %08x", what, (unsigned)good, (unsigned)words, (unsigned)first, (unsigned)v[first],
             (unsigned)expected(first));
    }
    SDL_UnmapGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
}

static Uint32 ex_fill(Uint32 i) { return i * 5u + 1u; }
static Uint32 ex_scale(Uint32 i) { return (i + 7u) * 3u + 11u; }
static Uint32 ex_chain(Uint32 i) { return ex_fill(i) * 2u + 1u; }
static Uint32 ex_old(Uint32 i) { return 0xA1B2C300u + i; }
static Uint32 ex_mixed(Uint32 i) { return i % 2 ? ex_old(i) : 0xCAFE0000u + i / 2; }
static Uint32 ex_upload(Uint32 i) { return i < 16 ? ex_old(i) : ex_fill(i); }
static Uint32 ex_a(Uint32 i) { return i + 1u; }
static Uint32 ex_b(Uint32 i) { return i + 1000u; }
static Uint32 ex_texel(Uint32 i) { return (i * 3u) | ((255u - i) << 8) | (128u << 16) | (255u << 24); }

static void cs_readback(void)
{
    if (cs_begin("C01 COMPUTE WRITE + READBACK")) {
        static Uint32 zero[256];
        SDL_GPUComputePipeline *p = CS_PIPE(fill, 0, 0, 1, 0);
        SDL_GPUBuffer *b = cs_buffer(0, zero, 256);
        if (p && b) {
            cs_dispatch(p, b, NULL, 4, 1);
            cs_expect("fill", b, 256, ex_fill);
        }
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", "C01 COMPUTE WRITE + READBACK");
    }
}

static void cs_uniform(void)
{
    if (cs_begin("C02 COMPUTE UNIFORM + READONLY 2D")) {
        static Uint32 in[512], zero[512];
        for (Uint32 i = 0; i < 512; i++) {
            in[i] = i + 7u;
        }
        SDL_GPUComputePipeline *p = CS_PIPE(scale, 0, 1, 1, 1);
        SDL_GPUBuffer *src = cs_buffer(0, in, 512), *out = cs_buffer(0, zero, 512);
        if (p && src && out) {
            const Uint32 mul_add[4] = {3, 11, 0, 0};
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_PushGPUComputeUniformData(cb, 0, mul_add, sizeof(mul_add));
            cs_run(cb, p, &out, 1, false, src, 2, 4);
            submit_wait(cb);
            cs_expect("scale", out, 512, ex_scale);
        }
        SDL_ReleaseGPUBuffer(S.dev, src);
        SDL_ReleaseGPUBuffer(S.dev, out);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", "C02 COMPUTE UNIFORM + READONLY 2D");
    }
}

static void cs_partial(const char *name)
{
    if (cs_begin(name)) {
        Uint32 old[CS_WORDS];
        for (Uint32 i = 0; i < CS_WORDS; i++) {
            old[i] = ex_old(i);
        }
        SDL_GPUComputePipeline *p = CS_PIPE(even, 0, 0, 1, 0);
        SDL_GPUBuffer *b = cs_buffer(0, old, CS_WORDS);
        if (p && b) {
            cs_dispatch(p, b, NULL, 1, 1);
            cs_expect("partial", b, CS_WORDS, ex_mixed);
        }
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", name);
    }
}

static void cs_two(void)
{
    if (cs_begin("C04 COMPUTE TWO BUFFERS + CYCLE")) {
        static Uint32 zero[CS_WORDS];
        SDL_GPUComputePipeline *p = CS_PIPE(two, 0, 0, 2, 0);
        SDL_GPUBuffer *b[2] = {cs_buffer(0, zero, CS_WORDS), cs_buffer(0, zero, CS_WORDS)};
        if (p && b[0] && b[1]) {
            for (int cycle = 0; cycle < 2; cycle++) {
                SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
                cs_run(cb, p, b, 2, cycle != 0, NULL, 1, 1);
                submit_wait(cb);
                cs_expect(cycle ? "A cycle" : "A", b[0], CS_WORDS, ex_a);
                cs_expect(cycle ? "B cycle" : "B", b[1], CS_WORDS, ex_b);
            }
        }
        SDL_ReleaseGPUBuffer(S.dev, b[0]);
        SDL_ReleaseGPUBuffer(S.dev, b[1]);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", "C04 COMPUTE TWO BUFFERS + CYCLE");
    }
}

/* Two passes of one command buffer: the second reads what the first wrote. */
static void cs_chain(const char *name)
{
    if (cs_begin(name)) {
        static Uint32 zero[256];
        SDL_GPUComputePipeline *fill = CS_PIPE(fill, 0, 0, 1, 0), *scale = CS_PIPE(scale, 0, 1, 1, 1);
        SDL_GPUBuffer *a = cs_buffer(0, zero, 256), *b = cs_buffer(0, zero, 256);
        if (fill && scale && a && b) {
            const Uint32 mul_add[4] = {2, 1, 0, 0};
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            cs_run(cb, fill, &a, 1, false, NULL, 4, 1);
            SDL_PushGPUComputeUniformData(cb, 0, mul_add, sizeof(mul_add));
            cs_run(cb, scale, &b, 1, false, a, 2, 2);
            submit_wait(cb);
            cs_expect("first", a, 256, ex_fill);
            cs_expect("second", b, 256, ex_chain);
        }
        SDL_ReleaseGPUBuffer(S.dev, a);
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, fill);
        SDL_ReleaseGPUComputePipeline(S.dev, scale);
        cs_mark("end", name);
    }
}

/* A CPU upload recorded after a dispatch in the same command buffer wins. */
static void cs_upload_after(const char *name)
{
    if (cs_begin(name)) {
        static Uint32 zero[CS_WORDS];
        SDL_GPUComputePipeline *p = CS_PIPE(fill, 0, 0, 1, 0);
        SDL_GPUBuffer *b = cs_buffer(0, zero, CS_WORDS);
        SDL_GPUTransferBuffer *tb = cs_transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 64);
        if (p && b && tb) {
            Uint32 *m = (Uint32 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
            for (Uint32 i = 0; i < 16; i++) {
                m[i] = ex_old(i);
            }
            SDL_UnmapGPUTransferBuffer(S.dev, tb);
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            cs_run(cb, p, &b, 1, false, NULL, 1, 1);
            SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
            SDL_GPUTransferBufferLocation src = {tb, 0};
            SDL_GPUBufferRegion dst = {b, 0, 64};
            SDL_UploadToGPUBuffer(cp, &src, &dst, false);
            SDL_EndGPUCopyPass(cp);
            submit_wait(cb);
            cs_expect("upload", b, CS_WORDS, ex_upload);
        }
        SDL_ReleaseGPUTransferBuffer(S.dev, tb);
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", name);
    }
}

static void cs_texture(void)
{
    if (cs_begin("C07 COMPUTE SAMPLES A TEXTURE")) {
        static Uint32 zero[CS_WORDS];
        Uint8 px[CS_WORDS * 4];
        for (int i = 0; i < CS_WORDS; i++) {
            px[i * 4] = (Uint8)(i * 3);
            px[i * 4 + 1] = (Uint8)(255 - i);
            px[i * 4 + 2] = 128;
            px[i * 4 + 3] = 255;
        }
        SDL_GPUTexture *t = mk_tex(8, 8, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, px, sizeof(px));
        SDL_GPUComputePipeline *p = CS_PIPE(sample, 1, 0, 1, 0);
        SDL_GPUBuffer *b = cs_buffer(0, zero, CS_WORDS);
        if (t && p && b) {
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GPUStorageBufferReadWriteBinding bind;
            SDL_zero(bind);
            bind.buffer = b;
            SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
            SDL_BindGPUComputePipeline(cp, p);
            SDL_GPUTextureSamplerBinding ts = {t, g_samp_nearest};
            SDL_BindGPUComputeSamplers(cp, 0, &ts, 1);
            SDL_DispatchGPUCompute(cp, 1, 1, 1);
            SDL_EndGPUComputePass(cp);
            submit_wait(cb);
            cs_expect("texels", b, CS_WORDS, ex_texel);
        }
        SDL_ReleaseGPUTexture(S.dev, t);
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", "C07 COMPUTE SAMPLES A TEXTURE");
    }
}

/* Each frame: compute writes the vertices (colors from a uniform), a render pass of the same command buffer draws them. */
static void cs_frames(const char *name, int frames)
{
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[96 * 7];
    SDL_GPUComputePipeline *cp = CS_PIPE(verts, 0, 0, 1, 1);
    SDL_GPUGraphicsPipeline *gp = col_pipe();
    SDL_GPUBuffer *vb = cs_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, zero, 96 * 7);
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    for (int f = 0; cp && gp && vb && rt && f < frames && S.cur->pass; f++) {
        const int red = f % 2;
        const float colors[8] = {red ? 1.0f : 0.0f, red ? 0.0f : 1.0f, 0, 1, 0, 0, 1, 1};
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_PushGPUComputeUniformData(cb, 0, colors, sizeof(colors));
        cs_run(cb, cp, &vb, 1, true, NULL, 2, 1);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
        SDL_BindGPUGraphicsPipeline(rp, gp);
        SDL_GPUBufferBinding bb = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
        push_identity(cb);
        push_tint(cb, 1, 1, 1, 1);
        SDL_DrawGPUPrimitives(rp, 96, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        if (f % 20 == 0 || f == frames - 1) {
            Uint8 *img = download_rt(rt, RT_W, RT_H);
            if (img) {
                CK(near_px(img, RT_W, 20, 64, red ? 255 : 0, red ? 0 : 255, 0, 3), "frame %d: wrong color on the left", f);
                CK(near_px(img, RT_W, 108, 64, 0, 0, 255, 3), "frame %d: wrong color on the right", f);
                SDL_free(img);
            }
        }
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUComputePipeline(S.dev, cp);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, gp);
    cs_mark("end", name);
}

#define LONG_WORDS  65536u
#define LONG_ITERS  2048u
#define LONG_SEED   5u

static Uint32 ex_long(Uint32 i)
{
    static Uint32 mul, add;
    if (!mul) {
        mul = 1;
        for (Uint32 k = 0; k < LONG_ITERS; k++) {
            mul *= 1664525u;
            add = add * 1664525u + 1013904223u;
        }
    }
    return (i + LONG_SEED) * mul + add;
}

static Uint32 ex_vec(Uint32 i) { return 0x5A010200u + i; }
static Uint32 ex_long_upload(Uint32 i) { return i < 16 ? ex_old(i) : ex_long(i); }

static void cs_long(SDL_GPUCommandBuffer *cb, SDL_GPUComputePipeline *p, SDL_GPUBuffer *b)
{
    const Uint32 u[4] = {LONG_SEED, LONG_ITERS, 0, 0};
    SDL_PushGPUComputeUniformData(cb, 0, u, sizeof(u));
    cs_run(cb, p, &b, 1, false, NULL, LONG_WORDS / 64, 1);
}

static void cs_copy4(SDL_GPUCommandBuffer *cb, SDL_GPUComputePipeline *p, SDL_GPUBuffer *out, SDL_GPUBuffer *in, Uint32 words)
{
    const Uint32 u[4] = {words, 0, 0, 0};
    SDL_PushGPUComputeUniformData(cb, 0, u, sizeof(u));
    cs_run(cb, p, &out, 1, false, in, (words / 4 + 63) / 64, 1);
}

static void cs_vectors(void)
{
    if (cs_begin("C09 COMPUTE READS VEC4")) {
        static Uint32 in[68], zero[68];
        for (Uint32 i = 0; i < 68; i++) {
            in[i] = ex_vec(i);
        }
        SDL_GPUComputePipeline *p = CS_PIPE(copy4, 0, 1, 1, 1);
        SDL_GPUBuffer *a = cs_buffer(0, in, 68), *b = cs_buffer(0, zero, 68);
        if (p && a && b) {
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            cs_copy4(cb, p, b, a, 68);
            submit_wait(cb);
            cs_expect("vec4", b, 68, ex_vec);
        }
        SDL_ReleaseGPUBuffer(S.dev, a);
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", "C09 COMPUTE READS VEC4");
    }
}

/* A second dispatch of the same command buffer reads what the long one wrote. */
static void cs_long_chain(void)
{
    if (cs_begin("C11 LONG COMPUTE THEN COMPUTE")) {
        static Uint32 zero[LONG_WORDS];
        SDL_GPUComputePipeline *slow = CS_PIPE(long, 0, 0, 1, 1), *copy = CS_PIPE(copy4, 0, 1, 1, 1);
        SDL_GPUBuffer *a = cs_buffer(0, zero, LONG_WORDS), *b = cs_buffer(0, zero, LONG_WORDS);
        for (int i = 0; slow && copy && a && b && i < 4; i++) {
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            cs_long(cb, slow, a);
            cs_copy4(cb, copy, b, a, LONG_WORDS);
            submit_wait(cb);
            cs_expect("first", a, LONG_WORDS, ex_long);
            cs_expect("second", b, LONG_WORDS, ex_long);
        }
        SDL_ReleaseGPUBuffer(S.dev, a);
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, slow);
        SDL_ReleaseGPUComputePipeline(S.dev, copy);
        cs_mark("end", "C11 LONG COMPUTE THEN COMPUTE");
    }
}

/* A CPU upload recorded after the long dispatch wins: the driver has to wait there. */
static void cs_long_upload(void)
{
    if (cs_begin("C12 LONG COMPUTE THEN CPU UPLOAD")) {
        static Uint32 zero[LONG_WORDS];
        SDL_GPUComputePipeline *p = CS_PIPE(long, 0, 0, 1, 1);
        SDL_GPUBuffer *b = cs_buffer(0, zero, LONG_WORDS);
        SDL_GPUTransferBuffer *tb = cs_transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 64);
        if (p && b && tb) {
            Uint32 *m = (Uint32 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
            for (Uint32 i = 0; i < 16; i++) {
                m[i] = ex_old(i);
            }
            SDL_UnmapGPUTransferBuffer(S.dev, tb);
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            cs_long(cb, p, b);
            SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
            SDL_GPUTransferBufferLocation src = {tb, 0};
            SDL_GPUBufferRegion dst = {b, 0, 64};
            SDL_UploadToGPUBuffer(cp, &src, &dst, false);
            SDL_EndGPUCopyPass(cp);
            submit_wait(cb);
            cs_expect("upload", b, LONG_WORDS, ex_long_upload);
        }
        SDL_ReleaseGPUTransferBuffer(S.dev, tb);
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUComputePipeline(S.dev, p);
        cs_mark("end", "C12 LONG COMPUTE THEN CPU UPLOAD");
    }
}

/* Each frame: the long kernel writes the vertices and a render pass of the same command buffer draws them. */
static void cs_long_frames(void)
{
    const char *name = "C13 LONG COMPUTE THEN DRAW, 30 FRAMES";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[96 * 7 + LONG_WORDS];
    SDL_GPUComputePipeline *cp = CS_PIPE(longverts, 0, 0, 1, 1);
    SDL_GPUGraphicsPipeline *gp = col_pipe();
    SDL_GPUBuffer *vb = cs_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, zero, 96 * 7 + LONG_WORDS);
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    for (int f = 0; cp && gp && vb && rt && f < 30 && S.cur->pass; f++) {
        const int red = f % 2;
        struct { float a[4], b[4]; Uint32 p[4]; } u = {{red ? 1.0f : 0.0f, red ? 0.0f : 1.0f, 0, 1}, {0, 0, 1, 1}, {LONG_ITERS}};
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_PushGPUComputeUniformData(cb, 0, &u, sizeof(u));
        cs_run(cb, cp, &vb, 1, true, NULL, LONG_WORDS / 64, 1);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
        SDL_BindGPUGraphicsPipeline(rp, gp);
        SDL_GPUBufferBinding bb = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
        push_identity(cb);
        push_tint(cb, 1, 1, 1, 1);
        SDL_DrawGPUPrimitives(rp, 96, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, RT_W, RT_H);
        if (img) {
            CK(near_px(img, RT_W, 20, 64, red ? 255 : 0, red ? 0 : 255, 0, 3), "frame %d: wrong color on the left", f);
            CK(near_px(img, RT_W, 108, 64, 0, 0, 255, 3), "frame %d: wrong color on the right", f);
            SDL_free(img);
        }
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUComputePipeline(S.dev, cp);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, gp);
    cs_mark("end", name);
}

#define IMG_W 64

static SDL_GPUComputePipeline *cs_image_pipe(const unsigned char *code, size_t len, Uint32 nubo)
{
    SDL_GPUComputePipelineCreateInfo ci;
    SDL_zero(ci);
    ci.code = code;
    ci.code_size = len;
    ci.entrypoint = "main";
    ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    ci.num_readwrite_storage_textures = 1;
    ci.num_uniform_buffers = nubo;
    ci.threadcount_x = ci.threadcount_y = 8;
    ci.threadcount_z = 1;
    SDL_GPUComputePipeline *p = SDL_CreateGPUComputePipeline(S.dev, &ci);
    if (!p) {
        fail("CreateComputePipeline: %s", SDL_GetError());
    }
    return p;
}

static void cs_write_image(SDL_GPUCommandBuffer *cb, SDL_GPUComputePipeline *p, SDL_GPUTexture *t)
{
    SDL_GPUStorageTextureReadWriteBinding bind;
    SDL_zero(bind);
    bind.texture = t;
    SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, &bind, 1, NULL, 0);
    SDL_BindGPUComputePipeline(cp, p);
    SDL_DispatchGPUCompute(cp, IMG_W / 8, IMG_W / 8, 1);
    SDL_EndGPUComputePass(cp);
}

/* A full image write, then a long one of the left half only: the rest of the image stays. */
static void cs_image(void)
{
    const char *name = "C10 COMPUTE WRITES AN IMAGE";
    if (!cs_begin(name)) {
        return;
    }
    SDL_GPUComputePipeline *grad = cs_image_pipe(image_cs_gsh, image_cs_gsh_len, 0);
    SDL_GPUComputePipeline *half = cs_image_pipe(longimage_cs_gsh, longimage_cs_gsh_len, 1);
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    ti.width = ti.height = IMG_W;
    ti.layer_count_or_depth = ti.num_levels = 1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    for (int step = 0; grad && half && t && step < 2; step++) {
        const Uint32 u[4] = {LONG_ITERS * 4, 0, 0, 0};
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof(u));
        cs_write_image(cb, step ? half : grad, t);
        submit_wait(cb);
        Uint8 *img = download_rt(t, IMG_W, IMG_W);
        if (img) {
            Uint32 good = 0;
            for (int y = 0; y < IMG_W; y++) {
                for (int x = 0; x < IMG_W; x++) {
                    const bool left = step && x < IMG_W / 2;
                    good += near_px(img, IMG_W, x, y, left ? 255 : x, left ? 0 : y, left ? 255 : 64, 1);
                }
            }
            CK(good == IMG_W * IMG_W, "%s write: %u/%u texels", step ? "half" : "full", (unsigned)good, IMG_W * IMG_W);
            SDL_free(img);
        }
    }
    S.cur->thumb = t;
    SDL_ReleaseGPUComputePipeline(S.dev, grad);
    SDL_ReleaseGPUComputePipeline(S.dev, half);
    cs_mark("end", name);
}

static Uint32 ex_new(Uint32 i) { return 0x77000000u + i; }

static void cs_upload(SDL_GPUCommandBuffer *cb, SDL_GPUTransferBuffer *tb, SDL_GPUBuffer *b, Uint32 size, bool cycle)
{
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation src = {tb, 0};
    SDL_GPUBufferRegion dst = {b, 0, size};
    SDL_UploadToGPUBuffer(cp, &src, &dst, cycle);
    SDL_EndGPUCopyPass(cp);
}

static SDL_GPUTransferBuffer *cs_filled(Uint32 words, Uint32 (*value)(Uint32))
{
    SDL_GPUTransferBuffer *tb = cs_transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, words * 4);
    Uint32 *m = (Uint32 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
    for (Uint32 i = 0; i < words; i++) {
        m[i] = value(i);
    }
    SDL_UnmapGPUTransferBuffer(S.dev, tb);
    return tb;
}

/* In one command buffer: a dispatch reads a buffer, the CPU uploads over it, another dispatch reads it again. The long kernel
 * in front keeps the GPU busy, so the first read has not happened when the upload is recorded. */
static void cs_read_then_upload(void)
{
    const char *name = "C14 COMPUTE READS, THEN CPU UPLOAD";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[LONG_WORDS], old[68];
    for (Uint32 i = 0; i < 68; i++) {
        old[i] = ex_vec(i);
    }
    SDL_GPUComputePipeline *slow = CS_PIPE(long, 0, 0, 1, 1), *copy = CS_PIPE(copy4, 0, 1, 1, 1);
    SDL_GPUTransferBuffer *tb = cs_filled(68, ex_new);
    for (int cycle = 0; slow && copy && tb && cycle < 2; cycle++) {
        SDL_GPUBuffer *x = cs_buffer(0, zero, LONG_WORDS), *a = cs_buffer(0, old, 68), *b = cs_buffer(0, zero, 68),
                      *c = cs_buffer(0, zero, 68);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        cs_long(cb, slow, x);
        cs_copy4(cb, copy, b, a, 68);
        cs_upload(cb, tb, a, 68 * 4, cycle != 0);
        cs_copy4(cb, copy, c, a, 68);
        submit_wait(cb);
        cs_expect(cycle ? "cycle, before" : "before", b, 68, ex_vec);
        cs_expect(cycle ? "cycle, after" : "after", c, 68, ex_new);
        SDL_ReleaseGPUBuffer(S.dev, x);
        SDL_ReleaseGPUBuffer(S.dev, a);
        SDL_ReleaseGPUBuffer(S.dev, b);
        SDL_ReleaseGPUBuffer(S.dev, c);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUComputePipeline(S.dev, slow);
    SDL_ReleaseGPUComputePipeline(S.dev, copy);
    cs_mark("end", name);
}

/* A full upload with `cycle` over a buffer a long dispatch is still writing must not stall the CPU; a partial one has to. */
static void cs_cycle_upload(void)
{
    const char *name = "C15 UPLOAD WITH CYCLE AFTER COMPUTE";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[LONG_WORDS];
    SDL_GPUComputePipeline *slow = CS_PIPE(long, 0, 0, 1, 1), *copy = CS_PIPE(copy4, 0, 1, 1, 1);
    SDL_GPUTransferBuffer *full = cs_filled(LONG_WORDS, ex_new), *part = cs_filled(16, ex_old);
    for (int partial = 0; slow && copy && full && part && partial < 2; partial++) {
        SDL_GPUBuffer *a = cs_buffer(0, zero, LONG_WORDS), *c = cs_buffer(0, zero, LONG_WORDS);
        SDL_GPUCommandBuffer *first = SDL_AcquireGPUCommandBuffer(S.dev);
        cs_long(first, slow, a);
        SDL_SubmitGPUCommandBuffer(first);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        const Uint64 t0 = SDL_GetTicksNS();
        cs_upload(cb, partial ? part : full, a, partial ? 64 : LONG_WORDS * 4, true);
        const double ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
        cs_copy4(cb, copy, c, a, LONG_WORDS);
        submit_wait(cb);
        SDL_Log("C15 %s upload with cycle: %.2f ms of CPU", partial ? "partial" : "full", ms);
        cs_expect(partial ? "partial" : "full", c, LONG_WORDS, partial ? ex_long_upload : ex_new);
        if (!partial) {
            CK(ms < 8.0, "full upload with cycle took %.2f ms: the CPU waited for compute", ms);
        }
        SDL_ReleaseGPUBuffer(S.dev, a);
        SDL_ReleaseGPUBuffer(S.dev, c);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, full);
    SDL_ReleaseGPUTransferBuffer(S.dev, part);
    SDL_ReleaseGPUComputePipeline(S.dev, slow);
    SDL_ReleaseGPUComputePipeline(S.dev, copy);
    cs_mark("end", name);
}

#define POST_W 1024

/* The post-process case, in one command buffer: draw (heavily) to a texture, compute reads it, the result is drawn again. */
static void cs_post_process(void)
{
    const char *name = "C16 DRAW, COMPUTE POST-PROCESS, DRAW";
    if (!cs_begin(name)) {
        return;
    }
    Vtx v[12];
    for (int i = 0; i < 12; i++) {
        static const float xy[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
        v[i].x = xy[i % 6][0];
        v[i].y = xy[i % 6][1];
        v[i].z = 0.5f;
        v[i].r = i < 6 ? 1.0f : 0.0f;   /* first quad red, second green */
        v[i].g = i < 6 ? 0.0f : 1.0f;
        v[i].b = 0.0f;
        v[i].a = 1.0f;
    }
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUGraphicsPipeline *gp = col_pipe();
    SDL_GPUComputePipeline *post;
    {
        SDL_GPUComputePipelineCreateInfo ci;
        SDL_zero(ci);
        ci.code = post_cs_gsh;
        ci.code_size = post_cs_gsh_len;
        ci.entrypoint = "main";
        ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
        ci.num_samplers = 1;
        ci.num_readwrite_storage_textures = 1;
        ci.threadcount_x = ci.threadcount_y = 8;
        ci.threadcount_z = 1;
        post = SDL_CreateGPUComputePipeline(S.dev, &ci);
    }
    SDL_GPUTexture *scene = mk_rt(POST_W, POST_W, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTexture *out = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    ti.width = ti.height = POST_W;
    ti.layer_count_or_depth = ti.num_levels = 1;
    SDL_GPUTexture *processed = SDL_CreateGPUTexture(S.dev, &ti);
    CK(post && processed, "no post-process pipeline or texture: %s", SDL_GetError());
    for (int f = 0; vb && gp && post && scene && out && processed && f < 4 && S.cur->pass; f++) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, scene, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, gp);
        SDL_GPUBufferBinding bb = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
        push_identity(cb);
        push_tint(cb, 1, 1, 1, 1);
        SDL_DrawGPUPrimitives(rp, 6, 150, 0, 0);   /* 150 layers of red, and green on top: it takes a while */
        SDL_DrawGPUPrimitives(rp, 6, 1, 6, 0);
        SDL_EndGPURenderPass(rp);
        SDL_GPUStorageTextureReadWriteBinding bind;
        SDL_zero(bind);
        bind.texture = processed;
        SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, &bind, 1, NULL, 0);
        SDL_BindGPUComputePipeline(cp, post);
        SDL_GPUTextureSamplerBinding ts = {scene, g_samp_nearest};
        SDL_BindGPUComputeSamplers(cp, 0, &ts, 1);
        SDL_DispatchGPUCompute(cp, POST_W / 8, POST_W / 8, 1);
        SDL_EndGPUComputePass(cp);
        SDL_GPUBlitInfo blit;
        SDL_zero(blit);
        blit.source.texture = processed;
        blit.source.w = blit.source.h = POST_W;
        blit.destination.texture = out;
        blit.destination.w = RT_W;
        blit.destination.h = RT_H;
        SDL_BlitGPUTexture(cb, &blit);
        submit_wait(cb);
        Uint8 *img = download_rt(out, RT_W, RT_H);
        if (img) {   /* green, rotated (r, g, b) -> (g, b, r): red */
            CK(near_px(img, RT_W, 20, 20, 255, 0, 0, 3) && near_px(img, RT_W, 100, 100, 255, 0, 0, 3),
               "frame %d: compute did not see the finished drawing", f);
            SDL_free(img);
        }
    }
    S.cur->thumb = out;
    SDL_ReleaseGPUTexture(S.dev, scene);
    SDL_ReleaseGPUTexture(S.dev, processed);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUComputePipeline(S.dev, post);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, gp);
    cs_mark("end", name);
}

/* A color packed in a uint by compute: the GPU reads the bytes of the word from the most significant one, the reverse of a PC.
 * 0xffff0000 is yellow here and blue there. */
static void cs_packed_order(void)
{
    const char *name = "C17 PACKED BYTES ARE BIG-ENDIAN";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[6 * 4];
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.layout = 4;
    SDL_GPUGraphicsPipeline *gp = mk_pipe(&c);
    SDL_GPUComputePipeline *p = CS_PIPE(packed, 0, 0, 1, 0);
    SDL_GPUBuffer *vb = cs_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, zero, 6 * 4);
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (gp && p && vb && rt) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        cs_run(cb, p, &vb, 1, false, NULL, 1, 1);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, gp);
        SDL_GPUBufferBinding bb = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
        push_identity(cb);
        push_tint(cb, 1, 1, 1, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, RT_W, RT_H);
        if (img) {
            CK(near_px(img, RT_W, RT_W / 2, RT_H / 2, 255, 255, 0, 3), "the packed color is not yellow");
            SDL_free(img);
        }
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, gp);
    cs_mark("end", name);
}

/* Two quads: red on the left half, green on the right half. */
static const Vtx g_halves[12] = {
    {-1, -1, 0, 1, 0, 0, 1}, {0, -1, 0, 1, 0, 0, 1}, {0, 1, 0, 1, 0, 0, 1},
    {-1, -1, 0, 1, 0, 0, 1}, {0, 1, 0, 1, 0, 0, 1}, {-1, 1, 0, 1, 0, 0, 1},
    {0, -1, 0, 0, 1, 0, 1}, {1, -1, 0, 0, 1, 0, 1}, {1, 1, 0, 0, 1, 0, 1},
    {0, -1, 0, 0, 1, 0, 1}, {1, 1, 0, 0, 1, 0, 1}, {0, 1, 0, 0, 1, 0, 1},
};

static SDL_GPURenderPass *cs_halves_pass(SDL_GPUCommandBuffer *cb, SDL_GPUTexture *rt, SDL_GPUGraphicsPipeline *gp,
                                         SDL_GPUBuffer *vb)
{
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, gp);
    SDL_GPUBufferBinding bb = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
    push_identity(cb);
    push_tint(cb, 1, 1, 1, 1);
    return rp;
}

static void cs_check_halves(const char *what, SDL_GPUTexture *rt, bool left, bool right)
{
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CK(near_px(img, RT_W, RT_W / 4, RT_H / 2, left ? 255 : 0, 0, 0, 3), "%s: wrong left half", what);
        CK(near_px(img, RT_W, 3 * RT_W / 4, RT_H / 2, 0, right ? 255 : 0, 0, 3), "%s: wrong right half", what);
        SDL_free(img);
    }
}

static void cs_indirect_draw(void)
{
    const char *name = "C18 INDIRECT DRAW, CPU ARGUMENTS";
    if (!cs_begin(name)) {
        return;
    }
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    SDL_GPUGraphicsPipeline *gp = mk_pipe(&c);
    /* a skipped command (no instances) followed by two draws, and an indexed one with a vertex offset */
    static const SDL_GPUIndirectDrawCommand draws[3] = {{6, 0, 0, 0}, {6, 1, 0, 0}, {6, 1, 6, 0}};
    static const SDL_GPUIndexedIndirectDrawCommand indexed = {6, 1, 0, 6, 0};
    static const Uint16 indices[6] = {0, 1, 2, 3, 4, 5};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, g_halves, sizeof(g_halves));
    SDL_GPUBuffer *ib = mk_buffer(SDL_GPU_BUFFERUSAGE_INDEX, indices, sizeof(indices));
    SDL_GPUBuffer *args = mk_buffer(SDL_GPU_BUFFERUSAGE_INDIRECT, draws, sizeof(draws));
    SDL_GPUBuffer *iargs = mk_buffer(SDL_GPU_BUFFERUSAGE_INDIRECT, &indexed, sizeof(indexed));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (gp && vb && ib && args && iargs && rt) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = cs_halves_pass(cb, rt, gp, vb);
        SDL_DrawGPUPrimitivesIndirect(rp, args, 0, 3);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        cs_check_halves("draws", rt, true, true);
        cb = SDL_AcquireGPUCommandBuffer(S.dev);
        rp = cs_halves_pass(cb, rt, gp, vb);
        SDL_GPUBufferBinding bi = {ib, 0};
        SDL_BindGPUIndexBuffer(rp, &bi, SDL_GPU_INDEXELEMENTSIZE_16BIT);
        SDL_DrawGPUIndexedPrimitivesIndirect(rp, iargs, 0, 1);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        cs_check_halves("indexed draw", rt, false, true);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUBuffer(S.dev, ib);
    SDL_ReleaseGPUBuffer(S.dev, args);
    SDL_ReleaseGPUBuffer(S.dev, iargs);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, gp);
    cs_mark("end", name);
}

static void cs_indirect_dispatch(void)
{
    const char *name = "C19 INDIRECT DISPATCH, CPU ARGUMENTS";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[CS_WORDS * 2];
    static const SDL_GPUIndirectDispatchCommand cmd = {2, 1, 1};
    SDL_GPUComputePipeline *p = CS_PIPE(fill, 0, 0, 1, 0);
    SDL_GPUBuffer *out = cs_buffer(0, zero, CS_WORDS * 2);
    SDL_GPUBuffer *args = mk_buffer(SDL_GPU_BUFFERUSAGE_INDIRECT, &cmd, sizeof(cmd));
    if (p && out && args) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUStorageBufferReadWriteBinding bind = {out, false};
        SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
        SDL_BindGPUComputePipeline(cp, p);
        SDL_DispatchGPUComputeIndirect(cp, args, 0);
        SDL_EndGPUComputePass(cp);
        submit_wait(cb);
        cs_expect("indirect dispatch", out, CS_WORDS * 2, ex_fill);
    }
    SDL_ReleaseGPUBuffer(S.dev, out);
    SDL_ReleaseGPUBuffer(S.dev, args);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    cs_mark("end", name);
}

static Uint32 ex_args(Uint32 i)
{
    static const Uint32 a[8] = {2, 1, 1, 0, 6, 1, 6, 0};
    return a[i];
}

/* The arguments of a dispatch and of a draw written by compute, and used in the same command buffer. */
static void cs_indirect_gpu(void)
{
    const char *name = "C20 INDIRECT ARGUMENTS FROM COMPUTE";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[CS_WORDS * 2];
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    SDL_GPUGraphicsPipeline *gp = mk_pipe(&c);
    SDL_GPUComputePipeline *ap = CS_PIPE(args, 0, 0, 1, 0);
    SDL_GPUComputePipeline *p = CS_PIPE(fill, 0, 0, 1, 0);
    SDL_GPUBuffer *args = cs_buffer(SDL_GPU_BUFFERUSAGE_INDIRECT, zero, 8);
    SDL_GPUBuffer *out = cs_buffer(0, zero, CS_WORDS * 2);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, g_halves, sizeof(g_halves));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (gp && ap && p && args && out && vb && rt) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        cs_run(cb, ap, &args, 1, false, NULL, 1, 1);
        SDL_GPUStorageBufferReadWriteBinding bind = {out, false};
        SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, NULL, 0, &bind, 1);
        SDL_BindGPUComputePipeline(cp, p);
        SDL_DispatchGPUComputeIndirect(cp, args, 0);
        SDL_EndGPUComputePass(cp);
        SDL_GPURenderPass *rp = cs_halves_pass(cb, rt, gp, vb);
        SDL_DrawGPUPrimitivesIndirect(rp, args, 16, 1);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        cs_expect("arguments", args, 8, ex_args);
        cs_expect("dispatch", out, CS_WORDS * 2, ex_fill);
        cs_check_halves("draw", rt, false, true);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, args);
    SDL_ReleaseGPUBuffer(S.dev, out);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUComputePipeline(S.dev, ap);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, gp);
    cs_mark("end", name);
}

/* A CPU upload onto a buffer compute wrote makes the driver wait in the middle of the command buffer: a dispatch follows. */
static void cs_dispatch_after_wait(void)
{
    const char *name = "C22 DISPATCH AFTER MID-CB WAIT";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[CS_WORDS * 2];
    SDL_GPUComputePipeline *p = CS_PIPE(fill, 0, 0, 1, 0);
    SDL_GPUBuffer *tmp = cs_buffer(0, zero, CS_WORDS);
    SDL_GPUBuffer *out = cs_buffer(0, zero, CS_WORDS * 2);
    SDL_GPUTransferBuffer *tb = cs_transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, CS_WORDS * 4);
    if (p && tmp && out && tb) {
        SDL_memset(SDL_MapGPUTransferBuffer(S.dev, tb, false), 0, CS_WORDS * 4);
        SDL_UnmapGPUTransferBuffer(S.dev, tb);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        cs_run(cb, p, &tmp, 1, false, NULL, 1, 1);
        cs_upload(cb, tb, tmp, CS_WORDS * 4, false);
        cs_run(cb, p, &out, 1, false, NULL, 2, 1);
        submit_wait(cb);
        cs_expect("after wait", out, CS_WORDS * 2, ex_fill);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUBuffer(S.dev, tmp);
    SDL_ReleaseGPUBuffer(S.dev, out);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    cs_mark("end", name);
}

static Uint32 ex_shared(Uint32 i) { return (63u - i) * 3u + 7u; }

static void cs_shared(void)
{
    const char *name = "C21 SHARED MEMORY AND BARRIER";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[CS_WORDS];
    SDL_GPUComputePipeline *p = CS_PIPE(shared, 0, 0, 1, 0);
    SDL_GPUBuffer *out = cs_buffer(0, zero, CS_WORDS);
    if (p && out) {
        cs_dispatch(p, out, NULL, 1, 1);
        cs_expect("shared", out, CS_WORDS, ex_shared);
    }
    SDL_ReleaseGPUBuffer(S.dev, out);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    cs_mark("end", name);
}

static Uint32 ex_table(Uint32 i)
{
    static const Uint32 a[8] = {5, 9, 2, 7, 0x80000001u, 3, 8, 1};
    return a[i & 7u];
}

static Uint32 ex_table_add(Uint32 i) { return ex_table(i) + 1000u; }

/* The compiler keeps constant arrays in a hidden uniform block that the driver fills. */
static void cs_constants(const char *name, bool with_uniform)
{
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[CS_WORDS];
    SDL_GPUComputePipeline *p = with_uniform ? CS_PIPE(tableubo, 0, 0, 1, 1) : CS_PIPE(table, 0, 0, 1, 0);
    SDL_GPUBuffer *out = cs_buffer(0, zero, CS_WORDS);
    if (p && out) {
        static const Uint32 add[4] = {1000, 0, 0, 0};
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        if (with_uniform) {
            SDL_PushGPUComputeUniformData(cb, 0, add, sizeof(add));
        }
        cs_run(cb, p, &out, 1, false, NULL, 1, 1);
        submit_wait(cb);
        cs_expect("table", out, CS_WORDS, with_uniform ? ex_table_add : ex_table);
    }
    SDL_ReleaseGPUBuffer(S.dev, out);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    cs_mark("end", name);
}

static Uint32 ex_table256(Uint32 i) { return i * 7u + 3u; }

static void cs_big_constants(void)
{
    const char *name = "C25 CONSTANT ARRAY OF 256";
    if (!cs_begin(name)) {
        return;
    }
    static Uint32 zero[256];
    SDL_GPUComputePipeline *p = CS_PIPE(table256, 0, 0, 1, 0);
    SDL_GPUBuffer *out = cs_buffer(0, zero, 256);
    if (p && out) {
        cs_dispatch(p, out, NULL, 4, 1);
        cs_expect("table", out, 256, ex_table256);
    }
    SDL_ReleaseGPUBuffer(S.dev, out);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    cs_mark("end", name);
}

/* The bits of a half float, for values a half holds exactly. */
static Uint16 cs_half(float f)
{
    union { float f; Uint32 u; } v = {f};
    if (f == 0.0f) {
        return 0;
    }
    return (Uint16)(((v.u >> 16) & 0x8000u) | ((((v.u >> 23) & 0xffu) - 112u) << 10) | ((v.u >> 13) & 0x3ffu));
}

static Uint32 cs_fbits(float f)
{
    union { float f; Uint32 u; } v = {f};
    return v.u;
}

#define FMT_W 16

/* One writable format: the texels as the CPU reads them after a download. */
static void cs_format(const char *name, const unsigned char *code, size_t len, SDL_GPUTextureFormat fmt, Uint32 texel)
{
    if (!cs_begin(name)) {
        return;
    }
    SDL_GPUComputePipeline *p = cs_image_pipe(code, len, 0);
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = fmt;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    ti.width = ti.height = FMT_W;
    ti.layer_count_or_depth = ti.num_levels = 1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    SDL_GPUTransferBuffer *tb = cs_transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, FMT_W * FMT_W * texel);
    if (!t) {
        fail("CreateTexture: %s", SDL_GetError());
    } else if (p && tb) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUStorageTextureReadWriteBinding bind;
        SDL_zero(bind);
        bind.texture = t;
        SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, &bind, 1, NULL, 0);
        SDL_BindGPUComputePipeline(cp, p);
        SDL_DispatchGPUCompute(cp, FMT_W / 8, FMT_W / 8, 1);
        SDL_EndGPUComputePass(cp);
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTextureRegion src;
        SDL_zero(src);
        src.texture = t;
        src.w = src.h = FMT_W;
        src.d = 1;
        SDL_GPUTextureTransferInfo dst = {tb, 0, FMT_W, FMT_W};
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);
        submit_wait(cb);
        const Uint8 *m = (const Uint8 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
        Uint32 good = 0, got[4] = {0}, want[4] = {0};
        for (Uint32 y = 0; y < FMT_W; y++) {
            for (Uint32 x = 0; x < FMT_W; x++) {
                Uint32 e[4] = {0}, v[4] = {0};
                if (fmt == SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT) {
                    Uint16 h[2] = {cs_half((float)x), cs_half((float)y + 0.5f)};
                    SDL_memcpy(e, h, sizeof(h));
                } else if (fmt == SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT) {
                    e[0] = cs_fbits((float)x * 1.25f);
                    e[1] = cs_fbits(-(float)y);
                } else if (fmt == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_SNORM || fmt == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UINT ||
                           fmt == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_INT) {
                    const bool sn = fmt == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_SNORM;
                    const bool in = fmt == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_INT;
                    const Uint8 b[4] = {(Uint8)(sn ? x * 8 : x), (Uint8)(sn ? -(int)(y * 8) : in ? -(int)y : (int)y),
                                        (Uint8)(sn ? -127 : in ? -128 : 200), (Uint8)(sn || in ? 127 : 255)};
                    SDL_memcpy(e, b, sizeof(b));
                } else if (fmt == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT || fmt == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_INT) {
                    const bool in = fmt == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_INT;
                    const Uint16 h[4] = {(Uint16)(x * 1000), (Uint16)(in ? -(int)(y * 1000) : (int)y),
                                         (Uint16)(in ? -32768 : 0xaabb), (Uint16)(in ? 32767 : 65535)};
                    SDL_memcpy(e, h, sizeof(h));
                } else if (fmt == SDL_GPU_TEXTUREFORMAT_R32_UINT) {
                    e[0] = 0x01020000u + y * 100u + x;
                } else {
                    e[0] = x;
                    e[1] = y;
                    e[2] = 0xaabbccddu;
                    e[3] = x * y;
                }
                SDL_memcpy(v, m + (y * FMT_W + x) * texel, texel);
                if (SDL_memcmp(v, e, texel) == 0) {
                    good++;
                } else if (good == y * FMT_W + x) {   /* the first bad one */
                    SDL_memcpy(got, v, sizeof(got));
                    SDL_memcpy(want, e, sizeof(want));
                }
            }
        }
        CK(good == FMT_W * FMT_W, "%u/256, got %08x %08x %08x want %08x %08x %08x", (unsigned)good, (unsigned)got[0],
           (unsigned)got[1], (unsigned)got[2], (unsigned)want[0], (unsigned)want[1], (unsigned)want[2]);
        SDL_UnmapGPUTransferBuffer(S.dev, tb);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUTexture(S.dev, t);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    cs_mark("end", name);
}

/* Constant arrays in the vertex and in the fragment shader. */
static void cs_graphics_constants(const char *name, bool with_uniform)
{
    const unsigned char *code = with_uniform ? tableubog_gsh : table_gsh;
    const size_t len = with_uniform ? tableubog_gsh_len : table_gsh_len;
    if (!cs_begin(name)) {
        return;
    }
    SDL_GPUShader *vs = mk_shader(code, len, SDL_GPU_SHADERSTAGE_VERTEX, 0, with_uniform);
    SDL_GPUShader *fs = mk_shader(code, len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, with_uniform);
    SDL_GPUGraphicsPipeline *p = NULL;
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (vs && fs) {
        SDL_GPUColorTargetDescription cd;
        SDL_zero(cd);
        cd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUGraphicsPipelineCreateInfo pi;
        SDL_zero(pi);
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.enable_depth_clip = true;
        pi.target_info.color_target_descriptions = &cd;
        pi.target_info.num_color_targets = 1;
        p = SDL_CreateGPUGraphicsPipeline(S.dev, &pi);
        CK(p, "pipeline: %s", SDL_GetError());
    }
    if (p && rt) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p);
        if (with_uniform) {   /* half intensity: proves that the application's block is read too */
            static const float scale[4] = {1, 1, 1, 1}, tint[4] = {0.5f, 0.5f, 0.5f, 1};
            SDL_PushGPUVertexUniformData(cb, 0, scale, sizeof(scale));
            SDL_PushGPUFragmentUniformData(cb, 0, tint, sizeof(tint));
        }
        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, RT_W, RT_H);
        if (img) {
            const Uint8 v = with_uniform ? 128 : 255;
            const Uint8 want[4][3] = {{v, 0, 0}, {0, v, 0}, {0, 0, v}, {v, v, 0}};
            for (int i = 0; i < 4; i++) {
                const int x = 16 + 32 * i;
                CK(near_px(img, RT_W, x, RT_H / 2, want[i][0], want[i][1], want[i][2], 3), "stripe %d is wrong", i);
            }
            SDL_free(img);
        }
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    SDL_ReleaseGPUShader(S.dev, vs);
    SDL_ReleaseGPUShader(S.dev, fs);
    cs_mark("end", name);
}

static void sc_compute(void)
{
    FILE *f = fopen(CS_STATE, "r");
    if (f) {
        const size_t n = fread(g_cs_state, 1, sizeof(g_cs_state) - 1, f);
        g_cs_state[n] = 0;
        fclose(f);
    }
    cs_readback();
    cs_uniform();
    cs_partial("C03 COMPUTE PARTIAL WRITE");
    cs_two();
    cs_chain("C05 COMPUTE CHAIN");
    cs_upload_after("C06 COMPUTE THEN CPU UPLOAD");
    cs_texture();
    cs_frames("C08 COMPUTE VERTICES, 120 FRAMES", 120);
    cs_vectors();
    cs_image();
    cs_long_chain();
    cs_long_upload();
    cs_long_frames();
    cs_read_then_upload();
    cs_cycle_upload();
    cs_post_process();
    cs_packed_order();
    cs_indirect_draw();
    cs_indirect_dispatch();
    cs_indirect_gpu();
    cs_shared();
    cs_dispatch_after_wait();
    cs_constants("C23 CONSTANT ARRAY", false);
    cs_constants("C24 CONSTANT ARRAY AND UNIFORM SLOT 0", true);
    cs_big_constants();
    cs_format("C26 WRITE RG16F", rg16f_cs_gsh, rg16f_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, 4);
    cs_format("C27 WRITE RG32F", rg32f_cs_gsh, rg32f_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT, 8);
    cs_format("C28 WRITE R32UI", r32ui_cs_gsh, r32ui_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R32_UINT, 4);
    cs_format("C29 WRITE RGBA32UI", rgba32ui_cs_gsh, rgba32ui_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT, 16);
    cs_format("C32 WRITE RGBA8 SNORM", rgba8sn_cs_gsh, rgba8sn_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_SNORM, 4);
    cs_format("C33 WRITE RGBA8 UINT", rgba8ui_cs_gsh, rgba8ui_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UINT, 4);
    cs_format("C34 WRITE RGBA8 INT", rgba8i_cs_gsh, rgba8i_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_INT, 4);
    cs_format("C35 WRITE RGBA16 UINT", rgba16ui_cs_gsh, rgba16ui_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT, 8);
    cs_format("C36 WRITE RGBA16 INT", rgba16i_cs_gsh, rgba16i_cs_gsh_len, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_INT, 8);
    cs_graphics_constants("C30 CONSTANT ARRAYS IN GRAPHICS", false);
    cs_graphics_constants("C31 CONSTANT ARRAYS AND UNIFORMS, GFX", true);
    remove(CS_STATE);
}
