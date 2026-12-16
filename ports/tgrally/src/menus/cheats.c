/* cheats.c -- the cheat actions (toggles and unlocks) and the button-sequence
 * matcher that runs them from the cheat table
 */
#include "tgr/common.h"
#include "tgr/car.h"
#include "tgr/pad.h"

/* -- declarations -- */
extern int D_8028AA94;
extern int D_8026FF20;
extern int D_8028AA68;
/* -- end declarations -- */

/* WHAT IT DOES: Flip the debug flag at 0x8028AA94 on or off. */
/* @implements 0x80254F40 tgr BrCheatToggleAA94 */
void BrCheatToggleAA94(void)
{
  D_8028AA94 = !D_8028AA94;
}

#if TGR_REGION_EUR || TGR_REGION_JPN
#if TGR_REGION_EUR
extern int eur_D_80272798;              /* finish the race now */
#define CHEAT_FINISH eur_D_80272798
#else
extern int jpn_D_80272248;              /* finish the race now */
#define CHEAT_FINISH jpn_D_80272248
#endif
void tgr_print(const char *fmt, ...);

/* WHAT IT DOES: Cheat (Europe and Japan): finish the race at once (the
 * race step reads the flag), and say so on the debug output (no newline). */
/* @implements eur:0x802564F8 tgr BrCheatFinish */
/* @implements jpn:0x80255E88 tgr BrCheatFinish */
void BrCheatFinish(void)
{
  CHEAT_FINISH = 1;
  tgr_print("FINISH!");
}
#endif

/* WHAT IT DOES: Cheat: set bits 0x1F of player 1's season record's second unlock mask. */
/* @implements 0x80254F58 tgr BrCheatUnlockCE1F */
void BrCheatUnlockCE1F(void)
{
  D_8031B760[0].season->xce |= 0x1f;
}

/* WHAT IT DOES: Cheat: set bits 0x1FF of player 1's season record's unlock mask. */
/* @implements 0x80254F70 tgr BrCheatUnlockCars */
void BrCheatUnlockCars(void)
{
  D_8031B760[0].season->unlocked |= 0x1ff;
}

/* WHAT IT DOES: Cheat: set bits 0x200 of player 1's season record's unlock mask. */
/* @implements 0x80254F88 tgr BrCheatUnlock0200 */
void BrCheatUnlock0200(void)
{
  D_8031B760[0].season->unlocked |= 0x200;
}

/* WHAT IT DOES: Cheat: set bits 0x1000 of player 1's season record's unlock mask. */
/* @implements 0x80254FA0 tgr BrCheatUnlock1000 */
void BrCheatUnlock1000(void)
{
  D_8031B760[0].season->unlocked |= 0x1000;
}

/* WHAT IT DOES: Cheat: set bits 0x800 of player 1's season record's unlock mask. */
/* @implements 0x80254FB8 tgr BrCheatUnlock0800 */
void BrCheatUnlock0800(void)
{
  D_8031B760[0].season->unlocked |= 0x800;
}

/* WHAT IT DOES: Cheat: set bits 0x400 of player 1's season record's unlock mask. */
/* @implements 0x80254FD0 tgr BrCheatUnlock0400 */
void BrCheatUnlock0400(void)
{
  D_8031B760[0].season->unlocked |= 0x400;
}

/* WHAT IT DOES: Cheat: set bits 0x3E0 of player 1's season record's second unlock mask. */
/* @implements 0x80254FE8 tgr BrCheatUnlockCE3E0 */
void BrCheatUnlockCE3E0(void)
{
  D_8031B760[0].season->xce |= 0x3e0;
}

/* WHAT IT DOES: Cheat: set bits 0x8000 of player 1's season record's unlock mask. */
/* @implements 0x80255000 tgr BrCheatUnlock8000 */
void BrCheatUnlock8000(void)
{
  D_8031B760[0].season->unlocked |= 0x8000;
}

/* WHAT IT DOES: Flip the debug flag at 0x8026FF20 on or off. */
/* @implements 0x80255018 tgr BrCheatToggleFF20 */
void BrCheatToggleFF20(void)
{
  D_8026FF20 = !D_8026FF20;
}

/* WHAT IT DOES: Flip the debug flag at 0x8028AA68 on or off. */
/* @implements 0x80255030 tgr BrCheatToggleAA68 */
void BrCheatToggleAA68(void)
{
  D_8028AA68 = !D_8028AA68;
}

