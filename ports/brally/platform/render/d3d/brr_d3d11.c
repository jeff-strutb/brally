/* brr_d3d11.c: the renderer backend on Direct3D 11 (Windows, where Direct3D
 * 12 is missing: brr_d3d.c chooses).
 *
 * The Vulkan backend's design: the game's frame is drawn into an offscreen
 * colour and depth target at the window's size, the Glide combiners, alpha
 * test, table fog and W-buffer precision evaluated in the pixel shader
 * (brr_hlsl.h), blending and depth as fixed-function state, and the finished
 * frame copied to the swapchain's buffer (scaled sharp bilinear when the two
 * differ).
 *
 * A frame is recorded, then replayed at the present. The game hands over a
 * triangle at a time; consecutive triangles under one state are one draw,
 * their vertices one array, their state one entry of the frame's uniforms.
 * The screen map (brr_xf) is known only when the frame ends, so the frame's
 * draws go to the device then: all the vertices in one upload, the map in
 * another, then the draws, clears and LFB writes in order, binding only what
 * changed. The swapchain is DXGI's flip model where Windows has it. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define CINTERFACE
#include <windows.h>
#include <initguid.h>                  /* (the interfaces' IDs defined here: no dxguid) */
#include <d3d11.h>
#include <dxgi1_2.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brr.h"
#include "brr_png.h"
#include "host.h"
#include "d3d/brr_d3d_api.h"
#include "d3d/brr_hlsl.h"
#include "d3d/d3d_common.h"
#include "brr_rec.h"

typedef BrrV V;

#define TEX_MAX 4096

typedef struct dtex { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; } dtex;

static ID3D11Device        *s_dev;
static ID3D11DeviceContext *s_ctx;
static IDXGISwapChain      *s_swap;
static ID3D11Texture2D     *s_bb;                   /* the swapchain's buffer */
static ID3D11RenderTargetView *s_bb_rtv;
static int                  s_swap_w, s_swap_h, s_flip;
static void                *s_hwnd;
static int                  s_offscreen;            /* BR_VCLOCK: never wait for the display */

static int s_w, s_h;                                /* the game's frame, Glide's coordinates */
static int s_rw, s_rh;                              /* the targets: the window's pixels */
static ID3D11Texture2D        *s_col, *s_dep, *s_read;
static ID3D11RenderTargetView *s_col_rtv;
static ID3D11ShaderResourceView *s_col_srv;
static ID3D11DepthStencilView *s_dep_dsv;

static ID3D11VertexShader *s_vs, *s_vs_sharp;
static ID3D11PixelShader  *s_ps, *s_ps_sharp, *s_ps_clear;
static ID3D11InputLayout  *s_layout;
static ID3D11Buffer       *s_vb, *s_cb, *s_cb_clear, *s_xt;
static ID3D11ShaderResourceView *s_xt_srv;
static UINT                s_vb_cap;            /* vertices s_vb holds */
static ID3D11RasterizerState *s_rast;
static ID3D11SamplerState *s_smp[2][2][2];
static ID3D11BlendState   *s_blend[16][16], *s_blend_none, *s_blend_nocolour;
static ID3D11DepthStencilState *s_depth[2][8][2], *s_depth_always[2];

static dtex s_tex[TEX_MAX], s_white;
static uint32_t s_next_id = 1;

static float s_xt_tab[BRR_XF_MAX][4];
static int   s_xt_n;

static unsigned long s_frame;
static long  s_shot_frame = -1;
static char  s_shot_path[1024];
static uint8_t *s_last;                             /* the frame last presented, BGRA (brr_shot) */
static int   s_last_w, s_last_h, s_want_read;

#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

/* textures replaced or freed while the frame refers to them: released after
 * its replay */
static IUnknown **s_dead;
static int     s_ndead, s_capdead;

static void retire(IUnknown *p)
{
    if (!p)
        return;
    if (s_ndead == s_capdead) {
        int c = s_capdead ? s_capdead * 2 : 256;
        IUnknown **q = (IUnknown **)realloc(s_dead, (size_t)c * sizeof *q);
        if (!q) {
            IUnknown_Release(p);                    /* (no room: the frame may draw it black) */
            return;
        }
        s_dead = q;
        s_capdead = c;
    }
    s_dead[s_ndead++] = p;
}

