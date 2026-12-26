/* rb.h: the release builder's core, shared by the macOS, Windows and Linux front ends.
 *
 * The builder turns the player's own copies of the games into a native build
 * of one of three: Boss Rally (ports/brally), Top Gear Rally (ports/tgrally),
 * or Top Gear Rally Remastered (ports/remastered: Top Gear Rally's menus, Boss
 * Rally's engine running the races). The code ships inside the builder, built
 * with none of the originals' data in it; the data comes from the dumps the
 * player provides, checked by MD5:
 *
 *   Top Gear Rally  the N64 cartridge ROM (USA, Europe or Japan: the build is
 *                   that cartridge's): its data region, from the end of its
 *                   code to the end, converted by the game the builder stages
 *                   (--convert) into its tgrdata.bin
 *   Boss Rally      the BIN/CUE of the retail PC CD: the data track's files
 *                   (BRGlide.dll's data is read from there at start-up) and
 *                   its twelve audio tracks, encoded as FLAC
 *
 * Remastered reads the disc and two ROMs, the USA's and Japan's: each of its
 * two Top Gear Rally libraries has its own cartridge's data (tgrdata.bin,
 * tgrdata-jpn.bin) from the data with the other cartridge's front-end tune and three cars
 * after it (as ports/remastered/tools/regionextras.py makes them). The result
 * needs no dump once built. It is for the
 * system the builder runs on (Windows: Windows; Linux: Linux, on the
 * processor the builder is for; macOS: the Mac, or for Remastered the iPhone
 * and iPad as an .ipa). Remastered is built for Android too, by every builder
 * and for either processor, ARM or x86-64, whatever the builder runs on: a
 * signed .apk.
 *
 * Paths are UTF-8 everywhere. Every long call reports progress through an
 * rb_progress and stops early (with an error) when *cancel becomes nonzero.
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
/* what the build is for */
enum { RB_MACOS, RB_IOS, RB_WINDOWS, RB_LINUX, RB_ANDROID, RB_ANDROID_X86 };
                              /* RB_ANDROID: on ARM, as nearly every phone and tablet is */
#define rb_is_android(target) ((target) == RB_ANDROID || (target) == RB_ANDROID_X86)

typedef void (*rb_progress)(void *ctx, double fraction, const char *status);

/* the dumps the builder accepts */
#define RB_BR_BIN_MD5  "31c64f9b1e09788c2dfc384b44af8f6c"   /* BossRally.BIN */
#define RB_BR_CUE_MD5  "a48a4a5860558177c3041afee57e03c9"   /* BossRally.cue */
#define RB_TGR_ROM_MD5 "6f7030284b6bc84a49e07da864526b52"   /* Top Gear Rally (USA), .z64 order */
#define RB_TGR_EUR_MD5 "1698508f521280d0a80e078ec981d4ac"   /* Top Gear Rally (Europe) */
#define RB_TGR_JPN_MD5 "6e0af13dcefee6a11c4d7262206d6d2d"   /* Top Gear Rally (Japan) */
/* Top Gear Rally's cartridges: the builder builds each one's own game */
enum { RB_USA, RB_EUROPE, RB_JAPAN, RB_REGIONS };
const char *rb_region_name(int region);       /* "USA" / "Europe" / "Japan" */

#define RB_PRODUCT "Top Gear Rally Remastered"
const char *rb_game_name(int game);           /* "Boss Rally" / "Top Gear Rally" / RB_PRODUCT */
const char *rb_target_name(int target);       /* "Mac" / "iPhone" / "Windows" / "Linux" /
                                                 "Android (ARM)" / "Android (x86-64)" */
/* the dumps a game is built from */
#define rb_needs_disc(game) ((game) != RB_TOP_GEAR_RALLY)
#define rb_needs_rom(game)  ((game) != RB_BOSS_RALLY)
/* Remastered: the USA cartridge's ROM (rom) and Japan's (rom_jpn): its menus
 * are both cartridges' (TGR (USA) and TGR (PAL/Japan)) */
