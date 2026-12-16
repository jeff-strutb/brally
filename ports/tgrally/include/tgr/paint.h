/* paint.h -- the car model as the paint shop edits it
 *
 * One view for every paint-shop file.  It is the model's paint section as
 * the model loader leaves it: host-order fields and native pointers, the
 * texture, palette and mask addresses already resolved when the model was
 * loaded.  The paint shop reads and edits the model's textures and palettes
 * in place.
 */
#ifndef TGR_PAINT_H
#define TGR_PAINT_H

#include "tgr/car.h"

/* the model's parts and decal slots are the car model's (BrCarModel, built when
 * its file is loaded) */
typedef BrCarModelPart BrPaintPart;     /* a texture the model draws with: tex, pal, w, h */
typedef BrCarModel BrPaintModel;        /* parts, decal[10], paint[2], mask[] */

/* the paint shop's screen records: rectangles, the keyboard's keys, and the palette */
typedef struct BrPaintRect { int x, y, w, h; } BrPaintRect;
typedef struct BrGlyph {        /* a keyboard key */
    int x0;
    int x4;
    unsigned char c;
    char pad9[3];
    int off;
    int w;
    int kernL;
    int kernR;
} BrGlyph;
typedef struct BrPaintSwatch {  /* a palette entry */
    int x, y, w, h;
    union {
        struct { unsigned char r, g, b; };
        unsigned char c[3];
    };
} BrPaintSwatch;

extern BrGlyph D_8028D540[50];          /* the keyboard */
extern BrPaintSwatch D_80369B98[16];    /* the palette: 0 the body colour, 1 the shadow (half scale) */

extern BrCarModel *D_8028AB08;        /* the model being painted: the current car's */

#endif
