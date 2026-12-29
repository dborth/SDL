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

/* Device, windows/swapchain, command buffers, fences and support queries of the SDL_gpu -> GX2 driver.
 * Compiled inside gx2_driver.c (single translation unit, goes last: it uses the static functions of the others). */

/* ---------- memory / deferred frees ---------- */

/* Optional external allocator (e.g. when SDL runs inside a module: use the application's default heap instead of the small module heap). NULL by default. */
void *(*gx2d_ext_alloc)(uint32_t size, int32_t align) = NULL;
void (*gx2d_ext_free)(void *p) = NULL;

void *GX2D_Alloc(Uint32 size, Uint32 align)
{
    int32_t al = (int32_t)(align < 0x40 ? 0x40 : align);
    void *p = gx2d_ext_alloc ? gx2d_ext_alloc(size ? size : 1, al) : MEMAllocFromDefaultHeapEx(size ? size : 1, al);
    if (p) {
        SDL_memset(p, 0, size);
        DCFlushRange(p, size);   /* dirty cache lines would overwrite what the GPU writes */
    }
    return p;
}

void GX2D_Free(void *p)
{
    if (p) {
        if (gx2d_ext_free) {
            gx2d_ext_free(p);
        } else {
            MEMFreeToDefaultHeap(p);
        }
    }
}

void GX2D_Defer(GX2DRenderer *r, void (*fn)(GX2DRenderer *, void *), void *arg)
{
    if (r->num_deferred == r->deferred_cap) {
        Uint32 cap = r->deferred_cap ? r->deferred_cap * 2 : 64;
        GX2DDeferred *n = (GX2DDeferred *)SDL_realloc(r->deferred, cap * sizeof(*n));
        if (!n) {
            if (g_gx2d_foreground && !GX2D_GpuUsable()) {
                return;   /* no memory for the list and no way to wait for the GPU, which may be using it: it is lost */
            }
            /* no memory for the list: free now, waiting for the GPU */
            GX2D_DrawDone();
            fn(r, arg);
            return;
        }
        r->deferred = n;
        r->deferred_cap = cap;
    }
    GX2D_Flush();
    r->deferred[r->num_deferred].fn = fn;
    r->deferred[r->num_deferred].arg = arg;
    if (g_gx2d_foreground && !GX2D_GpuUsable()) {
        r->deferred[r->num_deferred].ts = GX2D_TS_UNKNOWN;
        r->deferred_unstamped = true;
    } else {
        r->deferred[r->num_deferred].ts = GX2GetLastSubmittedTimeStamp();
    }
    r->num_deferred++;
}

/* On GX2's core: everything recorded so far is submitted, so what other threads released can be freed after it. */
static void StampDeferred(GX2DRenderer *r)
{
    if (!r->deferred_unstamped) {
        return;
    }
    GX2D_Flush();
    const OSTime ts = GX2GetLastSubmittedTimeStamp();
    for (Uint32 i = 0; i < r->num_deferred; i++) {
        if (r->deferred[i].ts == GX2D_TS_UNKNOWN) {
            r->deferred[i].ts = ts;
        }
    }
    r->deferred_unstamped = false;
}

void GX2D_CollectDeferred(GX2DRenderer *r)
{
    OSTime retired = GX2GetRetiredTimeStamp();
    Uint32 j = 0;
    for (Uint32 i = 0; i < r->num_deferred; i++) {
        if (r->deferred[i].ts <= retired) {
            r->deferred[i].fn(r, r->deferred[i].arg);
        } else {
            r->deferred[j++] = r->deferred[i];
        }
    }
    r->num_deferred = j;
}

void GX2D_WaitEpoch(GX2DRenderer *r, Uint32 epoch)
{
    if (epoch && epoch <= r->submit_epoch && r->submit_epoch - epoch < 256) {
        OSTime ts = r->epoch_ts[epoch & 255];
        if (ts > GX2GetRetiredTimeStamp()) {
            GX2D_WaitTimeStamp(ts);
        }
    }
}

/* ---------- uniform ring ---------- */

/* The GPU uniform cache can only hold stale lines from earlier uses of the region: it is invalidated entirely
   when the region starts being used (later pushes write new addresses, never repeated within the frame). */
void GX2D_RingInvalidateRegion(GX2DRenderer *r)
{
    if (r->ubo_perpush_inval) {
        return;   /* per-push mode: every push already invalidates its range */
    }
    GX2D_Invalidate(GX2_INVALIDATE_MODE_UNIFORM_BLOCK, (Uint8 *)r->ubo_ring + (size_t)r->ubo_region * r->ubo_region_size,
                  r->ubo_region_size);
}

/* Size of each of the GX2D_UBO_REGIONS uniform regions: hint SDL_GPU_GX2_UBO_RING_KB (default 8192 = 8 MiB per region). */
static Uint32 GX2D_UboRegionSize(void)
{
    const char *h = SDL_GetHint("SDL_GPU_GX2_UBO_RING_KB");
    long v = h ? SDL_strtol(h, NULL, 10) : 0;
    if (v < 64 || v > 32768) {
        v = 8192;
    }
    return (Uint32)v * 1024u;
}

