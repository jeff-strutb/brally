/* memclear.c -- clearing memory blocks
 */
#include "tgr/common.h"

/* -- declarations -- */
extern int D_80225F5C;
extern int D_80225F60;
typedef struct BrClearEnt { void *ptr; int size; } BrClearEnt;
extern unsigned char D_8031B430[0x60];
extern unsigned char D_8031B490[0x60];
extern unsigned char D_8031B4F0[0x60];
extern unsigned char D_8031B550[0x60];
extern unsigned char D_8031B5B0[0x60];
extern unsigned char D_8031B610[0x60];
extern unsigned char D_8031B670[0x60];
extern unsigned char D_8031B6D0[0x60];
extern unsigned char D_8031B730[0xC];
extern unsigned char D_8031B740[0xC];
extern unsigned char D_8031B750[0xC];
extern int D_8028B800, D_8028B804, D_8028B808, D_8028B80C, D_8028B810;
extern int D_8028B818, D_8028B81C, D_8028B820;
extern int D_8028B828, D_8028B82C, D_8028B830;
extern void *D_8028B814;                /* the car's path segment */
extern void *D_8028B824;                /* the entity's route */
/* -- end declarations -- */

/* what a race clears when it starts (the game's frame-to-frame state) */
static BrClearEnt s_clear[] = {
  { D_8031B430, sizeof D_8031B430 },
  { D_8031B490, sizeof D_8031B490 },
  { D_8031B4F0, sizeof D_8031B4F0 },
  { &D_8028B800, sizeof D_8028B800 },
  { D_8031B550, sizeof D_8031B550 },
  { D_8031B5B0, sizeof D_8031B5B0 },
  { D_8031B610, sizeof D_8031B610 },
  { D_8031B670, sizeof D_8031B670 },
  { D_8031B6D0, sizeof D_8031B6D0 },
  { &D_8028B804, sizeof D_8028B804 },
  { &D_8028B808, sizeof D_8028B808 },
  { &D_8028B80C, sizeof D_8028B80C },
  { &D_8028B810, sizeof D_8028B810 },
  { &D_8028B814, sizeof D_8028B814 },
  { &D_8028B818, sizeof D_8028B818 },
  { &D_8028B81C, sizeof D_8028B81C },
  { &D_8028B820, sizeof D_8028B820 },
  { D_8031B730, sizeof D_8031B730 },
  { D_8031B740, sizeof D_8031B740 },
  { D_8031B750, sizeof D_8031B750 },
  { &D_8028B824, sizeof D_8028B824 },
  { &D_8028B828, sizeof D_8028B828 },
  { &D_8028B82C, sizeof D_8028B82C },
  { &D_8028B830, sizeof D_8028B830 },
  { 0, 0 }
};

/* WHAT IT DOES: Zero every memory block in the game's clear list (a
 * null-terminated list of block and length pairs), used when a race
 * starts.  The cartridge's list began with 12 bytes at 0x8031B420, which
 * no part of the game names. */
/* @implements 0x80225F30 tgr BrClearList */
void BrClearList(void)
{
  int i;
  char *p;
  char *end;

  for (i = 0; s_clear[i].ptr != 0; i++) {
    p = s_clear[i].ptr;
    end = p + s_clear[i].size;
    for (; p < end; p++) {
      *p = 0;
    }
  }
}
