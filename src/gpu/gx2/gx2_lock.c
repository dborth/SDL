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

/* The entry points of the SDL_gpu -> GX2 driver that use the GPU or the state of the renderer, with the lock held (see
 * g_gx2d_lock). The driver calls its own functions, which do not take it. The ones that are not here only touch the command
 * buffer or the object they are given, which SDL_gpu leaves to one thread. Compiled inside gx2_driver.c (single translation
 * unit), after gx2_device.c. */

#define LOCKED(renderer, name, params, args)     \
    static void Locked_##name params             \
    {                                            \
        Enter(renderer);                         \
        GX2D_##name args;                        \
        Leave();                                 \
    }

#define LOCKED_RET(type, renderer, name, params, args) \
    static type Locked_##name params                   \
    {                                                  \
        Enter(renderer);                               \
        type ret = GX2D_##name args;                   \
        Leave();                                       \
        return ret;                                    \
    }

#define FROM_DEVICE ((GX2DRenderer *)d)
#define FROM_CB     (((GX2DCommandBuffer *)cb)->r)

LOCKED_RET(SDL_GPUComputePipeline *, FROM_DEVICE, CreateComputePipeline,
        (SDL_GPURenderer *d, const SDL_GPUComputePipelineCreateInfo *createinfo),
        (d, createinfo))
LOCKED_RET(SDL_GPUGraphicsPipeline *, FROM_DEVICE, CreateGraphicsPipeline,
        (SDL_GPURenderer *d, const SDL_GPUGraphicsPipelineCreateInfo *createinfo),
        (d, createinfo))
LOCKED_RET(SDL_GPUShader *, FROM_DEVICE, CreateShader,
        (SDL_GPURenderer *d, const SDL_GPUShaderCreateInfo *createinfo),
        (d, createinfo))
LOCKED_RET(SDL_GPUTexture *, FROM_DEVICE, CreateTexture,
        (SDL_GPURenderer *d, const SDL_GPUTextureCreateInfo *createinfo),
        (d, createinfo))
LOCKED(FROM_DEVICE, ReleaseTexture,
        (SDL_GPURenderer *d, SDL_GPUTexture *texture),
        (d, texture))
LOCKED(FROM_DEVICE, ReleaseSampler,
        (SDL_GPURenderer *d, SDL_GPUSampler *sampler),
        (d, sampler))
LOCKED(FROM_DEVICE, ReleaseBuffer,
        (SDL_GPURenderer *d, SDL_GPUBuffer *buffer),
        (d, buffer))
LOCKED(FROM_DEVICE, ReleaseTransferBuffer,
        (SDL_GPURenderer *d, SDL_GPUTransferBuffer *transferBuffer),
        (d, transferBuffer))
LOCKED(FROM_DEVICE, ReleaseShader,
        (SDL_GPURenderer *d, SDL_GPUShader *shader),
        (d, shader))
LOCKED(FROM_DEVICE, ReleaseComputePipeline,
        (SDL_GPURenderer *d, SDL_GPUComputePipeline *computePipeline),
        (d, computePipeline))
LOCKED(FROM_DEVICE, ReleaseGraphicsPipeline,
        (SDL_GPURenderer *d, SDL_GPUGraphicsPipeline *graphicsPipeline),
        (d, graphicsPipeline))
LOCKED(FROM_CB, BeginRenderPass,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUColorTargetInfo *colorTargetInfos, Uint32 numColorTargets,
        const SDL_GPUDepthStencilTargetInfo *depthStencilTargetInfo),
        (cb, colorTargetInfos, numColorTargets, depthStencilTargetInfo))
LOCKED(FROM_CB, BindGraphicsPipeline,
        (SDL_GPUCommandBuffer *cb, SDL_GPUGraphicsPipeline *graphicsPipeline),
        (cb, graphicsPipeline))
LOCKED(FROM_CB, SetViewport,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUViewport *viewport),
        (cb, viewport))
LOCKED(FROM_CB, SetScissor,
        (SDL_GPUCommandBuffer *cb, const SDL_Rect *scissor),
        (cb, scissor))
LOCKED(FROM_CB, SetBlendConstants,
        (SDL_GPUCommandBuffer *cb, SDL_FColor blendConstants),
        (cb, blendConstants))
LOCKED(FROM_CB, SetStencilReference,
        (SDL_GPUCommandBuffer *cb, Uint8 reference),
        (cb, reference))
LOCKED(FROM_CB, PushVertexUniformData,
        (SDL_GPUCommandBuffer *cb, Uint32 slotIndex, const void *data, Uint32 length),
        (cb, slotIndex, data, length))
LOCKED(FROM_CB, PushFragmentUniformData,
        (SDL_GPUCommandBuffer *cb, Uint32 slotIndex, const void *data, Uint32 length),
        (cb, slotIndex, data, length))
