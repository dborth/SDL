/* gpu_suite: common framework (SDL_gpu helpers and self-checks). */
#ifndef SUITE_H
#define SUITE_H

#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define RT_W 128
#define RT_H 128
#define MAX_RESULTS 256

typedef struct Result
{
    char name[40];
    bool pass;
    bool skipped;              /* not applicable (e.g. unsupported format, expected) */
    char msg[160];
    SDL_GPUTexture *thumb;     /* render target of the scene, to show it on screen */
    bool has_exp;              /* format matrix: expected color to compare by eye */
    Uint8 exp[3];
} Result;

typedef struct Suite
{
    SDL_GPUDevice *dev;
    SDL_GPUTextureFormat swap_fmt;
    Result res[MAX_RESULTS];
    int nres;
    Result *cur;
} Suite;

extern Suite S;
extern bool g_no_readback;

typedef struct Vtx
{
    float x, y, z;
    float r, g, b, a;
} Vtx;   /* 28 bytes: pos (loc 0) + color float4 (loc 1) */

typedef struct VtxTex
{
    float x, y, z;
    float u, v;
} VtxTex;   /* 20 bytes */

typedef struct VtxU8
{
    float x, y, z;
    Uint8 r, g, b, a;
} VtxU8;    /* 16 bytes: color UBYTE4_NORM */

/* results */
Result *begin_test(const char *fmt, ...);
void fail(const char *fmt, ...);
void skip(const char *fmt, ...);
/* Writes all the results so far to the SD card, with `running` as the last line. */
void dump_results(const char *running);
#define CK(cond, ...)           \
    do {                        \
        if (!(cond)) {          \
            fail(__VA_ARGS__);  \
        }                       \
    } while (0)

/* GPU helpers */
SDL_GPUShader *mk_shader(const unsigned char *code, size_t len, SDL_GPUShaderStage st, Uint32 nsamp, Uint32 nubo);
SDL_GPUBuffer *mk_buffer(SDL_GPUBufferUsageFlags usage, const void *data, Uint32 size);
SDL_GPUTexture *mk_rt(Uint32 w, Uint32 h, SDL_GPUTextureFormat fmt, SDL_GPUTextureUsageFlags extra);
SDL_GPUTexture *mk_tex(Uint32 w, Uint32 h, SDL_GPUTextureFormat fmt, Uint32 levels, const void *data, Uint32 data_bytes);
Uint8 *download_rt(SDL_GPUTexture *t, Uint32 w, Uint32 h);   /* RGBA8, malloc: free with SDL_free */
bool near_px(const Uint8 *img, Uint32 w, int x, int y, int r, int g, int b, int tol);
void px_get(const Uint8 *img, Uint32 w, int x, int y, int *r, int *g, int *b, int *a);

typedef struct PipeCfg
{
    SDL_GPUShader *vs, *fs;
    int layout;                      /* 0 col, 1 col+instancia, 2 locs, 3 tex, 4 col ubyte4 */
    SDL_GPUPrimitiveType prim;
    SDL_GPUCullMode cull;
    SDL_GPUFrontFace front;
    bool blend;
    SDL_GPUBlendFactor sfac, dfac;
    SDL_GPUBlendOp bop;
    bool depth_test, depth_write;
    SDL_GPUCompareOp dcmp;
    bool stencil;
    SDL_GPUStencilOpState sfront;
    Uint8 smask_c, smask_w;
    SDL_GPUTextureFormat cfmt[4];
    int ncolor;
    SDL_GPUTextureFormat dfmt;
    bool has_depth;
    SDL_GPUFillMode fill;
    SDL_GPUSampleCount samples;
} PipeCfg;

SDL_GPUGraphicsPipeline *mk_pipe(const PipeCfg *c);
void mat_trs(float *m, float tx, float ty, float sx, float sy);

#endif
