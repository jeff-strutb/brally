/* mux.h: the games under one host (mux.c): Top Gear Rally from the USA
 * cartridge (it owns the window), Boss Rally, and Top Gear Rally from
 * Japan's (the Menus TGR (PAL/Japan)). */
#ifndef MUX_H
#define MUX_H

enum { MUX_TGR, MUX_BR, MUX_TGRP, MUX_COUNT };

/* the Top Gear Rally whose menus the player is in (MUX_TGR or MUX_TGRP):
 * its sound is heard, the other's is not */
void mux_tgr_active(int game);
int  mux_tgr_active_game(void);

/* the game the player sees, hears and drives from now on */
void mux_front(int game);
int  mux_front_game(void);

/* ---- a touch host's fingers (mux.c) ------------------------------------------------ */
enum {
    RM_TOUCH_DRIVE = 1,                 /* a race is driven: the wheel and the brake */
    RM_TOUCH_BR = 2,                    /* Boss Rally is in front */
    RM_TOUCH_POINTER = 4,               /* the finger is the paint shop's pointer */
    RM_TOUCH_PAUSED = 8,                /* the pause screen is open */
    RM_TOUCH_BACK = 16,                 /* the back button is shown */
    RM_TOUCH_PAUSE = 32                 /* the pause button is shown */
};
int  rm_touch_state(void);
void rm_touch_tap(float u, float v);    /* fractions of the area the games are drawn in */
void rm_touch_swipe(float dx, float dy);
void rm_touch_pause(void);              /* opens the pause screen, or shuts it */
void rm_touch_back(void);

/* the music the Remaster Options chose (options.h RM_MUSIC_*): crossfaded to */
void mux_music(int which);
/* the app's volumes, 0..10 each (options.c) */
void mux_volumes(int music, int sfx);

#endif
