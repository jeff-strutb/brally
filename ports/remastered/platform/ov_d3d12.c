/* ov_d3d12.c: the pause screen's overlay in Direct3D 12 (overlay.h), for both
 * games' Direct3D 12 renderers (Top Gear Rally's rdr_d3d12.c, Boss Rally's
 * brr_d3d12.c): each, while the screen is open, records this into its frame's
 * command list in place of drawing its picture to the swapchain buffer, then
 * submits and presents as it always does.  The passes are ov_vulkan.c's: once
 * an opening the picture shrunk (each small pixel the mean of the k x k under
 * it, Top Gear Rally's with the VI's square-root gamma) and blurred across and
 * down at half float; every picture the blur grown over the picture's place,
 * darkened, black round it, and the panel (uploaded when it changes) over it,
 * by its alpha.  The shaders are ov_d3d_hlsl.h.
 *
 * Nothing here waits for the GPU (ov_d3d12.h): the frame numbers the caller
 * passes say what the GPU is done with. */
#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d12.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "overlay.h"
#include "ov_d3d12.h"
#include "ov_d3d_hlsl.h"
#include "d3d/d3d_common.h"

#define SMALL_FMT DXGI_FORMAT_R16G16B16A16_FLOAT
#define NSEG 32                         /* descriptor slots' sets: frames that may be in flight */
#define SEG 4                           /* each record's: the scene, A, B, the panel */
#define NUP 4                           /* the panel's upload slots */
#define NDEF 64                         /* objects waiting for their frames to finish */

/* the shaders' bytecode, compiled once for every device */
static struct { void *p; size_t n; } s_vs, s_shrink, s_blur, s_grow, s_panel;
static int s_compiled;                  /* 1 done, -1 failed */

/* The state is each device's: each game's renderer has its own device, and the
   screen is shown by whichever game holds it; D is the one being recorded for */
typedef struct OvDev {
    ID3D12Device *dev;
    int ok;
    ID3D12RootSignature *rs;
    ID3D12PipelineState *shrink, *blur, *grow, *panel;
    DXGI_FORMAT final_fmt;
    ID3D12DescriptorHeap *srv, *rtv;    /* SRVs, shader-visible: NSEG x SEG; RTVs of A and B */
    UINT srv_inc, rtv_inc;
    D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu, rtv_cpu;
    D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu;
    uint64_t seg_frame[NSEG];           /* the frame that last used each set (0 never) */
    int seg_next;
    /* the small pictures (both left in PIXEL_SHADER_RESOURCE), and the plan
       they were made with */
    ID3D12Resource *a, *b;
    int sw, sh, k, scene_w, scene_h, have;
    /* the panel: its texture, and an upload buffer of NUP slots, mapped */
    ID3D12Resource *ptex, *pup;
    uint8_t *pup_map;
    UINT ppitch;
    UINT64 pslot;
    uint64_t up_frame[NUP];
    int pw, ph, pready, pcopy;          /* pcopy: the texture is in COPY_DEST */
    unsigned cap_gen, panel_gen;
    struct { IUnknown *o; uint64_t frame; } def[NDEF];
    int ndef;
    /* a check: RM_PAUSE_SHOTS=DIR, the target copied to a readback buffer as
       each new panel is drawn, written as DIR/pause_NNN.png once its frame is done */
    ID3D12Resource *shot;
    void *shot_map;
    int shot_w, shot_h, shot_bgra, shot_pending;
    UINT shot_pitch;
    uint64_t shot_frame;
    unsigned shot_gen;
} OvDev;

static OvDev s_devs[2], *D;

int brr_png_write(const char *path, const uint8_t *px, int w, int h, int stride, int order);   /* brr_png.h */

static void release(void *o)
{
    if (o)
        IUnknown_Release((IUnknown *)o);
}

/* o released once `frame` is done (kept for good if there is no room: a leak,
   never a release under the GPU) */
static void defer(void *o, uint64_t frame)
{
    if (!o)
        return;
    if (D->ndef == NDEF) {
        fprintf(stderr, "ov_d3d12: deferred releases full, one kept\n");
        return;
    }
    D->def[D->ndef].o = (IUnknown *)o;
    D->def[D->ndef].frame = frame;
    D->ndef++;
}

static void collect(uint64_t done)
{
    int i, n = 0;
    for (i = 0; i < D->ndef; i++)
        if (D->def[i].frame <= done)
            release(D->def[i].o);
        else
            D->def[n++] = D->def[i];
    D->ndef = n;
}

