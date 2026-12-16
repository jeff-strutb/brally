/* brr_rec.h: the frame's record, shared by the Direct3D, Metal and OpenGL
 * backends.
 *
 * The game hands over a triangle at a time, and the screen map (brr_xf) only
 * when the frame ends, so a backend records the frame and draws it at the
 * present. Consecutive triangles under one state are one draw: their vertices
 * one run of the frame's array, their uniforms one entry of the frame's table
 * (a state equal to the last one's shares its entry). Clears and LFB writes
 * keep their places among the draws. The backend's replay walks brrec.ops,
 * binding only what changed from one to the next. */
#ifndef BR_BRR_REC_H
#define BR_BRR_REC_H
#include <stddef.h>
#include <stdint.h>
#include "brr.h"

/* a draw's uniforms: the shaders' constant buffer (brr_hlsl.h's U and the
 * Metal and GLSL ones): the same layout */
typedef struct BrrU {
    int32_t cc_fn, cc_factor, cc_local, cc_other, cc_invert;
    int32_t ac_fn, ac_factor, ac_local, ac_other, ac_invert;
    int32_t tc_rgb_fn, tc_rgb_factor, tc_alpha_fn, tc_alpha_factor, tc_rgb_invert, tc_alpha_invert;
    int32_t has_tex, atest_fn, fog_mode, depth_mode;
    float atest_ref, vw, vh, xf;
    float konst[4], fog_color[4];
    float fog[64];
} BrrU;

/* a vertex as the shaders take it */
typedef struct BrrV { float pos[2]; float z, oow; float col[4]; float st[2]; } BrrV;

enum { REC_DRAW, REC_CLEAR, REC_LFB, REC_LFB_SCALED };

typedef struct rec_op {
    int kind;
    /* a draw: vertices first..first+count of brrec.vtx under uniforms brrec.us[u] */
    uint32_t first, count;
    int u;
    uintptr_t tex;                  /* the backend's handle of its texture (a scaled LFB's too) */
    int smp;                        /* its sampler: linear << 2 | clamp_s << 1 | clamp_t */
    int blend_src, blend_dst;       /* Glide's factors, 0..15 */
    int depth_on, depth_fn, depth_write;
    int sc[4];                      /* the scissor (a clear's rectangle) in target pixels, x0 y0 x1 y1 */
    /* a clear */
    float rgba[4], depth;
    int colour, depthbuf;
    /* an LFB write: w*h BGRA8 pixels at brrec.px + px, to x y; scaled: over the
     * target rectangle x y w h, from texture tex.  brrec_lfb_placed: the
     * pixels drawn over the target rectangle sc (x0 y0 x1 y1) */
    size_t px;
    int x, y, w, h;
} rec_op;

typedef struct brr_record {
    rec_op  *ops;
    int      nops, capops;
    BrrV    *vtx;
    uint32_t nvtx, capvtx;
    BrrU    *us;
    int      nus, capus;
    uint8_t *px;
    size_t   npx, cappx;
    /* the last present's time (BR_STATS): waiting for the GPU, and in the
     * swapchain's Present */
    uint64_t ns_wait, ns_swap;
    /* the draw that takes triangles under its state */
    int      batch_on, batch_op;
    brr_state batch_st;
} brr_record;

extern brr_record brrec;

/* BR_VSYNC=0: present without waiting for the display (measurement) */
int brrec_vsync(void);

/* the record emptied, for the next frame */
void brrec_reset(void);
/* the open draw closed: the next triangle starts a new one */
void brrec_batch_end(void);
/* triangles; the game's frame is vw x vh, the target rw x rh; tex the
 * backend's handle of st->texture (or its white texture) */
void brrec_draw(const brr_state *st, const brr_vertex *v, int n, int vw, int vh, int rw, int rh, uintptr_t tex);
void brrec_clear(uint32_t argb, float depth, int colour, int depthbuf, const brr_state *clip, int rw, int rh);
/* RGB565 pixels to BGRA8, kept with the frame: their offset in brrec.px */
size_t brrec_pixels(int w, int h, const uint16_t *p, int stride);
/* an LFB write at its own pixels, the pixels kept */
void brrec_lfb(int x, int y, int w, int h, const uint16_t *p, int stride);
/* an LFB write placed over target rectangle d, from the backend's texture tex */
void brrec_lfb_scaled(const int d[4], uintptr_t tex);
/* an LFB write of w*h pixels drawn over target rectangle d, the pixels kept */
void brrec_lfb_placed(const int d[4], int w, int h, const uint16_t *p, int stride);

#endif
