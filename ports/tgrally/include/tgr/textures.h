/* textures.h -- the pictures the game's code binds itself (not the models' and the track's:
 * their lists name theirs), converted once by the builder (tgr_conv_textures,
 * startup/textures.c) from the cartridge's data to native images (tgr_image.h).  The
 * front end's picture tables (BrImg_*, BrRomImg*) hold theirs in their own `tex'. */
#ifndef TGR_TEXTURES_H
#define TGR_TEXTURES_H
#include "tgr_image.h"

#define BR_NKINDS 13            /* car kinds (D_8028AE0C): each has a rev counter */
#define BR_NFRONT 50             /* the front end's BrImage records (image.h) */
#define BR_NROMIMG 11           /* and BrRomImage records (romimage.h; the Japanese title is the last) */
#define BR_DIAL_FRAMES 12       /* a rev counter's lamp frames the pack holds (the gears and neutral, with room) */

typedef struct TgrTextures {
    TgrPalette *carEnv;                 /* the cars' palette 14 (D_8028C340), 16 colours */
    TgrImage *hilite[2];                /* the paint's highlight, day and wet: 4-bit intensity, 64 by 64 */
    TgrImage *chrome[4];                /* the chrome environment map per class: 4-bit, 32 by 128, own palette */
    TgrImage *snow;                     /* the snowflake (D_802A3790): 8-bit intensity, 64 by 64 */
    TgrImage *spark;                    /* the particles' 4-bit intensity, 32 by 64 (D_802A2978) */
    TgrImage *rain[2];                  /* each view's rain streaks: 8-bit intensity, 64 by 64, drawn in by the game */
    TgrImage *font[2];                  /* the small and the large font's glyph page: intensity-alpha */
    TgrImage *ramp[2][2];               /* and their shading ramps, 8 by 40 intensity-alpha: [font][night] */
    /* the race's rev counters: per car kind, the face (8-bit indices into the dial's bank palette),
     * its day and night palettes, and the rev lamps' frames */
    TgrImage *dialFace[BR_NKINDS];
    TgrPalette *dialBase[BR_NKINDS][2];
    TgrImage *dialLamp[BR_NKINDS][BR_DIAL_FRAMES];
    TgrPalette *dialPal[2];             /* each view's dial palette, 256 colours, as the game edits it */
    TgrImage *jpGlyph[256];             /* Japan: a character's glyph, 36 by 40 intensity-alpha */
    TgrPalette *jpTitle;                /* Japan: the title picture's palette, 256 colours */
    TgrPalette *jpSwatch;               /* Japan: the decal swatches' palette, 16 colours */
    /* the front end's picture tables (image.h, romimage.h), each record's pixels: installed into its `tex' */
    TgrImage *front[BR_NFRONT];         /* BrImg_*, in the order of BrTexFrontImages */
    TgrImage *romImg[BR_NROMIMG];       /* BrRomImg*, in the order of BrTexRomImages */
} TgrTextures;

/* the pack's: installed on first use */
const TgrTextures *BrTex(void);
TgrTextures *BrTexEdit(void);           /* the same, for what the game edits */
/* convert mode: all of the above, and the front end's picture tables; called by tgr_conv_startup */
void tgr_conv_textures(void);
#endif
