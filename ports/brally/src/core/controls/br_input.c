#include "br_phase.h"
/* br_input.c -- see br_input.h.
 *
 * ARCHITECTURAL CONCERN: input (window messages). 0x100194C0 and its three
 * message handlers, transcribed from BRGlide.dll.
 *
 * Every address in this file was read out of the disassembly. Nothing is
 * stood in for: the sixteen callees that are not transcribed are frontier
 * entries that do nothing and count, and the fifteen globals owned by modules
 * that do not exist yet are shadows with one re-point site each.
 */
/* The original is /MD: CRT calls go through the import table (FF 15). */
#define _CRTIMP __declspec(dllimport)
#include "br_coretypes.h"   /* br_globals: its objects */
#include "br_race.h"   /* br_globals: its objects */
#include "slice1_10.h"   /* br_globals: its objects */
#include "slice2_25.h"   /* br_globals: its objects */
#include "slice3_39.h"   /* br_globals: its objects */
#include "slice3_41.h"   /* br_globals: its objects */
#include "slice6_72.h"   /* br_globals: its objects */
#include "br_input.h"
#include "br_window.h"
#include "br_mainloop.h"
#include "br_gamestep.h"    /* g_pfnStep */
#include "br_boot.h"        /* g_brAppModeW / g_brAppModeH == 0x100A7514/18 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * Storage.
 * ------------------------------------------------------------------ */
BrWndPlatformOps g_brWndPlatform;
BrWndMsgHookA    g_pfnBrWndMsgHookA;
BrWndMsgHookB    g_pfnBrWndMsgHookB;

static int32_t s_aShadow[BR_SH_COUNT];
static int32_t s_aFrontierHits[BR_WF_COUNT];
static int32_t s_iModeResult;   /* 0x1001DD80's answer. 0 == failed. */

static const char *const s_apszFrontier[BR_WF_COUNT] = {
    "0x10002580 EAR create music channel",
    "0x10002AF0 music play track",
    "0x10002F70 music stop",
    "0x10002760 EAR shut channel down",
    "0x10002CF0 music next track",
    "0x10002830 MCI notify -> next track",
    "0x100325B0 WM_DESTROY teardown",
    "0x100609F0 deactivate 1/4",
    "0x10002EB0 deactivate 2/4",
    "0x1006BD70 deactivate 3/4",
    "0x10061440 deactivate 4/4",
    "0x10004F50 deactivate arm 1/2",
    "0x10005330 deactivate arm 2/2",
    "0x1007296C deactivate tail",
    "0x1001DD80 re-set video mode",
    "0x10019A40 activate tail"
};

/* (port-only BrWndShadowGet removed) */


/* @n64 0x8021E998 located */
/* (port-only BrWndShadowSet removed) */


/* (port-only BrWndFrontierHits removed) */


/* @n64 0x8026CE20 located */
/* (port-only BrWndFrontierName removed) */


/* (port-only BrWndFrontierReport removed) */


/* (port-only BrWndSetModeResult removed) */


/* (port-only frontier removed) */


/* (port-only BrInputResetForTest removed) */


/* A NULL-safe string fetch. 0x1006D280 returns NULL for an out-of-range id and
 * MessageBoxA accepts a NULL lpText, so a NULL here is faithful, not a hole. */
/* (port-only brstr removed) */


