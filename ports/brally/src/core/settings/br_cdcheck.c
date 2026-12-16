/* br_cdcheck.c -- settings.
 *
 * Recognising the Boss Rally CD: the per-drive-letter test the disc hunt
 * runs for each letter in turn.
 *
 * Filed out of the address batches: these functions were
 * matched first and grouped by what they are afterwards.
 * Every function carries its original address.
 */
/* The original is /MD: CRT calls go through the import
 * table (FF 15). */
#define _CRTIMP __declspec(dllimport)
#include <stdio.h>
#include <string.h>


/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */

/* WHAT IT DOES: check whether the disc is the Boss Rally CD -- it must hold
 * the expected directory and carry the expected volume label. */
/* @implements 0x100377A0 glide FUN_100377a0 */
/* auto-filed from ghidra --refine; transforms: as-is */

int FUN_100377a0(void)

{
  char vol[260];
  
  if (br_access(DAT_100acacc, 0) == 0) {
    br_os_disc_label(vol, sizeof vol);
    if (strcmp(vol, s_Boss_Rally_1007b384) == 0) {
      return 1;
    }
  }
  return 0;
}

