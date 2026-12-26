/* rdr_d3d12.c: the renderer interface (render/rdr.h) on Direct3D 12, the
 * Windows default (rdr_d3d.c chooses; rdr_d3d11.c where there is no D3D12).
 *
 * rdr_vulkan.c's design, call for call: the frame is drawn offscreen, 4x
 * multisampled with a depth buffer, at the window's resolution; the RDP's
 * combiner, tiles and alpha compare run in the pixel shader (rdr_hlsl.h)
 * from each draw's state; the blender's modes are fixed-function blends; the
 * finished frame is resolved and scaled into the window, letterboxed, through
 * the VI's gamma when it is on.
 *
 * Three frames in flight, each with its own command allocators and one
 * upload buffer, persistently mapped, holding the frame's vertices, draw
 * constants and texture data (rings reset when the frame's fence says the
 * GPU is done with it). Consecutive draws under the same state are one draw:
 * vertices go straight into the ring, and a draw is issued when the state
 * changes; only what changed is bound (pipeline, the root constant buffer,
 * the texture table, the scissor). One shader-visible descriptor heap: each
 * frame has its own run of ten-texture tables, copied from the textures'
 * descriptors when a draw's set differs from the last. One pipeline per
 * blend, depth test, depth write and decal, all made at start-up on a thread
 * of their own (or when first drawn with, if that is sooner). Textures are
 * placed in heaps of equal slots (4 to 64 KB, the small-resource alignment),
 * so making one is no allocation of video memory; their uploads are recorded
 * into a command list of their own, executed ahead of the frame's.
 *
 * DXGI's flip model with three buffers, presented at the display's refresh;
 * the frame-latency waitable object keeps the game at most two frames ahead
 * of the display. Without a window (headless) frames are drawn and read back
 * for screenshots, nothing is shown.
 *
 * Built against the real Windows headers, like the OS layer. d3d12.dll is
 * loaded at start-up, so the game runs where there is none (on Direct3D 11).
 * D3D_DEBUG=1 turns on the debug layer. */
#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>                  /* (the interfaces' IDs defined here: no dxguid) */
#include <d3d12.h>
#include <dxgi1_4.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdr_d3d_api.h"
#include "d3d/d3d_common.h"

#define NF        3                                   /* frames in flight */
#define NBACK     3                                   /* swap chain buffers */
#define FMT       DXGI_FORMAT_B8G8R8A8_UNORM
#define DFMT      DXGI_FORMAT_D32_FLOAT
#define SAMPLES   4                                   /* multisampling: the RDP's edge coverage */
#define VTX_RING  (12u << 20)                         /* a frame's vertices */
#define CB_RING   (4u << 20)                          /* a frame's draw constants */
#define TEX_RING  (8u << 20)                          /* a frame's texture uploads */
#define SLOT_SIZE (VTX_RING + CB_RING + TEX_RING)
#define CB_STRIDE 1024                                /* sizeof(RdrdU), to the 256 a root CBV needs */
#define TABLES    8192                                /* a frame's texture tables */
#define NTEX      RDRD_NTEX
#define VSTRIDE   ((UINT)sizeof(RdrVtx))
#define POOL_HEAP (4u << 20)
#define NCLS      5

#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

typedef struct tex12 { ID3D12Resource *res; int cls; uint32_t slot; int w, h; } tex12;   /* cls -1: its own heap */

typedef struct fslot {                                /* one frame in flight */
    ID3D12CommandAllocator *alloc, *up_alloc;
    ID3D12Resource *up;                               /* vertices | constants | texture data */
    uint8_t *map;
    D3D12_GPU_VIRTUAL_ADDRESS gpu;
    uint32_t vtx, cb, tex, tables;                    /* used this frame */
    UINT64 fence;                                     /* signalled when the GPU is done with it */
    tex12 *dead;                                      /* textures freed while it recorded */
    int ndead, capdead;
    IUnknown **rel;                                   /* its oversized upload buffers */
    int nrel, caprel;
} fslot;

typedef struct tpool { ID3D12Heap **heaps; int nheaps; uint32_t *free; int nfree, capfree; } tpool;
static const UINT64 k_cls[NCLS] = { 4096, 8192, 16384, 32768, 65536 };

static PFN_D3D12_CREATE_DEVICE           p_create;
static PFN_D3D12_SERIALIZE_ROOT_SIGNATURE p_serialize;

static void                  *s_hwnd;
static IDXGIFactory4         *s_factory;
static ID3D12Device          *s_dev;
static ID3D12CommandQueue    *s_queue;
static ID3D12Fence           *s_fence;
static HANDLE                 s_event;
static UINT64                 s_fval;
static fslot                  s_slot[NF];
static int                    s_cur, s_open;          /* the frame being recorded; its slot is ready */
static ID3D12GraphicsCommandList *s_list, *s_up, *s_once;
static ID3D12CommandAllocator *s_once_alloc;
static int                    s_rec, s_up_rec;
static D3D12_RESOURCE_BARRIER *s_upb;                 /* the uploads' transitions, at the end of their list */
static int                    s_nupb, s_capupb;

static ID3D12RootSignature   *s_rs;
static void                  *s_vs, *s_ps, *s_bvs, *s_bps;
static size_t                 s_vsn, s_psn, s_bvsn, s_bpsn;
static ID3D12PipelineState   *volatile s_pso[RDRD_MODES];
static ID3D12PipelineState   *s_blit;
static HANDLE                 s_warm;                 /* the thread making the pipelines */

static ID3D12DescriptorHeap  *s_heap;                 /* shader visible: [0..9] the blit's table, then the frames' */
static D3D12_CPU_DESCRIPTOR_HANDLE s_heap_cpu;
static D3D12_GPU_DESCRIPTOR_HANDLE s_heap_gpu;
static UINT                   s_inc, s_rtv_inc;
static ID3D12DescriptorHeap  *s_srv;                  /* CPU only: each texture's descriptor, by handle */
static D3D12_CPU_DESCRIPTOR_HANDLE s_srv_cpu;
static int                    s_srv_cap;
static ID3D12DescriptorHeap  *s_rtvh, *s_dsvh;        /* rtv: [0] the multisampled target, [1..] the swap chain's */
static D3D12_CPU_DESCRIPTOR_HANDLE s_rtv0, s_dsv;

static tex12                 *s_tex;                  /* handle -> texture; [0]: the empty 1x1 */
static int                    s_ntex, s_captex;
static tpool                  s_pool[NCLS];

