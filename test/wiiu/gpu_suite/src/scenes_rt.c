/* Color targets with one and two channels. Each test clears the target, draws over its right half and compares the raw texels of a
 * download: the left half must hold the clear color and the right half the drawn one. Included from scenes.c. */

typedef enum
{
    RT_UN8,
    RT_SN8,
    RT_UN16,
    RT_SN16,
    RT_F16,
    RT_F32,
    RT_U8,
    RT_U16,
    RT_U32,
    RT_I8,
    RT_I16,
    RT_I32
} RtKind;

typedef struct
{
    const char *name;
    SDL_GPUTextureFormat fmt;
    RtKind kind;
    int channels;
} RtCase;

#define RTC(n, k, c) {#n, SDL_GPU_TEXTUREFORMAT_##n, k, c}
static const RtCase kRt[] = {
    RTC(R8_UNORM, RT_UN8, 1),   RTC(R8G8_UNORM, RT_UN8, 2),   RTC(R8_SNORM, RT_SN8, 1),   RTC(R8G8_SNORM, RT_SN8, 2),
    RTC(R16_UNORM, RT_UN16, 1), RTC(R16G16_UNORM, RT_UN16, 2), RTC(R16_SNORM, RT_SN16, 1), RTC(R16G16_SNORM, RT_SN16, 2),
    RTC(R16_FLOAT, RT_F16, 1),  RTC(R16G16_FLOAT, RT_F16, 2), RTC(R32_FLOAT, RT_F32, 1),  RTC(R32G32_FLOAT, RT_F32, 2),
    RTC(R8_UINT, RT_U8, 1),     RTC(R8G8_UINT, RT_U8, 2),     RTC(R16_UINT, RT_U16, 1),   RTC(R16G16_UINT, RT_U16, 2),
    RTC(R32_UINT, RT_U32, 1),   RTC(R32G32_UINT, RT_U32, 2),  RTC(R8_INT, RT_I8, 1),      RTC(R8G8_INT, RT_I8, 2),
    RTC(R16_INT, RT_I16, 1),    RTC(R16G16_INT, RT_I16, 2),   RTC(R32_INT, RT_I32, 1),    RTC(R32G32_INT, RT_I32, 2),
};
#undef RTC

static int rt_size(RtKind k)
{
    return (k == RT_UN8 || k == RT_SN8 || k == RT_U8 || k == RT_I8) ? 1 : (k == RT_F32 || k == RT_U32 || k == RT_I32) ? 4 : 2;
}

/* One component of a downloaded texel (native byte order) as a number. */
static double rt_value(const Uint8 *p, RtKind k)
{
    Uint8 u8;
    Uint16 u16;
    Uint32 u32;
    float f;
    switch (rt_size(k)) {
    case 1:
        u8 = *p;
        return k == RT_UN8 ? u8 / 255.0 : k == RT_SN8 ? (Sint8)u8 / 127.0 : k == RT_I8 ? (Sint8)u8 : u8;
    case 2:
        SDL_memcpy(&u16, p, 2);
        if (k == RT_F16) {
            int e = (u16 >> 10) & 31, m = u16 & 1023;
            double v = e ? (1024 + m) / 1024.0 * SDL_pow(2.0, e - 15) : m / 1024.0 * SDL_pow(2.0, -14);
            return (u16 & 0x8000) ? -v : v;
        }
        return k == RT_UN16 ? u16 / 65535.0 : k == RT_SN16 ? (Sint16)u16 / 32767.0 : k == RT_I16 ? (Sint16)u16 : u16;
    default:
        SDL_memcpy(&u32, p, 4);
        SDL_memcpy(&f, p, 4);
        return k == RT_F32 ? f : k == RT_I32 ? (double)(Sint32)u32 : (double)u32;
    }
}

