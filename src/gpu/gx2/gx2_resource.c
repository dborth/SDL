/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

/* Resources of the SDL_gpu -> GX2 driver: formats, buffers, textures (GPU tiling), samplers, shaders and copy passes. */
/* Compiled inside gx2_driver.c (single translation unit). */

#define COMP_RGBA GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_B, GX2_SQ_SEL_A)
#define COMP_BGRA GX2_COMP_MAP(GX2_SQ_SEL_B, GX2_SQ_SEL_G, GX2_SQ_SEL_R, GX2_SQ_SEL_A)
#define COMP_A8   GX2_COMP_MAP(GX2_SQ_SEL_0, GX2_SQ_SEL_0, GX2_SQ_SEL_0, GX2_SQ_SEL_R)
#define COMP_R001 GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_0, GX2_SQ_SEL_0, GX2_SQ_SEL_1)   /* Vulkan semantics: one channel -> (r,0,0,1) */
#define COMP_RG01 GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_0, GX2_SQ_SEL_1)   /* two channels -> (r,g,0,1) */
#define COMP_RGB1 GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_B, GX2_SQ_SEL_1)   /* no alpha -> a=1 */

/* ---------- formats ---------- */

bool GX2D_FormatInfo(SDL_GPUTextureFormat f, GX2SurfaceFormat *out, bool *is_depth, Uint32 *bpp, bool *compressed,
                     int *bytes_swap, uint32_t *comp, bool *srgb)
{
    GX2SurfaceFormat g = GX2_SURFACE_FORMAT_INVALID;
    bool d = false, c = false, s = false;
    Uint32 b = 0;
    int sw = 0;
    uint32_t cm = COMP_RGBA;
    switch (f) {
    case SDL_GPU_TEXTUREFORMAT_A8_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R8; b = 1; cm = COMP_A8; break;
    case SDL_GPU_TEXTUREFORMAT_R8_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R8; b = 1; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R8_G8; b = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8; b = 4; break;
    case SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8; b = 4; cm = COMP_BGRA; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB: g = GX2_SURFACE_FORMAT_SRGB_R8_G8_B8_A8; b = 4; s = true; break;
    case SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB: g = GX2_SURFACE_FORMAT_SRGB_R8_G8_B8_A8; b = 4; cm = COMP_BGRA; s = true; break;
    case SDL_GPU_TEXTUREFORMAT_B5G6R5_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R5_G6_B5; b = 2; sw = 2; cm = COMP_RGB1; break;
    case SDL_GPU_TEXTUREFORMAT_R16_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R16; b = 2; sw = 2; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R16_G16; b = 4; sw = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R16_G16_B16_A16; b = 8; sw = 2; break;
    case SDL_GPU_TEXTUREFORMAT_R8_SNORM: g = GX2_SURFACE_FORMAT_SNORM_R8; b = 1; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8_SNORM: g = GX2_SURFACE_FORMAT_SNORM_R8_G8; b = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_SNORM: g = GX2_SURFACE_FORMAT_SNORM_R8_G8_B8_A8; b = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R16_SNORM: g = GX2_SURFACE_FORMAT_SNORM_R16; b = 2; sw = 2; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16_SNORM: g = GX2_SURFACE_FORMAT_SNORM_R16_G16; b = 4; sw = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_SNORM: g = GX2_SURFACE_FORMAT_SNORM_R16_G16_B16_A16; b = 8; sw = 2; break;
    case SDL_GPU_TEXTUREFORMAT_R16_FLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R16; b = 2; sw = 2; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R16_G16; b = 4; sw = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R16_G16_B16_A16; b = 8; sw = 2; break;
    case SDL_GPU_TEXTUREFORMAT_R11G11B10_UFLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R11_G11_B10; b = 4; sw = 4; cm = COMP_RGB1; break;
    case SDL_GPU_TEXTUREFORMAT_R32_FLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R32; b = 4; cm = COMP_R001; sw = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R32_G32; b = 8; sw = 4; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R32_G32_B32_A32; b = 16; sw = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R8_UINT: g = GX2_SURFACE_FORMAT_UINT_R8; b = 1; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8_UINT: g = GX2_SURFACE_FORMAT_UINT_R8_G8; b = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UINT: g = GX2_SURFACE_FORMAT_UINT_R8_G8_B8_A8; b = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R16_UINT: g = GX2_SURFACE_FORMAT_UINT_R16; b = 2; sw = 2; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16_UINT: g = GX2_SURFACE_FORMAT_UINT_R16_G16; b = 4; sw = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT: g = GX2_SURFACE_FORMAT_UINT_R16_G16_B16_A16; b = 8; sw = 2; break;
    case SDL_GPU_TEXTUREFORMAT_R32_UINT: g = GX2_SURFACE_FORMAT_UINT_R32; b = 4; cm = COMP_R001; sw = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R32G32_UINT: g = GX2_SURFACE_FORMAT_UINT_R32_G32; b = 8; sw = 4; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT: g = GX2_SURFACE_FORMAT_UINT_R32_G32_B32_A32; b = 16; sw = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R8_INT: g = GX2_SURFACE_FORMAT_SINT_R8; b = 1; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8_INT: g = GX2_SURFACE_FORMAT_SINT_R8_G8; b = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_INT: g = GX2_SURFACE_FORMAT_SINT_R8_G8_B8_A8; b = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R16_INT: g = GX2_SURFACE_FORMAT_SINT_R16; b = 2; sw = 2; cm = COMP_R001; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16_INT: g = GX2_SURFACE_FORMAT_SINT_R16_G16; b = 4; sw = 2; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_INT: g = GX2_SURFACE_FORMAT_SINT_R16_G16_B16_A16; b = 8; sw = 2; break;
    case SDL_GPU_TEXTUREFORMAT_R32_INT: g = GX2_SURFACE_FORMAT_SINT_R32; b = 4; cm = COMP_R001; sw = 4; break;
    case SDL_GPU_TEXTUREFORMAT_R32G32_INT: g = GX2_SURFACE_FORMAT_SINT_R32_G32; b = 8; sw = 4; cm = COMP_RG01; break;
    case SDL_GPU_TEXTUREFORMAT_R32G32B32A32_INT: g = GX2_SURFACE_FORMAT_SINT_R32_G32_B32_A32; b = 16; sw = 4; break;
    case SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM: g = GX2_SURFACE_FORMAT_UNORM_BC1; b = 8; c = true; break;
    case SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM: g = GX2_SURFACE_FORMAT_UNORM_BC2; b = 16; c = true; break;
    case SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM: g = GX2_SURFACE_FORMAT_UNORM_BC3; b = 16; c = true; break;
    case SDL_GPU_TEXTUREFORMAT_BC4_R_UNORM: g = GX2_SURFACE_FORMAT_UNORM_BC4; b = 8; c = true; break;
    case SDL_GPU_TEXTUREFORMAT_BC5_RG_UNORM: g = GX2_SURFACE_FORMAT_UNORM_BC5; b = 16; c = true; break;
    case SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM_SRGB: g = GX2_SURFACE_FORMAT_SRGB_BC1; b = 8; c = true; s = true; break;
    case SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM_SRGB: g = GX2_SURFACE_FORMAT_SRGB_BC2; b = 16; c = true; s = true; break;
    case SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM_SRGB: g = GX2_SURFACE_FORMAT_SRGB_BC3; b = 16; c = true; s = true; break;
    case SDL_GPU_TEXTUREFORMAT_D16_UNORM: g = GX2_SURFACE_FORMAT_UNORM_R16; b = 2; d = true; break;   /* unverified */
    case SDL_GPU_TEXTUREFORMAT_D24_UNORM:
    case SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT:
    case SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT: g = GX2_SURFACE_FORMAT_FLOAT_D24_S8; b = 4; d = true; break;
    case SDL_GPU_TEXTUREFORMAT_D32_FLOAT: g = GX2_SURFACE_FORMAT_FLOAT_R32; b = 4; d = true; break;
    default:
        return false;   /* BC6H/BC7/ASTC, B5G5R5A1, B4G4R4A4, R10G10B10A2: not available in GX2 or not verified */
    }
    *out = g;
    *is_depth = d;
    *bpp = b;
    *compressed = c;
    *bytes_swap = sw;
    *comp = cm;
    *srgb = s;
    return true;
}

static bool GX2D_ComputeWritable(SDL_GPUTextureFormat f)
{
    switch (f) {
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM:
    case SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT:
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT:
    case SDL_GPU_TEXTUREFORMAT_R32_FLOAT:
    case SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT:
    case SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT:
    case SDL_GPU_TEXTUREFORMAT_R32_UINT:
    case SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT:
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_SNORM:
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UINT:
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_INT:
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT:
    case SDL_GPU_TEXTUREFORMAT_R16G16B16A16_INT:
        return true;
    default:
        return false;
    }
}