/* ================================================================== *
 * 0x10070370 -- WM_ACTIVATE. 45 bytes, __cdecl, one argument.
 *
 *   10070370  mov eax,[esp+4]              eax = wParam
 *   10070376  mov [0x105BC740], eax        gate 1 = the WHOLE wParam
 *   1007037B  and ecx, 0xFFFF              ecx = LOWORD  (WA_* state)
 *   10070381  shr eax, 0x10                eax = HIWORD  (fMinimized)
 *   10070386  mov [0x105BC744], ecx        gate 2 = LOWORD
 *   1007038C  mov [0x105BC748], eax        gate 3 = HIWORD -- the INVERTED one
 *   10070391  je  0x10070397               (flags from `test ecx,ecx`)
 *   10070393  test eax,eax
 *   10070395  je  0x1007039C               -> bare ret
 *   10070397  jmp 0x10008D60               -> also a bare ret, see below
 *
 * So gate 3, the one br_mainloop.c tests with the opposite polarity, is
 * WM_ACTIVATE's fMinimized. That is what makes "invert it and the game runs
 * only while minimised" a literal description rather than a figure of speech.
 *
 * The tail is dead weight and is transcribed as a comment rather than as code:
 * 0x10008D60 is ONE BYTE, `c3` -- a bare `ret` (CONVENTIONS.md, "Facts not to
 * re-derive"; re-checked against BRGlide.dll for this file). Both arms of the
 * two-way branch therefore do nothing whatsoever, and there is no side effect
 * to preserve. Note the shape though: CONVENTIONS.md's warning is that a call
 * REACHING 0x10008D60 says nothing about the CALLER's side effects. Here the
 * callee itself is the stub and the branch has no other body, which is a
 * different and much weaker claim -- it is safe.
 * ================================================================== */
/* WHAT IT DOES: notes whether the game window has just been given or lost the
 * keyboard focus, and whether it was minimised, so the main loop knows when to
 * keep running and when to sit still. It only records the state; the actual
 * pausing is done elsewhere. */
/* @implements 0x10070370 glide BrOnActivate */
/* Matching build names the three gates and the 0x10008B80 stub directly so
 * MSVC emits the original's `mov [imm32]` stores and tail `jmp`. */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x10680598 / 0x105BC740 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x1068059C / 0x105BC744 */
/* 64-bit core: declared once, in br_globals.h or its struct's header */   /* 0x106805A0 / 0x105BC748 */
/* BrOnActivateTail: prototype in br_funcs.h */

/* 64-bit core: GetWindowLongA is declared by the platform headers */
/* 64-bit core: DefWindowProcA is declared by the platform headers */
/* 64-bit core: InvalidateRect is declared by the platform headers */
/* 64-bit core: MessageBoxA is declared by the platform headers */
/* 64-bit core: PostMessageA is declared by the platform headers */
/* 64-bit core: PostQuitMessage is declared by the platform headers */
/* 64-bit core: SetCursor is declared by the platform headers */

void BrOnActivate(BrWParam wParam)
{
    uint32_t lo;
    uint32_t hi;

    lo = (uint32_t)wParam;
    (*(uint32_t *)&DAT_105bc740) = lo;
    lo &= 0xFFFFu;
    hi = (uint32_t)wParam >> 16;
    (*(uint32_t *)&DAT_105bc744) = lo;
    (*(uint32_t *)&DAT_105bc748) = hi;
    if (lo == 0u || hi != 0u)
        BrPodNop();
}

/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* BrSub100770C0: prototype in br_funcs.h */

/* WHAT IT DOES: bring the keyboard input system up, but only on the FIRST
 * caller -- later callers just increment the count. Clears the key-state and
 * key-mapping tables on that first call. BrDiKeyboardShutdown is the
 * matching release. */
/* @implements 0x100703D0 glide FUN_100703d0 */
int FUN_100703d0(void)

