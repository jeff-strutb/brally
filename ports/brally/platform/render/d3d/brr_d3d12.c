/* brr_d3d12.c: the renderer backend on Direct3D 12, Windows' default
 * (brr_d3d.c falls back to brr_d3d11.c where the machine has no D3D12).
 *
 * The same design as the Direct3D 11 and Vulkan backends: the game's frame is
 * drawn into an offscreen colour and depth target at the window's size, the
 * Glide combiners, alpha test, table fog and W-buffer precision in the pixel
 * shader (brr_hlsl.h), blending and depth as pipeline state, and the finished
 * frame copied to the swapchain's buffer (scaled sharp bilinear when the two
 * differ).
 *
 * The frame is recorded (brr_rec.h) and drawn at the present into one command
 * list: the frame's new textures copied in first, then its draws, clears and
 * LFB writes in order, binding only what changed. Two frames are in flight:
 * each has its own command allocator and its own upload memory (vertices,
 * uniforms, the screen map, texture and LFB pixels), reused once the fence
 * says the GPU is done with that frame. A texture's resource and descriptor
 * replaced or freed stay until the frames that used them are done. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define CINTERFACE
#include <windows.h>
#include <initguid.h>
#include <d3d12.h>
#include <dxgi1_4.h>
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

#define NF        2                     /* frames in flight */
#define NB        2                     /* swapchain buffers */
#define TEX_MAX   4096
#define DESC_MAX  (2 * TEX_MAX + 16)    /* textures, the frame's scaled LFBs, the target */
#define CHUNK     ((size_t)4 << 20)     /* upload memory comes in pieces this big (or one texture's) */
#define CHUNKS    64
#define FMT       DXGI_FORMAT_B8G8R8A8_UNORM

#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

typedef struct chunk {
    ID3D12Resource *res;
    uint8_t *map;
    D3D12_GPU_VIRTUAL_ADDRESS va;
    size_t cap, used;
} chunk;

typedef struct slot {
    ID3D12CommandAllocator *alloc;
    chunk ch[CHUNKS];
    int nch, cur;
    UINT64 fence;                       /* signalled when the GPU is done with the frame */
} slot;

typedef struct dtex { ID3D12Resource *res; int desc; } dtex;

/* a texture's contents, copied in at the start of the frame */
typedef struct pend {
    ID3D12Resource *dst, *src;
    UINT64 off;
    int w, h;
    UINT pitch;
    DXGI_FORMAT fmt;
} pend;

/* released when the GPU is past frame fence */
typedef struct dead { IUnknown *p; int desc; UINT64 fence; } dead;

static PFN_D3D12_SERIALIZE_ROOT_SIGNATURE s_serialize;

static ID3D12Device       *s_dev;
static ID3D12CommandQueue *s_queue;
static ID3D12GraphicsCommandList *s_cl;
static ID3D12Fence        *s_fence;
static HANDLE              s_event;
static UINT64              s_fence_val;         /* the last value signalled */
static slot                s_slots[NF];
static int                 s_slot, s_open;      /* the frame being made, and whether it has begun */

static IDXGIFactory2      *s_factory;
static IDXGISwapChain3    *s_swap;
static ID3D12Resource     *s_bb[NB];
static int                 s_swap_w, s_swap_h;
static void               *s_hwnd;
static int                 s_offscreen;         /* BR_VCLOCK: never wait for the display */

static ID3D12DescriptorHeap *s_srv_heap, *s_smp_heap, *s_rtv_heap, *s_dsv_heap;
static D3D12_CPU_DESCRIPTOR_HANDLE s_srv_cpu, s_smp_cpu, s_rtv_cpu, s_dsv_cpu;
static D3D12_GPU_DESCRIPTOR_HANDLE s_srv_gpu, s_smp_gpu;
static UINT s_srv_inc, s_smp_inc, s_rtv_inc;
static int  s_free[DESC_MAX], s_nfree;

static ID3D12RootSignature *s_root;
static ID3D12PipelineState *s_pso[16][16][2][8][2], *s_pso_sharp;
static void  *s_bc_vs, *s_bc_ps, *s_bc_vs_sharp, *s_bc_ps_sharp;
static size_t s_bc_vs_n, s_bc_ps_n, s_bc_vs_sharp_n, s_bc_ps_sharp_n;

static int s_w, s_h;                    /* the game's frame, Glide's coordinates */
static int s_rw, s_rh;                  /* the targets: the window's pixels */
static ID3D12Resource *s_col, *s_dep, *s_read;
static UINT64 s_read_size;

static dtex s_tex[TEX_MAX], s_white;
static uint32_t s_next_id = 1;

static pend *s_pend;
static int   s_npend, s_cappend;
static dead *s_dead;
static int   s_ndead, s_capdead;

static float s_xt_tab[BRR_XF_MAX][4];
static D3D12_GPU_VIRTUAL_ADDRESS *s_uva;  /* each of the frame's uniforms, once uploaded */
static int   s_capuva;

static unsigned long s_frame;
static long  s_shot_frame = -1;
static char  s_shot_path[1024];
static uint8_t *s_last;                 /* the frame last presented, BGRA (brr_shot) */
static int   s_last_w, s_last_h, s_want_read;

/* ---- fences --------------------------------------------------------------------------- */
static void wait_value(UINT64 v)
{
    if (!v || ID3D12Fence_GetCompletedValue(s_fence) >= v)
        return;
    if (SUCCEEDED(ID3D12Fence_SetEventOnCompletion(s_fence, v, s_event)))
        WaitForSingleObject(s_event, INFINITE);
}

static void reap(int all)
{
    UINT64 done = all ? ~(UINT64)0 : ID3D12Fence_GetCompletedValue(s_fence);
    int i, n = 0;
    for (i = 0; i < s_ndead; i++) {
        if (s_dead[i].fence <= done) {
            if (s_dead[i].p)
                IUnknown_Release(s_dead[i].p);
            if (s_dead[i].desc > 0)
                s_free[s_nfree++] = s_dead[i].desc;
        } else {
            s_dead[n++] = s_dead[i];
        }
    }
    s_ndead = n;
}

/* the GPU idle (a resize, a screenshot, the end) */
static void wait_idle(void)
{
    if (!s_queue || !s_fence)
        return;
    if (SUCCEEDED(ID3D12CommandQueue_Signal(s_queue, s_fence, ++s_fence_val)))
        wait_value(s_fence_val);
    reap(0);
}