static Uint8 *rt_download(SDL_GPUTexture *t, Uint32 bytes)
{
    SDL_GPUTransferBufferCreateInfo tbi = {SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, bytes, 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(S.dev, &tbi);
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureRegion src;
    SDL_zero(src);
    src.texture = t;
    src.w = src.h = 16;
    src.d = 1;
    SDL_GPUTextureTransferInfo dst = {tb, 0, 16, 16};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    submit_wait(cb);
    Uint8 *out = (Uint8 *)SDL_malloc(bytes);
    void *map = SDL_MapGPUTransferBuffer(S.dev, tb, false);
    SDL_memcpy(out, map, bytes);
    SDL_UnmapGPUTransferBuffer(S.dev, tb);
    SDL_ReleaseGPUTransferBuffer(S.dev, tb);
    return out;
}

static void rt_check(const RtCase *c, const Uint8 *img, int x, int y, const float *want, const char *what)
{
    const int cs = rt_size(c->kind);
    const Uint8 *px = img + (y * 16 + x) * cs * c->channels;
    const double tol = c->kind >= RT_U8 ? 0.0 : (cs == 1 ? 0.01 : 0.002);
    double got[2] = {0, 0};
    for (int i = 0; i < c->channels; i++) {
        got[i] = rt_value(px + i * cs, c->kind);
    }
    for (int i = 0; i < c->channels; i++) {
        if (SDL_fabs(got[i] - want[i]) > tol) {
            fail("%s: got (%g,%g), expected (%g,%g)", what, got[0], got[1], (double)want[0], (double)want[c->channels - 1]);
            return;
        }
    }
}

static void sc_rt_channels(void)
{
    SDL_GPUShader *fu = mk_shader(outu_gsh, outu_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader *fi = mk_shader(outi_gsh, outi_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    for (unsigned n = 0; n < SDL_arraysize(kRt); n++) {
        const RtCase *c = &kRt[n];
        const bool uint_t = c->kind >= RT_U8 && c->kind <= RT_U32, int_t = c->kind >= RT_I8;
        float clear[4] = {0.2f, 0.4f, 0, 1}, draw[4] = {0.6f, 0.8f, 0, 1};
        if (uint_t) {
            clear[0] = 5, clear[1] = 9, draw[0] = 100, draw[1] = 50;
        } else if (int_t) {
            clear[0] = -5, clear[1] = 9, draw[0] = 100, draw[1] = -50;
        }
        begin_test("RT %s", c->name);
        /* SDL does not allow sampler usage on integer formats */
        const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | ((uint_t || int_t) ? 0 : SDL_GPU_TEXTUREUSAGE_SAMPLER);
        if (!SDL_GPUTextureSupportsFormat(S.dev, c->fmt, SDL_GPU_TEXTURETYPE_2D, usage)) {
            fail("the driver says it is not supported");
            continue;
        }
        SDL_GPUTextureCreateInfo ti;
        SDL_zero(ti);
        ti.type = SDL_GPU_TEXTURETYPE_2D;
        ti.format = c->fmt;
        ti.usage = usage;
        ti.width = ti.height = 16;
        ti.layer_count_or_depth = 1;
        ti.num_levels = 1;
        SDL_GPUTexture *rt = SDL_CreateGPUTexture(S.dev, &ti);
        PipeCfg pc;
        SDL_zero(pc);
        pc.vs = g_col_vs;
        pc.fs = uint_t ? fu : int_t ? fi : g_col_fs;
        pc.cfmt[0] = c->fmt;
        SDL_GPUGraphicsPipeline *p = mk_pipe(&pc);
        /* right half, with a vertex color of 1: the tint is the value */
        Vtx v[6] = {{0, -1, 0.5f, 1, 1, 1, 1}, {1, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},
                    {0, -1, 0.5f, 1, 1, 1, 1}, {1, 1, 0.5f, 1, 1, 1, 1},  {0, 1, 0.5f, 1, 1, 1, 1}};
        SDL_GPUBuffer *vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, v, sizeof(v));
        if (!rt || !p || !vb) {
            continue;
        }
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPURenderPass *rp = begin_pass(cb, rt, clear[0], clear[1], clear[2], clear[3]);
        SDL_BindGPUGraphicsPipeline(rp, p);
        SDL_GPUBufferBinding bind = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &bind, 1);
        push_identity(cb);
        push_tint(cb, draw[0], draw[1], draw[2], draw[3]);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        submit_wait(cb);
        if (!uint_t && !int_t) {
            S.cur->thumb = rt;   /* integer textures cannot be drawn on screen with a float sampler */
        }
        if (g_no_readback) {
            skip("no render target readback on this emulator");
        } else {
            Uint8 *img = rt_download(rt, 16 * 16 * (Uint32)(rt_size(c->kind) * c->channels));
            rt_check(c, img, 12, 8, draw, "draw");
            rt_check(c, img, 3, 8, clear, "clear");
            SDL_free(img);
        }
        SDL_ReleaseGPUBuffer(S.dev, vb);
        SDL_ReleaseGPUGraphicsPipeline(S.dev, p);
    }
    SDL_ReleaseGPUShader(S.dev, fu);
    SDL_ReleaseGPUShader(S.dev, fi);
}
