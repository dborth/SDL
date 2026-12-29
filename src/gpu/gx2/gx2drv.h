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

/* SDL_gpu driver for GX2 (Wii U). Defines the GX2Driver bootstrap.
 * Model: GX2 queues commands immediately, so an SDL_GPUCommandBuffer is a thin state context, not a recording. */
#ifndef GX2DRV_H
#define GX2DRV_H

#include "SDL_internal.h"
#include "gpu/SDL_sysgpu.h"
#include "video/SDL_sysvideo.h"
#include "video/wiiu/SDL_wiiuvideo.h"
#include "video/wiiu/SDL_wiiu_gfx_heap.h"
#include <coreinit/thread.h>

#include <coreinit/memdefaultheap.h>
#include <coreinit/cache.h>
#include <coreinit/core.h>
#include <coreinit/memorymap.h>
#include <coreinit/time.h>
#include <gx2/displaylist.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/sampler.h>
#include <gx2/shaders.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/texture.h>
#include <gx2/clear.h>
#include <gx2/context.h>
#include <gx2/display.h>
#include <gx2/swap.h>
#include <gx2/utils.h>
#include <gx2/enum.h>
#include <gx2r/buffer.h>
#include <gfd.h>
#include <malloc.h>

#define GX2D_MAX_STAGE_UBO   MAX_UNIFORM_BUFFERS_PER_STAGE
#define GX2D_MAX_SAMPLERS    MAX_TEXTURE_SAMPLERS_PER_STAGE
#define GX2D_UBO_REGIONS     3
#define GX2D_NULL_BUFFER_SIZE 256   /* bytes of zeros bound in place of a missing storage buffer */
#define GX2D_FETCH_32          13   /* fetch data formats of the buffer descriptors */
#define GX2D_FETCH_32_32_32_32 34
#define GX2D_FETCH_SLACK       16   /* bytes past a buffer that a wide fetch of its last words may touch */
#define GX2D_MAX_STORAGE     8   /* storage buffers or textures per stage; they share the 16-entry resource bank with the samplers */
#define GX2D_MAX_CMDBUFS     8
#define GX2D_MAX_WINDOWS     2
/* Limits of the background queue. Work beyond them is dropped with an error, as when there is no memory for it. */
#define GX2D_MAX_WORK        8192
#define GX2D_MAX_WORK_BYTES  (256u * 1024 * 1024)   /* contents of the uploads */

