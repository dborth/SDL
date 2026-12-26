/* Compute writes to one mip level / layer / face, or to a whole 3D volume. Included by scenes.c after scenes_compute.c.
 * Every subresource is filled from the CPU first; after the dispatch the bound one must hold the kernel's texels and all the
 * others must still hold their own. */
#include "sub8_cs_gsh.h"
#include "subf_cs_gsh.h"
#include "subvol_cs_gsh.h"

typedef struct
{
    const char *name;
    SDL_GPUTextureType type;
    bool rgba32f;
    Uint32 w, h, layers, levels;   /* layers: depth of a 3D texture */
    Uint32 mip, layer;             /* bound subresource (3D textures: layer 0, the whole volume) */
    Uint32 half;                   /* write the left half only */
    bool volume;                   /* image3D kernel: the whole mip must be written */
} SubCase;

static void sub_texel(const SubCase *c, Uint32 x, Uint32 y, Uint32 m, Uint32 l, bool written, Uint8 *out)
{
    const Uint32 seed = c->volume && written ? 40u + l : 40u;
    const Uint32 v[4] = {written ? x : 200u, written ? y : m * 16u + l, written ? seed : 77u, 255u};
    if (c->rgba32f) {
        const float f[4] = {(float)v[0], (float)v[1], (float)v[2], written ? 1.0f : (float)v[3]};
        SDL_memcpy(out, f, 16);
    } else {
        for (int k = 0; k < 4; k++) {
            out[k] = (Uint8)v[k];
        }
    }
}

static Uint32 sub_layers(const SubCase *c, Uint32 m)
{
    return c->type == SDL_GPU_TEXTURETYPE_3D ? SDL_max(1u, c->layers >> m) : c->layers;
}

static SDL_GPUTextureRegion sub_region(const SubCase *c, SDL_GPUTexture *t, Uint32 m, Uint32 l)
{
    SDL_GPUTextureRegion r;
    SDL_zero(r);
    r.texture = t;
    r.mip_level = m;
    if (c->type == SDL_GPU_TEXTURETYPE_3D) {
        r.z = l;
    } else {
        r.layer = l;
    }
    r.w = SDL_max(1u, c->w >> m);
    r.h = SDL_max(1u, c->h >> m);
    r.d = 1;
    return r;
}

/* Fills (upload) or checks (download) every subresource. `after`: the dispatch has run. */
static void sub_pass(const SubCase *c, SDL_GPUTexture *t, bool upload, bool after)
{
    const Uint32 bpp = c->rgba32f ? 16 : 4;
    Uint32 bad_bound = 0, bad_other = 0, bad_subs = 0;
    char first[96] = "";
    for (Uint32 m = 0; m < c->levels; m++) {
        for (Uint32 l = 0; l < sub_layers(c, m); l++) {
            const SDL_GPUTextureRegion r = sub_region(c, t, m, l);
            SDL_GPUTransferBuffer *tb = cs_transfer(upload ? SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD : SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
                                                    r.w * r.h * bpp);
            if (!tb) {
                fail("transfer buffer: %s", SDL_GetError());
                return;
            }
            SDL_GPUTextureTransferInfo info = {tb, 0, r.w, r.h};
            const bool bound = m == c->mip && (c->volume || l == c->layer);
            if (upload) {
                Uint8 *p = (Uint8 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
                for (Uint32 y = 0; y < r.h; y++) {
                    for (Uint32 x = 0; x < r.w; x++) {
                        sub_texel(c, x, y, m, l, false, p + (y * r.w + x) * bpp);
                    }
                }
                SDL_UnmapGPUTransferBuffer(S.dev, tb);
            }
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
            if (upload) {
                SDL_UploadToGPUTexture(cp, &info, &r, false);
            } else {
                SDL_DownloadFromGPUTexture(cp, &r, &info);
            }
            SDL_EndGPUCopyPass(cp);
            submit_wait(cb);
            if (!upload) {
                const Uint8 *p = (const Uint8 *)SDL_MapGPUTransferBuffer(S.dev, tb, false);
                Uint32 bad = 0;
                for (Uint32 y = 0; y < r.h; y++) {
                    for (Uint32 x = 0; x < r.w; x++) {
                        Uint8 want[16];
                        sub_texel(c, x, y, m, l, after && bound && !(c->half && x >= r.w / 2), want);
                        const Uint8 *got = p + (y * r.w + x) * bpp;
                        if (SDL_memcmp(got, want, bpp) && !bad++ && !first[0]) {
                            snprintf(first, sizeof(first), "mip %u layer %u (%u,%u) got %02x%02x%02x%02x want %02x%02x%02x%02x",
                                     (unsigned)m, (unsigned)l, (unsigned)x, (unsigned)y, got[0], got[1], got[2], got[3], want[0],
                                     want[1], want[2], want[3]);
                        }
                    }
                }
                SDL_UnmapGPUTransferBuffer(S.dev, tb);
                bad_subs += bad != 0;
                if (bound) {
                    bad_bound += bad;
                } else {
                    bad_other += bad;
                }
            }
            SDL_ReleaseGPUTransferBuffer(S.dev, tb);
        }
    }
    if (bad_bound || bad_other) {
        SDL_Log("%s: %s: bound %u texels wrong, others %u (%u subresources); %s", c->name, after ? "after" : "BASELINE",
                (unsigned)bad_bound, (unsigned)bad_other, (unsigned)bad_subs, first);
        fail("%s bound=%u other=%u subs=%u %s", after ? "" : "BASELINE", (unsigned)bad_bound, (unsigned)bad_other,
             (unsigned)bad_subs, first);
    }
}

static void sub_case(const SubCase *c)
{
    if (!cs_begin(c->name)) {
        return;
    }
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = c->type;
    ti.format = c->rgba32f ? SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    ti.width = c->w;
    ti.height = c->h;
    ti.layer_count_or_depth = c->layers;
    ti.num_levels = c->levels;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(S.dev, &ti);
    SDL_GPUComputePipeline *p = c->volume  ? cs_image_pipe(subvol_cs_gsh, subvol_cs_gsh_len, 1)
                                : c->rgba32f ? cs_image_pipe(subf_cs_gsh, subf_cs_gsh_len, 1)
                                             : cs_image_pipe(sub8_cs_gsh, sub8_cs_gsh_len, 1);
    if (!t) {
        fail("CreateTexture: %s", SDL_GetError());
    } else if (p) {
        sub_pass(c, t, true, false);
        sub_pass(c, t, false, false);   /* upload and download of each subresource work by themselves */
        const Uint32 u[4] = {40, c->half, 0, 0};
        const Uint32 w = SDL_max(1u, c->w >> c->mip), h = SDL_max(1u, c->h >> c->mip);
        SDL_GPUStorageTextureReadWriteBinding bind;
        SDL_zero(bind);
        bind.texture = t;
        bind.mip_level = c->mip;
        bind.layer = c->layer;
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof(u));
        SDL_GPUComputePass *cp = SDL_BeginGPUComputePass(cb, &bind, 1, NULL, 0);
        SDL_BindGPUComputePipeline(cp, p);
        SDL_DispatchGPUCompute(cp, (w + 7) / 8, (h + 7) / 8, c->volume ? sub_layers(c, c->mip) : 1);
        SDL_EndGPUComputePass(cp);
        submit_wait(cb);
        sub_pass(c, t, false, true);
    }
    SDL_ReleaseGPUTexture(S.dev, t);
    SDL_ReleaseGPUComputePipeline(S.dev, p);
    cs_mark("end", c->name);
}

