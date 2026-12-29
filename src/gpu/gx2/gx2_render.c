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

/* Graphics pipelines, render passes, bindings, uniforms and draws of the SDL_gpu -> GX2 driver.
 * Compiled inside gx2_driver.c (single translation unit). */

/* ---------- conversion tables ---------- */

static GX2CompareFunction CmpFunc(SDL_GPUCompareOp op)
{
    return CompareFor(op);
}

static GX2StencilFunction StencilFunc(SDL_GPUStencilOp op)
{
    switch (op) {
    case SDL_GPU_STENCILOP_ZERO: return GX2_STENCIL_FUNCTION_ZERO;
    case SDL_GPU_STENCILOP_REPLACE: return GX2_STENCIL_FUNCTION_REPLACE;
    case SDL_GPU_STENCILOP_INCREMENT_AND_CLAMP: return GX2_STENCIL_FUNCTION_INCR_CLAMP;
    case SDL_GPU_STENCILOP_DECREMENT_AND_CLAMP: return GX2_STENCIL_FUNCTION_DECR_CLAMP;
    case SDL_GPU_STENCILOP_INVERT: return GX2_STENCIL_FUNCTION_INV;
    case SDL_GPU_STENCILOP_INCREMENT_AND_WRAP: return GX2_STENCIL_FUNCTION_INCR_WRAP;
    case SDL_GPU_STENCILOP_DECREMENT_AND_WRAP: return GX2_STENCIL_FUNCTION_DECR_WRAP;
    default: return GX2_STENCIL_FUNCTION_KEEP;
    }
}

static GX2BlendMode BlendFactor(SDL_GPUBlendFactor f)
{
    switch (f) {
    case SDL_GPU_BLENDFACTOR_ONE: return GX2_BLEND_MODE_ONE;
    case SDL_GPU_BLENDFACTOR_SRC_COLOR: return GX2_BLEND_MODE_SRC_COLOR;
    case SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR: return GX2_BLEND_MODE_INV_SRC_COLOR;
    case SDL_GPU_BLENDFACTOR_DST_COLOR: return GX2_BLEND_MODE_DST_COLOR;
    case SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR: return GX2_BLEND_MODE_INV_DST_COLOR;
    case SDL_GPU_BLENDFACTOR_SRC_ALPHA: return GX2_BLEND_MODE_SRC_ALPHA;
    case SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA: return GX2_BLEND_MODE_INV_SRC_ALPHA;
    case SDL_GPU_BLENDFACTOR_DST_ALPHA: return GX2_BLEND_MODE_DST_ALPHA;
    case SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA: return GX2_BLEND_MODE_INV_DST_ALPHA;
    case SDL_GPU_BLENDFACTOR_CONSTANT_COLOR: return GX2_BLEND_MODE_BLEND_FACTOR;
    case SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR: return GX2_BLEND_MODE_INV_BLEND_FACTOR;
    case SDL_GPU_BLENDFACTOR_SRC_ALPHA_SATURATE: return GX2_BLEND_MODE_SRC_ALPHA_SAT;
    default: return GX2_BLEND_MODE_ZERO;
    }
}

static GX2BlendCombineMode BlendOp(SDL_GPUBlendOp op)
{
    switch (op) {
    case SDL_GPU_BLENDOP_SUBTRACT: return GX2_BLEND_COMBINE_MODE_SUB;
    case SDL_GPU_BLENDOP_REVERSE_SUBTRACT: return GX2_BLEND_COMBINE_MODE_REV_SUB;
    case SDL_GPU_BLENDOP_MIN: return GX2_BLEND_COMBINE_MODE_MIN;
    case SDL_GPU_BLENDOP_MAX: return GX2_BLEND_COMBINE_MODE_MAX;
    default: return GX2_BLEND_COMBINE_MODE_ADD;
    }
}

static bool PrimMode(SDL_GPUPrimitiveType t, GX2PrimitiveMode *out)
{
    switch (t) {
    case SDL_GPU_PRIMITIVETYPE_TRIANGLELIST: *out = GX2_PRIMITIVE_MODE_TRIANGLES; return true;
    case SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP: *out = GX2_PRIMITIVE_MODE_TRIANGLE_STRIP; return true;
    case SDL_GPU_PRIMITIVETYPE_LINELIST: *out = GX2_PRIMITIVE_MODE_LINES; return true;
    case SDL_GPU_PRIMITIVETYPE_LINESTRIP: *out = GX2_PRIMITIVE_MODE_LINE_STRIP; return true;
    case SDL_GPU_PRIMITIVETYPE_POINTLIST: *out = GX2_PRIMITIVE_MODE_POINTS; return true;
    default: return false;
    }
}

#define AF(flags, type) ((GX2AttribFormat)((flags) | (type)))