/* ---------- buffers ---------- */

static SDL_GPUBuffer *GX2D_CreateBuffer(SDL_GPURenderer *driverData, SDL_GPUBufferUsageFlags usage, Uint32 size, const char *name)
{
    (void)driverData;
    (void)name;
    /* Storage buffers are read by the shaders with a native fetch (see BindStorageBuffers); compute writes them through the
     * export region (gx2_compute.c). */
    GX2DBuffer *b = (GX2DBuffer *)SDL_calloc(1, sizeof(*b));
    if (!b) {
        return NULL;
    }
    b->size = size;
    b->usage = usage;
    /* whole cache lines: compute output is invalidated in the CPU cache, which must not touch a neighbour's data */
    b->data = GX2D_Alloc((size + GX2D_FETCH_SLACK + 31u) & ~31u, GX2_UNIFORM_BLOCK_ALIGNMENT);
    if (!b->data) {
        SDL_free(b);
        SDL_SetError("SDL_gpu/GX2: out of memory for a buffer of %u bytes", (unsigned)size);
        return NULL;
    }
    return (SDL_GPUBuffer *)b;
}

static void FreeBufferData(GX2DRenderer *r, void *p)
{
    (void)r;
    GX2D_Free(p);
}

static void FreeBufferStruct(GX2DRenderer *r, void *p)
{
    GX2DBuffer *b = (GX2DBuffer *)p;
    FreeBufferData(r, b->data);
    SDL_free(b);
}

static void GX2D_ReleaseBuffer(SDL_GPURenderer *driverData, SDL_GPUBuffer *buffer)
{
    GX2DBuffer *b = (GX2DBuffer *)buffer;
    if (b->queued) {
        b->released = true;   /* released when the queued work has run */
        return;
    }
    GX2D_Defer((GX2DRenderer *)driverData, FreeBufferStruct, buffer);
}

static SDL_GPUTransferBuffer *GX2D_CreateTransferBuffer(SDL_GPURenderer *driverData, SDL_GPUTransferBufferUsage usage,
                                                        Uint32 size, const char *name)
{
    (void)driverData;
    (void)name;
    GX2DTransferBuffer *t = (GX2DTransferBuffer *)SDL_calloc(1, sizeof(*t));
    if (!t) {
        return NULL;
    }
    t->size = size;
    t->usage = usage;
    t->data = GX2D_Alloc(size, 0x100);
    if (!t->data) {
        SDL_free(t);
        SDL_SetError("SDL_gpu/GX2: out of memory for a transfer buffer of %u bytes", (unsigned)size);
        return NULL;
    }
    return (SDL_GPUTransferBuffer *)t;
}

static void FreeTransfer(GX2DRenderer *r, void *p)
{
    GX2DTransferBuffer *t = (GX2DTransferBuffer *)p;
    (void)r;
    GX2D_Free(t->data);
    SDL_free(t);
}

static void GX2D_ReleaseTransferBuffer(SDL_GPURenderer *driverData, SDL_GPUTransferBuffer *tb)
{
    GX2DTransferBuffer *t = (GX2DTransferBuffer *)tb;
    if (t->queued) {
        t->released = true;   /* released when the queued work has run */
        return;
    }
    /* a pending download may read/write it until the submit retires */
    GX2D_Defer((GX2DRenderer *)driverData, FreeTransfer, tb);
}

static void *GX2D_MapTransferBuffer(SDL_GPURenderer *driverData, SDL_GPUTransferBuffer *tb, bool cycle)
{
    (void)driverData;
    (void)cycle;
    return ((GX2DTransferBuffer *)tb)->data;
}

static void GX2D_UnmapTransferBuffer(SDL_GPURenderer *driverData, SDL_GPUTransferBuffer *tb)
{
    (void)driverData;
    GX2DTransferBuffer *t = (GX2DTransferBuffer *)tb;
    if (t->usage == SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD) {
        DCFlushRange(t->data, t->size);
    }
}

/* ---------- textures ---------- */

static GX2SurfaceDim DimFor(SDL_GPUTextureType t)
{
    switch (t) {
    case SDL_GPU_TEXTURETYPE_2D_ARRAY: return GX2_SURFACE_DIM_TEXTURE_2D_ARRAY;
    case SDL_GPU_TEXTURETYPE_3D: return GX2_SURFACE_DIM_TEXTURE_3D;
    case SDL_GPU_TEXTURETYPE_CUBE: return GX2_SURFACE_DIM_TEXTURE_CUBE;
    default: return GX2_SURFACE_DIM_TEXTURE_2D;
    }
}

static void Mem1ListAdd(GX2DRenderer *r, GX2DTexture *t)
{
    t->next_rt = r->mem1_list;
    r->mem1_list = t;
}

static void Mem1ListRemove(GX2DRenderer *r, GX2DTexture *t)
{
    GX2DTexture **pp = &r->mem1_list;
    while (*pp) {
        if (*pp == t) {
            *pp = t->next_rt;
            break;
        }
        pp = &(*pp)->next_rt;
    }
    t->next_rt = NULL;
}

bool GX2D_IsBGRA(SDL_GPUTextureFormat format)
{
    return format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
}

/* A BGRA texture is an R8_G8_B8_A8 surface with blue in its first byte. The component map of the texture view reads it that way,
 * but GX2 has no such format for color buffers, so the hardware is told to swap on write: CB_COLOR_INFO (regs[1]), field
 * COMP_SWAP (bits 17:16), SWAP_ALT (AMD R6xx 3D register reference). Every color buffer must be set up through this. */
void GX2D_InitColorBuffer(GX2ColorBuffer *cbuf, SDL_GPUTextureFormat format)
{
    GX2InitColorBufferRegs(cbuf);
    if (GX2D_IsBGRA(format)) {
        cbuf->regs[1] = (cbuf->regs[1] & ~(3u << 16)) | (1u << 16);
    }
}

/* The auxiliary buffer of a multisample color target says where each sample of a pixel is stored: 0xCC is its cleared state. */
static void ResetAABuffer(GX2DTexture *t)
{
    SDL_memset(t->aa_buf, 0xCC, t->aa_size);
    DCFlushRange(t->aa_buf, t->aa_size);
    GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_COLOR_BUFFER, t->aa_buf, t->aa_size);
}

static void InitViews(GX2DTexture *t, uint32_t comp)
{
    SDL_zero(t->tex);
    t->tex.surface = t->surface;
    t->tex.viewFirstMip = 0;
    t->tex.viewNumMips = t->surface.mipLevels;
    t->tex.viewFirstSlice = 0;
    t->tex.viewNumSlices = t->surface.depth;
    t->tex.compMap = comp;
    GX2InitTextureRegs(&t->tex);
    if (t->is_color_rt) {
        SDL_zero(t->color);
        t->color.surface = t->surface;
        t->color.viewMip = 0;
        t->color.viewFirstSlice = 0;
        t->color.viewNumSlices = 1;
        t->color.aaBuffer = t->aa_buf;
        t->color.aaSize = t->aa_size;
        GX2D_InitColorBuffer(&t->color, t->common.info.format);
    }
    if (t->is_depth_rt) {
        SDL_zero(t->depth);
        t->depth.surface = t->surface;
        t->depth.viewMip = 0;
        t->depth.viewFirstSlice = 0;
        t->depth.viewNumSlices = 1;
        t->depth.depthClear = 1.0f;
        t->depth.stencilClear = 0;
        GX2InitDepthBufferRegs(&t->depth);
    }
}