void *GX2D_RingAlloc(GX2DRenderer *r, Uint32 size)
{
    size = (size + 0xFF) & ~0xFFu;
    if (size > r->ubo_region_size) {
        SDL_SetError("SDL_gpu/GX2: uniform of %u bytes exceeds the ring buffer", (unsigned)size);
        return NULL;
    }
    if (r->ubo_off + size > r->ubo_region_size) {
        if (g_gx2d_foreground && !GX2D_GpuUsable()) {
            SDL_SetError("SDL_gpu/GX2: the uniform ring buffer is full, and only GX2's core can wait for the GPU");
            return NULL;
        }
        /* region exhausted within a frame: wait for the GPU and reuse it (correct, though it stalls) */
        GX2D_DrawDone();
        r->ubo_off = 0;
        GX2D_RingInvalidateRegion(r);
    }
    void *p = (Uint8 *)r->ubo_ring + (size_t)r->ubo_region * r->ubo_region_size + r->ubo_off;
    r->ubo_off += size;
    return p;
}

void GX2D_RingReset(GX2DRenderer *r)
{
    /* end of frame: the region is tied to the last submit and the next one is used */
    GX2D_Flush();
    r->ubo_ts[r->ubo_region] = GX2GetLastSubmittedTimeStamp();
    r->ubo_region = (r->ubo_region + 1) % GX2D_UBO_REGIONS;
    r->ubo_off = 0;
    if (r->ubo_ts[r->ubo_region] > GX2GetRetiredTimeStamp()) {
        GX2D_WaitTimeStamp(r->ubo_ts[r->ubo_region]);
    }
    GX2D_RingInvalidateRegion(r);
}

/* ---------- stand-ins for unbound storage resources ---------- */

static void FreeNullResources(GX2DRenderer *r)
{
    GX2D_Free(r->null_buffer);
    GX2D_Free(r->null_texture.surface.image);
}

/* A descriptor that is not rewritten keeps pointing at whatever was bound before, possibly freed memory: these
 * zero-filled resources are written instead. They are created with the first shader that declares storage. */
bool GX2D_EnsureNullResources(GX2DRenderer *r)
{
    if (r->null_buffer && r->null_texture.surface.image) {
        return true;
    }
    r->null_buffer = GX2D_Alloc(GX2D_NULL_BUFFER_SIZE, GX2_UNIFORM_BLOCK_ALIGNMENT);
    GX2Texture *t = &r->null_texture;
    t->surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    t->surface.width = t->surface.height = t->surface.depth = t->surface.mipLevels = 1;
    t->surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    t->surface.use = GX2_SURFACE_USE_TEXTURE;
    t->surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
    GX2CalcSurfaceSizeAndAlignment(&t->surface);
    t->surface.image = GX2D_Alloc(t->surface.imageSize, t->surface.alignment);
    if (!r->null_buffer || !t->surface.image) {
        FreeNullResources(r);
        r->null_buffer = NULL;
        t->surface.image = NULL;
        return false;
    }
    SDL_memset(r->null_buffer, 0, GX2D_NULL_BUFFER_SIZE);
    SDL_memset(t->surface.image, 0, t->surface.imageSize);
    DCFlushRange(r->null_buffer, GX2D_NULL_BUFFER_SIZE);
    DCFlushRange(t->surface.image, t->surface.imageSize);
    GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, r->null_buffer, GX2D_NULL_BUFFER_SIZE);
    GX2D_Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, t->surface.image, t->surface.imageSize);
    t->viewNumMips = 1;
    t->viewNumSlices = 1;
    t->compMap = 0x00010203;   /* RGBA */
    GX2InitTextureRegs(t);
    return true;
}

/* True while a download it covers has not run. */
static bool FencePending(const GX2DRenderer *r, const GX2DFence *f)
{
    return (Sint32)(f->download_seq - r->download_done) > 0;
}

/* ---------- device ---------- */

/* With the lock held, on GX2's core: the foreground came back. */
static void TakeForeground(GX2DRenderer *r)
{
    g_gx2d_acquired = false;
    g_gx2d_foreground = true;
    GX2D_InvalidateSkipped();   /* before anything else runs on the GPU */
    GX2D_Mem1Lost(r, true);
    ReplayWork(r);
    GX2D_RestorePass(r);
}

static void GX2D_ForegroundListener(bool acquired, void *userdata)
{
    GX2DRenderer *r = (GX2DRenderer *)userdata;
    if (acquired) {
        /* The lock cannot be waited for here: core 2 may not run until ProcUI's callbacks return, and if one of its threads
         * was stopped with the lock held the console would be stuck for many seconds. Nothing needs the GPU before the next call. */
        g_gx2d_acquired = true;
        return;
    }
    SDL_LockMutex(g_gx2d_lock);   /* until the state is consistent again: no other thread sees it halfway */
    if (g_gx2d_acquired) {
        g_gx2d_acquired = false;   /* no call took the foreground: there is nothing to give up */
        SDL_UnlockMutex(g_gx2d_lock);
        return;
    }
    /* what other cores queued runs before the buffer work of the background, which is not always queued */
    GX2D_InvalidateSkipped();
    ReplayWork(r);
    StampDeferred(r);
    /* what was released is freed now: freed after HOME, its MEM1 would go to the new heap */
    GX2D_DrawDone();
    GX2D_CollectDeferred(r);
    GX2D_Mem1Lost(r, false);
    g_gx2d_foreground = false;   /* from here on nothing reaches the GPU: the video driver is about to give it up */
    SDL_UnlockMutex(g_gx2d_lock);
}