/* the cheats: the buttons to press, newest first (a release between each press), and what each does */
static const unsigned short seqUnlock8000[] = { 0x8000, 0x0, 0x1, 0x0, 0x10, 0x0, 0x400, 0x0, 0x400, 0x0, 0x4, 0x0, 0x8, 0x0, 0x1, 0x0, 0xffff };
static const unsigned short seqUnlock0800[] = { 0x1, 0x0, 0x10, 0x0, 0x400, 0x0, 0x10, 0x0, 0x1, 0x0, 0x20, 0x0, 0x8, 0x0, 0x400, 0x0, 0xffff };
static const unsigned short seqUnlock1000[] = { 0x1, 0x0, 0x10, 0x0, 0x400, 0x0, 0x4, 0x0, 0x4, 0x0, 0x10, 0x0, 0x20, 0x0, 0x20, 0x0, 0xffff };
static const unsigned short seqUnlock0200[] = { 0x4, 0x0, 0x4, 0x0, 0x10, 0x0, 0x20, 0x0, 0x8000, 0x0, 0x8, 0x0, 0x8, 0x0, 0xffff };
static const unsigned short seqUnlockCars[] = { 0x8000, 0x0, 0x1, 0x0, 0x10, 0x0, 0x400, 0x0, 0x4, 0x0, 0x4, 0x0, 0x10, 0x0, 0xffff };
static const unsigned short seqUnlockCE3E0[] = { 0x8000, 0x0, 0x2, 0x0, 0x1, 0x0, 0x400, 0x0, 0x4, 0x0, 0x8, 0x0, 0x1, 0x0, 0xffff };
static const unsigned short seqUnlock0400[] = { 0x400, 0x0, 0x8, 0x0, 0x1, 0x0, 0x8000, 0x0, 0x1, 0x0, 0x10, 0x0, 0x2, 0x0, 0xffff };
static const unsigned short seqToggleAA68[] = { 0x1, 0x0, 0x8000, 0x0, 0x4, 0x0, 0x8, 0x0, 0x1, 0x0, 0x4, 0x0, 0x20, 0x0, 0xffff };
static const unsigned short seqUnlockCE1F[] = { 0x8000, 0x0, 0x2, 0x0, 0x1, 0x0, 0x4, 0x0, 0x4, 0x0, 0x10, 0x0, 0xffff };
static const unsigned short seqToggleAA94[] = { 0x1, 0x0, 0x8, 0x0, 0x8, 0x0, 0x20, 0x0, 0x8000, 0x0, 0x400, 0x0, 0xffff };
#if TGR_REGION_EUR || TGR_REGION_JPN
static const unsigned short seqFinish[] = { 0x1, 0x0, 0x400, 0x0, 0x10, 0x0, 0x1, 0x0, 0x8, 0x0, 0x8, 0x0, 0xffff };
#endif
static const unsigned short seqToggleFF20[] = { 0x8000, 0x0, 0x2, 0x0, 0x1, 0x0, 0x400, 0x0, 0xffff };

typedef struct BrCheat {
  void (*fn)(void);
  const unsigned short *seq;
} BrCheat;
static const BrCheat BrCheats[] = {
  { BrCheatUnlock8000, seqUnlock8000 },
  { BrCheatUnlock0800, seqUnlock0800 },
  { BrCheatUnlock1000, seqUnlock1000 },
  { BrCheatUnlock0200, seqUnlock0200 },
  { BrCheatUnlockCars, seqUnlockCars },
  { BrCheatUnlockCE3E0, seqUnlockCE3E0 },
  { BrCheatUnlock0400, seqUnlock0400 },
  { BrCheatToggleAA68, seqToggleAA68 },
  { BrCheatUnlockCE1F, seqUnlockCE1F },
  { BrCheatToggleAA94, seqToggleAA94 },
#if TGR_REGION_EUR || TGR_REGION_JPN
  { BrCheatFinish, seqFinish },
#endif
  { BrCheatToggleFF20, seqToggleFF20 },
  { NULL, NULL },
};

/* WHAT IT DOES: Record a change of the held buttons in the controller's
 * 128-entry history ring, and run every cheat whose button sequence
 * matches the newest entries.
 */
/* @implements 0x80255048 tgr BrCheatInput */
void BrCheatInput(BrPadRec *pad)
{
  const BrCheat *c;
  unsigned short *h;
  unsigned int i;
  int k;

  if ((unsigned short)pad->pressed != pad->hist[pad->histPos]) {
    pad->histPos = (pad->histPos - 1) & 0x7f;
    pad->hist[pad->histPos] = (unsigned short)pad->pressed;
    for (c = BrCheats; c->seq != NULL; c++) {
      i = pad->histPos;
      h = pad->hist;
      k = 0;
      while (c->seq[k] != 0xffff) {
        if (c->seq[k] != h[i]) {
          goto next;
        }
        k++;
        i = (i + 1) & 0x7f;
      }
      c->fn();
    next:;
    }
  }
}