static SDL_GPUTexture *GX2D_CreateTexture(SDL_GPURenderer *driverData, const SDL_GPUTextureCreateInfo *ci)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    GX2SurfaceFormat gf;
    bool depth, comp, srgb;
    Uint32 bpp;
    int sw;
    uint32_t cm;
    if (!GX2D_FormatInfo(ci->format, &gf, &depth, &bpp, &comp, &sw, &cm, &srgb)) {
        SDL_SetError("SDL_gpu/GX2: texture format not supported (%d)", (int)ci->format);
        return NULL;
    }
    if (ci->sample_count != SDL_GPU_SAMPLECOUNT_1 &&
        (ci->type != SDL_GPU_TEXTURETYPE_2D || ci->layer_count_or_depth > 1 || ci->num_levels > 1)) {
        GX2D_UNSUPPORTED("multisample textures that are not a plain 2D image");
        return NULL;
    }
    if (ci->type == SDL_GPU_TEXTURETYPE_CUBE_ARRAY) {
        GX2D_UNSUPPORTED("cubemap arrays");
        return NULL;
    }
    /* Graphics read-only storage textures are ordinary textures read with texelFetch. */
    if ((ci->usage & SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_SIMULTANEOUS_READ_WRITE) ||
        ((ci->usage & SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE) && !GX2D_ComputeWritable(ci->format))) {
        GX2D_UNSUPPORTED("this usage of compute storage textures");
        return NULL;
    }
    GX2DTexture *t = (GX2DTexture *)SDL_calloc(1, sizeof(*t));
    if (!t) {
        return NULL;
    }
    t->r = r;
    t->common.info = *ci;
    t->is_color_rt = (ci->usage & SDL_GPU_TEXTUREUSAGE_COLOR_TARGET) != 0;
    t->is_depth_rt = (ci->usage & SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET) != 0;
    t->bytes_swap = sw;
    t->layers = ci->layer_count_or_depth ? ci->layer_count_or_depth : 1;

    GX2Surface *s = &t->surface;
    s->dim = DimFor(ci->type);
    s->width = ci->width;
    s->height = ci->height;
    s->depth = (ci->type == SDL_GPU_TEXTURETYPE_CUBE) ? 6 : t->layers;
    s->mipLevels = ci->num_levels ? ci->num_levels : 1;
    s->format = gf;
    s->aa = ci->sample_count == SDL_GPU_SAMPLECOUNT_8 ? GX2_AA_MODE8X :
            ci->sample_count == SDL_GPU_SAMPLECOUNT_4 ? GX2_AA_MODE4X :
            ci->sample_count == SDL_GPU_SAMPLECOUNT_2 ? GX2_AA_MODE2X : GX2_AA_MODE1X;
    s->use = GX2_SURFACE_USE_TEXTURE;
    if (t->is_color_rt) {
        s->use = (GX2SurfaceUse)(s->use | GX2_SURFACE_USE_COLOR_BUFFER);
    }
    if (t->is_depth_rt) {
        s->use = (GX2SurfaceUse)GX2_SURFACE_USE_DEPTH_BUFFER;
    }
    s->tileMode = GX2_TILE_MODE_DEFAULT;
    GX2CalcSurfaceSizeAndAlignment(s);

    bool rt = t->is_color_rt || t->is_depth_rt;
    const char *mh = SDL_GetHint("SDL_GPU_GX2_RT_MEMORY");   /* read on every creation: "mem1" | "mem2" | auto */
    int policy = mh ? ((SDL_strcasecmp(mh, "mem1") == 0) ? 1 : (SDL_strcasecmp(mh, "mem2") == 0) ? 2 : 0) : r->mem1_policy;
    r->mem1_policy = policy;
    bool want_mem1 = rt && s->mipLevels == 1 && s->depth == 1 && policy != 2;
    if (want_mem1 && (r->mem1_gone || !GX2D_GpuUsable())) {
        /* MEM1 is not ours now: GX2D_Mem1Lost() gives the texture its memory when the foreground is back */
        t->in_mem1 = true;
        t->lost = true;
    } else if (want_mem1) {
        t->in_mem1 = true;
        s->image = WIIU_GfxHeap_MEM1Alloc(s->imageSize, s->alignment);
        if (!s->image) {
            t->in_mem1 = false;
            if (r->mem1_policy == 1) {
                SDL_SetError("SDL_gpu/GX2: no MEM1 left for the render target (%u bytes) and the policy requires MEM1", (unsigned)s->imageSize);
                SDL_free(t);
                return NULL;
            }
        }
    }
    if (!s->image && !t->lost) {
        s->image = GX2D_Alloc(s->imageSize, s->alignment);
    }
    if (!s->image && !t->lost) {
        SDL_SetError("SDL_gpu/GX2: out of memory for the texture (%u bytes)", (unsigned)s->imageSize);
        SDL_free(t);
        return NULL;
    }
    if (s->mipmapSize) {
        s->mipmaps = GX2D_Alloc(s->mipmapSize, s->alignment);
        if (!s->mipmaps) {
            if (t->in_mem1) {
                WIIU_GfxHeap_MEM1Free(s->image);
            } else {
                GX2D_Free(s->image);
            }
            SDL_free(t);
            SDL_SetError("SDL_gpu/GX2: out of memory for the mipmaps");
            return NULL;
        }
    }
    if (rt) {
        SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "GX2 RT %s %ux%u fmt=0x%x addr=%p size=%u align=%u %s", t->is_depth_rt ? "DEPTH" : "COLOR",
                    (unsigned)s->width, (unsigned)s->height, (unsigned)s->format, s->image, (unsigned)s->imageSize, (unsigned)s->alignment, t->in_mem1 ? "MEM1" : "MEM2");
        /* reused memory: make GX2 (and Cemu) forget old views of that address */
        if (s->image) {
            DCFlushRange(s->image, s->imageSize);
            GX2D_Invalidate(t->is_depth_rt ? GX2_INVALIDATE_MODE_DEPTH_BUFFER : GX2_INVALIDATE_MODE_COLOR_BUFFER, s->image, s->imageSize);
            GX2D_Invalidate(GX2_INVALIDATE_MODE_TEXTURE, s->image, s->imageSize);
        }
    }
    InitViews(t, cm);
    if (t->is_color_rt && s->aa != GX2_AA_MODE1X) {
        uint32_t alignment = 0;
        GX2CalcColorBufferAuxInfo(&t->color, &t->aa_size, &alignment);
        t->aa_buf = GX2D_Alloc(t->aa_size, alignment);
        if (!t->aa_buf) {
            if (t->in_mem1) {
                WIIU_GfxHeap_MEM1Free(s->image);
            } else {
                GX2D_Free(s->image);
            }
            SDL_free(t);
            SDL_SetError("SDL_gpu/GX2: out of memory for the multisample buffer");
            return NULL;
        }
        ResetAABuffer(t);
        InitViews(t, cm);   /* the color buffer registers now include it */
    }
    if (t->in_mem1) {
        Mem1ListAdd(r, t);
    }
    return (SDL_GPUTexture *)t;
}

typedef struct FreeTexArgs
{
    void *image, *mipmaps, *aa_buf;
    Uint32 size;
    bool mem1;
} FreeTexArgs;

static void FreeTex(GX2DRenderer *r, void *p)
{
    FreeTexArgs *a = (FreeTexArgs *)p;
    (void)r;
    if (a->size) {
        /* make GX2 forget the views of that memory before reusing it (Cemu caches them by address) */
        GX2D_Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, a->image, a->size);
        GX2D_Invalidate(GX2_INVALIDATE_MODE_DEPTH_BUFFER, a->image, a->size);
        GX2D_Invalidate(GX2_INVALIDATE_MODE_TEXTURE, a->image, a->size);
    }
    if (a->mem1) {
        WIIU_GfxHeap_MEM1Free(a->image);
    } else {
        GX2D_Free(a->image);
    }
    GX2D_Free(a->mipmaps);
    GX2D_Free(a->aa_buf);
    SDL_free(a);
}

static void GX2D_ReleaseTexture(SDL_GPURenderer *driverData, SDL_GPUTexture *texture)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    GX2DTexture *t = (GX2DTexture *)texture;
    if (t->is_swapchain) {
        return;
    }
    if (t->queued) {
        t->released = true;   /* released when the queued work has run; until then MEM1 targets are still recreated */
        return;
    }
    Mem1ListRemove(r, t);   /* one that had to move to MEM2 after HOME is still listed */
    FreeTexArgs *a = (FreeTexArgs *)SDL_calloc(1, sizeof(*a));
    if (a) {
        a->image = t->surface.image;
        a->size = t->surface.image ? t->surface.imageSize : 0;
        a->mipmaps = t->surface.mipmaps;
        a->aa_buf = t->aa_buf;
        a->mem1 = t->in_mem1 && !t->lost;
        GX2D_Defer(r, FreeTex, a);
    }
    SDL_free(t);
}

GX2DTexture *GX2D_WrapSwapchain(GX2DRenderer *r, WIIU_Output *out)
{
    GX2DTexture *t = (GX2DTexture *)SDL_calloc(1, sizeof(*t));
    if (!t) {
        return NULL;
    }
    t->r = r;
    t->is_swapchain = true;
    t->is_color_rt = true;
    t->layers = 1;
    t->common.info.type = SDL_GPU_TEXTURETYPE_2D;
    t->common.info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t->common.info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    t->common.info.width = out->width;
    t->common.info.height = out->height;
    t->common.info.layer_count_or_depth = 1;
    t->common.info.num_levels = 1;
    t->common.info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    t->color = out->color_buffer;
    t->surface = out->color_buffer.surface;
    return t;
}