/* the targets: s_ms (multisampled colour) and s_dep, resolved into s_color */
static ID3D12Resource        *s_ms, *s_dep, *s_color;
static int                    s_tw, s_th, s_first = 1;
static float                  s_fb_w, s_fb_h, s_scale = 1, s_sx = 1, s_sy = 1;
static uint32_t               s_frames;               /* the noise's seed */

static IDXGISwapChain3       *s_swap;
static ID3D12Resource        *s_back[NBACK];
static int                    s_sw, s_sh;
static UINT                   s_swap_flags;
static HANDLE                 s_waitable;
static int                    s_wait_credit;          /* presents the waitable object has yet to retire */

static ID3D12Resource        *s_read;
static UINT64                 s_read_size;
static uint32_t              *s_pixels;

/* the draw being gathered, and what the command list has bound */
static struct {
    int open, mode, sc[4], h[NTEX];
    UINT first, count;
    RdrdU u;
} s_b;
static RdrdU                  s_un;                   /* the draw's state, being compared */
static RdrdU                  s_ubound;
static int                    s_ubound_ok, s_mode_bound, s_tab_ok, s_sc_ok;
static int                    s_tab_h[NTEX], s_sc_bound[4];

static int d12_ok(HRESULT hr, const char *what)
{
    if (FAILED(hr))
        fprintf(stderr, "rdr_d3d12: %s: 0x%08lx\n", what, (unsigned long)hr);
    return SUCCEEDED(hr);
}
#define OK(x) d12_ok((x), #x)

static D3D12_CPU_DESCRIPTOR_HANDLE cpu_at(D3D12_CPU_DESCRIPTOR_HANDLE h, UINT i, UINT inc)
{
    h.ptr += (SIZE_T)i * inc;
    return h;
}

static void transition(ID3D12GraphicsCommandList *l, ID3D12Resource *r, D3D12_RESOURCE_STATES from,
                       D3D12_RESOURCE_STATES to, D3D12_RESOURCE_BARRIER *out)
{
    D3D12_RESOURCE_BARRIER b;
    memset(&b, 0, sizeof b);
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    if (out)
        *out = b;
    else
        ID3D12GraphicsCommandList_ResourceBarrier(l, 1, &b);
}

/* ---- fences and frames ------------------------------------------------------------- */
static void fence_wait(UINT64 v)
{
    if (v && ID3D12Fence_GetCompletedValue(s_fence) < v) {
        ID3D12Fence_SetEventOnCompletion(s_fence, v, s_event);
        WaitForSingleObject(s_event, INFINITE);
    }
}

static void gpu_idle(void)
{
    if (!s_queue)
        return;
    ID3D12CommandQueue_Signal(s_queue, s_fence, ++s_fval);
    fence_wait(s_fval);
}

static void pool_give(int c, uint32_t slot);

static void tex_release(tex12 *t)
{
    REL(t->res);
    if (t->cls >= 0)
        pool_give(t->cls, t->slot);
    memset(t, 0, sizeof *t);
}

/* the frame being recorded: its slot once the GPU has finished with its last
 * use (its rings reset, what was freed then released) */
static void slot_open(void)
{
    fslot *f = &s_slot[s_cur];
    int i;
    if (s_open)
        return;
    fence_wait(f->fence);
    for (i = 0; i < f->ndead; i++)
        tex_release(&f->dead[i]);
    f->ndead = 0;
    for (i = 0; i < f->nrel; i++)
        REL(f->rel[i]);
    f->nrel = 0;
    f->vtx = f->cb = f->tex = f->tables = 0;
    ID3D12CommandAllocator_Reset(f->alloc);
    ID3D12CommandAllocator_Reset(f->up_alloc);
    s_open = 1;
}

/* the frame's commands (its uploads first) to the GPU; the next slot is next */
static void submit(void)
{
    ID3D12CommandList *l[2];
    UINT n = 0;
    if (s_up_rec) {
        if (s_nupb)
            ID3D12GraphicsCommandList_ResourceBarrier(s_up, (UINT)s_nupb, s_upb);
        s_nupb = 0;
        ID3D12GraphicsCommandList_Close(s_up);
        l[n++] = (ID3D12CommandList *)s_up;
        s_up_rec = 0;
    }
    if (s_rec) {
        ID3D12GraphicsCommandList_Close(s_list);
        l[n++] = (ID3D12CommandList *)s_list;
        s_rec = 0;
    }
    if (n)
        ID3D12CommandQueue_ExecuteCommandLists(s_queue, n, l);
    ID3D12CommandQueue_Signal(s_queue, s_fence, ++s_fval);
    s_slot[s_cur].fence = s_fval;
    s_cur = (s_cur + 1) % NF;
    s_open = 0;
}

/* ---- textures ---------------------------------------------------------------------- */
static int pool_take(int c, ID3D12Heap **heap, UINT64 *off, uint32_t *slot)
{
    tpool *p = &s_pool[c];
    uint32_t s;
    if (!p->nfree) {
        D3D12_HEAP_DESC hd;
        ID3D12Heap *h;
        int n = (int)(POOL_HEAP / k_cls[c]), i;
        memset(&hd, 0, sizeof hd);
        hd.SizeInBytes = POOL_HEAP;
        hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        hd.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
        if (!OK(ID3D12Device_CreateHeap(s_dev, &hd, &IID_ID3D12Heap, (void **)&h)))
            return 0;
        p->heaps = (ID3D12Heap **)realloc(p->heaps, sizeof *p->heaps * (size_t)(p->nheaps + 1));
        p->capfree = (p->nheaps + 1) * n;             /* (every heap's places may be free at once) */
        p->free = (uint32_t *)realloc(p->free, sizeof *p->free * (size_t)p->capfree);
        for (i = n - 1; i >= 0; i--)
            p->free[p->nfree++] = ((uint32_t)p->nheaps << 16) | (uint32_t)i;
        p->heaps[p->nheaps++] = h;
    }
    s = p->free[--p->nfree];
    *heap = p->heaps[s >> 16];
    *off = (UINT64)(s & 0xFFFF) * k_cls[c];
    *slot = s;
    return 1;
}

static void pool_give(int c, uint32_t slot)
{
    s_pool[c].free[s_pool[c].nfree++] = slot;
}

/* room in the frame's texture ring: its buffer and offset (an upload buffer
 * of its own, released with the frame, when the ring has no room) */
