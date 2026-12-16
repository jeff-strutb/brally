/* rdr_d3d11.c: the renderer interface (render/rdr.h) on Direct3D 11, for a
 * Windows PC without Direct3D 12 (rdr_d3d.c chooses; D3D_API=11 asks for it).
 *
 * rdr_d3d12.c's design on the immediate context: the frame drawn offscreen,
 * 4x multisampled with a depth buffer, at the window's resolution; the RDP's
 * combiner, tiles and alpha compare in the pixel shader (rdr_hlsl.h); the
 * blender's modes as blend states; the finished frame resolved and scaled
 * into the window, letterboxed, through the VI's gamma.
 *
 * Consecutive draws under the same state are one draw: vertices are appended
 * to one large dynamic vertex buffer, mapped without overwrite while a draw is
 * gathered and discarded when it wraps, and a draw is issued when the state
 * changes; only what changed is bound. A draw's state goes into a ring of
 * constants bound at an offset (Direct3D 11.1's constant buffer offsets),
 * or, where the driver has none, one constant buffer rewritten per state.
 * Textures are immutable, made with their pixels; the driver keeps a freed
 * one until the GPU is done with it.
 *
 * DXGI's flip model (or, before Windows 8, the discard swap effect),
 * presented at the display's refresh, with the frame-latency waitable object
 * where there is one. Without a window frames are drawn and read back for
 * screenshots, nothing is shown. D3D_DEBUG=1 turns on the debug layer. */
#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>                  /* (the interfaces' IDs defined here: no dxguid) */
#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdr_d3d_api.h"
#include "d3d/d3d_common.h"

#define NBACK     3                                   /* swap chain buffers (flip model) */
#define FMT       DXGI_FORMAT_B8G8R8A8_UNORM
#define DFMT      DXGI_FORMAT_D32_FLOAT
#define SAMPLES   4
#define VTX_RING  (16u << 20)
#define CB_RING   (4u << 20)
#define CB_STRIDE 1024                                /* sizeof(RdrdU) to 256 bytes: 64 constants */
#define NTEX      RDRD_NTEX
#define VSTRIDE   ((UINT)sizeof(RdrVtx))
#define VTX_CAP   (VTX_RING / VSTRIDE * VSTRIDE)

#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

typedef struct tex11 { ID3D11Texture2D *t; ID3D11ShaderResourceView *v; } tex11;

static void                    *s_hwnd;
static ID3D11Device            *s_dev;
static ID3D11DeviceContext     *s_ctx;
static ID3D11DeviceContext1    *s_ctx1;               /* for constant buffer offsets, where there are */
static int                      s_cbofs;
static IDXGIFactory            *s_factory;

static ID3D11VertexShader      *s_vs, *s_bvs;
static ID3D11PixelShader       *s_ps, *s_bps;
static ID3D11InputLayout       *s_il;
static ID3D11BlendState        *s_bs[5];              /* the RDP's four, and opaque with alpha to coverage */
static ID3D11DepthStencilState *s_ds[8], *s_ds_off;  /* [test][write][decal] */
static ID3D11RasterizerState   *s_rs, *s_brs;
static ID3D11SamplerState      *s_lin;

static ID3D11Buffer            *s_vb, *s_cb, *s_bcb;
static uint8_t                 *s_vmap;               /* the vertex buffer while a draw is gathered */
static UINT                     s_vpos, s_cpos;
static int                      s_vdiscard = 1, s_cdiscard = 1;

static tex11                   *s_tex;                /* handle -> texture; [0]: the empty 1x1 */
static int                      s_ntex, s_captex;

static ID3D11Texture2D         *s_ms, *s_dep, *s_color, *s_stage;
static ID3D11RenderTargetView  *s_ms_rtv;
static ID3D11DepthStencilView  *s_dsv;
static ID3D11ShaderResourceView *s_color_srv;
static int                      s_tw, s_th, s_first = 1, s_stage_w, s_stage_h;
static float                    s_fb_w, s_fb_h, s_scale = 1, s_sx = 1, s_sy = 1;
static uint32_t                 s_frames;
static int                      s_rec;

static IDXGISwapChain          *s_swap;
static ID3D11RenderTargetView  *s_bb_rtv;
static int                      s_sw, s_sh;
static UINT                     s_swap_flags;
static HANDLE                   s_waitable;
static int                      s_wait_credit;
static uint32_t                *s_pixels;
static size_t                   s_npixels;

