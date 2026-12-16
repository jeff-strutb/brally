/* ov_d3d11.c: the pause screen's overlay in Direct3D 11 (overlay.h), for both
 * games' Direct3D 11 renderers (Top Gear Rally's rdr_d3d11.c, Boss Rally's
 * brr_d3d11.c): each, while the screen is open, draws this to its swapchain
 * buffer in place of its picture, then presents as it always does.  The passes
 * are ov_vulkan.c's: once an opening the picture shrunk (each small pixel the
 * mean of the k x k under it, Top Gear Rally's with the VI's square-root
 * gamma) and blurred across and down at half float; every picture the blur
 * grown over the picture's place, darkened, black round it, and the panel
 * (uploaded when it changes) over it, by its alpha.  The shaders are
 * ov_d3d_hlsl.h. */
#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "overlay.h"
#include "ov_d3d11.h"
#include "ov_d3d_hlsl.h"
#include "d3d/d3d_common.h"

#define SMALL_FMT DXGI_FORMAT_R16G16B16A16_FLOAT

/* the shaders' bytecode, compiled once for every device */
static struct { void *p; size_t n; } s_vs, s_shrink, s_blur, s_grow, s_panel;
static int s_compiled;                  /* 1 done, -1 failed */

/* The state is each device's: each game's renderer has its own device, and the
   screen is shown by whichever game holds it; D is the one drawing now */
typedef struct OvDev {
    ID3D11Device *dev;
    int ok;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *shrink, *blur, *grow, *panel;
    ID3D11Buffer *cb;                   /* OvPush, rewritten (discarded) for each quad */
    ID3D11SamplerState *smp[2];         /* the nearest texel, bilinear */
    ID3D11BlendState *blend;            /* the panel's, by its alpha */
    ID3D11RasterizerState *rast;
    ID3D11DepthStencilState *nodepth;
    /* the small pictures, and the plan they were made with */
    struct { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; ID3D11RenderTargetView *rtv; } a, b;
    int sw, sh, k, scene_w, scene_h, have;
    ID3D11Texture2D *ptex;
    ID3D11ShaderResourceView *psrv;
    int pw, ph;
    unsigned cap_gen, panel_gen;
    /* a check: RM_PAUSE_SHOTS=DIR, the target copied to a staging texture as each
       new panel is drawn, written as DIR/pause_NNN.png at the next record */
    ID3D11Texture2D *shot;
    int shot_w, shot_h, shot_bgra, shot_pending;
    unsigned shot_gen;
} OvDev;

static OvDev s_devs[2], *D;

int brr_png_write(const char *path, const uint8_t *px, int w, int h, int stride, int order);   /* brr_png.h */

static void release(void *o)
{
    if (o)
        IUnknown_Release((IUnknown *)o);
}

static OvDev *dev_state(ID3D11Device *dev)
{
    int i;
    for (i = 0; i < 2; i++)
        if (s_devs[i].dev == dev)
            return &s_devs[i];
    for (i = 0; i < 2; i++)
        if (!s_devs[i].dev) {
            memset(&s_devs[i], 0, sizeof s_devs[i]);
            s_devs[i].dev = dev;
            s_devs[i].ok = -1;
            s_devs[i].cap_gen = s_devs[i].panel_gen = s_devs[i].shot_gen = ~0u;
            return &s_devs[i];
        }
    return NULL;
}

static int compile_all(void)
{
    if (s_compiled)
        return s_compiled > 0;
    s_vs.p = d3dc_compile(k_ov_hlsl, "vs", "vs_5_0", &s_vs.n);
    s_shrink.p = d3dc_compile(k_ov_hlsl, "shrink", "ps_5_0", &s_shrink.n);
    s_blur.p = d3dc_compile(k_ov_hlsl, "blur", "ps_5_0", &s_blur.n);
    s_grow.p = d3dc_compile(k_ov_hlsl, "grow", "ps_5_0", &s_grow.n);
    s_panel.p = d3dc_compile(k_ov_hlsl, "panel", "ps_5_0", &s_panel.n);
    s_compiled = s_vs.p && s_shrink.p && s_blur.p && s_grow.p && s_panel.p ? 1 : -1;
    return s_compiled > 0;
}

static ID3D11PixelShader *pixel_shader(const void *p, size_t n)
{
    ID3D11PixelShader *s = NULL;
    if (FAILED(ID3D11Device_CreatePixelShader(D->dev, p, n, NULL, &s)))
        return NULL;
    return s;
}