/* ---- textures ------------------------------------------------------------------------- */
static int tex_make(dtex *t, const uint8_t *rgba, int w, int h, DXGI_FORMAT fmt)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_SUBRESOURCE_DATA sd;
    memset(t, 0, sizeof *t);
    memset(&d, 0, sizeof d);
    d.Width = (UINT)w;
    d.Height = (UINT)h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = fmt;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = rgba;
    sd.SysMemPitch = (UINT)w * 4;
    sd.SysMemSlicePitch = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(s_dev, &d, &sd, &t->tex)))
        return 0;
    if (FAILED(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)t->tex, NULL, &t->srv))) {
        REL(t->tex);
        return 0;
    }
    return 1;
}

static void tex_retire(dtex *t)
{
    retire((IUnknown *)t->srv);
    retire((IUnknown *)t->tex);
    t->srv = NULL;
    t->tex = NULL;
}

static uint32_t d11_texture(uint32_t tid, const uint8_t *rgba, int w, int h)
{
    if (tid == 0) {
        for (tid = s_next_id; tid < TEX_MAX && s_tex[tid].tex; tid++)
            ;
        if (tid >= TEX_MAX)
            for (tid = 1; tid < TEX_MAX && s_tex[tid].tex; tid++)
                ;
        if (tid >= TEX_MAX)
            return 0;
        s_next_id = tid + 1;
    }
    if (tid >= TEX_MAX || w <= 0 || h <= 0)
        return 0;
    brrec_batch_end();
    tex_retire(&s_tex[tid]);
    if (!tex_make(&s_tex[tid], rgba, w, h, DXGI_FORMAT_R8G8B8A8_UNORM))
        return 0;
    return tid;
}

static void d11_texture_free(uint32_t tid)
{
    if (tid && tid < TEX_MAX) {
        brrec_batch_end();
        tex_retire(&s_tex[tid]);
        if (tid < s_next_id)
            s_next_id = tid;
    }
}

/* ---- fixed-function state, made on first use --------------------------------------------- */
static D3D11_BLEND bf(int k, int src)
{
    switch (k) {
    case 0:   return D3D11_BLEND_ZERO;
    case 1:   return D3D11_BLEND_SRC_ALPHA;
    case 2:   return src ? D3D11_BLEND_DEST_COLOR : D3D11_BLEND_SRC_COLOR;
    case 3:   return D3D11_BLEND_ONE;                   /* no destination alpha: it reads as one */
    case 4:   return D3D11_BLEND_ONE;
    case 5:   return D3D11_BLEND_INV_SRC_ALPHA;
    case 6:   return src ? D3D11_BLEND_INV_DEST_COLOR : D3D11_BLEND_INV_SRC_COLOR;
    case 7:   return D3D11_BLEND_ZERO;
    case 0xF: return D3D11_BLEND_ZERO;                  /* min(src alpha, 1 - dst alpha), dst alpha one */
    default:  return D3D11_BLEND_ONE;
    }
}

static ID3D11BlendState *blend_for(int src, int dst)
{
    ID3D11BlendState **pp;
    D3D11_BLEND_DESC d;
    src &= 15;
    dst &= 15;
    pp = &s_blend[src][dst];
    if (*pp)
        return *pp;
    memset(&d, 0, sizeof d);
    d.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN |
                                              D3D11_COLOR_WRITE_ENABLE_BLUE;
    if (!(src == 4 && dst == 0)) {
        d.RenderTarget[0].BlendEnable = TRUE;
        d.RenderTarget[0].SrcBlend = bf(src, 1);
        d.RenderTarget[0].DestBlend = bf(dst, 0);
        d.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        d.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        d.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        d.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    }
    if (FAILED(ID3D11Device_CreateBlendState(s_dev, &d, pp)))
        *pp = NULL;
    return *pp;
}

static ID3D11DepthStencilState *depth_for(int on, int fn, int write)
{
    static const D3D11_COMPARISON_FUNC k_cmp[8] = {
        D3D11_COMPARISON_NEVER, D3D11_COMPARISON_LESS, D3D11_COMPARISON_EQUAL, D3D11_COMPARISON_LESS_EQUAL,
        D3D11_COMPARISON_GREATER, D3D11_COMPARISON_NOT_EQUAL, D3D11_COMPARISON_GREATER_EQUAL, D3D11_COMPARISON_ALWAYS,
    };
    ID3D11DepthStencilState **pp;
    D3D11_DEPTH_STENCIL_DESC d;
    on = on != 0;
    fn &= 7;
    write = write != 0;
    pp = &s_depth[on][fn][write];
    if (*pp)
        return *pp;
    memset(&d, 0, sizeof d);
    d.DepthEnable = on;
    d.DepthWriteMask = on && write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    d.DepthFunc = on ? k_cmp[fn] : D3D11_COMPARISON_ALWAYS;
    if (FAILED(ID3D11Device_CreateDepthStencilState(s_dev, &d, pp)))
        *pp = NULL;
    return *pp;
}