static OvDev *dev_state(ID3D12Device *dev)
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

/* the root signature: b0 the OvPush constants, t0 a table of one SRV, the two
   samplers static (D3D12SerializeRootSignature looked up in the d3d12.dll the
   device came from: the program does not link against it for this) */
static ID3D12RootSignature *root_signature(void)
{
    PFN_D3D12_SERIALIZE_ROOT_SIGNATURE ser;
    HMODULE m = GetModuleHandleA("d3d12.dll");
    D3D12_DESCRIPTOR_RANGE rg;
    D3D12_ROOT_PARAMETER rp[2];
    D3D12_STATIC_SAMPLER_DESC ss[2];
    D3D12_ROOT_SIGNATURE_DESC rd;
    ID3DBlob *blob = NULL, *err = NULL;
    ID3D12RootSignature *rs = NULL;
    int i;
    if (!m)
        m = LoadLibraryA("d3d12.dll");
    ser = m ? (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)(void *)GetProcAddress(m, "D3D12SerializeRootSignature") : NULL;
    if (!ser)
        return NULL;
    memset(&rg, 0, sizeof rg);
    rg.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    rg.NumDescriptors = 1;
    memset(rp, 0, sizeof rp);
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = sizeof(OvPush) / 4;
    rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable.NumDescriptorRanges = 1;
    rp[1].DescriptorTable.pDescriptorRanges = &rg;
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    memset(ss, 0, sizeof ss);
    for (i = 0; i < 2; i++) {
        ss[i].Filter = i ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
        ss[i].AddressU = ss[i].AddressV = ss[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        ss[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        ss[i].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        ss[i].MaxLOD = D3D12_FLOAT32_MAX;
        ss[i].ShaderRegister = (UINT)i;
        ss[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    memset(&rd, 0, sizeof rd);
    rd.NumParameters = 2;
    rd.pParameters = rp;
    rd.NumStaticSamplers = 2;
    rd.pStaticSamplers = ss;
    rd.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
               D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
               D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
    if (FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err))) {
        if (err)
            fprintf(stderr, "ov_d3d12: root signature: %s\n", (const char *)ID3D10Blob_GetBufferPointer(err));
    } else if (FAILED(ID3D12Device_CreateRootSignature(D->dev, 0, ID3D10Blob_GetBufferPointer(blob),
                                                       ID3D10Blob_GetBufferSize(blob), &IID_ID3D12RootSignature,
                                                       (void **)&rs)))
        rs = NULL;
    release(blob);
    release(err);
    return rs;
}

static ID3D12PipelineState *make_pso(const void *ps, size_t psn, DXGI_FORMAT fmt, int blend)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    D3D12_RENDER_TARGET_BLEND_DESC *b = &d.BlendState.RenderTarget[0];
    ID3D12PipelineState *p = NULL;
    memset(&d, 0, sizeof d);
    d.pRootSignature = D->rs;
    d.VS.pShaderBytecode = s_vs.p;
    d.VS.BytecodeLength = s_vs.n;
    d.PS.pShaderBytecode = ps;
    d.PS.BytecodeLength = psn;
    b->RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    b->LogicOp = D3D12_LOGIC_OP_NOOP;
    if (blend) {
        b->BlendEnable = TRUE;
        b->SrcBlend = D3D12_BLEND_SRC_ALPHA;
        b->DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        b->BlendOp = D3D12_BLEND_OP_ADD;
        b->SrcBlendAlpha = D3D12_BLEND_ONE;
        b->DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        b->BlendOpAlpha = D3D12_BLEND_OP_ADD;
    } else {
        b->SrcBlend = b->SrcBlendAlpha = D3D12_BLEND_ONE;
        b->DestBlend = b->DestBlendAlpha = D3D12_BLEND_ZERO;
        b->BlendOp = b->BlendOpAlpha = D3D12_BLEND_OP_ADD;
    }
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = fmt;
    d.SampleDesc.Count = 1;
    if (FAILED(ID3D12Device_CreateGraphicsPipelineState(D->dev, &d, &IID_ID3D12PipelineState, (void **)&p)))
        return NULL;
    return p;
}

static int init(const RmOvD3D12 *c)
{
    D3D12_DESCRIPTOR_HEAP_DESC hd;
    if (!(D = dev_state(c->dev)))
        return 0;
    if (D->ok >= 0)
        return D->ok;
    D->ok = 0;
    if (!compile_all() || !(D->rs = root_signature()))
        return 0;
    memset(&hd, 0, sizeof hd);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = NSEG * SEG;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(ID3D12Device_CreateDescriptorHeap(D->dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&D->srv)))
        return 0;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 2;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(ID3D12Device_CreateDescriptorHeap(D->dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&D->rtv)))
        return 0;
    D->srv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(D->dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D->rtv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(D->dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    /* (mingw's d3d12.h: methods returning a struct take it as an out argument in C) */
    D->srv->lpVtbl->GetCPUDescriptorHandleForHeapStart(D->srv, &D->srv_cpu);
    D->srv->lpVtbl->GetGPUDescriptorHandleForHeapStart(D->srv, &D->srv_gpu);
    D->rtv->lpVtbl->GetCPUDescriptorHandleForHeapStart(D->rtv, &D->rtv_cpu);
    D->shrink = make_pso(s_shrink.p, s_shrink.n, SMALL_FMT, 0);
    D->blur = make_pso(s_blur.p, s_blur.n, SMALL_FMT, 0);
    D->ok = D->shrink && D->blur;
    return D->ok;
}

static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu(int i)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = D->srv_cpu;
    h.ptr += (SIZE_T)i * D->srv_inc;
    return h;
}