static void retire(IUnknown *p, int desc)
{
    if (!p && desc <= 0)
        return;
    if (s_ndead == s_capdead) {
        int c = s_capdead ? s_capdead * 2 : 256;
        dead *q = (dead *)realloc(s_dead, (size_t)c * sizeof *q);
        if (!q) {                               /* (no room: wait the GPU out instead) */
            wait_idle();
            if (p)
                IUnknown_Release(p);
            if (desc > 0)
                s_free[s_nfree++] = desc;
            return;
        }
        s_dead = q;
        s_capdead = c;
    }
    s_dead[s_ndead].p = p;
    s_dead[s_ndead].desc = desc;
    s_dead[s_ndead].fence = s_fence_val + 1;    /* (the value the frame being made will signal) */
    s_ndead++;
}

/* the frame begins: its slot's memory free once the GPU is done with it */
static void frame_open(void)
{
    slot *s;
    int i;
    uint64_t t;
    if (s_open)
        return;
    s_open = 1;
    s = &s_slots[s_slot];
    t = host_ticks_ns();
    wait_value(s->fence);
    brrec.ns_wait = host_ticks_ns() - t;
    for (i = 0; i < s->nch; i++)
        s->ch[i].used = 0;
    s->cur = 0;
    reap(0);
}

/* ---- upload memory -------------------------------------------------------------------- */
static ID3D12Resource *buffer_make(D3D12_HEAP_TYPE heap, UINT64 size, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC d;
    ID3D12Resource *r = NULL;
    memset(&hp, 0, sizeof hp);
    hp.Type = heap;
    memset(&d, 0, sizeof d);
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = 1;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d, state, NULL,
                                                    &IID_ID3D12Resource, (void **)&r)))
        return NULL;
    return r;
}

/* n bytes of this frame's upload memory, aligned: their address for the CPU,
 * and the buffer and offset for the GPU */
static uint8_t *up_take(size_t n, size_t align, ID3D12Resource **res, UINT64 *off)
{
    slot *s = &s_slots[s_slot];
    frame_open();
    for (; s->cur < s->nch; s->cur++) {
        chunk *c = &s->ch[s->cur];
        size_t at = (c->used + align - 1) & ~(align - 1);
        if (at + n <= c->cap) {
            c->used = at + n;
            *res = c->res;
            *off = at;
            return c->map + at;
        }
    }
    if (s->nch < CHUNKS) {
        chunk *c = &s->ch[s->nch];
        D3D12_RANGE none = { 0, 0 };
        memset(c, 0, sizeof *c);
        c->cap = n > CHUNK ? (n + 0xFFFF) & ~(size_t)0xFFFF : CHUNK;
        if (!(c->res = buffer_make(D3D12_HEAP_TYPE_UPLOAD, c->cap, D3D12_RESOURCE_STATE_GENERIC_READ)))
            return NULL;
        if (FAILED(ID3D12Resource_Map(c->res, 0, &none, (void **)&c->map))) {
            REL(c->res);
            return NULL;
        }
        c->va = ID3D12Resource_GetGPUVirtualAddress(c->res);
        s->cur = s->nch++;
        c->used = n;
        *res = c->res;
        *off = 0;
        return c->map;
    }
    return NULL;
}

static D3D12_GPU_VIRTUAL_ADDRESS up_copy(const void *p, size_t n, size_t align)
{
    ID3D12Resource *r;
    UINT64 off;
    uint8_t *m = up_take(n, align, &r, &off);
    if (!m)
        return 0;
    memcpy(m, p, n);
    return ID3D12Resource_GetGPUVirtualAddress(r) + off;
}

/* ---- descriptors ------------------------------------------------------------------------ */
static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu(int i)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = s_srv_cpu;
    h.ptr += (SIZE_T)i * s_srv_inc;
    return h;
}

static D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu(int i)
{
    D3D12_GPU_DESCRIPTOR_HANDLE h = s_srv_gpu;
    h.ptr += (UINT64)i * s_srv_inc;
    return h;
}

static D3D12_CPU_DESCRIPTOR_HANDLE rtv_cpu(int i)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = s_rtv_cpu;
    h.ptr += (SIZE_T)i * s_rtv_inc;
    return h;
}

/* ---- barriers ----------------------------------------------------------------------- */
static void barrier(ID3D12Resource *r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER b;
    memset(&b, 0, sizeof b);
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    ID3D12GraphicsCommandList_ResourceBarrier(s_cl, 1, &b);
}

/* ---- textures ------------------------------------------------------------------------- */
static D3D12_RESOURCE_DESC tex_desc(int w, int h, DXGI_FORMAT fmt, D3D12_RESOURCE_FLAGS flags)
{
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof d);
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = (UINT64)w;
    d.Height = (UINT)h;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = fmt;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = flags;
    return d;
}

static int tex_make(dtex *t, const uint8_t *px, int w, int h, DXGI_FORMAT fmt)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC d = tex_desc(w, h, fmt, D3D12_RESOURCE_FLAG_NONE);
    ID3D12Resource *src;
    UINT64 off;
    UINT pitch = ((UINT)w * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(UINT)(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    uint8_t *m;
    int j;
    memset(t, 0, sizeof *t);
    if (!s_nfree)
        return 0;
    memset(&hp, 0, sizeof hp);
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST,
                                                    NULL, &IID_ID3D12Resource, (void **)&t->res)))
        return 0;
    m = up_take((size_t)pitch * (size_t)h, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, &src, &off);
    if (!m || s_npend == s_cappend) {
        if (m && s_npend == s_cappend) {
            int c = s_cappend ? s_cappend * 2 : 256;
            pend *q = (pend *)realloc(s_pend, (size_t)c * sizeof *q);
            if (q) {
                s_pend = q;
                s_cappend = c;
            }
        }
        if (!m || s_npend == s_cappend) {
            REL(t->res);
            return 0;
        }
    }
    for (j = 0; j < h; j++)
        memcpy(m + (size_t)j * pitch, px + (size_t)j * (size_t)w * 4, (size_t)w * 4);
    s_pend[s_npend].dst = t->res;
    s_pend[s_npend].src = src;
    s_pend[s_npend].off = off;
    s_pend[s_npend].w = w;
    s_pend[s_npend].h = h;
    s_pend[s_npend].pitch = pitch;
    s_pend[s_npend].fmt = fmt;
    s_npend++;
    t->desc = s_free[--s_nfree];
    ID3D12Device_CreateShaderResourceView(s_dev, t->res, NULL, srv_cpu(t->desc));
    return 1;
}