/* SDL attribute format -> GX2, and number of components. */
static bool AttribFormat(SDL_GPUVertexElementFormat f, GX2AttribFormat *out, int *ncomp)
{
    const int I = GX2_ATTRIB_FLAG_INTEGER, S = GX2_ATTRIB_FLAG_SIGNED, SC = GX2_ATTRIB_FLAG_SCALED;
    switch (f) {
    case SDL_GPU_VERTEXELEMENTFORMAT_INT: *out = AF(S | I, GX2_ATTRIB_TYPE_32); *ncomp = 1; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_INT2: *out = AF(S | I, GX2_ATTRIB_TYPE_32_32); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_INT3: *out = AF(S | I, GX2_ATTRIB_TYPE_32_32_32); *ncomp = 3; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_INT4: *out = AF(S | I, GX2_ATTRIB_TYPE_32_32_32_32); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UINT: *out = AF(I, GX2_ATTRIB_TYPE_32); *ncomp = 1; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UINT2: *out = AF(I, GX2_ATTRIB_TYPE_32_32); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UINT3: *out = AF(I, GX2_ATTRIB_TYPE_32_32_32); *ncomp = 3; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UINT4: *out = AF(I, GX2_ATTRIB_TYPE_32_32_32_32); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_FLOAT: *out = AF(SC, GX2_ATTRIB_TYPE_32_FLOAT); *ncomp = 1; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2: *out = AF(SC, GX2_ATTRIB_TYPE_32_32_FLOAT); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3: *out = AF(SC, GX2_ATTRIB_TYPE_32_32_32_FLOAT); *ncomp = 3; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4: *out = AF(SC, GX2_ATTRIB_TYPE_32_32_32_32_FLOAT); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_BYTE2: *out = AF(S | I, GX2_ATTRIB_TYPE_8_8); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_BYTE4: *out = AF(S | I, GX2_ATTRIB_TYPE_8_8_8_8); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UBYTE2: *out = AF(I, GX2_ATTRIB_TYPE_8_8); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4: *out = AF(I, GX2_ATTRIB_TYPE_8_8_8_8); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_BYTE2_NORM: *out = AF(S, GX2_ATTRIB_TYPE_8_8); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM: *out = AF(S, GX2_ATTRIB_TYPE_8_8_8_8); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UBYTE2_NORM: *out = AF(0, GX2_ATTRIB_TYPE_8_8); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM: *out = AF(0, GX2_ATTRIB_TYPE_8_8_8_8); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_SHORT2: *out = AF(S | I, GX2_ATTRIB_TYPE_16_16); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_SHORT4: *out = AF(S | I, GX2_ATTRIB_TYPE_16_16_16_16); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_USHORT2: *out = AF(I, GX2_ATTRIB_TYPE_16_16); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_USHORT4: *out = AF(I, GX2_ATTRIB_TYPE_16_16_16_16); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_SHORT2_NORM: *out = AF(S, GX2_ATTRIB_TYPE_16_16); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_SHORT4_NORM: *out = AF(S, GX2_ATTRIB_TYPE_16_16_16_16); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_USHORT2_NORM: *out = AF(0, GX2_ATTRIB_TYPE_16_16); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_USHORT4_NORM: *out = AF(0, GX2_ATTRIB_TYPE_16_16_16_16); *ncomp = 4; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_HALF2: *out = AF(SC, GX2_ATTRIB_TYPE_16_16_FLOAT); *ncomp = 2; return true;
    case SDL_GPU_VERTEXELEMENTFORMAT_HALF4: *out = AF(SC, GX2_ATTRIB_TYPE_16_16_16_16_FLOAT); *ncomp = 4; return true;
    default: return false;
    }
}

static uint32_t AttribMask(int n)
{
    switch (n) {
    case 1: return GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_0, GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    case 2: return GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1);
    case 3: return GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_Z, GX2_SQ_SEL_1);
    default: return GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_Z, GX2_SQ_SEL_W);
    }
}

/* ---------- pipelines ---------- */

static SDL_GPUGraphicsPipeline *GX2D_CreateGraphicsPipeline(SDL_GPURenderer *driverData, const SDL_GPUGraphicsPipelineCreateInfo *ci)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    GX2DShader *vs = (GX2DShader *)ci->vertex_shader, *fs = (GX2DShader *)ci->fragment_shader;
    if (!vs || !fs || !vs->vs || !fs->ps) {
        SDL_SetError("SDL_gpu/GX2: the pipeline needs a valid vertex shader and a valid fragment shader");
        return NULL;
    }
    GX2DPipeline *p = (GX2DPipeline *)SDL_calloc(1, sizeof(*p));
    if (!p) {
        return NULL;
    }
    p->vs = vs;
    p->fs = fs;
    if (!PrimMode(ci->primitive_type, &p->prim)) {
        SDL_SetError("SDL_gpu/GX2: primitive type not supported");
        SDL_free(p);
        return NULL;
    }
    p->rast = ci->rasterizer_state;
    p->ds = ci->depth_stencil_state;
    p->has_depth = ci->target_info.has_depth_stencil_target;
    p->alpha_to_coverage = ci->multisample_state.enable_alpha_to_coverage;
    p->num_color_targets = ci->target_info.num_color_targets;
    for (Uint32 i = 0; i < p->num_color_targets && i < MAX_COLOR_TARGET_BINDINGS; i++) {
        p->blend[i] = ci->target_info.color_target_descriptions[i].blend_state;
    }
    const char *fw = SDL_GetHint("SDL_GPU_GX2_FLIP_WINDING");
    p->flip_winding = fw && fw[0] == '1';
    const char *ps = SDL_GetHint("SDL_GPU_GX2_POINT_SIZE");
    p->point_size = ps ? (float)SDL_atof(ps) : r->point_size;
    if (p->point_size <= 0.0f) {
        p->point_size = 1.0f;
    }

    p->common.num_vertex_samplers = vs->num_samplers;
    p->common.num_vertex_uniform_buffers = vs->num_uniform_buffers;
    p->common.num_fragment_samplers = fs->num_samplers;
    p->common.num_fragment_uniform_buffers = fs->num_uniform_buffers;

    /* Vertex input -> fetch shader. The k-th SDL location (in order) matches the k-th shader input. */
    const SDL_GPUVertexInputState *vi = &ci->vertex_input_state;
    p->num_vb = vi->num_vertex_buffers;
    for (Uint32 i = 0; i < vi->num_vertex_buffers; i++) {
        if (vi->vertex_buffer_descriptions[i].slot < MAX_VERTEX_BUFFERS) {
            p->vb_pitch[vi->vertex_buffer_descriptions[i].slot] = vi->vertex_buffer_descriptions[i].pitch;
            p->vb_instance[vi->vertex_buffer_descriptions[i].slot] = vi->vertex_buffer_descriptions[i].input_rate == SDL_GPU_VERTEXINPUTRATE_INSTANCE;
        }
    }
    GX2VertexShader *gvs = vs->vs;
    Uint32 nshader = gvs->attribVarCount;
    if (vi->num_vertex_attributes != nshader) {
        SDL_SetError("SDL_gpu/GX2: the shader has %u inputs and the pipeline defines %u attributes (they must match)",
                     (unsigned)nshader, (unsigned)vi->num_vertex_attributes);
        SDL_free(p);
        return NULL;
    }
    if (nshader > MAX_VERTEX_ATTRIBUTES) {
        SDL_SetError("SDL_gpu/GX2: too many attributes");
        SDL_free(p);
        return NULL;
    }
    /* CafeGLSL keeps layout(location=N): the GX2 location of each input is the GLSL one (checked against the shader log) */
    for (Uint32 i = 0; i < nshader; i++) {
        bool found = false;
        for (Uint32 k = 0; k < nshader; k++) {
            found = found || gvs->attribVars[k].location == vi->vertex_attributes[i].location;
        }
        if (!found) {
            SDL_SetError("SDL_gpu/GX2: the shader has no input at location %u", (unsigned)vi->vertex_attributes[i].location);
            SDL_free(p);
            return NULL;
        }
    }

    GX2AttribStream attrs[MAX_VERTEX_ATTRIBUTES];
    for (Uint32 i = 0; i < nshader; i++) {
        const SDL_GPUVertexAttribute *a = &vi->vertex_attributes[i];
        GX2AttribFormat fmt;
        int nc;
        if (!AttribFormat(a->format, &fmt, &nc)) {
            SDL_SetError("SDL_gpu/GX2: attribute format not supported");
            SDL_free(p);
            return NULL;
        }
        SDL_zero(attrs[i]);
        attrs[i].location = a->location;
        attrs[i].buffer = a->buffer_slot;
        attrs[i].offset = a->offset;
        attrs[i].format = fmt;
        attrs[i].type = GX2_ATTRIB_INDEX_PER_VERTEX;
        attrs[i].aluDivisor = 0;
        attrs[i].mask = AttribMask(nc);
        attrs[i].endianSwap = GX2_ENDIAN_SWAP_DEFAULT;
        for (Uint32 b = 0; b < vi->num_vertex_buffers; b++) {
            if (vi->vertex_buffer_descriptions[b].slot == a->buffer_slot &&
                vi->vertex_buffer_descriptions[b].input_rate == SDL_GPU_VERTEXINPUTRATE_INSTANCE) {
                attrs[i].type = GX2_ATTRIB_INDEX_PER_INSTANCE;
                attrs[i].aluDivisor = 1;
            }
        }
    }
    uint32_t fsz = GX2CalcFetchShaderSizeEx(nshader, GX2_FETCH_SHADER_TESSELLATION_NONE, GX2_TESSELLATION_MODE_DISCRETE);
    p->fetch_mem = GX2D_Alloc(fsz ? fsz : 0x100, GX2_SHADER_PROGRAM_ALIGNMENT);
    if (!p->fetch_mem) {
        SDL_SetError("SDL_gpu/GX2: out of memory for the fetch shader");
        SDL_free(p);
        return NULL;
    }
    GX2InitFetchShaderEx(&p->fetch, p->fetch_mem, nshader, attrs, GX2_FETCH_SHADER_TESSELLATION_NONE,
                         GX2_TESSELLATION_MODE_DISCRETE);
    GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, p->fetch_mem, fsz);
    vs->refs++;
    fs->refs++;
    return (SDL_GPUGraphicsPipeline *)p;
}