static bool GX2D_PrepareDriver(SDL_VideoDevice *_this, SDL_PropertiesID props)
{
    (void)props;
    return _this && _this->name && SDL_strcmp(_this->name, "wiiu") == 0;
}

static void GX2D_DestroyDevice(SDL_GPUDevice *device)
{
    GX2DRenderer *r = (GX2DRenderer *)device->driverData;
    if (g_gx2d_acquired && GX2D_OnCore() && r->vdata->has_foreground) {
        TakeForeground(r);
    }
    GX2D_DrawDone();
    for (Uint32 i = 0; i < r->num_work; i++) {
        FinishWork(r, &r->work[i]);   /* never ran: the foreground did not come back */
    }
    r->num_work = 0;
    BlitShutdown(r);
    GX2D_CollectDeferred(r);
    for (Uint32 i = 0; i < r->num_deferred; i++) {
        r->deferred[i].fn(r, r->deferred[i].arg);
    }
    r->num_deferred = 0;
    if (r->listener_added) {
        WIIU_RemoveForegroundListener(GX2D_ForegroundListener, r);
    }
    for (Uint32 i = 0; i < r->num_windows; i++) {
        SDL_free(r->windows[i].swap);
    }
    GX2D_Free(r->ubo_ring);
    GX2D_Free(r->export_region);
    FreeNullResources(r);
    /* leave our context state before freeing it: the GPU shadows into whichever is current */
    if (GX2D_GpuUsable() && r->vdata->outputs[WIIU_OUTPUT_TV].context) {   /* not while exiting: GX2 never returns */
        GX2SetContextState(r->vdata->outputs[WIIU_OUTPUT_TV].context);
        GX2D_DrawDone();
    }
    free(r->ctx);
    SDL_free(r->deferred);
    SDL_free(r->work);
    SDL_free(r->replay_cb.downloads);
    for (int i = 0; i < GX2D_MAX_CMDBUFS; i++) {
        SDL_free(r->cmdbufs[i].downloads);
    }
    SDL_DestroyProperties(r->props);
    SDL_DestroyMutex(g_gx2d_lock);
    g_gx2d_lock = NULL;
    g_gx2d_foreground = false;
    g_gx2d_acquired = false;
    g_gx2d_vdata = NULL;
    g_gx2d_skipped = 0;
    SDL_free(r);
    SDL_free(device);
}

static SDL_PropertiesID GX2D_GetDeviceProperties(SDL_GPUDevice *device)
{
    return ((GX2DRenderer *)device->driverData)->props;
}


/* ---------- windows / swapchain ---------- */

static GX2DWindow *GX2D_FindWindow(GX2DRenderer *r, SDL_Window *w, Uint32 *index)
{
    for (Uint32 i = 0; i < r->num_windows; i++) {
        if (r->windows[i].window == w) {
            if (index) {
                *index = i;
            }
            return &r->windows[i];
        }
    }
    return NULL;
}

static bool GX2D_SupportsSwapchainComposition(SDL_GPURenderer *d, SDL_Window *w, SDL_GPUSwapchainComposition c)
{
    (void)d;
    (void)w;
    return c == SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
}

static bool GX2D_SupportsPresentMode(SDL_GPURenderer *d, SDL_Window *w, SDL_GPUPresentMode m)
{
    (void)d;
    (void)w;
    return m == SDL_GPU_PRESENTMODE_VSYNC || m == SDL_GPU_PRESENTMODE_IMMEDIATE;
}

static bool GX2D_ClaimWindow(SDL_GPURenderer *driverData, SDL_Window *window)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    if (GX2D_FindWindow(r, window, NULL)) {
        return SDL_SetError("SDL_gpu/GX2: the window is already claimed");
    }
    if (r->num_windows >= GX2D_MAX_WINDOWS) {
        return SDL_SetError("SDL_gpu/GX2: at most %d windows (TV and GamePad)", GX2D_MAX_WINDOWS);
    }
    SDL_WindowData *wd = (SDL_WindowData *)window->internal;
    if (!wd) {
        return SDL_SetError("SDL_gpu/GX2: the window has no Wii U data");
    }
    GX2DWindow *w = &r->windows[r->num_windows];
    SDL_zerop(w);
    w->window = window;
    if (wd->target & WIIU_TARGET_TV) {
        w->output = WIIU_OUTPUT_TV;
        w->mirror_to_drc = (wd->target & WIIU_TARGET_DRC) != 0;
    } else {
        w->output = WIIU_OUTPUT_DRC;
    }
    for (Uint32 i = 0; i < r->num_windows; i++) {
        if (r->windows[i].output == w->output) {
            /* the requested screen already has a window: if the other one is free it is used (so a second "normal" SDL_CreateWindow
               ends up on the GamePad instead of failing) */
            int other = w->output == WIIU_OUTPUT_TV ? WIIU_OUTPUT_DRC : WIIU_OUTPUT_TV;
            bool other_free = true;
            for (Uint32 k = 0; k < r->num_windows; k++) {
                other_free = other_free && r->windows[k].output != other;
            }
            if (!other_free) {
                return SDL_SetError("SDL_gpu/GX2: windows are already claimed on both screens");
            }
            SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: %s screen is busy; the window is assigned to %s", w->output == WIIU_OUTPUT_TV ? "TV" : "GamePad", other == WIIU_OUTPUT_TV ? "TV" : "GamePad");
            w->output = other;
            w->mirror_to_drc = false;
            break;
        }
    }
    w->swap = GX2D_WrapSwapchain(r, &r->vdata->outputs[w->output]);
    if (!w->swap) {
        return false;
    }
    w->present_mode = SDL_GPU_PRESENTMODE_VSYNC;
    WIIU_SetSwapInterval(r->vdata, 1);
    r->num_windows++;
    return true;
}