static uint8_t *stage_take(UINT64 n, ID3D12Resource **buf, UINT64 *off)
{
    fslot *f = &s_slot[s_cur];
    UINT64 o = ((UINT64)f->tex + 511) & ~(UINT64)511;
    if (o + n <= TEX_RING) {
        f->tex = (uint32_t)(o + n);
        *buf = f->up;
        *off = VTX_RING + CB_RING + o;
        return f->map + *off;
    } else {
        D3D12_HEAP_PROPERTIES hp;
        D3D12_RESOURCE_DESC d;
        ID3D12Resource *r;
        void *m = NULL;
        memset(&hp, 0, sizeof hp);
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        memset(&d, 0, sizeof d);
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = n;
        d.Height = d.DepthOrArraySize = d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (!OK(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource,
                                                     (void **)&r)))
            return NULL;
        ID3D12Resource_Map(r, 0, NULL, &m);
        if (f->nrel == f->caprel) {
            f->caprel = f->caprel ? f->caprel * 2 : 16;
            f->rel = (IUnknown **)realloc(f->rel, sizeof *f->rel * (size_t)f->caprel);
        }
        f->rel[f->nrel++] = (IUnknown *)r;
        *buf = r;
        *off = 0;
        return (uint8_t *)m;
    }
}

static void up_begin(void)
{
    if (s_up_rec)
        return;
    slot_open();
    ID3D12GraphicsCommandList_Reset(s_up, s_slot[s_cur].up_alloc, NULL);
    s_up_rec = 1;
}

/* the textures' CPU descriptors: room for handle i */
static int srv_room(int i)
{
    D3D12_DESCRIPTOR_HEAP_DESC hd;
    ID3D12DescriptorHeap *h;
    D3D12_CPU_DESCRIPTOR_HANDLE c;
    int cap = s_srv_cap ? s_srv_cap : 1024;
    if (i < s_srv_cap)
        return 1;
    while (cap <= i)
        cap *= 2;
    memset(&hd, 0, sizeof hd);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = (UINT)cap;
    if (!OK(ID3D12Device_CreateDescriptorHeap(s_dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&h)))
        return 0;
    h->lpVtbl->GetCPUDescriptorHandleForHeapStart(h, &c);
    if (s_srv)                                        /* (copied by value: the old heap can go) */
        ID3D12Device_CopyDescriptorsSimple(s_dev, (UINT)s_srv_cap, c, s_srv_cpu, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    REL(s_srv);
    s_srv = h;
    s_srv_cpu = c;
    s_srv_cap = cap;
    return 1;
}

static int tex_make(int idx, const uint8_t *rgba, int w, int h)
{
    tex12 *t = &s_tex[idx];
    D3D12_RESOURCE_DESC d;
    D3D12_RESOURCE_ALLOCATION_INFO ai;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd;
    D3D12_TEXTURE_COPY_LOCATION src, dst;
    ID3D12Resource *buf;
    UINT64 off;
    UINT pitch = ((UINT)w * 4 + 255) & ~255u;
    uint8_t *m;
    int c, y;
    memset(t, 0, sizeof *t);
    t->cls = -1;
    if (!srv_room(idx))
        return 0;
    memset(&d, 0, sizeof d);
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Alignment = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
    d.Width = (UINT64)w;
    d.Height = (UINT)h;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    s_dev->lpVtbl->GetResourceAllocationInfo(s_dev, &ai, 0, 1, &d);
    if (ai.Alignment != D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT) {   /* too big to be small */
        d.Alignment = 0;
        s_dev->lpVtbl->GetResourceAllocationInfo(s_dev, &ai, 0, 1, &d);
    }
    for (c = 0; c < NCLS; c++)
        if (ai.SizeInBytes <= k_cls[c] && ai.Alignment && k_cls[c] % ai.Alignment == 0)
            break;
    if (c < NCLS) {
        ID3D12Heap *heap;
        UINT64 hoff;
        if (!pool_take(c, &heap, &hoff, &t->slot))
            return 0;
        if (!OK(ID3D12Device_CreatePlacedResource(s_dev, heap, hoff, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                  &IID_ID3D12Resource, (void **)&t->res))) {
            pool_give(c, t->slot);
            return 0;
        }
        t->cls = c;
    } else {
        D3D12_HEAP_PROPERTIES hp;
        memset(&hp, 0, sizeof hp);
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        d.Alignment = 0;
        if (!OK(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                     D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource,
                                                     (void **)&t->res)))
            return 0;
    }
    up_begin();
    if (!(m = stage_take((UINT64)pitch * (UINT64)h, &buf, &off))) {
        tex_release(t);
        return 0;
    }
    for (y = 0; y < h; y++)
        memcpy(m + (size_t)y * pitch, rgba + (size_t)y * (size_t)w * 4, (size_t)w * 4);
    memset(&src, 0, sizeof src);
    src.pResource = buf;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = off;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = (UINT)w;
    src.PlacedFootprint.Footprint.Height = (UINT)h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = pitch;
    memset(&dst, 0, sizeof dst);
    dst.pResource = t->res;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;
    ID3D12GraphicsCommandList_CopyTextureRegion(s_up, &dst, 0, 0, 0, &src, NULL);
    if (s_nupb == s_capupb) {
        s_capupb = s_capupb ? s_capupb * 2 : 64;
        s_upb = (D3D12_RESOURCE_BARRIER *)realloc(s_upb, sizeof *s_upb * (size_t)s_capupb);
    }
    transition(NULL, t->res, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
               &s_upb[s_nupb++]);
    memset(&sd, 0, sizeof sd);
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    ID3D12Device_CreateShaderResourceView(s_dev, t->res, &sd, cpu_at(s_srv_cpu, (UINT)idx, s_inc));
    t->w = w;
    t->h = h;
    return 1;
}

static void flush(void);

static int d12_texture(const uint8_t *rgba, int w, int h)
{
    int i;
    if (!s_dev)
        return 0;
    for (i = 1; i < s_ntex; i++)
        if (!s_tex[i].res)
            break;
    if (i == s_ntex) {
        if (s_ntex == s_captex) {
            s_captex = s_captex ? s_captex * 2 : 256;
            s_tex = (tex12 *)realloc(s_tex, sizeof *s_tex * (size_t)s_captex);
        }
        memset(&s_tex[s_ntex++], 0, sizeof *s_tex);
    }
    return tex_make(i, rgba, w, h) ? i : 0;
}

static void d12_texture_free(int tex)
{
    fslot *f;
    if (tex <= 0 || tex >= s_ntex || !s_tex[tex].res)
        return;
    flush();                                          /* the gathered draw reads its descriptor */
    s_tab_ok = 0;                                     /* (its handle may come back as another texture) */
    slot_open();
    f = &s_slot[s_cur];
    if (f->ndead == f->capdead) {
        f->capdead = f->capdead ? f->capdead * 2 : 64;
        f->dead = (tex12 *)realloc(f->dead, sizeof *f->dead * (size_t)f->capdead);
    }
    f->dead[f->ndead++] = s_tex[tex];                 /* this frame may still read it */
    memset(&s_tex[tex], 0, sizeof s_tex[tex]);
}