static struct {
    int open, mode, sc[4], h[NTEX];
    UINT first, count;
    RdrdU u;
} s_b;
static RdrdU                    s_un, s_ubound;
static int                      s_ubound_ok, s_mode_bound, s_tab_ok, s_sc_ok;
static int                      s_tab_h[NTEX], s_sc_bound[4];

static int d11_ok(HRESULT hr, const char *what)
{
    if (FAILED(hr))
        fprintf(stderr, "rdr_d3d11: %s: 0x%08lx\n", what, (unsigned long)hr);
    return SUCCEEDED(hr);
}
#define OK(x) d11_ok((x), #x)

/* ---- textures ----------------------------------------------------------------------- */
static int tex_make(tex11 *t, const uint8_t *rgba, int w, int h)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_SUBRESOURCE_DATA sd;
    memset(t, 0, sizeof *t);
    memset(&d, 0, sizeof d);
    d.Width = (UINT)w;
    d.Height = (UINT)h;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = rgba;
    sd.SysMemPitch = (UINT)w * 4;
    sd.SysMemSlicePitch = 0;
    if (!OK(ID3D11Device_CreateTexture2D(s_dev, &d, &sd, &t->t)))
        return 0;
    if (!OK(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)t->t, NULL, &t->v))) {
        REL(t->t);
        return 0;
    }
    return 1;
}

static void flush(void);

static int d11_texture(const uint8_t *rgba, int w, int h)
{
    int i;
    if (!s_dev)
        return 0;
    for (i = 1; i < s_ntex; i++)
        if (!s_tex[i].t)
            break;
    if (i == s_ntex) {
        if (s_ntex == s_captex) {
            s_captex = s_captex ? s_captex * 2 : 256;
            s_tex = (tex11 *)realloc(s_tex, sizeof *s_tex * (size_t)s_captex);
        }
        memset(&s_tex[s_ntex++], 0, sizeof *s_tex);
    }
    return tex_make(&s_tex[i], rgba, w, h) ? i : 0;
}

static void d11_texture_free(int tex)
{
    if (tex <= 0 || tex >= s_ntex || !s_tex[tex].t)
        return;
    flush();                                          /* the gathered draw binds it */
    s_tab_ok = 0;                                     /* (its handle may come back as another texture) */
    REL(s_tex[tex].v);                                /* (the driver keeps it while the GPU reads it) */
    REL(s_tex[tex].t);
}

/* ---- targets ------------------------------------------------------------------------ */
static void targets_destroy(void)
{
    REL(s_ms_rtv);
    REL(s_dsv);
    REL(s_color_srv);
    REL(s_ms);
    REL(s_dep);
    REL(s_color);
}

static int targets_make(int w, int h)
{
    D3D11_TEXTURE2D_DESC d;
    targets_destroy();
    memset(&d, 0, sizeof d);
    d.Width = (UINT)w;
    d.Height = (UINT)h;
    d.MipLevels = d.ArraySize = 1;
    d.Format = FMT;
    d.SampleDesc.Count = SAMPLES;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (!OK(ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &s_ms)) ||
        !OK(ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)s_ms, NULL, &s_ms_rtv)))
        return 0;
    d.Format = DFMT;
    d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (!OK(ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &s_dep)) ||
        !OK(ID3D11Device_CreateDepthStencilView(s_dev, (ID3D11Resource *)s_dep, NULL, &s_dsv)))
        return 0;
    d.Format = FMT;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (!OK(ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &s_color)) ||
        !OK(ID3D11Device_CreateShaderResourceView(s_dev, (ID3D11Resource *)s_color, NULL, &s_color_srv)))
        return 0;
    s_tw = w;
    s_th = h;
    s_first = 1;
    return 1;
}

/* ---- the window ---------------------------------------------------------------------- */
static void swap_destroy(void)
{
    if (!s_swap)
        return;
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
    REL(s_bb_rtv);
    REL(s_swap);
    if (s_waitable)
        CloseHandle(s_waitable);
    s_waitable = NULL;
    s_wait_credit = 0;
}

static int back_get(void)
{
    ID3D11Texture2D *bb = NULL;
    HRESULT hr;
    if (!OK(IDXGISwapChain_GetBuffer(s_swap, 0, &IID_ID3D11Texture2D, (void **)&bb)))
        return 0;
    hr = ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)bb, NULL, &s_bb_rtv);
    REL(bb);
    return d11_ok(hr, "CreateRenderTargetView (swap chain)");
}

