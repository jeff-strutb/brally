/* sfx.h -- the car sound samples (0x18 bytes each), a table of 16 at 0x8028BC04:
 * cartridge data (its packed file, its sizes), lifted as it stands.
 */
#ifndef TGR_SFX_H
#define TGR_SFX_H

typedef struct BrSfxSrc {
    TgrAddr data;               /* 0x00  where it was unpacked: the mixer's address of the samples */
    int rom;                    /* 0x04  its packed file */
    int x8;
    unsigned int size;          /* 0x0C  unpacked size */
    unsigned int loop;          /* 0x10  loop start (-1 in the table: the end) */
    unsigned int loopLen;       /* 0x14  bytes copied past the end for the loop (-1: all) */
} BrSfxSrc;
extern BrSfxSrc D_8028BC04[16];

#endif