static D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu(int i)
{
    D3D12_GPU_DESCRIPTOR_HANDLE h = D->srv_gpu;
    h.ptr += (UINT64)i * D->srv_inc;
    return h;
}

static D3D12_CPU_DESCRIPTOR_HANDLE rtv_cpu(int i)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = D->rtv_cpu;
    h.ptr += (SIZE_T)i * D->rtv_inc;
    return h;
}

static void make_srv(int slot, ID3D12Resource *res, DXGI_FORMAT fmt)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC d;
    memset(&d, 0, sizeof d);
    d.Format = fmt;
    d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    d.Texture2D.MipLevels = 1;
    ID3D12Device_CreateShaderResourceView(D->dev, res, fmt == DXGI_FORMAT_UNKNOWN ? NULL : &d, srv_cpu(slot));
}

/* this record's set of SRV slots (its first), or -1 when every set is still in
   flight (more than NSEG frames: nothing drawn this one) */
static int seg_take(const RmOvD3D12 *c)
{
    int s = D->seg_next;
    if (D->seg_frame[s] && D->seg_frame[s] > c->done_frame)
        return -1;
    D->seg_frame[s] = c->frame;
    D->seg_next = (s + 1) % NSEG;
    return s * SEG;
}

static ID3D12Resource *make_texture(int w, int h, DXGI_FORMAT fmt, D3D12_RESOURCE_FLAGS flags,
                                    D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC rd;
    ID3D12Resource *r = NULL;
    memset(&hp, 0, sizeof hp);
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    memset(&rd, 0, sizeof rd);
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = (UINT64)w;
    rd.Height = (UINT)h;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = fmt;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    rd.Flags = flags;
    if (FAILED(ID3D12Device_CreateCommittedResource(D->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, state, NULL,
                                                    &IID_ID3D12Resource, (void **)&r)))
        return NULL;
    return r;
}

/* a buffer in an UPLOAD or READBACK heap, mapped */
static ID3D12Resource *make_buffer(D3D12_HEAP_TYPE type, UINT64 size, void **map)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC rd;
    D3D12_RANGE none = { 0, 0 };
    ID3D12Resource *r = NULL;
    memset(&hp, 0, sizeof hp);
    hp.Type = type;
    memset(&rd, 0, sizeof rd);
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_UNKNOWN;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(ID3D12Device_CreateCommittedResource(D->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                    type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ
                                                                                   : D3D12_RESOURCE_STATE_COPY_DEST,
                                                    NULL, &IID_ID3D12Resource, (void **)&r)))
        return NULL;
    /* (an upload buffer is only written: nothing read back through the map) */
    if (FAILED(ID3D12Resource_Map(r, 0, type == D3D12_HEAP_TYPE_UPLOAD ? &none : NULL, map))) {
        release(r);
        return NULL;
    }
    return r;
}

static void transition(D3D12_RESOURCE_BARRIER *b, ID3D12Resource *r, D3D12_RESOURCE_STATES from,
                       D3D12_RESOURCE_STATES to)
{
    memset(b, 0, sizeof *b);
    b->Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b->Transition.pResource = r;
    b->Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b->Transition.StateBefore = from;
    b->Transition.StateAfter = to;
}

/* the two small pictures at sw x sh, made in PIXEL_SHADER_RESOURCE (the old
   kept until the frames drawing them are done) */
