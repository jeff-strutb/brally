/* ov_d3d12.h: what a Direct3D 12 renderer hands the pause screen's overlay
 * (ov_d3d12.c) in place of drawing its picture to the swapchain buffer.
 *
 * The caller's side:
 *   - c->cl is open (recording) on the direct queue the frame goes to; the
 *     scene is in PIXEL_SHADER_RESOURCE on entry and is left so, the target
 *     in RENDER_TARGET on entry and is left so (the module moves it to
 *     COPY_SOURCE and back only for an RM_PAUSE_SHOTS check).
 *   - the module sets its own root signature, pipeline state, descriptor heap
 *     (SetDescriptorHeaps), render targets, viewport, scissor and topology,
 *     and restores none of them: a renderer that records more into c->cl
 *     afterwards sets its own again, its heaps above all.
 *   - frame is the number of the frame being recorded, from 1, rising (the
 *     fence value the caller signals after submitting c->cl does nicely);
 *     done_frame the highest the GPU has finished (the fence's completed value,
 *     0 for none).  The module never waits: what it replaces (on a new picture
 *     size, a new panel size, a new target format) it keeps until done_frame
 *     reaches the frame that last used it, and its descriptors and the panel's
 *     uploads are rings of slots, each reused only once its frame is done.
 *   - before releasing the device (after waiting for the GPU to go idle),
 *     rm_ov_d3d12_forget(dev) drops what the module made on it. */
#ifndef RM_OV_D3D12_H
#define RM_OV_D3D12_H
#include <stdint.h>
#include <d3d12.h>

typedef struct RmOvD3D12 {
    ID3D12Device *dev;
    ID3D12GraphicsCommandList *cl;      /* recording, on the direct queue */
    ID3D12Resource *scene;              /* the finished picture, PIXEL_SHADER_RESOURCE on entry and exit,
                                           row 0 at the top */
    DXGI_FORMAT scene_format;           /* its view's format (DXGI_FORMAT_UNKNOWN: the resource's own) */
    int scene_w, scene_h;               /* the picture's part of it, from the top left */
    ID3D12Resource *target;             /* the swapchain buffer, RENDER_TARGET on entry and exit (only read
                                           for an RM_PAUSE_SHOTS check; may be NULL) */
    D3D12_CPU_DESCRIPTOR_HANDLE target_rtv;
    DXGI_FORMAT target_format;          /* that view's format */
    int tw, th;
    float rx, ry, rw, rh;               /* the picture's place, target pixels from the top left */
    int gamma;                          /* the picture wants the VI's square root */
    uint64_t frame, done_frame;         /* this frame's number (from 1) and the last the GPU finished */
} RmOvD3D12;

/* recorded into c->cl: 1, or 0 when the screen is shut (nothing recorded; also
   when the module cannot draw, which the caller treats the same) */
int rm_ov_d3d12_record(const RmOvD3D12 *c);

/* the device is going: what the module made on it released (the GPU idle) */
void rm_ov_d3d12_forget(ID3D12Device *dev);

#endif
