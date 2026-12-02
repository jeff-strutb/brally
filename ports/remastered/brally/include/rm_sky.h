/* rm_sky.h: Top Gear Rally Remastered: the race sky as one picture
 * (platform/common/rm_sky.c builds it at a track's load, br_gfx.c draws it). */
#ifndef RM_SKY_H
#define RM_SKY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the third colour of a vertex of the sky's ring, whose s and t are its place in
 * the picture (across, up) in units of RM_SKY_ST (the game's own s and t: its
 * first two colours) */
#define RM_SKY_TAG (-4242.0f)
#define RM_SKY_ST  4096.0f

struct BrGfxTexInfo;
void rm_sky_track(void);                        /* at the end of a track's load */
void br_gfx_sky(uint8_t *rgba, int w, int h);   /* the picture, RGBA, row 0 at the bottom; taken */
/* br_gfx.c: the card's texture at start as info reads it, its top level as
 * RGBA (malloc'd; NULL if none) */
uint8_t *br_gfx_tex_rgba(uint32_t start, const struct BrGfxTexInfo *info, int *w, int *h);

#ifdef __cplusplus
}
#endif
#endif