LOCKED(FROM_CB, DrawIndexedPrimitives,
        (SDL_GPUCommandBuffer *cb, Uint32 numIndices, Uint32 numInstances, Uint32 firstIndex, Sint32 vertexOffset,
        Uint32 firstInstance),
        (cb, numIndices, numInstances, firstIndex, vertexOffset, firstInstance))
LOCKED(FROM_CB, DrawPrimitives,
        (SDL_GPUCommandBuffer *cb, Uint32 numVertices, Uint32 numInstances, Uint32 firstVertex, Uint32 firstInstance),
        (cb, numVertices, numInstances, firstVertex, firstInstance))
LOCKED(FROM_CB, DrawPrimitivesIndirect,
        (SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *buffer, Uint32 offset, Uint32 drawCount),
        (cb, buffer, offset, drawCount))
LOCKED(FROM_CB, DrawIndexedPrimitivesIndirect,
        (SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *buffer, Uint32 offset, Uint32 drawCount),
        (cb, buffer, offset, drawCount))
LOCKED(FROM_CB, EndRenderPass,
        (SDL_GPUCommandBuffer *cb),
        (cb))
LOCKED(FROM_CB, PushComputeUniformData,
        (SDL_GPUCommandBuffer *cb, Uint32 slotIndex, const void *data, Uint32 length),
        (cb, slotIndex, data, length))
LOCKED(FROM_CB, DispatchCompute,
        (SDL_GPUCommandBuffer *cb, Uint32 groupcountX, Uint32 groupcountY, Uint32 groupcountZ),
        (cb, groupcountX, groupcountY, groupcountZ))
LOCKED(FROM_CB, DispatchComputeIndirect,
        (SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *buffer, Uint32 offset),
        (cb, buffer, offset))
LOCKED(FROM_CB, UploadToTexture,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUTextureTransferInfo *source, const SDL_GPUTextureRegion *destination,
        bool cycle),
        (cb, source, destination, cycle))
LOCKED(FROM_CB, UploadToBuffer,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUTransferBufferLocation *source, const SDL_GPUBufferRegion *destination,
        bool cycle),
        (cb, source, destination, cycle))
LOCKED(FROM_CB, DownloadFromTexture,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUTextureRegion *source, const SDL_GPUTextureTransferInfo *destination),
        (cb, source, destination))
LOCKED(FROM_CB, DownloadFromBuffer,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUBufferRegion *source, const SDL_GPUTransferBufferLocation *destination),
        (cb, source, destination))
LOCKED(FROM_CB, CopyTextureToTexture,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUTextureLocation *source, const SDL_GPUTextureLocation *destination, Uint32 w,
        Uint32 h, Uint32 d, bool cycle),
        (cb, source, destination, w, h, d, cycle))
LOCKED(FROM_CB, CopyBufferToBuffer,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUBufferLocation *source, const SDL_GPUBufferLocation *destination,
        Uint32 size, bool cycle),
        (cb, source, destination, size, cycle))
LOCKED(FROM_CB, GenerateMipmaps,
        (SDL_GPUCommandBuffer *cb, SDL_GPUTexture *texture),
        (cb, texture))
LOCKED(FROM_CB, Blit,
        (SDL_GPUCommandBuffer *cb, const SDL_GPUBlitInfo *info),
        (cb, info))
LOCKED_RET(bool, FROM_DEVICE, ClaimWindow,
        (SDL_GPURenderer *d, SDL_Window *window),
        (d, window))
LOCKED(FROM_DEVICE, ReleaseWindow,
        (SDL_GPURenderer *d, SDL_Window *window),
        (d, window))
LOCKED_RET(bool, FROM_DEVICE, SetSwapchainParameters,
        (SDL_GPURenderer *d, SDL_Window *window, SDL_GPUSwapchainComposition swapchainComposition,
        SDL_GPUPresentMode presentMode),
        (d, window, swapchainComposition, presentMode))
LOCKED_RET(SDL_GPUCommandBuffer *, FROM_DEVICE, AcquireCommandBuffer,
        (SDL_GPURenderer *d),
        (d))
LOCKED_RET(bool, FROM_CB, AcquireSwapchainTexture,
        (SDL_GPUCommandBuffer *cb, SDL_Window *window, SDL_GPUTexture **swapchainTexture, Uint32 *swapchainTextureWidth,
        Uint32 *swapchainTextureHeight),
        (cb, window, swapchainTexture, swapchainTextureWidth, swapchainTextureHeight))