static void tex_retire(dtex *t)
{
    retire((IUnknown *)t->res, t->desc);
    t->res = NULL;
    t->desc = 0;
}

static uint32_t d12_texture(uint32_t tid, const uint8_t *rgba, int w, int h)
{
    if (tid == 0) {
        for (tid = s_next_id; tid < TEX_MAX && s_tex[tid].res; tid++)
            ;
        if (tid >= TEX_MAX)
            for (tid = 1; tid < TEX_MAX && s_tex[tid].res; tid++)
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

static void d12_texture_free(uint32_t tid)
{
    if (tid && tid < TEX_MAX) {
        brrec_batch_end();
        tex_retire(&s_tex[tid]);
        if (tid < s_next_id)
            s_next_id = tid;
    }
}

/* ---- pipelines ------------------------------------------------------------------------ */
static D3D12_BLEND bf(int k, int src)
{
    switch (k) {
    case 0:   return D3D12_BLEND_ZERO;
    case 1:   return D3D12_BLEND_SRC_ALPHA;
    case 2:   return src ? D3D12_BLEND_DEST_COLOR : D3D12_BLEND_SRC_COLOR;
    case 3:   return D3D12_BLEND_ONE;                   /* no destination alpha: it reads as one */
    case 4:   return D3D12_BLEND_ONE;
    case 5:   return D3D12_BLEND_INV_SRC_ALPHA;
    case 6:   return src ? D3D12_BLEND_INV_DEST_COLOR : D3D12_BLEND_INV_SRC_COLOR;
    case 7:   return D3D12_BLEND_ZERO;
    case 0xF: return D3D12_BLEND_ZERO;                  /* min(src alpha, 1 - dst alpha), dst alpha one */
    default:  return D3D12_BLEND_ONE;
    }
}

static void pso_base(D3D12_GRAPHICS_PIPELINE_STATE_DESC *d)
{
    memset(d, 0, sizeof *d);
    d->pRootSignature = s_root;
    d->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d->RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d->RasterizerState.DepthClipEnable = TRUE;
    d->SampleMask = 0xFFFFFFFFu;
    d->PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d->NumRenderTargets = 1;
    d->RTVFormats[0] = FMT;
    d->SampleDesc.Count = 1;
}

static ID3D12PipelineState *pso_for(int src, int dst, int on, int fn, int write)
{
    static const D3D12_COMPARISON_FUNC k_cmp[8] = {
        D3D12_COMPARISON_FUNC_NEVER, D3D12_COMPARISON_FUNC_LESS, D3D12_COMPARISON_FUNC_EQUAL,
        D3D12_COMPARISON_FUNC_LESS_EQUAL, D3D12_COMPARISON_FUNC_GREATER, D3D12_COMPARISON_FUNC_NOT_EQUAL,
        D3D12_COMPARISON_FUNC_GREATER_EQUAL, D3D12_COMPARISON_FUNC_ALWAYS,
    };
    static const D3D12_INPUT_ELEMENT_DESC el[5] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "DEPTH", 0, DXGI_FORMAT_R32_FLOAT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "OOW", 0, DXGI_FORMAT_R32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    ID3D12PipelineState **pp = &s_pso[src & 15][dst & 15][on != 0][fn & 7][write != 0];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    D3D12_RENDER_TARGET_BLEND_DESC *b;
    if (*pp)
        return *pp;
    src &= 15;
    dst &= 15;
    pso_base(&d);
    d.VS.pShaderBytecode = s_bc_vs;
    d.VS.BytecodeLength = s_bc_vs_n;
    d.PS.pShaderBytecode = s_bc_ps;
    d.PS.BytecodeLength = s_bc_ps_n;
    d.InputLayout.pInputElementDescs = el;
    d.InputLayout.NumElements = 5;
    b = &d.BlendState.RenderTarget[0];
    b->RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
    b->LogicOp = D3D12_LOGIC_OP_NOOP;
    b->SrcBlend = D3D12_BLEND_ONE;
    b->DestBlend = D3D12_BLEND_ZERO;
    b->BlendOp = D3D12_BLEND_OP_ADD;
    b->SrcBlendAlpha = D3D12_BLEND_ZERO;
    b->DestBlendAlpha = D3D12_BLEND_ONE;
    b->BlendOpAlpha = D3D12_BLEND_OP_ADD;
    if (!(src == 4 && dst == 0)) {
        b->BlendEnable = TRUE;
        b->SrcBlend = bf(src, 1);
        b->DestBlend = bf(dst, 0);
    }
    d.DepthStencilState.DepthEnable = on != 0;
    d.DepthStencilState.DepthWriteMask = on && write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = on ? k_cmp[fn & 7] : D3D12_COMPARISON_FUNC_ALWAYS;
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    if (FAILED(ID3D12Device_CreateGraphicsPipelineState(s_dev, &d, &IID_ID3D12PipelineState, (void **)pp)))
        *pp = NULL;
    return *pp;
}

/* the sharp bilinear pass: the present scaled, and LFB writes placed anywhere
 * but their own pixels (drawn with no depth target bound) */
static int pso_sharp(void)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    pso_base(&d);
    d.VS.pShaderBytecode = s_bc_vs_sharp;
    d.VS.BytecodeLength = s_bc_vs_sharp_n;
    d.PS.pShaderBytecode = s_bc_ps_sharp;
    d.PS.BytecodeLength = s_bc_ps_sharp_n;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.DepthStencilState.DepthEnable = FALSE;
    d.DSVFormat = DXGI_FORMAT_UNKNOWN;
    return SUCCEEDED(ID3D12Device_CreateGraphicsPipelineState(s_dev, &d, &IID_ID3D12PipelineState, (void **)&s_pso_sharp));
}

/* b0 the draw's state, t1 the screen map: root descriptors; t0 and s0: tables */
static int root_make(void)
{
    D3D12_DESCRIPTOR_RANGE rg[2];
    D3D12_ROOT_PARAMETER p[4];
    D3D12_ROOT_SIGNATURE_DESC d;
    ID3DBlob *blob = NULL, *err = NULL;
    HRESULT hr;
    memset(rg, 0, sizeof rg);
    memset(p, 0, sizeof p);
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[0].Descriptor.ShaderRegister = 0;
    p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    p[1].Descriptor.ShaderRegister = 1;
    p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    rg[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    rg[0].NumDescriptors = 1;
    rg[0].BaseShaderRegister = 0;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[2].DescriptorTable.NumDescriptorRanges = 1;
    p[2].DescriptorTable.pDescriptorRanges = &rg[0];
    p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rg[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
    rg[1].NumDescriptors = 1;
    rg[1].BaseShaderRegister = 0;
    p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[3].DescriptorTable.NumDescriptorRanges = 1;
    p[3].DescriptorTable.pDescriptorRanges = &rg[1];
    p[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    memset(&d, 0, sizeof d);
    d.NumParameters = 4;
    d.pParameters = p;
    d.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    hr = s_serialize(&d, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
    if (FAILED(hr)) {
        if (err)
            fprintf(stderr, "brr: d3d12 root signature: %s\n", (const char *)ID3D10Blob_GetBufferPointer(err));
        REL(err);
        REL(blob);
        return 0;
    }
    hr = ID3D12Device_CreateRootSignature(s_dev, 0, ID3D10Blob_GetBufferPointer(blob), ID3D10Blob_GetBufferSize(blob),
                                          &IID_ID3D12RootSignature, (void **)&s_root);
    REL(err);
    REL(blob);
    return SUCCEEDED(hr);
}

/* ---- the targets ------------------------------------------------------------------------ */
static void targets_free(void)
{
    REL(s_col);
    REL(s_dep);
    REL(s_read);
    s_read_size = 0;
}

/* the colour target rests in RENDER_TARGET, the depth in DEPTH_WRITE; called
 * with the GPU idle (its descriptors are written in place) */
static int targets_make(void)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC d;
    D3D12_CLEAR_VALUE cv;
    D3D12_DEPTH_STENCIL_VIEW_DESC dv;
    memset(&hp, 0, sizeof hp);
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    d = tex_desc(s_rw, s_rh, FMT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    memset(&cv, 0, sizeof cv);
    cv.Format = FMT;
    cv.Color[3] = 1.0f;
    if (FAILED(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                    D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, &IID_ID3D12Resource,
                                                    (void **)&s_col)))
        return 0;
    d = tex_desc(s_rw, s_rh, DXGI_FORMAT_D32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
    memset(&cv, 0, sizeof cv);
    cv.Format = DXGI_FORMAT_D32_FLOAT;
    cv.DepthStencil.Depth = 1.0f;
    if (FAILED(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                    D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv, &IID_ID3D12Resource,
                                                    (void **)&s_dep)))
        return 0;
    ID3D12Device_CreateRenderTargetView(s_dev, s_col, NULL, rtv_cpu(0));
    memset(&dv, 0, sizeof dv);
    dv.Format = DXGI_FORMAT_D32_FLOAT;
    dv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    ID3D12Device_CreateDepthStencilView(s_dev, s_dep, &dv, s_dsv_cpu);
    ID3D12Device_CreateShaderResourceView(s_dev, s_col, NULL, srv_cpu(0));
    return 1;
}

static int s_targets_fresh;             /* cleared before the next frame's first draw */

static void targets_resize(int w, int h)
{
    wait_idle();
    targets_free();
    s_rw = w;
    s_rh = h;
    if (!targets_make())
        fprintf(stderr, "brr: d3d12 targets %dx%d failed\n", w, h);
    s_targets_fresh = 1;
}

/* ---- the swapchain --------------------------------------------------------------------- */
static void swap_buffers_free(void)
{
    int i;
    for (i = 0; i < NB; i++)
        REL(s_bb[i]);
}

static int swap_buffers_get(void)
{
    int i;
    for (i = 0; i < NB; i++) {
        if (FAILED(IDXGISwapChain3_GetBuffer(s_swap, (UINT)i, &IID_ID3D12Resource, (void **)&s_bb[i]))) {
            swap_buffers_free();
            return 0;
        }
        ID3D12Device_CreateRenderTargetView(s_dev, s_bb[i], NULL, rtv_cpu(1 + i));
    }
    return 1;
}

static int swap_make(void)
{
    DXGI_SWAP_CHAIN_DESC1 d;
    IDXGISwapChain1 *sc1 = NULL;
    int w, h;
    if (!s_hwnd || !d3dc_window_drawable(s_hwnd))
        return 0;
    d3dc_client_size(s_hwnd, &w, &h);
    memset(&d, 0, sizeof d);
    d.Width = (UINT)w;
    d.Height = (UINT)h;
    d.Format = FMT;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = NB;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(IDXGIFactory2_CreateSwapChainForHwnd(s_factory, (IUnknown *)s_queue, (HWND)s_hwnd, &d, NULL, NULL, &sc1)))
        return 0;
    if (FAILED(IDXGISwapChain1_QueryInterface(sc1, &IID_IDXGISwapChain3, (void **)&s_swap))) {
        REL(sc1);
        return 0;
    }
    REL(sc1);
    IDXGIFactory2_MakeWindowAssociation(s_factory, (HWND)s_hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    s_swap_w = w;
    s_swap_h = h;
    if (!swap_buffers_get()) {
        REL(s_swap);
        return 0;
    }
    return 1;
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
    wait_idle();
    swap_buffers_free();
    if (FAILED(IDXGISwapChain3_ResizeBuffers(s_swap, NB, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0)) ||
        (s_swap_w = w, s_swap_h = h, !swap_buffers_get())) {
        swap_buffers_free();
        REL(s_swap);
    }
}

/* ---- start-up and the end ------------------------------------------------------------- */
static void xt_identity(void)
{
    int i;
    for (i = 0; i < BRR_XF_MAX; i++) {
        s_xt_tab[i][0] = 2.0f / s_w;  s_xt_tab[i][1] = -1;
        s_xt_tab[i][2] = -2.0f / s_h; s_xt_tab[i][3] = 1;
    }
}

static int heap_make(D3D12_DESCRIPTOR_HEAP_TYPE type, UINT n, int visible, ID3D12DescriptorHeap **h)
{
    D3D12_DESCRIPTOR_HEAP_DESC d;
    memset(&d, 0, sizeof d);
    d.Type = type;
    d.NumDescriptors = n;
    d.Flags = visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    return SUCCEEDED(ID3D12Device_CreateDescriptorHeap(s_dev, &d, &IID_ID3D12DescriptorHeap, (void **)h));
}

static int make_state(void)
{
    int f, i;
    static const uint8_t white[4] = { 255, 255, 255, 255 };
    if (!heap_make(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, DESC_MAX, 1, &s_srv_heap) ||
        !heap_make(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 8, 1, &s_smp_heap) ||
        !heap_make(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 + NB, 0, &s_rtv_heap) ||
        !heap_make(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, 0, &s_dsv_heap))
        return 0;
    s_srv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_srv_heap, &s_srv_cpu);
    s_srv_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(s_srv_heap, &s_srv_gpu);
    s_smp_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_smp_heap, &s_smp_cpu);
    s_smp_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(s_smp_heap, &s_smp_gpu);
    s_rtv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_rtv_heap, &s_rtv_cpu);
    s_dsv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_dsv_heap, &s_dsv_cpu);
    s_srv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(s_dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    s_smp_inc = ID3D12Device_GetDescriptorHandleIncrementSize(s_dev, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    s_rtv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(s_dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    s_nfree = 0;
    for (i = DESC_MAX - 1; i >= 1; i--)             /* (0: the colour target, for the present) */
        s_free[s_nfree++] = i;
    for (f = 0; f < 8; f++) {
        D3D12_SAMPLER_DESC sd;
        D3D12_CPU_DESCRIPTOR_HANDLE h = s_smp_cpu;
        memset(&sd, 0, sizeof sd);
        sd.Filter = (f & 4) ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
        sd.AddressU = (f & 2) ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sd.AddressV = (f & 1) ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sd.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sd.MaxLOD = 0.25f;
        h.ptr += (SIZE_T)f * s_smp_inc;
        ID3D12Device_CreateSampler(s_dev, &sd, h);
    }
    if (!(s_bc_vs = d3dc_compile(k_brr_hlsl, "vs_main", "vs_5_0", &s_bc_vs_n)) ||
        !(s_bc_ps = d3dc_compile(k_brr_hlsl, "ps_main", "ps_5_0", &s_bc_ps_n)) ||
        !(s_bc_vs_sharp = d3dc_compile(k_brr_hlsl, "vs_sharp", "vs_5_0", &s_bc_vs_sharp_n)) ||
        !(s_bc_ps_sharp = d3dc_compile(k_brr_hlsl, "ps_sharp", "ps_5_0", &s_bc_ps_sharp_n)))
        return 0;
    if (!root_make() || !pso_sharp() || !pso_for(4, 0, 1, 1, 1))
        return 0;
    return tex_make(&s_white, white, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
}

static void teardown(void)
{
    int i, a, b, c, d, e;
    if (s_queue && s_fence)
        wait_idle();
    reap(1);
    for (i = 0; i < TEX_MAX; i++)
        REL(s_tex[i].res);
    REL(s_white.res);
    s_npend = 0;
    for (i = 0; i < NF; i++) {
        int k;
        for (k = 0; k < s_slots[i].nch; k++)
            REL(s_slots[i].ch[k].res);
        REL(s_slots[i].alloc);
        memset(&s_slots[i], 0, sizeof s_slots[i]);
    }
    for (a = 0; a < 16; a++)
        for (b = 0; b < 16; b++)
            for (c = 0; c < 2; c++)
                for (d = 0; d < 8; d++)
                    for (e = 0; e < 2; e++)
                        REL(s_pso[a][b][c][d][e]);
    REL(s_pso_sharp);
    REL(s_root);
    swap_buffers_free();
    REL(s_swap);
    targets_free();
    REL(s_srv_heap);
    REL(s_smp_heap);
    REL(s_rtv_heap);
    REL(s_dsv_heap);
    REL(s_cl);
    REL(s_fence);
    REL(s_queue);
    REL(s_factory);
    REL(s_dev);
    if (s_event) {
        CloseHandle(s_event);
        s_event = NULL;
    }
    free(s_bc_vs); free(s_bc_ps); free(s_bc_vs_sharp); free(s_bc_ps_sharp);
    s_bc_vs = s_bc_ps = s_bc_vs_sharp = s_bc_ps_sharp = NULL;
    s_open = 0;
}

static int device_make(void)
{
    HMODULE dll = LoadLibraryA("d3d12.dll");
    PFN_D3D12_CREATE_DEVICE create;
    D3D12_COMMAND_QUEUE_DESC qd;
    int i;
    if (!dll)
        return 0;
    create = (PFN_D3D12_CREATE_DEVICE)(void *)GetProcAddress(dll, "D3D12CreateDevice");
    s_serialize = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)(void *)GetProcAddress(dll, "D3D12SerializeRootSignature");
    if (!create || !s_serialize)
        return 0;
    if (getenv("D3D_DEBUG")) {
        PFN_D3D12_GET_DEBUG_INTERFACE dbg = (PFN_D3D12_GET_DEBUG_INTERFACE)(void *)GetProcAddress(dll, "D3D12GetDebugInterface");
        ID3D12Debug *d = NULL;
        if (dbg && SUCCEEDED(dbg(&IID_ID3D12Debug, (void **)&d))) {
            ID3D12Debug_EnableDebugLayer(d);
            REL(d);
        }
    }
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory2, (void **)&s_factory)))
        return 0;
    if (FAILED(create(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&s_dev)))
        return 0;
    memset(&qd, 0, sizeof qd);
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(ID3D12Device_CreateCommandQueue(s_dev, &qd, &IID_ID3D12CommandQueue, (void **)&s_queue)) ||
        FAILED(ID3D12Device_CreateFence(s_dev, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&s_fence)) ||
        !(s_event = CreateEventA(NULL, FALSE, FALSE, NULL)))
        return 0;
    for (i = 0; i < NF; i++)
        if (FAILED(ID3D12Device_CreateCommandAllocator(s_dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator,
                                                       (void **)&s_slots[i].alloc)))
            return 0;
    if (FAILED(ID3D12Device_CreateCommandList(s_dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, s_slots[0].alloc, NULL,
                                              &IID_ID3D12GraphicsCommandList, (void **)&s_cl)))
        return 0;
    ID3D12GraphicsCommandList_Close(s_cl);
    return 1;
}