static void FreePipeline(GX2DRenderer *r, void *x)
{
    GX2DPipeline *p = (GX2DPipeline *)x;
    (void)r;
    GX2D_Free(p->fetch_mem);
    UnrefShader(p->vs);
    UnrefShader(p->fs);
    SDL_free(p);
}

static void GX2D_ReleaseGraphicsPipeline(SDL_GPURenderer *driverData, SDL_GPUGraphicsPipeline *pipeline)
{
    GX2D_Defer((GX2DRenderer *)driverData, FreePipeline, pipeline);
}

/* ---------- render pass ---------- */

static void SetDefaultState(GX2DCommandBuffer *cb)
{
    (void)cb;
    GX2SetDepthStencilControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS, FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS,
                              GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_COMPARE_FUNC_ALWAYS, GX2_STENCIL_FUNCTION_KEEP, GX2_STENCIL_FUNCTION_KEEP,
                              GX2_STENCIL_FUNCTION_KEEP);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0x00, FALSE, TRUE);
    GX2SetTargetChannelMasks(GX2_CHANNEL_MASK_RGBA, GX2_CHANNEL_MASK_RGBA, GX2_CHANNEL_MASK_RGBA, GX2_CHANNEL_MASK_RGBA,
                             GX2_CHANNEL_MASK_RGBA, GX2_CHANNEL_MASK_RGBA, GX2_CHANNEL_MASK_RGBA, GX2_CHANNEL_MASK_RGBA);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);
    GX2SetAlphaToMask(FALSE, GX2_ALPHA_TO_MASK_MODE_NON_DITHERED);
}

static void GX2D_BindGraphicsPipeline(SDL_GPUCommandBuffer *commandBuffer, SDL_GPUGraphicsPipeline *pipeline);

/* The viewport and the scissor are remembered so that GX2D_RestorePass can emit them again. */
static void EmitViewport(GX2DCommandBuffer *cb, float x, float y, float w, float h, float near_z, float far_z)
{
    const float v[6] = { x, y, w, h, near_z, far_z };
    SDL_memcpy(cb->viewport, v, sizeof(v));
    if (GX2D_GpuUsable()) {
        GX2SetViewport(x, y, w, h, near_z, far_z);
    }
}

static void EmitScissor(GX2DCommandBuffer *cb, Uint32 x, Uint32 y, Uint32 w, Uint32 h)
{
    const Uint32 s[4] = { x, y, w, h };
    SDL_memcpy(cb->scissor, s, sizeof(s));
    if (GX2D_GpuUsable()) {
        GX2SetScissor(x, y, w, h);
    }
}

/* The video driver allocates a new color buffer when the foreground comes back: refresh the wrapper of a swapchain texture. */
static void RefreshSwapchain(GX2DRenderer *r, GX2DTexture *t)
{
    for (Uint32 k = 0; t->is_swapchain && k < r->num_windows; k++) {
        if (r->windows[k].swap == t) {
            t->surface = r->vdata->outputs[r->windows[k].output].color_buffer.surface;
        }
    }
}