static int small_targets(const RmOvD3D12 *c, int sw, int sh)
{
    int i;
    if (D->a && sw == D->sw && sh == D->sh)
        return 1;
    defer(D->a, c->frame);
    defer(D->b, c->frame);
    D->a = D->b = NULL;
    D->have = 0;
    for (i = 0; i < 2; i++) {
        ID3D12Resource *t = make_texture(sw, sh, SMALL_FMT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                                         D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if (!t)
            return 0;
        if (i)
            D->b = t;
        else
            D->a = t;
        ID3D12Device_CreateRenderTargetView(D->dev, t, NULL, rtv_cpu(i));
    }
    D->sw = sw;
    D->sh = sh;
    return 1;
}

/* the panel's texture (made in COPY_DEST) and upload buffer, at pw x ph */
static int panel_image(const RmOvD3D12 *c, int pw, int ph)
{
    void *map = NULL;
    if (D->ptex && pw == D->pw && ph == D->ph)
        return 1;
    defer(D->ptex, c->frame);
    defer(D->pup, c->frame);
    D->ptex = D->pup = NULL;
    D->pready = 0;
    D->pw = D->ph = 0;
    memset(D->up_frame, 0, sizeof D->up_frame);
    D->ppitch = ((UINT)pw * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(UINT)(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    D->pslot = ((UINT64)D->ppitch * (UINT)ph + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1) &
               ~(UINT64)(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1);
    if (!(D->ptex = make_texture(pw, ph, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE,
                                 D3D12_RESOURCE_STATE_COPY_DEST)))
        return 0;
    D->pcopy = 1;
    if (!(D->pup = make_buffer(D3D12_HEAP_TYPE_UPLOAD, D->pslot * NUP, &map)))
        return 0;
    D->pup_map = map;
    D->pw = pw;
    D->ph = ph;
    return 1;
}

/* the panel into a free upload slot and copied to its texture: 0 if every slot
   is still in flight (tried again at the next record) */
static int panel_upload(const RmOvD3D12 *c, const RmOverlay *ov)
{
    D3D12_TEXTURE_COPY_LOCATION dst, src;
    D3D12_RESOURCE_BARRIER b;
    uint8_t *p;
    int i, y;
    for (i = 0; i < NUP; i++)
        if (!D->up_frame[i] || D->up_frame[i] <= c->done_frame)
            break;
    if (i == NUP)
        return 0;
    D->up_frame[i] = c->frame;
    p = D->pup_map + D->pslot * (UINT64)i;
    for (y = 0; y < ov->ph; y++)
        memcpy(p + (size_t)y * D->ppitch, ov->panel + (size_t)y * ov->pw, (size_t)ov->pw * 4);
    if (!D->pcopy) {
        transition(&b, D->ptex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        ID3D12GraphicsCommandList_ResourceBarrier(c->cl, 1, &b);
    }
    memset(&dst, 0, sizeof dst);
    dst.pResource = D->ptex;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;
    memset(&src, 0, sizeof src);
    src.pResource = D->pup;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = D->pslot * (UINT64)i;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = (UINT)ov->pw;
    src.PlacedFootprint.Footprint.Height = (UINT)ov->ph;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = D->ppitch;
    ID3D12GraphicsCommandList_CopyTextureRegion(c->cl, &dst, 0, 0, 0, &src, NULL);
    transition(&b, D->ptex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ID3D12GraphicsCommandList_ResourceBarrier(c->cl, 1, &b);
    D->pcopy = 0;
    D->pready = 1;
    return 1;
}

static void draw_quad(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *p, int slot, const OvPush *pc, int w,
                      int h)
{
    D3D12_VIEWPORT v = { 0, 0, (float)w, (float)h, 0, 1 };
    D3D12_RECT sc = { 0, 0, w, h };
    ID3D12GraphicsCommandList_RSSetViewports(cl, 1, &v);
    ID3D12GraphicsCommandList_RSSetScissorRects(cl, 1, &sc);
    ID3D12GraphicsCommandList_SetPipelineState(cl, p);
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cl, 0, sizeof *pc / 4, pc, 0);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cl, 1, srv_gpu(slot));
    ID3D12GraphicsCommandList_DrawInstanced(cl, 4, 1, 0, 0);
}

static void set_target(ID3D12GraphicsCommandList *cl, D3D12_CPU_DESCRIPTOR_HANDLE h)
{
    ID3D12GraphicsCommandList_OMSetRenderTargets(cl, 1, &h, FALSE, NULL);
}

/* the quad over x, y, w, h of a target tw x th (pixels from its top left) */
static void quad_at(OvPush *pc, float x, float y, float w, float h, int tw, int th)
{
    pc->r[0] = x / (float)tw * 2 - 1;
    pc->r[1] = 1 - y / (float)th * 2;
    pc->r[2] = (x + w) / (float)tw * 2 - 1;
    pc->r[3] = 1 - (y + h) / (float)th * 2;
}

static void shot_write(uint64_t done)
{
    static int n;
    char path[1100];
    if (!D->shot_pending || D->shot_frame > done)
        return;
    D->shot_pending = 0;
    snprintf(path, sizeof path, "%s/pause_%03d.png", getenv("RM_PAUSE_SHOTS"), n++);
    if (brr_png_write(path, D->shot_map, D->shot_w, D->shot_h, (int)D->shot_pitch, D->shot_bgra))
        fprintf(stderr, "remastered: pause shot %s\n", path);
}

static void shot_take(const RmOvD3D12 *c)
{
    D3D12_TEXTURE_COPY_LOCATION dst, src;
    D3D12_RESOURCE_BARRIER b;
    DXGI_FORMAT f = c->target_format;
    void *map = NULL;
    int bgra = f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    if (!getenv("RM_PAUSE_SHOTS") || !c->target || D->shot_pending || D->panel_gen == D->shot_gen)
        return;
    if (!bgra && f != DXGI_FORMAT_R8G8B8A8_UNORM && f != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)
        return;
    if (!D->shot || c->tw != D->shot_w || c->th != D->shot_h) {
        defer(D->shot, c->frame);
        D->shot_pitch = ((UINT)c->tw * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
                        ~(UINT)(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
        if (!(D->shot = make_buffer(D3D12_HEAP_TYPE_READBACK, (UINT64)D->shot_pitch * (UINT)c->th, &map)))
            return;
        D->shot_map = map;
        D->shot_w = c->tw;
        D->shot_h = c->th;
    }
    D->shot_bgra = bgra;
    D->shot_gen = D->panel_gen;
    transition(&b, c->target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    ID3D12GraphicsCommandList_ResourceBarrier(c->cl, 1, &b);
    memset(&dst, 0, sizeof dst);
    dst.pResource = D->shot;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = f;
    dst.PlacedFootprint.Footprint.Width = (UINT)c->tw;
    dst.PlacedFootprint.Footprint.Height = (UINT)c->th;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = D->shot_pitch;
    memset(&src, 0, sizeof src);
    src.pResource = c->target;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    ID3D12GraphicsCommandList_CopyTextureRegion(c->cl, &dst, 0, 0, 0, &src, NULL);
    transition(&b, c->target, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    ID3D12GraphicsCommandList_ResourceBarrier(c->cl, 1, &b);
    D->shot_frame = c->frame;
    D->shot_pending = 1;
}

/* the backdrop: the picture shrunk into A, blurred across into B, down into A */
static void backdrop(const RmOvD3D12 *c, int seg, int k, float sigma)
{
    ID3D12GraphicsCommandList *cl = c->cl;
    D3D12_RESOURCE_BARRIER b[2];
    OvPush pc;
    float wt[OV_TAPS / 2 + 1];
    int i;
    const D3D12_RESOURCE_STATES SRV = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, RT = D3D12_RESOURCE_STATE_RENDER_TARGET;
    make_srv(seg + 0, c->scene, c->scene_format);
    make_srv(seg + 2, D->b, SMALL_FMT);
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
    transition(&b[0], D->a, SRV, RT);
    ID3D12GraphicsCommandList_ResourceBarrier(cl, 1, b);
    set_target(cl, rtv_cpu(0));
    draw_quad(cl, D->shrink, seg + 0, &pc, D->sw, D->sh);
    rm_overlay_weights(sigma, wt);
    for (i = 0; i < 4; i++)
        pc.w0[i] = wt[i];
    for (i = 0; i < 3; i++)
        pc.w1[i] = wt[4 + i];
    pc.a[0] = 1;
    pc.a[1] = 0;
    pc.a[2] = pc.a[3] = 0;
    transition(&b[0], D->a, RT, SRV);
    transition(&b[1], D->b, SRV, RT);
    ID3D12GraphicsCommandList_ResourceBarrier(cl, 2, b);
    set_target(cl, rtv_cpu(1));
    draw_quad(cl, D->blur, seg + 1, &pc, D->sw, D->sh);
    pc.a[0] = 0;
    pc.a[1] = 1;
    transition(&b[0], D->b, RT, SRV);
    transition(&b[1], D->a, SRV, RT);
    ID3D12GraphicsCommandList_ResourceBarrier(cl, 2, b);
    set_target(cl, rtv_cpu(0));
    draw_quad(cl, D->blur, seg + 2, &pc, D->sw, D->sh);
    transition(&b[0], D->a, RT, SRV);
    ID3D12GraphicsCommandList_ResourceBarrier(cl, 1, b);
    D->k = k;
    D->scene_w = c->scene_w;
    D->scene_h = c->scene_h;
    D->have = 1;
}

int rm_ov_d3d12_record(const RmOvD3D12 *c)
{
    static const float black[4] = { 0, 0, 0, 1 };
    const RmOverlay *ov = rm_overlay_begin();
    ID3D12GraphicsCommandList *cl = c->cl;
    OvPush pc;
    int k, sw, sh, seg;
    float sigma;
    if (!ov)
        return 0;
    if (!init(c))
        goto fail;
    collect(c->done_frame);
    shot_write(c->done_frame);
    if (c->target_format != D->final_fmt || !D->grow || !D->panel) {
        /* the target's format: the pipelines drawing to it */
        defer(D->grow, c->frame);
        defer(D->panel, c->frame);
        D->grow = make_pso(s_grow.p, s_grow.n, c->target_format, 0);
        D->panel = make_pso(s_panel.p, s_panel.n, c->target_format, 1);
        D->final_fmt = c->target_format;
        if (!D->grow || !D->panel)
            goto fail;
    }
    if ((seg = seg_take(c)) < 0)
        goto fail;
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cl, D->rs);
    ID3D12GraphicsCommandList_SetDescriptorHeaps(cl, 1, &D->srv);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cl, D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    rm_overlay_blur_plan(c->scene_w, c->scene_h, &k, &sw, &sh, &sigma);
    if (ov->capture_gen != D->cap_gen && small_targets(c, sw, sh)) {
        D->cap_gen = ov->capture_gen;
        make_srv(seg + 1, D->a, SMALL_FMT);
        backdrop(c, seg, k, sigma);
    } else if (D->have)
        make_srv(seg + 1, D->a, SMALL_FMT);
    if (ov->panel && ov->panel_gen != D->panel_gen && panel_image(c, ov->pw, ov->ph) && panel_upload(c, ov))
        D->panel_gen = ov->panel_gen;
    if (D->pready)
        make_srv(seg + 3, D->ptex, DXGI_FORMAT_R8G8B8A8_UNORM);
    /* the target: black, the backdrop over the picture's place, the panel over that */
    ID3D12GraphicsCommandList_ClearRenderTargetView(cl, c->target_rtv, black, 0, NULL);
    set_target(cl, c->target_rtv);
    if (D->have) {
        memset(&pc, 0, sizeof pc);
        quad_at(&pc, c->rx, c->ry, c->rw, c->rh, c->tw, c->th);
        pc.uv[2] = (float)D->scene_w / (float)(D->k * D->sw);
        pc.uv[3] = (float)D->scene_h / (float)(D->k * D->sh);
        pc.w0[0] = OV_DIM;
        draw_quad(cl, D->grow, seg + 1, &pc, c->tw, c->th);
    }
    if (D->pready) {
        float x, y, w, h;
        rm_overlay_place(c->tw, c->th, D->pw, D->ph, &x, &y, &w, &h);
        memset(&pc, 0, sizeof pc);
        quad_at(&pc, x, y, w, h, c->tw, c->th);
        pc.uv[2] = 1;
        pc.uv[3] = 1;
        pc.a[0] = (int)w % D->pw == 0 && (int)h % D->ph == 0;   /* whole pixels: the nearest texel */
        draw_quad(cl, D->panel, seg + 3, &pc, c->tw, c->th);
    }
    shot_take(c);
    rm_overlay_done();
    return 1;
fail:
    rm_overlay_done();
    return 0;
}

void rm_ov_d3d12_forget(ID3D12Device *dev)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (s_devs[i].dev != dev || !dev)
            continue;
        D = &s_devs[i];
        collect(UINT64_MAX);
        release(D->rs);
        release(D->shrink);
        release(D->blur);
        release(D->grow);
        release(D->panel);
        release(D->srv);
        release(D->rtv);
        release(D->a);
        release(D->b);
        release(D->ptex);
        release(D->pup);
        release(D->shot);
        memset(D, 0, sizeof *D);
        D = NULL;
    }
}
