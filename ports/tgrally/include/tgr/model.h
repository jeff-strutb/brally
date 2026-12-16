/* model.h -- models and their morph animations.
 *
 * A model's file is converted once, by the builder (tgr --convert, in
 * boot.c: BrModelRebase): its parts with their lists read into native
 * commands (gx_mesh_*), its animations with their keys in host order and the
 * native vertices they move, all in the pack together with the file's bytes
 * its lists draw texels from.  The game's BrModelLoad and BrModelReadRaw
 * install the pack's model again as converted; callers keep the BrModel they
 * return.
 */
#ifndef TGR_MODEL_H
#define TGR_MODEL_H

#include "tgr/gbi.h"

/* one morph animation of a model part */
typedef struct BrAnim {
    int n;                      /* vertices */
    Vtx *out;                   /* the part's native vertices */
    int nKeys;
    unsigned short flags;       /* bit 0 repeat, bit 1 bounce, bit 2 running backwards */
    unsigned short key;         /* the key the search starts from */
    float start;
    float end;
    float time;
    unsigned char **keys;       /* each: its time (a float), n xyz shorts, n rgb bytes; host order */
} BrAnim;

/* a model part: its display list and where it sits */
typedef struct BrModelDl {
    const Gfx *dl;              /* its commands, NULL for none */
    int flags;                  /* 8: drawn in the second (blended) pass,
                                 * 0x400: lit in the colour flags & 3 picks,
                                 * 4: cull front faces, 0x80: not fogged */
    float pos[3];               /* where it sits in the model */
} BrModelDl;

/* a model: its parts and its animations */
typedef struct BrModel {
    int nDl;
    BrModelDl *dls;
    int nAnims;
    BrAnim *anims;
    unsigned char *raw;         /* the file as loaded, and its length */
    unsigned int size;
} BrModel;

/* the animation set BrAnimUpdate and friends take is the model itself */
typedef BrModel BrAnimSet;

BrModel *BrModelLoad(void *buf, int rom);
BrModel *BrModelReadRaw(void *buf, int rom, int end);
#endif