static int d12_open(int width, int height)
{
    const char *e;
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
    xt_identity();
    if (!device_make() || !make_state() || !targets_make()) {
        teardown();
        return 0;
    }
    s_targets_fresh = 1;
    s_hwnd = s_offscreen ? NULL : host_window_handle();
    if (s_hwnd && d3dc_window_drawable(s_hwnd)) {
        if (!swap_make()) {                         /* (Direct3D 11 may present where this cannot) */
            fprintf(stderr, "brr: d3d12 swapchain failed\n");
            teardown();
            return 0;
        }
        if (s_swap_w != s_rw || s_swap_h != s_rh)
            targets_resize(s_swap_w, s_swap_h);
    }
    e = getenv("BR_SHOT");
    if (e && sscanf(e, "%ld:%1023s", &s_shot_frame, s_shot_path) != 2)
        s_shot_frame = -1;
    fprintf(stderr, "brr: d3d12 renderer %dx%d\n", s_w, s_h);
    return 1;
}

static void d12_close(void)
{
    if (s_dev)
        wait_idle();
}

/* ---- recording -------------------------------------------------------------------------- */
static void d12_draw(const brr_state *st, const brr_vertex *v, int n)
{
    const dtex *t = st->texture && st->texture < TEX_MAX && s_tex[st->texture].res ? &s_tex[st->texture] : &s_white;
    brrec_draw(st, v, n, s_w, s_h, s_rw, s_rh, (uintptr_t)t->desc);
}