{
  int iVar1;
  int *puVar2;
  
  g_brFfb.pEffectSpring = (BrDiObj *)(intptr_t)((*(int *)&g_brFfb.pEffectSpring) + 1);
  if ((((intptr_t)(g_brFfb.pEffectSpring))) == 1) {
    (*(int *)&g_brInKeyCur) = 1;
    (*(int *)&g_brInKeyPrev) = 0;
    puVar2 = &(*(int *)&g_brInKeys);
    for (iVar1 = 0x80; iVar1 != 0; iVar1 = iVar1 + -1) {
      *puVar2 = 0;
      puVar2 = puVar2 + 1;
    }
    puVar2 = &(*(int *)&g_brInJoy);
    for (iVar1 = 0x88; iVar1 != 0; iVar1 = iVar1 + -1) {
      *puVar2 = 0;
      puVar2 = puVar2 + 1;
    }
    (*(int *)&g_brInJoyPrev) = 0;
    DAT_118eebd0 = 1;
    BrSub100770C0();
    /* the keyboard (the original then told DirectInput its state block and
       the game window's hold on it; br_in knows both) */
    iVar1 = br_in_create(&DAT_10078718, (void **)&g_pBrDik18ABDD0);
    if (iVar1 < 0) {
      return 0;
    }
    if ((*(int * *)&g_pBrDik18ABDD0) != (int *)0x0) {
      br_in_acquire((*(void * *)&g_pBrDik18ABDD0));
    }
  }
  return 1;
}

/* ================================================================== *
 * 0x10019350 -- the player switching away from the game and back.
 *
 * ESP TRACE, because the lParam read is late and unbracketed:
 *   entry                      esp = R;  hWnd R+4, wParam R+8, lParam R+0xC
 *   10019350 push esi          esp = R-4
 *   10019351 mov esi,[esp+8]   R-4 + 8    = R+4    -> hWnd
 *   10019355 push edi          esp = R-8
 *   10019356 mov edi,[esp+0x10]R-8 + 0x10 = R+8    -> wParam  (fActive)
 *   10019464 mov eax,[esp+0x14]R-8 + 0x14 = R+0xC  -> lParam
 * Every call in between is balanced, so esp is still R-8 at 0x10019464. Ends
 * in a bare `ret` and the call site does `add esp,0xC`: __cdecl.
 *
 * The shape: a DEACTIVATE block that runs only when fActive is 0, then a
 * RE-READ of the gate that runs the activate work. Both halves are in one
 * function and neither is an else of the other.
 * ================================================================== */
/* WHAT IT DOES: handles the player switching away from the game and back
 * again. On the way out it shuts the running subsystems down and marks the
 * display as needing to be rebuilt; on the way back in it re-applies the video
 * mode, and if that fails it apologises with a message box and asks the window
 * to close. Both halves live in one function and the second is not an else of
 * the first, so a single call can do both. */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* BrSub100609F0: prototype in br_funcs.h */
/* BrSub10002EB0: prototype in br_funcs.h */
/* BrSub1006BD70: prototype in br_funcs.h */
/* BrSub10061440: prototype in br_funcs.h */
/* BrSub10004F50: prototype in br_funcs.h */
/* BrSub10005330: prototype in br_funcs.h */
/* BrSub1007296C: prototype in br_funcs.h */
/* BrSetVideoMode: prototype in br_funcs.h */
/* BrStrId: prototype in br_funcs.h */
/* BrSub10019A40: prototype in br_funcs.h */

/* WHAT IT DOES: handle the window losing or gaining focus -- alt-tab, or the
 * player clicking away. On losing focus it releases the things another
 * application must be allowed to take (input devices, sound, the 3dfx
 * hardware) and remembers that it did; on regaining it, it takes them back.
 * Getting this wrong is what leaves a full-screen game holding the display
 * after the player has switched away. */
