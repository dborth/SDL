/* gpu_suite: scenes with self-checks. Each one renders to a 128x128 render target, downloads it and checks pixels. */
#include "suite.h"
#include "col_gsh.h"
#include "inst_gsh.h"
#include "locs_gsh.h"
#include "tex_gsh.h"
#include "tex2_gsh.h"
#include "multi_gsh.h"
#include "mrt4_gsh.h"
#include "mrt_gsh.h"
#include "outi_gsh.h"
#include "outu_gsh.h"

/* On emulators without render target readback (Cemu) the texture cache confuses reused addresses: textures are not released there. */
static void rel_tex(SDL_GPUDevice *d, SDL_GPUTexture *t)
{
    if (!g_no_readback) {
        (SDL_ReleaseGPUTexture)(d, t);
    }
}
#define SDL_ReleaseGPUTexture(d, t) rel_tex(d, t)
static SDL_GPUShader *g_col_vs, *g_col_fs, *g_inst_vs, *g_locs_vs, *g_tex_vs, *g_tex_fs, *g_tex2_fs;
static SDL_GPUShader *g_multi_vs, *g_multi_fs, *g_mrt_fs, *g_mrt4_fs;
static SDL_GPUSampler *g_samp_nearest, *g_samp_linear;

#define CLEAR_R 0.1f
#define CLEAR_G 0.1f
#define CLEAR_B 0.1f
#define BG 26   /* 0.1 * 255 */

static const Vtx kTri[3] = {
    {0.0f, -0.7f, 0.5f, 1, 0, 0, 1},
    {-0.7f, 0.7f, 0.5f, 0, 1, 0, 1},
    {0.7f, 0.7f, 0.5f, 0, 0, 1, 1},
};

static SDL_GPUSampler *mk_sampler(SDL_GPUFilter f, SDL_GPUSamplerMipmapMode mm, SDL_GPUSamplerAddressMode a)
{
    SDL_GPUSamplerCreateInfo si;
    SDL_zero(si);
    si.min_filter = f;
    si.mag_filter = f;
    si.mipmap_mode = mm;
    si.address_mode_u = a;
    si.address_mode_v = a;
    si.address_mode_w = a;
    si.max_lod = 13.0f;
    SDL_GPUSampler *s = SDL_CreateGPUSampler(S.dev, &si);
    if (!s) {
        fail("CreateSampler: %s", SDL_GetError());
    }
    return s;
}

static SDL_GPURenderPass *begin_pass(SDL_GPUCommandBuffer *cb, SDL_GPUTexture *rt, float r, float g, float b, float a)
{
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){r, g, b, a};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    return SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
}

static void push_mvp(SDL_GPUCommandBuffer *cb, float tx, float ty, float sx, float sy)
{
    float m[16];
    mat_trs(m, tx, ty, sx, sy);
    SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
}

/* Vertices reach the GPU untouched: plain SDL_gpu NDC, +Y up. */
static void push_identity(SDL_GPUCommandBuffer *cb)
{
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
}

static void push_tint(SDL_GPUCommandBuffer *cb, float r, float g, float b, float a)
{
    float t[4] = {r, g, b, a};
    SDL_PushGPUFragmentUniformData(cb, 0, t, sizeof(t));
}

static void submit_wait(SDL_GPUCommandBuffer *cb)
{
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (f) {
        SDL_WaitForGPUFences(S.dev, true, &f, 1);
        SDL_ReleaseGPUFence(S.dev, f);
    }
}

static SDL_GPUGraphicsPipeline *col_pipe(void)
{
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    return mk_pipe(&c);
}

/* Draws `n` Vtx vertices with the given pipeline and white tint; returns the downloaded render target.
   `ndc`: the vertices are SDL_gpu NDC (+Y up); otherwise they are in the +Y down layout of the other scenes. */
static Uint8 *draw_colored(SDL_GPUGraphicsPipeline *pipe, SDL_GPUBuffer *vb, Uint32 nverts, bool ndc, SDL_GPUTexture **out_rt)
{
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!rt || !pipe || !vb) {
        return NULL;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, pipe);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    if (ndc) {
        push_identity(cb);
    } else {
        push_mvp(cb, 0, 0, 1, 1);
    }
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, nverts, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    if (out_rt) {
        *out_rt = rt;
    }
    return download_rt(rt, RT_W, RT_H);
}

static Uint8 *draw_basic(SDL_GPUGraphicsPipeline *pipe, SDL_GPUBuffer *vb, Uint32 nverts, SDL_GPUTexture **out_rt)
{
    return draw_colored(pipe, vb, nverts, false, out_rt);
}

static bool dom(const Uint8 *img, int x, int y, char ch)
{
    int r, g, b, a;
    px_get(img, RT_W, x, y, &r, &g, &b, &a);
    switch (ch) {
    case 'r': return r > 150 && g < 100 && b < 100;
    case 'g': return g > 150 && r < 100 && b < 100;
    case 'b': return b > 150 && r < 100 && g < 100;
    case 'y': return r > 150 && g > 150 && b < 100;
    case 'k': return r < 40 && g < 40 && b < 40;   /* fondo */
    default: return false;
    }
}

static void getrgb(const Uint8 *img, int x, int y, char *out)
{
    int r, g, b, a;
    px_get(img, RT_W, x, y, &r, &g, &b, &a);
    snprintf(out, 24, "(%d,%d,%d,%d)", r, g, b, a);
}

#define CKDOM(img, x, y, ch, what)                                                        \
    do {                                                                                  \
        if (!dom(img, x, y, ch)) {                                                        \
            char _s[24];                                                                  \
            getrgb(img, x, y, _s);                                                        \
            fail("%s at (%d,%d): expected '%c', got %s", what, x, y, ch, _s);             \
        }                                                                                 \
    } while (0)

/* ---------- escenas ---------- */