/* ---- the targets ------------------------------------------------------------------------ */
static void targets_free(void)
{
    REL(s_col_rtv);
    REL(s_col_srv);
    REL(s_dep_dsv);
    REL(s_col);
    REL(s_dep);
    REL(s_read);
}

static int targets_make(void)
{
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof d);
    d.Width = (UINT)s_rw;
    d.Height = (UINT)s_rh;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &s_col)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)s_col, NULL, &s_col_rtv)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_col, NULL, &s_col_srv)))
        return 0;
    d.Format = DXGI_FORMAT_D32_FLOAT;
    d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &s_dep)) ||
        FAILED(ID3D11Device_CreateDepthStencilView(s_dev, (ID3D11Resource *)s_dep, NULL, &s_dep_dsv)))
        return 0;
    {
        const float black[4] = { 0, 0, 0, 1 };
        ID3D11DeviceContext_ClearRenderTargetView(s_ctx, s_col_rtv, black);
        ID3D11DeviceContext_ClearDepthStencilView(s_ctx, s_dep_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    }
    return 1;
}

static void targets_resize(int w, int h)
{
    targets_free();
    s_rw = w;
    s_rh = h;
    if (!targets_make())
        fprintf(stderr, "brr: d3d11 targets %dx%d failed\n", w, h);
}

/* ---- the swapchain --------------------------------------------------------------------- */
static void swap_buffers_free(void)
{
    REL(s_bb_rtv);
    REL(s_bb);
}

static int swap_buffers_get(void)
{
    if (FAILED(IDXGISwapChain_GetBuffer(s_swap, 0, &IID_ID3D11Texture2D, (void **)&s_bb)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)s_bb, NULL, &s_bb_rtv))) {
        swap_buffers_free();
        return 0;
    }
    return 1;
}

