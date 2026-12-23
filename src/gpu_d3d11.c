/* The "Ultra" filter in Direct3D 11 (gpu.h). SDL's renderer owns the device
 * and the window: each drawing swaps SDL's pipeline state out for one of
 * ours and back (Direct3D 11.1, Windows 8 and later), so that what SDL
 * remembers of it stays true. The shaders are compiled beforehand into
 * ultra/ultra_d3d11.inc (tools/ultra-shaders.py). */
#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>
#include <stdlib.h>
#include <string.h>
#include "gpu.h"
#include "ultra/ultra_d3d11.inc"

static const GUID iid_device1  = { 0xa04bfb29, 0x08ef, 0x43d6, { 0xa4, 0x9c, 0xa9, 0xbd, 0xbd, 0xcb, 0xe6, 0x86 } };
static const GUID iid_context1 = { 0xbb2c6faa, 0xb5fb, 0x4082, { 0x8e, 0x6b, 0x38, 0x8b, 0x8c, 0xfa, 0x90, 0xe1 } };

/* the textures the passes write and read, all as big as the picture but BIG */
enum { NONE, SRC, FEAT, DITH, MELT, M2, STEPS, FLAT, SEED, AMT, B0, B1, B2, VT, RT, LT, CT, HB, VR, C7, SOFT, MASK, BIG, NTEX, WINDOW };
#define F8  DXGI_FORMAT_R8G8B8A8_UNORM
#define F16 DXGI_FORMAT_R16G16B16A16_FLOAT
static const DXGI_FORMAT fmt[NTEX] = {
    [SRC] = DXGI_FORMAT_B8G8R8A8_UNORM, [FEAT] = F8, [DITH] = F8, [MELT] = F8, [M2] = F8, [STEPS] = F8, [FLAT] = F16, [SEED] = F8,
    [AMT] = F8, [B0] = F16, [B1] = F16, [B2] = F16, [VT] = DXGI_FORMAT_R8_UNORM, [RT] = F8, [LT] = F16, [CT] = F8, [HB] = F8,
    [VR] = F8, [C7] = F8, [SOFT] = F8, [MASK] = F8, [BIG] = F8 };

enum { ALL = 1, LIGHT = 2 };                   /* the chains a pass is part of */
typedef struct {
    const uint32_t *code; size_t size;
    int chain;
    unsigned char in[5], out[3];
    float k[12];
} pass_t;
#define SH(n) sh_##n, sizeof sh_##n
#define TONE .9f, .10f, .10f, 0, 1, .45f, .15f, 0, .13f, .36f, 0, 0   /* contrast, relief, grain; dither; the tones' tolerance */

static const pass_t passes[] = {
    { SH(c1),     LIGHT,       { SRC },                    { M2 }, { 0 } },
    { SH(pFeat),  ALL,         { SRC },                    { FEAT }, { 0 } },
    { SH(pDith),  ALL,         { SRC, FEAT },              { DITH }, { 0 } },
    { SH(pMelt),  ALL,         { SRC, DITH },              { MELT }, { 0 } },
    { SH(qDeaa),  ALL,         { MELT },                   { M2 }, { 0 } },
    { SH(qSteps), ALL,         { M2 },                     { STEPS }, { 0 } },
    { SH(qFlat),  ALL,         { M2, SRC, STEPS },         { FLAT, SEED, AMT }, { 0 } },
    { SH(pBand),  ALL,         { FLAT, FLAT },             { B0 }, { 8 } },
    { SH(pBand),  ALL,         { B0, FLAT },               { B1 }, { 3 } },
    { SH(pBand),  ALL,         { B1, FLAT },               { B2 }, { 1 } },
    { SH(c3),     ALL | LIGHT, { M2 },                     { VT }, { 0 } },
    { SH(c4),     ALL | LIGHT, { VT },                     { RT }, { 0 } },
    { SH(c5),     ALL | LIGHT, { RT, VT },                 { LT }, { 0 } },
    { SH(c6),     ALL | LIGHT, { RT, LT },                 { CT }, { 0 } },
    { SH(c7),     ALL | LIGHT, { RT, LT, CT, M2 },         { HB, VR, C7 }, { 0 } },
    { SH(c8),     LIGHT,       { C7, HB, VR },             { MASK }, { 0 } },
    { SH(qSoft),  ALL,         { B2, AMT },                { SOFT }, { 0, .45f, .15f, 0 } },
    { SH(qMask),  ALL,         { B2, HB, VR, AMT, SOFT },  { MASK }, { 0 } },
    { SH(c9),     LIGHT,       { MASK, HB, VR },           { WINDOW }, { 0 } },
    { SH(qOne),   ALL,         { MASK, HB, VR, SOFT, SEED }, { WINDOW }, { TONE } },
    { SH(pLinear), 0,          { BIG },                    { WINDOW }, { 0 } },
};
#define NPASS ((int)(sizeof passes / sizeof *passes))