static void GX2D_BeginRenderPass(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUColorTargetInfo *colors,
                                 Uint32 num_colors, const SDL_GPUDepthStencilTargetInfo *ds)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DRenderer *r = cb->r;
    GX2ColorBuffer cbufs[MAX_COLOR_TARGET_BINDINGS];
    GX2DepthBuffer dbuf;
    bool have_depth = false;
    Uint32 w = 0, h = 0;

    cb->pipeline = NULL;
    cb->pass_num_colors = 0;
    cb->vb_dirty = true;
    cb->pass_dropped = !GX2D_GpuUsable();
    if (cb->pass_dropped) {
        /* HOME released the foreground or is closing the application: recording GPU commands may never return. The targets are
         * not set, so nothing of this pass may be drawn even if the foreground comes back before it ends. */
        return;
    }
    cb->vsamp_dirty = cb->fsamp_dirty = true;
    SDL_zero(cb->vsamp);
    SDL_zero(cb->fsamp);
    cb->vstorage_dirty = cb->fstorage_dirty = true;
    SDL_zero(cb->vsbuf);
    SDL_zero(cb->fsbuf);
    SDL_zero(cb->vstex);
    SDL_zero(cb->fstex);

    /* 1) clean context BEFORE the clears (the previous one may have freed buffers still bound), then the clears:
     *    GX2ClearColor/ClearDepthStencil dirty the context, so it is restored afterwards and everything is bound again */
    GX2SetContextState(r->ctx);
    for (Uint32 i = 0; i < num_colors; i++) {
        GX2DTexture *t = (GX2DTexture *)colors[i].texture;
        if (!t || !t->surface.image) {
            SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: render target has no memory (MEM1 lost)");
            cb->pass_dropped = true;
            return;
        }
        cbufs[i] = t->color;
        cbufs[i].surface = t->surface;
        cbufs[i].viewMip = colors[i].mip_level;
        cbufs[i].viewFirstSlice = colors[i].layer_or_depth_plane;
        cbufs[i].viewNumSlices = 1;
        GX2D_InitColorBuffer(&cbufs[i], t->common.info.format);
        if (colors[i].load_op == SDL_GPU_LOADOP_CLEAR) {
            const SDL_FColor *c = &colors[i].clear_color;
            const bool bgra = GX2D_IsBGRA(t->common.info.format);   /* the clear ignores COMP_SWAP: swap here */
            GX2ClearColor(&cbufs[i], bgra ? c->b : c->r, c->g, bgra ? c->r : c->b, c->a);
        }
        if (i == 0) {
            w = SDL_max(1u, t->surface.width >> colors[i].mip_level);
            h = SDL_max(1u, t->surface.height >> colors[i].mip_level);
        }
        if (!t->is_swapchain) {
            GX2D_TextureTouched(cb, t);
        }
    }
    if (ds && ds->texture) {
        GX2DTexture *t = (GX2DTexture *)ds->texture;
        if (!t->surface.image) {
            cb->pass_dropped = true;
            return;
        }
        have_depth = true;
        dbuf = t->depth;
        dbuf.surface = t->surface;
        dbuf.viewMip = ds->mip_level;
        dbuf.viewFirstSlice = ds->layer;
        dbuf.viewNumSlices = 1;
        dbuf.depthClear = ds->clear_depth;
        dbuf.stencilClear = ds->clear_stencil;
        GX2InitDepthBufferRegs(&dbuf);
        GX2ClearFlags flags = (GX2ClearFlags)0;
        if (ds->load_op == SDL_GPU_LOADOP_CLEAR) {
            flags = (GX2ClearFlags)(flags | GX2_CLEAR_FLAGS_DEPTH);
        }
        if (ds->stencil_load_op == SDL_GPU_LOADOP_CLEAR) {
            flags = (GX2ClearFlags)(flags | GX2_CLEAR_FLAGS_STENCIL);
        }
        if (flags) {
            GX2ClearDepthStencilEx(&dbuf, ds->clear_depth, ds->clear_stencil, flags);
        }
        if (w == 0) {
            w = t->surface.width;
            h = t->surface.height;
        }
    }

    /* 2) clean context + buffers + default state */
    GX2SetContextState(r->ctx);
    for (Uint32 i = 0; i < num_colors; i++) {
        GX2SetColorBuffer(&cbufs[i], (GX2RenderTarget)i);
    }
    if (have_depth) {
        GX2SetDepthBuffer(&dbuf);
    }
    if (cb->r->flip_viewport) {   /* see GX2D_SetViewport */
        EmitViewport(cb, 0.0f, (float)h, (float)w, -(float)h, 0.0f, 1.0f);
    } else {
        EmitViewport(cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
    }
    EmitScissor(cb, 0, 0, w, h);
    GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK);
    SetDefaultState(cb);
    cb->rt_w = w;
    cb->rt_h = h;

    for (Uint32 i = 0; i < num_colors; i++) {
        cb->pass_color[i] = (GX2DTexture *)colors[i].texture;
        cb->pass_cbuf[i] = cbufs[i];
        const bool resolve = colors[i].store_op == SDL_GPU_STOREOP_RESOLVE || colors[i].store_op == SDL_GPU_STOREOP_RESOLVE_AND_STORE;
        cb->pass_resolve[i] = resolve ? (GX2DTexture *)colors[i].resolve_texture : NULL;
        cb->pass_resolve_mip[i] = colors[i].resolve_mip_level;
        cb->pass_resolve_layer[i] = colors[i].resolve_layer;
    }
    cb->pass_num_colors = num_colors;
    cb->pass_depth = have_depth ? (GX2DTexture *)ds->texture : NULL;
    if (have_depth) {
        cb->pass_dbuf = dbuf;
    }
    r->pass_cb = cb;
}

/* The foreground came back while a render pass was open (the application processed events inside it). The video
 * driver has made its own context current; ours was shadowed by the GPU, so loading it brings the pass state back.
 * The viewport, the scissor, the pipeline and its bindings are emitted again anyway, and what lived in MEM1 has a new
 * address. */
void GX2D_RestorePass(GX2DRenderer *r)
{
    GX2DCommandBuffer *cb = r->pass_cb;
    if (!cb) {
        return;
    }
    GX2SetContextState(r->ctx);
    for (Uint32 i = 0; i < cb->pass_num_colors; i++) {
        GX2DTexture *t = cb->pass_color[i];
        RefreshSwapchain(r, t);
        if (t->surface.image) {
            cb->pass_cbuf[i].surface.image = t->surface.image;
            GX2D_InitColorBuffer(&cb->pass_cbuf[i], t->common.info.format);
            GX2SetColorBuffer(&cb->pass_cbuf[i], (GX2RenderTarget)i);
        }
    }
    if (cb->pass_depth && cb->pass_depth->surface.image) {
        cb->pass_dbuf.surface.image = cb->pass_depth->surface.image;
        GX2InitDepthBufferRegs(&cb->pass_dbuf);
        GX2SetDepthBuffer(&cb->pass_dbuf);
    }
    EmitViewport(cb, cb->viewport[0], cb->viewport[1], cb->viewport[2], cb->viewport[3], cb->viewport[4], cb->viewport[5]);
    EmitScissor(cb, cb->scissor[0], cb->scissor[1], cb->scissor[2], cb->scissor[3]);
    /* marks vertex buffers, uniforms, samplers and storage as pending: the next draw emits them */
    if (cb->pipeline) {
        GX2D_BindGraphicsPipeline((SDL_GPUCommandBuffer *)cb, (SDL_GPUGraphicsPipeline *)cb->pipeline);
    }
}

