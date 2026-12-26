/* gpu_suite: SDL_gpu test suite for the GX2 driver on the Wii U.
 * It runs every scene with self-checks at startup, then shows the results on the TV and the GamePad,
 * on pages that change by themselves (any button switches to manual mode and moves to the next page). */
#include "suite.h"
#include <coreinit/debug.h>
#include "col_gsh.h"
#include "tex_gsh.h"

/* Log to OSReport with the text already formatted (Cemu only shows the format string, not the arguments). */
static void SDLCALL log_out(void *ud, int cat, SDL_LogPriority pr, const char *msg)
{
    (void)ud; (void)cat; (void)pr;
    char buf[300];
    int j = 0;
    for (int i = 0; msg[i] && j < (int)sizeof(buf) - 6; i++) {
        buf[j++] = msg[i] == '%' ? 'p' : msg[i];
    }
    buf[j++] = '\n';
    buf[j] = 0;
    OSReport(buf);
}

/* An SDL assert (the device is created in debug mode) fails the running scene instead of aborting the suite. */
static SDL_AssertState SDLCALL on_assert(const SDL_AssertData *data, void *userdata)
{
    (void)userdata;
    SDL_Log("ASSERT %s (%s:%d)", data->condition, data->filename, data->linenum);
    fail("SDL assert: %.140s", data->condition);
    if (S.cur) {
        dump_results(S.cur->name);
    }
    return SDL_ASSERTION_IGNORE;
}

void scenes_init(void);
void scenes_run_all(void);

/* ---------- fuente 5x7 ---------- */

typedef struct Glyph
{
    char c;
    Uint8 rows[7];
} Glyph;

static const Glyph kGlyphs[] = {
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}}, {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}}, {'3', {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}}, {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}}, {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}}, {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}}, {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}}, {'D', {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}}, {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}}, {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}}, {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}}, {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}}, {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}}, {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}}, {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}}, {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}}, {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}}, {',', {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08}},
    {':', {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}}, {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'/', {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}}, {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}}, {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'=', {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}}, {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}}, {'>', {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10}},
    {'<', {0x01, 0x02, 0x04, 0x08, 0x04, 0x02, 0x01}}, {'[', {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}},
    {']', {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}}, {'\'', {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}},
    {'*', {0x00, 0x0A, 0x04, 0x1F, 0x04, 0x0A, 0x00}}, {'!', {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}},
    {'?', {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04}},
};

static const Glyph *glyph(char c)
{
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 'a' + 'A');
    }
    for (unsigned i = 0; i < SDL_arraysize(kGlyphs); i++) {
        if (kGlyphs[i].c == c) {
            return &kGlyphs[i];
        }
    }
    return c == ' ' ? NULL : &kGlyphs[SDL_arraysize(kGlyphs) - 1];
}

/* ---------- text and screen geometry (1280x720 layout, y points down) ---------- */

#define DW 1280.0f
#define DH 720.0f
#define MAX_QUADS 22000

static Vtx *g_q;
static int g_nq;

static void quad(float x0, float y0, float x1, float y1, float r, float g, float b)
{
    if (g_nq >= MAX_QUADS) {
        return;
    }
    Vtx *v = g_q + (size_t)g_nq * 6;
    float X0 = x0 / DW * 2 - 1, X1 = x1 / DW * 2 - 1, Y0 = y0 / DH * 2 - 1, Y1 = y1 / DH * 2 - 1;
    v[0] = (Vtx){X0, Y0, 0.5f, r, g, b, 1};
    v[1] = (Vtx){X1, Y0, 0.5f, r, g, b, 1};
    v[2] = (Vtx){X1, Y1, 0.5f, r, g, b, 1};
    v[3] = (Vtx){X0, Y0, 0.5f, r, g, b, 1};
    v[4] = (Vtx){X1, Y1, 0.5f, r, g, b, 1};
    v[5] = (Vtx){X0, Y1, 0.5f, r, g, b, 1};
    g_nq++;
}

static void text(float px, float py, int scale, float r, float g, float b, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    float s = (float)scale;
    for (const char *c = line; *c; c++, px += 6.0f * s) {
        const Glyph *gl = glyph(*c);
        if (!gl) {
            continue;
        }
        for (int row = 0; row < 7; row++) {
            int col = 0;
            while (col < 5) {
                if (gl->rows[row] & (0x10 >> col)) {
                    int run = 1;
                    while (col + run < 5 && (gl->rows[row] & (0x10 >> (col + run)))) {
                        run++;
                    }
                    float x = px + (float)col * s, y = py + (float)row * s;
                    quad(x, y, x + (float)run * s, y + s, r, g, b);
                    col += run;
                } else {
                    col++;
                }
            }
        }
    }
}

