/* rb.h: a game's first launch: its data made from the player's own copies.
 *
 * Each release is a finished game with none of the originals' data in it. The
 * first time it is started it asks for the dumps it needs, checks them by MD5,
 * and makes its data folder from them:
 *
 *   disc/              the CD's data track, the files the game reads: data
 *                      alone, no program (BRGlide.dat, BRString.dat: disc.c)
 *   music/cd/          its twelve audio tracks as FLAC
 *   romdata.bin        the cartridge's data, from the end of its code on
 *   tgrdata.bin        the same, converted for the game (tgr --convert)
 *   romdata-jpn.bin, tgrdata-jpn.bin   Remastered: Japan's cartridge's
 *   icon.ico, icon.png, icon.icns      the window's icon (Windows, Linux, Mac)
 *   setup.txt          which game and cartridge, and the build that made it
 *
 * The dumps are not needed again: a later build of the game that reads its
 * converted data differently makes it again from romdata.bin (rb_update).
 *
 *   Boss Rally      the BIN/CUE of the retail PC CD
 *   Top Gear Rally  one cartridge's ROM: the USA's, Europe's or Japan's
 *   Remastered      the CD, and the USA's and Japan's ROMs: each of its two
 *                   Top Gear Rally libraries has its own cartridge's data with
 *                   the other's front-end tune and three cars after it (as
 *                   ports/remastered/tools/regionextras.py makes them)
 *
 * The front ends (mac/, win/, linux/, ports/remastered/ios and /android) ask
 * and show; the work is here. Paths are UTF-8 everywhere. Every long call
 * reports progress through an rb_progress and stops early (with an error) when
 * *cancel becomes nonzero.
 */
#ifndef RB_H
#define RB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* which game */
enum { RB_BOSS_RALLY, RB_TOP_GEAR_RALLY, RB_REMASTERED };

typedef void (*rb_progress)(void *ctx, double fraction, const char *status);

/* the dumps the games are made for */
#define RB_BR_BIN_MD5  "31c64f9b1e09788c2dfc384b44af8f6c"   /* BossRally.BIN */
#define RB_BR_CUE_MD5  "a48a4a5860558177c3041afee57e03c9"   /* BossRally.cue */
#define RB_TGR_ROM_MD5 "6f7030284b6bc84a49e07da864526b52"   /* Top Gear Rally (USA), .z64 order */
#define RB_TGR_EUR_MD5 "1698508f521280d0a80e078ec981d4ac"   /* Top Gear Rally (Europe) */
#define RB_TGR_JPN_MD5 "6e0af13dcefee6a11c4d7262206d6d2d"   /* Top Gear Rally (Japan) */
/* Top Gear Rally's cartridges: each is a game of its own */
enum { RB_USA, RB_EUROPE, RB_JAPAN, RB_REGIONS };
const char *rb_region_name(int region);       /* "USA" / "Europe" / "Japan" */

const char *rb_game_name(int game);           /* "Boss Rally" / "Top Gear Rally" / "Top Gear Rally Remastered" */
/* the game's own executable: "brally64", "tgrally", "tgrally-eur", "tgrally-jpn" or "remastered" */
const char *rb_game_exe(int game, int region);
#define rb_needs_disc(game) ((game) != RB_TOP_GEAR_RALLY)
#define rb_needs_rom(game)  ((game) != RB_BOSS_RALLY)
#define rb_needs_rom_jpn(game) ((game) == RB_REMASTERED)     /* (rom the USA's, rom_jpn Japan's) */

/* ---- checking what the player provides ---------------------------------------- */
typedef struct rb_check {
    int  ok;                  /* the file is the dump the game is made for */
    char md5[33];             /* the file's MD5, as it is */
    char note[256];           /* why it is not, or how it was taken (byte order) */
    int  region;              /* a ROM: whose cartridge it is (RB_USA...); when not ok, the one its
                                 header's country code names; -1 none */
} rb_check;

/* the BIN image (MD5 over the whole file) */
int rb_check_bin(const char *path, rb_check *out, rb_progress cb, void *ctx, volatile int *cancel);
/* the cue sheet: its MD5, or else a track layout the same as the retail
 * disc's (a cue written by another ripper names the BIN differently) */
int rb_check_cue(const char *path, rb_check *out);
/* the ROM in any of the three byte orders (.z64, .v64, .n64): its MD5 as it
 * is, and in .z64 order against the three cartridges' (region: which) */