/* ---- targets ------------------------------------------------------------------------- */
static void targets_destroy(void)
{
    if (!s_color && !s_ms && !s_dep)
        return;
    gpu_idle();
    REL(s_ms);
    REL(s_dep);
    REL(s_color);
}

static int targets_make(int w, int h)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC d;
    D3D12_CLEAR_VALUE cv;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd;
    targets_destroy();
    memset(&hp, 0, sizeof hp);
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    memset(&d, 0, sizeof d);
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = (UINT64)w;
    d.Height = (UINT)h;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = FMT;
    d.SampleDesc.Count = SAMPLES;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    memset(&cv, 0, sizeof cv);
    cv.Format = FMT;
    cv.Color[3] = 1.0f;
    if (!OK(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                 &cv, &IID_ID3D12Resource, (void **)&s_ms)))
        return 0;
    d.Format = DFMT;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
    memset(&cv, 0, sizeof cv);
    cv.Format = DFMT;
    cv.DepthStencil.Depth = 1.0f;
    if (!OK(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                                                 &cv, &IID_ID3D12Resource, (void **)&s_dep)))
        return 0;
    d.Format = FMT;
    d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_NONE;
    if (!OK(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                 D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL, &IID_ID3D12Resource,
                                                 (void **)&s_color)))
        return 0;
    ID3D12Device_CreateRenderTargetView(s_dev, s_ms, NULL, s_rtv0);
    ID3D12Device_CreateDepthStencilView(s_dev, s_dep, NULL, s_dsv);
    memset(&sd, 0, sizeof sd);
    sd.Format = FMT;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    ID3D12Device_CreateShaderResourceView(s_dev, s_color, &sd, s_heap_cpu);   /* the blit's table */
    s_tw = w;
    s_th = h;
    s_first = 1;
    return 1;
}

/* ---- pipelines ------------------------------------------------------------------------- */
static ID3D12PipelineState *make_pso(int mode, int blit)
{
    static const D3D12_INPUT_ELEMENT_DESC ie[3] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(RdrVtx, x), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(RdrVtx, s), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(RdrVtx, r), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    D3D12_RENDER_TARGET_BLEND_DESC *rt = NULL;
    ID3D12PipelineState *p = NULL;
    int b = mode >> 3, test = (mode >> 2) & 1, write = (mode >> 1) & 1, decal = mode & 1;
    memset(&d, 0, sizeof d);
    d.pRootSignature = s_rs;
    rt = &d.BlendState.RenderTarget[0];
    rt->SrcBlend = rt->SrcBlendAlpha = D3D12_BLEND_ONE;
    rt->DestBlend = rt->DestBlendAlpha = D3D12_BLEND_ZERO;
    rt->BlendOp = rt->BlendOpAlpha = D3D12_BLEND_OP_ADD;
    rt->LogicOp = D3D12_LOGIC_OP_NOOP;
    rt->RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;  /* the RSP culls */
    d.RasterizerState.DepthClipEnable = FALSE;          /* the RSP clips on w, not on z */
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = FMT;
    if (blit) {
        d.VS.pShaderBytecode = s_bvs;
        d.VS.BytecodeLength = s_bvsn;
        d.PS.pShaderBytecode = s_bps;
        d.PS.BytecodeLength = s_bpsn;
        d.RasterizerState.DepthClipEnable = TRUE;
        d.SampleDesc.Count = 1;
    } else {
        d.VS.pShaderBytecode = s_vs;
        d.VS.BytecodeLength = s_vsn;
        d.PS.pShaderBytecode = s_ps;
        d.PS.BytecodeLength = s_psn;
        d.InputLayout.pInputElementDescs = ie;
        d.InputLayout.NumElements = 3;
        d.RasterizerState.MultisampleEnable = TRUE;
        d.SampleDesc.Count = SAMPLES;
        d.DSVFormat = DFMT;
        d.DepthStencilState.DepthEnable = TRUE;
        d.DepthStencilState.DepthWriteMask = write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        d.DepthStencilState.DepthFunc = !test ? D3D12_COMPARISON_FUNC_ALWAYS
                                      : decal ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_LESS;
        d.BlendState.AlphaToCoverageEnable = b == 4;
        if (b == RDR_BLEND_MEM)
            rt->RenderTargetWriteMask = 0;
        if (b == RDR_BLEND_ALPHA || b == RDR_BLEND_ADD) {
            rt->BlendEnable = TRUE;
            rt->SrcBlend = D3D12_BLEND_SRC_ALPHA;
            rt->DestBlend = b == RDR_BLEND_ADD ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;
            rt->SrcBlendAlpha = D3D12_BLEND_ZERO;     /* the target's alpha is kept */
            rt->DestBlendAlpha = D3D12_BLEND_ONE;
        }
    }
    if (!OK(ID3D12Device_CreateGraphicsPipelineState(s_dev, &d, &IID_ID3D12PipelineState, (void **)&p)))
        return NULL;
    return p;
}

/* a pipeline, made now if the thread making them all has not come to it yet
 * (whichever is second lets its own go) */
static ID3D12PipelineState *pso_for(int mode)
{
    ID3D12PipelineState *p = s_pso[mode], *had;
    if (p)
        return p;
    if (!(p = make_pso(mode, 0)))
        return NULL;
    had = (ID3D12PipelineState *)InterlockedCompareExchangePointer((void *volatile *)&s_pso[mode], p, NULL);
    if (had) {
        REL(p);
        p = had;
    }
    return p;
}

/* every pipeline made ahead, on a thread of its own at start-up, so the
 * driver's compile of each is not a hitch in the frame that first needs it */
static DWORD WINAPI pso_warm(void *arg)
{
    int m;
    (void)arg;
    for (m = 0; m < RDRD_MODES; m++)
        if (!s_pso[m])
            pso_for(m);
    return 0;
}

