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
/* A packed file as the game takes it: put where it was loaded.  (alloc is not used: the file is
 * in the pack, unpacked once by the builder.) */
void BrRomFileUnpack(BrRomFile *f, void *(*alloc)(int size));

/* The front end's files, converted by the builder (menus/frontconv.c): a file's bytes and how
 * many, a car's dashboard art (palettes, dial face, lamp frames: as the cartridge has them) and,
 * in Japan, a glyph. */
unsigned char *BrFrontFile(unsigned int rom, int *size);
const unsigned char *BrHudPalette(unsigned int dialRom, int night);
const unsigned char *BrHudDialTexels(unsigned int dialRom);
const unsigned char *BrHudLampFrame(unsigned int dialRom, int frame);
const unsigned char *BrJpGlyphData(int c);
#endif
