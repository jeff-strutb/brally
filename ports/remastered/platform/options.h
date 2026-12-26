/* options.h: Top Gear Rally Remastered's settings (options.c): what the
 * player chooses on the pause screen (pause.c), applied to both games at once
 * and kept in the app's save folder.  Widescreen, Menus and View Distance are no longer
 * choices: always on, Top Gear Rally's (USA) and each track's own (rm_view.h); their numbers stay, as the
 * games still ask for them. */
#ifndef RM_OPTIONS_H
#define RM_OPTIONS_H

enum {
    RM_OPT_WIDESCREEN,              /* 1: a race fills the window (0: the games' 4:3) */
    RM_OPT_MUSIC,                   /* RM_MUSIC_*: which soundtrack plays */
    RM_OPT_FPS,                     /* 1: the frame rate shown at the bottom centre */
    RM_OPT_MENUS,                   /* RM_MENUS_*: whose menus the app shows */
    RM_OPT_VIEWDIST,                /* how far a race view sees: RM_VIEW_TRACK, or a distance */
    RM_OPT_FULLSCREEN,              /* 1: the window fills its screen */
    RM_OPT_MUSICVOL,                /* 0..10: the music's volume (Top Gear Rally's steps) */
    RM_OPT_SFXVOL,                  /* 0..10: the sound effects' */
    RM_OPT_UNITS,                   /* RM_UNITS_*: speeds shown in */
    RM_OPT_FPSCAP,                  /* the most frames a second shown, 0: as many as the display takes (pace.c) */
    RM_OPT_HUDSIZE,                 /* a race's HUD, per cent of its own size: RM_HUD_MIN..RM_HUD_MAX in RM_HUD_STEPs */
    RM_OPT_AA,                      /* 1: a race drawn at twice the window's pixels each way, four to one on the screen */
    RM_OPT_COUNT
};
/* the soundtrack: Boss Rally's CD, or Top Gear Rally's pieces with the USA
 * cartridge's front-end tune or Europe's and Japan's (its races' are the same) */
enum { RM_MUSIC_PC, RM_MUSIC_N64, RM_MUSIC_N64_PAL, RM_MUSIC_COUNT };
/* the menus: Top Gear Rally's as the USA cartridge has them, Boss Rally's, or
 * Top Gear Rally's as Japan's cartridge has them (its pictures and text, its
 * saves to the cartridge's EEPROM) */
enum { RM_MENUS_TGR, RM_MENUS_BR, RM_MENUS_TGR_PAL, RM_MENUS_COUNT };
/* the View Distance: the track's own (Boss Rally's table, rm_view.h; no longer a choice), or a
 * distance for every track, RM_VIEW_MIN..RM_VIEW_MAX in steps of RM_VIEW_STEP
 * (the game's own is 400) */
enum { RM_VIEW_TRACK = 0, RM_VIEW_MIN = 100, RM_VIEW_MAX = 3000, RM_VIEW_STEP = 50 };
enum { RM_UNITS_KMH, RM_UNITS_MPH };
enum { RM_HUD_MIN = 80, RM_HUD_MAX = 150, RM_HUD_STEP = 10 };
/* the FPS caps offered, in order; 0 none */
#define RM_FPS_CAPS { 0, 30, 60, 75, 90, 120, 144, 165, 240 }
#define RM_FPS_NCAPS 9

/* the frames kept to the cap (pace.c), by whichever game is in front: whether the
 * next is due; the same, waited for up to ns nanoseconds; and one shown */
int  rm_fps_due(void);
int  rm_fps_wait(unsigned long long ns);
void rm_fps_shown(void);

int  rm_option(int which);
/* the choice, now: both games told, the music crossfaded, the file written */
void rm_option_set(int which, int value);
/* the kept choices, applied (main.c, before either game starts) */
void rm_options_load(void);

/* the app closes, as its window's close does: Boss Rally's Quit when its
 * menus are the app's (mux.c); 0 where an app does not close itself (the
 * iPhone) */
int  rm_quit(void);

#endif
