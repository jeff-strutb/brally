/* menu.h -- the front end's menu items and the records that embed them
 * (docs/tgrally/decomp/menu-analysis.md).  The rows and the tables that list
 * them are defined natively in menus/frontdata.c, as the cartridge has them.
 */
#ifndef TGR_MENU_H
#define TGR_MENU_H

/* One row of a menu screen.  A screen is a NULL-terminated array of MenuItem
 * pointers. */
typedef struct MenuItem {
    const char *label;          /* may carry %XY colour codes */
    unsigned int flags;
    void *icon;                 /* its decompressed icon: NULL until the screen loads it */
    unsigned int iconRomStart;  /* the icon's file in the ROM */
    unsigned int iconRomEnd;
} MenuItem;

/* A track: its menu row first, then the ROM ranges of its files and the
 * rewards and time allowed per car class and difficulty. */
typedef struct BrTrack {
    MenuItem item;
    int x14;                    /* ROM offset of the track data (its range ends at present) */
    int present;                /* end of that range; zero for a row that is no track */
    int x1c;                    /* ROM offset of a 0x20-byte header + packed data (D_803736B0) */
    int x20;
    int x24;                    /* the same for D_80373ED0 */
    int x28;
    float award[4][3][7];       /* [car class][difficulty][checkpoint]; [6] is the time allowed */
} BrTrack;

extern MenuItem *BrMenuHandling[4];   /* the car-select screen's setup choices: handling */
extern MenuItem *BrMenuTransmission[3];   /* transmission */
extern MenuItem *BrMenuTyres[4];   /* tyres */
extern MenuItem *BrMenuSuspension[4];   /* suspension */
extern MenuItem *BrMenuPreset[4];   /* the setup presets: the default, one loaded, a custom one */
extern MenuItem *BrMenuWeather[6];   /* the weathers */
extern MenuItem *BrMenuMain[8];   /* the main menu */
extern MenuItem *BrMenuPlayers[3];   /* one player or two */
extern MenuItem BrOptionRows[];            /* the options screen's rows: BGM, SFX, units, ... */
extern MenuItem *BrMenuOptions[8];
extern MenuItem *BrMenuControllers[6];
extern BrTrack BrTracks[14];
extern MenuItem *BrMenuTracks[16];   /* the track menu: the tracks, their mirrors, then the season's rows */

/* the six seasons' names: [round][0] the title, [round][1] its subtitle */
extern const char *const BrRoundNames[6][2];

/* the car-select screen's car names, by car */
extern const char *const BrCarNames[13];

#endif