static int swap_make(int w, int h)
{
    IDXGIFactory2 *f2 = NULL;
    HRESULT hr = E_FAIL;
    IDXGISwapChain2 *sc2 = NULL;
    if (SUCCEEDED(IDXGIFactory_QueryInterface(s_factory, &IID_IDXGIFactory2, (void **)&f2))) {
        /* the flip model (Windows 10's discard, 8's sequential), else the discard effect */
        static const struct { DXGI_SWAP_EFFECT fx; UINT flags, n; } tries[] = {
            { DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT, NBACK },
            { DXGI_SWAP_EFFECT_FLIP_DISCARD, 0, NBACK },
            { DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT, NBACK },
            { DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 0, NBACK },
            { DXGI_SWAP_EFFECT_DISCARD, 0, 1 },
        };
        unsigned i;
        for (i = 0; i < sizeof tries / sizeof tries[0]; i++) {
            DXGI_SWAP_CHAIN_DESC1 d;
            IDXGISwapChain1 *sc1 = NULL;
            memset(&d, 0, sizeof d);
            d.Width = (UINT)w;
            d.Height = (UINT)h;
            d.Format = FMT;
            d.SampleDesc.Count = 1;
            d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            d.BufferCount = tries[i].n;
            d.Scaling = DXGI_SCALING_STRETCH;
            d.SwapEffect = tries[i].fx;
            d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            d.Flags = tries[i].flags;
            hr = IDXGIFactory2_CreateSwapChainForHwnd(f2, (IUnknown *)s_dev, (HWND)s_hwnd, &d, NULL, NULL, &sc1);
            if (SUCCEEDED(hr)) {
                s_swap = (IDXGISwapChain *)sc1;
                s_swap_flags = d.Flags;
                break;
            }
        }
        REL(f2);
    } else {                                          /* (Windows 7 without its platform update) */
        DXGI_SWAP_CHAIN_DESC d;
        memset(&d, 0, sizeof d);
        d.BufferDesc.Width = (UINT)w;
        d.BufferDesc.Height = (UINT)h;
        d.BufferDesc.Format = FMT;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 1;
        d.OutputWindow = (HWND)s_hwnd;
        d.Windowed = TRUE;
        d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = IDXGIFactory_CreateSwapChain(s_factory, (IUnknown *)s_dev, &d, &s_swap);
        s_swap_flags = 0;
    }
    if (!d11_ok(hr, "CreateSwapChain") || !s_swap)
        return 0;
    IDXGIFactory_MakeWindowAssociation(s_factory, (HWND)s_hwnd, DXGI_MWA_NO_ALT_ENTER);   /* the host's Alt+Enter */
    if ((s_swap_flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) &&
        SUCCEEDED(IDXGISwapChain_QueryInterface(s_swap, &IID_IDXGISwapChain2, (void **)&sc2))) {
        IDXGISwapChain2_SetMaximumFrameLatency(sc2, 2);
        s_waitable = IDXGISwapChain2_GetFrameLatencyWaitableObject(sc2);
        REL(sc2);
    } else {
        IDXGIDevice1 *xd = NULL;
        if (SUCCEEDED(ID3D11Device_QueryInterface(s_dev, &IID_IDXGIDevice1, (void **)&xd))) {
            IDXGIDevice1_SetMaximumFrameLatency(xd, 2);
            REL(xd);
        }
    }
    s_wait_credit = 0;
    s_sw = w;
    s_sh = h;
    if (!back_get()) {
        swap_destroy();
        return 0;
    }
    return 1;
}

static int swap_resize(int w, int h)
{
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 0, NULL, NULL);
    REL(s_bb_rtv);
    if (!OK(IDXGISwapChain_ResizeBuffers(s_swap, 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, s_swap_flags)) ||
        !back_get()) {
        swap_destroy();
        return 0;
    }
    s_sw = w;
    s_sh = h;
    s_wait_credit = 0;
    return 1;
}

/* ---- start-up ------------------------------------------------------------------------- */
static void d11_release_all(void)
{
    int i;
    if (s_ctx) {
        if (s_vmap)
            ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_vb, 0);
        s_vmap = NULL;
        ID3D11DeviceContext_ClearState(s_ctx);
    }
    swap_destroy();
    targets_destroy();
    REL(s_stage);
    for (i = 0; i < s_ntex; i++) {
        REL(s_tex[i].v);
        REL(s_tex[i].t);
    }
    free(s_tex);
    s_tex = NULL;
    s_ntex = s_captex = 0;
    for (i = 0; i < 5; i++)
        REL(s_bs[i]);
    for (i = 0; i < 8; i++)
        REL(s_ds[i]);
    REL(s_ds_off);
    REL(s_rs);
    REL(s_brs);
    REL(s_lin);
    REL(s_vb);
    REL(s_cb);
    REL(s_bcb);
    REL(s_il);
    REL(s_vs);
    REL(s_ps);
    REL(s_bvs);
    REL(s_bps);
    REL(s_factory);
    REL(s_ctx1);
    REL(s_ctx);
    REL(s_dev);
    s_rec = 0;
}