static void GX2D_ReleaseWindow(SDL_GPURenderer *driverData, SDL_Window *window)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    Uint32 i;
    if (!GX2D_FindWindow(r, window, &i)) {
        return;
    }
    GX2D_DrawDone();
    SDL_free(r->windows[i].swap);
    for (Uint32 k = i; k + 1 < r->num_windows; k++) {
        r->windows[k] = r->windows[k + 1];
    }
    r->num_windows--;
}

static bool GX2D_SetSwapchainParameters(SDL_GPURenderer *driverData, SDL_Window *window,
                                        SDL_GPUSwapchainComposition c, SDL_GPUPresentMode m)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    GX2DWindow *w = GX2D_FindWindow(r, window, NULL);
    if (!w) {
        return SDL_SetError("SDL_gpu/GX2: window not claimed");
    }
    if (!GX2D_SupportsSwapchainComposition(driverData, window, c)) {
        return SDL_SetError("SDL_gpu/GX2: only SDR composition is supported");
    }
    if (!GX2D_SupportsPresentMode(driverData, window, m)) {
        return SDL_SetError("SDL_gpu/GX2: present mode not supported (only VSYNC and IMMEDIATE)");
    }
    w->present_mode = m;
    return WIIU_SetSwapInterval(r->vdata, m == SDL_GPU_PRESENTMODE_IMMEDIATE ? 0 : 1);
}

static bool GX2D_SetAllowedFramesInFlight(SDL_GPURenderer *driverData, Uint32 n)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    if (n < 1 || n > MAX_FRAMES_IN_FLIGHT) {
        return SDL_SetError("SDL_gpu/GX2: frames in flight out of range (1..%d)", MAX_FRAMES_IN_FLIGHT);
    }
    r->frames_in_flight = n;
    return true;
}

static SDL_GPUTextureFormat GX2D_GetSwapchainTextureFormat(SDL_GPURenderer *driverData, SDL_Window *window)
{
    (void)driverData;
    (void)window;
    return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
}

/* ---------- command buffers ---------- */

static SDL_GPUCommandBuffer *GX2D_AcquireCommandBuffer(SDL_GPURenderer *driverData)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    GX2D_CollectDeferred(r);
    {
        const char *m = SDL_GetHint("SDL_GPU_GX2_UBO_INVALIDATE");
        /* default: region_dcz (validated on hardware, 0.74 us/draw). "perpush" = GX2Invalidate per push (needed on Cemu). */
        bool perpush = m && SDL_strcmp(m, "perpush") == 0;
        if (r->ubo_perpush_inval && !perpush) {
            GX2D_RingInvalidateRegion(r);   /* back to per-region mode: invalidate what was already used */
        }
        r->ubo_perpush_inval = perpush;
        r->flip_viewport = SDL_GetHintBoolean("SDL_GPU_GX2_FLIP_VIEWPORT", true);
        r->ubo_mode = perpush ? 0 : (m && SDL_strcmp(m, "region") == 0 ? 1 : 2);
    }
    for (int i = 0; i < GX2D_MAX_CMDBUFS; i++) {
        GX2DCommandBuffer *cb = &r->cmdbufs[i];
        if (!cb->used) {
            GX2DDownload *dl = cb->downloads;
            Uint32 cap = cb->download_cap;
            SDL_zerop(cb);
            cb->r = r;
            cb->downloads = dl;
            cb->download_cap = cap;
            cb->used = true;
            cb->common.device = NULL;   /* filled in by SDL_gpu.c */
            cb->stencil_ref = 0;
            return (SDL_GPUCommandBuffer *)cb;
        }
    }
    SDL_SetError("SDL_gpu/GX2: too many command buffers at once (max. %d; GX2 records in order, use few)", GX2D_MAX_CMDBUFS);
    return NULL;
}