/* ---------- screen state ---------- */

#define NPAGES 5

static SDL_GPUGraphicsPipeline *g_pipe_col, *g_pipe_tex;
static SDL_GPUBuffer *g_page_vb;
static int g_page_nverts;
static SDL_GPUBuffer *g_quad_vb;      /* unit quad with uv, for thumbnails */
static SDL_GPUBuffer *g_anim_vb;      /* dynamic buffer (cycle) */
static SDL_GPUTransferBuffer *g_anim_tb;
static SDL_GPUSampler *g_samp;
static int g_page = -1;

static void count(int *pass, int *fail_n, int *skip_n)
{
    *pass = *fail_n = *skip_n = 0;
    for (int i = 0; i < S.nres; i++) {
        if (S.res[i].skipped) {
            (*skip_n)++;
        } else if (S.res[i].pass) {
            (*pass)++;
        } else {
            (*fail_n)++;
        }
    }
}

static void wrap_text(float x, float y, int scale, float r, float g, float b, const char *s, int width_chars, float *y_end)
{
    int len = (int)SDL_strlen(s);
    int i = 0;
    while (i < len) {
        int n = len - i < width_chars ? len - i : width_chars;
        char buf[128];
        SDL_memcpy(buf, s + i, (size_t)n);
        buf[n] = 0;
        text(x, y, scale, r, g, b, "%s", buf);
        y += 8.0f * (float)scale + 2;
        i += n;
    }
    *y_end = y;
}

static void build_page(int page)
{
    g_nq = 0;
    int pass, fl, sk;
    count(&pass, &fl, &sk);
    char title[96];
    snprintf(title, sizeof(title), "GPU_SUITE GX2  PAGE %d/%d", page + 1, NPAGES);
    text(10, 8, 3, 1, 1, 0.2f, "%s", title);
    text(10, 36, 2, fl ? 1.0f : 0.4f, fl ? 0.4f : 1.0f, 0.4f, "OK=%d  FAILED=%d  SKIPPED=%d  TOTAL=%d", pass, fl, sk, S.nres);

    if (page == 0) {
        text(10, 64, 2, 0.8f, 0.8f, 0.8f, "FAILURES:");
        int row = 0;
        for (int i = 0; i < S.nres; i++) {
            Result *r = &S.res[i];
            if (r->pass || r->skipped) {
                continue;
            }
            int col = row / 30, line = row % 30;
            if (col < 2) {
                text(10 + (float)col * 640, 88 + (float)line * 20, 2, 1, 0.35f, 0.35f, "%.50s", r->name);
            }
            row++;
        }
        if (row == 0) {
            if (sk) {
            text(10, 100, 3, 1, 0.9f, 0.3f, "NO FAILURES, BUT %d SKIPPED (SEE PAGES 2 AND 4)", sk);
        } else {
            text(10, 100, 4, 0.3f, 1, 0.3f, "ALL TESTS PASS");
        }
        }
        text(10, 700, 1, 0.7f, 0.7f, 0.7f, "ANY BUTTON: NEXT PAGE (SWITCHES TO MANUAL MODE)");
    } else if (page == 1) {
        for (int i = 0; i < S.nres; i++) {
            Result *r = &S.res[i];
            int col = i / 66, line = i % 66;
            if (col >= 4) {
                break;
            }
            float cr = r->skipped ? 0.6f : (r->pass ? 0.35f : 1.0f);
            float cg = r->skipped ? 0.6f : (r->pass ? 1.0f : 0.3f);
            float cb2 = r->skipped ? 0.6f : (r->pass ? 0.35f : 0.3f);
            text(6 + (float)col * 320, 62 + (float)line * 10, 1, cr, cg, cb2, "%s %.40s", r->skipped ? "--" : (r->pass ? "OK" : "XX"), r->name);
        }
    } else if (page == 2) {
        float y = 64;
        int shown = 0;
        for (int i = 0; i < S.nres && y < 640; i++) {
            Result *r = &S.res[i];
            if (r->pass && !r->skipped && !(SDL_strstr(r->name, "ERR ") == r->name)) {
                continue;
            }
            if (r->skipped) {
                continue;
            }
            text(10, y, 2, r->pass ? 0.4f : 1.0f, r->pass ? 1.0f : 0.4f, 0.4f, "%.60s", r->name);
            y += 18;
            if (r->msg[0]) {
                wrap_text(30, y, 1, 0.85f, 0.85f, 0.85f, r->msg, 120, &y);
                y += 4;
            }
            shown++;
        }
        if (!shown) {
            text(10, 100, 3, 0.3f, 1, 0.3f, "NO MESSAGES: NO FAILURES");
        }
    } else if (page == 3) {
        text(10, 62, 2, 0.8f, 0.8f, 0.8f, "SCENE THUMBNAILS (RENDER TARGETS SAMPLED ON SCREEN)");
    } else {
        text(10, 62, 2, 0.8f, 0.8f, 0.8f, "FORMATS: LEFT = WHAT IS SAMPLED, RIGHT = EXPECTED");
        int idx = 0;
        for (int i = 0; i < S.nres && idx < 20; i++) {
            Result *r = &S.res[i];
            if (!r->has_exp) {
                continue;
            }
            int col = idx / 10, line = idx % 10;
            float x = 10 + (float)col * 640, y = 96 + (float)line * 58;
            text(x, y + 8, 2, r->pass ? 0.4f : 1.0f, r->pass ? 1.0f : 0.4f, 0.4f, "%.16s", r->name + 4);
            quad(x + 330, y - 2, x + 330 + 84, y + 46, 0.3f, 0.3f, 0.3f);                          /* frame (the sample is drawn on top) */
            quad(x + 430, y, x + 430 + 80, y + 44, (float)r->exp[0] / 255.0f, (float)r->exp[1] / 255.0f, (float)r->exp[2] / 255.0f);
            idx++;
        }
    }
    if (g_page_vb) {
        SDL_ReleaseGPUBuffer(S.dev, g_page_vb);
        g_page_vb = NULL;
    }
    g_page_nverts = g_nq * 6;
    if (g_page_nverts) {
        g_page_vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, g_q, (Uint32)g_page_nverts * (Uint32)sizeof(Vtx));
    }
}