static int make_device(char *gpu, int ngpu)
{
    static const D3D_FEATURE_LEVEL lv[2] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL got;
    D3D11_FEATURE_DATA_D3D11_OPTIONS op;
    IDXGIDevice *xd = NULL;
    IDXGIAdapter *ad = NULL;
    HRESULT hr;
    int k;
    if (getenv("D3D_DEBUG"))
        flags |= D3D11_CREATE_DEVICE_DEBUG;
    for (k = 0; k < 2; k++) {
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, lv, 2, D3D11_SDK_VERSION, &s_dev, &got, &s_ctx);
        if (hr == E_INVALIDARG)                       /* (a runtime without 11.1) */
            hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, lv + 1, 1, D3D11_SDK_VERSION, &s_dev,
                                   &got, &s_ctx);
        if (SUCCEEDED(hr) || !(flags & D3D11_CREATE_DEVICE_DEBUG))
            break;
        flags &= ~(UINT)D3D11_CREATE_DEVICE_DEBUG;    /* (no debug layer installed) */
    }
    if (!d11_ok(hr, "D3D11CreateDevice"))
        return 0;
    if (SUCCEEDED(ID3D11Device_QueryInterface(s_dev, &IID_IDXGIDevice, (void **)&xd))) {
        if (SUCCEEDED(IDXGIDevice_GetAdapter(xd, &ad))) {
            DXGI_ADAPTER_DESC desc;
            if (SUCCEEDED(IDXGIAdapter_GetDesc(ad, &desc)))
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, gpu, ngpu, NULL, NULL);
            IDXGIAdapter_GetParent(ad, &IID_IDXGIFactory, (void **)&s_factory);
            REL(ad);
        }
        REL(xd);
    }
    if (!s_factory)
        return 0;
    memset(&op, 0, sizeof op);
    if (SUCCEEDED(ID3D11Device_CheckFeatureSupport(s_dev, D3D11_FEATURE_D3D11_OPTIONS, &op, sizeof op)) &&
        op.ConstantBufferOffsetting && op.MapNoOverwriteOnDynamicConstantBuffer &&
        SUCCEEDED(ID3D11DeviceContext_QueryInterface(s_ctx, &IID_ID3D11DeviceContext1, (void **)&s_ctx1)))
        s_cbofs = 1;
    return 1;
}

static int make_states(void)
{
    D3D11_BLEND_DESC bd;
    D3D11_DEPTH_STENCIL_DESC dd;
    D3D11_RASTERIZER_DESC rd;
    D3D11_SAMPLER_DESC sd;
    int b, k;
    for (b = 0; b < 5; b++) {
        D3D11_RENDER_TARGET_BLEND_DESC *rt = &bd.RenderTarget[0];
        memset(&bd, 0, sizeof bd);
        bd.AlphaToCoverageEnable = b == 4;
        rt->SrcBlend = rt->SrcBlendAlpha = D3D11_BLEND_ONE;
        rt->DestBlend = rt->DestBlendAlpha = D3D11_BLEND_ZERO;
        rt->BlendOp = rt->BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt->RenderTargetWriteMask = b == RDR_BLEND_MEM ? 0 : D3D11_COLOR_WRITE_ENABLE_ALL;
        if (b == RDR_BLEND_ALPHA || b == RDR_BLEND_ADD) {
            rt->BlendEnable = TRUE;
            rt->SrcBlend = D3D11_BLEND_SRC_ALPHA;
            rt->DestBlend = b == RDR_BLEND_ADD ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
            rt->SrcBlendAlpha = D3D11_BLEND_ZERO;     /* the target's alpha is kept */
            rt->DestBlendAlpha = D3D11_BLEND_ONE;
        }
        if (!OK(ID3D11Device_CreateBlendState(s_dev, &bd, &s_bs[b])))
            return 0;
    }
    for (k = 0; k < 8; k++) {
        int test = (k >> 2) & 1, write = (k >> 1) & 1, decal = k & 1;
        memset(&dd, 0, sizeof dd);
        dd.DepthEnable = TRUE;
        dd.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        dd.DepthFunc = !test ? D3D11_COMPARISON_ALWAYS : decal ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_LESS;
        if (!OK(ID3D11Device_CreateDepthStencilState(s_dev, &dd, &s_ds[k])))
            return 0;
    }
    memset(&dd, 0, sizeof dd);
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    if (!OK(ID3D11Device_CreateDepthStencilState(s_dev, &dd, &s_ds_off)))
        return 0;
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;                    /* the RSP culls */
    rd.DepthClipEnable = FALSE;                       /* the RSP clips on w, not on z */
    rd.ScissorEnable = TRUE;
    rd.MultisampleEnable = TRUE;
    if (!OK(ID3D11Device_CreateRasterizerState(s_dev, &rd, &s_rs)))
        return 0;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = FALSE;
    rd.MultisampleEnable = FALSE;
    if (!OK(ID3D11Device_CreateRasterizerState(s_dev, &rd, &s_brs)))
        return 0;
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;      /* the frame into the window */
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxAnisotropy = 1;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    return OK(ID3D11Device_CreateSamplerState(s_dev, &sd, &s_lin));
}

