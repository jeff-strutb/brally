/* ov_d3d11.h: what a Direct3D 11 renderer hands the pause screen's overlay
 * (ov_d3d11.c) in place of drawing its picture to the swapchain buffer.
 *
 * The caller's side: c->ctx is the immediate context; the scene's view must
 * not be bound as a render target (the module binds its own targets, which
 * unbinds the caller's).  The module sets its own shaders, input layout (none),
 * topology, constant buffer, views, samplers, blend, rasterizer and depth
 * states, viewport and render target, and restores none of them: the caller
 * binds its own state again afterwards.  Nothing here waits for the GPU (the
 * panel goes up by UpdateSubresource, the runtime's to schedule).  Before
 * releasing the device, rm_ov_d3d11_forget(dev) drops what the module made
 * on it. */
#ifndef RM_OV_D3D11_H
#define RM_OV_D3D11_H
#include <d3d11.h>

typedef struct RmOvD3D11 {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;           /* the immediate context */
    ID3D11ShaderResourceView *scene;    /* the finished picture, row 0 at the top */
    int scene_w, scene_h;               /* the picture's part of it, from the top left */
    ID3D11RenderTargetView *target;     /* the swapchain buffer's */
    int tw, th;
    float rx, ry, rw, rh;               /* the picture's place, target pixels from the top left */
    int gamma;                          /* the picture wants the VI's square root */
} RmOvD3D11;

/* drawn into c->target: 1, or 0 when the screen is shut (nothing drawn; also
   when the module cannot draw, which the caller treats the same) */
int rm_ov_d3d11_record(const RmOvD3D11 *c);

/* the device is going: what the module made on it released */
void rm_ov_d3d11_forget(ID3D11Device *dev);

#endif