static int swap_make(void)
{
    IDXGIDevice *xd = NULL;
    IDXGIAdapter *ad = NULL;
    IDXGIFactory2 *f2 = NULL;
    IDXGIFactory *f = NULL;
    int w, h, ok = 0;
    if (!s_hwnd || !d3dc_window_drawable(s_hwnd))
        return 0;
    d3dc_client_size(s_hwnd, &w, &h);
    if (FAILED(ID3D11Device_QueryInterface(s_dev, &IID_IDXGIDevice, (void **)&xd)) ||
        FAILED(IDXGIDevice_GetAdapter(xd, &ad)) ||
        FAILED(IDXGIAdapter_GetParent(ad, &IID_IDXGIFactory, (void **)&f)))
        goto out;
    {
        IDXGIDevice1 *x1 = NULL;
        if (SUCCEEDED(IDXGIDevice_QueryInterface(xd, &IID_IDXGIDevice1, (void **)&x1))) {
            IDXGIDevice1_SetMaximumFrameLatency(x1, 2);
            IDXGIDevice1_Release(x1);
        }
    }
    if (SUCCEEDED(IDXGIFactory_QueryInterface(f, &IID_IDXGIFactory2, (void **)&f2))) {
        DXGI_SWAP_CHAIN_DESC1 d;
        IDXGISwapChain1 *sc1 = NULL;
        memset(&d, 0, sizeof d);
        d.Width = (UINT)w;
        d.Height = (UINT)h;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 2;
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (SUCCEEDED(IDXGIFactory2_CreateSwapChainForHwnd(f2, (IUnknown *)s_dev, (HWND)s_hwnd, &d, NULL, NULL, &sc1))) {
            s_swap = (IDXGISwapChain *)sc1;
            s_flip = 1;
        }
    }
    if (!s_swap) {                                  /* (before Windows 10: the blit model) */
        DXGI_SWAP_CHAIN_DESC d;
        memset(&d, 0, sizeof d);
        d.BufferDesc.Width = (UINT)w;
        d.BufferDesc.Height = (UINT)h;
        d.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 1;
        d.OutputWindow = (HWND)s_hwnd;
        d.Windowed = TRUE;
        d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        if (FAILED(IDXGIFactory_CreateSwapChain(f, (IUnknown *)s_dev, &d, &s_swap)))
            goto out;
        s_flip = 0;
    }
    IDXGIFactory_MakeWindowAssociation(f, (HWND)s_hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    s_swap_w = w;
    s_swap_h = h;
    ok = swap_buffers_get();
    if (!ok)
        REL(s_swap);
out:
    REL(f2);
    REL(f);
    REL(ad);
    REL(xd);
    return ok;
}

/* the swapchain follows the window's client area */
static void swap_follow(void)
{
    int w, h;
    if (!s_swap)
        return;
    d3dc_client_size(s_hwnd, &w, &h);
    if (w <= 0 || h <= 0 || (w == s_swap_w && h == s_swap_h))
        return;
    swap_buffers_free();
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
    ID3D11DeviceContext_Flush(s_ctx);
    if (FAILED(IDXGISwapChain_ResizeBuffers(s_swap, 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0)) ||
        !swap_buffers_get()) {
        swap_buffers_free();
        REL(s_swap);
        return;
    }
    s_swap_w = w;
    s_swap_h = h;
}

/* ---- start-up ------------------------------------------------------------------------- */
static int shader_vs(const char *entry, ID3D11VertexShader **vs, int layout)
{
    size_t n = 0;
    void *b = d3dc_compile(k_brr_hlsl, entry, "vs_5_0", &n);
    int ok;
    if (!b)
        return 0;
    ok = SUCCEEDED(ID3D11Device_CreateVertexShader(s_dev, b, n, NULL, vs));
    if (ok && layout) {
        static const D3D11_INPUT_ELEMENT_DESC el[5] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "DEPTH", 0, DXGI_FORMAT_R32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "OOW", 0, DXGI_FORMAT_R32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        ok = SUCCEEDED(ID3D11Device_CreateInputLayout(s_dev, el, 5, b, n, &s_layout));
    }
    free(b);
    return ok;
}

static int shader_ps(const char *src, const char *entry, ID3D11PixelShader **ps)
{
    size_t n = 0;
    void *b = d3dc_compile(src, entry, "ps_5_0", &n);
    int ok;
    if (!b)
        return 0;
    ok = SUCCEEDED(ID3D11Device_CreatePixelShader(s_dev, b, n, NULL, ps));
    free(b);
    return ok;
}

/* a clear over part of the target: a triangle over the viewport (the clear's
 * rectangle) writing its colour and depth, the writes masked to what it clears */
static const char k_clear_hlsl[] =
    "cbuffer C : register(b1) { float4 ccol; float cdepth; float3 cpad; };\n"
    "struct PO { float4 col : SV_Target; float depth : SV_Depth; };\n"
    "PO ps_clear(float4 pos : SV_Position) { PO o; o.col = ccol; o.depth = cdepth; return o; }\n";

static int buffer(UINT size, UINT bind, UINT misc, UINT stride, ID3D11Buffer **b)
{
    D3D11_BUFFER_DESC d;
    memset(&d, 0, sizeof d);
    d.ByteWidth = size;
    d.Usage = D3D11_USAGE_DYNAMIC;
    d.BindFlags = bind;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    d.MiscFlags = misc;
    d.StructureByteStride = stride;
    return SUCCEEDED(ID3D11Device_CreateBuffer(s_dev, &d, NULL, b));
}

static void xt_identity(void)
{
    int i;
    for (i = 0; i < BRR_XF_MAX; i++) {
        s_xt_tab[i][0] = 2.0f / s_w;  s_xt_tab[i][1] = -1;
        s_xt_tab[i][2] = -2.0f / s_h; s_xt_tab[i][3] = 1;
    }
    s_xt_n = BRR_XF_MAX;
}

static int make_state(void)
{
    D3D11_RASTERIZER_DESC rd;
    D3D11_SHADER_RESOURCE_VIEW_DESC sv;
    D3D11_BLEND_DESC bd;
    int f, cs, ct, w;
    static const uint8_t white[4] = { 255, 255, 255, 255 };

    if (!shader_vs("vs_main", &s_vs, 1) || !shader_vs("vs_sharp", &s_vs_sharp, 0) ||
        !shader_ps(k_brr_hlsl, "ps_main", &s_ps) || !shader_ps(k_brr_hlsl, "ps_sharp", &s_ps_sharp) ||
        !shader_ps(k_clear_hlsl, "ps_clear", &s_ps_clear))
        return 0;
    if (!buffer(sizeof(BrrU), D3D11_BIND_CONSTANT_BUFFER, 0, 0, &s_cb) ||
        !buffer(32, D3D11_BIND_CONSTANT_BUFFER, 0, 0, &s_cb_clear) ||
        !buffer(BRR_XF_MAX * 16, D3D11_BIND_SHADER_RESOURCE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16, &s_xt))
        return 0;
    memset(&sv, 0, sizeof sv);
    sv.Format = DXGI_FORMAT_UNKNOWN;
    sv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    sv.Buffer.FirstElement = 0;
    sv.Buffer.NumElements = BRR_XF_MAX;
    if (FAILED(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_xt, &sv, &s_xt_srv)))
        return 0;
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = TRUE;
    if (FAILED(ID3D11Device_CreateRasterizerState(s_dev, &rd, &s_rast)))
        return 0;
    for (f = 0; f < 2; f++)
        for (cs = 0; cs < 2; cs++)
            for (ct = 0; ct < 2; ct++) {
                D3D11_SAMPLER_DESC sd;
                memset(&sd, 0, sizeof sd);
                sd.Filter = f ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
                sd.AddressU = cs ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
                sd.AddressV = ct ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
                sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
                sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
                sd.MaxLOD = 0.25f;
                if (FAILED(ID3D11Device_CreateSamplerState(s_dev, &sd, &s_smp[f][cs][ct])))
                    return 0;
            }
    for (w = 0; w < 2; w++) {                       /* (the clears: colour masked off, or not) */
        memset(&bd, 0, sizeof bd);
        bd.RenderTarget[0].RenderTargetWriteMask = w ? D3D11_COLOR_WRITE_ENABLE_ALL : 0;
        if (FAILED(ID3D11Device_CreateBlendState(s_dev, &bd, w ? &s_blend_none : &s_blend_nocolour)))
            return 0;
    }
    for (w = 0; w < 2; w++) {
        D3D11_DEPTH_STENCIL_DESC dd;
        memset(&dd, 0, sizeof dd);
        dd.DepthEnable = w;
        dd.DepthWriteMask = w ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
        if (FAILED(ID3D11Device_CreateDepthStencilState(s_dev, &dd, &s_depth_always[w])))
            return 0;
    }
    return tex_make(&s_white, white, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
}

static int d11_open(int width, int height)
{
    static const D3D_FEATURE_LEVEL fl[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL got;
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr;

    if (s_dev) {
        /* Glide opened again (the game back in front, a new resolution): the
         * device and the window's swapchain stay; the frame takes the new size */
        s_w = width;
        s_h = height;
        xt_identity();
        if (!s_swap && (width != s_rw || height != s_rh))
            targets_resize(width, height);
        return 1;
    }
    s_w = s_rw = width;
    s_h = s_rh = height;
    s_offscreen = getenv("BR_VCLOCK") != NULL;
    if (getenv("D3D_DEBUG"))
        flags |= D3D11_CREATE_DEVICE_DEBUG;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, fl, 2, D3D11_SDK_VERSION, &s_dev, &got, &s_ctx);
    if (hr == E_INVALIDARG)                         /* (no 11_1 runtime: Windows 7) */
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, fl + 1, 1, D3D11_SDK_VERSION, &s_dev, &got,
                               &s_ctx);
    if (FAILED(hr)) {
        s_dev = NULL;
        s_ctx = NULL;
        return 0;
    }
    xt_identity();
    if (!make_state() || !targets_make()) {
        fprintf(stderr, "brr: d3d11 set-up failed\n");
        return 0;
    }
    s_hwnd = s_offscreen ? NULL : host_window_handle();
    if (s_hwnd && swap_make())
        targets_resize(s_swap_w, s_swap_h);
    {
        const char *e = getenv("BR_SHOT");
        if (e && sscanf(e, "%ld:%1023s", &s_shot_frame, s_shot_path) != 2)
            s_shot_frame = -1;
    }
    fprintf(stderr, "brr: d3d11 renderer %dx%d (%s swapchain)\n", s_w, s_h, s_flip ? "flip" : "blit");
    return 1;
}