/* HOME: MEM1 goes away. Render targets that lived there lose their contents and are recreated on return. */
void GX2D_Mem1Lost(GX2DRenderer *r, bool acquired)
{
    r->mem1_gone = !acquired;
    if (!acquired) {
        GX2D_DrawDone();
        for (GX2DTexture *t = r->mem1_list; t; t = t->next_rt) {
            if (!t->in_mem1) {
                continue;   /* moved to MEM2 after an earlier HOME: it keeps its memory */
            }
            t->lost = true;
            t->surface.image = NULL;
        }
    } else {
        for (GX2DTexture *t = r->mem1_list; t; t = t->next_rt) {
            if (t->lost) {
                void *img = WIIU_GfxHeap_MEM1Alloc(t->surface.imageSize, t->surface.alignment);
                if (!img) {
                    img = GX2D_Alloc(t->surface.imageSize, t->surface.alignment);
                    t->in_mem1 = false;
                }
                t->surface.image = img;
                uint32_t cm = t->tex.compMap;
                InitViews(t, cm);
                if (t->aa_buf) {
                    ResetAABuffer(t);
                }
                t->lost = false;
            }
        }
    }
}

/* ---------- samplers ---------- */

static GX2TexClampMode ClampFor(SDL_GPUSamplerAddressMode m)
{
    switch (m) {
    case SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT: return GX2_TEX_CLAMP_MODE_MIRROR;
    case SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE: return GX2_TEX_CLAMP_MODE_CLAMP;
    default: return GX2_TEX_CLAMP_MODE_WRAP;
    }
}

static GX2CompareFunction CompareFor(SDL_GPUCompareOp op)
{
    switch (op) {
    case SDL_GPU_COMPAREOP_NEVER: return GX2_COMPARE_FUNC_NEVER;
    case SDL_GPU_COMPAREOP_LESS: return GX2_COMPARE_FUNC_LESS;
    case SDL_GPU_COMPAREOP_EQUAL: return GX2_COMPARE_FUNC_EQUAL;
    case SDL_GPU_COMPAREOP_LESS_OR_EQUAL: return GX2_COMPARE_FUNC_LEQUAL;
    case SDL_GPU_COMPAREOP_GREATER: return GX2_COMPARE_FUNC_GREATER;
    case SDL_GPU_COMPAREOP_NOT_EQUAL: return GX2_COMPARE_FUNC_NOT_EQUAL;
    case SDL_GPU_COMPAREOP_GREATER_OR_EQUAL: return GX2_COMPARE_FUNC_GEQUAL;
    default: return GX2_COMPARE_FUNC_ALWAYS;
    }
}

static SDL_GPUSampler *GX2D_CreateSampler(SDL_GPURenderer *driverData, const SDL_GPUSamplerCreateInfo *ci)
{
    (void)driverData;
    GX2DSampler *s = (GX2DSampler *)SDL_calloc(1, sizeof(*s));
    if (!s) {
        return NULL;
    }
    GX2InitSampler(&s->s, GX2_TEX_CLAMP_MODE_WRAP, GX2_TEX_XY_FILTER_MODE_POINT);
    GX2InitSamplerClamping(&s->s, ClampFor(ci->address_mode_u), ClampFor(ci->address_mode_v), ClampFor(ci->address_mode_w));
    GX2TexXYFilterMode mag = ci->mag_filter == SDL_GPU_FILTER_LINEAR ? GX2_TEX_XY_FILTER_MODE_LINEAR : GX2_TEX_XY_FILTER_MODE_POINT;
    GX2TexXYFilterMode min = ci->min_filter == SDL_GPU_FILTER_LINEAR ? GX2_TEX_XY_FILTER_MODE_LINEAR : GX2_TEX_XY_FILTER_MODE_POINT;
    GX2InitSamplerXYFilter(&s->s, mag, min, !ci->enable_anisotropy ? GX2_TEX_ANISO_RATIO_NONE : ci->max_anisotropy >= 16.0f ? GX2_TEX_ANISO_RATIO_16_TO_1 : ci->max_anisotropy >= 8.0f ? GX2_TEX_ANISO_RATIO_8_TO_1 : ci->max_anisotropy >= 4.0f ? GX2_TEX_ANISO_RATIO_4_TO_1 : GX2_TEX_ANISO_RATIO_2_TO_1);
    GX2InitSamplerZMFilter(&s->s, GX2_TEX_Z_FILTER_MODE_POINT,
                           ci->mipmap_mode == SDL_GPU_SAMPLERMIPMAPMODE_LINEAR ? GX2_TEX_MIP_FILTER_MODE_LINEAR : GX2_TEX_MIP_FILTER_MODE_POINT);
    float maxlod = ci->max_lod > 0.0f ? ci->max_lod : 13.0f;
    GX2InitSamplerLOD(&s->s, ci->min_lod, maxlod, ci->mip_lod_bias);
    if (ci->enable_compare) {
        GX2InitSamplerDepthCompare(&s->s, CompareFor(ci->compare_op));
    }
    return (SDL_GPUSampler *)s;
}

static void FreeStruct(GX2DRenderer *r, void *p)
{
    (void)r;
    SDL_free(p);
}

static void GX2D_ReleaseSampler(SDL_GPURenderer *driverData, SDL_GPUSampler *sampler)
{
    GX2D_Defer((GX2DRenderer *)driverData, FreeStruct, sampler);
}

/* ---------- shaders (.gsh = CafeGLSL's GFD) ---------- */

/* The driver places storage textures and buffers right after the samplers (SDL_gpu's binding order). A sampler variable
 * beyond the declared samplers and storage textures means the shader does not follow it, and it would read the wrong slot.
 * (Storage buffer bindings are not listed in the .gsh, so they cannot be checked.) */
static void FreeShader(GX2DRenderer *r, void *p);

/* CafeGLSL turns constant arrays into uniforms of a block of its own and leaves their values in the initialValues table of
 * the shader: the loader has to put them in that block. */
static bool BuildConstantBlock(GX2DConstants *c, const GX2UniformBlock *blocks, uint32_t num_blocks,
                               const GX2UniformInitialValue *values, uint32_t num_values)
{
    const GX2UniformBlock *block = NULL;
    for (uint32_t i = 0; i < num_blocks; i++) {
        if (SDL_strcmp(blocks[i].name, "__cafe_loose_uniforms") == 0) {
            block = &blocks[i];
        }
    }
    if (!block || !num_values) {
        return true;
    }
    const Uint32 size = (block->size + 255u) & ~255u;
    Uint32 *words = (Uint32 *)GX2D_Alloc(size, GX2_UNIFORM_BLOCK_ALIGNMENT);
    if (!words) {
        return false;
    }
    SDL_memset(words, 0, size);
    for (uint32_t i = 0; i < num_values; i++) {
        for (Uint32 k = 0; k < 4 && values[i].offset + k < block->size / 4u; k++) {
            Uint32 bits;
            SDL_memcpy(&bits, &values[i].value[k], 4);   /* raw bits: integers are stored here too */
            words[values[i].offset + k] = __builtin_bswap32(bits);
        }
    }
    DCFlushRange(words, size);
    GX2D_Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK), words, size);
    c->data = words;
    c->slot = block->offset;
    c->size = size;
    return true;
}

static bool CheckSamplerLocations(const GX2SamplerVar *vars, uint32_t count, const SDL_GPUShaderCreateInfo *ci)
{
    for (uint32_t i = 0; i < count; i++) {
        if (vars[i].location >= ci->num_samplers + ci->num_storage_textures) {
            SDL_SetError("SDL_gpu/GX2: sampler '%s' is at binding %u, but the shader declares %u samplers and %u storage textures",
                         vars[i].name, (unsigned)vars[i].location, (unsigned)ci->num_samplers, (unsigned)ci->num_storage_textures);
            return false;
        }
    }
    return true;
}