static void d12_clear(uint32_t argb, float depth, int colour, int depthbuf, const brr_state *clip)
{
    brrec_clear(argb, depth, colour, depthbuf, clip, s_rw, s_rh);
}

static void d12_lfb_write(int x, int y, int w, int h, const uint16_t *p, int stride, const int d[4])
{
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > s_w || y + h > s_h)
        return;
    if (d[0] != x || d[1] != y || d[2] != x + w || d[3] != y + h) {
        /* placed anywhere but its own pixels: a texture of its own, drawn over
         * target rectangle d sharp bilinear */
        dtex t;
        size_t at = brrec_pixels(w, h, p, stride);
        int ok = at != (size_t)-1 && tex_make(&t, brrec.px + at, w, h, FMT);
        if (at != (size_t)-1)
            brrec.npx = at;                          /* (its pixels are the texture's now) */
        if (!ok)
            return;
        brrec_lfb_scaled(d, (uintptr_t)t.desc);
        tex_retire(&t);                             /* released once the frame is done */
        return;
    }
    brrec_lfb(x, y, w, h, p, stride);
}

static void d12_target(int *w, int *h)
{
    *w = s_rw;
    *h = s_rh;
}

static void d12_xf(const float (*t)[4], int n)
{
    if (n > BRR_XF_MAX)
        n = BRR_XF_MAX;
    memcpy(s_xt_tab, t, (size_t)n * 16);
}