static void d11_close(void)
{
    if (s_ctx) {
        ID3D11DeviceContext_ClearState(s_ctx);
        ID3D11DeviceContext_Flush(s_ctx);
    }
}

/* ---- recording -------------------------------------------------------------------------- */
static void d11_draw(const brr_state *st, const brr_vertex *v, int n)
{
    const dtex *t = st->texture && st->texture < TEX_MAX && s_tex[st->texture].srv ? &s_tex[st->texture] : &s_white;
    brrec_draw(st, v, n, s_w, s_h, s_rw, s_rh, (uintptr_t)t->srv);
}

static void d11_clear(uint32_t argb, float depth, int colour, int depthbuf, const brr_state *clip)
{
    brrec_clear(argb, depth, colour, depthbuf, clip, s_rw, s_rh);
}

static void d11_lfb_write(int x, int y, int w, int h, const uint16_t *p, int stride, const int d[4])
{
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > s_w || y + h > s_h)
        return;
    if (d[0] != x || d[1] != y || d[2] != x + w || d[3] != y + h) {
        /* placed anywhere but its own pixels: a texture of its own, drawn over
         * target rectangle d sharp bilinear */
        dtex t;
        size_t at = brrec_pixels(w, h, p, stride);
        int ok = at != (size_t)-1 && tex_make(&t, brrec.px + at, w, h, DXGI_FORMAT_B8G8R8A8_UNORM);
        if (at != (size_t)-1)
            brrec.npx = at;                          /* (its pixels are the texture's now) */
        if (!ok)
            return;
        brrec_lfb_scaled(d, (uintptr_t)t.srv);
        tex_retire(&t);                             /* released once the frame is replayed */
        return;
    }
    brrec_lfb(x, y, w, h, p, stride);
}