typedef struct { float in[2], out[2], src[2], pos[2], k[16]; } params_t;
typedef struct { ID3D11Texture2D *t; ID3D11ShaderResourceView *srv; ID3D11RenderTargetView *rtv; int w, h; } tex_t;
#define NTIME 8

struct gpu {
    ID3D11Device1 *dev;
    ID3D11DeviceContext1 *ctx;
    ID3DDeviceContextState *mine;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps[NPASS];
    ID3D11Buffer *cb[NPASS];
    params_t par[NPASS];                       /* what is in cb */
    ID3D11SamplerState *smp[2];
    tex_t tex[NTEX];
    int w, h;                                  /* the picture's size */
    uint32_t *last;                            /* the picture in SRC */
    int made;                                  /* the chain MASK and the rest come from, 0 none */
    ID3D11Query *qd[NTIME], *q0[NTIME], *q1[NTIME];
    int qlevel[NTIME];                         /* asked for, of a drawing at that level; 0: free */
    unsigned qput, qget;
};

#define RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

static void tex_free(tex_t *t)
{
    RELEASE(t->rtv); RELEASE(t->srv); RELEASE(t->t);
    t->w = t->h = 0;
}

static int tex_make(gpu_t *g, int i, int w, int h)
{
    tex_t *t = &g->tex[i];
    if (t->t && t->w == w && t->h == h) return 1;
    tex_free(t);
    D3D11_TEXTURE2D_DESC td = { .Width = w, .Height = h, .MipLevels = 1, .ArraySize = 1, .Format = fmt[i], .SampleDesc = { 1, 0 },
        .Usage = i == SRC ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | (i == SRC ? 0 : D3D11_BIND_RENDER_TARGET),
        .CPUAccessFlags = i == SRC ? D3D11_CPU_ACCESS_WRITE : 0 };
    if (FAILED(ID3D11Device1_CreateTexture2D(g->dev, &td, NULL, &t->t)) ||
        FAILED(ID3D11Device1_CreateShaderResourceView(g->dev, (ID3D11Resource *)t->t, NULL, &t->srv)) ||
        (i != SRC && FAILED(ID3D11Device1_CreateRenderTargetView(g->dev, (ID3D11Resource *)t->t, NULL, &t->rtv)))) {
        tex_free(t);
        return 0;
    }
    t->w = w; t->h = h;
    return 1;
}

/* the textures of a picture w x h */
static int size_set(gpu_t *g, int w, int h)
{
    if (g->w == w && g->h == h) return 1;
    g->w = g->h = g->made = 0;
    free(g->last);
    if (!(g->last = malloc((size_t)w * h * 4))) return 0;
    for (int i = SRC; i < BIG; i++) if (!tex_make(g, i, w, h)) return 0;
    g->w = w; g->h = h;
    return 1;
}

