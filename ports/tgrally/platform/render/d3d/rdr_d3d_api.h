/* rdr_d3d_api.h: the two Direct3D renderers behind rdr.h on Windows
 * (rdr_d3d12.c, rdr_d3d11.c), chosen at rdr_init by rdr_d3d.c: Direct3D 12
 * where the machine has it, else 11 (ports/brally/platform/render/d3d/
 * d3d_common.h). Each renderer's functions are gathered in a table; what the
 * two share (a draw's RDP state as the shaders read it, the target's size, a
 * rectangle as two triangles) is rdr_d3d.c's.
 *
 * Both draw as rdr_vulkan.c does: offscreen, 4x multisampled with a depth
 * buffer, at the window's resolution; the combiner, the tiles' wrap rules and
 * the alpha compare in the pixel shader (rdr_hlsl.h); the blender's modes as
 * fixed-function blends; the finished frame letterboxed into the window
 * through the VI's gamma. Consecutive draws under the same state are one draw. */
#ifndef TGR_RDR_D3D_API_H
#define TGR_RDR_D3D_API_H
#include <stddef.h>
#include <stdint.h>
#include "../rdr.h"

#define RDRD_NTEX 10                  /* textures a draw reads: two tiles, eight LOD levels */

/* one draw's RDP state as the shaders read it: rdr_hlsl.h's cbuffer U, the
 * same layout as rdr_vulkan.c's U (std140 and HLSL's packing agree here) */
typedef struct RdrdTile { float org[4]; int32_t size[4], wrap[4], cl[4]; } RdrdTile;
typedef struct RdrdU {
    int32_t cc[4][4];
    float prim[4], env[4], fog[4], blendc[4];
    float plod, scale;                /* scale: target pixels per N64 pixel */
    int32_t cycle, filter, fog_blend, alpha_cmp, ntex, balpha, lodn, seed;
    float fb[2];
    RdrdTile tile[RDRD_NTEX];
} RdrdU;
_Static_assert(offsetof(RdrdU, prim) == 64 && offsetof(RdrdU, plod) == 128 && offsetof(RdrdU, fb) == 168 &&
               offsetof(RdrdU, tile) == 176 && sizeof(RdrdU) == 816, "RdrdU must match rdr_hlsl.h");

/* the blit's constants (rdr_hlsl.h's cbuffer P): the frame's rectangle in the
 * window (x, y, width, height, normalised, y down) and the VI's gamma */
typedef struct RdrdBlit { float r[4]; int32_t gamma; } RdrdBlit;

typedef struct rdr_d3d_api {
    const char *name;
    /* hwnd: the window, or NULL (headless); gpu: the adapter's name, out */
    int  (*init)(void *hwnd, char *gpu, int ngpu);
    void (*frame_begin)(float fb_w, float fb_h);
    int  (*texture)(const uint8_t *rgba, int w, int h);
    void (*texture_free)(int tex);
    /* depth 0: a screen rectangle (no depth test or write) */
    void (*draw)(const RdrState *st, const RdrVtx *v, int n, int depth);
    void (*clear_depth)(void);
    void (*frame_end)(int gamma);
    const uint32_t *(*frame_pixels)(int *w, int *h);
} rdr_d3d_api;

extern const rdr_d3d_api rdr_d3d12_api, rdr_d3d11_api;

/* ---- shared by the two (rdr_d3d.c) ---- */
/* the target's size for a frame of fb_w x fb_h: the largest area of its shape
 * the window holds (a frame of the window's own shape takes it to the pixel),
 * or the frame scaled by TGR_SCALE without a window or while it is minimised */
void rdrd_target_size(void *hwnd, float fb_w, float fb_h, int *tw, int *th);
/* the draw's state for the shaders */
void rdrd_uniforms(const RdrState *st, RdrdU *u, float scale, float fb_w, float fb_h, uint32_t seed);
/* the draw's ten texture handles (an unused slot: 0) */
void rdrd_handles(const RdrState *st, int h[RDRD_NTEX]);
/* the draw's pipeline: blend (0..3 the RDP's, 4 opaque with alpha to
 * coverage) * 8 + depth test * 4 + depth write * 2 + decal */
int rdrd_mode(const RdrState *st, int depth);
#define RDRD_MODES 40
/* the scissor in target pixels; 0 when it is empty */
int rdrd_scissor(const RdrState *st, float sx, float sy, int tw, int th, int sc[4]);
/* the rectangle in the window the frame is letterboxed to */
void rdrd_letterbox(int ww, int wh, int tw, int th, int gamma, RdrdBlit *b);

/* the HLSL of both renderers (rdr_hlsl.h) */
extern const char rdrd_hlsl[];

#endif