static SDL_GPUShader *GX2D_CreateShader(SDL_GPURenderer *driverData, const SDL_GPUShaderCreateInfo *ci)
{
    if (ci->format != SDL_GPU_SHADERFORMAT_PRIVATE) {
        SDL_SetError("SDL_gpu/GX2: the shader format must be SDL_GPU_SHADERFORMAT_PRIVATE (.gsh from CafeGLSL)");
        return NULL;
    }
    if (ci->num_storage_textures > GX2D_MAX_STORAGE || ci->num_storage_buffers > GX2D_MAX_STORAGE ||
        ci->num_samplers + ci->num_storage_textures + ci->num_storage_buffers > 16) {
        GX2D_UNSUPPORTED("more than 16 samplers, storage textures and storage buffers in one shader stage");
        return NULL;
    }
    if (ci->stage != SDL_GPU_SHADERSTAGE_VERTEX && ci->stage != SDL_GPU_SHADERSTAGE_FRAGMENT) {
        SDL_SetError("SDL_gpu/GX2: invalid shader stage");
        return NULL;
    }
    if ((ci->num_storage_textures || ci->num_storage_buffers) && !GX2D_EnsureNullResources((GX2DRenderer *)driverData)) {
        SDL_SetError("SDL_gpu/GX2: out of memory for the null storage resources");
        return NULL;
    }
    GX2DShader *sh = (GX2DShader *)SDL_calloc(1, sizeof(*sh));
    if (!sh) {
        return NULL;
    }
    sh->stage = ci->stage;
    sh->num_samplers = ci->num_samplers;
    sh->num_uniform_buffers = ci->num_uniform_buffers;
    sh->num_storage_textures = ci->num_storage_textures;
    sh->num_storage_buffers = ci->num_storage_buffers;
    const void *file = ci->code;
    if (ci->stage == SDL_GPU_SHADERSTAGE_VERTEX) {
        if (GFDGetVertexShaderCount(file) < 1) {
            SDL_SetError("SDL_gpu/GX2: the .gsh does not contain a vertex shader");
            SDL_free(sh);
            return NULL;
        }
        uint32_t hs = GFDGetVertexShaderHeaderSize(0, file), ps = GFDGetVertexShaderProgramSize(0, file);
        sh->vs = (GX2VertexShader *)GX2D_Alloc(hs, 64);
        sh->program = GX2D_Alloc(ps, GX2_SHADER_PROGRAM_ALIGNMENT);
        if (!sh->vs || !sh->program || !GFDGetVertexShader(sh->vs, sh->program, 0, file)) {
            SDL_SetError("SDL_gpu/GX2: could not read the vertex shader from the .gsh (%s)", GFDGetLastErrorString());
            GX2D_Free(sh->vs);
            GX2D_Free(sh->program);
            SDL_free(sh);
            return NULL;
        }
        GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, sh->program, ps);
        for (uint32_t i = 0; i < sh->vs->uniformBlockCount; i++) {
            SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "GX2 VS ubo[%u] '%s' offset=%u size=%u", (unsigned)i, sh->vs->uniformBlocks[i].name,
                        (unsigned)sh->vs->uniformBlocks[i].offset, (unsigned)sh->vs->uniformBlocks[i].size);
        }
        for (uint32_t i = 0; i < sh->vs->attribVarCount; i++) {
            SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "GX2 VS attrib[%u] '%s' location=%u type=%u", (unsigned)i, sh->vs->attribVars[i].name,
                        (unsigned)sh->vs->attribVars[i].location, (unsigned)sh->vs->attribVars[i].type);
        }
        if (sh->vs->uniformBlockCount < ci->num_uniform_buffers || sh->vs->samplerVarCount < ci->num_samplers) {
            /* declaring more resources than the shader uses is valid in SDL_gpu (the official examples do it): only a warning */
            SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: the vertex shader has %u blocks/%u samplers but %u/%u were declared (tolerated)",
                        (unsigned)sh->vs->uniformBlockCount, (unsigned)sh->vs->samplerVarCount, (unsigned)ci->num_uniform_buffers,
                        (unsigned)ci->num_samplers);
        }
        if (!CheckSamplerLocations(sh->vs->samplerVars, sh->vs->samplerVarCount, ci)) {
            FreeShader(NULL, sh);
            return NULL;
        }
    } else {
        if (GFDGetPixelShaderCount(file) < 1) {
            SDL_SetError("SDL_gpu/GX2: the .gsh does not contain a pixel shader");
            SDL_free(sh);
            return NULL;
        }
        uint32_t hs = GFDGetPixelShaderHeaderSize(0, file), ps = GFDGetPixelShaderProgramSize(0, file);
        sh->ps = (GX2PixelShader *)GX2D_Alloc(hs, 64);
        sh->program = GX2D_Alloc(ps, GX2_SHADER_PROGRAM_ALIGNMENT);
        if (!sh->ps || !sh->program || !GFDGetPixelShader(sh->ps, sh->program, 0, file)) {
            SDL_SetError("SDL_gpu/GX2: could not read the pixel shader from the .gsh (%s)", GFDGetLastErrorString());
            GX2D_Free(sh->ps);
            GX2D_Free(sh->program);
            SDL_free(sh);
            return NULL;
        }
        GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, sh->program, ps);
        /* CafeGLSL v1.0.0-rc1 fills cb_shader_control as if it were CB_COLOR_CONTROL, which enables targets 0 and 1 at most (fixed
         * upstream in Exzap/CafeGLSL#16, not released yet). It is CB_SHADER_CONTROL: one enable bit per color target the shader
         * writes, taken here from cb_shader_mask (four bits per target). */
        uint32_t targets = 0;
        for (uint32_t i = 0; i < 8; i++) {
            if ((sh->ps->regs.cb_shader_mask >> (4 * i)) & 0xF) {
                targets |= 1u << i;
            }
        }
        if (targets) {
            sh->ps->regs.cb_shader_control = targets;
        }
        for (uint32_t i = 0; i < sh->ps->uniformBlockCount; i++) {
            SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "GX2 PS ubo[%u] '%s' offset=%u size=%u", (unsigned)i, sh->ps->uniformBlocks[i].name,
                        (unsigned)sh->ps->uniformBlocks[i].offset, (unsigned)sh->ps->uniformBlocks[i].size);
        }
        for (uint32_t i = 0; i < sh->ps->samplerVarCount; i++) {
            SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "GX2 PS sampler[%u] '%s' location=%u", (unsigned)i, sh->ps->samplerVars[i].name,
                        (unsigned)sh->ps->samplerVars[i].location);
        }
        if (sh->ps->uniformBlockCount < ci->num_uniform_buffers || sh->ps->samplerVarCount < ci->num_samplers) {
            /* declaring more resources than the shader uses is valid in SDL_gpu (the official examples do it): only a warning */
            SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: the pixel shader has %u blocks/%u samplers but %u/%u were declared (tolerated)",
                        (unsigned)sh->ps->uniformBlockCount, (unsigned)sh->ps->samplerVarCount, (unsigned)ci->num_uniform_buffers,
                        (unsigned)ci->num_samplers);
        }
        if (!CheckSamplerLocations(sh->ps->samplerVars, sh->ps->samplerVarCount, ci)) {
            FreeShader(NULL, sh);
            return NULL;
        }
    }
    const bool vertex = ci->stage == SDL_GPU_SHADERSTAGE_VERTEX;
    if (!BuildConstantBlock(&sh->constants, vertex ? sh->vs->uniformBlocks : sh->ps->uniformBlocks,
                            vertex ? sh->vs->uniformBlockCount : sh->ps->uniformBlockCount,
                            vertex ? sh->vs->initialValues : sh->ps->initialValues,
                            vertex ? sh->vs->initialValueCount : sh->ps->initialValueCount)) {
        FreeShader(NULL, sh);
        SDL_SetError("SDL_gpu/GX2: out of memory for the constants of the shader");
        return NULL;
    }
    sh->refs = 1;
    return (SDL_GPUShader *)sh;
}

static void FreeShader(GX2DRenderer *r, void *p)
{
    GX2DShader *s = (GX2DShader *)p;
    (void)r;
    GX2D_Free(s->vs);
    GX2D_Free(s->ps);
    GX2D_Free(s->program);
    GX2D_Free(s->constants.data);
    SDL_free(s);
}

/* A shader may be released as soon as the pipelines that use it are created (usual SDL_gpu usage): references are counted. */
static void UnrefShader(GX2DShader *s)
{
    if (s && --s->refs == 0) {
        FreeShader(NULL, s);
    }
}

static void UnrefShaderFn(GX2DRenderer *r, void *p)
{
    (void)r;
    UnrefShader((GX2DShader *)p);
}

static void GX2D_ReleaseShader(SDL_GPURenderer *driverData, SDL_GPUShader *shader)
{
    GX2D_Defer((GX2DRenderer *)driverData, UnrefShaderFn, shader);
}

/* ---------- copy passes ---------- */

static void GX2D_BeginCopyPass(SDL_GPUCommandBuffer *cb)
{
    (void)cb;
}

static void GX2D_EndCopyPass(SDL_GPUCommandBuffer *cb)
{
    (void)cb;
}

typedef struct FreeStaging
{
    GX2Surface *s;
} FreeStaging;

