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

typedef struct BrPaintPart {    /* a texture the model draws with */
    unsigned char *tex;         /* its texels, 4 bits a pixel */
    unsigned short *pal;        /* its palette, RGBA5551 */
    int x08;
    unsigned short w;           /* texels across */
    unsigned short h;           /* and down */
} BrPaintPart;

typedef struct BrPaintModel {
    BrPaintPart *parts;
    unsigned char decal[10];    /* the part that holds each of the ten decals */
    unsigned char paint[2];     /* the two parts that share the body paint's palette */
    unsigned char **mask;       /* per decal slot: the pixels the paint keeps, 0 for all */
} BrPaintModel;

extern BrPaintModel *D_8028AB08;        /* the model being painted: the current car's */

#endif