static void GX2D_EndRenderPass(SDL_GPUCommandBuffer *commandBuffer)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DRenderer *r = cb->r;
    bool resolved = false;
    for (Uint32 i = 0; i < cb->pass_num_colors && GX2D_GpuUsable(); i++) {
        GX2DTexture *dst = cb->pass_resolve[i];
        if (!dst || !cb->pass_color[i] || !cb->pass_color[i]->surface.image) {
            continue;
        }
        RefreshSwapchain(r, dst);
        if (!dst->surface.image) {
            continue;
        }
        GX2ResolveAAColorBuffer(&cb->pass_cbuf[i], &dst->surface, cb->pass_resolve_mip[i], cb->pass_resolve_layer[i]);
        GX2D_Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER | GX2_INVALIDATE_MODE_TEXTURE, dst->surface.image, dst->surface.imageSize);
        if (dst->surface.mipmaps) {
            GX2D_Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER | GX2_INVALIDATE_MODE_TEXTURE, dst->surface.mipmaps, dst->surface.mipmapSize);
        }
        if (!dst->is_swapchain) {
            GX2D_TextureTouched(cb, dst);
        }
        resolved = true;
    }
    if (resolved) {
        GX2SetContextState(r->ctx);   /* the resolve draws with its own state */
    }
    cb->pass_num_colors = 0;
    cb->pipeline = NULL;
    cb->pass_dropped = false;
    if (r->pass_cb == cb) {   /* a dropped pass is not in it: another thread may have one open */
        r->pass_cb = NULL;
    }
}

static void GX2D_BindGraphicsPipeline(SDL_GPUCommandBuffer *commandBuffer, SDL_GPUGraphicsPipeline *pipeline)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DPipeline *p = (GX2DPipeline *)pipeline;
    if (!p) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: BindGraphicsPipeline with a NULL pipeline (did its creation fail?)");
        cb->pipeline = NULL;
        return;
    }
    if (cb->pass_dropped) {
        cb->pipeline = NULL;
        return;
    }
    cb->pipeline = p;
    cb->vb_dirty = true;
    for (Uint32 i = 0; i < GX2D_MAX_STAGE_UBO; i++) {
        cb->vubo[i].dirty = cb->vubo[i].ptr != NULL;
        cb->fubo[i].dirty = cb->fubo[i].ptr != NULL;
    }
    cb->vsamp_dirty = cb->fsamp_dirty = true;
    cb->vstorage_dirty = cb->fstorage_dirty = true;
    if (!GX2D_GpuUsable()) {
        return;   /* remembered: GX2D_RestorePass() binds it when the foreground is back */
    }

    GX2SetFetchShader(&p->fetch);
    GX2SetVertexShader(p->vs->vs);
    GX2SetPixelShader(p->fs->ps);

    /* rasterizer */
    bool cull_front = p->rast.cull_mode == SDL_GPU_CULLMODE_FRONT;
    bool cull_back = p->rast.cull_mode == SDL_GPU_CULLMODE_BACK;
    GX2FrontFace ff = p->rast.front_face == SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE ? GX2_FRONT_FACE_CCW : GX2_FRONT_FACE_CW;
    if (p->flip_winding) {
        ff = ff == GX2_FRONT_FACE_CCW ? GX2_FRONT_FACE_CW : GX2_FRONT_FACE_CCW;
    }
    bool line = p->rast.fill_mode == SDL_GPU_FILLMODE_LINE;
    GX2SetPolygonControl(ff, cull_front, cull_back, line, GX2_POLYGON_MODE_LINE, GX2_POLYGON_MODE_LINE,
                         p->rast.enable_depth_bias, p->rast.enable_depth_bias, p->rast.enable_depth_bias);
    if (p->rast.enable_depth_bias) {
        GX2SetPolygonOffset(p->rast.depth_bias_constant_factor, p->rast.depth_bias_slope_factor,
                            p->rast.depth_bias_constant_factor, p->rast.depth_bias_slope_factor, p->rast.depth_bias_clamp);
    }
    GX2SetPointSize(p->point_size, p->point_size);

    /* depth / stencil */
    bool dt = p->has_depth && p->ds.enable_depth_test;
    bool dw = dt && p->ds.enable_depth_write;
    bool st = p->has_depth && p->ds.enable_stencil_test;
    GX2SetDepthStencilControl(dt, dw, CmpFunc(p->ds.compare_op), st, st,
                              CmpFunc(p->ds.front_stencil_state.compare_op), StencilFunc(p->ds.front_stencil_state.pass_op),
                              StencilFunc(p->ds.front_stencil_state.depth_fail_op), StencilFunc(p->ds.front_stencil_state.fail_op),
                              CmpFunc(p->ds.back_stencil_state.compare_op), StencilFunc(p->ds.back_stencil_state.pass_op),
                              StencilFunc(p->ds.back_stencil_state.depth_fail_op), StencilFunc(p->ds.back_stencil_state.fail_op));
    if (st) {
        GX2SetStencilMask(p->ds.compare_mask, p->ds.write_mask, cb->stencil_ref, p->ds.compare_mask, p->ds.write_mask,
                          cb->stencil_ref);
    }

    /* blending and channel mask */
    Uint8 blend_mask = 0;
    GX2ChannelMask masks[8];
    for (int i = 0; i < 8; i++) {
        masks[i] = GX2_CHANNEL_MASK_RGBA;
    }
    for (Uint32 i = 0; i < p->num_color_targets && i < MAX_COLOR_TARGET_BINDINGS; i++) {
        const SDL_GPUColorTargetBlendState *b = &p->blend[i];
        if (b->enable_blend) {
            blend_mask |= (Uint8)(1u << i);
            GX2SetBlendControl((GX2RenderTarget)i, BlendFactor(b->src_color_blendfactor), BlendFactor(b->dst_color_blendfactor),
                               BlendOp(b->color_blend_op), TRUE, BlendFactor(b->src_alpha_blendfactor),
                               BlendFactor(b->dst_alpha_blendfactor), BlendOp(b->alpha_blend_op));
        }
        if (b->enable_color_write_mask) {
            masks[i] = (GX2ChannelMask)b->color_write_mask;
        }
    }
    GX2SetColorControl(GX2_LOGIC_OP_COPY, blend_mask, FALSE, TRUE);
    GX2SetAlphaToMask(p->alpha_to_coverage, GX2_ALPHA_TO_MASK_MODE_NON_DITHERED);
    GX2SetTargetChannelMasks(masks[0], masks[1], masks[2], masks[3], masks[4], masks[5], masks[6], masks[7]);
    GX2SetBlendConstantColor(cb->blend_const[0], cb->blend_const[1], cb->blend_const[2], cb->blend_const[3]);
}