/* @implements 0x10019350 glide BrOnActivateApp */
void BrOnActivateApp(int on)
{
    (*(uint32_t *)&DAT_105bc740) = (uint32_t)on;
    if (on == 0) {
        if (g_BrX06909B4 == 0 && (DAT_105ccb68[8]) == 0) {
            BrWrap_10067980();
            BrCdPause();
            BrSndBankMute();
            BrSndTableClear();
            (*(int32_t *)&DAT_105bc8dc) = 0;
            if (g_brRaceNet != 0 && g_brRaceTick != 0 &&
                (DAT_105ccb68[8]) == 0 && (*(int32_t *)&g_aBrRaceCar[0].lap) < (*(int32_t *)&g_CBE8)) {
                BrNetLockSetIfZero22AAF4();
                BrNetBeaconTick();
            } else {
                g_BrX06909B4 = 1;
            }
        }
        BrPodNop();
        (*(int32_t *)&g_brRaceRules) = 1;
    }
    if ((*(uint32_t *)&DAT_105bc740) != 0) {
        if ((*(int32_t *)&g_brRaceRules) == 1 && (*(uint32_t *)&DAT_105bc748) == 0) {
            if (BrGlideResOpen((*(int32_t *)&BrGbiRectG_A7514), (*(int32_t *)&BrGbiRectG_A7518)) == 0) {
                br_os_message_box(BrStrGet(0x129), 0);
                br_os_quit(0);
            }
            (*(int32_t *)&g_brRaceRules) = 2;
        }
        BrPodNop();
        BrRaceClockReset();
    }
}

/* ================================================================== *
 * The window's events (br_os.h BrOsHandlers).
 * ================================================================== */
/* The menu system and the multiplayer layer see the window's events while
 * the current phase arms them (its f68). */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
int BrWmArmed(void)
{
    BrPhase_ *pHook = (BrPhase_ *)g_brPAA29B8;
    return pHook != 0 && pHook->f68 != 0;
}

/* 0x100597C0 is a 2-arg thiscall: `this` in ecx is the device pointer held
 * at 0x10AC61E0, plus one unread stack dword (`ret 4`). */
#include "br_match.h"
extern void BR_THISCALL1 BrSub10060750(BrObj2C *pDev);

/* WHAT IT DOES: the game window gained (on) or lost the player's attention:
 * the menu system's pause state and layout refresh, then the focus handlers
 * above. */
void BrOnFocus(int on)
{
    BrOnActivateApp(on);
    if (BrWmArmed()) {
        (*(int32_t *)&g_BrAA33E0) = (on == 0);
        if (g_pBrAA2E80 != 0)
            BrSub10060750(g_pBrAA2E80);
    }
    BrOnActivate((uintptr_t)(on ? 1 : 0));
}

/* WHAT IT DOES: a typed character. Recorded as the pending menu key unless
 * a modifier byte is held or the keyboard is locked out. */
void BrOnChar(uint32_t ch)
{
    if (!BrWmArmed())
        return;
    if (BrGlNavOff5B9C != 0)
        return;
    if ((*(unsigned char *)&g_BrDikState[200]) & 0x80)
        return;
    if ((*(unsigned char *)&g_BrDikState[208]) & 0x80)
        return;
    if ((*(unsigned char *)&g_BrDikState[203]) & 0x80)
        return;
    if ((*(unsigned char *)&g_BrDikState[205]) & 0x80)
        return;
    (*(int32_t *)&DAT_10ac6744) = (int32_t)ch;
}

/* WHAT IT DOES: the CD music ended (in mode 1, the game's own CD player):
 * on to the next track unless the game is paused away. */
/* BrSub10002830: prototype in br_funcs.h */
void BrOnCdEnded(int device)
{
    if ((*(int32_t *)&DAT_1007b074) != 1)
        return;
    if (device == (*(int32_t *)&g_220C40) && g_BrX06909B4 == 0)
        FUN_10002830();
}

/* WHAT IT DOES: the EAR sound system finished a CD track (mode 2): on to
 * the next track if it was the one the game is playing. */
/* BrGet1021C788: prototype in br_funcs.h */
void BrOnEarCd(int event)
{
    if ((*(int32_t *)&DAT_1007b074) != 2)
        return;
    if (event == BrGetGlobal_1C788())
        BrCdTrackNextWrap();
}

/* what the platform tells the game about its window */
const BrOsHandlers g_brWindowHandlers = { BrOnFocus, BrOnChar, BrOnCdEnded, BrOnEarCd };

