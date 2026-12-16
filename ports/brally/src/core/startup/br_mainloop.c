/* br_mainloop.c -- see br_mainloop.h. 0x10019730's loop. */
#include "br_mainloop.h"
#include "br_boot.h"

#include <stddef.h>

/* 0x105BC740, 0x105BC744, 0x105BC748. Zero at load. */
static int s_fReady1;
static int s_fReady2;
static int s_fSuspended;

/* (port-only BrMainLoopSetReady removed) */


/* @n64 0x8022F5D0 located */
/* (port-only BrMainLoopSetSuspended removed) */


/* (port-only BrMainLoopReady1 removed) */

/* (port-only BrMainLoopReady2 removed) */

/* (port-only BrMainLoopSuspended removed) */


/* The gate, spelled out to match the original's three separate tests rather
 * than folded into one expression -- 0x105BC748 is tested with `jne` where the
 * other two use `je`, and that asymmetry is the whole content of the gate. */
/* (port-only BrMainLoopFrameAllowed removed) */


/* WHAT IT DOES: the main loop: the outer loop the game sits in from
 * startup to shutdown. The queued calls (the window's events, what the game
 * defers to itself, its timers) run first and completely, and only when
 * there are none does a frame get to run -- and then only if three separate
 * readiness flags allow it. The loop ends when the game is asked to quit or
 * a frame reports that it should stop. */
/* @implements 0x10019730 glide BrMainLoopRun */
/* The window bring-up in front of the loop -- shown and given the focus --
 * and the mode-2 gate. The original tests the three readiness globals
 * inline, so this arm spells them out. */
/* 64-bit core: declared once, in br_globals.h or its struct's header */    /* the game window */
/* 64-bit core: declared once, in br_globals.h or its struct's header */    /* nCmdShow, stashed by RallyMain */
/* 64-bit core: declared once, in br_globals.h or its struct's header */    /* renderer mode; 2 takes the extra hook */
/* 64-bit core: declared once, in br_globals.h or its struct's header */    /* the two ready flags and the suspend flag */
/* 64-bit core: declared once, in br_globals.h or its struct's header */
/* 64-bit core: declared once, in br_globals.h or its struct's header */

/* BrWindowEarStartup: prototype in br_funcs.h */
/* BrAppFrame: prototype in br_funcs.h */


void BrMainLoopRun(void)
{
    br_os_window_show();                                       /* 0x10019744 */

    if ((*(int32_t *)&DAT_1007b074) == 2) {                     /* 0x10019763 */
        BrWindowEarStartup((*(void * *)&g_brOwner5BC72C));        /* 0x10019773, cdecl */
    }

    for (;;) {
        /* 0x10019793: the queued calls (the window's events, the game's own
         * deferred ones, the timers) run first and completely. */
        if (br_os_poll() != 0)
            continue;

        /* 0x100197B1: quit asked, with nothing left queued: the loop ends
         * without running a frame. */
        if (br_os_quit_asked())
            return;

        /* 0x100197C7 -- three separate tests, and the third is INVERTED. */
        if (DAT_105bc740 != 0 && DAT_105bc744 != 0 && DAT_105bc748 == 0) {
            if (BrAppFrame() == 0) {             /* 0x100197E2 */
                return;
            }
            continue;
        }

        br_os_idle();                                   /* 0x100197ED -- BLOCK */
    }
}