/* Explicit "not supported" message: never a hang. */
#define GX2D_UNSUPPORTED(what) SDL_SetError("SDL_gpu/GX2: not supported: %s", what)
#define GX2D_UNSUPPORTED_LOG(what)                                               \
    do {                                                                         \
        SDL_SetError("SDL_gpu/GX2: not supported: %s", what);                     \
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: not supported: %s", what); \
    } while (0)

/* Once the foreground is released (HOME menu) or ProcUI is shut down (the HOME menu is closing the app), the GPU is no longer ours:
 * GX2 calls that flush, wait for the GPU or invalidate caches may never return, and the application would not be able to leave.
 * The app can still reach the driver at that point (the last frame after SDL_EVENT_QUIT, SDL_WaitForGPUIdle, SDL_DestroyGPUDevice),
 * so the driver turns these calls into no-ops while the foreground is not held.
 * GX2 only takes commands from the core it was initialized on, so a call from another core is treated as one made without the
 * foreground: a core 2 thread, the only ones that run while the HOME menu is open, cannot know when the foreground is back.
 * So is a call from a thread that may run on any core, as those of SDL_CreateThread(), even if it is on that core now: the
 * system may move it to another one in the middle of a GX2 call, which then writes to the wrong core's pipe and crashes. */
static SDL_VideoData *g_gx2d_vdata;
static bool g_gx2d_foreground;     /* changes with the lock held */
static volatile bool g_gx2d_acquired;   /* the foreground is back, and the next call from GX2's core takes it (TakeForeground) */
static Uint32 g_gx2d_core;         /* the one that created the device */
static OSThread *g_gx2d_thread;    /* the same */

static SDL_INLINE bool GX2D_OnCore(void)
{
    OSThread *thread = OSGetCurrentThread();
    return thread == g_gx2d_thread ? OSGetCoreId() == g_gx2d_core : OSGetThreadAffinity(thread) == (1u << g_gx2d_core);
}

static SDL_INLINE bool GX2D_GpuUsable(void)
{
    return g_gx2d_vdata && g_gx2d_foreground && g_gx2d_vdata->has_foreground && GX2D_OnCore();
}

/* Held by every entry point that uses the GPU or the state of the renderer (gx2_lock.c), and to give up or take the foreground: it
 * does not change between the check of GX2D_GpuUsable() and what is done because of it. Recursive. */
static SDL_Mutex *g_gx2d_lock;

static SDL_INLINE void GX2D_DrawDone(void)
{
    if (GX2D_GpuUsable()) {
        GX2DrawDone();
    }
}

static SDL_INLINE void GX2D_Flush(void)
{
    if (GX2D_GpuUsable()) {
        GX2Flush();
    }
}

static SDL_INLINE void GX2D_WaitTimeStamp(OSTime ts)
{
    if (GX2D_GpuUsable()) {
        GX2WaitTimeStamp(ts);
    }
}

static uint32_t g_gx2d_skipped;   /* modes of the invalidates skipped without the foreground */

static SDL_INLINE void GX2D_Invalidate(GX2InvalidateMode mode, void *ptr, uint32_t size)
{
    if (GX2D_GpuUsable()) {
        GX2Invalidate(mode, ptr, size);
    } else {
        if (mode & GX2_INVALIDATE_MODE_CPU) {
            DCFlushRange(ptr, size);   /* the CPU half of the call: the data reaches memory now */
        }
        g_gx2d_skipped |= mode;
    }
}

/* Back in the foreground: the GPU caches that should have been invalidated meanwhile are invalidated entirely. */
static SDL_INLINE void GX2D_InvalidateSkipped(void)
{
    const uint32_t mode = g_gx2d_skipped & ~(uint32_t)GX2_INVALIDATE_MODE_CPU;
    if (mode && GX2D_GpuUsable()) {
        GX2Invalidate((GX2InvalidateMode)mode, NULL, 0xFFFFFFFFu);
        g_gx2d_skipped = 0;
    }
}

typedef struct GX2DRenderer GX2DRenderer;
typedef struct GX2DCommandBuffer GX2DCommandBuffer;

/* ---------- resources ---------- */

typedef struct GX2DBuffer
{
    void *data;               /* MEM2, aligned to 0x100 */
    Uint32 size;
    SDL_GPUBufferUsageFlags usage;
    Uint32 bound_epoch;       /* submit (epoch) that used it last: the CPU does not write it until that submit retires */
    Uint32 compute_read_epoch; /* submit that has a dispatch reading it: the CPU does not write it before that ran */
    bool gpu_written;         /* compute wrote it and the GPU may not have finished: the CPU waits before touching it */
    Uint32 queued;            /* entries of the background queue that use it */
    bool released;            /* released by the application while queued */
} GX2DBuffer;

typedef struct GX2DTransferBuffer
{
    void *data;               /* MEM2 */
    Uint32 size;
    SDL_GPUTransferBufferUsage usage;
    Uint32 queued;            /* entries of the background queue that use it */
    bool released;            /* released by the application while queued */
} GX2DTransferBuffer;

typedef struct GX2DTexture
{
    TextureCommonHeader common;   /* MUST be the first field */
    GX2DRenderer *r;
    GX2Surface surface;           /* always the first useful field of color/depth */
    GX2Texture tex;               /* view for sampling */
    GX2ColorBuffer color;         /* valid if usage & COLOR_TARGET */
    GX2DepthBuffer depth;         /* valid if usage & DEPTH_STENCIL_TARGET */
    bool is_color_rt, is_depth_rt;
    bool in_mem1;
    bool lost;                    /* MEM1 released because the foreground was lost */
    bool is_swapchain;            /* wraps the color buffer of an output: not freed */
    int bytes_swap;               /* 0, 2 or 4: per-component byteswap on upload/download */
    Uint32 layers;                /* layer_count (array/cube) or depth (3D) */
    Uint32 queued;                /* entries of the background queue that use it */
    bool released;                /* released by the application while queued */
    void *aa_buf;                 /* multisample color targets: the auxiliary buffer (MEM2), NULL otherwise */
    uint32_t aa_size;
    struct GX2DTexture *next_rt;  /* list of RTs in MEM1 (for the HOME listener) */
} GX2DTexture;

typedef struct GX2DSampler
{
    GX2Sampler s;
} GX2DSampler;

/* The hidden uniform block of a shader with constant arrays. */
typedef struct GX2DConstants
{
    void *data;                /* NULL: the shader has none */
    Uint32 slot, size;
} GX2DConstants;

typedef struct GX2DShader
{
    SDL_GPUShaderStage stage;
    GX2VertexShader *vs;
    GX2PixelShader *ps;
    void *program;
    Uint32 num_samplers, num_uniform_buffers;
    Uint32 num_storage_textures, num_storage_buffers;
    GX2DConstants constants;
    Uint32 refs;               /* 1 for the owner (SDL_GPUShader) + 1 per pipeline that uses it */
} GX2DShader;

typedef struct GX2DPipeline
{
    GraphicsPipelineCommonHeader common;   /* MUST be the first field */
    GX2DShader *vs, *fs;
    GX2FetchShader fetch;
    void *fetch_mem;
    Uint32 vb_pitch[MAX_VERTEX_BUFFERS];
    bool vb_instance[MAX_VERTEX_BUFFERS];
    Uint32 num_vb;
    GX2PrimitiveMode prim;
    SDL_GPURasterizerState rast;
    SDL_GPUDepthStencilState ds;
    SDL_GPUColorTargetBlendState blend[MAX_COLOR_TARGET_BINDINGS];
    Uint32 num_color_targets;
    bool has_depth;
    bool flip_winding;
    bool alpha_to_coverage;
    float point_size;
} GX2DPipeline;

typedef struct GX2DFence
{
    OSTime ts;
    int refcount;
    Uint32 download_from, download_seq;   /* the queued downloads it covers: (from, seq] */
    bool download_failed;                 /* one of them could not be run */
    struct GX2DFence *prev, *next;        /* all the fences of the renderer */
} GX2DFence;

/* ---------- work issued without the foreground ---------- */

/* Texture work cannot be recorded in the background, or from another core: it is kept here, in order, and recorded when the
 * foreground is back, or by the next call from GX2's core. */
typedef enum GX2DWorkType
{
    GX2D_WORK_UPLOAD,
    GX2D_WORK_COPY,
    GX2D_WORK_DOWNLOAD,
    GX2D_WORK_MIPMAPS,
    GX2D_WORK_UPLOAD_BUFFER,     /* the buffer work is only queued when GX2D_QueueBuffers() says so */
    GX2D_WORK_COPY_BUFFER,
    GX2D_WORK_DOWNLOAD_BUFFER
} GX2DWorkType;

typedef struct GX2DWork
{
    GX2DWorkType type;
    GX2DTexture *tex;          /* upload destination, copy source, download source or mipmapped texture */
    GX2DTexture *tex2;         /* copy destination */
    GX2DTransferBuffer *tb;    /* download destination */
    Uint32 download_seq;       /* download: its place in the sequence */
    void *data;                /* upload: the contents, tightly packed, copied when the call was made */
    Uint32 size;               /* bytes of data */
    GX2DTransferBuffer *src_tb;    /* upload from the destination of a queued download: read when the entry runs instead */
    GX2DBuffer *buf, *buf2;    /* upload destination, copy source or download source; copy destination */
    union
    {
        /* bytes per row and rows per slice of the source; `offset` is into src_tb */
        struct { SDL_GPUTextureRegion dst; Uint32 row, rows, offset; } upload;
        struct { SDL_GPUBufferRegion dst; Uint32 offset; } upload_buffer;
        struct { SDL_GPUBufferLocation src, dst; Uint32 size; } copy_buffer;
        struct { SDL_GPUBufferRegion src; SDL_GPUTransferBufferLocation dst; } download_buffer;
        struct { SDL_GPUTextureLocation src, dst; Uint32 w, h, d; } copy;
        struct { SDL_GPUTextureRegion src; SDL_GPUTextureTransferInfo dst; } download;
    } u;
} GX2DWork;

/* ---------- command buffer ---------- */

typedef struct GX2DUniformSlot
{
    void *ptr;       /* inside the ring, already byteswapped */
    Uint32 size;
    bool dirty;
} GX2DUniformSlot;

typedef struct GX2DDownload
{
    GX2Surface *staging;       /* linear surface the GPU copied to */
    void *staging_img;
    GX2DTransferBuffer *tb;
    Uint32 tb_offset, w, h, bpp, rows_per_layer, row_pixels, bytes_swap;
    Uint32 ox, oy;             /* origin of the crop inside the linear surface (pixels or blocks) */
    bool is_buffer;
    const void *src_buf;
    Uint32 size;
} GX2DDownload;

struct GX2DCommandBuffer
{
    CommandBufferCommonHeader common;   /* MUST be the first field */
    GX2DRenderer *r;
    bool used;
    GX2DPipeline *pipeline;
    GX2DBuffer *vbuf[MAX_VERTEX_BUFFERS];
    Uint32 voffset[MAX_VERTEX_BUFFERS];
    bool vb_dirty;
    Uint32 first_instance;   /* emulated base instance: per-instance buffers are offset */
    GX2DBuffer *ibuf;
    Uint32 ioffset;
    SDL_GPUIndexElementSize isize;
    SDL_GPUTextureSamplerBinding vsamp[GX2D_MAX_SAMPLERS], fsamp[GX2D_MAX_SAMPLERS];
    bool vsamp_dirty, fsamp_dirty;
    GX2DBuffer *vsbuf[GX2D_MAX_STORAGE], *fsbuf[GX2D_MAX_STORAGE];     /* read-only storage buffers, by SDL slot */
    GX2DTexture *vstex[GX2D_MAX_STORAGE], *fstex[GX2D_MAX_STORAGE];    /* read-only storage textures, by SDL slot */
    bool vstorage_dirty, fstorage_dirty;
    GX2DUniformSlot vubo[GX2D_MAX_STAGE_UBO], fubo[GX2D_MAX_STAGE_UBO], cubo[GX2D_MAX_STAGE_UBO];
    /* compute pass */
    struct GX2DComputePipeline *cpipeline;
    SDL_GPUTextureSamplerBinding csamp[GX2D_MAX_SAMPLERS];
    GX2DTexture *cstex[GX2D_MAX_STORAGE];
    GX2DBuffer *csbuf[GX2D_MAX_STORAGE], *crw[GX2D_MAX_STORAGE];   /* read-only and read-write storage buffers, by SDL slot */
    bool crw_discard[GX2D_MAX_STORAGE];                             /* bound with cycle: the old contents are not needed */
    struct { GX2DTexture *tex; Uint32 mip, layer; bool discard; } crwtex[GX2D_MAX_STORAGE];   /* write-only storage textures */
    Uint32 rt_w, rt_h;
    bool pass_dropped;         /* the render pass began without the foreground: nothing is drawn until it ends */
    Uint32 download_from, download_seq;   /* downloads this command buffer put in the background queue: (from, seq] */
    bool download_failed;      /* one of them could not be run: its fence will say so */
    float viewport[6];         /* last GX2SetViewport of the pass (x, y, w, h, near, far), already flipped */
    Uint32 scissor[4];         /* last GX2SetScissor of the pass (x, y, w, h) */
    /* targets of the open render pass, to bind them again if the foreground changes inside it */
    GX2DTexture *pass_color[MAX_COLOR_TARGET_BINDINGS], *pass_depth;
    GX2DTexture *pass_resolve[MAX_COLOR_TARGET_BINDINGS];   /* resolved into at the end of the pass, or NULL */
    Uint32 pass_resolve_mip[MAX_COLOR_TARGET_BINDINGS], pass_resolve_layer[MAX_COLOR_TARGET_BINDINGS];
    GX2ColorBuffer pass_cbuf[MAX_COLOR_TARGET_BINDINGS];
    GX2DepthBuffer pass_dbuf;
    Uint32 pass_num_colors;
    Uint32 present_mask;               /* windows whose swapchain was acquired in this cb */
    SDL_GPUTexture *swap_tex[GX2D_MAX_WINDOWS];
    float blend_const[4];
    Uint8 stencil_ref;
    Uint32 num_downloads;
    GX2DDownload *downloads;
    Uint32 download_cap;
    GX2DTexture *used_tex[32];
    Uint32 num_used_tex;
};

/* ---------- window / swapchain ---------- */

typedef struct GX2DWindow
{
    SDL_Window *window;
    int output;                 /* WIIU_OUTPUT_TV / WIIU_OUTPUT_DRC */
    bool mirror_to_drc;         /* target "both": the TV is copied, scaled, to the GamePad */
    GX2DTexture *swap;          /* wraps outputs[output].color_buffer */
    SDL_GPUPresentMode present_mode;
    bool presented;
} GX2DWindow;

/* Released by a thread that cannot flush what GX2's core has recorded, which may use the resource: the next call from GX2's
 * core flushes and gives it a time stamp. */
#define GX2D_TS_UNKNOWN ((OSTime)SDL_MAX_SINT64)

typedef struct GX2DDeferred
{
    void (*fn)(GX2DRenderer *, void *);
    void *arg;
    OSTime ts;
} GX2DDeferred;

struct GX2DRenderer
{
    SDL_VideoDevice *vdev;
    SDL_VideoData *vdata;
    SDL_PropertiesID props;
    GX2DWindow windows[GX2D_MAX_WINDOWS];
    Uint32 num_windows;
    GX2DCommandBuffer cmdbufs[GX2D_MAX_CMDBUFS];
    GX2ContextState *ctx;       /* context state of the renderer: every pass runs in it, the video driver never touches it */
    GX2DCommandBuffer *pass_cb; /* command buffer with an open render pass, or NULL */

    /* uniform ring (3 regions, one per frame in flight) */
    void *ubo_ring;
    Uint32 ubo_region, ubo_off;
    int ubo_mode;   /* 0 = GX2Invalidate per push (for Cemu), 1 = per region, 2 = per region + DCZeroRange (default). Hint SDL_GPU_GX2_UBO_INVALIDATE = perpush|region|region_dcz */
    bool flip_viewport;   /* hint SDL_GPU_GX2_FLIP_VIEWPORT (default 1): mirror the viewport so SDL_gpu's NDC +Y is up; 0 = the older layout (+Y down) */
    bool ubo_perpush_inval;   /* hint SDL_GPU_GX2_UBO_INVALIDATE: "region" = invalidate once per region; other/absent = GX2Invalidate on every push */
    OSTime ubo_ts[GX2D_UBO_REGIONS];

    GX2DDeferred *deferred;
    Uint32 num_deferred, deferred_cap;
    bool deferred_unstamped;       /* some have GX2D_TS_UNKNOWN */
    GX2DWork *work;                /* queued in the background, see GX2DWork */
    Uint32 num_work, work_cap, work_bytes;
    bool replaying;                /* the queue is running: nothing is queued */
    bool work_full;                /* the limit has been logged since the queue last ran */
    GX2DCommandBuffer replay_cb;   /* records the queued work */
    Uint32 download_seq;           /* downloads queued so far */
    Uint32 download_done;          /* ... and how many of them have run */
    Uint32 download_submitted;     /* last one in a submitted command buffer: what a new fence covers */
    Uint32 download_failed;        /* first one of those still to run that is already known to have failed, if after download_done */
    GX2DFence *fences;             /* the ones not released: each remembers the failures it covers */
    bool download_unreported;      /* a failure SDL_WaitForGPUIdle has not returned yet */
    GX2DTexture *mem1_list;
    bool mem1_gone;               /* between the release of the foreground and its return: nothing new goes to MEM1 */
    Uint32 submit_epoch;
    OSTime epoch_ts[256];
    bool listener_added;
    Uint32 frames_in_flight;
    Uint32 ubo_region_size;     /* bytes per uniform ring region (hint SDL_GPU_GX2_UBO_RING_KB) */
    int mem1_policy;            /* 0 auto, 1 force MEM1, 2 force MEM2 (hint SDL_GPU_GX2_RT_MEMORY) */
    float point_size;
    GX2Sampler storage_sampler;   /* point + clamp: storage textures are read with texelFetch, but a fetch still needs a sampler */
    void *null_buffer;            /* zeros: stands in for a declared storage buffer that has nothing valid bound */
    GX2Texture null_texture;      /* 1x1 zeros: the same for storage textures */
    bool warned_unbound_storage;
    void *export_region;          /* what compute shaders write, before it is copied to the buffers (grows on demand) */
    Uint32 export_size;
    SDL_GPUShader *blit_vs[4], *blit_fs[4];   /* internal Blit/GenerateMipmaps shaders per source type: 2D, array, 3D, cube (created lazily) */
    SDL_GPUGraphicsPipeline *blit_pipe[4];
};

/* gx2_device.c */
void GX2D_Defer(GX2DRenderer *r, void (*fn)(GX2DRenderer *, void *), void *arg);
void GX2D_CollectDeferred(GX2DRenderer *r);
void *GX2D_Alloc(Uint32 size, Uint32 align);
bool GX2D_EnsureNullResources(GX2DRenderer *r);
void GX2D_Free(void *p);
void GX2D_RingReset(GX2DRenderer *r);
void GX2D_WaitEpoch(GX2DRenderer *r, Uint32 epoch);
void GX2D_RingInvalidateRegion(GX2DRenderer *r);
void *GX2D_RingAlloc(GX2DRenderer *r, Uint32 size);

/* gx2_resource.c */
void GX2D_QueueDownload(GX2DCommandBuffer *cb, const GX2DDownload *d);
void GX2D_QueueWork(GX2DCommandBuffer *cb, const GX2DWork *w);   /* gx2_queue.c */
bool GX2D_AllocWorkData(GX2DRenderer *r, GX2DWork *w, Uint32 size);   /* gx2_queue.c */

/* The CPU does the buffer work, so without the foreground it can be done at once, unless a download is still to run: work that
 * may read what it brings, or be overwritten by it, has to run after it. From another core it is always queued: the GPU may be
 * using the buffer, and only GX2's core can wait for it. */
bool GX2D_QueueBuffers(const GX2DRenderer *r);   /* gx2_queue.c */

/* Texture work has to be queued: the GPU cannot be used from here, or another thread has a render pass open, whose state the
 * copy would change. */
bool GX2D_MustQueue(const GX2DCommandBuffer *cb);   /* gx2_queue.c */
void GX2D_TextureTouched(GX2DCommandBuffer *cb, GX2DTexture *t);
bool GX2D_IsBGRA(SDL_GPUTextureFormat format);
void GX2D_InitColorBuffer(GX2ColorBuffer *cbuf, SDL_GPUTextureFormat format);
bool GX2D_FormatInfo(SDL_GPUTextureFormat f, GX2SurfaceFormat *out, bool *is_depth, Uint32 *bpp_or_blockbytes,
                     bool *compressed, int *bytes_swap, uint32_t *comp, bool *srgb);
void GX2D_Mem1Lost(GX2DRenderer *r, bool acquired);
void GX2D_RestorePass(GX2DRenderer *r);
GX2DTexture *GX2D_WrapSwapchain(GX2DRenderer *r, WIIU_Output *out);

#endif