static void d11_target(int *w, int *h)
{
    *w = s_rw;
    *h = s_rh;
}

static void d11_xf(const float (*t)[4], int n)
{
    if (n > BRR_XF_MAX)
        n = BRR_XF_MAX;
    memcpy(s_xt_tab, t, (size_t)n * 16);
    if (n > s_xt_n)
        s_xt_n = n;
}

/* ---- the replay --------------------------------------------------------------------------- */
static void viewport(float x, float y, float w, float h)
{
    D3D11_VIEWPORT v;
    v.TopLeftX = x;
    v.TopLeftY = y;
    v.Width = w;
    v.Height = h;
    v.MinDepth = 0;
    v.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &v);
}

static int upload(ID3D11Buffer *b, const void *p, size_t n)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return 0;
    memcpy(m.pData, p, n);
    ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)b, 0);
    return 1;
}

/* the main pipeline's bindings (after a sharp or clear draw changed them) */
static void bind_main(void)
{
    UINT stride = sizeof(V), off = 0;
    ID3D11DeviceContext_IASetInputLayout(s_ctx, s_layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetVertexBuffers(s_ctx, 0, 1, &s_vb, &stride, &off);
    ID3D11DeviceContext_VSSetShader(s_ctx, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_ctx, s_ps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(s_ctx, 0, 1, &s_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(s_ctx, 0, 1, &s_cb);
    ID3D11DeviceContext_VSSetShaderResources(s_ctx, 1, 1, &s_xt_srv);
    viewport(0, 0, (float)s_rw, (float)s_rh);
}

static void sc_set(const int sc[4])
{
    D3D11_RECT r;
    r.left = sc[0];
    r.top = sc[1];
    r.right = sc[2];
    r.bottom = sc[3];
    ID3D11DeviceContext_RSSetScissorRects(s_ctx, 1, &r);
}

/* a full-target triangle (vs_sharp) over target rectangle x y w h */
static void quad(ID3D11PixelShader *ps, ID3D11BlendState *bl, ID3D11DepthStencilState *ds, int x, int y, int w, int h)
{
    int sc[4];
    sc[0] = x < 0 ? 0 : x;
    sc[1] = y < 0 ? 0 : y;
    sc[2] = x + w;
    sc[3] = y + h;
    ID3D11DeviceContext_VSSetShader(s_ctx, s_vs_sharp, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_ctx, ps, NULL, 0);
    ID3D11DeviceContext_IASetInputLayout(s_ctx, NULL);
    ID3D11DeviceContext_OMSetBlendState(s_ctx, bl, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(s_ctx, ds, 0);
    sc_set(sc);
    viewport((float)x, (float)y, (float)w, (float)h);
    ID3D11DeviceContext_Draw(s_ctx, 3, 0);
}

static void replay(void)
{
    struct {
        uintptr_t tex;
        int smp, src, dst, don, dfn, dw, u;
        int sc[4];
    } b;
    int i;

    if (brrec.nvtx > s_vb_cap) {                     /* the frame's vertices, in one upload */
        REL(s_vb);
        s_vb_cap = brrec.nvtx + brrec.nvtx / 2 + 4096;
        if (!buffer(s_vb_cap * sizeof(V), D3D11_BIND_VERTEX_BUFFER, 0, 0, &s_vb)) {
            s_vb_cap = 0;
            return;
        }
    }
    if (brrec.nvtx && !upload(s_vb, brrec.vtx, (size_t)brrec.nvtx * sizeof(V)))
        return;
    upload(s_xt, s_xt_tab, sizeof s_xt_tab);
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &s_col_rtv, s_dep_dsv);
    ID3D11DeviceContext_RSSetState(s_ctx, s_rast);
    bind_main();
    memset(&b, 0xFF, sizeof b);                     /* (nothing bound yet) */
    for (i = 0; i < brrec.nops; i++) {
        const rec_op *o = &brrec.ops[i];
        switch (o->kind) {
        case REC_DRAW:
            if (!o->count)
                break;
            if (b.u != o->u) {
                upload(s_cb, &brrec.us[o->u], sizeof(BrrU));
                b.u = o->u;
            }
            if (b.tex != o->tex) {
                ID3D11ShaderResourceView *v = (ID3D11ShaderResourceView *)o->tex;
                ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &v);
                b.tex = o->tex;
            }
            if (b.smp != o->smp) {
                ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 1, &s_smp[o->smp >> 2][(o->smp >> 1) & 1][o->smp & 1]);
                b.smp = o->smp;
            }
            if (b.src != o->blend_src || b.dst != o->blend_dst) {
                ID3D11BlendState *bl = blend_for(o->blend_src, o->blend_dst);
                if (!bl)
                    break;
                ID3D11DeviceContext_OMSetBlendState(s_ctx, bl, NULL, 0xFFFFFFFFu);
                b.src = o->blend_src;
                b.dst = o->blend_dst;
            }
            if (b.don != o->depth_on || b.dfn != o->depth_fn || b.dw != o->depth_write) {
                ID3D11DepthStencilState *ds = depth_for(o->depth_on, o->depth_fn, o->depth_write);
                if (!ds)
                    break;
                ID3D11DeviceContext_OMSetDepthStencilState(s_ctx, ds, 0);
                b.don = o->depth_on;
                b.dfn = o->depth_fn;
                b.dw = o->depth_write;
            }
            if (memcmp(b.sc, o->sc, sizeof b.sc)) {
                sc_set(o->sc);
                memcpy(b.sc, o->sc, sizeof b.sc);
            }
            ID3D11DeviceContext_Draw(s_ctx, o->count, o->first);
            break;
        case REC_CLEAR:
            if (o->sc[0] == 0 && o->sc[1] == 0 && o->sc[2] == s_rw && o->sc[3] == s_rh) {
                if (o->colour)
                    ID3D11DeviceContext_ClearRenderTargetView(s_ctx, s_col_rtv, o->rgba);
                if (o->depthbuf)
                    ID3D11DeviceContext_ClearDepthStencilView(s_ctx, s_dep_dsv, D3D11_CLEAR_DEPTH, o->depth, 0);
            } else {                                /* part of it: drawn */
                float c[8];
                memcpy(c, o->rgba, sizeof o->rgba);
                c[4] = o->depth;
                c[5] = c[6] = c[7] = 0;
                upload(s_cb_clear, c, sizeof c);
                ID3D11DeviceContext_PSSetConstantBuffers(s_ctx, 1, 1, &s_cb_clear);
                quad(s_ps_clear, o->colour ? s_blend_none : s_blend_nocolour, s_depth_always[o->depthbuf ? 1 : 0],
                     o->sc[0], o->sc[1], o->sc[2] - o->sc[0], o->sc[3] - o->sc[1]);
                bind_main();
                memset(&b, 0xFF, sizeof b);
            }
            break;
        case REC_LFB: {
            D3D11_BOX box;
            box.left = (UINT)o->x;
            box.top = (UINT)o->y;
            box.front = 0;
            box.right = (UINT)(o->x + o->w);
            box.bottom = (UINT)(o->y + o->h);
            box.back = 1;
            ID3D11DeviceContext_UpdateSubresource(s_ctx, (ID3D11Resource *)s_col, 0, &box, brrec.px + o->px,
                                                  (UINT)o->w * 4, 0);
            break;
        }
        case REC_LFB_SCALED: {
            ID3D11ShaderResourceView *v = (ID3D11ShaderResourceView *)o->tex;
            ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &v);
            ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 1, &s_smp[1][1][1]);
            quad(s_ps_sharp, s_blend_none, s_depth_always[0], o->x, o->y, o->w, o->h);
            bind_main();
            memset(&b, 0xFF, sizeof b);
            break;
        }
        }
    }
}

