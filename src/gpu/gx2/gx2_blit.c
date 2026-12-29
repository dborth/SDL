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

/* Blit and GenerateMipmaps of the SDL_gpu -> GX2 driver: drawn with an internal shader (blit_gsh.h) onto the destination color buffer.
 * Compiled inside gx2_driver.c (single translation unit), after gx2_render.c and before gx2_device.c. */

#include "blit_gsh.h"
#include "blit_arr_gsh.h"
#include "blit_vol_gsh.h"
#include "blit_cube_gsh.h"

/* 0 = 2D, 1 = 2D array, 2 = 3D, 3 = cube */
static int BlitKind(SDL_GPUTextureType t)
{
    switch (t) {
    case SDL_GPU_TEXTURETYPE_2D_ARRAY: return 1;
    case SDL_GPU_TEXTURETYPE_3D: return 2;
    case SDL_GPU_TEXTURETYPE_CUBE: return 3;
    default: return 0;
    }
}

static bool BlitInit(GX2DRenderer *r, int kind)
{
    if (r->blit_pipe[kind]) {
        return true;
    }
    static const unsigned char *const code[4] = {blit_gsh, blit_arr_gsh, blit_vol_gsh, blit_cube_gsh};
    const size_t len[4] = {blit_gsh_len, blit_arr_gsh_len, blit_vol_gsh_len, blit_cube_gsh_len};
    SDL_GPUShaderCreateInfo si;
    SDL_zero(si);
    si.code = code[kind];
    si.code_size = len[kind];
    si.entrypoint = "main";
    si.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    si.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    si.num_uniform_buffers = 1;
    r->blit_vs[kind] = GX2D_CreateShader((SDL_GPURenderer *)r, &si);
    si.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    si.num_samplers = 1;
    si.num_uniform_buffers = 1;
    r->blit_fs[kind] = GX2D_CreateShader((SDL_GPURenderer *)r, &si);
    if (!r->blit_vs[kind] || !r->blit_fs[kind]) {
        return false;
    }
    SDL_GPUVertexBufferDescription vb;
    SDL_zero(vb);
    vb.pitch = 5 * sizeof(float);
    SDL_GPUVertexAttribute at[2];
    SDL_zero(at);
    at[0] = (SDL_GPUVertexAttribute){0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0};
    at[1] = (SDL_GPUVertexAttribute){1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 12};
    SDL_GPUColorTargetDescription cd;
    SDL_zero(cd);
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_zero(pi);
    pi.vertex_shader = r->blit_vs[kind];
    pi.fragment_shader = r->blit_fs[kind];
    pi.vertex_input_state.vertex_buffer_descriptions = &vb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = at;
    pi.vertex_input_state.num_vertex_attributes = 2;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    pi.target_info.color_target_descriptions = &cd;
    pi.target_info.num_color_targets = 1;
    r->blit_pipe[kind] = GX2D_CreateGraphicsPipeline((SDL_GPURenderer *)r, &pi);
    return r->blit_pipe[kind] != NULL;
}

static void BlitShutdown(GX2DRenderer *r)
{
    for (int k = 0; k < 4; k++) {
        if (r->blit_pipe[k]) {
            GX2D_ReleaseGraphicsPipeline((SDL_GPURenderer *)r, r->blit_pipe[k]);
        }
        if (r->blit_vs[k]) {
            GX2D_ReleaseShader((SDL_GPURenderer *)r, r->blit_vs[k]);
        }
        if (r->blit_fs[k]) {
            GX2D_ReleaseShader((SDL_GPURenderer *)r, r->blit_fs[k]);
        }
        r->blit_pipe[k] = NULL;
        r->blit_vs[k] = r->blit_fs[k] = NULL;
    }
}