static int make_buffers(void)
{
    D3D11_BUFFER_DESC bd;
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = VTX_RING;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (!OK(ID3D11Device_CreateBuffer(s_dev, &bd, NULL, &s_vb)))
        return 0;
    bd.ByteWidth = s_cbofs ? CB_RING : CB_STRIDE;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (!OK(ID3D11Device_CreateBuffer(s_dev, &bd, NULL, &s_cb)))
        return 0;
    bd.ByteWidth = 32;                                /* RdrdBlit, to 16 bytes */
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.CPUAccessFlags = 0;
    return OK(ID3D11Device_CreateBuffer(s_dev, &bd, NULL, &s_bcb));
}

static int make_shaders(void)
{
    static const D3D11_INPUT_ELEMENT_DESC ie[3] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(RdrVtx, x), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(RdrVtx, s), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(RdrVtx, r), D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    size_t n[4];
    void *code[4];
    int ok;
    code[0] = d3dc_compile(rdrd_hlsl, "vs_rcp", "vs_5_0", &n[0]);
    code[1] = d3dc_compile(rdrd_hlsl, "ps_rcp", "ps_5_0", &n[1]);
    code[2] = d3dc_compile(rdrd_hlsl, "vs_blit", "vs_5_0", &n[2]);
    code[3] = d3dc_compile(rdrd_hlsl, "ps_blit", "ps_5_0", &n[3]);
    ok = code[0] && code[1] && code[2] && code[3] &&
         OK(ID3D11Device_CreateVertexShader(s_dev, code[0], n[0], NULL, &s_vs)) &&
         OK(ID3D11Device_CreateInputLayout(s_dev, ie, 3, code[0], n[0], &s_il)) &&
         OK(ID3D11Device_CreatePixelShader(s_dev, code[1], n[1], NULL, &s_ps)) &&
         OK(ID3D11Device_CreateVertexShader(s_dev, code[2], n[2], NULL, &s_bvs)) &&
         OK(ID3D11Device_CreatePixelShader(s_dev, code[3], n[3], NULL, &s_bps));
    free(code[0]);
    free(code[1]);
    free(code[2]);
    free(code[3]);
    return ok;
}

static int d11_init(void *hwnd, char *gpu, int ngpu)
{
    static const uint8_t none[4] = { 0, 0, 0, 0 };
    UINT q = 0;
    s_hwnd = hwnd;
    if (!make_device(gpu, ngpu))
        goto fail;
    if (FAILED(ID3D11Device_CheckMultisampleQualityLevels(s_dev, FMT, SAMPLES, &q)) || !q) {
        fprintf(stderr, "rdr_d3d11: %s cannot multisample 4x\n", gpu);
        goto fail;
    }
    if (!make_states() || !make_buffers() || !make_shaders())
        goto fail;
    s_captex = 256;
    s_tex = (tex11 *)calloc((size_t)s_captex, sizeof *s_tex);
    s_ntex = 1;
    if (!tex_make(&s_tex[0], none, 1, 1))             /* handle 0: no texture, reads zero */
        goto fail;
    if (hwnd && d3dc_window_drawable(hwnd)) {
        int w, h;
        d3dc_client_size(hwnd, &w, &h);
        if (!swap_make(w, h))
            goto fail;
    }
    return 1;
fail:
    d11_release_all();
    return 0;
}