#define rb_needs_rom_jpn(game) ((game) == RB_REMASTERED)
/* what the build is called in the destination folder: "Boss Rally.app" (Mac),
 * "Top Gear Rally Remastered.ipa" (iPhone), "Top Gear Rally Remastered.apk" (Android, on x86-64
 * "... (x86-64).apk"), the folder "Boss Rally" (Windows, Linux);
 * Top Gear Rally's is its cartridge's: "Top Gear Rally (Japan).app" (region
 * matters for Top Gear Rally alone) */
const char *rb_output_name(int game, int target, int region);

/* ---- checking what the player provides ---------------------------------------- */
typedef struct rb_check {
    int  ok;                  /* the file is the dump the builder reads */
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
/* the BIN a cue sheet names, beside it: 1 and the path in out */
int rb_cue_bin_path(const char *cue, char *out, size_t n);

/* ---- building ---------------------------------------------------------------------- */
typedef struct rb_job {
    int         game;         /* RB_BOSS_RALLY / RB_TOP_GEAR_RALLY / RB_REMASTERED */
    int         target;       /* RB_MACOS / RB_IOS (Remastered only) / RB_WINDOWS / RB_LINUX /
                                 RB_ANDROID, RB_ANDROID_X86 (Remastered only) */
    const char *bin, *cue;    /* Boss Rally */
    const char *rom;          /* Top Gear Rally: its cartridge's ROM; Remastered: the USA's */
    int         region;       /* Top Gear Rally: the cartridge rom is (rb_check's region) */
    const char *rom_jpn;      /* Remastered: Japan's */
    const char *dest_dir;     /* the folder the build goes into */
    int         unchecked;    /* the player chose to build from dumps whose MD5s do not match: the
                                 build skips the MD5 checks (sizes and layouts still hold) */
} rb_job;

/* 1 when dest_dir already holds this target's output; *ours is 1 when this
 * builder made it (it then may be replaced) */
int rb_output_exists(const rb_job *job, int *ours);
/* the whole build; 1 on success, else 0 with the reason in err */
int rb_build(const rb_job *job, rb_progress cb, void *ctx, volatile int *cancel, char *err, size_t errlen);
/* where the build went (dest_dir/rb_output_name) */
void rb_output_path(const rb_job *job, char *out, size_t n);

/* the iPhone build's signing: the player's own Xcode signing when this Mac
 * has it (a certificate with a provisioning profile for it): 1 and its
 * description ("Apple Development: Name (ID)") in desc; 0 when the build will
 * be an unsigned .ipa. macOS only. */
int rb_ios_signing(char *desc, size_t n);
/* the Android build's signing: the file with this player's own key, made with
 * the first Android build. Android takes a newer build over an older one only
 * with the same key. */
void rb_android_key_path(char *out, size_t n);
/* the target an argument names, of Android's: "android" or "android-arm64"
 * (ARM), "android-x86_64"; else `other` */
int rb_android_arg(const char *name, int other);
/* what every front end's pages say of an Android build: which devices the
 * target is for, and once it is built how to install it and what to keep */
const char *rb_android_what(int target);
void rb_android_ready(char *out, size_t n);

/* ---- supplied by each front end -------------------------------------------------- */
/* where a piece shipped inside the builder is (a file, or the iPhone app's
 * folder): "brally64", "tgrally", "tgrally-eur", "tgrally-jpn", "remastered" (each
 * game for this system; Top Gear Rally one a cartridge),
 * "icon" (Remastered's icon: AppIcon.icns, icon.ico or icon.png), "ios-app", "ios-sign",
 * "android-arm64", "android-x86_64" (Remastered's packages, without data or signature);
 * 1 on success */
int rb_host_payload(const char *name, char *path, size_t n, char *err, size_t errlen);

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