static int init(const RmOvD3D11 *c)
{
    D3D11_BUFFER_DESC bd;
    D3D11_SAMPLER_DESC sd;
    D3D11_BLEND_DESC bl;
    D3D11_RASTERIZER_DESC rd;
    D3D11_DEPTH_STENCIL_DESC dd;
    D3D11_RENDER_TARGET_BLEND_DESC *t = &bl.RenderTarget[0];
    int i;
    if (!(D = dev_state(c->dev)))
        return 0;
    if (D->ok >= 0)
        return D->ok;
    D->ok = 0;
    if (!compile_all())
        return 0;
    if (FAILED(ID3D11Device_CreateVertexShader(D->dev, s_vs.p, s_vs.n, NULL, &D->vs)))
        return 0;
    D->shrink = pixel_shader(s_shrink.p, s_shrink.n);
    D->blur = pixel_shader(s_blur.p, s_blur.n);
    D->grow = pixel_shader(s_grow.p, s_grow.n);
    D->panel = pixel_shader(s_panel.p, s_panel.n);
    if (!D->shrink || !D->blur || !D->grow || !D->panel)
        return 0;
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = sizeof(OvPush);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateBuffer(D->dev, &bd, NULL, &D->cb)))
        return 0;
    for (i = 0; i < 2; i++) {
        memset(&sd, 0, sizeof sd);
        sd.Filter = i ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(ID3D11Device_CreateSamplerState(D->dev, &sd, &D->smp[i])))
            return 0;
    }
    memset(&bl, 0, sizeof bl);
    t->BlendEnable = TRUE;
    t->SrcBlend = D3D11_BLEND_SRC_ALPHA;
    t->DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    t->BlendOp = D3D11_BLEND_OP_ADD;
    t->SrcBlendAlpha = D3D11_BLEND_ONE;
    t->DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    t->BlendOpAlpha = D3D11_BLEND_OP_ADD;
    t->RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(ID3D11Device_CreateBlendState(D->dev, &bl, &D->blend)))
        return 0;
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(ID3D11Device_CreateRasterizerState(D->dev, &rd, &D->rast)))
        return 0;
    memset(&dd, 0, sizeof dd);
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    dd.FrontFace.StencilFailOp = dd.FrontFace.StencilDepthFailOp = dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
    dd.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
    dd.BackFace = dd.FrontFace;
    if (FAILED(ID3D11Device_CreateDepthStencilState(D->dev, &dd, &D->nodepth)))
        return 0;
    D->ok = 1;
    return 1;
}

static void small_destroy(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        __typeof__(D->a) *t = i ? &D->b : &D->a;
        release(t->rtv);
        release(t->srv);
        release(t->tex);
        memset(t, 0, sizeof *t);
    }
}

/* the two small pictures at sw x sh (the runtime keeps the old alive for any
   frame still drawing them) */
static int small_targets(int sw, int sh)
{
    D3D11_TEXTURE2D_DESC td;
    int i;
    if (D->a.tex && sw == D->sw && sh == D->sh)
        return 1;
    small_destroy();
    D->have = 0;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)sw;
    td.Height = (UINT)sh;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = SMALL_FMT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (i = 0; i < 2; i++) {
        __typeof__(D->a) *t = i ? &D->b : &D->a;
        if (FAILED(ID3D11Device_CreateTexture2D(D->dev, &td, NULL, &t->tex)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(D->dev, (ID3D11Resource *)t->tex, NULL, &t->srv)) ||
            FAILED(ID3D11Device_CreateRenderTargetView(D->dev, (ID3D11Resource *)t->tex, NULL, &t->rtv))) {
            small_destroy();
            return 0;
        }
    }
    D->sw = sw;
    D->sh = sh;
    return 1;
}

/* the panel's texture at pw x ph */
static int panel_image(int pw, int ph)
{
    D3D11_TEXTURE2D_DESC td;
    if (D->ptex && pw == D->pw && ph == D->ph)
        return 1;
    release(D->psrv);
    release(D->ptex);
    D->psrv = NULL;
    D->ptex = NULL;
    D->pw = D->ph = 0;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)pw;
    td.Height = (UINT)ph;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(ID3D11Device_CreateTexture2D(D->dev, &td, NULL, &D->ptex)))
        return 0;
    if (FAILED(ID3D11Device_CreateShaderResourceView(D->dev, (ID3D11Resource *)D->ptex, NULL, &D->psrv))) {
        release(D->ptex);
        D->ptex = NULL;
        return 0;
    }
    D->pw = pw;
    D->ph = ph;
    return 1;
}