/* the frame onto the swapchain's buffer: copied when they are one size, else
 * scaled sharp bilinear, letterboxed */
static void to_window(void)
{
    if (s_rw == s_swap_w && s_rh == s_swap_h) {
        ID3D11DeviceContext_CopyResource(s_ctx, (ID3D11Resource *)s_bb, (ID3D11Resource *)s_col);
    } else {
        static const float black[4] = { 0, 0, 0, 1 };
        double k = fmin((double)s_swap_w / s_rw, (double)s_swap_h / s_rh);
        float dw = (float)(s_rw * k), dh = (float)(s_rh * k);
        D3D11_RECT r = { 0, 0, s_swap_w, s_swap_h };
        ID3D11ShaderResourceView *none = NULL;
        ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &s_bb_rtv, NULL);
        ID3D11DeviceContext_ClearRenderTargetView(s_ctx, s_bb_rtv, black);
        ID3D11DeviceContext_VSSetShader(s_ctx, s_vs_sharp, NULL, 0);
        ID3D11DeviceContext_PSSetShader(s_ctx, s_ps_sharp, NULL, 0);
        ID3D11DeviceContext_IASetInputLayout(s_ctx, NULL);
        ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &s_col_srv);
        ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 1, &s_smp[1][1][1]);
        ID3D11DeviceContext_OMSetBlendState(s_ctx, s_blend_none, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_OMSetDepthStencilState(s_ctx, s_depth_always[0], 0);
        ID3D11DeviceContext_RSSetScissorRects(s_ctx, 1, &r);
        viewport(((float)s_swap_w - dw) * 0.5f, ((float)s_swap_h - dh) * 0.5f, dw, dh);
        ID3D11DeviceContext_Draw(s_ctx, 3, 0);
        ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &none);
    }
}