/* ---- the replay --------------------------------------------------------------------------- */
static void viewport(float x, float y, float w, float h)
{
    D3D12_VIEWPORT v;
    v.TopLeftX = x;
    v.TopLeftY = y;
    v.Width = w;
    v.Height = h;
    v.MinDepth = 0;
    v.MaxDepth = 1;
    ID3D12GraphicsCommandList_RSSetViewports(s_cl, 1, &v);
}

static void scissor(int x0, int y0, int x1, int y1)
{
    D3D12_RECT r;
    r.left = x0;
    r.top = y0;
    r.right = x1;
    r.bottom = y1;
    ID3D12GraphicsCommandList_RSSetScissorRects(s_cl, 1, &r);
}

static void smp_bind(int i)
{
    D3D12_GPU_DESCRIPTOR_HANDLE h = s_smp_gpu;
    h.ptr += (UINT64)i * s_smp_inc;
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(s_cl, 3, h);
}

/* the frame's own target and the main pipeline's bindings */
static void bind_main(D3D12_GPU_VIRTUAL_ADDRESS vb, D3D12_GPU_VIRTUAL_ADDRESS xt)
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu(0);
    D3D12_VERTEX_BUFFER_VIEW vv;
    ID3D12GraphicsCommandList_OMSetRenderTargets(s_cl, 1, &rtv, FALSE, &s_dsv_cpu);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(s_cl, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (vb) {
        vv.BufferLocation = vb;
        vv.SizeInBytes = brrec.nvtx * (UINT)sizeof(BrrV);
        vv.StrideInBytes = sizeof(BrrV);
        ID3D12GraphicsCommandList_IASetVertexBuffers(s_cl, 0, 1, &vv);
    }
    if (xt)
        ID3D12GraphicsCommandList_SetGraphicsRootShaderResourceView(s_cl, 1, xt);
    viewport(0, 0, (float)s_rw, (float)s_rh);
}