/* ---- a frame ------------------------------------------------------------------------------ */
static void d11_frame_begin(float fb_w, float fb_h)
{
    static ID3D11ShaderResourceView *const unbound[1] = { NULL };
    D3D11_VIEWPORT v;
    UINT stride = VSTRIDE, off = 0;
    int tw, th;
    if (!s_dev)
        return;
    if (s_rec)                                        /* (a frame never ended: what it gathered, drawn) */
        flush();
    s_frames++;
    s_fb_w = fb_w;
    s_fb_h = fb_h;
    if (s_waitable && s_wait_credit > 0) {            /* the display at most two frames behind */
        WaitForSingleObjectEx(s_waitable, 1000, TRUE);
        s_wait_credit--;
    }
    rdrd_target_size(s_hwnd, fb_w, fb_h, &tw, &th);
    if (!s_color || tw != s_tw || th != s_th)
        if (!targets_make(tw, th))
            return;
    s_sx = (float)s_tw / fb_w;
    s_sy = (float)s_th / fb_h;
    s_scale = s_sy;
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, unbound);   /* (the frame, which the resolve writes) */
    ID3D11DeviceContext_IASetInputLayout(s_ctx, s_il);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetVertexBuffers(s_ctx, 0, 1, &s_vb, &stride, &off);
    ID3D11DeviceContext_VSSetShader(s_ctx, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_ctx, s_ps, NULL, 0);
    if (!s_cbofs) {
        ID3D11DeviceContext_VSSetConstantBuffers(s_ctx, 0, 1, &s_cb);
        ID3D11DeviceContext_PSSetConstantBuffers(s_ctx, 0, 1, &s_cb);
    }
    ID3D11DeviceContext_RSSetState(s_ctx, s_rs);
    v.TopLeftX = v.TopLeftY = 0;
    v.Width = (float)s_tw;
    v.Height = (float)s_th;
    v.MinDepth = 0;
    v.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &v);
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &s_ms_rtv, s_dsv);
    ID3D11DeviceContext_ClearDepthStencilView(s_ctx, s_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    if (s_first) {                                    /* the frame persists, as the N64's framebuffer does */
        static const float black[4] = { 0, 0, 0, 1 };
        ID3D11DeviceContext_ClearRenderTargetView(s_ctx, s_ms_rtv, black);
        s_first = 0;
    }
    s_b.open = 0;
    s_mode_bound = -1;
    s_ubound_ok = s_tab_ok = s_sc_ok = 0;
    s_rec = 1;
}

/* the gathered draw, issued: the vertex buffer let go, what changed bound */
static void flush(void)
{
    int k;
    if (s_vmap) {
        ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_vb, 0);
        s_vmap = NULL;
    }
    if (!s_b.open)
        return;
    s_b.open = 0;
    if (!s_b.count)
        return;
    if (s_mode_bound != s_b.mode) {
        if (s_mode_bound < 0 || s_mode_bound >> 3 != s_b.mode >> 3)
            ID3D11DeviceContext_OMSetBlendState(s_ctx, s_bs[s_b.mode >> 3], NULL, 0xFFFFFFFFu);
        if (s_mode_bound < 0 || (s_mode_bound & 7) != (s_b.mode & 7))
            ID3D11DeviceContext_OMSetDepthStencilState(s_ctx, s_ds[s_b.mode & 7], 0);
        s_mode_bound = s_b.mode;
    }
    if (!s_ubound_ok || memcmp(&s_ubound, &s_b.u, sizeof s_b.u)) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (s_cbofs) {
            UINT first, num = CB_STRIDE / 16;
            D3D11_MAP how = D3D11_MAP_WRITE_NO_OVERWRITE;
            if (s_cdiscard || s_cpos + CB_STRIDE > CB_RING) {
                how = D3D11_MAP_WRITE_DISCARD;
                s_cpos = 0;
                s_cdiscard = 0;
            }
            if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_cb, 0, how, 0, &m)))
                return;
            memcpy((uint8_t *)m.pData + s_cpos, &s_b.u, sizeof s_b.u);
            ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_cb, 0);
            first = s_cpos / 16;
            ID3D11DeviceContext1_VSSetConstantBuffers1(s_ctx1, 0, 1, &s_cb, &first, &num);
            ID3D11DeviceContext1_PSSetConstantBuffers1(s_ctx1, 0, 1, &s_cb, &first, &num);
            s_cpos += CB_STRIDE;
        } else {
            if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
                return;
            memcpy(m.pData, &s_b.u, sizeof s_b.u);
            ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_cb, 0);
        }
        s_ubound = s_b.u;
        s_ubound_ok = 1;
    }
    if (!s_tab_ok || memcmp(s_tab_h, s_b.h, sizeof s_tab_h)) {
        ID3D11ShaderResourceView *v[NTEX];
        int lo = 0, hi = NTEX - 1;
        if (s_tab_ok) {                               /* only the slots that changed */
            while (lo < NTEX && s_tab_h[lo] == s_b.h[lo])
                lo++;
            while (hi > lo && s_tab_h[hi] == s_b.h[hi])
                hi--;
        }
        for (k = lo; k <= hi; k++)
            v[k] = s_tex[s_b.h[k]].v;
        ID3D11DeviceContext_PSSetShaderResources(s_ctx, (UINT)lo, (UINT)(hi - lo + 1), v + lo);
        memcpy(s_tab_h, s_b.h, sizeof s_tab_h);
        s_tab_ok = 1;
    }
    if (!s_sc_ok || memcmp(s_sc_bound, s_b.sc, sizeof s_sc_bound)) {
        D3D11_RECT r;
        r.left = s_b.sc[0];
        r.top = s_b.sc[1];
        r.right = s_b.sc[2];
        r.bottom = s_b.sc[3];
        ID3D11DeviceContext_RSSetScissorRects(s_ctx, 1, &r);
        memcpy(s_sc_bound, s_b.sc, sizeof s_sc_bound);
        s_sc_ok = 1;
    }
    ID3D11DeviceContext_Draw(s_ctx, s_b.count, s_b.first);
}

