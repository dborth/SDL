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

/* Work of the SDL_gpu -> GX2 driver issued without the foreground, or from a thread that is not fixed to GX2's core: it is
 * queued, and recorded when the foreground is back, or by the next call from GX2's core. Everything here runs with the lock
 * held. Compiled inside gx2_driver.c (single translation unit), after gx2_blit.c and before gx2_device.c. */

static void GX2D_FlushDownloads(GX2DCommandBuffer *cb);   /* gx2_device.c */
static void StampDeferred(GX2DRenderer *r);               /* gx2_device.c */
static void TakeForeground(GX2DRenderer *r);              /* gx2_device.c */

bool GX2D_MustQueue(const GX2DCommandBuffer *cb)
{
    return !GX2D_GpuUsable() || (cb->r->pass_cb && cb->r->pass_cb != cb);
}

bool GX2D_QueueBuffers(const GX2DRenderer *r)
{
    /* on GX2's core something is pending only while another thread has a render pass open */
    return !r->replaying && (r->download_done != r->download_seq || (g_gx2d_foreground && !GX2D_GpuUsable()));
}

static bool CoversDownload(Uint32 from, Uint32 to, Uint32 seq)
{
    return (Sint32)(seq - from) > 0 && (Sint32)(to - seq) >= 0;
}

/* Every fence that covers it is told, and every command buffer still to be submitted. A fence created later, while the
 * download is still in the sequence, looks at download_failed: it covers from the oldest on, so the first is enough. */
static void DownloadFailed(GX2DRenderer *r, Uint32 seq)
{
    for (GX2DFence *f = r->fences; f; f = f->next) {
        f->download_failed |= CoversDownload(f->download_from, f->download_seq, seq);
    }
    for (int i = 0; i < GX2D_MAX_CMDBUFS; i++) {
        GX2DCommandBuffer *cb = &r->cmdbufs[i];
        cb->download_failed |= cb->used && CoversDownload(cb->download_from, cb->download_seq, seq);
    }
    if ((Sint32)(r->download_failed - r->download_done) <= 0) {
        r->download_failed = seq;
    }
    r->download_unreported = true;
}

/* A queued download takes its place in the sequence even if it cannot be kept: its fence has to know it failed. */
static void CountDownload(GX2DCommandBuffer *cb)
{
    const Uint32 seq = ++cb->r->download_seq;
    if (!cb->download_seq) {
        cb->download_from = seq - 1;
    }
    cb->download_seq = seq;
}

static void FinishWork(GX2DRenderer *r, GX2DWork *w);

static void RemoveWork(GX2DRenderer *r, Uint32 i)
{
    GX2DWork w = r->work[i];
    r->num_work--;
    SDL_memmove(&r->work[i], &r->work[i + 1], (r->num_work - i) * sizeof(*r->work));
    FinishWork(r, &w);
}

static bool SpanCovers(Uint32 a, Uint32 a_size, Uint32 b, Uint32 b_size)
{
    return a <= b && b - a <= a_size && b_size <= a_size - (b - a);
}

/* True if `w` writes everything that `e`, of the same type and on the same resource, wrote. */
static bool Overwrites(const GX2DWork *w, const GX2DWork *e)
{
    if (w->type == GX2D_WORK_UPLOAD) {
        const SDL_GPUTextureRegion *a = &w->u.upload.dst, *b = &e->u.upload.dst;
        return a->mip_level == b->mip_level && a->layer == b->layer && SpanCovers(a->x, a->w, b->x, b->w) &&
               SpanCovers(a->y, a->h, b->y, b->h) && SpanCovers(a->z, SDL_max(a->d, 1u), b->z, SDL_max(b->d, 1u));
    }
    if (w->type == GX2D_WORK_UPLOAD_BUFFER) {
        const SDL_GPUBufferRegion *a = &w->u.upload_buffer.dst, *b = &e->u.upload_buffer.dst;
        return SpanCovers(a->offset, a->size, b->offset, b->size);
    }
    return w->type == GX2D_WORK_MIPMAPS;
}

/* Removes the uploads (or the mipmap generation) before entry `end` that `w` makes useless: it writes the same again and
 * nothing in between uses it. An application that updates a texture every frame leaves only the last update. */