static void FreeStagingFn(GX2DRenderer *r, void *p)
{
    FreeStaging *f = (FreeStaging *)p;
    /* make GX2 (and Cemu) forget the views of that memory before reusing it for another texture */
    GX2D_Invalidate(GX2_INVALIDATE_MODE_TEXTURE, f->s->image, f->s->imageSize);
    GX2D_Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, f->s->image, f->s->imageSize);
    if (r && r->ubo_mode == 0) {
        /* Cemu mode (hint perpush): Cemu crashes (assert in LatteTexture_CreateMapping) if a new texture reuses the memory
           of an already seen linear surface; in that mode temporary surfaces are not given back (for short tests only). */
        SDL_free(f->s);
        SDL_free(f);
        return;
    }
    GX2D_Free(f->s->image);
    SDL_free(f->s);
    SDL_free(f);
}

static Uint32 MipDim(Uint32 v, Uint32 level)
{
    v >>= level;
    return v ? v : 1;
}

static Uint32 BlockCount(Uint32 pixels, bool compressed)
{
    return compressed ? (pixels + 3) / 4 : pixels;
}

static GX2Surface *MakeStaging(GX2DTexture *t, Uint32 w, Uint32 h, bool compressed)
{
    (void)compressed;
    GX2Surface *s = (GX2Surface *)SDL_calloc(1, sizeof(*s));
    if (!s) {
        return NULL;
    }
    s->dim = GX2_SURFACE_DIM_TEXTURE_2D;
    s->width = w;
    s->height = h;
    s->depth = 1;
    s->mipLevels = 1;
    s->format = t->surface.format;
    s->aa = GX2_AA_MODE1X;
    s->use = (GX2SurfaceUse)(GX2_SURFACE_USE_TEXTURE | GX2_SURFACE_USE_COLOR_BUFFER);
    s->tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
    GX2CalcSurfaceSizeAndAlignment(s);
    s->image = GX2D_Alloc(s->imageSize, s->alignment);
    if (!s->image) {
        SDL_free(s);
        return NULL;
    }
    return s;
}

static bool FullLevel(GX2DTexture *t, Uint32 mip, Uint32 x, Uint32 y, Uint32 w, Uint32 h)
{
    return x == 0 && y == 0 && w == MipDim(t->surface.width, mip) && h == MipDim(t->surface.height, mip);
}

static void MarkTexDirty(GX2DCommandBuffer *cb, GX2DTexture *t)
{
    for (Uint32 i = 0; i < cb->num_used_tex; i++) {
        if (cb->used_tex[i] == t) {
            return;
        }
    }
    if (cb->num_used_tex < SDL_arraysize(cb->used_tex)) {
        cb->used_tex[cb->num_used_tex++] = t;
    }
    GX2D_Invalidate(GX2_INVALIDATE_MODE_TEXTURE, t->surface.image, t->surface.imageSize);
    if (t->surface.mipmaps) {
        GX2D_Invalidate(GX2_INVALIDATE_MODE_TEXTURE, t->surface.mipmaps, t->surface.mipmapSize);
    }
}

static GX2Surface *LevelToLinear(GX2DCommandBuffer *cb, GX2DTexture *t, Uint32 mip, Uint32 slice, bool comp);

/* Upload to a region of a level: GX2CopySurface only copies whole levels, so the whole level is read into a
 * linear surface, the region is written by the CPU and the whole level is copied back. Requires waiting for the GPU (GX2DrawDone). */
static void CopyRegionRows(Uint8 *dbase, Uint32 dpitch, Uint32 dox, Uint32 doy, const Uint8 *sbase, Uint32 spitch,
                           Uint32 sox, Uint32 soy, Uint32 bw, Uint32 bh, Uint32 bpp, int swap)
{
    for (Uint32 y = 0; y < bh; y++) {
        Uint8 *drow = dbase + (size_t)(doy + y) * dpitch + (size_t)dox * bpp;
        const Uint8 *srow = sbase + (size_t)(soy + y) * spitch + (size_t)sox * bpp;
        Uint32 n = bw * bpp;
        if (swap == 2) {
            for (Uint32 k = 0; k + 1 < n; k += 2) {
                drow[k] = srow[k + 1];
                drow[k + 1] = srow[k];
            }
        } else if (swap == 4) {
            for (Uint32 k = 0; k + 3 < n; k += 4) {
                drow[k] = srow[k + 3];
                drow[k + 1] = srow[k + 2];
                drow[k + 2] = srow[k + 1];
                drow[k + 3] = srow[k];
            }
        } else {
            SDL_memcpy(drow, srow, n);
        }
    }
}

static void PartialUpload(GX2DCommandBuffer *cb, GX2DTexture *t, const Uint8 *src, Uint32 srow, Uint32 srows,
                          const SDL_GPUTextureRegion *dst, bool comp, Uint32 bpp, int sw)
{
    GX2DRenderer *r = cb->r;
    Uint32 bw = BlockCount(dst->w, comp), bh = BlockCount(dst->h, comp);
    Uint32 nslices = dst->d ? dst->d : 1;
    for (Uint32 z = 0; z < nslices; z++) {
        Uint32 slice = dst->layer + dst->z + z;
        GX2Surface *st = LevelToLinear(cb, t, dst->mip_level, slice, comp);
        if (!st) {
            return;
        }
        GX2D_DrawDone();
        DCInvalidateRange(st->image, st->imageSize);
        const Uint8 *sp = src + (size_t)z * srows * srow;
        /* the source (transfer buffer) is already in SDL byte order: the byte swap is applied when writing */
        CopyRegionRows((Uint8 *)st->image, st->pitch * bpp, comp ? dst->x / 4 : dst->x, comp ? dst->y / 4 : dst->y, sp, srow, 0, 0, bw,
                       bh, bpp, sw);
        DCFlushRange(st->image, st->imageSize);
        GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, st->image, st->imageSize);
        GX2CopySurface(st, 0, 0, &t->surface, dst->mip_level, slice);
        FreeStaging *f = (FreeStaging *)SDL_calloc(1, sizeof(*f));
        if (f) {
            f->s = st;
            GX2D_Defer(r, FreeStagingFn, f);
        }
    }
    MarkTexDirty(cb, t);
}

/* `src` is in SDL byte order, with `srow` bytes between rows and `srows` rows between slices. */
static void UploadTexels(GX2DCommandBuffer *cb, GX2DTexture *t, const Uint8 *src, Uint32 srow, Uint32 srows,
                         const SDL_GPUTextureRegion *dst)
{
    GX2DRenderer *r = cb->r;
    GX2SurfaceFormat gf;
    bool depth, comp, srgb;
    Uint32 bpp;
    int sw;
    uint32_t cm;
    GX2D_FormatInfo(t->common.info.format, &gf, &depth, &bpp, &comp, &sw, &cm, &srgb);
    if (t->lost || !t->surface.image) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: upload to a texture that has no memory (MEM1 lost)");
        return;
    }
    if (!FullLevel(t, dst->mip_level, dst->x, dst->y, dst->w, dst->h)) {
        PartialUpload(cb, t, src, srow, srows, dst, comp, bpp, sw);
        return;
    }
    Uint32 w = dst->w, h = dst->h;
    Uint32 bw = BlockCount(w, comp), bh = BlockCount(h, comp);
    Uint32 nslices = dst->d ? dst->d : 1;
    for (Uint32 z = 0; z < nslices; z++) {
        GX2Surface *st = MakeStaging(t, w, h, comp);
        if (!st) {
            SDL_SetError("SDL_gpu/GX2: out of memory for the upload surface");
            return;
        }
        Uint32 dpitch = st->pitch * bpp;   /* GX2 pitch counts pixels (or blocks if compressed) */
        const Uint8 *sp = src + (size_t)z * srows * srow;
        for (Uint32 y = 0; y < bh; y++) {
            Uint8 *drow = (Uint8 *)st->image + (size_t)y * dpitch;
            const Uint8 *srow_p = sp + (size_t)y * srow;
            if (sw == 2) {
                for (Uint32 k = 0; k + 1 < bw * bpp; k += 2) {
                    drow[k] = srow_p[k + 1];
                    drow[k + 1] = srow_p[k];
                }
            } else if (sw == 4) {
                for (Uint32 k = 0; k + 3 < bw * bpp; k += 4) {
                    drow[k] = srow_p[k + 3];
                    drow[k + 1] = srow_p[k + 2];
                    drow[k + 2] = srow_p[k + 1];
                    drow[k + 3] = srow_p[k];
                }
            } else {
                SDL_memcpy(drow, srow_p, bw * bpp);
            }
        }
        DCFlushRange(st->image, st->imageSize);
        GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, st->image, st->imageSize);
        Uint32 slice = dst->layer + dst->z + z;
        GX2CopySurface(st, 0, 0, &t->surface, dst->mip_level, slice);
        FreeStaging *f = (FreeStaging *)SDL_calloc(1, sizeof(*f));
        if (f) {
            f->s = st;
            GX2D_Defer(r, FreeStagingFn, f);
        }
    }
    MarkTexDirty(cb, t);
}

