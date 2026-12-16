/* load.h -- reading the cartridge: packed files, streamed unpacks, ROM files
 * (native game state; what they load is cartridge data, see track.h,
 * model.h).
 */
#ifndef TGR_LOAD_H
#define TGR_LOAD_H

#include "tgr/unpack.h"

typedef struct BrRomFile {      /* a ROM file's range (the picture in it is the pack's: textures.h) */
    int start;                  /* 0x00  ROM range */
    int end;                    /* 0x04 */
} BrRomFile;

void BrRomRead(void *dst, unsigned int rom, int len);
int BrRomReadSize(int rom);
int BrRomReadWord(int rom);
unsigned int BrRomUnpack(unsigned char *dst, unsigned int rom, BrUnpack *s);
void BrStreamInit(BrUnpack *s, unsigned char *buf);
/* The front end's files that are not pictures (the menus' sounds, the demos' recordings), converted
 * by the builder (menus/frontconv.c): a file's bytes and how many. */
unsigned char *BrFrontFile(unsigned int rom, int *size);
#endif