static void DropSuperseded(GX2DRenderer *r, const GX2DWork *w, Uint32 end)
{
    if (w->type != GX2D_WORK_UPLOAD && w->type != GX2D_WORK_UPLOAD_BUFFER && w->type != GX2D_WORK_MIPMAPS) {
        return;
    }
    for (Uint32 i = end; i-- > 0;) {
        const GX2DWork *e = &r->work[i];
        const bool uses = w->tex ? (e->tex == w->tex || e->tex2 == w->tex) : (e->buf == w->buf || e->buf2 == w->buf);
        if (!uses) {
            continue;
        }
        if (e->type != w->type) {
            if (w->type == GX2D_WORK_MIPMAPS && e->type == GX2D_WORK_UPLOAD) {
                continue;   /* it does not read the mipmaps */
            }
            return;
        }
        if (!Overwrites(w, e)) {
            continue;
        }
        RemoveWork(r, i);
        if (w->type == GX2D_WORK_MIPMAPS) {
            /* that read the uploads before it: the ones after it may replace them now */
            for (Uint32 k = r->num_work; k-- > i;) {
                const GX2DWork up = r->work[k];
                if (up.type == GX2D_WORK_UPLOAD && up.tex == w->tex) {
                    const Uint32 before = r->num_work;
                    DropSuperseded(r, &up, k);
                    k -= before - r->num_work;
                    if (k < i) {
                        break;
                    }
                }
            }
            return;   /* the same was done when that one was queued */
        }
    }
}

static void QueueFull(GX2DRenderer *r)
{
    SDL_SetError("SDL_gpu/GX2: too much work queued until the foreground is back");
    if (!r->work_full) {
        r->work_full = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "SDL_gpu/GX2: too much work queued until the foreground is back: the rest is dropped");
    }
}

/* Memory for the contents of an upload, whose destination is already set. What it replaces is freed first. */
bool GX2D_AllocWorkData(GX2DRenderer *r, GX2DWork *w, Uint32 size)
{
    DropSuperseded(r, w, r->num_work);
    if (r->num_work >= GX2D_MAX_WORK || size > GX2D_MAX_WORK_BYTES - r->work_bytes) {
        QueueFull(r);
        return false;
    }
    w->data = GX2D_Alloc(size, 0x40);
    if (!w->data) {
        return SDL_SetError("SDL_gpu/GX2: out of memory to keep an upload until the foreground is back");
    }
    w->size = size;
    return true;
}

/* Appends work issued without the foreground. The textures and buffers it uses stay alive until it has run.
 * The contents of a swapchain texture do not survive HOME, so work on one is dropped, as the draws are. */
void GX2D_QueueWork(GX2DCommandBuffer *cb, const GX2DWork *w)
{
    GX2DRenderer *r = cb->r;
    if ((w->tex && w->tex->is_swapchain) || (w->tex2 && w->tex2->is_swapchain)) {
        GX2D_Free(w->data);
        return;
    }
    if (!w->data) {
        DropSuperseded(r, w, r->num_work);
    }
    if (r->num_work == r->work_cap) {
        const bool full = r->num_work >= GX2D_MAX_WORK;
        Uint32 cap = r->work_cap ? r->work_cap * 2 : 16;
        GX2DWork *n = full ? NULL : (GX2DWork *)SDL_realloc(r->work, cap * sizeof(*n));
        if (!n) {
            GX2D_Free(w->data);
            if (full) {
                QueueFull(r);
            } else {
                SDL_SetError("SDL_gpu/GX2: out of memory to keep work until the foreground is back");
            }
            if (w->tb) {
                CountDownload(cb);
                DownloadFailed(r, r->download_seq);
            }
            return;
        }
        r->work = n;
        r->work_cap = cap;
    }
    r->work[r->num_work++] = *w;
    r->work_bytes += w->size;
    if (w->tex) {
        w->tex->queued++;
    }
    if (w->tex2) {
        w->tex2->queued++;
    }
    if (w->src_tb) {
        w->src_tb->queued++;
    }
    if (w->buf) {
        w->buf->queued++;
    }
    if (w->buf2) {
        w->buf2->queued++;
    }
    if (w->tb) {
        w->tb->queued++;
        CountDownload(cb);
        r->work[r->num_work - 1].download_seq = cb->download_seq;
    }
}

/* The entry no longer uses its resources: those the application released meanwhile are released now. */
static void FinishWork(GX2DRenderer *r, GX2DWork *w)
{
    GX2DTexture *tex[2] = {w->tex, w->tex2};
    for (int i = 0; i < 2; i++) {
        if (tex[i] && --tex[i]->queued == 0 && tex[i]->released) {
            GX2D_ReleaseTexture((SDL_GPURenderer *)r, (SDL_GPUTexture *)tex[i]);
        }
    }
    GX2DTransferBuffer *tb[2] = {w->tb, w->src_tb};
    for (int i = 0; i < 2; i++) {
        if (tb[i] && --tb[i]->queued == 0 && tb[i]->released) {
            GX2D_ReleaseTransferBuffer((SDL_GPURenderer *)r, (SDL_GPUTransferBuffer *)tb[i]);
        }
    }
    GX2DBuffer *buf[2] = {w->buf, w->buf2};
    for (int i = 0; i < 2; i++) {
        if (buf[i] && --buf[i]->queued == 0 && buf[i]->released) {
            GX2D_ReleaseBuffer((SDL_GPURenderer *)r, (SDL_GPUBuffer *)buf[i]);
        }
    }
    GX2D_Free(w->data);
    r->work_bytes -= w->size;
}