static int make_root(void)
{
    D3D12_DESCRIPTOR_RANGE range;
    D3D12_ROOT_PARAMETER p[3];
    D3D12_STATIC_SAMPLER_DESC ss;
    D3D12_ROOT_SIGNATURE_DESC rd;
    ID3DBlob *blob = NULL, *err = NULL;
    HRESULT hr;
    memset(&range, 0, sizeof range);
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = NTEX;
    memset(p, 0, sizeof p);
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;      /* b0: the draw's state */
    p[0].Descriptor.ShaderRegister = 0;
    p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;   /* t0..t9 */
    p[1].DescriptorTable.NumDescriptorRanges = 1;
    p[1].DescriptorTable.pDescriptorRanges = &range;
    p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;   /* b1: the blit's */
    p[2].Constants.ShaderRegister = 1;
    p[2].Constants.Num32BitValues = sizeof(RdrdBlit) / 4;
    p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    memset(&ss, 0, sizeof ss);
    ss.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;       /* the frame into the window */
    ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    ss.MaxAnisotropy = 1;
    ss.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    ss.MaxLOD = D3D12_FLOAT32_MAX;
    ss.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    memset(&rd, 0, sizeof rd);
    rd.NumParameters = 3;
    rd.pParameters = p;
    rd.NumStaticSamplers = 1;
    rd.pStaticSamplers = &ss;
    rd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    hr = p_serialize(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
    if (FAILED(hr)) {
        fprintf(stderr, "rdr_d3d12: root signature: %s\n", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        REL(err);
        return 0;
    }
    REL(err);
    hr = ID3D12Device_CreateRootSignature(s_dev, 0, ID3D10Blob_GetBufferPointer(blob), ID3D10Blob_GetBufferSize(blob),
                                          &IID_ID3D12RootSignature, (void **)&s_rs);
    REL(blob);
    return d12_ok(hr, "CreateRootSignature");
}

/* ---- the window ---------------------------------------------------------------------- */
static void back_release(void)
{
    int i;
    for (i = 0; i < NBACK; i++)
        REL(s_back[i]);
}

static int back_get(void)
{
    int i;
    for (i = 0; i < NBACK; i++) {
        if (!OK(IDXGISwapChain3_GetBuffer(s_swap, (UINT)i, &IID_ID3D12Resource, (void **)&s_back[i])))
            return 0;
        ID3D12Device_CreateRenderTargetView(s_dev, s_back[i], NULL, cpu_at(s_rtv0, (UINT)(1 + i), s_rtv_inc));
    }
    return 1;
}

static void swap_destroy(void)
{
    if (!s_swap)
        return;
    gpu_idle();
    back_release();
    REL(s_swap);
    if (s_waitable)
        CloseHandle(s_waitable);
    s_waitable = NULL;
    s_wait_credit = 0;
}

static int swap_make(int w, int h)
{
    DXGI_SWAP_CHAIN_DESC1 d;
    IDXGISwapChain1 *sc1 = NULL;
    HRESULT hr;
    memset(&d, 0, sizeof d);
    d.Width = (UINT)w;
    d.Height = (UINT)h;
    d.Format = FMT;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = NBACK;
    d.Scaling = DXGI_SCALING_STRETCH;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    d.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    hr = IDXGIFactory4_CreateSwapChainForHwnd(s_factory, (IUnknown *)s_queue, (HWND)s_hwnd, &d, NULL, NULL, &sc1);
    if (FAILED(hr)) {
        d.Flags = 0;
        hr = IDXGIFactory4_CreateSwapChainForHwnd(s_factory, (IUnknown *)s_queue, (HWND)s_hwnd, &d, NULL, NULL, &sc1);
    }
    if (!d12_ok(hr, "CreateSwapChainForHwnd"))
        return 0;
    hr = IDXGISwapChain1_QueryInterface(sc1, &IID_IDXGISwapChain3, (void **)&s_swap);
    REL(sc1);
    if (!d12_ok(hr, "IDXGISwapChain3"))
        return 0;
    IDXGIFactory4_MakeWindowAssociation(s_factory, (HWND)s_hwnd, DXGI_MWA_NO_ALT_ENTER);   /* the host's Alt+Enter */
    s_swap_flags = d.Flags;
    if (d.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) {
        IDXGISwapChain3_SetMaximumFrameLatency(s_swap, 2);
        s_waitable = IDXGISwapChain3_GetFrameLatencyWaitableObject(s_swap);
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
    gpu_idle();
    back_release();
    if (!OK(IDXGISwapChain3_ResizeBuffers(s_swap, NBACK, (UINT)w, (UINT)h, FMT, s_swap_flags)) || !back_get()) {
        swap_destroy();
        return 0;
    }
    s_sw = w;
    s_sh = h;
    s_wait_credit = 0;
    return 1;
}

/* ---- start-up ------------------------------------------------------------------------ */
static void d12_release_all(void)
{
    int i, j;
    if (s_warm) {
        WaitForSingleObject(s_warm, INFINITE);
        CloseHandle(s_warm);
        s_warm = NULL;
    }
    if (s_queue)
        gpu_idle();
    swap_destroy();
    targets_destroy();
    for (i = 0; i < s_ntex; i++)
        if (s_tex[i].res)
            tex_release(&s_tex[i]);
    free(s_tex);
    s_tex = NULL;
    s_ntex = s_captex = 0;
    for (i = 0; i < NF; i++) {
        fslot *f = &s_slot[i];
        for (j = 0; j < f->ndead; j++)
            tex_release(&f->dead[j]);
        for (j = 0; j < f->nrel; j++)
            REL(f->rel[j]);
        free(f->dead);
        free(f->rel);
        REL(f->up);
        REL(f->alloc);
        REL(f->up_alloc);
        memset(f, 0, sizeof *f);
    }
    for (i = 0; i < NCLS; i++) {
        for (j = 0; j < s_pool[i].nheaps; j++)
            REL(s_pool[i].heaps[j]);
        free(s_pool[i].heaps);
        free(s_pool[i].free);
        memset(&s_pool[i], 0, sizeof s_pool[i]);
    }
    for (i = 0; i < RDRD_MODES; i++)
        REL(s_pso[i]);
    REL(s_blit);
    REL(s_rs);
    REL(s_list);
    REL(s_up);
    REL(s_once);
    REL(s_once_alloc);
    REL(s_heap);
    REL(s_srv);
    s_srv_cap = 0;
    REL(s_rtvh);
    REL(s_dsvh);
    REL(s_read);
    s_read_size = 0;
    REL(s_fence);
    REL(s_queue);
    REL(s_dev);
    REL(s_factory);
    if (s_event)
        CloseHandle(s_event);
    s_event = NULL;
    free(s_vs);
    free(s_ps);
    free(s_bvs);
    free(s_bps);
    s_vs = s_ps = s_bvs = s_bps = NULL;
    s_rec = s_up_rec = s_open = 0;
    s_nupb = 0;
}

static int make_device(char *gpu, int ngpu)
{
    IDXGIAdapter1 *ad = NULL;
    UINT i;
    if (!OK(CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&s_factory)))
        return 0;
    for (i = 0; IDXGIFactory4_EnumAdapters1(s_factory, i, &ad) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_ADAPTER_DESC1 desc;
        IDXGIAdapter1_GetDesc1(ad, &desc);
        if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
            SUCCEEDED(p_create((IUnknown *)ad, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&s_dev))) {
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, gpu, ngpu, NULL, NULL);
            REL(ad);
            return 1;
        }
        REL(ad);
    }
    return 0;
}