/* A pass that draws `src` (level src_mip, single-level view) into rectangle dr of level dst_mip/layer of `dst`. */
static bool BlitPass(GX2DCommandBuffer *cb, GX2DTexture *src, Uint32 src_mip, float u0, float v0, float u1, float v1, float coord,
                     SDL_GPUFilter filter, GX2DTexture *dst, Uint32 dst_mip, Uint32 dst_layer, const SDL_Rect *dr,
                     SDL_GPULoadOp load_op, SDL_FColor clear)
{
    GX2DRenderer *r = cb->r;
    int kind = BlitKind(src->common.info.type);
    if (!BlitInit(r, kind)) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: could not create the internal blit pipeline: %s", SDL_GetError());
        return false;
    }
    if (!src->surface.image || !dst->surface.image) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: blit with a texture that has no memory (MEM1 lost)");
        return false;
    }
    /* single-level view of the source + own sampler (on the stack: the draw is recorded immediately) */
    GX2DTexture view = *src;
    view.tex.viewFirstMip = src_mip;
    view.tex.viewNumMips = 1;
    GX2InitTextureRegs(&view.tex);
    GX2DSampler smp;
    SDL_zero(smp);
    GX2TexXYFilterMode fm = filter == SDL_GPU_FILTER_LINEAR ? GX2_TEX_XY_FILTER_MODE_LINEAR : GX2_TEX_XY_FILTER_MODE_POINT;
    GX2InitSampler(&smp.s, GX2_TEX_CLAMP_MODE_CLAMP, fm);
    GX2InitSamplerXYFilter(&smp.s, fm, fm, GX2_TEX_ANISO_RATIO_NONE);
    GX2InitSamplerZMFilter(&smp.s, GX2_TEX_Z_FILTER_MODE_POINT, GX2_TEX_MIP_FILTER_MODE_POINT);
    GX2InitSamplerLOD(&smp.s, 0.0f, 0.0f, 0.0f);

    /* what is sampled must not be in the GPU texture caches with stale contents */
    GX2D_Invalidate(GX2_INVALIDATE_MODE_TEXTURE, src->surface.image, src->surface.imageSize);
    if (src->surface.mipmaps) {
        GX2D_Invalidate(GX2_INVALIDATE_MODE_TEXTURE, src->surface.mipmaps, src->surface.mipmapSize);
    }

    SDL_GPUCommandBuffer *c = (SDL_GPUCommandBuffer *)cb;
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = (SDL_GPUTexture *)dst;
    ct.mip_level = dst_mip;
    ct.layer_or_depth_plane = dst_layer;
    ct.clear_color = clear;
    ct.load_op = load_op;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    GX2D_BeginRenderPass(c, &ct, 1, NULL);
    SDL_GPUViewport vp = {(float)dr->x, (float)dr->y, (float)dr->w, (float)dr->h, 0.0f, 1.0f};
    GX2D_SetViewportRaw(c, &vp);
    GX2D_SetScissor(c, dr);

    /* 6 vertices (x y z u v) in the uniform ring (aligned memory, with its reuse protections already in place) */
    float *q = (float *)GX2D_RingAlloc(r, 6 * 5 * sizeof(float));
    if (!q) {
        GX2D_EndRenderPass(c);
        return false;
    }
    const float vtx[6][5] = {
        {-1, -1, 0.5f, u0, v0}, {1, -1, 0.5f, u1, v0}, {1, 1, 0.5f, u1, v1},
        {-1, -1, 0.5f, u0, v0}, {1, 1, 0.5f, u1, v1}, {-1, 1, 0.5f, u0, v1},
    };
    SDL_memcpy(q, vtx, sizeof(vtx));
    GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, q, sizeof(vtx));
    GX2DBuffer vb;
    SDL_zero(vb);
    vb.data = q;
    vb.size = sizeof(vtx);
    vb.usage = SDL_GPU_BUFFERUSAGE_VERTEX;

    GX2D_BindGraphicsPipeline(c, (SDL_GPUGraphicsPipeline *)r->blit_pipe[kind]);
    SDL_GPUBufferBinding bb = {(SDL_GPUBuffer *)&vb, 0};
    GX2D_BindVertexBuffers(c, 0, &bb, 1);
    SDL_GPUTextureSamplerBinding sb = {(SDL_GPUTexture *)&view, (SDL_GPUSampler *)&smp};
    GX2D_BindFragmentSamplers(c, 0, &sb, 1);
    const float ident[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float white[4] = {1, 1, 1, 1};
    const float cc[4] = {coord, 0, 0, 0};   /* array: layer; 3D: (z+0.5)/depth; cube: face index */
    GX2D_PushVertexUniformData(c, 0, ident, sizeof(ident));
    GX2D_PushFragmentUniformData(c, 0, kind == 0 ? white : cc, sizeof(white));
    GX2D_DrawPrimitives(c, 6, 1, 0, 0);
    GX2D_EndRenderPass(c);
    return true;
}