static int upload(gpu_t *g, const uint32_t *pic)
{
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11Resource *r = (ID3D11Resource *)g->tex[SRC].t;
    if (FAILED(ID3D11DeviceContext1_Map(g->ctx, r, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return 0;
    for (int y = 0; y < g->h; y++) memcpy((char *)m.pData + (size_t)y * m.RowPitch, pic + (size_t)y * g->w, (size_t)g->w * 4);
    ID3D11DeviceContext1_Unmap(g->ctx, r, 0);
    memcpy(g->last, pic, (size_t)g->w * g->h * 4);
    return 1;
}

/* pass i, into the window's target win at x, y, ow x oh when it is one that
 * ends there, or into BIG (win NULL) */
static void draw(gpu_t *g, int i, ID3D11RenderTargetView *win, int x, int y, int ow, int oh)
{
    const pass_t *p = &passes[i];
    ID3D11RenderTargetView *rt[3];
    ID3D11ShaderResourceView *sv[5];
    int n = 0, end = p->out[0] == WINDOW;
    if (end) rt[n++] = win ? win : g->tex[BIG].rtv;
    else while (n < 3 && p->out[n]) { rt[n] = g->tex[p->out[n]].rtv; n++; }
    for (int k = 0; k < 5; k++) sv[k] = p->in[k] ? g->tex[p->in[k]].srv : NULL;
    if (!end) { x = y = 0; ow = g->w; oh = g->h; }
    const tex_t *in = &g->tex[p->in[0]];
    params_t q = { { in->w, in->h }, { ow, oh }, { g->w, g->h }, { x, y }, { 0 } };
    memcpy(q.k, p->k, sizeof p->k);
    if (memcmp(&q, &g->par[i], sizeof q)) {
        ID3D11DeviceContext1_UpdateSubresource(g->ctx, (ID3D11Resource *)g->cb[i], 0, NULL, &q, 0, 0);
        g->par[i] = q;
    }
    D3D11_VIEWPORT vp = { x, y, ow, oh, 0, 1 };
    ID3D11DeviceContext1_OMSetRenderTargets(g->ctx, n, rt, NULL);
    ID3D11DeviceContext1_RSSetViewports(g->ctx, 1, &vp);
    ID3D11DeviceContext1_PSSetShaderResources(g->ctx, 0, 5, sv);
    ID3D11DeviceContext1_PSSetConstantBuffers(g->ctx, 0, 1, &g->cb[i]);
    ID3D11DeviceContext1_PSSetShader(g->ctx, g->ps[i], NULL, 0);
    ID3D11DeviceContext1_Draw(g->ctx, 3, 0);
}

int gpu_draw(gpu_t *g, const uint32_t *pic, int w, int h, int x, int y, int ow, int oh, int level)
{
    if (w < 1 || h < 1 || ow < 1 || oh < 1 || (!pic && (g->w != w || g->h != h))) return 0;
    if (!size_set(g, w, h)) return 0;
    int chain = level == GPU_CONTOURS ? LIGHT : ALL;
    int bw = ow < w * 4 ? ow : w * 4, bh = oh < h * 4 ? oh : h * 4;
    int big = level == GPU_ALL4 && (bw < ow || bh < oh);
    if (big && !tex_make(g, BIG, bw, bh)) return 0;
    ID3D11RenderTargetView *win = NULL;        /* what SDL draws into: the window */
    ID3D11DeviceContext1_OMGetRenderTargets(g->ctx, 1, &win, NULL);
    if (!win) return 0;
    if (pic && (!g->made || memcmp(pic, g->last, (size_t)w * h * 4))) {
        g->made = 0;
        if (!upload(g, pic)) { RELEASE(win); return 0; }
    }
    ID3DDeviceContextState *sdl = NULL, *was = NULL;
    ID3D11DeviceContext1_SwapDeviceContextState(g->ctx, g->mine, &sdl);
    int t = g->qput % NTIME, timed = g->made != chain && g->qd[t] && !g->qlevel[t];
    if (timed) {
        ID3D11DeviceContext1_Begin(g->ctx, (ID3D11Asynchronous *)g->qd[t]);
        ID3D11DeviceContext1_End(g->ctx, (ID3D11Asynchronous *)g->q0[t]);
    }
    for (int i = 0; i < NPASS; i++) {
        if (!(passes[i].chain & chain)) continue;
        if (passes[i].out[0] != WINDOW) { if (g->made != chain) draw(g, i, NULL, 0, 0, 0, 0); }
        else if (big) draw(g, i, NULL, 0, 0, bw, bh);
        else draw(g, i, win, x, y, ow, oh);
    }
    if (big) draw(g, NPASS - 1, win, x, y, ow, oh);
    if (timed) {
        ID3D11DeviceContext1_End(g->ctx, (ID3D11Asynchronous *)g->q1[t]);
        ID3D11DeviceContext1_End(g->ctx, (ID3D11Asynchronous *)g->qd[t]);
        g->qlevel[t] = level;
        g->qput++;
    }
    g->made = chain;
    /* nothing of the window may stay held: SDL could not change its size */
    ID3D11DeviceContext1_OMSetRenderTargets(g->ctx, 0, NULL, NULL);
    ID3D11DeviceContext1_SwapDeviceContextState(g->ctx, sdl, &was);
    RELEASE(was); RELEASE(sdl); RELEASE(win);
    return 1;
}

double gpu_time(gpu_t *g, int *level)
{
    int t = g->qget % NTIME;
    if (g->qget == g->qput || !g->qlevel[t]) return -1;
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
    UINT64 a, b;
    if (ID3D11DeviceContext1_GetData(g->ctx, (ID3D11Asynchronous *)g->qd[t], &dj, sizeof dj, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
        ID3D11DeviceContext1_GetData(g->ctx, (ID3D11Asynchronous *)g->q0[t], &a, sizeof a, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
        ID3D11DeviceContext1_GetData(g->ctx, (ID3D11Asynchronous *)g->q1[t], &b, sizeof b, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return -1;
    *level = g->qlevel[t];
    g->qlevel[t] = 0;
    g->qget++;
    return dj.Disjoint || !dj.Frequency || b < a ? 0 : (double)(b - a) * 1000 / dj.Frequency;
}

void gpu_close(gpu_t *g)
{
    if (!g) return;
    for (int i = 0; i < NTIME; i++) { RELEASE(g->qd[i]); RELEASE(g->q0[i]); RELEASE(g->q1[i]); }
    for (int i = 0; i < NTEX; i++) tex_free(&g->tex[i]);
    for (int i = 0; i < NPASS; i++) { RELEASE(g->ps[i]); RELEASE(g->cb[i]); }
    RELEASE(g->smp[0]); RELEASE(g->smp[1]);
    RELEASE(g->vs); RELEASE(g->mine); RELEASE(g->ctx); RELEASE(g->dev);
    free(g->last);
    free(g);
}

/* every pass drawn once, on a small picture of noise: the driver compiles a
 * shader at its first drawing, half a second for them all, and a game would
 * stop for it */
static int warm_up(gpu_t *g)
{
    enum { N = 32 };
    uint32_t pic[N * N], r = 1;
    for (int i = 0; i < N * N; i++) { r = r * 1103515245 + 12345; pic[i] = r >> 8 & (i & 1 ? 0xFFFFFF : 0x3F3F3F); }
    if (!size_set(g, N, N) || !tex_make(g, BIG, N * 4, N * 4)) return 0;
    tex_t end = g->tex[BIG];                   /* it stands for the window */
    memset(&g->tex[BIG], 0, sizeof end);
    ID3DDeviceContextState *sdl = NULL, *was = NULL;
    int ok = tex_make(g, BIG, N * 4, N * 4) && upload(g, pic);
    if (ok) {
        ID3D11DeviceContext1_SwapDeviceContextState(g->ctx, g->mine, &sdl);
        /* our state, once for all: the rest is as Direct3D starts it */
        ID3D11DeviceContext1_IASetPrimitiveTopology(g->ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext1_VSSetShader(g->ctx, g->vs, NULL, 0);
        ID3D11DeviceContext1_PSSetSamplers(g->ctx, 0, 2, g->smp);
        for (int i = 0; i < NPASS; i++) draw(g, i, i == NPASS - 1 ? end.rtv : NULL, 0, 0, N * 4, N * 4);
        ID3D11DeviceContext1_OMSetRenderTargets(g->ctx, 0, NULL, NULL);
        ID3D11Query *q = NULL;                 /* and waited for */
        D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 };
        if (SUCCEEDED(ID3D11Device1_CreateQuery(g->dev, &qd, &q))) {
            ID3D11DeviceContext1_End(g->ctx, (ID3D11Asynchronous *)q);
            for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < 5000; Sleep(1)) {
                BOOL done = FALSE;
                HRESULT hr = ID3D11DeviceContext1_GetData(g->ctx, (ID3D11Asynchronous *)q, &done, sizeof done, 0);
                if (FAILED(hr)) { ok = 0; break; }
                if (hr == S_OK && done) break;
            }
            RELEASE(q);
        }
        ID3D11DeviceContext1_SwapDeviceContextState(g->ctx, sdl, &was);
        RELEASE(was); RELEASE(sdl);
    }
    tex_free(&end);
    g->made = 0;
    return ok;
}

gpu_t *gpu_open(void *vdev)
{
    ID3D11Device *dev = vdev;
    gpu_t *g = dev && ID3D11Device_GetFeatureLevel(dev) >= D3D_FEATURE_LEVEL_11_0 ? calloc(1, sizeof *g) : NULL;
    if (!g) { RELEASE(dev); return NULL; }
    ID3D11DeviceContext *c = NULL;
    ID3D11Device_GetImmediateContext(dev, &c);
    int ok = c && SUCCEEDED(ID3D11Device_QueryInterface(dev, &iid_device1, (void **)&g->dev)) &&
             SUCCEEDED(ID3D11DeviceContext_QueryInterface(c, &iid_context1, (void **)&g->ctx));
    RELEASE(c);
    D3D_FEATURE_LEVEL lv = D3D_FEATURE_LEVEL_11_0;
    if (ok) ok = SUCCEEDED(ID3D11Device1_CreateDeviceContextState(g->dev,
        ID3D11Device_GetCreationFlags(dev) & D3D11_CREATE_DEVICE_SINGLETHREADED ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0,
        &lv, 1, D3D11_SDK_VERSION, &iid_device1, NULL, &g->mine));
    if (ok) ok = SUCCEEDED(ID3D11Device1_CreateVertexShader(g->dev, sh_vs, sizeof sh_vs, NULL, &g->vs));
    D3D11_BUFFER_DESC bd = { .ByteWidth = sizeof(params_t), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER };
    for (int i = 0; i < NPASS && ok; i++)
        ok = SUCCEEDED(ID3D11Device1_CreatePixelShader(g->dev, passes[i].code, passes[i].size, NULL, &g->ps[i])) &&
             SUCCEEDED(ID3D11Device1_CreateBuffer(g->dev, &bd, NULL, &g->cb[i]));
    for (int i = 0; i < 2 && ok; i++) {
        D3D11_SAMPLER_DESC sd = { .Filter = i ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT,
            .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX };
        ok = SUCCEEDED(ID3D11Device1_CreateSamplerState(g->dev, &sd, &g->smp[i]));
    }
    for (int i = 0; i < NTIME && ok; i++) {    /* without them the time is not known: no harm */
        D3D11_QUERY_DESC dj = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, ts = { D3D11_QUERY_TIMESTAMP, 0 };
        if (FAILED(ID3D11Device1_CreateQuery(g->dev, &ts, &g->q0[i])) || FAILED(ID3D11Device1_CreateQuery(g->dev, &ts, &g->q1[i])) ||
            FAILED(ID3D11Device1_CreateQuery(g->dev, &dj, &g->qd[i]))) RELEASE(g->qd[i]);
    }
    RELEASE(dev);
    if (!ok || !warm_up(g)) { gpu_close(g); return NULL; }
    return g;
}