static void sc_subres(void)
{
#define T2D SDL_GPU_TEXTURETYPE_2D
#define ARR SDL_GPU_TEXTURETYPE_2D_ARRAY
#define CUB SDL_GPU_TEXTURETYPE_CUBE
#define VOL SDL_GPU_TEXTURETYPE_3D
    static const SubCase cases[] = {
        /* name                     type  f32    w    h  layers levels mip layer half volume */
        {"C37 WRITE 2D MIP 0 OF 4", T2D, false,  64,  64,  1, 4, 0, 0, 0, false},
        {"C38 WRITE 2D MIP 1", T2D, false,  64,  64,  1, 4, 1, 0, 0, false},
        {"C39 WRITE 2D MIP 3 8X8", T2D, false,  64,  64,  1, 4, 3, 0, 0, false},
        {"C40 WRITE 2D NPOT MIP 2 HALF", T2D, false, 100,  60,  1, 4, 2, 0, 1, false},
        {"C41 WRITE ARRAY LAYER 0", ARR, false,  64,  64,  4, 1, 0, 0, 0, false},
        {"C42 WRITE ARRAY LAYER 2", ARR, false,  64,  64,  4, 1, 0, 2, 0, false},
        {"C43 WRITE ARRAY LAYER 3 MIP 1", ARR, false,  64,  64,  4, 3, 1, 3, 1, false},
        {"C44 WRITE CUBE FACE 4", CUB, false,  64,  64,  6, 1, 0, 4, 0, false},
        {"C45 WRITE CUBE FACE 5 MIP 2", CUB, false,  64,  64,  6, 3, 2, 5, 0, false},
        {"C46 WRITE RGBA32F LAYER 1 MIP 1", ARR, true,   64,  64,  3, 3, 1, 1, 1, false},
        {"C47 WRITE 3D VOLUME", VOL, false,  32,  32,  8, 1, 0, 0, 0, true},
        {"C48 WRITE 3D VOLUME HALF", VOL, false,  32,  32,  8, 1, 0, 0, 1, true},
        {"C49 WRITE 3D VOLUME MIP 1", VOL, false,  32,  32,  8, 3, 1, 0, 0, true},
    };
    for (size_t i = 0; i < SDL_arraysize(cases); i++) {
        sub_case(&cases[i]);
    }
}