static void GX2D_Blit(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUBlitInfo *info)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DTexture *src = (GX2DTexture *)info->source.texture, *dst = (GX2DTexture *)info->destination.texture;
    if (!src || !dst) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: blit with a NULL texture (did its creation fail?)");
        return;
    }
    if (!dst->is_color_rt) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: the blit destination needs SDL_GPU_TEXTUREUSAGE_COLOR_TARGET");
        return;
    }
    float sw = (float)SDL_max(1u, src->surface.width >> info->source.mip_level);
    float sh = (float)SDL_max(1u, src->surface.height >> info->source.mip_level);
    float u0 = (float)info->source.x / sw, u1 = (float)(info->source.x + info->source.w) / sw;
    float v0 = (float)info->source.y / sh, v1 = (float)(info->source.y + info->source.h) / sh;
    if (info->flip_mode & SDL_FLIP_HORIZONTAL) {
        float t = u0; u0 = u1; u1 = t;
    }
    if (info->flip_mode & SDL_FLIP_VERTICAL) {
        float t = v0; v0 = v1; v1 = t;
    }
    float coord = 0.0f;
    switch (src->common.info.type) {
    case SDL_GPU_TEXTURETYPE_2D_ARRAY:
    case SDL_GPU_TEXTURETYPE_CUBE:
        coord = (float)info->source.layer_or_depth_plane;
        break;
    case SDL_GPU_TEXTURETYPE_3D: {
        float depth = (float)SDL_max(1u, src->layers >> info->source.mip_level);
        coord = ((float)info->source.layer_or_depth_plane + 0.5f) / depth;
        break;
    }
    default:
        break;
    }
    SDL_Rect dr = {(int)info->destination.x, (int)info->destination.y, (int)info->destination.w, (int)info->destination.h};
    BlitPass(cb, src, info->source.mip_level, u0, v0, u1, v1, coord, info->filter, dst, info->destination.mip_level,
             info->destination.layer_or_depth_plane, &dr, info->load_op, info->clear_color);
}

static void GX2D_GenerateMipmaps(SDL_GPUCommandBuffer *commandBuffer, SDL_GPUTexture *texture)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DTexture *t = (GX2DTexture *)texture;
    if (!t) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: generating mipmaps of a NULL texture");
        return;
    }
    if (!t->is_color_rt) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: generating mipmaps needs SDL_GPU_TEXTUREUSAGE_COLOR_TARGET");
        return;
    }
    if (GX2D_MustQueue(cb)) {
        GX2DWork work;
        SDL_zero(work);
        work.type = GX2D_WORK_MIPMAPS;
        work.tex = t;
        GX2D_QueueWork(cb, &work);
        return;
    }
    SDL_GPUTextureType type = t->common.info.type;
    for (Uint32 l = 1; l < t->surface.mipLevels; l++) {
        SDL_Rect dr = {0, 0, (int)SDL_max(1u, t->surface.width >> l), (int)SDL_max(1u, t->surface.height >> l)};
        SDL_FColor none = {0, 0, 0, 0};
        Uint32 slices = 1;
        if (type == SDL_GPU_TEXTURETYPE_2D_ARRAY) {
            slices = t->layers;
        } else if (type == SDL_GPU_TEXTURETYPE_CUBE) {
            slices = 6;
        } else if (type == SDL_GPU_TEXTURETYPE_3D) {
            slices = SDL_max(1u, t->layers >> l);
        }
        for (Uint32 i = 0; i < slices; i++) {
            float coord = 0.0f;
            if (type == SDL_GPU_TEXTURETYPE_2D_ARRAY || type == SDL_GPU_TEXTURETYPE_CUBE) {
                coord = (float)i;
            } else if (type == SDL_GPU_TEXTURETYPE_3D) {
                coord = ((float)i + 0.5f) / (float)slices;   /* normalized z: linear interpolation blends neighbouring slices */
            }
            if (!BlitPass(cb, t, l - 1, 0.0f, 0.0f, 1.0f, 1.0f, coord, SDL_GPU_FILTER_LINEAR, t, l, i, &dr, SDL_GPU_LOADOP_DONT_CARE, none)) {
                return;
            }
        }
    }
}