/* Records, in the order it was issued, what was queued. */
static void ReplayWork(GX2DRenderer *r)
{
    if ((!r->num_work && r->download_done == r->download_seq) || !GX2D_GpuUsable()) {
        return;
    }
    GX2DCommandBuffer *cb = &r->replay_cb, *pass_cb = r->pass_cb;
    SDL_GPUCommandBuffer *c = (SDL_GPUCommandBuffer *)cb;
    r->pass_cb = NULL;            /* one that is open does not make this wait: the caller restores its state */
    r->replaying = true;
    GX2SetContextState(r->ctx);   /* the video driver left its own current */
    for (Uint32 i = 0; i < r->num_work; i++) {
        GX2DWork *w = &r->work[i];
        GX2DDownload *dl = cb->downloads;
        const Uint32 cap = cb->download_cap;
        SDL_zerop(cb);
        cb->r = r;
        cb->downloads = dl;
        cb->download_cap = cap;
        switch (w->type) {
        case GX2D_WORK_UPLOAD:
            UploadTexels(cb, w->tex, w->src_tb ? (const Uint8 *)w->src_tb->data + w->u.upload.offset : (const Uint8 *)w->data,
                         w->u.upload.row, w->u.upload.rows, &w->u.upload.dst);
            break;
        case GX2D_WORK_UPLOAD_BUFFER:
        {
            GX2DTransferBuffer copy;
            SDL_zero(copy);
            copy.data = w->data;
            SDL_GPUTransferBufferLocation src;
            src.transfer_buffer = (SDL_GPUTransferBuffer *)(w->src_tb ? w->src_tb : &copy);
            src.offset = w->src_tb ? w->u.upload_buffer.offset : 0;
            GX2D_UploadToBuffer(c, &src, &w->u.upload_buffer.dst, false);
            break;
        }
        case GX2D_WORK_COPY_BUFFER:
            GX2D_CopyBufferToBuffer(c, &w->u.copy_buffer.src, &w->u.copy_buffer.dst, w->u.copy_buffer.size, false);
            break;
        case GX2D_WORK_DOWNLOAD_BUFFER:
            GX2D_DownloadFromBuffer(c, &w->u.download_buffer.src, &w->u.download_buffer.dst);
            if (!cb->num_downloads) {
                DownloadFailed(r, w->download_seq);
            }
            GX2D_FlushDownloads(cb);
            break;
        case GX2D_WORK_COPY:
            GX2D_CopyTextureToTexture(c, &w->u.copy.src, &w->u.copy.dst, w->u.copy.w, w->u.copy.h, w->u.copy.d, false);
            break;
        case GX2D_WORK_DOWNLOAD:
            GX2D_DownloadFromTexture(c, &w->u.download.src, &w->u.download.dst);
            if (!cb->num_downloads) {
                DownloadFailed(r, w->download_seq);   /* no memory for it, or the texture lost its own */
            }
            GX2D_FlushDownloads(cb);
            break;
        case GX2D_WORK_MIPMAPS:
            GX2D_GenerateMipmaps(c, (SDL_GPUTexture *)w->tex);
            break;
        }
        FinishWork(r, w);
    }
    r->num_work = 0;
    r->replaying = false;
    r->work_full = false;
    r->download_done = r->download_seq;
    r->pass_cb = pass_cb;   /* the internal passes of the mipmaps cleared it */
    GX2SetContextState(r->ctx);
    GX2D_Flush();
}

/* Takes the lock. On GX2's core, what other cores queued runs before anything new (not inside a render pass, whose state it
 * would change: it waits for the next call outside it). */
static void Enter(GX2DRenderer *r)
{
    SDL_LockMutex(g_gx2d_lock);
    if (g_gx2d_acquired && GX2D_OnCore() && r->vdata->has_foreground) {
        TakeForeground(r);
    }
    if ((r->num_work || g_gx2d_skipped || r->deferred_unstamped || r->download_done != r->download_seq) && !r->pass_cb &&
        GX2D_GpuUsable()) {
        GX2D_InvalidateSkipped();
        ReplayWork(r);
        StampDeferred(r);
    }
}

static void Leave(void)
{
    SDL_UnlockMutex(g_gx2d_lock);
}