static void GX2D_UploadToTexture(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUTextureTransferInfo *src,
                                 const SDL_GPUTextureRegion *dst, bool cycle)
{
    (void)cycle;
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DTexture *t = (GX2DTexture *)dst->texture;
    GX2DTransferBuffer *tb = (GX2DTransferBuffer *)src->transfer_buffer;
    if (!t || !tb) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: upload to texture with a NULL texture or transfer buffer (did its creation fail?)");
        return;
    }
    GX2SurfaceFormat gf;
    bool depth, comp, srgb;
    Uint32 bpp;
    int sw;
    uint32_t cm;
    GX2D_FormatInfo(t->common.info.format, &gf, &depth, &bpp, &comp, &sw, &cm, &srgb);
    const Uint32 bw = BlockCount(dst->w, comp), bh = BlockCount(dst->h, comp);
    const Uint32 srow = (src->pixels_per_row ? BlockCount(src->pixels_per_row, comp) : bw) * bpp;
    const Uint32 srows = src->rows_per_layer ? BlockCount(src->rows_per_layer, comp) : bh;
    const Uint8 *texels = (const Uint8 *)tb->data + src->offset;
    if (!GX2D_MustQueue(cb)) {
        UploadTexels(cb, t, texels, srow, srows, dst);
        return;
    }
    const Uint32 nslices = dst->d ? dst->d : 1, row = bw * bpp;
    GX2DWork w;
    SDL_zero(w);
    w.type = GX2D_WORK_UPLOAD;
    w.tex = t;
    w.u.upload.dst = *dst;
    if (tb->queued) {   /* a queued download writes it: it is read after that has run */
        w.src_tb = tb;
        w.u.upload.row = srow;
        w.u.upload.rows = srows;
        w.u.upload.offset = src->offset;
        GX2D_QueueWork(cb, &w);
        return;
    }
    /* the application may reuse the transfer buffer: the region is copied now */
    w.u.upload.row = row;
    w.u.upload.rows = bh;
    if (!GX2D_AllocWorkData(cb->r, &w, row * bh * nslices)) {
        return;
    }
    for (Uint32 z = 0; z < nslices; z++) {
        for (Uint32 y = 0; y < bh; y++) {
            SDL_memcpy((Uint8 *)w.data + ((size_t)z * bh + y) * row, texels + ((size_t)z * srows + y) * srow, row);
        }
    }
    GX2D_QueueWork(cb, &w);
}

/* A storage buffer is fetched through the GPU's texture cache, an attribute or uniform buffer through its own caches. */
static void InvalidateBufferRange(const GX2DBuffer *b, void *ptr, Uint32 size)
{
    GX2InvalidateMode mode = GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER;
    if (b->usage & SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ) {
        mode = (GX2InvalidateMode)(mode | GX2_INVALIDATE_MODE_TEXTURE);
    }
    GX2D_Invalidate(mode, ptr, size);
}

/* Before the CPU touches a buffer that compute wrote. */
static void WaitComputeWrite(GX2DBuffer *b)
{
    if (b->gpu_written) {
        GX2D_DrawDone();
        DCInvalidateRange(b->data, b->size);
        b->gpu_written = false;
    }
}

/* Before the CPU writes a buffer: waits for a dispatch that still has to write it, or read it from this command buffer (which
 * the bound_epoch checks do not cover, as that submit has not happened yet). */
static void WaitComputeUse(const GX2DRenderer *r, GX2DBuffer *b)
{
    if (b->gpu_written) {
        WaitComputeWrite(b);
    } else if (b->compute_read_epoch == r->submit_epoch + 1) {
        GX2D_DrawDone();
    }
    b->compute_read_epoch = 0;
}

/* "cycle": new memory for the buffer instead of waiting for the GPU. The old contents are only needed, and compute only
 * waited for, when the upload leaves part of the buffer as it was. */
static bool RenameBuffer(GX2DRenderer *r, GX2DBuffer *b, bool keep)
{
    const Uint32 size = (b->size + GX2D_FETCH_SLACK + 31u) & ~31u;
    void *n = GX2D_Alloc(size, GX2_UNIFORM_BLOCK_ALIGNMENT);
    if (!n) {
        return false;
    }
    if (keep) {
        WaitComputeWrite(b);
        SDL_memcpy(n, b->data, b->size);
        DCFlushRange(n, b->size);
        InvalidateBufferRange(b, n, b->size);
    }
    GX2D_Defer(r, FreeBufferData, b->data);
    b->data = n;
    b->bound_epoch = 0;
    b->compute_read_epoch = 0;
    b->gpu_written = false;
    return true;
}

static void GX2D_UploadToBuffer(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUTransferBufferLocation *src,
                                const SDL_GPUBufferRegion *dst, bool cycle)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DRenderer *r = cb->r;
    GX2DBuffer *b = (GX2DBuffer *)dst->buffer;
    GX2DTransferBuffer *tb = (GX2DTransferBuffer *)src->transfer_buffer;
    if (!b || !tb) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: upload to buffer with a NULL buffer or transfer buffer (did its creation fail?)");
        return;
    }
    if (GX2D_QueueBuffers(r)) {
        GX2DWork w;
        SDL_zero(w);
        w.type = GX2D_WORK_UPLOAD_BUFFER;
        w.buf = b;
        w.u.upload_buffer.dst = *dst;
        if (tb->queued) {
            w.src_tb = tb;
            w.u.upload_buffer.offset = src->offset;
        } else {
            if (!GX2D_AllocWorkData(r, &w, dst->size)) {
                return;
            }
            SDL_memcpy(w.data, (const Uint8 *)tb->data + src->offset, dst->size);
        }
        GX2D_QueueWork(cb, &w);
        return;
    }
    const bool compute_busy = b->gpu_written || b->compute_read_epoch == r->submit_epoch + 1;
    const bool submitted = b->bound_epoch && b->bound_epoch <= r->submit_epoch;
    if (!cycle || !(compute_busy || submitted) || !RenameBuffer(r, b, dst->offset != 0 || dst->size != b->size)) {
        WaitComputeUse(r, b);
        if (submitted) {
            GX2D_WaitEpoch(r, b->bound_epoch);
        }
    }
    SDL_memcpy((Uint8 *)b->data + dst->offset, (const Uint8 *)tb->data + src->offset, dst->size);
    DCFlushRange((Uint8 *)b->data + dst->offset, dst->size);
    InvalidateBufferRange(b, (Uint8 *)b->data + dst->offset, dst->size);
}