/* -- Ghidra-matched functions --------------------------- */
/* 0x10070170, the seek to a WAV file's data chunk, is part of BrWavLoad's
 * own reading of the file (br_sndload.c). */

/* ------------------------------------------------------------------ */
/* 0x10059E70                                                         */
/* ------------------------------------------------------------------ */

/* FUN_100706d0: prototype in br_funcs.h */

/* WHAT IT DOES: reads the live joystick/pad buttons into two analog
 * bytes plus a packed two-byte mask the rest of the input layer uses. */
/* @implements 0x10059E70 glide BrPadPackButtons */
void BrPadPackButtons(unsigned char *out)
{
    unsigned int flags;
    /* BrInputPoll returns before writing either axis on the frame the pause
     * key is pressed (0x4000), and the original then packs whatever its
     * stack held there.  The core starts both at 0, a centred stick, so that
     * frame does not depend on the previous call's stack. */
    unsigned char a[4] = {0};
    unsigned char b[4] = {0};

    flags = BrInputPoll(a, b);
    out[2] = a[0];
    out[3] = b[0];
    *(unsigned short *)out = 0;
    if ((flags & 0x10) != 0) {
        *(unsigned short *)out = 0x8400;
    }
    if ((flags & 4) != 0) {
        out[1] |= 0x88;
    }
    if ((flags & 1) != 0) {
        out[1] |= 2;
    }
    if ((flags & 2) != 0) {
        out[1] |= 1;
    }
    if ((flags & 8) != 0) {
        out[1] |= 0x40;
    }
    if ((flags & 0x100) != 0) {
        out[0] |= 8;
    }
    if ((flags & 0x200) != 0) {
        out[0] |= 2;
    }
    if ((flags & 0x400) != 0) {
        out[0] |= 4;
    }
    if ((flags & 0x8000) != 0) {
        out[1] |= 0x10;
    }
    if ((flags & 0x20) != 0) {
        out[0] |= 0x10;
    }
    if ((flags & 0x40) != 0) {
        out[0] |= 0x20;
    }
}

/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */

/* WHAT IT DOES: update the button-latch state: detect new presses by comparing current vs previous frame. */
/* @implements 0x10059060 glide BrInputLatchUpdate */

int BrInputLatchUpdate(void)

{
  int iVar1;
  
  iVar1 = 0;
  do {
    *(unsigned int *)((char *)&g_act0 + iVar1) = (unsigned int)(*(int *)((char *)&DAT_10ac66e8 + iVar1) == 0);
    *(unsigned int *)((char *)&DAT_10ac66e8 + iVar1) = *(unsigned int *)((char *)&BrGlNavEdge6720 + iVar1);
    *(unsigned int *)((char *)&g_act0 + iVar1) =
         *(unsigned int *)((char *)&g_act0 + iVar1) & *(unsigned int *)((char *)&BrGlNavEdge6720 + iVar1);
    iVar1 = iVar1 + 4;
  } while (iVar1 < 0x10);
  return;
}


/* 0x10AC61E0 -- the DirectInput record 0x10059350.cpp builds; its device
 * pointer sits at +0x50.  Only the two vtable slots used here are named. */
struct BrDIPollDev;

typedef struct BrDIPollDev BrDIPollDev;  /* a device (br_in.h) */

typedef struct BrDIPollRec {
    char          pad00[0x50];
    BrDIPollDev  *pDev;                                 /* +0x50 */
} BrDIPollRec;

/* 64-bit core: declared once, in br_globals.h or its struct's header */

/* WHAT IT DOES: read the four action buttons straight off the DirectInput
 * device and report which one has just been pressed.  Clears the four
 * current-state words, asks the device for its 16-byte state block,
 * re-acquires it if it has been lost, sets a word for each button whose
 * high bit is down, lets 0x10059060 turn those into new-press flags, and
 * returns the index of the first button that flagged.  -1 when none did,
 * and also when there is no device at all. */
