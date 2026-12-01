/* overlay.h: what the pause screen (pause.c) puts over a held game's picture,
 * for the renderers.  Both games' renderers draw it, each API's through one
 * module shared by the two (ov_metal.m, ov_vulkan.c, ov_gl.c), all on the GPU:
 *
 *   the backdrop  the game's last picture as it stood when the screen opened
 *                 (the renderer's own finished frame, before it reached the
 *                 window), blurred: made a quarter of its size or smaller (each
 *                 small pixel the mean of the square of picture pixels under
 *                 it), blurred across and down there by a Gaussian, and drawn
 *                 back over the window from its four nearest small pixels,
 *                 darkened.  Made once per opening (capture_gen), in the one
 *                 picture after it
 *   the panel     the screen itself, an RGBA image the pause screen draws on the
 *                 CPU (pause.c, ui.c) at its own pixels, laid over the window at a
 *                 whole number of window pixels to one of its own where the window
 *                 allows (rm_overlay_place), uploaded when it changes (panel_gen)
 *
 * The Gaussian is the one Stunt Race FX's pause screen uses, 3 of the game's
 * 224 lines (sigma = 3/224 of the picture's height); made small, its sigma
 * there is the whole one's less what the averaging squares add (a square of k
 * pixels a side is a box of variance (k*k - 1)/12), so the whole stays that
 * Gaussian.  See OV_* for the numbers. */
#ifndef RM_OVERLAY_H
#define RM_OVERLAY_H
#include <stdint.h>

#define OV_SIGMA_OF_H (3.0f / 224.0f)   /* the blur's sigma, of the picture's height */
#define OV_SMALL_SIGMA 2.0f             /* aimed at in the small picture's pixels */
#define OV_TAPS 13                      /* each blur pass's taps (+-6 small pixels: 3 sigma) */
#define OV_DIM 0.55f                    /* the backdrop's brightness under the panel */

typedef struct RmOverlay {
    unsigned capture_gen;               /* a new opening: the backdrop made again from the picture now */
    const uint32_t *panel;              /* 0xAABBGGRR (RGBA8 in memory), pw x ph, top row first */
    int pw, ph;
    unsigned panel_gen;                 /* the panel changed: upload it again */
} RmOverlay;

/* the overlay to draw now, locked for the renderer until rm_overlay_done; NULL
 * (and nothing locked) when the pause screen is shut */
const RmOverlay *rm_overlay_begin(void);
int  rm_overlay_on(void);               /* 1 while the pause screen is open (no lock) */
/* which game holds it (pause.h RM_PAUSE_*: 0 Top Gear Rally's menus, 1 a race in
   Boss Rally's engine): only that game's renderer shows it */
void rm_overlay_owner_set(int where);
int  rm_overlay_owner(void);
void rm_overlay_done(void);

/* the panel's place in a target of tw x th pixels: its top left and size, in
 * the target's pixels, a whole number to one of its own pixels where it fits
 * in 92% of the target's height and width, else scaled down to fit */
void rm_overlay_place(int tw, int th, int pw, int ph, float *x, float *y, float *w, float *h);

/* the small picture's size for a picture of w x h, and the blur there: the
 * factor each small pixel averages a square of (k x k) and the Gaussian's
 * sigma in small pixels (the whole one's less the squares' and the
 * bilinear growth's variance) */
void rm_overlay_blur_plan(int w, int h, int *k, int *sw, int *sh, float *sigma);
/* the OV_TAPS weights of a Gaussian of `sigma` (normalised), w[0] the middle */
void rm_overlay_weights(float sigma, float w[OV_TAPS / 2 + 1]);

/* ---- pause.c's side ------------------------------------------------------------------ */
void rm_overlay_show(const uint32_t *panel, int pw, int ph);   /* opened, or its panel redrawn */
void rm_overlay_hide(void);

#endif