static void GX2D_CopyTextureToTexture(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUTextureLocation *src,
                                      const SDL_GPUTextureLocation *dst, Uint32 w, Uint32 h, Uint32 d, bool cycle)
{
    (void)cycle;
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DTexture *s = (GX2DTexture *)src->texture, *t = (GX2DTexture *)dst->texture;
    if (!s || !t) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: copy with a NULL texture (did its creation fail?)");
        return;
    }
    if (s->surface.format != t->surface.format) {
        GX2D_UNSUPPORTED_LOG("copy between textures of different formats");
        return;
    }
    if (GX2D_MustQueue(cb)) {
        GX2DWork work;
        SDL_zero(work);
        work.type = GX2D_WORK_COPY;
        work.tex = s;
        work.tex2 = t;
        work.u.copy.src = *src;
        work.u.copy.dst = *dst;
        work.u.copy.w = w;
        work.u.copy.h = h;
        work.u.copy.d = d;
        GX2D_QueueWork(cb, &work);
        return;
    }
    if (!FullLevel(s, src->mip_level, src->x, src->y, w, h) || !FullLevel(t, dst->mip_level, dst->x, dst->y, w, h)) {
        /* partial copy: whole levels to linear surfaces, region copy on the CPU and the destination level copied back */
        GX2SurfaceFormat gf;
        bool depth, comp, srgb;
        Uint32 bpp;
        int swp;
        uint32_t cm;
        GX2D_FormatInfo(t->common.info.format, &gf, &depth, &bpp, &comp, &swp, &cm, &srgb);
        if (depth) {
            GX2D_UNSUPPORTED_LOG("partial copy of depth textures");
            return;
        }
        Uint32 bw = BlockCount(w, comp), bh = BlockCount(h, comp);
        Uint32 nsl = d ? d : 1;
        for (Uint32 i = 0; i < nsl; i++) {
            Uint32 ss = src->layer + src->z + i, ds = dst->layer + dst->z + i;
            GX2Surface *a = LevelToLinear(cb, s, src->mip_level, ss, comp);
            GX2Surface *b = a ? LevelToLinear(cb, t, dst->mip_level, ds, comp) : NULL;
            if (!a || !b) {
                return;
            }
            GX2D_DrawDone();
            DCInvalidateRange(a->image, a->imageSize);
            DCInvalidateRange(b->image, b->imageSize);
            CopyRegionRows((Uint8 *)b->image, b->pitch * bpp, comp ? dst->x / 4 : dst->x, comp ? dst->y / 4 : dst->y,
                           (const Uint8 *)a->image, a->pitch * bpp, comp ? src->x / 4 : src->x, comp ? src->y / 4 : src->y, bw, bh, bpp, 0);
            DCFlushRange(b->image, b->imageSize);
            GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, b->image, b->imageSize);
            GX2CopySurface(b, 0, 0, &t->surface, dst->mip_level, ds);
            FreeStaging *f1 = (FreeStaging *)SDL_calloc(1, sizeof(*f1)), *f2 = (FreeStaging *)SDL_calloc(1, sizeof(*f2));
            if (f1) {
                f1->s = a;
                GX2D_Defer(cb->r, FreeStagingFn, f1);
            }
            if (f2) {
                f2->s = b;
                GX2D_Defer(cb->r, FreeStagingFn, f2);
            }
        }
        MarkTexDirty(cb, t);
        return;
    }
    Uint32 n = d ? d : 1;
    for (Uint32 i = 0; i < n; i++) {
        GX2CopySurface(&s->surface, src->mip_level, src->layer + src->z + i, &t->surface, dst->mip_level, dst->layer + dst->z + i);
    }
    MarkTexDirty(cb, t);
}

static void GX2D_CopyBufferToBuffer(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUBufferLocation *src,
                                    const SDL_GPUBufferLocation *dst, Uint32 size, bool cycle)
{
    (void)cycle;
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DBuffer *s = (GX2DBuffer *)src->buffer, *t = (GX2DBuffer *)dst->buffer;
    if (!s || !t) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: copy with a NULL buffer (did its creation fail?)");
        return;
    }
    if (GX2D_QueueBuffers(cb->r)) {
        GX2DWork w;
        SDL_zero(w);
        w.type = GX2D_WORK_COPY_BUFFER;
        w.buf = s;
        w.buf2 = t;
        w.u.copy_buffer.src = *src;
        w.u.copy_buffer.dst = *dst;
        w.u.copy_buffer.size = size;
        GX2D_QueueWork(cb, &w);
        return;
    }
    WaitComputeWrite(s);
    WaitComputeUse(cb->r, t);
    GX2D_WaitEpoch(cb->r, t->bound_epoch);
    SDL_memmove((Uint8 *)t->data + dst->offset, (Uint8 *)s->data + src->offset, size);
    DCFlushRange((Uint8 *)t->data + dst->offset, size);
    InvalidateBufferRange(t, (Uint8 *)t->data + dst->offset, size);
}

/* Copies (in the GX2 stream) a whole level of `t` to a new linear surface of the level's size.
 * Render targets go through an ordinary intermediate texture (Cemu does not copy directly from a color buffer). */
static GX2Surface *LevelToLinear(GX2DCommandBuffer *cb, GX2DTexture *t, Uint32 mip, Uint32 slice, bool comp)
{
    GX2Surface *st = MakeStaging(t, MipDim(t->surface.width, mip), MipDim(t->surface.height, mip), comp);
    if (!st) {
        SDL_SetError("SDL_gpu/GX2: out of memory for the linear surface");
        return NULL;
    }
    GX2Surface *srcsurf = &t->surface;
    GX2Surface *mid = NULL;
    if (t->is_color_rt) {
        mid = (GX2Surface *)SDL_calloc(1, sizeof(*mid));
        if (mid) {
            mid->dim = GX2_SURFACE_DIM_TEXTURE_2D;
            mid->width = t->surface.width;
            mid->height = t->surface.height;
            mid->depth = 1;
            mid->mipLevels = 1;
            mid->format = t->surface.format;
            mid->aa = GX2_AA_MODE1X;
            mid->use = GX2_SURFACE_USE_TEXTURE;
            mid->tileMode = GX2_TILE_MODE_DEFAULT;
            GX2CalcSurfaceSizeAndAlignment(mid);
            mid->image = GX2D_Alloc(mid->imageSize, mid->alignment);
            if (mid->image) {
                GX2CopySurface(&t->surface, mip, slice, mid, 0, 0);
                srcsurf = mid;
            }
        }
    }
    GX2CopySurface(srcsurf, srcsurf == mid ? 0 : mip, srcsurf == mid ? 0 : slice, st, 0, 0);
    if (mid) {
        FreeStaging *f = (FreeStaging *)SDL_calloc(1, sizeof(*f));
        if (f) {
            f->s = mid;
            GX2D_Defer(cb->r, FreeStagingFn, f);
        }
    }
    return st;
}

static void GX2D_DownloadFromTexture(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUTextureRegion *src,
                                     const SDL_GPUTextureTransferInfo *dst)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DTexture *t = (GX2DTexture *)src->texture;
    if (!t || !dst->transfer_buffer) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: download with a NULL texture or transfer buffer (did its creation fail?)");
        return;
    }
    GX2SurfaceFormat gf;
    bool depth, comp, srgb;
    Uint32 bpp;
    int sw;
    uint32_t cm;
    GX2D_FormatInfo(t->common.info.format, &gf, &depth, &bpp, &comp, &sw, &cm, &srgb);
    if (depth) {
        GX2D_UNSUPPORTED_LOG("download of depth textures");
        return;
    }
    if (GX2D_MustQueue(cb)) {
        GX2DWork work;
        SDL_zero(work);
        work.type = GX2D_WORK_DOWNLOAD;
        work.tex = t;
        work.tb = (GX2DTransferBuffer *)dst->transfer_buffer;
        work.u.download.src = *src;
        work.u.download.dst = *dst;
        GX2D_QueueWork(cb, &work);
        return;
    }
    if (t->lost || !t->surface.image) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: download of a texture that has no memory (MEM1 lost)");
        return;
    }
    /* the whole level is copied to a linear surface and the rectangle is cropped when the submit completes */
    GX2Surface *st = LevelToLinear(cb, t, src->mip_level, src->layer + src->z, comp);
    if (!st) {
        return;
    }
    GX2DDownload d;
    SDL_zero(d);
    d.staging = st;
    d.staging_img = st->image;
    d.tb = (GX2DTransferBuffer *)dst->transfer_buffer;
    d.tb_offset = dst->offset;
    d.ox = comp ? src->x / 4 : src->x;
    d.oy = comp ? src->y / 4 : src->y;
    d.w = BlockCount(src->w, comp);
    d.h = BlockCount(src->h, comp);
    d.bpp = bpp;
    d.row_pixels = dst->pixels_per_row ? BlockCount(dst->pixels_per_row, comp) : d.w;
    d.bytes_swap = (Uint32)sw;
    GX2D_QueueDownload(cb, &d);
}

static void GX2D_DownloadFromBuffer(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUBufferRegion *src,
                                    const SDL_GPUTransferBufferLocation *dst)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DBuffer *b = (GX2DBuffer *)src->buffer;
    if (!b || !dst->transfer_buffer) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: download of buffer with a NULL buffer or transfer buffer");
        return;
    }
    if (GX2D_QueueBuffers(cb->r)) {
        GX2DWork w;
        SDL_zero(w);
        w.type = GX2D_WORK_DOWNLOAD_BUFFER;
        w.buf = b;
        w.tb = (GX2DTransferBuffer *)dst->transfer_buffer;
        w.u.download_buffer.src = *src;
        w.u.download_buffer.dst = *dst;
        GX2D_QueueWork(cb, &w);
        return;
    }
    GX2DDownload d;
    SDL_zero(d);
    d.is_buffer = true;
    d.src_buf = (Uint8 *)b->data + src->offset;
    d.size = src->size;
    d.tb = (GX2DTransferBuffer *)dst->transfer_buffer;
    d.tb_offset = dst->offset;
    GX2D_QueueDownload(cb, &d);
}

/* For the listener and the renderer: invalidates the texture cache for what the GPU just wrote. */
void GX2D_TextureTouched(GX2DCommandBuffer *cb, GX2DTexture *t)
{
    MarkTexDirty(cb, t);
}