static void replay(void)
{
    D3D12_GPU_VIRTUAL_ADDRESS vb = 0, xt;
    struct {
        ID3D12PipelineState *pso;
        uintptr_t tex;
        int smp, u;
        int sc[4];
    } b;
    int i;

    if (brrec.nvtx && !(vb = up_copy(brrec.vtx, (size_t)brrec.nvtx * sizeof(BrrV), 256)))
        return;
    if (!(xt = up_copy(s_xt_tab, sizeof s_xt_tab, 256)))
        return;
    if (brrec.nus > s_capuva) {
        D3D12_GPU_VIRTUAL_ADDRESS *q = (D3D12_GPU_VIRTUAL_ADDRESS *)realloc(s_uva, (size_t)brrec.capus * sizeof *q);
        if (!q)
            return;
        s_uva = q;
        s_capuva = brrec.capus;
    }
    if (brrec.nus)
        memset(s_uva, 0, (size_t)brrec.nus * sizeof *s_uva);
    if (s_targets_fresh) {
        static const float black[4] = { 0, 0, 0, 1 };
        ID3D12GraphicsCommandList_ClearRenderTargetView(s_cl, rtv_cpu(0), black, 0, NULL);
        ID3D12GraphicsCommandList_ClearDepthStencilView(s_cl, s_dsv_cpu, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, NULL);
        s_targets_fresh = 0;
    }
    bind_main(vb, xt);
    memset(&b, 0xFF, sizeof b);                     /* (nothing bound yet) */
    b.pso = NULL;
    for (i = 0; i < brrec.nops; i++) {
        const rec_op *o = &brrec.ops[i];
        switch (o->kind) {
        case REC_DRAW: {
            ID3D12PipelineState *p;
            if (!o->count || !(p = pso_for(o->blend_src, o->blend_dst, o->depth_on, o->depth_fn, o->depth_write)))
                break;
            if (b.pso != p) {
                ID3D12GraphicsCommandList_SetPipelineState(s_cl, p);
                b.pso = p;
            }
            if (b.u != o->u) {
                if (!s_uva[o->u] && !(s_uva[o->u] = up_copy(&brrec.us[o->u], sizeof(BrrU), 256)))
                    break;
                ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(s_cl, 0, s_uva[o->u]);
                b.u = o->u;
            }
            if (b.tex != o->tex) {
                ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(s_cl, 2, srv_gpu((int)o->tex));
                b.tex = o->tex;
            }
            if (b.smp != o->smp) {
                smp_bind(o->smp);
                b.smp = o->smp;
            }
            if (memcmp(b.sc, o->sc, sizeof b.sc)) {
                scissor(o->sc[0], o->sc[1], o->sc[2], o->sc[3]);
                memcpy(b.sc, o->sc, sizeof b.sc);
            }
            ID3D12GraphicsCommandList_DrawInstanced(s_cl, o->count, 1, o->first, 0);
            break;
        }
        case REC_CLEAR: {
            D3D12_RECT r;
            r.left = o->sc[0];
            r.top = o->sc[1];
            r.right = o->sc[2];
            r.bottom = o->sc[3];
            if (o->colour)
                ID3D12GraphicsCommandList_ClearRenderTargetView(s_cl, rtv_cpu(0), o->rgba, 1, &r);
            if (o->depthbuf)
                ID3D12GraphicsCommandList_ClearDepthStencilView(s_cl, s_dsv_cpu, D3D12_CLEAR_FLAG_DEPTH, o->depth, 0, 1, &r);
            break;
        }
        case REC_LFB: {
            D3D12_TEXTURE_COPY_LOCATION src, dst;
            ID3D12Resource *res;
            UINT64 off;
            UINT pitch = ((UINT)o->w * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
                         ~(UINT)(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
            uint8_t *m = up_take((size_t)pitch * (size_t)o->h, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, &res, &off);
            int j;
            if (!m)
                break;
            for (j = 0; j < o->h; j++)
                memcpy(m + (size_t)j * pitch, brrec.px + o->px + (size_t)j * (size_t)o->w * 4, (size_t)o->w * 4);
            memset(&src, 0, sizeof src);
            src.pResource = res;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = off;
            src.PlacedFootprint.Footprint.Format = FMT;
            src.PlacedFootprint.Footprint.Width = (UINT)o->w;
            src.PlacedFootprint.Footprint.Height = (UINT)o->h;
            src.PlacedFootprint.Footprint.Depth = 1;
            src.PlacedFootprint.Footprint.RowPitch = pitch;
            memset(&dst, 0, sizeof dst);
            dst.pResource = s_col;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            barrier(s_col, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
            ID3D12GraphicsCommandList_CopyTextureRegion(s_cl, &dst, (UINT)o->x, (UINT)o->y, 0, &src, NULL);
            barrier(s_col, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
            break;
        }
        case REC_LFB_SCALED: {
            D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu(0);
            ID3D12GraphicsCommandList_OMSetRenderTargets(s_cl, 1, &rtv, FALSE, NULL);
            ID3D12GraphicsCommandList_SetPipelineState(s_cl, s_pso_sharp);
            ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(s_cl, 2, srv_gpu((int)o->tex));
            smp_bind(7);
            scissor(o->x < 0 ? 0 : o->x, o->y < 0 ? 0 : o->y, o->x + o->w, o->y + o->h);
            viewport((float)o->x, (float)o->y, (float)o->w, (float)o->h);
            ID3D12GraphicsCommandList_DrawInstanced(s_cl, 3, 1, 0, 0);
            bind_main(0, 0);                        /* (the vertex buffer and screen map stay bound) */
            memset(&b, 0xFF, sizeof b);
            b.pso = NULL;
            break;
        }
        }
    }
}

/* the frame onto swapchain buffer bb: copied when they are one size, else
 * scaled sharp bilinear, letterboxed */
static void to_window(int bb)
{
    ID3D12Resource *r = s_bb[bb];
    if (s_rw == s_swap_w && s_rh == s_swap_h) {
        barrier(s_col, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        barrier(r, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
        ID3D12GraphicsCommandList_CopyResource(s_cl, r, s_col);
        barrier(r, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
        barrier(s_col, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else {
        static const float black[4] = { 0, 0, 0, 1 };
        double k = fmin((double)s_swap_w / s_rw, (double)s_swap_h / s_rh);
        float dw = (float)(s_rw * k), dh = (float)(s_rh * k);
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu(1 + bb);
        barrier(s_col, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        barrier(r, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        ID3D12GraphicsCommandList_OMSetRenderTargets(s_cl, 1, &rtv, FALSE, NULL);
        ID3D12GraphicsCommandList_ClearRenderTargetView(s_cl, rtv, black, 0, NULL);
        ID3D12GraphicsCommandList_SetPipelineState(s_cl, s_pso_sharp);
        ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(s_cl, 2, srv_gpu(0));
        smp_bind(7);
        scissor(0, 0, s_swap_w, s_swap_h);
        viewport(((float)s_swap_w - dw) * 0.5f, ((float)s_swap_h - dh) * 0.5f, dw, dh);
        ID3D12GraphicsCommandList_DrawInstanced(s_cl, 3, 1, 0, 0);
        barrier(r, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        barrier(s_col, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
}

/* the frame copied out for reading once the GPU is done (read_back) */
static UINT s_read_pitch;

static int read_record(void)
{
    D3D12_TEXTURE_COPY_LOCATION src, dst;
    UINT pitch = ((UINT)s_rw * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(UINT)(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    UINT64 size = (UINT64)pitch * (UINT64)s_rh;
    if (!s_read || s_read_size < size) {
        REL(s_read);
        if (!(s_read = buffer_make(D3D12_HEAP_TYPE_READBACK, size, D3D12_RESOURCE_STATE_COPY_DEST)))
            return 0;
        s_read_size = size;
    }
    s_read_pitch = pitch;
    memset(&src, 0, sizeof src);
    src.pResource = s_col;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    memset(&dst, 0, sizeof dst);
    dst.pResource = s_read;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = FMT;
    dst.PlacedFootprint.Footprint.Width = (UINT)s_rw;
    dst.PlacedFootprint.Footprint.Height = (UINT)s_rh;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = pitch;
    barrier(s_col, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    ID3D12GraphicsCommandList_CopyTextureRegion(s_cl, &dst, 0, 0, 0, &src, NULL);
    barrier(s_col, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    return 1;
}

static int read_back(void)
{
    D3D12_RANGE rr = { 0, (SIZE_T)s_read_size }, none = { 0, 0 };
    uint8_t *m;
    int j;
    wait_value(s_fence_val);
    if (FAILED(ID3D12Resource_Map(s_read, 0, &rr, (void **)&m)))
        return 0;
    if (s_last_w != s_rw || s_last_h != s_rh) {
        free(s_last);
        s_last = (uint8_t *)malloc((size_t)s_rw * (size_t)s_rh * 4);
        s_last_w = s_rw;
        s_last_h = s_rh;
    }
    for (j = 0; s_last && j < s_rh; j++)
        memcpy(s_last + (size_t)j * (size_t)s_rw * 4, m + (size_t)j * s_read_pitch, (size_t)s_rw * 4);
    ID3D12Resource_Unmap(s_read, 0, &none);
    return s_last != NULL;
}

/* the textures made since the last submission, copied in (first on the list
 * that submits next: their upload memory is that frame's) */
static void pend_flush(void)
{
    int i;
    for (i = 0; i < s_npend; i++) {
        D3D12_TEXTURE_COPY_LOCATION src, dst;
        memset(&src, 0, sizeof src);
        src.pResource = s_pend[i].src;
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = s_pend[i].off;
        src.PlacedFootprint.Footprint.Format = s_pend[i].fmt;
        src.PlacedFootprint.Footprint.Width = (UINT)s_pend[i].w;
        src.PlacedFootprint.Footprint.Height = (UINT)s_pend[i].h;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = s_pend[i].pitch;
        memset(&dst, 0, sizeof dst);
        dst.pResource = s_pend[i].dst;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        ID3D12GraphicsCommandList_CopyTextureRegion(s_cl, &dst, 0, 0, 0, &src, NULL);
        barrier(s_pend[i].dst, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    s_npend = 0;
}

static void d12_present(void)
{
    slot *s;
    ID3D12DescriptorHeap *heaps[2];
    int show, bb = 0, reading, want_shot = (long)(s_frame + 1) == s_shot_frame || s_want_read;
    HRESULT hr;

    brrec_batch_end();
    frame_open();
    s = &s_slots[s_slot];
    if (FAILED(ID3D12CommandAllocator_Reset(s->alloc)) ||
        FAILED(ID3D12GraphicsCommandList_Reset(s_cl, s->alloc, NULL)))
        goto done;
    pend_flush();
    heaps[0] = s_srv_heap;
    heaps[1] = s_smp_heap;
    ID3D12GraphicsCommandList_SetDescriptorHeaps(s_cl, 2, heaps);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(s_cl, s_root);
    replay();
    reading = want_shot && read_record();
    show = !s_offscreen && s_hwnd && host_window_visible() && d3dc_window_drawable(s_hwnd);
    if (show && !s_swap)
        show = 0;                                   /* (made after this frame: see below) */
    if (show) {
        bb = (int)IDXGISwapChain3_GetCurrentBackBufferIndex(s_swap);
        to_window(bb);
    }
    if (FAILED(ID3D12GraphicsCommandList_Close(s_cl)))
        goto done;
    ID3D12CommandQueue_ExecuteCommandLists(s_queue, 1, (ID3D12CommandList **)&s_cl);
    brrec.ns_swap = 0;
    if (show) {
        uint64_t t = host_ticks_ns();
        hr = IDXGISwapChain3_Present(s_swap, brrec_vsync() ? 1 : 0, 0);
        brrec.ns_swap = host_ticks_ns() - t;
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
            fprintf(stderr, "brr: d3d12 device lost (0x%08lx)\n", (unsigned long)hr);
    }
    if (SUCCEEDED(ID3D12CommandQueue_Signal(s_queue, s_fence, ++s_fence_val)))
        s->fence = s_fence_val;
    if (reading && read_back() && (long)(s_frame + 1) == s_shot_frame &&
        brr_png_write(s_shot_path, s_last, s_rw, s_rh, s_rw * 4, BRR_PNG_BGRA))
        fprintf(stderr, "brr: frame %ld -> %s\n", s_shot_frame, s_shot_path);
done:
    brrec_reset();
    s_open = 0;
    s_slot = (s_slot + 1) % NF;
    s_frame++;
    /* the next frame at the window's size */
    if (!s_offscreen && s_hwnd && !s_swap && host_window_visible() && swap_make() &&
        (s_swap_w != s_rw || s_swap_h != s_rh))
        targets_resize(s_swap_w, s_swap_h);
    if (s_swap) {
        swap_follow();
        if (s_swap && (s_swap_w != s_rw || s_swap_h != s_rh))
            targets_resize(s_swap_w, s_swap_h);
    }
}

static int d12_shot(const char *path)
{
    if (!s_dev)
        return 0;
    /* the frame under way drawn and read (with none, the target still holds
     * the last one) */
    s_want_read = 1;
    d12_present();
    s_want_read = 0;
    s_frame--;
    if (!s_last)
        return 0;
    return brr_png_write(path, s_last, s_rw, s_rh, s_rw * 4, BRR_PNG_BGRA);
}

const brr_api brr_d3d12_api = {
    "Direct3D 12",
    d12_open, d12_close, d12_texture, d12_texture_free, d12_clear, d12_draw, d12_lfb_write,
    d12_target, d12_xf, d12_present, d12_shot,
};
