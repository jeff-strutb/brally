/* load.h -- reading the cartridge: packed files, streamed unpacks, ROM files
 * (native game state; what they load is cartridge data, see track.h,
 * model.h).
 */
#ifndef TGR_LOAD_H
#define TGR_LOAD_H

#include "tgr/unpack.h"

typedef struct BrRomFile {      /* a ROM file and where it was loaded */
    int start;                  /* 0x00  ROM range */
    int end;                    /* 0x04 */
    unsigned char *data;        /* where it was loaded */
} BrRomFile;

void BrRomRead(void *dst, unsigned int rom, int len);
int BrRomReadSize(int rom);
int BrRomReadWord(int rom);
unsigned int BrRomUnpack(unsigned char *dst, unsigned int rom, BrUnpack *s);
void BrStreamInit(BrUnpack *s, unsigned char *buf);
void BrRomFileLoad(BrRomFile *f, void *(*alloc)(int size));
void BrRomFileUnpack(BrRomFile *f, void *(*alloc)(int size));
#endif