static void set_target(ID3D11DeviceContext *x, ID3D11RenderTargetView *rtv, int w, int h)
{
    D3D11_VIEWPORT v = { 0, 0, (float)w, (float)h, 0, 1 };
    ID3D11ShaderResourceView *none = NULL;
    ID3D11DeviceContext_PSSetShaderResources(x, 0, 1, &none);   /* (what was read may be written now) */
    ID3D11DeviceContext_OMSetRenderTargets(x, 1, &rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(x, 1, &v);
}

static void draw_quad(ID3D11DeviceContext *x, ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, const OvPush *pc)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(x, (ID3D11Resource *)D->cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, pc, sizeof *pc);
        ID3D11DeviceContext_Unmap(x, (ID3D11Resource *)D->cb, 0);
    }
    ID3D11DeviceContext_PSSetShader(x, ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(x, 0, 1, &srv);
    ID3D11DeviceContext_Draw(x, 4, 0);
}

/* the quad over x, y, w, h of a target tw x th (pixels from its top left) */
static void quad_at(OvPush *pc, float x, float y, float w, float h, int tw, int th)
{
    pc->r[0] = x / (float)tw * 2 - 1;
    pc->r[1] = 1 - y / (float)th * 2;
    pc->r[2] = (x + w) / (float)tw * 2 - 1;
    pc->r[3] = 1 - (y + h) / (float)th * 2;
}

static void shot_write(ID3D11DeviceContext *x)
{
    static int n;
    D3D11_MAPPED_SUBRESOURCE m;
    char path[1100];
    if (!D->shot_pending)
        return;
    D->shot_pending = 0;
    if (FAILED(ID3D11DeviceContext_Map(x, (ID3D11Resource *)D->shot, 0, D3D11_MAP_READ, 0, &m)))
        return;
    snprintf(path, sizeof path, "%s/pause_%03d.png", getenv("RM_PAUSE_SHOTS"), n++);
    if (brr_png_write(path, m.pData, D->shot_w, D->shot_h, (int)m.RowPitch, D->shot_bgra))
        fprintf(stderr, "remastered: pause shot %s\n", path);
    ID3D11DeviceContext_Unmap(x, (ID3D11Resource *)D->shot, 0);
}

static void shot_take(const RmOvD3D11 *c)
{
    ID3D11Resource *r = NULL;
    ID3D11Texture2D *tex = NULL;
    D3D11_TEXTURE2D_DESC td;
    DXGI_FORMAT f;
    int bgra;
    if (!getenv("RM_PAUSE_SHOTS") || D->panel_gen == D->shot_gen)
        return;
    ID3D11View_GetResource((ID3D11View *)c->target, &r);
    if (!r)
        return;
    if (FAILED(ID3D11Resource_QueryInterface(r, &IID_ID3D11Texture2D, (void **)&tex))) {
        release(r);
        return;
    }
    release(r);
    ID3D11Texture2D_GetDesc(tex, &td);
    f = td.Format;
    bgra = f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_TYPELESS;
    if ((bgra || f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
         f == DXGI_FORMAT_R8G8B8A8_TYPELESS) && td.SampleDesc.Count == 1) {
        if (D->shot && ((int)td.Width != D->shot_w || (int)td.Height != D->shot_h)) {
            release(D->shot);
            D->shot = NULL;
        }
        if (!D->shot) {
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Usage = D3D11_USAGE_STAGING;
            td.BindFlags = 0;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            td.MiscFlags = 0;
            if (FAILED(ID3D11Device_CreateTexture2D(D->dev, &td, NULL, &D->shot)))
                D->shot = NULL;
            D->shot_w = (int)td.Width;
            D->shot_h = (int)td.Height;
        }
        if (D->shot) {
            ID3D11DeviceContext_CopySubresourceRegion(c->ctx, (ID3D11Resource *)D->shot, 0, 0, 0, 0,
                                                      (ID3D11Resource *)tex, 0, NULL);
            D->shot_bgra = bgra;
            D->shot_pending = 1;
            D->shot_gen = D->panel_gen;
        }
    }
    release(tex);
}