static bool GX2D_AcquireSwapchainTexture(SDL_GPUCommandBuffer *commandBuffer, SDL_Window *window,
                                         SDL_GPUTexture **tex, Uint32 *w, Uint32 *h)
{
    GX2DCommandBuffer *cb = (GX2DCommandBuffer *)commandBuffer;
    GX2DRenderer *r = cb->r;
    Uint32 idx;
    GX2DWindow *win = GX2D_FindWindow(r, window, &idx);
    if (!win) {
        return SDL_SetError("SDL_gpu/GX2: window not claimed");
    }
    WIIU_Output *out = &r->vdata->outputs[win->output];
    *tex = NULL;
    if (w) {
        *w = 0;
    }
    if (h) {
        *h = 0;
    }
    if (!GX2D_GpuUsable() || !out->color_buffer.surface.image) {
        return true;   /* in the background (HOME) or on another core: no texture this frame, as SDL_gpu allows */
    }
    GX2DTexture *t = win->swap;
    t->color = out->color_buffer;
    t->surface = out->color_buffer.surface;
    t->common.info.width = out->width;
    t->common.info.height = out->height;
    cb->swap_tex[idx] = (SDL_GPUTexture *)t;
    cb->present_mask |= 1u << idx;
    cb->common.swapchain_texture_acquired = true;
    *tex = (SDL_GPUTexture *)t;
    if (w) {
        *w = out->width;
    }
    if (h) {
        *h = out->height;
    }
    return true;
}

static bool GX2D_WaitForSwapchain(SDL_GPURenderer *driverData, SDL_Window *window)
{
    (void)driverData;
    (void)window;
    return true;   /* WIIU_PresentOutputs waits for the previous swap when presenting */
}

static bool GX2D_WaitAndAcquireSwapchainTexture(SDL_GPUCommandBuffer *cb, SDL_Window *window,
                                                SDL_GPUTexture **tex, Uint32 *w, Uint32 *h)
{
    return GX2D_AcquireSwapchainTexture(cb, window, tex, w, h);
}

static void GX2D_PresentIfReady(GX2DCommandBuffer *cb)
{
    GX2DRenderer *r = cb->r;
    bool again = false;
    for (Uint32 i = 0; i < r->num_windows; i++) {
        if (cb->present_mask & (1u << i)) {
            if (r->windows[i].presented) {
                again = true;   /* same window twice: the frame is considered finished */
            }
            r->windows[i].presented = true;
        }
    }
    bool all = true;
    for (Uint32 i = 0; i < r->num_windows; i++) {
        all = all && r->windows[i].presented;
    }
    if (!(all || again)) {
        return;
    }
    WIIU_Output *outs = r->vdata->outputs;
    for (Uint32 i = 0; i < r->num_windows; i++) {
        GX2DWindow *w = &r->windows[i];
        if (w->mirror_to_drc) {
            outs[WIIU_OUTPUT_DRC].mirror_src = &outs[WIIU_OUTPUT_TV];
        }
        w->presented = false;
    }
    if (GX2D_GpuUsable()) {
        WIIU_PresentOutputs(r->vdata);
    }
    GX2D_RingReset(r);
}

static bool GX2D_SubmitInternal(GX2DCommandBuffer *cb, OSTime *out_ts)
{
    GX2DRenderer *r = cb->r;
    GX2D_Flush();
    if (cb->num_downloads) {
        GX2D_FlushDownloads(cb);
    }
    if (cb->present_mask) {
        GX2D_PresentIfReady(cb);
    }
    GX2D_Flush();
    r->submit_epoch++;
    if ((Sint32)(cb->download_seq - r->download_submitted) > 0) {
        r->download_submitted = cb->download_seq;
    }
    r->epoch_ts[r->submit_epoch & 255] = GX2GetLastSubmittedTimeStamp();
    if (out_ts) {
        *out_ts = r->epoch_ts[r->submit_epoch & 255];
    }
    cb->used = false;
    return true;
}

static bool GX2D_Submit(SDL_GPUCommandBuffer *commandBuffer)
{
    return GX2D_SubmitInternal((GX2DCommandBuffer *)commandBuffer, NULL);
}

static SDL_GPUFence *GX2D_SubmitAndAcquireFence(SDL_GPUCommandBuffer *commandBuffer)
{
    OSTime ts = 0;
    GX2D_SubmitInternal((GX2DCommandBuffer *)commandBuffer, &ts);
    GX2DFence *f = (GX2DFence *)SDL_calloc(1, sizeof(*f));
    if (!f) {
        return NULL;
    }
    f->ts = ts;
    f->refcount = 1;
    const GX2DCommandBuffer *cb = (const GX2DCommandBuffer *)commandBuffer;
    f->download_seq = cb->r->download_submitted;
    f->download_from = cb->r->download_done;
    if (cb->download_seq && (Sint32)(cb->download_from - f->download_from) < 0) {
        f->download_from = cb->download_from;   /* recorded in the background, submitted after it */
    }
    /* what failed before there was a fence */
    f->download_failed = cb->download_failed || CoversDownload(cb->r->download_done, f->download_seq, cb->r->download_failed);
    f->next = cb->r->fences;
    if (f->next) {
        f->next->prev = f;
    }
    cb->r->fences = f;
    return (SDL_GPUFence *)f;
}

static bool GX2D_Cancel(SDL_GPUCommandBuffer *commandBuffer)
{
    (void)commandBuffer;
    /* GX2 already queued the commands when they were recorded: they cannot be discarded. */
    return GX2D_UNSUPPORTED("SDL_CancelGPUCommandBuffer (GX2 records immediately)");
}

static bool GX2D_Wait(SDL_GPURenderer *driverData)
{
    GX2DRenderer *r = (GX2DRenderer *)driverData;
    GX2D_DrawDone();
    GX2D_CollectDeferred(r);
    if (r->download_done != r->download_seq) {
        return SDL_SetError("SDL_gpu/GX2: downloads are queued until the foreground is back or GX2's core makes a call");
    }
    if (r->download_unreported) {
        r->download_unreported = false;
        return SDL_SetError("SDL_gpu/GX2: a queued download failed");
    }
    return true;
}