static void d11_draw(const RdrState *st, const RdrVtx *v, int n, int depth)
{
    D3D11_MAPPED_SUBRESOURCE m;
    int sc[4], h[NTEX], mode, k;
    UINT bytes = (UINT)n * VSTRIDE;
    if (!s_rec || n <= 0 || bytes > VTX_CAP || !rdrd_scissor(st, s_sx, s_sy, s_tw, s_th, sc))
        return;
    mode = rdrd_mode(st, depth);
    rdrd_handles(st, h);
    for (k = 0; k < NTEX; k++)
        if (h[k] <= 0 || h[k] >= s_ntex || !s_tex[h[k]].v)
            h[k] = 0;
    rdrd_uniforms(st, &s_un, s_scale, s_fb_w, s_fb_h, s_frames);
    if (!s_b.open || s_b.mode != mode || memcmp(s_b.sc, sc, sizeof sc) || memcmp(s_b.h, h, sizeof h) ||
        memcmp(&s_b.u, &s_un, sizeof s_un)) {
        flush();
        s_b.open = 1;
        s_b.mode = mode;
        memcpy(s_b.sc, sc, sizeof sc);
        memcpy(s_b.h, h, sizeof h);
        s_b.u = s_un;
        s_b.first = s_vpos / VSTRIDE;
        s_b.count = 0;
    }
    if (s_vpos + bytes > VTX_CAP) {                   /* the ring wraps: what is gathered drawn, then on */
        flush();
        s_b.open = 1;
        s_b.first = 0;
        s_b.count = 0;
        s_vpos = 0;
        s_vdiscard = 1;
    }
    if (!s_vmap) {
        if (FAILED(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_vb, 0,
                                           s_vdiscard ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m)))
            return;
        s_vmap = (uint8_t *)m.pData;
        s_vdiscard = 0;
    }
    memcpy(s_vmap + s_vpos, v, bytes);
    s_vpos += bytes;
    s_b.count += (UINT)n;
}