/* @implements 0x100705F0 glide BrInputPollPressed */
int BrInputPollPressed(void)
{
    /* Hand-transcribed from the asm.  The state block is a DIMOUSESTATE:
     * the buttons are a byte array at +12, which VC5 reads as one dword and
     * tests through al/ah.  The four-word clear is a memset (its zero stays
     * local; four `= 0` stores make VC5 keep 0 in esi for the whole body),
     * and the first-press scan walks an address compared SIGNED (`jl`). */
    struct {
        int32_t       lX, lY, lZ;         /* LONG: 32-bit in DIMOUSESTATE */
        unsigned char rgbButtons[4];      /* +0x0C */
    } st;
    BrDIPollDev *pDev;
    int hr;
    int i;
    int *p;

    if ((*(BrDIPollRec * *)&g_pBrAA2E80) == 0 || (*(BrDIPollRec * *)&g_pBrAA2E80)->pDev == 0)
        return -1;

    memset(&BrGlNavEdge6720, 0, 16);

    /* Re-read the device: the clear may alias it as far as the compiler
     * knows, so this is a second load, not the tested one. */
    pDev = (*(BrDIPollRec * *)&g_pBrAA2E80)->pDev;
    hr = br_in_state(pDev, 0x10, &st);
    /* 0x8007001E only -- any other failure is left alone. */
    if (hr != 0 && hr == 0x8007001E) {
        pDev = (*(BrDIPollRec * *)&g_pBrAA2E80)->pDev;
        br_in_acquire(pDev);
    }

    if (st.rgbButtons[0] & 0x80)
        ((int *)&BrGlNavEdge6720)[0] = 1;
    if (st.rgbButtons[1] & 0x80)
        ((int *)&BrGlNavEdge6720)[1] = 1;
    if (st.rgbButtons[2] & 0x80)
        ((int *)&BrGlNavEdge6720)[2] = 1;
    if (st.rgbButtons[3] & 0x80)
        ((int *)&BrGlNavEdge6720)[3] = 1;

    BrInputLatchUpdate();

    i = 0;
    for (p = (int *)&g_act0;
         (ptrdiff_t)p < (ptrdiff_t)((int *)&g_act0 + 4);
         p++, i++) {
        if (*p != 0)
            return i;
    }
    return -1;
}

/* 64-bit core: declared once, in br_globals.h or its struct's header */

/* WHAT IT DOES: take hold of the joystick again -- what has to happen after
 * the game regains focus before it can read the device again. Reports whether it succeeded, and false if there is no
 * device. */
/* @implements 0x100706B0 glide BrDiAcquire */
int BrDiAcquire(void)

{
  int iVar1;
  
  if ((*(int * *)&g_brFfb) != (int *)0x0) {
    iVar1 = br_in_acquire((*(void * *)&g_brFfb));
    return (iVar1 >= 0);
  }
  return 0;
}

/* Hand-matched from disassembly: 0x100592F0
 * fastcall: pointer in ecx, ten fields zeroed in source order, returns this. */

/* WHAT IT DOES: the constructor of the 0x54-byte DirectInput object that
 * Ctl71FC0::Activate (0x10071FC0) news on first use: zeroes +0x2C..+0x50
 * (the +0x50 store first) and leaves the first 0x2C bytes as they are.  A
 * C++ constructor, written as __fastcall (this in ecx). */
/* @implements 0x100592F0 glide FUN_100592f0 */
int *__fastcall FUN_100592f0(int *p)
{
  p[20] = 0;   /* 0x50 */
  p[11] = 0;   /* 0x2c */
  p[12] = 0;   /* 0x30 */
  p[13] = 0;   /* 0x34 */
  p[14] = 0;   /* 0x38 */
  p[15] = 0;   /* 0x3c */
  p[16] = 0;   /* 0x40 */
  p[17] = 0;   /* 0x44 */
  p[18] = 0;   /* 0x48 */
  p[19] = 0;   /* 0x4c */
  return p;
}