static bool GX2D_WaitForFences(SDL_GPURenderer *driverData, bool waitAll, SDL_GPUFence *const *fences, Uint32 n)
{
    const GX2DRenderer *r = (const GX2DRenderer *)driverData;
    OSTime best = 0;
    bool any_done = false;
    Uint32 pending = 0, failed = 0;
    for (Uint32 i = 0; i < n; i++) {
        const GX2DFence *f = (const GX2DFence *)fences[i];
        if (FencePending(r, f)) {
            pending++;
        } else if (f->download_failed) {
            failed++;
        } else if (waitAll) {
            if (f->ts > best) {
                best = f->ts;
            }
        } else {
            if (f->ts <= GX2GetRetiredTimeStamp()) {
                any_done = true;
            } else if (best == 0 || f->ts < best) {
                best = f->ts;
            }
        }
    }
    /* a queued download runs when the foreground is back or from GX2's core, neither of which can be waited for here */
    if (pending && (waitAll || pending == n)) {
        return SDL_SetError("SDL_gpu/GX2: the fence covers a download queued until the foreground is back or GX2's core makes a call");
    }
    if (failed && (waitAll || pending + failed == n)) {
        return SDL_SetError("SDL_gpu/GX2: the fence covers a queued download that failed");
    }
    if (!any_done && best) {
        GX2D_WaitTimeStamp(best);
    }
    return true;
}

static bool GX2D_QueryFence(SDL_GPURenderer *driverData, SDL_GPUFence *fence)
{
    const GX2DFence *f = (const GX2DFence *)fence;
    return !FencePending((const GX2DRenderer *)driverData, f) && f->ts <= GX2GetRetiredTimeStamp();
}

static void GX2D_ReleaseFence(SDL_GPURenderer *driverData, SDL_GPUFence *fence)
{
    GX2DFence *f = (GX2DFence *)fence;
    if (f->next) {
        f->next->prev = f->prev;
    }
    if (f->prev) {
        f->prev->next = f->next;
    } else {
        ((GX2DRenderer *)driverData)->fences = f->next;
    }
    SDL_free(f);
}

/* ---------- downloads (completed in Submit) ---------- */

void GX2D_QueueDownload(GX2DCommandBuffer *cb, const GX2DDownload *d)
{
    if (cb->num_downloads == cb->download_cap) {
        Uint32 cap = cb->download_cap ? cb->download_cap * 2 : 8;
        GX2DDownload *n = (GX2DDownload *)SDL_realloc(cb->downloads, cap * sizeof(*n));
        if (!n) {
            return;
        }
        cb->downloads = n;
        cb->download_cap = cap;
    }
    cb->downloads[cb->num_downloads++] = *d;
}

static void GX2D_FlushDownloads(GX2DCommandBuffer *cb)
{
    GX2D_DrawDone();   /* the GPU finishes the copies to the linear surfaces */
    for (Uint32 i = 0; i < cb->num_downloads; i++) {
        GX2DDownload *d = &cb->downloads[i];
        Uint8 *dst = (Uint8 *)d->tb->data + d->tb_offset;
        if (d->is_buffer) {
            DCInvalidateRange((void *)d->src_buf, d->size);
            SDL_memcpy(dst, d->src_buf, d->size);
            continue;
        }
        DCInvalidateRange(d->staging_img, d->staging->imageSize);
        Uint32 src_pitch = d->staging->pitch * d->bpp;
        const Uint8 *src = (const Uint8 *)d->staging_img + (size_t)d->oy * src_pitch + (size_t)d->ox * d->bpp;
        Uint32 dst_pitch = d->row_pixels * d->bpp;
        Uint32 row_bytes = d->w * d->bpp;
        for (Uint32 y = 0; y < d->h; y++) {
            Uint8 *drow = dst + (size_t)y * dst_pitch;
            SDL_memcpy(drow, src + (size_t)y * src_pitch, row_bytes);
            if (d->bytes_swap == 2) {
                for (Uint32 k = 0; k + 1 < row_bytes; k += 2) {
                    Uint8 t = drow[k];
                    drow[k] = drow[k + 1];
                    drow[k + 1] = t;
                }
            } else if (d->bytes_swap == 4) {
                for (Uint32 k = 0; k + 3 < row_bytes; k += 4) {
                    Uint8 a = drow[k], b = drow[k + 1];
                    drow[k] = drow[k + 3];
                    drow[k + 1] = drow[k + 2];
                    drow[k + 2] = b;
                    drow[k + 3] = a;
                }
            }
        }
        GX2D_Free(d->staging_img);
        SDL_free(d->staging);
    }
    cb->num_downloads = 0;
}

/* ---------- support queries ---------- */

