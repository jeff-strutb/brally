/* br_dishutdown.c -- controls: letting go of the input devices.
 *
 * RESPONSIBILITY: reading what the player is doing -- specifically the last
 * step of it. The bring-up side of this pair lives in
 * src/brally/core/cpp/0x10059350.cpp (Input59350::CreateDevice), which marks
 * the mouse as there on the input record this file frees.
 *
 * The input record is reference-counted by the game: several subsystems ask
 * for it and the last one to leave is the one that actually tears it down.
 */
#include "slice1_10.h"   /* br_globals: its objects */
#include "slice3_39.h"   /* br_globals: its objects */
#include "br_match.h"

/* 0x118EEF00 -- how many subsystems still hold the input record. */
/* 0x10AC61E0 -- the input record. */

/* 0x10059320, a thiscall with no stack argument: the input record's own
 * teardown, matched in src/brally/core/cpp/0x10059320.cpp as BrNavRelease_10059320. */
/* BrNavRelease_10059320: prototype in br_funcs.h */
/* 0x1007456C -- the linker's jmp[IAT] stub for MSVCRT's operator delete.
 * Fenced in config/brally/fenced.csv as an import thunk, so it is declared, never
 * defined, and the call is a plain cdecl one. */
/* BrOperatorDelete: prototype in br_funcs.h */

/* WHAT IT DOES: drop one user's claim on the input record and, when that was
 * the last one, destroy and free it and clear the pointer.
 * Always reports success, including when it did nothing. */
/* @implements 0x100720A0 glide BrDInputShutdown */
int BrDInputShutdown(void)
{
    void *pRec;

    if (--g_BrDInputUsers == 0) {
        pRec = (*(void * *)&g_pBrAA2E80);
        if (pRec != 0) {
            BrNavRelease_10059320(pRec);
            BrOperatorDelete(pRec);
        }
        (*(void * *)&g_pBrAA2E80) = 0;
    }
    return 1;
}



/* WHAT IT DOES: the same reference-counted release for the joystick -- lets
 * the pad go and stops its rumble when the last user goes, and ignores an
 * unmatched call. */
/* @implements 0x10072840 glide BrExt_10079550 */
void BrExt_10079550(void)

{
  g_brFfb.initCount = g_brFfb.initCount + -1;
  if (g_brFfb.initCount < 0) {
    g_brFfb.initCount = 0;
    return;
  }
  if (g_brFfb.initCount == 0) {
    br_in_rumble(0);
    g_brFfb.joystick = 0;
  }
  return;
}