/* Viewport without any flip: for the driver's own shaders (blit), which were converted for GX2's native +Y-down-in-shader layout. */
static void GX2D_SetViewportRaw(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUViewport *v)
{
    EmitViewport((GX2DCommandBuffer *)commandBuffer, v->x, v->y, v->w, v->h, v->min_depth, v->max_depth);
}

/* SDL_gpu's NDC has +Y up and its viewport origin is the top-left corner. Shaders converted by wiiu-shaderc are mirrored in Y
 * (--flip-vert-y), so the viewport is mirrored back here, as SDL's Vulkan backend does with a negative height. */
static void GX2D_SetViewport(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUViewport *v)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    if (cb->r->flip_viewport) {
        EmitViewport(cb, v->x, v->y + v->h, v->w, -v->h, v->min_depth, v->max_depth);
    } else {
        EmitViewport(cb, v->x, v->y, v->w, v->h, v->min_depth, v->max_depth);
    }
}

static void GX2D_SetScissor(SDL_GPUCommandBuffer *commandBuffer, const SDL_Rect *s)
{
    EmitScissor((GX2DCommandBuffer *)commandBuffer, (Uint32)SDL_max(0, s->x), (Uint32)SDL_max(0, s->y), (Uint32)SDL_max(0, s->w),
                (Uint32)SDL_max(0, s->h));
}

static void GX2D_SetBlendConstants(SDL_GPUCommandBuffer *commandBuffer, SDL_FColor c)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    cb->blend_const[0] = c.r;
    cb->blend_const[1] = c.g;
    cb->blend_const[2] = c.b;
    cb->blend_const[3] = c.a;
    if (GX2D_GpuUsable()) {
        GX2SetBlendConstantColor(c.r, c.g, c.b, c.a);
    }
}

static void GX2D_SetStencilReference(SDL_GPUCommandBuffer *commandBuffer, Uint8 ref)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    cb->stencil_ref = ref;
    if (GX2D_GpuUsable() && cb->pipeline && cb->pipeline->has_depth && cb->pipeline->ds.enable_stencil_test) {
        const SDL_GPUDepthStencilState *d = &cb->pipeline->ds;
        GX2SetStencilMask(d->compare_mask, d->write_mask, ref, d->compare_mask, d->write_mask, ref);
    }
}

/* ---------- bindings ---------- */

static void TouchBuffer(GX2DCommandBuffer *cb, GX2DBuffer *b)
{
    b->bound_epoch = cb->r->submit_epoch + 1;
}

static void GX2D_BindVertexBuffers(SDL_GPUCommandBuffer *commandBuffer, Uint32 first, const SDL_GPUBufferBinding *b, Uint32 n)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    for (Uint32 i = 0; i < n && first + i < MAX_VERTEX_BUFFERS; i++) {
        cb->vbuf[first + i] = (GX2DBuffer *)b[i].buffer;
        cb->voffset[first + i] = b[i].offset;
        if (cb->vbuf[first + i]) {
            TouchBuffer(cb, cb->vbuf[first + i]);
        }
    }
    cb->vb_dirty = true;
}

static void GX2D_BindIndexBuffer(SDL_GPUCommandBuffer *commandBuffer, const SDL_GPUBufferBinding *b, SDL_GPUIndexElementSize size)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    cb->ibuf = (GX2DBuffer *)b->buffer;
    cb->ioffset = b->offset;
    cb->isize = size;
    if (cb->ibuf) {
        TouchBuffer(cb, cb->ibuf);
    }
}

static void BindSamplers(GX2DCommandBuffer *cb, SDL_GPUTextureSamplerBinding *dst, Uint32 first,
                         const SDL_GPUTextureSamplerBinding *b, Uint32 n)
{
    for (Uint32 i = 0; i < n && first + i < GX2D_MAX_SAMPLERS; i++) {
        dst[first + i] = b[i];
    }
    (void)cb;
}

static void GX2D_BindVertexSamplers(SDL_GPUCommandBuffer *commandBuffer, Uint32 first, const SDL_GPUTextureSamplerBinding *b, Uint32 n)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    BindSamplers(cb, cb->vsamp, first, b, n);
    cb->vsamp_dirty = true;
}

static void GX2D_BindFragmentSamplers(SDL_GPUCommandBuffer *commandBuffer, Uint32 first, const SDL_GPUTextureSamplerBinding *b, Uint32 n)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    BindSamplers(cb, cb->fsamp, first, b, n);
    cb->fsamp_dirty = true;
}

/* ---------- storage (read-only) ----------
 * SDL_gpu numbers the resources of a shader stage as: samplers, then storage textures, then storage buffers (the GLSL binding).
 * The GPU keeps all of them in one bank of 16 resources per stage, so the SDL binding is also the resource index.
 * A storage texture is an ordinary texture (read with texelFetch). A storage buffer is a "valid buffer" resource that the shader
 * reads with a native fetch; GX2 has no call to write that descriptor, so it is sent as a raw SET_RESOURCE packet. */

static void GX2D_BindVertexStorageTextures(SDL_GPUCommandBuffer *commandBuffer, Uint32 first, SDL_GPUTexture *const *t, Uint32 n)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    for (Uint32 i = 0; i < n && first + i < GX2D_MAX_STORAGE; i++) {
        cb->vstex[first + i] = (GX2DTexture *)t[i];
    }
    cb->vstorage_dirty = true;
}

static void GX2D_BindFragmentStorageTextures(SDL_GPUCommandBuffer *commandBuffer, Uint32 first, SDL_GPUTexture *const *t, Uint32 n)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    for (Uint32 i = 0; i < n && first + i < GX2D_MAX_STORAGE; i++) {
        cb->fstex[first + i] = (GX2DTexture *)t[i];
    }
    cb->fstorage_dirty = true;
}

static void GX2D_BindVertexStorageBuffers(SDL_GPUCommandBuffer *commandBuffer, Uint32 first, SDL_GPUBuffer *const *b, Uint32 n)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    for (Uint32 i = 0; i < n && first + i < GX2D_MAX_STORAGE; i++) {
        cb->vsbuf[first + i] = (GX2DBuffer *)b[i];
        if (cb->vsbuf[first + i]) {
            TouchBuffer(cb, cb->vsbuf[first + i]);
        }
    }
    cb->vstorage_dirty = true;
}

