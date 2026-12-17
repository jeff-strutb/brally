/* sfxconv.c -- the car sounds, converted once by the builder (tgr --convert): each sample
 * of the car sound table (D_8028BC04) is unpacked into the pack as one
 * TGR_PK(TGR_PK_FRONT, its ROM offset); BrCarSfxLoad takes them from it and reads no
 * cartridge byte. The samples are 8 bit, so there is no order to change.
 */
#include "tgr/common.h"
#include "tgr/load.h"
#include "tgr/sfx.h"
#include "sfxconv.h"
#include "../../platform/os/pack.h"

/* WHAT IT DOES: Convert every car sound sample the table names: its unpacked size, the
 * loop start and loop length (a -1 becomes the size), the samples, and the loop's start
 * copied again after the end.  A file the table names twice is converted once. */
void tgr_conv_sounds(void)
{
  unsigned int done[16];
  int ndone = 0;
  int i;
  int k;
  unsigned int j;
  unsigned int size;
  unsigned int loop;
  unsigned int loopLen;
  unsigned int rom;
  BrSfxPk *pk;
  signed char *data;

  for (i = 0; i < 16; i++) {
    rom = (unsigned int)D_8028BC04[i].rom;
    for (k = 0; k < ndone && done[k] != rom; k++) {
    }
    if (k < ndone) {
      continue;
    }
    done[ndone++] = rom;
    size = BrRomReadSize((int)rom);
    loop = D_8028BC04[i].loop;
    if (loop == (unsigned int)-1) {
      loop = size;
    }
    loopLen = 0;                                  /* the copy after the end: the longest loop of */
    for (k = i; k < 16; k++) {                    /* every entry naming this sample (each keeps its own) */
      unsigned int l = (unsigned int)D_8028BC04[k].loopLen;
      if ((unsigned int)D_8028BC04[k].rom != rom) {
        continue;
      }
      if (l == (unsigned int)-1) {
        l = size;
      }
      if (l > loopLen) {
        loopLen = l;
      }
    }
    tgr_pack_begin(TGR_PK(TGR_PK_FRONT, rom));
    pk = (BrSfxPk *)tgr_pack_alloc(sizeof(BrSfxPk) + size + loopLen);
    pk->size = size;
    pk->loop = loop;
    pk->loopLen = loopLen;
    data = (signed char *)(pk + 1);
    BrRomUnpack((unsigned char *)data, rom, 0);
    for (j = 0; j < loopLen; j++) {
      data[j + size] = data[j];
    }
    tgr_pack_end(pk);
  }
}
