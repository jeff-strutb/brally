#include "slice2_25.h"   /* br_globals: its objects */
#include "br_ui.h"   /* BrUiCtl_, the canonical record */
/* WHAT IT DOES: the multiplayer layer's own calls on the main loop: a chat
 * line arrived (BrOnNetText) and the once-a-second session tick
 * (BrOnNetTick); each runs while the menu system's window hooks are armed. */
#define _CRTIMP __declspec(dllimport)

class Sel {
public:
    virtual void s0();
    virtual void s1();
    virtual void s2();
    virtual void s3();
    virtual void s4(int, int, int, void *, int);
};

class GameObjS {
public:
    char pad[0x3838];
    Sel sel;
};


extern "C" {
/* 64-bit core: g_pGame is defined once, in br_globals.c */
/* 64-bit core: g_timerOn is defined once, in br_globals.c */
/* 64-bit core: g_timerArg is defined once, in br_globals.c */
/* 64-bit core: g_netHold is defined once, in br_globals.c */
/* 64-bit core: g_selArg is defined once, in br_globals.c */
/* BrTick36300: prototype in br_funcs.h */
/* BrTick36510: prototype in br_funcs.h */
}

/* The chat line is a block the poster allocated (a GlobalAlloc block
 * there, malloc here); this call hands it over. */

/* a chat line (lp: its text) arrived: append it to the list */
void BrOnNetText(uintptr_t wp, intptr_t lp)
{
    GameObjS *p;
    (void)wp;
    if (!BrWmArmed() || g_guardA == 0)
        return;
    p = g_pGame;
    if (p != 0) {
        /* append the chat line: the list's slot 4 */
        BrTextList *pl = &((BrUiCtl_ *)(p))->list;
        pl->pVtbl->f10(pl, (const void *)lp, 0, 1, &g_selArg, 1);
    }
    free((void *)lp);
}

/* the session tick, once a second */
void BrOnNetTick(uintptr_t wp, intptr_t lp)
{
    (void)wp;
    (void)lp;
    if (!BrWmArmed() || g_guardA == 0)
        return;
    if (g_brPAA29D4)
        BrNetEnumSessionsStart(g_brP277B40);
    if (g_host == 0)
        BrNetSessionApply();
}