int rb_check_rom(const char *path, rb_check *out, rb_progress cb, void *ctx, volatile int *cancel);
/* Remastered wants one cartridge in each row: a matching ROM of another is not ok, and says so */
void rb_check_want(rb_check *c, int region);

/* ---- the data folder ---------------------------------------------------------------- */
typedef struct rb_job {
    int         game;
    const char *bin, *cue;    /* the CD */
    const char *rom;          /* Top Gear Rally: any cartridge's; Remastered: the USA's */
    const char *rom_jpn;      /* Remastered: Japan's */
    const char *data_dir;     /* the folder made; one there already is replaced once this one is whole */
    const char *stamp;        /* this build of the game (rb_data_state) */
    int         unchecked;    /* the player chose dumps whose MD5s do not match: only their sizes and
                                 layouts are checked */
} rb_job;

/* RB_DATA_NONE: the folder has no data for this game. RB_DATA_OLD: another build of the game converted
 * it: rb_update first. RB_DATA_READY: play. region (NULL: not wanted): the cartridge it is from */
enum { RB_DATA_NONE, RB_DATA_OLD, RB_DATA_READY };
int rb_data_state(int game, const char *data_dir, const char *stamp, int *region);
/* the whole folder from the dumps; 1 on success, else 0 with the reason in err and nothing left behind */
int rb_setup(const rb_job *job, rb_progress cb, void *ctx, volatile int *cancel, char *err, size_t errlen);
/* the cartridge's data converted again for this build, from the folder's own romdata.bin: no dump needed */
int rb_update(int game, const char *data_dir, const char *stamp, rb_progress cb, void *ctx, volatile int *cancel,
              char *err, size_t errlen);
/* a new version unzipped beside the old one, or anywhere else, takes the old one's data: the player is not
 * asked again. Each start notes the folder it plays from in a file of the user's own (rb_note_data); a game with no
 * data looks there (rb_noted_data: 1 when that folder has some) and copies it (rb_take_data: like rb_setup, whole or
 * not at all; converted again for this build when it needs to be). The old folder stays as it was */
void rb_note_data(const char *note, const char *data_dir);
int rb_noted_data(int game, const char *note, char *data_dir, size_t n);
int rb_take_data(int game, const char *from, const char *data_dir, const char *stamp, rb_progress cb, void *ctx,
                 volatile int *cancel, char *err, size_t errlen);
/* what a computer's game is told of the folder, in the environment it is started with (host_resource_dir,
 * host_cd_dir, host_music_dir) */
void rb_game_env(int game, const char *data_dir);
/* a computer's game keeps the player's saves and settings with itself: saves_dir, "saves" in the game's folder, or on
 * a Mac "NAME Saves" beside the app (in the app they would break its signature, and an update would delete them).
 * This gives the game started next that folder (BR_SAVEDIR).  A game with none yet takes a copy, whole or not at all, of
 * the ones played last (note: a file of the user's own that says where), else of those versions up to 1.08 kept in
 * the user's application data (user); the ones copied stay as they were.  Where saves_dir cannot be written the game's
 * saves are in the user's application data, where those versions kept them */
void rb_game_saves(int game, const char *saves_dir, const char *note, const char *user);
/* 1 when files can be made in dir (made first if need be) */
int rb_can_write(const char *dir);

/* ---- supplied by each front end -------------------------------------------------- */
/* the conversion: the game rb_game_exe names run with --convert (on a computer rb_convert_with does it; on a
 * phone the program itself), reading data_dir's romdata.bin (and romdata-jpn.bin) and leaving tgrdata.bin
 * (and tgrdata-jpn.bin) in work, an empty folder; 1 on success */
int rb_host_convert(int game, int region, const char *data_dir, const char *work, char *err, size_t errlen);
/* the window's icon shipped with the game ("icon.ico", "icon.png"), to go in the data folder; 0: none */
int rb_host_icon(char *path, size_t n);
/* rb_host_convert by running exe */
int rb_convert_with(const char *exe, const char *data_dir, const char *work, char *err, size_t errlen);

/* ---- utilities the core shares (util.c, md5.c) ---------------------------------- */
typedef struct rb_md5 { uint32_t a, b, c, d; uint64_t len; uint8_t buf[64]; } rb_md5;
void rb_md5_init(rb_md5 *m);
void rb_md5_update(rb_md5 *m, const void *p, size_t n);
void rb_md5_final(rb_md5 *m, uint8_t out[16]);
void rb_md5_hex(const uint8_t d[16], char out[33]);

#ifdef __cplusplus
}
#endif
#endif