int rm_ov_d3d11_record(const RmOvD3D11 *c)
{
    static const float black[4] = { 0, 0, 0, 1 };
    const RmOverlay *ov = rm_overlay_begin();
    ID3D11DeviceContext *x = c->ctx;
    OvPush pc;
    int k, sw, sh, i;
    float sigma, wt[OV_TAPS / 2 + 1];
    if (!ov)
        return 0;
    if (!init(c)) {
        rm_overlay_done();
        return 0;
    }
    shot_write(x);                      /* (the last record's) */
    ID3D11DeviceContext_IASetInputLayout(x, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(x, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(x, D->vs, NULL, 0);
    ID3D11DeviceContext_HSSetShader(x, NULL, NULL, 0);
    ID3D11DeviceContext_DSSetShader(x, NULL, NULL, 0);
    ID3D11DeviceContext_GSSetShader(x, NULL, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(x, 0, 1, &D->cb);
    ID3D11DeviceContext_PSSetConstantBuffers(x, 0, 1, &D->cb);
    ID3D11DeviceContext_PSSetSamplers(x, 0, 2, D->smp);
    ID3D11DeviceContext_RSSetState(x, D->rast);
    ID3D11DeviceContext_OMSetDepthStencilState(x, D->nodepth, 0);
    ID3D11DeviceContext_OMSetBlendState(x, NULL, NULL, 0xffffffffu);
    rm_overlay_blur_plan(c->scene_w, c->scene_h, &k, &sw, &sh, &sigma);
    if (ov->capture_gen != D->cap_gen && small_targets(sw, sh)) {   /* the backdrop */
        D->cap_gen = ov->capture_gen;
        memset(&pc, 0, sizeof pc);
        pc.r[0] = -1;
        pc.r[1] = 1;
        pc.r[2] = 1;
        pc.r[3] = -1;
        pc.uv[2] = 1;
        pc.uv[3] = 1;
        pc.a[0] = k;
        pc.a[1] = c->gamma;
        pc.a[2] = c->scene_w;
        pc.a[3] = c->scene_h;
        set_target(x, D->a.rtv, sw, sh);
        draw_quad(x, D->shrink, c->scene, &pc);
        rm_overlay_weights(sigma, wt);
        for (i = 0; i < 4; i++)
            pc.w0[i] = wt[i];
        for (i = 0; i < 3; i++)
            pc.w1[i] = wt[4 + i];
        pc.a[0] = 1;
        pc.a[1] = 0;
        pc.a[2] = pc.a[3] = 0;
        set_target(x, D->b.rtv, sw, sh);
        draw_quad(x, D->blur, D->a.srv, &pc);
        pc.a[0] = 0;
        pc.a[1] = 1;
        set_target(x, D->a.rtv, sw, sh);
        draw_quad(x, D->blur, D->b.srv, &pc);
        D->k = k;
        D->scene_w = c->scene_w;
        D->scene_h = c->scene_h;
        D->have = 1;
    }
    if (ov->panel && ov->panel_gen != D->panel_gen && panel_image(ov->pw, ov->ph)) {   /* the panel, uploaded */
        ID3D11DeviceContext_UpdateSubresource(x, (ID3D11Resource *)D->ptex, 0, NULL, ov->panel, (UINT)ov->pw * 4, 0);
        D->panel_gen = ov->panel_gen;
    }
    /* the target: black, the backdrop over the picture's place, the panel over that */
    set_target(x, c->target, c->tw, c->th);
    ID3D11DeviceContext_ClearRenderTargetView(x, c->target, black);
    if (D->have) {
        memset(&pc, 0, sizeof pc);
        quad_at(&pc, c->rx, c->ry, c->rw, c->rh, c->tw, c->th);
        pc.uv[2] = (float)D->scene_w / (float)(D->k * D->sw);
        pc.uv[3] = (float)D->scene_h / (float)(D->k * D->sh);
        pc.w0[0] = OV_DIM;
        draw_quad(x, D->grow, D->a.srv, &pc);
    }
    if (D->ptex && D->panel_gen != ~0u) {
        float px, py, pw, ph;
        rm_overlay_place(c->tw, c->th, D->pw, D->ph, &px, &py, &pw, &ph);
        memset(&pc, 0, sizeof pc);
        quad_at(&pc, px, py, pw, ph, c->tw, c->th);
        pc.uv[2] = 1;
        pc.uv[3] = 1;
        pc.a[0] = (int)pw % D->pw == 0 && (int)ph % D->ph == 0;   /* whole pixels: the nearest texel */
        ID3D11DeviceContext_OMSetBlendState(x, D->blend, NULL, 0xffffffffu);
        draw_quad(x, D->panel, D->psrv, &pc);
        ID3D11DeviceContext_OMSetBlendState(x, NULL, NULL, 0xffffffffu);
    }
    {
        ID3D11ShaderResourceView *none = NULL;
        ID3D11DeviceContext_PSSetShaderResources(x, 0, 1, &none);
    }
    shot_take(c);
    rm_overlay_done();
    return 1;
}

void rm_ov_d3d11_forget(ID3D11Device *dev)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (s_devs[i].dev != dev || !dev)
            continue;
        D = &s_devs[i];
        small_destroy();
        release(D->vs);
        release(D->shrink);
        release(D->blur);
        release(D->grow);
        release(D->panel);
        release(D->cb);
        release(D->smp[0]);
        release(D->smp[1]);
        release(D->blend);
        release(D->rast);
        release(D->nodepth);
        release(D->psrv);
        release(D->ptex);
        release(D->shot);
        memset(D, 0, sizeof *D);
        D = NULL;
    }
}
