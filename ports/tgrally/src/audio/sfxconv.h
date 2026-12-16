/* sfxconv.h -- the car sounds, converted once by the builder (tgr --convert) */
#ifndef TGR_SFXCONV_H
#define TGR_SFXCONV_H

/* One car sound sample as the pack holds it, id TGR_PK(TGR_PK_FRONT, its ROM offset): this
 * header, then size + loopLen bytes of samples (the unpacked file, then its first loopLen
 * bytes again so a looping voice can read past the end). loop and loopLen are the table's,
 * a -1 already made the size. */
typedef struct BrSfxPk {
    unsigned int size;
    unsigned int loop;
    unsigned int loopLen;
    unsigned int pad;
} BrSfxPk;

void tgr_conv_sounds(void);        /* convert: every car sound sample of the table */

#endif