static void GX2D_BindFragmentStorageBuffers(SDL_GPUCommandBuffer *commandBuffer, Uint32 first, SDL_GPUBuffer *const *b, Uint32 n)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    for (Uint32 i = 0; i < n && first + i < GX2D_MAX_STORAGE; i++) {
        cb->fsbuf[first + i] = (GX2DBuffer *)b[i];
        if (cb->fsbuf[first + i]) {
            TouchBuffer(cb, cb->fsbuf[first + i]);
        }
    }
    cb->fstorage_dirty = true;
}

/* Writes the descriptor of a read-only buffer into resource `unit` of the vertex or pixel stage.
 * Layout (AMD R700 ISA, valid buffer): address, size - 1, {stride 4, 32-bit uint data, big-endian words}, request size 1, type "buffer". */
static void EmitStorageBuffer(const void *data, Uint32 size, Uint32 format, Uint32 unit, bool vertex)
{
    static __attribute__((aligned(64))) Uint32 packet[16];
    packet[0] = 0xC0076D00u;                                  /* PM4 type 3, SET_RESOURCE, 1 + 7 words */
    packet[1] = vertex ? 0x460u + 7u * unit : 7u * unit;      /* offset of the resource inside the bank */
    packet[2] = OSEffectiveToPhysical((uint32_t)(uintptr_t)data);
    packet[3] = size - 1u;
    packet[4] = (4u << 8) | (format << 20) | (1u << 26) | (2u << 30);   /* stride 4, data format, NUM_FORMAT_INT, ENDIAN_8IN32 */
    packet[5] = 1u;
    packet[6] = 0;
    packet[7] = 0;
    packet[8] = 0xC0000000u;                                  /* TYPE = VALID_BUFFER */
    DCFlushRange(packet, 36);
    GX2CopyDisplayList(packet, 36);
}

static void WarnUnboundStorage(GX2DRenderer *r)
{
    if (!r->warned_unbound_storage) {
        r->warned_unbound_storage = true;
        SDL_SetError("SDL_gpu/GX2: a shader declares a storage resource with nothing valid bound to it: it reads zeros");
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "%s", SDL_GetError());
    }
}

/* Every declared slot gets a descriptor, so that none keeps the one of an earlier draw. */
static void ApplyStorage(GX2DCommandBuffer *cb, const GX2DShader *sh, bool vertex)
{
    GX2DRenderer *r = cb->r;
    GX2DBuffer *const *bufs = vertex ? cb->vsbuf : cb->fsbuf;
    GX2DTexture *const *texs = vertex ? cb->vstex : cb->fstex;
    Uint32 unit = sh->num_samplers;
    for (Uint32 k = 0; k < sh->num_storage_textures; k++, unit++) {
        const GX2Texture *tex = &r->null_texture;
        if (texs[k] && texs[k]->surface.image) {
            tex = &texs[k]->tex;
        } else {
            WarnUnboundStorage(r);
        }
        if (vertex) {
            GX2SetVertexTexture((GX2Texture *)tex, unit);
            GX2SetVertexSampler(&r->storage_sampler, unit);
        } else {
            GX2SetPixelTexture((GX2Texture *)tex, unit);
            GX2SetPixelSampler(&r->storage_sampler, unit);
        }
    }
    for (Uint32 k = 0; k < sh->num_storage_buffers; k++, unit++) {
        const GX2DBuffer *b = bufs[k];
        if (b && b->data && (b->size & ~3u) != 0) {
            EmitStorageBuffer(b->data, b->size & ~3u, GX2D_FETCH_32, unit, vertex);
        } else {
            WarnUnboundStorage(r);
            EmitStorageBuffer(r->null_buffer, GX2D_NULL_BUFFER_SIZE, GX2D_FETCH_32, unit, vertex);
        }
    }
}

/* ---------- uniforms ---------- */

static void PushUniformBlock(GX2DCommandBuffer *cb, GX2DUniformSlot *slots, const GX2UniformBlock *blocks, Uint32 num_blocks,
                             Uint32 slot, const void *data, Uint32 len)
{
    if (slot >= GX2D_MAX_STAGE_UBO) {
        return;
    }
    Uint32 blocksz = 0;
    /* SDL allows pushing uniforms before binding the pipeline: then the block size is unknown (`len` is used;
       when the pipeline is bound the slot is marked pending again). */
    /* the SDL slot is the GLSL binding, which CafeGLSL stores in uniformBlocks[i].offset (the array order is alphabetical) */
    for (Uint32 i = 0; i < num_blocks; i++) {
        if (blocks[i].offset == slot) {
            blocksz = blocks[i].size;
        }
    }
    Uint32 total = SDL_max(len, blocksz);
    Uint32 *dst = (Uint32 *)GX2D_RingAlloc(cb->r, total);
    if (!dst) {
        return;
    }
    /* The CPU is big-endian and the GPU reads uniform blocks as little-endian: every 32-bit word is swapped. */
    if (cb->r->ubo_mode == 2) {
        DCZeroRange(dst, (total + 31) & ~31u);   /* claims the cache lines without reading them from memory (they will be overwritten) */
    }
    const Uint32 *src = (const Uint32 *)data;
    Uint32 words = (len + 3) / 4;
    for (Uint32 i = 0; i < words; i++) {
        Uint32 v;
        if ((i + 1) * 4 <= len) {
            v = src[i];
        } else {
            v = 0;
            SDL_memcpy(&v, (const Uint8 *)data + i * 4, len - i * 4);
        }
        dst[i] = __builtin_bswap32(v);
    }
    for (Uint32 i = words; i < (total + 3) / 4; i++) {
        dst[i] = 0;
    }
    if (cb->r->ubo_perpush_inval) {
        GX2D_Invalidate((GX2InvalidateMode)(GX2_INVALIDATE_MODE_CPU | GX2_INVALIDATE_MODE_UNIFORM_BLOCK), dst, total);
    } else {
        DCFlushRange(dst, total);   /* CPU -> memory; the GPU cache was already invalidated when the region started */
    }
    slots[slot].ptr = dst;
    slots[slot].size = SDL_max(blocksz, ((total + 15) & ~15u));
    slots[slot].dirty = true;
}