static void d11_clear_depth(void)
{
    if (!s_rec)
        return;
    flush();
    ID3D11DeviceContext_ClearDepthStencilView(s_ctx, s_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
}

static void blit(int gamma)
{
    static const float black[4] = { 0, 0, 0, 1 };
    D3D11_VIEWPORT v;
    RdrdBlit b;
    uint8_t cb[32];
    ID3D11DeviceContext_OMSetRenderTargets(s_ctx, 1, &s_bb_rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(s_ctx, s_bb_rtv, black);
    v.TopLeftX = v.TopLeftY = 0;
    v.Width = (float)s_sw;
    v.Height = (float)s_sh;
    v.MinDepth = 0;
    v.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(s_ctx, 1, &v);
    ID3D11DeviceContext_RSSetState(s_ctx, s_brs);
    ID3D11DeviceContext_OMSetBlendState(s_ctx, s_bs[RDR_BLEND_OPAQUE], NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(s_ctx, s_ds_off, 0);
    rdrd_letterbox(s_sw, s_sh, s_tw, s_th, gamma, &b);
    memset(cb, 0, sizeof cb);
    memcpy(cb, &b, sizeof b);
    ID3D11DeviceContext_UpdateSubresource(s_ctx, (ID3D11Resource *)s_bcb, 0, NULL, cb, 0, 0);
    ID3D11DeviceContext_IASetInputLayout(s_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(s_ctx, s_bvs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_ctx, s_bps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(s_ctx, 1, 1, &s_bcb);
    ID3D11DeviceContext_PSSetConstantBuffers(s_ctx, 1, 1, &s_bcb);
    ID3D11DeviceContext_PSSetShaderResources(s_ctx, 0, 1, &s_color_srv);
    ID3D11DeviceContext_PSSetSamplers(s_ctx, 0, 1, &s_lin);
    ID3D11DeviceContext_Draw(s_ctx, 4, 0);
}

/* the swap chain, at the window's size: 1 when there is one to present to */
static int swap_ready(void)
{
    int ww, wh;
    if (!s_hwnd || !d3dc_window_drawable(s_hwnd))
        return 0;
    d3dc_client_size(s_hwnd, &ww, &wh);
    if (!s_swap)
        swap_make(ww, wh);
    else if (ww != s_sw || wh != s_sh)
        swap_resize(ww, wh);
    return s_swap != NULL;
}

/* the drawn buffer to the window, at the display's next refresh */
static void present(void)
{
    HRESULT hr = IDXGISwapChain_Present(s_swap, 1, 0);
    if (s_waitable)
        s_wait_credit++;
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        static int told;
        if (!told++)
            fprintf(stderr, "rdr_d3d11: device lost: 0x%08lx\n",
                    (unsigned long)ID3D11Device_GetDeviceRemovedReason(s_dev));
    }
}

static void d11_frame_end(int gamma)
{
    if (!s_rec)
        return;
    flush();
    s_rec = 0;
    ID3D11DeviceContext_ResolveSubresource(s_ctx, (ID3D11Resource *)s_color, 0, (ID3D11Resource *)s_ms, 0, FMT);
    if (swap_ready()) {
        blit(gamma);
        present();
    } else {
        ID3D11DeviceContext_Flush(s_ctx);             /* (headless: the frame goes to the GPU now) */
    }
}

/* the last frame read back (for screenshots only: it waits for the GPU) */
static const uint32_t *d11_frame_pixels(int *w, int *h)
{
    D3D11_MAPPED_SUBRESOURCE m;
    int y;
    *w = *h = 0;
    if (!s_dev || !s_color)
        return NULL;
    if (!s_stage || s_stage_w != s_tw || s_stage_h != s_th) {
        D3D11_TEXTURE2D_DESC d;
        REL(s_stage);
        memset(&d, 0, sizeof d);
        d.Width = (UINT)s_tw;
        d.Height = (UINT)s_th;
        d.MipLevels = d.ArraySize = 1;
        d.Format = FMT;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_STAGING;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (!OK(ID3D11Device_CreateTexture2D(s_dev, &d, NULL, &s_stage)))
            return NULL;
        s_stage_w = s_tw;
        s_stage_h = s_th;
    }
    if ((size_t)s_tw * (size_t)s_th > s_npixels) {
        s_npixels = (size_t)s_tw * (size_t)s_th;
        s_pixels = (uint32_t *)realloc(s_pixels, s_npixels * 4);
    }
    ID3D11DeviceContext_CopyResource(s_ctx, (ID3D11Resource *)s_stage, (ID3D11Resource *)s_color);
    if (!OK(ID3D11DeviceContext_Map(s_ctx, (ID3D11Resource *)s_stage, 0, D3D11_MAP_READ, 0, &m)))
        return NULL;
    for (y = 0; y < s_th; y++)                        /* BGRA = 0xAARRGGBB little-endian */
        memcpy(s_pixels + (size_t)y * (size_t)s_tw, (const uint8_t *)m.pData + (size_t)y * m.RowPitch,
               (size_t)s_tw * 4);
    ID3D11DeviceContext_Unmap(s_ctx, (ID3D11Resource *)s_stage, 0);
    *w = s_tw;
    *h = s_th;
    return s_pixels;
}

const rdr_d3d_api rdr_d3d11_api = {
    "direct3d 11", d11_init, d11_frame_begin, d11_texture, d11_texture_free, d11_draw, d11_clear_depth,
    d11_frame_end, d11_frame_pixels,
};