static void draw_thumbs(SDL_GPURenderPass *rp, SDL_GPUCommandBuffer *cb)
{
    SDL_BindGPUGraphicsPipeline(rp, g_pipe_tex);
    SDL_GPUBufferBinding b = {g_quad_vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    int idx = 0;
    for (int i = 0; i < S.nres; i++) {
        Result *r = &S.res[i];
        if (!r->thumb || r->has_exp) {
            continue;
        }
        int cols = 8;
        int cx = idx % cols, cy = idx / cols;
        float w = 150, h = 72;
        float x = 10 + (float)cx * 156, y = 84 + (float)cy * 88;
        float ndcx = (x + w / 2) / DW * 2 - 1, ndcy = (y + h / 2) / DH * 2 - 1;
        float m[16];
        mat_trs(m, ndcx, ndcy, w / DW, h / DH);
        SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
        float t[4] = {1, 1, 1, 1};
        SDL_PushGPUFragmentUniformData(cb, 0, t, sizeof(t));
        SDL_GPUTextureSamplerBinding tb = {r->thumb, g_samp};
        SDL_BindGPUFragmentSamplers(rp, 0, &tb, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        idx++;
        if (idx >= 56) {
            break;
        }
    }
}

static void draw_fmt_swatches(SDL_GPURenderPass *rp, SDL_GPUCommandBuffer *cb)
{
    SDL_BindGPUGraphicsPipeline(rp, g_pipe_tex);
    SDL_GPUBufferBinding b = {g_quad_vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
    int idx = 0;
    for (int i = 0; i < S.nres && idx < 20; i++) {
        Result *r = &S.res[i];
        if (!r->has_exp) {
            continue;
        }
        int col = idx / 10, line = idx % 10;
        float x = 10 + (float)col * 640 + 332, y = 96 + (float)line * 58;
        float w = 80, h = 44;
        float m[16];
        mat_trs(m, (x + w / 2) / DW * 2 - 1, (y + h / 2) / DH * 2 - 1, w / DW, h / DH);
        SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
        float t[4] = {1, 1, 1, 1};
        SDL_PushGPUFragmentUniformData(cb, 0, t, sizeof(t));
        SDL_GPUTextureSamplerBinding tb = {r->thumb, g_samp};
        SDL_BindGPUFragmentSamplers(rp, 0, &tb, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
        idx++;
    }
}

static void draw_labels_for_thumbs(void)
{
    int idx = 0;
    for (int i = 0; i < S.nres && idx < 56; i++) {
        if (!S.res[i].thumb || S.res[i].has_exp) {
            continue;
        }
        int cx = idx % 8, cy = idx / 8;
        float x = 10 + (float)cx * 156, y = 84 + (float)cy * 88 + 74;
        Result *r = &S.res[i];
        text(x, y, 1, r->pass ? 0.4f : 1.0f, r->pass ? 1.0f : 0.4f, 0.4f, "%.24s", r->name);
        idx++;
    }
}

static void render_window(SDL_GPUCommandBuffer *cb, SDL_Window *win, Uint32 frame, int page)
{
    SDL_GPUTexture *sw = NULL;
    Uint32 w = 0, h = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &sw, &w, &h) || !sw) {
        return;
    }
    float bg = 0.04f + 0.02f * (float)((frame / 30) & 1);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = sw;
    ct.clear_color = (SDL_FColor){bg, bg, bg + 0.03f, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);

    /* page text */
    if (g_page_vb && g_page_nverts) {
        SDL_BindGPUGraphicsPipeline(rp, g_pipe_col);
        SDL_GPUBufferBinding b = {g_page_vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        float m[16];
        mat_trs(m, 0, 0, 1, 1);
        SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
        float t[4] = {1, 1, 1, 1};
        SDL_PushGPUFragmentUniformData(cb, 0, t, sizeof(t));
        SDL_DrawGPUPrimitives(rp, (Uint32)g_page_nverts, 1, 0, 0);
    }
    if (page == 3) {
        draw_thumbs(rp, cb);
    } else if (page == 4) {
        draw_fmt_swatches(rp, cb);
    }

    /* animated element: rewritten every frame with cycle=true (checks the dynamic buffer on real hardware) */
    SDL_BindGPUGraphicsPipeline(rp, g_pipe_col);
    SDL_GPUBufferBinding ab = {g_anim_vb, 0};
    SDL_BindGPUVertexBuffers(rp, 0, &ab, 1);
    float m[16];
    mat_trs(m, 0, 0, 1, 1);
    SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
    float t[4] = {1, 1, 1, 1};
    SDL_PushGPUFragmentUniformData(cb, 0, t, sizeof(t));
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
}

static void update_anim(SDL_GPUCommandBuffer *cb, Uint32 frame)
{
    float x = 1180.0f + 40.0f * SDL_sinf((float)frame * 0.1f);
    float y = 660.0f;
    float c = 0.5f + 0.5f * SDL_sinf((float)frame * 0.07f);
    Vtx v[6];
    float X0 = (x - 20) / DW * 2 - 1, X1 = (x + 20) / DW * 2 - 1, Y0 = (y - 20) / DH * 2 - 1, Y1 = (y + 20) / DH * 2 - 1;
    v[0] = (Vtx){X0, Y0, 0.5f, 1, c, 0, 1};
    v[1] = (Vtx){X1, Y0, 0.5f, 1, c, 0, 1};
    v[2] = (Vtx){X1, Y1, 0.5f, 0, c, 1, 1};
    v[3] = (Vtx){X0, Y0, 0.5f, 1, c, 0, 1};
    v[4] = (Vtx){X1, Y1, 0.5f, 0, c, 1, 1};
    v[5] = (Vtx){X0, Y1, 0.5f, 0, 1, 0, 1};
    void *m = SDL_MapGPUTransferBuffer(S.dev, g_anim_tb, true);
    SDL_memcpy(m, v, sizeof(v));
    SDL_UnmapGPUTransferBuffer(S.dev, g_anim_tb);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTransferBufferLocation src = {g_anim_tb, 0};
    SDL_GPUBufferRegion dst = {g_anim_vb, 0, sizeof(v)};
    SDL_UploadToGPUBuffer(cp, &src, &dst, true);
    SDL_EndGPUCopyPass(cp);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    SDL_SetLogOutputFunction(log_out, NULL);
#ifdef GPU_SUITE_CEMU
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");   /* Cemu needs the invalidation on every push */
#endif
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_VERBOSE);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        SDL_Log("ERROR SDL_Init: %s", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_GPU_DRIVER, "gx2");
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "gpu_suite TV");
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 1280);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 720);
    SDL_SetStringProperty(wp, "SDL.window.create.wiiu.target", "tv");
    SDL_Window *tv = SDL_CreateWindowWithProperties(wp);
    SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "gpu_suite GamePad");
    SDL_SetStringProperty(wp, "SDL.window.create.wiiu.target", "gamepad");
    SDL_Window *drc = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);

    SDL_SetAssertionHandler(on_assert, NULL);
    S.dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, true, "gx2");
    if (!tv || !S.dev || !SDL_ClaimWindowForGPUDevice(S.dev, tv)) {
        SDL_Log("ERROR: %s", SDL_GetError());
        return 2;
    }
    bool has_drc = drc && SDL_ClaimWindowForGPUDevice(S.dev, drc);
    S.swap_fmt = SDL_GetGPUSwapchainTextureFormat(S.dev, tv);

    g_q = (Vtx *)SDL_malloc((size_t)MAX_QUADS * 6 * sizeof(Vtx));

    /* pruebas */
    scenes_init();
    scenes_run_all();
    dump_results("finished");

    /* screen resources */
    begin_test("INIT SCREEN");
    SDL_GPUShader *cvs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader *cfs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader *tvs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader *tfs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    PipeCfg pc;
    SDL_zero(pc);
    pc.vs = cvs;
    pc.fs = cfs;
    pc.cfmt[0] = S.swap_fmt;
    g_pipe_col = mk_pipe(&pc);
    SDL_zero(pc);
    pc.vs = tvs;
    pc.fs = tfs;
    pc.layout = 3;
    pc.cfmt[0] = S.swap_fmt;
    g_pipe_tex = mk_pipe(&pc);
    VtxTex q[6] = {{-1, -1, 0.5f, 0, 0}, {1, -1, 0.5f, 1, 0}, {1, 1, 0.5f, 1, 1}, {-1, -1, 0.5f, 0, 0}, {1, 1, 0.5f, 1, 1}, {-1, 1, 0.5f, 0, 1}};
    g_quad_vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, q, sizeof(q));
    SDL_GPUSamplerCreateInfo si;
    SDL_zero(si);
    si.min_filter = SDL_GPU_FILTER_LINEAR;
    si.mag_filter = SDL_GPU_FILTER_LINEAR;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g_samp = SDL_CreateGPUSampler(S.dev, &si);
    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(Vtx) * 6, 0};
    g_anim_vb = SDL_CreateGPUBuffer(S.dev, &bi);
    SDL_GPUTransferBufferCreateInfo ti = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeof(Vtx) * 6, 0};
    g_anim_tb = SDL_CreateGPUTransferBuffer(S.dev, &ti);
    if (!g_pipe_col || !g_pipe_tex || !g_quad_vb || !g_anim_vb || !g_anim_tb) {
        SDL_Log("ERROR creating the screen resources: %s", SDL_GetError());
    }
    for (int i = 0; i < S.nres; i++) {
        SDL_Log("%s %s %s", S.res[i].skipped ? "SKIP" : (S.res[i].pass ? "OK  " : "FAIL"), S.res[i].name, S.res[i].msg);
    }

    SDL_OpenGamepad(0);
    bool run = true, manual = false;
    Uint32 frame = 0;
    Uint64 last_flip = SDL_GetTicks();
    int page = 0;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                run = false;
            } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                SDL_OpenGamepad(e.gdevice.which);
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN || e.type == SDL_EVENT_KEY_DOWN) {
                manual = true;
                page = (page + 1) % NPAGES;
                last_flip = SDL_GetTicks();
            }
        }
        if (!run) {
            break;   /* QUIT (HOME menu closing the app): do not draw another frame, ProcUI is already shut down */
        }
        if (!manual && SDL_GetTicks() - last_flip > 7000) {
            page = (page + 1) % NPAGES;
            last_flip = SDL_GetTicks();
        }
        if (page != g_page) {
            build_page(page);
            if (page == 3) {
                /* thumbnail labels (text) */
                int keep = g_nq;
                (void)keep;
                draw_labels_for_thumbs();
                if (g_page_vb) {
                    SDL_ReleaseGPUBuffer(S.dev, g_page_vb);
                }
                g_page_nverts = g_nq * 6;
                g_page_vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, g_q, (Uint32)g_page_nverts * (Uint32)sizeof(Vtx));
            }
            g_page = page;
        }
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        update_anim(cb, frame);
        render_window(cb, tv, frame, page);
        SDL_SubmitGPUCommandBuffer(cb);
        if (has_drc) {
            SDL_GPUCommandBuffer *cb2 = SDL_AcquireGPUCommandBuffer(S.dev);
            render_window(cb2, drc, frame, page);
            SDL_SubmitGPUCommandBuffer(cb2);
        }
        frame++;
    }
    SDL_WaitForGPUIdle(S.dev);
    /* Teardown order that lets the app leave: release the windows from the device, destroy the device, then the windows. */
    if (has_drc) {
        SDL_ReleaseWindowFromGPUDevice(S.dev, drc);
    }
    SDL_ReleaseWindowFromGPUDevice(S.dev, tv);
    SDL_DestroyGPUDevice(S.dev);
    if (drc) {
        SDL_DestroyWindow(drc);
    }
    SDL_DestroyWindow(tv);
    SDL_Quit();
    return 0;
}