static void PushUniform(GX2DCommandBuffer *cb, GX2DUniformSlot *slots, bool vertex, Uint32 slot, const void *data, Uint32 len)
{
    GX2DPipeline *p = cb->pipeline;
    if (!p) {
        PushUniformBlock(cb, slots, NULL, 0, slot, data, len);
    } else if (vertex) {
        PushUniformBlock(cb, slots, p->vs->vs->uniformBlocks, p->vs->vs->uniformBlockCount, slot, data, len);
    } else {
        PushUniformBlock(cb, slots, p->fs->ps->uniformBlocks, p->fs->ps->uniformBlockCount, slot, data, len);
    }
}

static void GX2D_PushVertexUniformData(SDL_GPUCommandBuffer *commandBuffer, Uint32 slot, const void *data, Uint32 len)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    PushUniform(cb, cb->vubo, true, slot, data, len);
}

static void GX2D_PushFragmentUniformData(SDL_GPUCommandBuffer *commandBuffer, Uint32 slot, const void *data, Uint32 len)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    PushUniform(cb, cb->fubo, false, slot, data, len);
}

/* ---------- draws ---------- */

static void ApplyDrawState(GX2DCommandBuffer *cb)
{
    GX2DPipeline *p = cb->pipeline;
    if (cb->vb_dirty) {
        for (Uint32 i = 0; i < p->num_vb; i++) {
            GX2DBuffer *b = cb->vbuf[i];
            if (b) {
                Uint32 off = cb->voffset[i];
                if (p->vb_instance[i]) {
                    off += cb->first_instance * p->vb_pitch[i];   /* base instance: skip to element first_instance */
                }
                GX2SetAttribBuffer(i, b->size - off, p->vb_pitch[i], (Uint8 *)b->data + off);
            }
        }
        cb->vb_dirty = false;
    }
    for (uint32_t i = 0; i < p->vs->vs->uniformBlockCount; i++) {
        uint32_t slot = p->vs->vs->uniformBlocks[i].offset;
        if (slot < GX2D_MAX_STAGE_UBO && cb->vubo[slot].ptr && cb->vubo[slot].dirty) {
            GX2SetVertexUniformBlock(slot, cb->vubo[slot].size, cb->vubo[slot].ptr);
            cb->vubo[slot].dirty = false;
        }
    }
    for (uint32_t i = 0; i < p->fs->ps->uniformBlockCount; i++) {
        uint32_t slot = p->fs->ps->uniformBlocks[i].offset;
        if (slot < GX2D_MAX_STAGE_UBO && cb->fubo[slot].ptr && cb->fubo[slot].dirty) {
            GX2SetPixelUniformBlock(slot, cb->fubo[slot].size, cb->fubo[slot].ptr);
            cb->fubo[slot].dirty = false;
        }
    }
    /* constant arrays: after the application's uniforms, whose slot they may share, so those are set again next time */
    const GX2DShader *stages[2] = {p->vs, p->fs};
    for (int s = 0; s < 2; s++) {
        const GX2DConstants *c = &stages[s]->constants;
        if (!c->data) {
            continue;
        }
        if (s == 0) {
            GX2SetVertexUniformBlock(c->slot, c->size, c->data);
        } else {
            GX2SetPixelUniformBlock(c->slot, c->size, c->data);
        }
        if (c->slot < GX2D_MAX_STAGE_UBO) {
            (s == 0 ? cb->vubo : cb->fubo)[c->slot].dirty = true;
        }
    }
    if (cb->vstorage_dirty) {
        ApplyStorage(cb, p->vs, true);
        cb->vstorage_dirty = false;
    }
    if (cb->fstorage_dirty) {
        ApplyStorage(cb, p->fs, false);
        cb->fstorage_dirty = false;
    }
    if (cb->fsamp_dirty) {
        for (uint32_t k = 0; k < p->fs->ps->samplerVarCount; k++) {
            uint32_t loc = p->fs->ps->samplerVars[k].location;
            if (loc >= p->fs->num_samplers) {   /* a storage texture: ApplyStorage() set it */
                continue;
            }
            GX2DTexture *t = (GX2DTexture *)cb->fsamp[loc].texture;
            GX2DSampler *s = (GX2DSampler *)cb->fsamp[loc].sampler;
            if (t && s && t->surface.image) {
                GX2SetPixelTexture(&t->tex, loc);
                GX2SetPixelSampler(&s->s, loc);
            }
        }
        cb->fsamp_dirty = false;
    }
    if (cb->vsamp_dirty) {
        for (uint32_t k = 0; k < p->vs->vs->samplerVarCount; k++) {
            uint32_t loc = p->vs->vs->samplerVars[k].location;
            if (loc >= p->vs->num_samplers) {   /* a storage texture: ApplyStorage() set it */
                continue;
            }
            GX2DTexture *t = (GX2DTexture *)cb->vsamp[loc].texture;
            GX2DSampler *s = (GX2DSampler *)cb->vsamp[loc].sampler;
            if (t && s && t->surface.image) {
                GX2SetVertexTexture(&t->tex, loc);
                GX2SetVertexSampler(&s->s, loc);
            }
        }
        cb->vsamp_dirty = false;
    }
}

static void GX2D_DrawPrimitives(SDL_GPUCommandBuffer *commandBuffer, Uint32 nverts, Uint32 ninst, Uint32 first_vertex, Uint32 first_instance)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    if (!cb->pipeline || !GX2D_GpuUsable()) {
        return;
    }
    if (cb->first_instance != first_instance) {
        cb->first_instance = first_instance;
        cb->vb_dirty = true;
    }
    ApplyDrawState(cb);
    GX2DrawEx(cb->pipeline->prim, nverts, first_vertex, ninst);
}

static void GX2D_DrawIndexedPrimitives(SDL_GPUCommandBuffer *commandBuffer, Uint32 nidx, Uint32 ninst, Uint32 first_index,
                                       Sint32 vertex_offset, Uint32 first_instance)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    if (!cb->pipeline || !cb->ibuf || !GX2D_GpuUsable()) {
        return;
    }
    if (cb->first_instance != first_instance) {
        cb->first_instance = first_instance;
        cb->vb_dirty = true;
    }
    ApplyDrawState(cb);
    bool u32 = cb->isize == SDL_GPU_INDEXELEMENTSIZE_32BIT;
    const Uint8 *base = (const Uint8 *)cb->ibuf->data + cb->ioffset + (size_t)first_index * (u32 ? 4 : 2);
    GX2IndexType it = u32 ? GX2_INDEX_TYPE_U32 : GX2_INDEX_TYPE_U16;
    GX2DrawIndexedEx(cb->pipeline->prim, nidx, it, base, (uint32_t)vertex_offset, ninst);
}