static bool GX2D_SupportsTextureFormat(SDL_GPURenderer *driverData, SDL_GPUTextureFormat format,
                                       SDL_GPUTextureType type, SDL_GPUTextureUsageFlags usage)
{
    (void)driverData;
    GX2SurfaceFormat f;
    bool depth, comp, srgb;
    Uint32 bpp;
    int sw;
    uint32_t cm;
    if (!GX2D_FormatInfo(format, &f, &depth, &bpp, &comp, &sw, &cm, &srgb)) {
        return false;
    }
    if (depth && (usage & ~(SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER))) {
        return false;
    }
    /* Color targets. The color buffer writes the channels in their natural order, so this needs a format that is sampled the same way:
     * RGBA, one and two channels (R, RG), BGRA (swapped on write, GX2D_InitColorBuffer) and R11G11B10. Not A8, whose channel is
     * the first one in memory, nor B5G6R5. */
    if ((usage & SDL_GPU_TEXTUREUSAGE_COLOR_TARGET) && (comp || depth ||
        (cm != GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_B, GX2_SQ_SEL_A) &&
         cm != GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_0, GX2_SQ_SEL_0, GX2_SQ_SEL_1) &&
         cm != GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_0, GX2_SQ_SEL_1) &&
         format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM && format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB &&
         format != SDL_GPU_TEXTUREFORMAT_R11G11B10_UFLOAT))) {
        return false;
    }
    if ((usage & SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_SIMULTANEOUS_READ_WRITE) ||
        ((usage & SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE) && !GX2D_ComputeWritable(format))) {
        return false;
    }
    (void)type;
    return true;
}