static int d12_init(void *hwnd, char *gpu, int ngpu)
{
    static const uint8_t none[4] = { 0, 0, 0, 0 };
    HMODULE m = LoadLibraryA("d3d12.dll");
    D3D12_COMMAND_QUEUE_DESC qd;
    D3D12_DESCRIPTOR_HEAP_DESC hd;
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS ms;
    int i;
    if (!m)
        return 0;
    p_create = (PFN_D3D12_CREATE_DEVICE)(void *)GetProcAddress(m, "D3D12CreateDevice");
    p_serialize = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)(void *)GetProcAddress(m, "D3D12SerializeRootSignature");
    if (!p_create || !p_serialize)
        return 0;
    if (getenv("D3D_DEBUG")) {
        PFN_D3D12_GET_DEBUG_INTERFACE gd = (PFN_D3D12_GET_DEBUG_INTERFACE)(void *)GetProcAddress(m, "D3D12GetDebugInterface");
        ID3D12Debug *dbg = NULL;
        if (gd && SUCCEEDED(gd(&IID_ID3D12Debug, (void **)&dbg))) {
            ID3D12Debug_EnableDebugLayer(dbg);
            REL(dbg);
        }
    }
    s_hwnd = hwnd;
    if (!make_device(gpu, ngpu))
        goto fail;
    memset(&ms, 0, sizeof ms);
    ms.Format = FMT;
    ms.SampleCount = SAMPLES;
    if (FAILED(ID3D12Device_CheckFeatureSupport(s_dev, D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &ms, sizeof ms)) ||
        !ms.NumQualityLevels) {
        fprintf(stderr, "rdr_d3d12: %s cannot multisample 4x\n", gpu);
        goto fail;
    }
    memset(&qd, 0, sizeof qd);
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (!OK(ID3D12Device_CreateCommandQueue(s_dev, &qd, &IID_ID3D12CommandQueue, (void **)&s_queue)) ||
        !OK(ID3D12Device_CreateFence(s_dev, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&s_fence)) ||
        !(s_event = CreateEventA(NULL, FALSE, FALSE, NULL)))
        goto fail;
    for (i = 0; i < NF; i++) {                        /* each frame's allocators and upload buffer */
        fslot *f = &s_slot[i];
        D3D12_HEAP_PROPERTIES hp;
        D3D12_RESOURCE_DESC d;
        void *map = NULL;
        memset(&hp, 0, sizeof hp);
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        memset(&d, 0, sizeof d);
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = SLOT_SIZE;
        d.Height = d.DepthOrArraySize = d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (!OK(ID3D12Device_CreateCommandAllocator(s_dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator,
                                                    (void **)&f->alloc)) ||
            !OK(ID3D12Device_CreateCommandAllocator(s_dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator,
                                                    (void **)&f->up_alloc)) ||
            !OK(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource,
                                                     (void **)&f->up)) ||
            !OK(ID3D12Resource_Map(f->up, 0, NULL, &map)))
            goto fail;
        f->map = (uint8_t *)map;
        f->gpu = ID3D12Resource_GetGPUVirtualAddress(f->up);
    }
    if (!OK(ID3D12Device_CreateCommandAllocator(s_dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator,
                                                (void **)&s_once_alloc)) ||
        !OK(ID3D12Device_CreateCommandList(s_dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, s_slot[0].alloc, NULL,
                                           &IID_ID3D12GraphicsCommandList, (void **)&s_list)) ||
        !OK(ID3D12Device_CreateCommandList(s_dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, s_slot[0].up_alloc, NULL,
                                           &IID_ID3D12GraphicsCommandList, (void **)&s_up)) ||
        !OK(ID3D12Device_CreateCommandList(s_dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, s_once_alloc, NULL,
                                           &IID_ID3D12GraphicsCommandList, (void **)&s_once)))
        goto fail;
    ID3D12GraphicsCommandList_Close(s_list);
    ID3D12GraphicsCommandList_Close(s_up);
    ID3D12GraphicsCommandList_Close(s_once);

    memset(&hd, 0, sizeof hd);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = NTEX + NF * TABLES * NTEX;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (!OK(ID3D12Device_CreateDescriptorHeap(s_dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&s_heap)))
        goto fail;
    s_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_heap, &s_heap_cpu);
    s_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(s_heap, &s_heap_gpu);
    s_inc = ID3D12Device_GetDescriptorHandleIncrementSize(s_dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1 + NBACK;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (!OK(ID3D12Device_CreateDescriptorHeap(s_dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&s_rtvh)))
        goto fail;
    s_rtvh->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_rtvh, &s_rtv0);
    s_rtv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(s_dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    hd.NumDescriptors = 1;
    if (!OK(ID3D12Device_CreateDescriptorHeap(s_dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&s_dsvh)))
        goto fail;
    s_dsvh->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_dsvh, &s_dsv);

    if (!(s_vs = d3dc_compile(rdrd_hlsl, "vs_rcp", "vs_5_0", &s_vsn)) ||
        !(s_ps = d3dc_compile(rdrd_hlsl, "ps_rcp", "ps_5_0", &s_psn)) ||
        !(s_bvs = d3dc_compile(rdrd_hlsl, "vs_blit", "vs_5_0", &s_bvsn)) ||
        !(s_bps = d3dc_compile(rdrd_hlsl, "ps_blit", "ps_5_0", &s_bpsn)))
        goto fail;
    if (!make_root() || !(s_blit = make_pso(0, 1)))
        goto fail;

    s_captex = 256;
    s_tex = (tex12 *)calloc((size_t)s_captex, sizeof *s_tex);
    s_ntex = 1;
    if (!tex_make(0, none, 1, 1))                     /* handle 0: no texture, reads zero */
        goto fail;
    for (i = 1; i < NTEX; i++)                        /* the blit's table past its frame */
        ID3D12Device_CopyDescriptorsSimple(s_dev, 1, cpu_at(s_heap_cpu, (UINT)i, s_inc), s_srv_cpu,
                                           D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    if (hwnd && d3dc_window_drawable(hwnd)) {
        int w, h;
        d3dc_client_size(hwnd, &w, &h);
        if (!swap_make(w, h))
            goto fail;
    }
    if ((s_warm = CreateThread(NULL, 0, pso_warm, NULL, 0, NULL)) != NULL)
        SetThreadPriority(s_warm, THREAD_PRIORITY_BELOW_NORMAL);
    return 1;
fail:
    d12_release_all();
    return 0;
}