static void sc_clear(void)
{
    begin_test("S01 CLEAR");
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0.2f, 0.4f, 0.8f, 1.0f);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    CK(img != NULL, "no download");
    if (img) {
        int r, g, b, a;
        px_get(img, RT_W, 64, 64, &r, &g, &b, &a);
        if (r == 0 && g == 0 && b == 0 && a == 0) {
            /* calibration: what the GPU renders does not reach the CPU (Cemu). The other scenes are checked by thumbnail. */
            g_no_readback = true;
            skip("this environment does not return the contents of a render target to the CPU: readback disabled (thumbnails)");
        } else {
            CK(near_px(img, RT_W, 64, 64, 51, 102, 204, 3), "wrong clear color");
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
}

static void sc_triangle(void)
{
    begin_test("S02 TRIANGLE (VK)");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, kTri, sizeof(kTri));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, 3, &rt);
    if (img) {
        CKDOM(img, 64, 36, 'r', "top vertex (red)");
        CKDOM(img, 24, 100, 'g', "bottom-left vertex (green)");
        CKDOM(img, 104, 100, 'b', "bottom-right vertex (blue)");
        CKDOM(img, 4, 4, 'k', "fondo");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void quad_verts(Vtx *v, int base)
{
    /* TL red, TR green, BR blue, BL yellow (+Y down layout: mat_trs negates Y, so y=-1 is the top) */
    v[base + 0] = (Vtx){-0.8f, -0.8f, 0.5f, 1, 0, 0, 1};
    v[base + 1] = (Vtx){0.8f, -0.8f, 0.5f, 0, 1, 0, 1};
    v[base + 2] = (Vtx){0.8f, 0.8f, 0.5f, 0, 0, 1, 1};
    v[base + 3] = (Vtx){-0.8f, 0.8f, 0.5f, 1, 1, 0, 1};
}

static void check_quad(const Uint8 *img)
{
    CKDOM(img, 22, 22, 'r', "top-left corner");
    CKDOM(img, 106, 22, 'g', "top-right corner");
    CKDOM(img, 106, 106, 'b', "bottom-right corner");
    CKDOM(img, 22, 106, 'y', "bottom-left corner");
    CKDOM(img, 4, 4, 'k', "fondo");
}

static void indexed(bool u32, bool base_and_first)
{
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[8];
    SDL_zero(v);
    for (int i = 0; i < 4; i++) {
        v[i] = (Vtx){0, 0, 0.5f, 0, 0, 0, 1};   /* "garbage" vertices (black): only used with vertex_offset */
    }
    quad_verts(v, base_and_first ? 4 : 0);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    Uint16 i16[9] = {9, 9, 9, 0, 1, 2, 0, 2, 3};
    Uint32 i32[9] = {9, 9, 9, 0, 1, 2, 0, 2, 3};
    SDL_GPUBuffer *ib = u32 ? mk_buffer(SDL_GPU_BUFFERUSAGE_INDEX, i32, sizeof(i32)) : mk_buffer(SDL_GPU_BUFFERUSAGE_INDEX, i16, sizeof(i16));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !ib || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0}, bi = {ib, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_BindGPUIndexBuffer(rp, &bi, u32 ? SDL_GPU_INDEXELEMENTSIZE_32BIT : SDL_GPU_INDEXELEMENTSIZE_16BIT);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUIndexedPrimitives(rp, 6, 1, base_and_first ? 3 : 3, base_and_first ? 4 : 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        check_quad(img);
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUBuffer(S.dev, ib);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_indexed(void)
{
    begin_test("S03 INDEXED U16");
    indexed(false, false);
    begin_test("S04 INDEXED U32+BASE");
    indexed(true, true);
}

static void instances(Uint32 first_instance, const char *name)
{
    begin_test("%s", name);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_inst_vs;
    c.fs = g_col_fs;
    c.layout = 1;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[3] = {
        {0.0f, -0.15f, 0.5f, 1, 0, 0, 1},
        {-0.15f, 0.15f, 0.5f, 1, 0, 0, 1},
        {0.15f, 0.15f, 0.5f, 1, 0, 0, 1},
    };
    float off[8] = {-0.6f, 0, -0.2f, 0, 0.2f, 0, 0.6f, 0};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUBuffer *ib = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, off, sizeof(off));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !ib || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b[2] = {{vb, 0}, {ib, 0}};
    SDL_BindGPUVertexBuffers(rp, 0, b, 2);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, 3, first_instance ? 2 : 4, 0, first_instance);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        const int cx[4] = {26, 51, 77, 102};
        for (int i = 0; i < 4; i++) {
            bool expect = first_instance ? i >= 2 : true;
            if (dom(img, cx[i], 66, 'r') != expect) {
                char s[24];
                getrgb(img, cx[i], 66, s);
                fail("instance %d: %s (expected %s)", i, s, expect ? "triangle" : "background");
            }
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUBuffer(S.dev, ib);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_instances(void)
{
    instances(0, "S05 INSTANCE ATTRIBUTES");
    instances(2, "S06 FIRST INSTANCE=2");
}

static void sc_uniforms(void)
{
    begin_test("S07 UNIFORMS PER DRAW");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[3] = {
        {0.0f, -0.5f, 0.5f, 1, 1, 1, 1},
        {-0.5f, 0.5f, 0.5f, 1, 1, 1, 1},
        {0.5f, 0.5f, 0.5f, 1, 1, 1, 1},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, CLEAR_R, CLEAR_G, CLEAR_B, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    const float tx[3] = {-0.6f, 0.0f, 0.6f};
    const float col[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int i = 0; i < 3; i++) {
        push_mvp(cb, tx[i], 0, 0.4f, 0.4f);
        push_tint(cb, col[i][0], col[i][1], col[i][2], 1);
        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    }
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CKDOM(img, 26, 70, 'r', "draw 0 (red)");
        CKDOM(img, 64, 70, 'g', "draw 1 (green)");
        CKDOM(img, 102, 70, 'b', "draw 2 (blue)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_multi_ubo(void)
{
    begin_test("S08 SEVERAL UBOS (SLOTS 0/1)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_multi_vs;
    c.fs = g_multi_fs;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[6];
    quad_verts(v, 0);
    v[4] = v[0];
    v[5] = v[2];
    v[0] = (Vtx){-1, -1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[1] = (Vtx){1, -1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[2] = (Vtx){1, 1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[4] = (Vtx){1, 1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 0.5f, 0.5f, 0.5f, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    float m[16];
    mat_trs(m, 0, 0, 1, 1);
    float add[4] = {0.2f, 0, 0, 0}, tint[4] = {1, 1, 0, 1}, off[4] = {0, 0, 0.3f, 0};
    SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
    SDL_PushGPUVertexUniformData(cb, 1, add, sizeof(add));
    SDL_PushGPUFragmentUniformData(cb, 0, tint, sizeof(tint));
    SDL_PushGPUFragmentUniformData(cb, 1, off, sizeof(off));
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        /* (0.5+0.2, 0.5, 0.5) * (1,1,0,1) + (0,0,0.3) = (0.7, 0.5, 0.3) -> (179,128,77) */
        if (!near_px(img, RT_W, 64, 64, 179, 128, 77, 6)) {
            char s[24];
            getrgb(img, 64, 64, s);
            fail("slot combination: %s, expected (179,128,77)", s);
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_locs(void)
{
    begin_test("S09 LOCATIONS 0 AND 2");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_locs_vs;
    c.fs = g_col_fs;
    c.layout = 2;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, kTri, sizeof(kTri));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, 3, &rt);
    if (img) {
        CKDOM(img, 64, 36, 'r', "top vertex (red)");
        CKDOM(img, 24, 100, 'g', "bottom-left vertex (green)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_unorm8(void)
{
    begin_test("S10 UBYTE4_NORM ATTRIBUTE");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.layout = 4;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    VtxU8 v[3] = {
        {0.0f, -0.7f, 0.5f, 255, 0, 0, 255},
        {-0.7f, 0.7f, 0.5f, 0, 255, 0, 255},
        {0.7f, 0.7f, 0.5f, 0, 0, 255, 255},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, 3, &rt);
    if (img) {
        CKDOM(img, 64, 36, 'r', "top vertex (red)");
        CKDOM(img, 24, 100, 'g', "bottom-left vertex (green)");
        CKDOM(img, 104, 100, 'b', "bottom-right vertex (blue)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_many_draws(void)
{
    begin_test("S11 4096 DRAWS (RING)");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[6] = {
        {-1, -1, 0.5f, 1, 1, 1, 1}, {1, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},
        {-1, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},  {-1, 1, 0.5f, 1, 1, 1, 1},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    for (int cy = 0; cy < 64; cy++) {
        for (int cx = 0; cx < 64; cx++) {
            push_mvp(cb, -1.0f + (cx + 0.5f) * (2.0f / 64.0f), -1.0f + (cy + 0.5f) * (2.0f / 64.0f), 1.0f / 64.0f, 1.0f / 64.0f);
            push_tint(cb, (float)(cx * 4) / 255.0f, (float)(cy * 4) / 255.0f, 0.5f, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        }
    }
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        const int cells[4][2] = {{3, 5}, {30, 40}, {63, 63}, {50, 2}};
        for (int i = 0; i < 4; i++) {
            int cx = cells[i][0], cy = cells[i][1];
            if (!near_px(img, RT_W, cx * 2, cy * 2, cx * 4, cy * 4, 128, 4)) {
                char s[24];
                getrgb(img, cx * 2, cy * 2, s);
                fail("cell (%d,%d): %s, expected (%d,%d,128)", cx, cy, s, cx * 4, cy * 4);
            }
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* ---------- texturas ---------- */

static SDL_GPUGraphicsPipeline *tex_pipe(SDL_GPUShader *fs, bool blend)
{
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_tex_vs;
    c.fs = fs;
    c.layout = 3;
    c.blend = blend;
    return mk_pipe(&c);
}

static void tex_quad_verts(VtxTex *v, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1)
{
    /* x/y in Vulkan NDC (y=-1 is up); u,v with the origin at the top left */
    v[0] = (VtxTex){x0, y0, 0.5f, u0, v0};
    v[1] = (VtxTex){x1, y0, 0.5f, u1, v0};
    v[2] = (VtxTex){x1, y1, 0.5f, u1, v1};
    v[3] = (VtxTex){x0, y0, 0.5f, u0, v0};
    v[4] = (VtxTex){x1, y1, 0.5f, u1, v1};
    v[5] = (VtxTex){x0, y1, 0.5f, u0, v1};
}

static void sc_texture_upload(void)
{
    begin_test("S12 RGBA8 TEXTURE 64X64");
    Uint8 data[64 * 64 * 4];
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            Uint8 *p = data + (y * 64 + x) * 4;
            p[0] = (Uint8)(x * 4);
            p[1] = (Uint8)(y * 4);
            p[2] = 128;
            p[3] = 255;
        }
    }
    SDL_GPUTexture *tex = mk_tex(64, 64, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, data, sizeof(data));
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!tex || !p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_GPUTextureSamplerBinding tb = {tex, g_samp_nearest};
    SDL_BindGPUFragmentSamplers(rp, 0, &tb, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        /* render target pixel (x,y) -> texel (x/2, y/2): color (x/2*4, y/2*4, 128) */
        const int pts[3][2] = {{32, 32}, {96, 32}, {40, 100}};
        for (int i = 0; i < 3; i++) {
            int x = pts[i][0], y = pts[i][1];
            if (!near_px(img, RT_W, x, y, (x / 2) * 4, (y / 2) * 4, 128, 6)) {
                char s[24];
                getrgb(img, x, y, s);
                fail("texel at (%d,%d): %s, expected (%d,%d,128): wrong flip/tiling", x, y, s, (x / 2) * 4, (y / 2) * 4);
            }
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUTexture(S.dev, tex);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_filter_wrap(void)
{
    Uint8 data[2 * 1 * 4] = {255, 0, 0, 255, 0, 0, 255, 255};   /* red | blue */
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    SDL_GPUTexture *tex = mk_tex(2, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, data, sizeof(data));

    /* filters: NEAREST on the left, LINEAR on the right (same u:0..1 range over 64 px) */
    begin_test("S13 NEAREST/LINEAR FILTERS");
    {
        SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
        VtxTex v[12];
        tex_quad_verts(v, -1, -1, 0, 1, 0, 0, 1, 1);
        tex_quad_verts(v + 6, 0, -1, 1, 1, 0, 0, 1, 1);
        SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
        if (p && tex && rt && vb) {
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
            SDL_BindGPUGraphicsPipeline(rp, p);
            SDL_GPUBufferBinding b = {vb, 0};
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            push_mvp(cb, 0, 0, 1, 1);
            push_tint(cb, 1, 1, 1, 1);
            SDL_GPUTextureSamplerBinding t1 = {tex, g_samp_nearest};
            SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
            SDL_GPUTextureSamplerBinding t2 = {tex, g_samp_linear};
            SDL_BindGPUFragmentSamplers(rp, 0, &t2, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 6, 0);
            SDL_EndGPURenderPass(rp);
            submit_wait(cb);
            Uint8 *img = download_rt(rt, RT_W, RT_H);
            if (img) {
                CK(near_px(img, RT_W, 20, 64, 255, 0, 0, 6), "nearest: the left side must be red");
                CK(near_px(img, RT_W, 44, 64, 0, 0, 255, 6), "nearest: the right side must be blue");
                CK(near_px(img, RT_W, 96, 64, 127, 0, 127, 40), "linear: the center must be a mix");
                SDL_free(img);
            }
            S.cur->thumb = rt;
        }
        SDL_ReleaseGPUBuffer(S.dev, vb);
    }

    /* wrap: three stripes with REPEAT, MIRROR, CLAMP; u goes from 0 to 2 */
    SDL_GPUSamplerAddressMode modes[3] = {SDL_GPU_SAMPLERADDRESSMODE_REPEAT, SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
    const char *mn[3] = {"REPEAT", "MIRROR", "CLAMP"};
    /* at u=1.25: [red, blue, blue]; at u=1.75: [blue, red, blue] */
    const int e125[3][3] = {{255, 0, 0}, {0, 0, 255}, {0, 0, 255}};
    const int e175[3][3] = {{0, 0, 255}, {255, 0, 0}, {0, 0, 255}};
    for (int m = 0; m < 3; m++) {
        begin_test("S14 WRAP %s", mn[m]);
        SDL_GPUSampler *sm = mk_sampler(SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, modes[m]);
        SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
        VtxTex v[6];
        tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 2, 1);
        SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
        if (p && tex && rt && vb && sm) {
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
            SDL_BindGPUGraphicsPipeline(rp, p);
            SDL_GPUBufferBinding b = {vb, 0};
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            push_mvp(cb, 0, 0, 1, 1);
            push_tint(cb, 1, 1, 1, 1);
            SDL_GPUTextureSamplerBinding t1 = {tex, sm};
            SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
            SDL_EndGPURenderPass(rp);
            submit_wait(cb);
            Uint8 *img = download_rt(rt, RT_W, RT_H);
            if (img) {
                /* the render target is 128 wide: u=0.25 -> x=16, u=1.25 -> x=80, u=1.75 -> x=112 */
                CK(near_px(img, RT_W, 16, 64, 255, 0, 0, 8), "u=0.25 must be red");
                CK(near_px(img, RT_W, 80, 64, e125[m][0], e125[m][1], e125[m][2], 8), "wrong u=1.25");
                CK(near_px(img, RT_W, 112, 64, e175[m][0], e175[m][1], e175[m][2], 8), "wrong u=1.75");
                SDL_free(img);
            }
            S.cur->thumb = rt;
        }
        SDL_ReleaseGPUBuffer(S.dev, vb);
        SDL_ReleaseGPUSampler(S.dev, sm);
    }
    SDL_ReleaseGPUTexture(S.dev, tex);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_mipmaps(void)
{
    begin_test("S15 MIPMAPS PER LEVEL");
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = 64;
    ti.height = 64;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 4;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *tex = SDL_CreateGPUTexture(S.dev, &ti);
    if (!tex) {
        fail("CreateTexture: %s", SDL_GetError());
        return;
    }
    const Uint8 colors[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}};
    for (Uint32 l = 0; l < 4; l++) {
        Uint32 sz = 64u >> l;
        SDL_GPUTransferBufferCreateInfo tbi = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sz * sz * 4, 0};
        SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &tbi);
        Uint8 *p = (Uint8 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
        for (Uint32 i = 0; i < sz * sz; i++) {
            SDL_memcpy(p + i * 4, colors[l], 4);
        }
        SDL_UnmapGPUTransferBuffer(S.dev, tb);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
        SDL_GPUTextureRegion dst;
        SDL_zero(dst);
        dst.texture = tex;
        dst.mip_level = l;
        dst.w = sz;
        dst.h = sz;
        dst.d = 1;
        SDL_UploadToGPUTexture(cp, &src, &dst, false);
        SDL_EndGPUCopyPass(cp);
        submit_wait(cb);
        SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    }
    SDL_GPUSampler *sm = mk_sampler(SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    /* three squares with 64/8, 64/16, 64/32 texels per pixel -> levels 3, 2, 1 */
    SDL_GPUBuffer *vb[3];
    const float cx[3] = {-0.7f, -0.2f, 0.45f};
    const float sizepx[3] = {8, 16, 32};
    for (int i = 0; i < 3; i++) {
        VtxTex v[6];
        tex_quad_verts(v, cx[i] - sizepx[i] / 128.0f, -sizepx[i] / 128.0f, cx[i] + sizepx[i] / 128.0f, sizepx[i] / 128.0f, 0, 0, 1, 1);
        vb[i] = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    }
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (p && sm && rt && vb[0] && vb[1] && vb[2]) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_GPUTextureSamplerBinding t1 = {tex, sm};
        SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
        for (int i = 0; i < 3; i++) {
            SDL_GPUBufferBinding b = {vb[i], 0};
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        }
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, RT_W, RT_H);
        if (img) {
            const char want[3] = {'y', 'b', 'g'};   /* level 3 yellow, 2 blue, 1 green */
            for (int i = 0; i < 3; i++) {
                int px = (int)((cx[i] + 1.0f) * 64.0f);
                CKDOM(img, px, 64, want[i], "mip level");
            }
            SDL_free(img);
        }
        S.cur->thumb = rt;
    }
    for (int i = 0; i < 3; i++) {
        SDL_ReleaseGPUBuffer(S.dev, vb[i]);
    }
    SDL_ReleaseGPUSampler(S.dev, sm);
    SDL_ReleaseGPUTexture(S.dev, tex);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_two_samplers(void)
{
    begin_test("S16 TWO SAMPLERS (SLOTS 0/1)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_tex_vs;
    c.fs = g_tex2_fs;
    c.layout = 3;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Uint8 red[4] = {255, 0, 0, 255}, blue[4] = {0, 0, 255, 255};
    SDL_GPUTexture *t0 = mk_tex(1, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, red, 4);
    SDL_GPUTexture *t1 = mk_tex(1, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, blue, 4);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (p && t0 && t1 && vb && rt) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p);
        SDL_GPUBufferBinding b = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        SDL_GPUTextureSamplerBinding tb[2] = {{t0, g_samp_nearest}, {t1, g_samp_nearest}};
        SDL_BindGPUFragmentSamplers(rp, 0, tb, 2);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, RT_W, RT_H);
        if (img) {
            /* tex0*0.75 + tex1*0.25 = (191, 0, 64) */
            if (!near_px(img, RT_W, 64, 64, 191, 0, 64, 8)) {
                char s[24];
                getrgb(img, 64, 64, s);
                fail("sampler order: %s, expected (191,0,64)", s);
            }
            SDL_free(img);
        }
        S.cur->thumb = rt;
    }
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUTexture(S.dev, t0);
    SDL_ReleaseGPUTexture(S.dev, t1);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* ---------- texture format matrix ---------- */

static Uint16 f2h(float f)
{
    union { float f; Uint32 u; } x = {f};
    Uint32 s = (x.u >> 16) & 0x8000u;
    int e = (int)((x.u >> 23) & 0xFF) - 127 + 15;
    Uint32 m = (x.u >> 13) & 0x3FFu;
    if (e <= 0) {
        return (Uint16)s;
    }
    if (e >= 31) {
        return (Uint16)(s | 0x7C00u);
    }
    return (Uint16)(s | ((Uint32)e << 10) | m);
}

typedef struct FmtCase
{
    const char *name;
    SDL_GPUTextureFormat fmt;
    int bytes;                     /* bytes per texel (per 4x4 block for bc) */
    int exp[4];                    /* expected RGBA in render target bytes */
    int tol;
    void (*fill)(Uint8 *dst);
} FmtCase;

/* reference texel: (0.8, 0.4, 0.2, 1.0) = (204,102,51,255) */
static void fl_r8(Uint8 *d) { d[0] = 204; }
static void fl_a8(Uint8 *d) { d[0] = 204; }
static void fl_rg8(Uint8 *d) { d[0] = 204; d[1] = 102; }
static void fl_rgba8(Uint8 *d) { d[0] = 204; d[1] = 102; d[2] = 51; d[3] = 255; }
static void fl_bgra8(Uint8 *d) { d[0] = 51; d[1] = 102; d[2] = 204; d[3] = 255; }
static void fl_565(Uint8 *d) { Uint16 v = (Uint16)((6u << 11) | (25u << 5) | 25u); SDL_memcpy(d, &v, 2); }
static void fl_r16(Uint8 *d) { Uint16 v = 52428; SDL_memcpy(d, &v, 2); }
static void fl_rg16(Uint8 *d) { Uint16 v[2] = {52428, 26214}; SDL_memcpy(d, v, 4); }
static void fl_rgba16(Uint8 *d) { Uint16 v[4] = {52428, 26214, 13107, 65535}; SDL_memcpy(d, v, 8); }
static void fl_r16f(Uint8 *d) { Uint16 v = f2h(0.8f); SDL_memcpy(d, &v, 2); }
static void fl_rg16f(Uint8 *d) { Uint16 v[2] = {f2h(0.8f), f2h(0.4f)}; SDL_memcpy(d, v, 4); }
static void fl_rgba16f(Uint8 *d) { Uint16 v[4] = {f2h(0.8f), f2h(0.4f), f2h(0.2f), f2h(1.0f)}; SDL_memcpy(d, v, 8); }
static void fl_r32f(Uint8 *d) { float v = 0.8f; SDL_memcpy(d, &v, 4); }
static void fl_rg32f(Uint8 *d) { float v[2] = {0.8f, 0.4f}; SDL_memcpy(d, v, 8); }
static void fl_rgba32f(Uint8 *d) { float v[4] = {0.8f, 0.4f, 0.2f, 1.0f}; SDL_memcpy(d, v, 16); }
static void fl_snorm8(Uint8 *d) { d[0] = 102; }
static void fl_bc1(Uint8 *d) { d[0] = 0x26; d[1] = 0xCB; d[2] = 0x26; d[3] = 0xCB; d[4] = d[5] = d[6] = d[7] = 0; }

static const FmtCase kFmts[] = {
    {"R8_UNORM", SDL_GPU_TEXTUREFORMAT_R8_UNORM, 1, {204, 0, 0, 255}, 8, fl_r8},
    {"A8_UNORM", SDL_GPU_TEXTUREFORMAT_A8_UNORM, 1, {0, 0, 0, 204}, 8, fl_a8},
    {"R8G8_UNORM", SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, 2, {204, 102, 0, 255}, 8, fl_rg8},
    {"R8G8B8A8_UNORM", SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, {204, 102, 51, 255}, 4, fl_rgba8},
    {"B8G8R8A8_UNORM", SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, 4, {204, 102, 51, 255}, 4, fl_bgra8},
    {"R8G8B8A8_SRGB", SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB, 4, {154, 34, 8, 255}, 12, fl_rgba8},
    {"B5G6R5_UNORM", SDL_GPU_TEXTUREFORMAT_B5G6R5_UNORM, 2, {205, 101, 49, 255}, 12, fl_565},
    {"R16_UNORM", SDL_GPU_TEXTUREFORMAT_R16_UNORM, 2, {204, 0, 0, 255}, 8, fl_r16},
    {"R16G16_UNORM", SDL_GPU_TEXTUREFORMAT_R16G16_UNORM, 4, {204, 102, 0, 255}, 8, fl_rg16},
    {"R16G16B16A16_UNORM", SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8, {204, 102, 51, 255}, 8, fl_rgba16},
    {"R16_FLOAT", SDL_GPU_TEXTUREFORMAT_R16_FLOAT, 2, {204, 0, 0, 255}, 8, fl_r16f},
    {"R16G16_FLOAT", SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, 4, {204, 102, 0, 255}, 8, fl_rg16f},
    {"R16G16B16A16_FLOAT", SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, 8, {204, 102, 51, 255}, 8, fl_rgba16f},
    {"R32_FLOAT", SDL_GPU_TEXTUREFORMAT_R32_FLOAT, 4, {204, 0, 0, 255}, 8, fl_r32f},
    {"R32G32_FLOAT", SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT, 8, {204, 102, 0, 255}, 8, fl_rg32f},
    {"R32G32B32A32_FLOAT", SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT, 16, {204, 102, 51, 255}, 8, fl_rgba32f},
    {"R8_SNORM", SDL_GPU_TEXTUREFORMAT_R8_SNORM, 1, {204, 0, 0, 255}, 10, fl_snorm8},
    {"BC1_RGBA_UNORM", SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, 8, {205, 101, 49, 255}, 12, fl_bc1},
};

static void sc_formats(void)
{
    SDL_GPUGraphicsPipeline *p = tex_pipe(g_tex_fs, false);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    for (unsigned i = 0; i < SDL_arraysize(kFmts); i++) {
        const FmtCase *f = &kFmts[i];
        begin_test("FMT %s", f->name);
        if (!SDL_GPUTextureSupportsFormat(S.dev, f->fmt, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
            fail("the driver says it is not supported");
            continue;
        }
        Uint8 data[16 * 16];
        SDL_zero(data);
        int texel_bytes = f->bytes;
        int n = (f->fmt == SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM) ? 1 : 16;   /* 4x4 texels (or one block) */
        for (int k = 0; k < n; k++) {
            f->fill(data + k * texel_bytes);
        }
        SDL_GPUTexture *tex = mk_tex(4, 4, f->fmt, 1, data, (Uint32)(n * texel_bytes));
        SDL_GPUTexture *rt = mk_rt(16, 16, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
        if (!tex || !rt || !p || !vb) {
            continue;
        }
        S.cur->thumb = rt;
        S.cur->has_exp = true;
        S.cur->exp[0] = (Uint8)f->exp[0];
        S.cur->exp[1] = (Uint8)f->exp[1];
        S.cur->exp[2] = (Uint8)f->exp[2];
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 0);
        SDL_BindGPUGraphicsPipeline(rp, p);
        SDL_GPUBufferBinding b = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_GPUTextureSamplerBinding t1 = {tex, g_samp_nearest};
        SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt, 16, 16);
        if (img) {
            int r, g, b2, a;
            px_get(img, 16, 8, 8, &r, &g, &b2, &a);
            bool ok = SDL_abs(r - f->exp[0]) <= f->tol && SDL_abs(g - f->exp[1]) <= f->tol &&
                      SDL_abs(b2 - f->exp[2]) <= f->tol && SDL_abs(a - f->exp[3]) <= f->tol;
            if (!ok) {
                fail("got (%d,%d,%d,%d), expected (%d,%d,%d,%d)", r, g, b2, a, f->exp[0], f->exp[1], f->exp[2], f->exp[3]);
            }
            SDL_free(img);
        }
        SDL_ReleaseGPUTexture(S.dev, tex);
    }
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* ---------- estados ---------- */

static void sc_blend(void)
{
    begin_test("S17 ALPHA BLEND");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    SDL_GPUGraphicsPipeline *opaque = mk_pipe(&c);
    c.blend = true;
    c.sfac = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    c.dfac = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    c.bop = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipeline *alpha = mk_pipe(&c);
    c.sfac = SDL_GPU_BLENDFACTOR_ONE;
    c.dfac = SDL_GPU_BLENDFACTOR_ONE;
    SDL_GPUGraphicsPipeline *add = mk_pipe(&c);
    Vtx v[6];
    const float x0[3] = {-1, -1, -1};
    (void)x0;
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!opaque || !alpha || !add || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    /* left half: opaque green + red with alpha 0.5 -> (128,128,0); right half: (0.7,0,0)+(0.5,0,0) additive -> 255 */
    SDL_BindGPUGraphicsPipeline(rp, opaque);
    push_mvp(cb, -0.5f, 0, 0.5f, 1);
    push_tint(cb, 0, 1, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, alpha);
    push_tint(cb, 1, 0, 0, 0.5f);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, opaque);
    push_mvp(cb, 0.5f, 0, 0.5f, 1);
    push_tint(cb, 0.7f, 0, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, add);
    push_tint(cb, 0.5f, 0, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CK(near_px(img, RT_W, 32, 64, 128, 128, 0, 6), "wrong alpha blend");
        CK(near_px(img, RT_W, 96, 64, 255, 0, 0, 4), "wrong additive blend");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, opaque);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, alpha);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, add);
}

static SDL_GPUTexture *mk_depth(Uint32 w, Uint32 h, SDL_GPUTextureFormat f)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = f;
    ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    if (!t) {
        fail("CreateTexture(depth): %s", SDL_GetError());
    }
    return t;
}

static void depth_scene_ex(const char *name, const char *mem_hint, SDL_GPUTextureFormat dfmt, bool test, SDL_GPUCompareOp cmp, bool clear_depth)
{
    begin_test("%s", name);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", mem_hint);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.depth_test = test;
    c.depth_write = test;
    c.dcmp = cmp;
    c.has_depth = true;
    c.dfmt = dfmt;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    /* two overlapping squares: A (green, far z=0.8) and B (red, near z=0.3), drawn B first and then A */
    Vtx v[12];
    const float z[2] = {0.3f, 0.8f};
    const float cx[2] = {0.15f, -0.15f};
    const float col[2][3] = {{1, 0, 0}, {0, 1, 0}};
    for (int i = 0; i < 2; i++) {
        float x0 = cx[i] - 0.5f, x1 = cx[i] + 0.5f;
        v[i * 6 + 0] = (Vtx){x0, -0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 1] = (Vtx){x1, -0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 2] = (Vtx){x1, 0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 3] = (Vtx){x0, -0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 4] = (Vtx){x1, 0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
        v[i * 6 + 5] = (Vtx){x0, 0.5f, z[i], col[i][0], col[i][1], col[i][2], 1};
    }
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTexture *dt = mk_depth(RT_W, RT_H, dfmt);
    if (!p || !vb || !rt || !dt) {
        SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", NULL);
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0, 0, 0, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dti;
    SDL_zero(dti);
    dti.texture = dt;
    dti.clear_depth = 1.0f;
    dti.load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
    dti.store_op = SDL_GPU_STOREOP_DONT_CARE;
    dti.stencil_load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
    dti.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, &dti);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);    /* red (near) first */
    SDL_DrawGPUPrimitives(rp, 6, 1, 6, 0);    /* green (far) after: it must not cover the red */
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        if (test && cmp != SDL_GPU_COMPAREOP_ALWAYS) {
            CKDOM(img, 72, 64, 'r', "overlap: the near one (red) must win");
        } else {
            CKDOM(img, 72, 64, 'g', "no effective test: the last one drawn (green) wins");
        }
        CKDOM(img, 40, 64, 'g', "visible part of the far one (green)");
        CKDOM(img, 100, 64, 'r', "part that only the near one covers (red)");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUTexture(S.dev, dt);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", NULL);
}

static void depth_scene(const char *name, const char *mem_hint, SDL_GPUTextureFormat dfmt)
{
    depth_scene_ex(name, mem_hint, dfmt, true, SDL_GPU_COMPAREOP_LESS, true);
}

static void sc_depth(void)
{
    /* diagnostic: depth attached without a test (it must look like a scene without depth: the last one drawn wins = green) */
    depth_scene_ex("D1 DEPTH ATTACHED WITHOUT TEST", "auto", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT, false, SDL_GPU_COMPAREOP_ALWAYS, true);
    depth_scene_ex("D2 TEST ALWAYS (WITH CLEAR)", "auto", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT, true, SDL_GPU_COMPAREOP_ALWAYS, true);
    depth_scene("S18 DEPTH D24S8 AUTO", "auto", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    depth_scene("S19 DEPTH RT IN MEM1", "mem1", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    depth_scene("S20 DEPTH RT IN MEM2", "mem2", SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    depth_scene("S21 DEPTH D32F", "auto", SDL_GPU_TEXTUREFORMAT_D32_FLOAT);
}

static void sc_stencil(void)
{
    begin_test("S22 STENCIL (REF AND MASK)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.has_depth = true;
    c.dfmt = SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT;
    c.stencil = true;
    c.smask_c = 0xFF;
    c.smask_w = 0xFF;
    c.sfront = (SDL_GPUStencilOpState){SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_REPLACE, SDL_GPU_STENCILOP_KEEP, SDL_GPU_COMPAREOP_ALWAYS};
    SDL_GPUGraphicsPipeline *mask = mk_pipe(&c);
    c.sfront = (SDL_GPUStencilOpState){SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_KEEP, SDL_GPU_COMPAREOP_EQUAL};
    SDL_GPUGraphicsPipeline *test = mk_pipe(&c);
    Vtx v[6];
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTexture *dt = mk_depth(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT);
    if (!mask || !test || !vb || !rt || !dt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){0, 0, 0, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dti;
    SDL_zero(dti);
    dti.texture = dt;
    dti.clear_depth = 1.0f;
    dti.load_op = SDL_GPU_LOADOP_CLEAR;
    dti.store_op = SDL_GPU_STOREOP_DONT_CARE;
    dti.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    dti.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    dti.clear_stencil = 0;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, &dti);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    SDL_BindGPUGraphicsPipeline(rp, mask);
    SDL_SetGPUStencilReference(rp, 1);
    push_mvp(cb, 0, 0, 0.4f, 0.4f);            /* mask: central square, green */
    push_tint(cb, 0, 1, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_BindGPUGraphicsPipeline(rp, test);
    SDL_SetGPUStencilReference(rp, 1);
    push_mvp(cb, 0, 0, 1, 1);                  /* full screen, red, only where stencil == 1 */
    push_tint(cb, 1, 0, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CKDOM(img, 64, 64, 'r', "inside the mask the red must show");
        CKDOM(img, 8, 8, 'k', "outside the mask the background must remain");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUTexture(S.dev, dt);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, mask);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, test);
}

static void winding(const char *name, const char *hint, SDL_GPUCullMode cull, bool expectA, bool expectB)
{
    begin_test("%s", name);
    SDL_SetHint("SDL_GPU_GX2_FLIP_WINDING", hint);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.cull = cull;
    c.front = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    /* NDC with +Y up, as SDL_gpu defines it (identity mvp). A (left): counter-clockwise; B (right): clockwise */
    Vtx v[6] = {
        {-0.9f, -0.6f, 0.5f, 1, 1, 1, 1}, {-0.1f, -0.6f, 0.5f, 1, 1, 1, 1}, {-0.5f, 0.6f, 0.5f, 1, 1, 1, 1},
        {0.1f, -0.6f, 0.5f, 1, 1, 1, 1},  {0.5f, 0.6f, 0.5f, 1, 1, 1, 1},   {0.9f, -0.6f, 0.5f, 1, 1, 1, 1},
    };
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_colored(p, vb, 6, true, &rt);
    if (img) {
        bool a = !dom(img, 32, 90, 'k');
        bool b = !dom(img, 96, 90, 'k');
        if (a != expectA || b != expectB) {
            fail("A(CCW) %s, B(CW) %s; expected A %s, B %s", a ? "visible" : "hidden", b ? "visible" : "hidden",
                 expectA ? "visible" : "hidden", expectB ? "visible" : "hidden");
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    SDL_SetHint("SDL_GPU_GX2_FLIP_WINDING", NULL);
}

static void sc_cull(void)
{
    winding("S23 CULL BACK (normal winding)", "0", SDL_GPU_CULLMODE_BACK, true, false);
    winding("S24 CULL BACK (inverted winding)", "1", SDL_GPU_CULLMODE_BACK, false, true);
    winding("S25 CULL FRONT (normal winding)", "0", SDL_GPU_CULLMODE_FRONT, false, true);
    winding("S26 NO CULL", "0", SDL_GPU_CULLMODE_NONE, true, true);
}

static void sc_viewport_scissor(void)
{
    begin_test("S27 VIEWPORT AND SCISSOR");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[6];
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 1, 0, 0, 1);
    /* viewport = top-left quarter, scissor cuts a stripe */
    SDL_GPUViewport vp = {0, 0, 64, 64, 0, 1};
    SDL_SetGPUViewport(rp, &vp);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_GPUViewport vp2 = {64, 64, 64, 64, 0, 1};
    SDL_SetGPUViewport(rp, &vp2);
    SDL_Rect sc = {64, 64, 64, 20};
    SDL_SetGPUScissor(rp, &sc);
    push_tint(cb, 0, 1, 0, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        CKDOM(img, 32, 32, 'r', "viewport top-left: it must be red");
        CKDOM(img, 96, 32, 'k', "outside the viewport, top-right: background");
        CKDOM(img, 32, 96, 'k', "outside the viewport, bottom-left: background");
        CKDOM(img, 96, 72, 'g', "inside the scissor (stripe): green");
        CKDOM(img, 96, 110, 'k', "outside the scissor: background");
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* One color per NDC quadrant, identity mvp: catches a mirrored image, which the symmetric quad of S27 cannot.
   Run with the default viewport of the pass and with an explicit one in the bottom-right quarter. */
static void orientation(const char *name, bool explicit_vp)
{
    begin_test("%s", name);
    SDL_GPUGraphicsPipeline *p = col_pipe();
    Vtx v[24];
    static const float q[4][5] = {   /* x0, y0 (NDC, +Y up), r, g, b */
        {-1, 0, 1, 0, 0},    /* top-left: red */
        {0, 0, 0, 1, 0},     /* top-right: green */
        {-1, -1, 0, 0, 1},   /* bottom-left: blue */
        {0, -1, 1, 1, 0},    /* bottom-right: yellow */
    };
    for (int i = 0; i < 4; i++) {
        const float x0 = q[i][0], y0 = q[i][1], x1 = x0 + 1, y1 = y0 + 1;
        const float c[6][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}};
        for (int k = 0; k < 6; k++) {
            v[i * 6 + k] = (Vtx){c[k][0], c[k][1], 0.5f, q[i][2], q[i][3], q[i][4], 1};
        }
    }
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 0, 0, 0, 1);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    if (explicit_vp) {
        SDL_GPUViewport vp = {64, 64, 64, 64, 0, 1};
        SDL_SetGPUViewport(rp, &vp);
    }
    push_identity(cb);
    push_tint(cb, 1, 1, 1, 1);
    SDL_DrawGPUPrimitives(rp, 24, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (img) {
        const int org = explicit_vp ? 64 : 0, lo = org + (explicit_vp ? 16 : 32), hi = org + (explicit_vp ? 48 : 96);
        CKDOM(img, lo, lo, 'r', "top-left (NDC -x +y)");
        CKDOM(img, hi, lo, 'g', "top-right (NDC +x +y)");
        CKDOM(img, lo, hi, 'b', "bottom-left (NDC -x -y)");
        CKDOM(img, hi, hi, 'y', "bottom-right (NDC +x -y)");
        if (explicit_vp) {
            CKDOM(img, 32, 32, 'k', "outside the viewport: background");
        }
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_orientation(void)
{
    orientation("S40 ORIENTATION (NDC +Y UP)", false);
    orientation("S41 ORIENTATION IN A VIEWPORT", true);
}

static void prim_scene(const char *name, SDL_GPUPrimitiveType prim, const Vtx *v, Uint32 n, const char *point_hint, SDL_GPUFillMode fill,
                       void (*check)(const Uint8 *))
{
    begin_test("%s", name);
    SDL_SetHint("SDL_GPU_GX2_POINT_SIZE", point_hint);
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_col_fs;
    c.prim = prim;
    c.fill = fill;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, n * (Uint32)sizeof(Vtx));
    SDL_GPUTexture *rt = NULL;
    Uint8 *img = draw_basic(p, vb, n, &rt);
    if (img) {
        check(img);
        SDL_free(img);
    }
    S.cur->thumb = rt;
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    SDL_SetHint("SDL_GPU_GX2_POINT_SIZE", NULL);
}

static bool any_lit(const Uint8 *img, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            if (!dom(img, x, y, 'k')) {
                return true;
            }
        }
    }
    return false;
}

static void chk_strip(const Uint8 *img)
{
    CK(any_lit(img, 28, 28, 36, 36), "strip corner not painted");
    CK(any_lit(img, 92, 92, 100, 100), "opposite strip corner not painted");
}

static void chk_line(const Uint8 *img)
{
    CK(any_lit(img, 60, 62, 68, 66), "the horizontal line is not visible in the center");
    CK(!any_lit(img, 60, 20, 68, 24), "pixels painted where there is no line");
}

static void chk_linestrip(const Uint8 *img)
{
    CK(any_lit(img, 20, 62, 36, 66) || any_lit(img, 20, 30, 40, 66), "the first segment is not visible");
}

static void chk_point1(const Uint8 *img)
{
    CK(any_lit(img, 63, 63, 65, 65), "the point is not visible");
    CK(!any_lit(img, 70, 70, 80, 80), "the size 1 point covers too much");
}

static void chk_point9(const Uint8 *img)
{
    CK(any_lit(img, 63, 63, 65, 65), "the point is not visible");
    CK(any_lit(img, 67, 63, 68, 65), "the size 9 point is too small (GX2SetPointSize has no effect)");
}

static void chk_wire(const Uint8 *img)
{
    CK(dom(img, 64, 80, 'k'), "wireframe: the inside must be empty");
    CK(any_lit(img, 20, 100, 110, 112), "wireframe: the edge is not visible");
}

static void sc_primitives(void)
{
    Vtx strip[4] = {
        {-0.5f, -0.5f, 0.5f, 1, 0, 0, 1}, {0.5f, -0.5f, 0.5f, 0, 1, 0, 1}, {-0.5f, 0.5f, 0.5f, 0, 0, 1, 1}, {0.5f, 0.5f, 0.5f, 1, 1, 0, 1},
    };
    Vtx line[2] = {{-0.8f, 0.0f, 0.5f, 1, 1, 1, 1}, {0.8f, 0.0f, 0.5f, 1, 1, 1, 1}};
    Vtx lstrip[3] = {{-0.7f, 0.0f, 0.5f, 1, 1, 1, 1}, {0.0f, -0.6f, 0.5f, 1, 1, 1, 1}, {0.7f, 0.0f, 0.5f, 1, 1, 1, 1}};
    Vtx pt[1] = {{0.0f, 0.0f, 0.5f, 1, 1, 1, 1}};
    prim_scene("S28 TRIANGLE STRIP", SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP, strip, 4, NULL, SDL_GPU_FILLMODE_FILL, chk_strip);
    prim_scene("S29 LINE LIST", SDL_GPU_PRIMITIVETYPE_LINELIST, line, 2, NULL, SDL_GPU_FILLMODE_FILL, chk_line);
    prim_scene("S30 LINE STRIP", SDL_GPU_PRIMITIVETYPE_LINESTRIP, lstrip, 3, NULL, SDL_GPU_FILLMODE_FILL, chk_linestrip);
    prim_scene("S31 POINT SIZE 1", SDL_GPU_PRIMITIVETYPE_POINTLIST, pt, 1, "1", SDL_GPU_FILLMODE_FILL, chk_point1);
    prim_scene("S32 POINT SIZE 9", SDL_GPU_PRIMITIVETYPE_POINTLIST, pt, 1, "9", SDL_GPU_FILLMODE_FILL, chk_point9);
    prim_scene("S33 WIREFRAME", SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, kTri, 3, NULL, SDL_GPU_FILLMODE_LINE, chk_wire);
}

static void sc_mrt(void)
{
    begin_test("S34 MRT (2 TARGETS)");
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_mrt_fs;
    c.ncolor = 2;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[6];
    v[0] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[1] = (Vtx){1, -1, 0.5f, 1, 1, 1, 1};
    v[2] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[3] = (Vtx){-1, -1, 0.5f, 1, 1, 1, 1};
    v[4] = (Vtx){1, 1, 0.5f, 1, 1, 1, 1};
    v[5] = (Vtx){-1, 1, 0.5f, 1, 1, 1, 1};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt0 = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_GPUTexture *rt1 = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!p || !vb || !rt0 || !rt1) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct[2];
    SDL_zero(ct);
    for (int i = 0; i < 2; i++) {
        ct[i].texture = i ? rt1 : rt0;
        ct[i].clear_color = (SDL_FColor){0, 0, 0, 1};
        ct[i].load_op = SDL_GPU_LOADOP_CLEAR;
        ct[i].store_op = SDL_GPU_STOREOP_STORE;
    }
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, ct, 2, NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 0.2f, 0.4f, 0.6f, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    Uint8 *i0 = download_rt(rt0, RT_W, RT_H), *i1 = download_rt(rt1, RT_W, RT_H);
    if (i0 && i1) {
        CK(near_px(i0, RT_W, 64, 64, 51, 102, 153, 4), "wrong target 0");
        CK(near_px(i1, RT_W, 64, 64, 0, 0, 0, 4), "wrong target 1 (it should be black = 1-white)");
    }
    SDL_free(i0);
    SDL_free(i1);
    S.cur->thumb = rt0;
    SDL_ReleaseGPUTexture(S.dev, rt1);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

/* Four targets, the minimum SDL_gpu guarantees. Each one gets a different permutation of the tint. */
static void sc_mrt4(void)
{
    static const int exp[4][3] = {{51, 102, 153}, {153, 51, 102}, {102, 153, 51}, {51, 51, 153}};
    static const char *const names[4] = {"S34B MRT4 TARGET 0", "S34B MRT4 TARGET 1", "S34B MRT4 TARGET 2", "S34B MRT4 TARGET 3"};
    PipeCfg c;
    SDL_zero(c);
    c.vs = g_col_vs;
    c.fs = g_mrt4_fs;
    c.ncolor = 4;
    SDL_GPUGraphicsPipeline *p = mk_pipe(&c);
    Vtx v[6] = {{-1, -1, 0.5f, 1, 1, 1, 1}, {1, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},
                {-1, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},  {-1, 1, 0.5f, 1, 1, 1, 1}};
    SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUColorTargetInfo ct[4];
    SDL_zeroa(ct);
    for (int i = 0; i < 4; i++) {
        ct[i].texture = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
        ct[i].clear_color = (SDL_FColor){0, 0, 0, 1};
        ct[i].load_op = SDL_GPU_LOADOP_CLEAR;
        ct[i].store_op = SDL_GPU_STOREOP_STORE;
        if (!ct[i].texture) {
            return;
        }
    }
    if (!p || !vb) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, ct, 4, NULL);
    SDL_BindGPUGraphicsPipeline(rp, p);
    SDL_GPUBufferBinding b = {vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    push_mvp(cb, 0, 0, 1, 1);
    push_tint(cb, 0.2f, 0.4f, 0.6f, 1);
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    submit_wait(cb);
    for (int i = 0; i < 4; i++) {
        begin_test("%s", names[i]);
        S.cur->thumb = ct[i].texture;
        Uint8 *img = download_rt(ct[i].texture, RT_W, RT_H);
        if (img) {
            int r, g, bl, a;
            px_get(img, RT_W, 64, 64, &r, &g, &bl, &a);
            CK(SDL_abs(r - exp[i][0]) <= 4 && SDL_abs(g - exp[i][1]) <= 4 && SDL_abs(bl - exp[i][2]) <= 4, "got (%d,%d,%d), expected (%d,%d,%d)",
               r, g, bl, exp[i][0], exp[i][1], exp[i][2]);
            SDL_free(img);
        }
    }
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_rt_chain(void)
{
    begin_test("S35 RT -> TEXTURE -> RT");
    /* 1) triangle to RT1; 2) RT1 sampled into RT2 with the tex pipeline */
    SDL_GPUGraphicsPipeline *p1 = col_pipe();
    SDL_GPUBuffer *vb1 = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, kTri, sizeof(kTri));
    SDL_GPUTexture *rt1 = NULL;
    Uint8 *img1 = draw_basic(p1, vb1, 3, &rt1);
    SDL_free(img1);
    SDL_GPUGraphicsPipeline *p2 = tex_pipe(g_tex_fs, false);
    VtxTex v[6];
    tex_quad_verts(v, -1, -1, 1, 1, 0, 0, 1, 1);
    SDL_GPUBuffer *vb2 = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
    SDL_GPUTexture *rt2 = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (rt1 && p2 && vb2 && rt2) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt2, 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p2);
        SDL_GPUBufferBinding b = {vb2, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_GPUTextureSamplerBinding t1 = {rt1, g_samp_nearest};
        SDL_BindGPUFragmentSamplers(rp, 0, &t1, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        Uint8 *img = download_rt(rt2, RT_W, RT_H);
        if (img) {
            CKDOM(img, 64, 36, 'r', "top vertex (red)");
            CKDOM(img, 24, 100, 'g', "bottom-left vertex (green)");
            CKDOM(img, 104, 100, 'b', "bottom-right vertex (blue)");
            SDL_free(img);
        }
        S.cur->thumb = rt2;
    }
    SDL_ReleaseGPUTexture(S.dev, rt1);
    SDL_ReleaseGPUBuffer(S.dev, vb1);
    SDL_ReleaseGPUBuffer(S.dev, vb2);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p1);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p2);
}

static void sc_cycle_upload(void)
{
    begin_test("S36 DYNAMIC BUFFER (CYCLE)");
    SDL_GPUGraphicsPipeline *p = col_pipe();
    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(kTri), 0};
    SDL_GPUBuffer *vb = SDL_CreateGPUBuffer(S.dev, &bi);
    SDL_GPUTransferBufferCreateInfo ti = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeof(kTri), 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &ti);
    SDL_GPUTexture *rt[8];
    for (int i = 0; i < 8; i++) {
        rt[i] = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    }
    if (!p || !vb || !tb) {
        return;
    }
    /* 8 consecutive passes WITHOUT waiting for the GPU: the same buffer is rewritten with cycle=true each time */
    for (int i = 0; i < 8; i++) {
        Vtx v[3];
        SDL_memcpy(v, kTri, sizeof(v));
        for (int k = 0; k < 3; k++) {
            v[k].r = v[k].g = v[k].b = (float)(i + 1) / 8.0f;
        }
        void *m = SDL_MapGPUTransferBuffer(S.dev, tb, true);
        SDL_memcpy(m, v, sizeof(v));
        SDL_UnmapGPUTransferBuffer(S.dev, tb);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTransferBufferLocation src = {tb, 0};
        SDL_GPUBufferRegion dst = {vb, 0, sizeof(v)};
        SDL_UploadToGPUBuffer(cp, &src, &dst, true);
        SDL_EndGPUCopyPass(cp);
        SDL_GPURenderPass *rp = begin_pass(cb, rt[i], 0, 0, 0, 1);
        SDL_BindGPUGraphicsPipeline(rp, p);
        SDL_GPUBufferBinding b = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        push_mvp(cb, 0, 0, 1, 1);
        push_tint(cb, 1, 1, 1, 1);
        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        SDL_SubmitGPUCommandBuffer(cb);
    }
    SDL_WaitForGPUIdle(S.dev);
    for (int i = 0; i < 8; i++) {
        Uint8 *img = download_rt(rt[i], RT_W, RT_H);
        if (img) {
            int e = (int)((float)(i + 1) / 8.0f * 255.0f);
            int r, g, b, a;
            px_get(img, RT_W, 64, 80, &r, &g, &b, &a);
            /* the center blends the three vertices of the same gray: it must be that gray */
            if (SDL_abs(r - e) > 8) {
                fail("pass %d: gray %d, expected %d (the buffer was overwritten with data from another pass)", i, r, e);
            }
            SDL_free(img);
        }
    }
    S.cur->thumb = rt[7];
    for (int i = 0; i < 7; i++) {
        SDL_ReleaseGPUTexture(S.dev, rt[i]);
    }
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUBuffer(S.dev, vb);
    SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
}

static void sc_copies(void)
{
    begin_test("S37 COPIES (TEX, BUF, DOWNLOAD)");
    /* 4x4 RGBA8 texture: upload, copy to another texture, download and compare exactly */
    Uint8 data[4 * 4 * 4];
    for (int i = 0; i < 64; i++) {
        data[i] = (Uint8)(i * 3 + 1);
    }
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = 4;
    ti.height = 4;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *a = SDL_CreateGPUTexture(S.dev, &ti), *b = SDL_CreateGPUTexture(S.dev, &ti);
    SDL_GPUTransferBufferCreateInfo up = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 64, 0}, dn = {SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, 64, 0};
    SDL_GPUTransferBuffer *tu = SDL_CreateGPUTransferBuffer(S.dev, &up), *td = SDL_CreateGPUTransferBuffer(S.dev, &dn);
    if (!a || !b || !tu || !td) {
        fail("resources: %s", SDL_GetError());
        return;
    }
    void *m = SDL_MapGPUTransferBuffer(S.dev, tu, false);
    SDL_memcpy(m, data, 64);
    SDL_UnmapGPUTransferBuffer(S.dev, tu);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = {tu, 0, 0, 0};
    SDL_GPUTextureRegion ra = {a, 0, 0, 0, 0, 0, 4, 4, 1};
    SDL_UploadToGPUTexture(cp, &src, &ra, false);
    SDL_GPUTextureLocation la = {a, 0, 0, 0, 0, 0}, lb = {b, 0, 0, 0, 0, 0};
    SDL_CopyGPUTextureToTexture(cp, &la, &lb, 4, 4, 1, false);
    SDL_GPUTextureRegion rb = {b, 0, 0, 0, 0, 0, 4, 4, 1};
    SDL_GPUTextureTransferInfo dst = {td, 0, 4, 4};
    SDL_DownloadFromGPUTexture(cp, &rb, &dst);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    Uint8 *out = (Uint8 *)SDL_MapGPUTransferBuffer(S.dev, td, false);
    if (out) {
        int bad = -1;
        for (int i = 0; i < 64; i++) {
            if (out[i] != data[i]) {
                bad = i;
                break;
            }
        }
        CK(bad < 0, "texture upload->copy->download differs at byte %d (got %d, expected %d)", bad, bad >= 0 ? out[bad] : 0, bad >= 0 ? data[bad] : 0);
    }
    SDL_UnmapGPUTransferBuffer(S.dev, td);
    SDL_ReleaseGPUTexture(S.dev, a);
    SDL_ReleaseGPUTexture(S.dev, b);
    SDL_ReleaseGPUTransferBuffer(S.dev, tu);
    SDL_ReleaseGPUTransferBuffer(S.dev, td);

    begin_test("S38 BUFFER UPLOAD/COPY/DOWNLOAD");
    Uint8 bd[256];
    for (int i = 0; i < 256; i++) {
        bd[i] = (Uint8)(255 - i);
    }
    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, 256, 0};
    SDL_GPUBuffer *b1 = SDL_CreateGPUBuffer(S.dev, &bi), *b2 = SDL_CreateGPUBuffer(S.dev, &bi);
    SDL_GPUTransferBufferCreateInfo u2 = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 256, 0}, d2 = {SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, 256, 0};
    SDL_GPUTransferBuffer *tu2 = SDL_CreateGPUTransferBuffer(S.dev, &u2), *td2 = SDL_CreateGPUTransferBuffer(S.dev, &d2);
    if (!b1 || !b2 || !tu2 || !td2) {
        fail("resources: %s", SDL_GetError());
        return;
    }
    m = SDL_MapGPUTransferBuffer(S.dev, tu2, false);
    SDL_memcpy(m, bd, 256);
    SDL_UnmapGPUTransferBuffer(S.dev, tu2);
    cb = SDL_AcquireGPUCommandBuffer(S.dev);
    cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation s2 = {tu2, 0};
    SDL_GPUBufferRegion r1 = {b1, 0, 256};
    SDL_UploadToGPUBuffer(cp, &s2, &r1, false);
    SDL_GPUBufferLocation l1 = {b1, 0}, l2 = {b2, 0};
    SDL_CopyGPUBufferToBuffer(cp, &l1, &l2, 256, false);
    SDL_GPUBufferRegion r2 = {b2, 0, 256};
    SDL_GPUTransferBufferLocation d3 = {td2, 0};
    SDL_DownloadFromGPUBuffer(cp, &r2, &d3);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    out = (Uint8 *)SDL_MapGPUTransferBuffer(S.dev, td2, false);
    CK(out && SDL_memcmp(out, bd, 256) == 0, "buffer upload->copy->download differs");
    SDL_UnmapGPUTransferBuffer(S.dev, td2);
    SDL_ReleaseGPUBuffer(S.dev, b1);
    SDL_ReleaseGPUBuffer(S.dev, b2);
    SDL_ReleaseGPUTransferBuffer(S.dev, tu2);
    SDL_ReleaseGPUTransferBuffer(S.dev, td2);
}

static void sc_fences(void)
{
    begin_test("S39 FENCES");
    SDL_GPUTexture *rt = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    if (!rt) {
        return;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPURenderPass *rp = begin_pass(cb, rt, 1, 0, 0, 1);
    SDL_EndGPURenderPass(rp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    CK(f != NULL, "no fence");
    if (f) {
        Uint64 t0 = SDL_GetTicks();
        while (!SDL_QueryGPUFence(S.dev, f) && SDL_GetTicks() - t0 < 2000) {
            SDL_Delay(1);
        }
        CK(SDL_QueryGPUFence(S.dev, f), "the fence does not complete in 2 s");
        CK(SDL_WaitForGPUFences(S.dev, true, &f, 1), "WaitForFences failed");
        SDL_ReleaseGPUFence(S.dev, f);
    }
    CK(SDL_WaitForGPUIdle(S.dev), "WaitForGPUIdle failed");
    S.cur->thumb = rt;
}

static void expect_error(const char *label, bool failed_as_expected)
{
    begin_test("ERR %s", label);
    if (!failed_as_expected) {
        fail("it should have failed with an explicit error and did not");
        return;
    }
    const char *e = SDL_GetError();
    if (!e || !*e) {
        fail("failure without an error message");
    } else if (!SDL_strstr(e, "GX2") && !SDL_strstr(e, "not supported")) {
        snprintf(S.cur->msg, sizeof(S.cur->msg), "msg: %.100s", e);
    } else {
        snprintf(S.cur->msg, sizeof(S.cur->msg), "%.150s", e);
    }
}

static void sc_errors(void)
{
    SDL_GPUComputePipelineCreateInfo ci;
    SDL_zero(ci);
    ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    ci.code = (const Uint8 *)"x";
    ci.code_size = 1;
    ci.entrypoint = "main";
    ci.threadcount_x = ci.threadcount_y = ci.threadcount_z = 1;
    SDL_ClearError();
    SDL_GPUComputePipeline *cp = SDL_CreateGPUComputePipeline(S.dev, &ci);
    expect_error("COMPUTE PIPELINE", cp == NULL);

    /* asked, not created: in debug mode SDL_gpu asserts on an unsupported usage */
    begin_test("ERR COMPUTE STORAGE TEXTURE");
    CK(!SDL_GPUTextureSupportsFormat(S.dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_SIMULTANEOUS_READ_WRITE),
       "it should not be reported as supported");

    SDL_GPUShaderCreateInfo si;
    SDL_zero(si);
    si.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    si.code = tex_gsh;
    si.code_size = tex_gsh_len;
    si.entrypoint = "main";
    si.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    si.num_samplers = 0;   /* the shader has one, at binding 0 */
    SDL_ClearError();
    SDL_GPUShader *sh = SDL_CreateGPUShader(S.dev, &si);
    expect_error("UNDECLARED SAMPLER", sh == NULL);

    begin_test("ERR BC7 FORMAT NOT SUPPORTED");
    CK(!SDL_GPUTextureSupportsFormat(S.dev, SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER),
       "BC7 must not be advertised as supported");
    begin_test("ERR MSAA INTEGER NOT ADVERTISED");
    CK(!SDL_GPUTextureSupportsSampleCount(S.dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UINT, SDL_GPU_SAMPLECOUNT_4),
       "multisample must not be advertised for integer formats");
}

void scenes_init(void)
{
    begin_test("INIT SHADERS AND SAMPLERS");
    g_col_vs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_col_fs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    g_inst_vs = mk_shader(inst_gsh, inst_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_locs_vs = mk_shader(locs_gsh, locs_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_tex_vs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_tex_fs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    g_tex2_fs = mk_shader(tex2_gsh, tex2_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 0);
    g_multi_vs = mk_shader(multi_gsh, multi_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 2);
    g_multi_fs = mk_shader(multi_gsh, multi_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 2);
    g_mrt_fs = mk_shader(mrt_gsh, mrt_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    g_mrt4_fs = mk_shader(mrt4_gsh, mrt4_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    g_samp_nearest = mk_sampler(SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
    g_samp_linear = mk_sampler(SDL_GPU_FILTER_LINEAR, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
}

#include "scenes_ext.c"
#include "scenes_storage.c"
#include "scenes_compute.c"
#include "scenes_subres.c"
#include "scenes_bgra.c"
#include "scenes_hdr.c"
#include "scenes_rt.c"
#include "scenes_msaa.c"

void scenes_run_all(void)
{
    sc_clear();
    sc_triangle();
    sc_indexed();
    sc_instances();
    sc_uniforms();
    sc_multi_ubo();
    sc_locs();
    sc_unorm8();
    sc_many_draws();
    sc_texture_upload();
    sc_filter_wrap();
    sc_mipmaps();
    sc_two_samplers();
    sc_formats();
    sc_blend();
    sc_depth();
    sc_stencil();
    sc_cull();
    sc_viewport_scissor();
    sc_orientation();
    sc_primitives();
    sc_mrt();
    sc_mrt4();
    sc_rt_chain();
    sc_cycle_upload();
    sc_copies();
    sc_fences();
    scenes_run_ext();
    sc_storage();
    sc_errors();
    sc_compute();
    sc_subres();
    sc_bgra();
    sc_hdr();
    sc_rt_channels();
    sc_msaa();
}