LOCKED_RET(bool, FROM_CB, WaitAndAcquireSwapchainTexture,
        (SDL_GPUCommandBuffer *cb, SDL_Window *window, SDL_GPUTexture **swapchainTexture, Uint32 *swapchainTextureWidth,
        Uint32 *swapchainTextureHeight),
        (cb, window, swapchainTexture, swapchainTextureWidth, swapchainTextureHeight))
LOCKED_RET(bool, FROM_CB, Submit,
        (SDL_GPUCommandBuffer *cb),
        (cb))
LOCKED_RET(SDL_GPUFence *, FROM_CB, SubmitAndAcquireFence,
        (SDL_GPUCommandBuffer *cb),
        (cb))
LOCKED_RET(bool, FROM_DEVICE, Wait,
        (SDL_GPURenderer *d),
        (d))
LOCKED_RET(bool, FROM_DEVICE, WaitForFences,
        (SDL_GPURenderer *d, bool waitAll, SDL_GPUFence *const *fences, Uint32 numFences),
        (d, waitAll, fences, numFences))
LOCKED_RET(bool, FROM_DEVICE, QueryFence,
        (SDL_GPURenderer *d, SDL_GPUFence *fence),
        (d, fence))
LOCKED(FROM_DEVICE, ReleaseFence,
        (SDL_GPURenderer *d, SDL_GPUFence *fence),
        (d, fence))

static void AssignLocked(SDL_GPUDevice *result)
{
    ASSIGN_DRIVER_FUNC(CreateComputePipeline, Locked)
    ASSIGN_DRIVER_FUNC(CreateGraphicsPipeline, Locked)
    ASSIGN_DRIVER_FUNC(CreateShader, Locked)
    ASSIGN_DRIVER_FUNC(CreateTexture, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseTexture, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseSampler, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseBuffer, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseTransferBuffer, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseShader, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseComputePipeline, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseGraphicsPipeline, Locked)
    ASSIGN_DRIVER_FUNC(BeginRenderPass, Locked)
    ASSIGN_DRIVER_FUNC(BindGraphicsPipeline, Locked)
    ASSIGN_DRIVER_FUNC(SetViewport, Locked)
    ASSIGN_DRIVER_FUNC(SetScissor, Locked)
    ASSIGN_DRIVER_FUNC(SetBlendConstants, Locked)
    ASSIGN_DRIVER_FUNC(SetStencilReference, Locked)
    ASSIGN_DRIVER_FUNC(PushVertexUniformData, Locked)
    ASSIGN_DRIVER_FUNC(PushFragmentUniformData, Locked)
    ASSIGN_DRIVER_FUNC(DrawIndexedPrimitives, Locked)
    ASSIGN_DRIVER_FUNC(DrawPrimitives, Locked)
    ASSIGN_DRIVER_FUNC(DrawPrimitivesIndirect, Locked)
    ASSIGN_DRIVER_FUNC(DrawIndexedPrimitivesIndirect, Locked)
    ASSIGN_DRIVER_FUNC(EndRenderPass, Locked)
    ASSIGN_DRIVER_FUNC(PushComputeUniformData, Locked)
    ASSIGN_DRIVER_FUNC(DispatchCompute, Locked)
    ASSIGN_DRIVER_FUNC(DispatchComputeIndirect, Locked)
    ASSIGN_DRIVER_FUNC(UploadToTexture, Locked)
    ASSIGN_DRIVER_FUNC(UploadToBuffer, Locked)
    ASSIGN_DRIVER_FUNC(DownloadFromTexture, Locked)
    ASSIGN_DRIVER_FUNC(DownloadFromBuffer, Locked)
    ASSIGN_DRIVER_FUNC(CopyTextureToTexture, Locked)
    ASSIGN_DRIVER_FUNC(CopyBufferToBuffer, Locked)
    ASSIGN_DRIVER_FUNC(GenerateMipmaps, Locked)
    ASSIGN_DRIVER_FUNC(Blit, Locked)
    ASSIGN_DRIVER_FUNC(ClaimWindow, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseWindow, Locked)
    ASSIGN_DRIVER_FUNC(SetSwapchainParameters, Locked)
    ASSIGN_DRIVER_FUNC(AcquireCommandBuffer, Locked)
    ASSIGN_DRIVER_FUNC(AcquireSwapchainTexture, Locked)
    ASSIGN_DRIVER_FUNC(WaitAndAcquireSwapchainTexture, Locked)
    ASSIGN_DRIVER_FUNC(Submit, Locked)
    ASSIGN_DRIVER_FUNC(SubmitAndAcquireFence, Locked)
    ASSIGN_DRIVER_FUNC(Wait, Locked)
    ASSIGN_DRIVER_FUNC(WaitForFences, Locked)
    ASSIGN_DRIVER_FUNC(QueryFence, Locked)
    ASSIGN_DRIVER_FUNC(ReleaseFence, Locked)
}
