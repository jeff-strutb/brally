/* rdr_batch.h: what the Metal, Vulkan and OpenGL renderers share to merge
 * draws.  The RCP layer hands over a triangle at a time; consecutive draws
 * that would set the same GPU state are one draw (as rdr_d3d*.c do): their
 * vertices one run, one set of uniforms, textures and scissor.  A draw is
 * merged only into the one before it, so the order of the frame's pixels is
 * the game's. */
#ifndef TGR_RDR_BATCH_H
#define TGR_RDR_BATCH_H
#include <string.h>
#include "rdr.h"

#define RDR_NTEX 10                   /* textures a draw reads: two tiles, eight LOD levels */

/* the draw's ten texture handles (an unused slot: 0) */
static inline void rdr_handles(const RdrState *st, int h[RDR_NTEX])
{
    int k;
    for (k = 0; k < RDR_NTEX; k++)
        h[k] = k < 2 ? st->tile[k].tex : (k - 2 < st->lod_levels ? st->lod[k - 2].tex : 0);
}

/* the draw's pipeline and depth state: blend (0..3 the RDP's, 4 opaque with
 * alpha to coverage) * 8 + depth test * 4 + depth write * 2 + decal; depth 0:
 * a screen rectangle (no depth test or write) */
static inline int rdr_mode(const RdrState *st, int depth)
{
    int b = st->aa && st->cvg_x_alpha && !st->force_bl ? 4 : st->blend_mode & 3;
    if (!depth)
        return b * 8;
    return b * 8 + (st->z_test != 0) * 4 + (st->z_write != 0) * 2 + (st->z_decal != 0);
}

/* the scissor in target pixels (tw x th, sx and sy of them per N64 pixel);
 * 0 when it is empty */
static inline int rdr_scissor(const RdrState *st, float sx, float sy, int tw, int th, int sc[4])
{
    int x0 = (int)(st->scissor[0] * sx + 0.5f), y0 = (int)(st->scissor[1] * sy + 0.5f);
    int x1 = (int)(st->scissor[2] * sx + 0.5f), y1 = (int)(st->scissor[3] * sy + 0.5f);
    sc[0] = x0 < 0 ? 0 : x0;
    sc[1] = y0 < 0 ? 0 : y0;
    sc[2] = x1 > tw ? tw : x1;
    sc[3] = y1 > th ? th : y1;
    return sc[2] > sc[0] && sc[3] > sc[1];
}

#endif
