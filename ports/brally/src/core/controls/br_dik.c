/* br_dik.c -- the per-frame keyboard poll and its edge detection.
 *
 * RESPONSIBILITY: reading what the player is doing -- pulling the host's
 * keyboard state in, turning it into "pressed just now" answers, and the
 * device-slot housekeeping around it.
 *
 * Moved here out of the address batches under src/brally/core/; the bodies are the
 * text that was matched there, unchanged.
 */
#include "slice1_10.h"   /* br_globals: its objects */
#include "slice2_25.h"   /* br_globals: its objects */
#include "slice3_42.h"   /* br_globals: its objects */
#include "slice3_39.h"
#include "slice1_07.h"   /* BrDevSlot -- see the note in slice3_39.h */
#include "slice6_72.h"   /* Br72Env */

/* WHAT IT DOES: reports which key was newly pressed this frame, taking the
 * first one it finds, or -1 if none were. This is how a "press any key"
 * prompt is answered. */
/* @implements 0x1005FFD0 d3d BrFn1005FFD0 */
int32_t BrFn1005FFD0(void)
{
    int32_t i;

    for (i = 0; i < BR_DIK_COUNT; ++i) {
        if (g_BrDikEdge[i] != 0) {
            return i;
        }
    }
    return -1;
}

/* WHAT IT DOES: read the keyboard and, if that succeeded, work out which
 * keys changed since last time. The per-frame input poll; a failed read
 * leaves the previous state alone rather than reporting everything as
 * released. */
/* @implements 0x10059020 glide BrDikPollAndEdge */
void BrDikPollAndEdge(void)
{
    if (BrDikGetDeviceState(g_BrDikState) >= 0) {
        BrMenuSub1005FF60();
    }
}

/* WHAT IT DOES: refreshes both sets of input edges for this frame --
 * keyboard keys and controller buttons -- so the menus can tell a fresh
 * press from a held one. */
/* @implements 0x1003E070 d3d BrFn1003E070 */
void BrFn1003E070(void)
{
    BrMenuSub1005FF60();
    BrInputLatchUpdate();
}

/* WHAT IT DOES: read the whole keyboard state array in one go.  Reports
 * "no device" (1), leaving the caller's buffer alone, while nothing is using
 * the keyboard. */
/* @implements 0x10070490 glide BrDikGetDeviceState */
int32_t BrDikGetDeviceState(uint8_t *pState)
{
    if (g_brFfb.keyUsers <= 0) {
        return 1;
    }
    br_in_keys(pState);
    return 0;
}

/* WHAT IT DOES: translates a typed key into the character it should produce,
 * by walking a table until it finds a match and taking the first one. Keys
 * that are not in the table produce nothing -- and a handful of keys, Tab
 * among them, produce something only because the walk runs off the end of the
 * real table and keeps going through the data that happens to follow it. */
/* The matching build scans the image's own region: 784 eight-byte records
 * from 0x100AC5F8 to 0x100ADE78, the bound the original compares against.
 * The port's g_BrCharMap holds the 113 codes that region can actually match
 * (see slice3_39.h); ending the matching loop at ITS end named an address
 * 904 bytes in, and the function read as byte-exact only because the image
 * gate copied the original's bound. */
#define BR_CHARMAP_SCAN 784
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x100AC5F8 */
#define g_BrCharMap g_BrCharMapImage
/* @implements 0x1005B540 d3d BrCharMapLookup */
uint8_t BrCharMapLookup(int32_t code)
{
    uint32_t i;

    for (i = 0; i < BR_CHARMAP_SCAN; ++i) {
        if (g_BrCharMapImage[268 + i].code == (uint32_t)code) {
            return (uint8_t)g_BrCharMapImage[268 + i].ch;
        }
    }
    return 0;
}
#undef g_BrCharMap

/* Storage in the same 0x118ABxxx input-globals block as the
 * keyboard device pointer, reset by the routine below. */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x118ABD38 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */       /* 0x118ABAD4 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */       /* 0x118ABD80 */

/* WHAT IT DOES: zeroes 14 dwords at 0x118ABD38, writes 0 to 0x118ABAD4, and
 * writes 1 to 0x118ABD80. The three are separate globals, not one struct.
 *
 * GOTCHA: the two scalar stores are written first so MSVC 5 selects `C7 05`
 * immediates; it then schedules the `rep stosd` ahead of them. Writing the
 * zero-fill first CSE's the 0 into `mov [g_18ABAD4], eax`. */
/* @implements 0x100770C0 d3d BrSub100770C0 */
void BrSub100770C0(void)
{
    int i;

    (*(int *)&g_brInMousePrev) = 0;
    g_18ABD80 = 1;
    for (i = 0; i < 14; ++i)
        g_18ABD38[i] = 0;
}

/* WHAT IT DOES: the joystick "press anything" scan for the control-binding
 * UI. Creates the joystick device on first use (marking the binding table
 * as the joystick page at 0x10B4E080 and bringing the pad up);
 * then reads the pad's full state block, and reports the first pressed control: button i as *pOut=0x100 returning
 * i, or an axis pushed past +/-50 as *pOut=0x8000+0x100*dir returning 0.
 * Returns -1 when nothing is pressed, 1 when no device exists. */
/* @implements 0x100704E0 glide BrJoyScanAny */

int BrJoyScanAny(int *param_1)

{
  int iVar1;
  unsigned char auStack_110 [272];

  if (g_brFfb.joystick == 0) {
    (*(int *)&g_BrCtrlCfg.active) = 2;
    (*(int * *)&g_BrPadModeBytes) = &(*(int *)&g_BrCtrlCfg.profile[2].e[0][0]);
    BrFfbInit();
    if (g_brFfb.joystick == 0) {
      return 1;
    }
  }
  br_in_pad(auStack_110, 0x110);
  /* A `for` here, not do-while: VC5 converts the known-true `for` into the
   * original's unrotated do-while with `test [esp+eax+0x30],cl` (the 0x80
   * shared between mask and bound in ecx); a source-spelled do-while gets
   * rotated with a peeled first-button load into dl (+4 B). */
  for (iVar1 = 0; iVar1 < 0x80; iVar1 = iVar1 + 1) {
    if ((auStack_110[iVar1 + 0x30] & 0x80) != 0) {
      *param_1 = 0x100;
      return iVar1;
    }
  }
  if (*(int *)auStack_110 < -0x32) {
    *param_1 = 0x8000;
    return 0;
  }
  if (0x32 < *(int *)auStack_110) {
    *param_1 = 0x8100;
    return 0;
  }
  if (*(int *)(auStack_110 + 4) < -0x32) {
    *param_1 = 0x8200;
    return 0;
  }
  if (0x32 < *(int *)(auStack_110 + 4)) {
    *param_1 = 0x8300;
    return 0;
  }
  return -1;
}