/* ---- a frame ----------------------------------------------------------------------------- */
static void d12_frame_begin(float fb_w, float fb_h)
{
    fslot *f;
    D3D12_VERTEX_BUFFER_VIEW vb;
    D3D12_VIEWPORT v;
    int tw, th;
    if (!s_dev)
        return;
    if (s_rec) {                                      /* (a frame never ended: dropped) */
        ID3D12GraphicsCommandList_Close(s_list);
        s_rec = 0;
    }
    s_frames++;
    s_fb_w = fb_w;
    s_fb_h = fb_h;
    if (s_waitable && s_wait_credit > 0) {            /* the display at most two frames behind */
        WaitForSingleObjectEx(s_waitable, 1000, TRUE);
        s_wait_credit--;
    }
    slot_open();
    f = &s_slot[s_cur];
    rdrd_target_size(s_hwnd, fb_w, fb_h, &tw, &th);
    if (!s_color || tw != s_tw || th != s_th)
        if (!targets_make(tw, th))
            return;
    s_sx = (float)s_tw / fb_w;
    s_sy = (float)s_th / fb_h;
    s_scale = s_sy;
    ID3D12GraphicsCommandList_Reset(s_list, f->alloc, NULL);
    ID3D12GraphicsCommandList_SetDescriptorHeaps(s_list, 1, &s_heap);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(s_list, s_rs);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(s_list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    vb.BufferLocation = f->gpu;                       /* the frame's vertex ring, bound once */
    vb.SizeInBytes = VTX_RING / VSTRIDE * VSTRIDE;
    vb.StrideInBytes = VSTRIDE;
    ID3D12GraphicsCommandList_IASetVertexBuffers(s_list, 0, 1, &vb);
    v.TopLeftX = v.TopLeftY = 0;
    v.Width = (float)s_tw;
    v.Height = (float)s_th;
    v.MinDepth = 0;
    v.MaxDepth = 1;
    ID3D12GraphicsCommandList_RSSetViewports(s_list, 1, &v);
    ID3D12GraphicsCommandList_OMSetRenderTargets(s_list, 1, &s_rtv0, FALSE, &s_dsv);
    ID3D12GraphicsCommandList_ClearDepthStencilView(s_list, s_dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, NULL);
    if (s_first) {                                    /* the frame persists, as the N64's framebuffer does */
        static const float black[4] = { 0, 0, 0, 1 };
        ID3D12GraphicsCommandList_ClearRenderTargetView(s_list, s_rtv0, black, 0, NULL);
        s_first = 0;
    }
    s_b.open = 0;
    s_mode_bound = -1;
    s_ubound_ok = s_tab_ok = s_sc_ok = 0;
    s_rec = 1;
}

/* the gathered draw, recorded: what changed bound, then the draw */
static void flush(void)
{
    fslot *f = &s_slot[s_cur];
    int k;
    if (!s_b.open)
        return;
    s_b.open = 0;
    if (!s_b.count)
        return;
    if (s_mode_bound != s_b.mode) {
        ID3D12PipelineState *p = pso_for(s_b.mode);
        if (!p)
            return;
        ID3D12GraphicsCommandList_SetPipelineState(s_list, p);
        s_mode_bound = s_b.mode;
    }
    if (!s_ubound_ok || memcmp(&s_ubound, &s_b.u, sizeof s_b.u)) {
        if (f->cb + CB_STRIDE > CB_RING)
            return;                                   /* the frame's constants are used up */
        memcpy(f->map + VTX_RING + f->cb, &s_b.u, sizeof s_b.u);
        ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(s_list, 0, f->gpu + VTX_RING + f->cb);
        f->cb += CB_STRIDE;
        s_ubound = s_b.u;
        s_ubound_ok = 1;
    }
    if (!s_tab_ok || memcmp(s_tab_h, s_b.h, sizeof s_tab_h)) {
        D3D12_CPU_DESCRIPTOR_HANDLE src[NTEX], dst;
        D3D12_GPU_DESCRIPTOR_HANDLE g;
        UINT ones[NTEX], n = NTEX, idx;
        if (f->tables >= TABLES)
            return;                                   /* the frame's tables are used up */
        idx = NTEX + ((UINT)s_cur * TABLES + f->tables++) * NTEX;
        for (k = 0; k < NTEX; k++) {
            src[k] = cpu_at(s_srv_cpu, (UINT)s_b.h[k], s_inc);
            ones[k] = 1;
        }
        dst = cpu_at(s_heap_cpu, idx, s_inc);
        ID3D12Device_CopyDescriptors(s_dev, 1, &dst, &n, NTEX, src, ones, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        g.ptr = s_heap_gpu.ptr + (UINT64)idx * s_inc;
        ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(s_list, 1, g);
        memcpy(s_tab_h, s_b.h, sizeof s_tab_h);
        s_tab_ok = 1;
    }
    if (!s_sc_ok || memcmp(s_sc_bound, s_b.sc, sizeof s_sc_bound)) {
        D3D12_RECT r;
        r.left = s_b.sc[0];
        r.top = s_b.sc[1];
        r.right = s_b.sc[2];
        r.bottom = s_b.sc[3];
        ID3D12GraphicsCommandList_RSSetScissorRects(s_list, 1, &r);
        memcpy(s_sc_bound, s_b.sc, sizeof s_sc_bound);
        s_sc_ok = 1;
    }
    ID3D12GraphicsCommandList_DrawInstanced(s_list, s_b.count, 1, s_b.first, 0);
}

static void d12_draw(const RdrState *st, const RdrVtx *v, int n, int depth)
{
    fslot *f = &s_slot[s_cur];
    int sc[4], h[NTEX], mode, k;
    size_t bytes = (size_t)n * VSTRIDE;
    if (!s_rec || n <= 0 || !rdrd_scissor(st, s_sx, s_sy, s_tw, s_th, sc))
        return;
    if (f->vtx + bytes > VTX_RING / VSTRIDE * VSTRIDE)
        return;                                       /* the frame's vertices are used up */
    mode = rdrd_mode(st, depth);
    rdrd_handles(st, h);
    for (k = 0; k < NTEX; k++)
        if (h[k] <= 0 || h[k] >= s_ntex || !s_tex[h[k]].res)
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
        s_b.first = f->vtx / VSTRIDE;
        s_b.count = 0;
    }
    memcpy(f->map + f->vtx, v, bytes);                /* straight into the frame's ring */
    f->vtx += (uint32_t)bytes;
    s_b.count += (UINT)n;
}

static void d12_clear_depth(void)
{
    if (!s_rec)
        return;
    flush();
    ID3D12GraphicsCommandList_ClearDepthStencilView(s_list, s_dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, NULL);
}

/* the resolved frame into the swap chain's buffer, letterboxed */
static void blit_record(UINT bb, int gamma)
{
    static const float black[4] = { 0, 0, 0, 1 };
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = cpu_at(s_rtv0, 1 + bb, s_rtv_inc);
    D3D12_VIEWPORT v;
    D3D12_RECT sc;
    RdrdBlit b;
    transition(s_list, s_back[bb], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET, NULL);
    ID3D12GraphicsCommandList_OMSetRenderTargets(s_list, 1, &rtv, FALSE, NULL);
    ID3D12GraphicsCommandList_ClearRenderTargetView(s_list, rtv, black, 0, NULL);
    v.TopLeftX = v.TopLeftY = 0;
    v.Width = (float)s_sw;
    v.Height = (float)s_sh;
    v.MinDepth = 0;
    v.MaxDepth = 1;
    sc.left = sc.top = 0;
    sc.right = s_sw;
    sc.bottom = s_sh;
    ID3D12GraphicsCommandList_RSSetViewports(s_list, 1, &v);
    ID3D12GraphicsCommandList_RSSetScissorRects(s_list, 1, &sc);
    ID3D12GraphicsCommandList_SetPipelineState(s_list, s_blit);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(s_list, 1, s_heap_gpu);
    rdrd_letterbox(s_sw, s_sh, s_tw, s_th, gamma, &b);
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(s_list, 2, sizeof b / 4, &b, 0);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(s_list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D12GraphicsCommandList_DrawInstanced(s_list, 4, 1, 0, 0);
    transition(s_list, s_back[bb], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT, NULL);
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

/* the submitted frame to the window, at the display's next refresh */
static void present(void)
{
    HRESULT hr = IDXGISwapChain3_Present(s_swap, 1, 0);
    if (s_waitable)
        s_wait_credit++;
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        static int told;
        if (!told++)
            fprintf(stderr, "rdr_d3d12: device lost: 0x%08lx\n",
                    (unsigned long)ID3D12Device_GetDeviceRemovedReason(s_dev));
    }
}

static void d12_frame_end(int gamma)
{
    D3D12_RESOURCE_BARRIER b[2];
    int show;
    if (!s_rec)
        return;
    flush();
    transition(NULL, s_ms, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, &b[0]);
    transition(NULL, s_color, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST, &b[1]);
    ID3D12GraphicsCommandList_ResourceBarrier(s_list, 2, b);
    ID3D12GraphicsCommandList_ResolveSubresource(s_list, s_color, 0, s_ms, 0, FMT);
    transition(NULL, s_ms, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET, &b[0]);
    transition(NULL, s_color, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &b[1]);
    ID3D12GraphicsCommandList_ResourceBarrier(s_list, 2, b);
    if ((show = swap_ready()) != 0)
        blit_record(IDXGISwapChain3_GetCurrentBackBufferIndex(s_swap), gamma);
    submit();
    if (show)
        present();
}

/* the last frame read back (for screenshots only: it waits for the GPU) */
static const uint32_t *d12_frame_pixels(int *w, int *h)
{
    D3D12_TEXTURE_COPY_LOCATION src, dst;
    D3D12_RANGE rr;
    UINT pitch;
    UINT64 n;
    uint8_t *m = NULL;
    int y;
    *w = *h = 0;
    if (!s_dev || !s_color)
        return NULL;
    pitch = ((UINT)s_tw * 4 + 255) & ~255u;
    n = (UINT64)pitch * (UINT64)s_th;
    if (n > s_read_size) {
        D3D12_HEAP_PROPERTIES hp;
        D3D12_RESOURCE_DESC d;
        REL(s_read);
        s_read_size = 0;
        memset(&hp, 0, sizeof hp);
        hp.Type = D3D12_HEAP_TYPE_READBACK;
        memset(&d, 0, sizeof d);
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = n;
        d.Height = d.DepthOrArraySize = d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (!OK(ID3D12Device_CreateCommittedResource(s_dev, &hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST,
                                                     NULL, &IID_ID3D12Resource, (void **)&s_read)))
            return NULL;
        s_read_size = n;
        s_pixels = (uint32_t *)realloc(s_pixels, (size_t)n);   /* (at least the frame's pixels) */
    }
    gpu_idle();                                       /* (the frames submitted, the last one's resolve with them) */
    ID3D12CommandAllocator_Reset(s_once_alloc);
    ID3D12GraphicsCommandList_Reset(s_once, s_once_alloc, NULL);
    transition(s_once, s_color, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE, NULL);
    memset(&src, 0, sizeof src);
    src.pResource = s_color;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    memset(&dst, 0, sizeof dst);
    dst.pResource = s_read;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = FMT;
    dst.PlacedFootprint.Footprint.Width = (UINT)s_tw;
    dst.PlacedFootprint.Footprint.Height = (UINT)s_th;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = pitch;
    ID3D12GraphicsCommandList_CopyTextureRegion(s_once, &dst, 0, 0, 0, &src, NULL);
    transition(s_once, s_color, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL);
    ID3D12GraphicsCommandList_Close(s_once);
    ID3D12CommandQueue_ExecuteCommandLists(s_queue, 1, (ID3D12CommandList **)&s_once);
    gpu_idle();
    rr.Begin = 0;
    rr.End = (SIZE_T)n;
    if (!OK(ID3D12Resource_Map(s_read, 0, &rr, (void **)&m)))
        return NULL;
    for (y = 0; y < s_th; y++)                        /* BGRA = 0xAARRGGBB little-endian */
        memcpy(s_pixels + (size_t)y * (size_t)s_tw, m + (size_t)y * pitch, (size_t)s_tw * 4);
    rr.End = 0;
    ID3D12Resource_Unmap(s_read, 0, &rr);
    *w = s_tw;
    *h = s_th;
    return s_pixels;
}

const rdr_d3d_api rdr_d3d12_api = {
    "direct3d 12", d12_init, d12_frame_begin, d12_texture, d12_texture_free, d12_draw, d12_clear_depth,
    d12_frame_end, d12_frame_pixels,
};