/* the frame just drawn, read back (BGRA, top row first) */
static int read_back(void)
{
    D3D11_MAPPED_SUBRESOURCE m;
    int j;
    if (!s_read) {
        D3D11_TEXTURE2D_DESC d;
        memset(&d, 0, sizeof d);
        d.Width = (UINT)s_rw;
        d.Height = (UINT)s_rh;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_STAGING;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &s_read)))
            return 0;
    }
    ID3D11DeviceContext_CopyResource(s_ctx, (ID3D11Resource *)s_read, (ID3D11Resource *)s_col);
    if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_read, 0, D3D11_MAP_READ, 0, &m)))
        return 0;
    if (s_last_w != s_rw || s_last_h != s_rh) {
        free(s_last);
        s_last = (uint8_t *)malloc((size_t)s_rw * (size_t)s_rh * 4);
        s_last_w = s_rw;
        s_last_h = s_rh;
    }
    for (j = 0; s_last && j < s_rh; j++)
        memcpy(s_last + (size_t)j * (size_t)s_rw * 4, (const uint8_t *)m.pData + (size_t)j * m.RowPitch, (size_t)s_rw * 4);
    ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_read, 0);
    return s_last != NULL;
}

static void d11_present(void)
{
    int i, show, want_shot = (long)(s_frame + 1) == s_shot_frame || s_want_read;
    brrec_batch_end();
    replay();
    if (want_shot && read_back() && (long)(s_frame + 1) == s_shot_frame &&
        brr_png_write(s_shot_path, s_last, s_rw, s_rh, s_rw * 4, BRR_PNG_BGRA))
        fprintf(stderr, "brr: frame %ld -> %s\n", s_shot_frame, s_shot_path);
    show = !s_offscreen && s_hwnd && host_window_visible() && d3dc_window_drawable(s_hwnd);
    if (show && !s_swap)
        swap_make();
    if (show && s_swap) {
        HRESULT hr;
        to_window();
        uint64_t t = host_ticks_ns();
        hr = IDXGISwapChain_Present(s_swap, brrec_vsync() ? 1 : 0, 0);
        brrec.ns_swap = host_ticks_ns() - t;
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
            fprintf(stderr, "brr: d3d11 device lost (0x%08lx)\n", (unsigned long)hr);
    }
    /* the frame's record, done with */
    for (i = 0; i < s_ndead; i++)
        IUnknown_Release(s_dead[i]);
    s_ndead = 0;
    brrec_reset();
    s_frame++;
    if (s_swap) {                                   /* the next frame at the window's size */
        swap_follow();
        if (s_swap && (s_swap_w != s_rw || s_swap_h != s_rh))
            targets_resize(s_swap_w, s_swap_h);
    }
}

static int d11_shot(const char *path)
{
    if (!s_dev)
        return 0;
    if (brrec.nops) {                                   /* (a frame under way: it goes out first) */
        s_want_read = 1;
        d11_present();
        s_want_read = 0;
        s_frame--;
    } else if (!read_back()) {
        return 0;
    }
    return brr_png_write(path, s_last, s_rw, s_rh, s_rw * 4, BRR_PNG_BGRA);
}

const brr_api brr_d3d11_api = {
    "Direct3D 11",
    d11_open, d11_close, d11_texture, d11_texture_free, d11_clear, d11_draw, d11_lfb_write,
    d11_target, d11_xf, d11_present, d11_shot,
};