static bool GX2D_SupportsSampleCount(SDL_GPURenderer *driverData, SDL_GPUTextureFormat format, SDL_GPUSampleCount c)
{
    if (c == SDL_GPU_SAMPLECOUNT_1) {
        return true;
    }
    /* multisample: the formats that can be color or depth targets and can be resolved (not the integer ones) */
    GX2SurfaceFormat f;
    bool depth, comp, srgb;
    Uint32 bpp;
    int sw;
    uint32_t cm;
    if (!GX2D_FormatInfo(format, &f, &depth, &bpp, &comp, &sw, &cm, &srgb) || comp || (f & 0x300) == 0x100 || (f & 0x300) == 0x300) {
        return false;
    }
    return depth || GX2D_SupportsTextureFormat(driverData, format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
}

/* ---------- indirect draws and dispatches ---------- */

/* GX2 takes the counts from the CPU, so the arguments are read when the command is recorded. If compute wrote them this waits
 * for the GPU first (once per buffer and dispatch that writes it). */
static const Uint8 *ReadIndirectArgs(SDL_GPUBuffer *buffer, Uint32 offset, Uint64 size)
{
    GX2DBuffer *b = (GX2DBuffer *)buffer;
    if (!b || !GX2D_GpuUsable()) {
        return NULL;
    }
    if (offset > b->size || size > b->size - offset) {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: indirect arguments out of the bounds of the buffer");
        return NULL;
    }
    WaitComputeWrite(b);
    return (const Uint8 *)b->data + offset;
}

static void GX2D_DrawPrimitivesIndirect(SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *b, Uint32 offset, Uint32 draw_count)
{
    SDL_GPUIndirectDrawCommand c;
    const Uint8 *args = ReadIndirectArgs(b, offset, (Uint64)draw_count * sizeof(c));
    for (Uint32 i = 0; args && i < draw_count; i++) {
        SDL_memcpy(&c, args + i * sizeof(c), sizeof(c));
        if (c.num_vertices && c.num_instances) {
            GX2D_DrawPrimitives(cb, c.num_vertices, c.num_instances, c.first_vertex, c.first_instance);
        }
    }
}

static void GX2D_DrawIndexedPrimitivesIndirect(SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *b, Uint32 offset, Uint32 draw_count)
{
    SDL_GPUIndexedIndirectDrawCommand c;
    const Uint8 *args = ReadIndirectArgs(b, offset, (Uint64)draw_count * sizeof(c));
    for (Uint32 i = 0; args && i < draw_count; i++) {
        SDL_memcpy(&c, args + i * sizeof(c), sizeof(c));
        if (c.num_indices && c.num_instances) {
            GX2D_DrawIndexedPrimitives(cb, c.num_indices, c.num_instances, c.first_index, c.vertex_offset, c.first_instance);
        }
    }
}

static void GX2D_DispatchComputeIndirect(SDL_GPUCommandBuffer *cb, SDL_GPUBuffer *b, Uint32 offset)
{
    SDL_GPUIndirectDispatchCommand c;
    const Uint8 *args = ReadIndirectArgs(b, offset, sizeof(c));
    if (args) {
        SDL_memcpy(&c, args, sizeof(c));
        GX2D_DispatchCompute(cb, c.groupcount_x, c.groupcount_y, c.groupcount_z);
    }
}

static void GX2D_InsertDebugLabel(SDL_GPUCommandBuffer *cb, const char *t)
{
    (void)cb; (void)t;
}

static void GX2D_PushDebugGroup(SDL_GPUCommandBuffer *cb, const char *t)
{
    (void)cb; (void)t;
}

static void GX2D_PopDebugGroup(SDL_GPUCommandBuffer *cb)
{
    (void)cb;
}

static void GX2D_SetBufferName(SDL_GPURenderer *d, SDL_GPUBuffer *b, const char *t)
{
    (void)d; (void)b; (void)t;
}

static void GX2D_SetTextureName(SDL_GPURenderer *d, SDL_GPUTexture *b, const char *t)
{
    (void)d; (void)b; (void)t;
}

static void AssignLocked(SDL_GPUDevice *result);   /* gx2_lock.c */

/* CreateDevice goes last: ASSIGN_DRIVER needs to see all the functions. */
static SDL_GPUDevice *GX2D_CreateDevice(bool debug_mode, bool prefer_low_power, SDL_PropertiesID props)
{
    (void)prefer_low_power;
    (void)props;
    SDL_VideoDevice *vdev = SDL_GetVideoDevice();
    if (!vdev || !vdev->internal) {
        SDL_SetError("SDL_gpu/GX2: the Wii U video is not initialized (call SDL_Init(SDL_INIT_VIDEO) first)");
        return NULL;
    }
    if (!((SDL_VideoData *)vdev->internal)->has_foreground) {
        SDL_SetError("SDL_gpu/GX2: the device cannot be created without the foreground (HOME menu)");
        return NULL;
    }
    if (g_gx2d_vdata) {
        SDL_SetError("SDL_gpu/GX2: only one GPU device can exist at a time (the GX2 context is shared)");
        return NULL;
    }
    GX2DRenderer *r = (GX2DRenderer *)SDL_calloc(1, sizeof(*r));
    SDL_GPUDevice *result = (SDL_GPUDevice *)SDL_calloc(1, sizeof(*result));
    if (!r || !result) {
        SDL_free(r);
        SDL_free(result);
        return NULL;
    }
    g_gx2d_lock = SDL_CreateMutex();
    if (!g_gx2d_lock) {
        SDL_free(r);
        SDL_free(result);
        return NULL;
    }
    r->vdev = vdev;
    r->vdata = (SDL_VideoData *)vdev->internal;
    g_gx2d_core = OSGetCoreId();
    g_gx2d_thread = OSGetCurrentThread();
    if (OSGetThreadAffinity(g_gx2d_thread) != (1u << g_gx2d_core)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: the device is created by a thread that may change cores: use the main thread");
    }
    g_gx2d_foreground = true;
    g_gx2d_vdata = r->vdata;
    r->ubo_region_size = GX2D_UboRegionSize();
    SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "GX2 uniform ring: %d x %u KiB", GX2D_UBO_REGIONS, (unsigned)(r->ubo_region_size / 1024));
    r->frames_in_flight = 2;
    r->point_size = 1.0f;
    GX2InitSampler(&r->storage_sampler, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_POINT);
    r->ubo_ring = GX2D_Alloc(GX2D_UBO_REGIONS * r->ubo_region_size, GX2_UNIFORM_BLOCK_ALIGNMENT);
    if (!r->ubo_ring) {
        SDL_SetError("SDL_gpu/GX2: out of memory for the uniform ring buffer");
        SDL_DestroyMutex(g_gx2d_lock);
        g_gx2d_lock = NULL;
        g_gx2d_vdata = NULL;
        SDL_free(r);
        SDL_free(result);
        return NULL;
    }
    r->ctx = (GX2ContextState *)memalign(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState)); /* not SDL_memalign, as in the video driver */
    if (!r->ctx) {
        SDL_SetError("SDL_gpu/GX2: out of memory for the context state");
        SDL_DestroyMutex(g_gx2d_lock);
        g_gx2d_lock = NULL;
        GX2D_Free(r->ubo_ring);
        g_gx2d_vdata = NULL;
        SDL_free(r);
        SDL_free(result);
        return NULL;
    }
    GX2SetupContextStateEx(r->ctx, TRUE);
    GX2D_RingInvalidateRegion(r);
    for (int i = 0; i < GX2D_MAX_CMDBUFS; i++) {
        r->cmdbufs[i].r = r;
    }
    const char *mem = SDL_GetHint("SDL_GPU_GX2_RT_MEMORY");   /* "mem1" | "mem2" | NULL = auto */
    r->mem1_policy = (mem && SDL_strcasecmp(mem, "mem1") == 0) ? 1 : (mem && SDL_strcasecmp(mem, "mem2") == 0) ? 2 : 0;

    r->props = SDL_CreateProperties();
    SDL_SetStringProperty(r->props, SDL_PROP_GPU_DEVICE_NAME_STRING, "Wii U GX2 (Latte)");
    SDL_SetStringProperty(r->props, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "SDL_gpu GX2");
    SDL_SetStringProperty(r->props, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, "SDL GX2 backend (src/gpu/gx2)");

    ASSIGN_DRIVER(GX2D)
    AssignLocked(result);
    result->driverData = (SDL_GPURenderer *)r;
    result->shader_formats = SDL_GPU_SHADERFORMAT_PRIVATE;   /* .gsh (GFD) from CafeGLSL */
    result->debug_mode = debug_mode;
    result->default_enable_depth_clip = true;
    result->validate_feature_depth_clamp_disabled = true;    /* GX2 has no separate "depth clamp" */
    result->validate_feature_anisotropy_disabled = false;
    result->max_viewport_width = 8192;
    result->max_viewport_height = 8192;

    if (WIIU_AddForegroundListener(GX2D_ForegroundListener, r)) {
        r->listener_added = true;
    }
    return result;
}

SDL_GPUBootstrap GX2Driver = {
    "gx2",
    GX2D_PrepareDriver,
    GX2D_CreateDevice
};
