/* sfx.h -- the car sound samples (0x18 bytes each), a table of 16 at 0x8028BC04:
 * cartridge data (its packed file, its sizes), lifted as it stands.
 */
#ifndef TGR_SFX_H
#define TGR_SFX_H

#include "tgr/car.h"

typedef struct BrSfxSrc {
    signed char *data;          /* 0x00  where it was unpacked: the samples */
    int rom;                    /* 0x04  its packed file */
    int x8;
    unsigned int size;          /* 0x0C  unpacked size */
    unsigned int loop;          /* 0x10  loop start (-1 in the table: the end) */
    unsigned int loopLen;       /* 0x14  bytes copied past the end for the loop (-1: all) */
} BrSfxSrc;
extern BrSfxSrc D_8028BC04[16];

/* the nearest positional sound offered this frame (BrSndNearestOffer), and
 * what the last frame played */
typedef struct BrSndNearest {
    BrVec3 pos;                 /* 0x00 */
    BrVec3 posPrev;             /* 0x0C */
    BrCarCam *pObj;             /* 0x18  the listener it was offered to */
    BrCarCam *pObjPrev;         /* 0x1C */
    BrVec3 objPosPrev;          /* 0x20 */
    int f84;                    /* 0x2C  the sound */
    int f88;                    /* 0x30 */
    int f8C;                    /* 0x34 */
    int f90;                    /* 0x38 */
    float metric;               /* 0x3C  distance of the best offer */
    float f98;                  /* 0x40  its playback rate */
    int f9C;                    /* 0x44  its volume */
    int fA0;                    /* 0x48 */
} BrSndNearest;
extern BrSndNearest D_8028B7A0;

#endif
