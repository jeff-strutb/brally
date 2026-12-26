/* build.c: checking the player's dumps and assembling the build.
 *
 * Mac: an app bundle
 *   Boss Rally.app/Contents/MacOS/brally64            the game
 *                 /Contents/Resources/disc/           the CD's data track
 *                 /Contents/Resources/music/cd/       its audio tracks 2..13 as FLAC
 *                 /Contents/Resources/BossRally.icns  the disc's icon
 *   Top Gear Rally.app/Contents/MacOS/tgrally           (Europe's and Japan's: "Top Gear
 *                     /Contents/Resources/tgrdata.bin  Rally (Japan).app", tgrally-jpn) the cartridge's data,
 *                                                      converted for the game
 *   Top Gear Rally Remastered.app/Contents/MacOS/remastered     the two games
 *                                /Contents/Resources/disc/, music/cd/, tgrdata.bin, tgrdata-jpn.bin,
 *                                AppIcon.icns
 * iPhone (Remastered): Top Gear Rally Remastered.ipa, the app (Payload/...app)
 *   with disc/, music/cd/, tgrdata.bin and tgrdata-jpn.bin inside, signed with the player's
 *   Xcode signing when this Mac has it (rb_ios_signing), else unsigned for the
 *   player to sign
 * Android (Remastered): Top Gear Rally Remastered.apk (on x86-64: ... (x86-64).apk), the package
 *   with assets/disc/..., assets/music/cd/..., assets/tgrdata.bin and assets/tgrdata-jpn.bin
 *   added and signed with the player's own key (apk.c)
 * Windows: a folder named for the game
 *   Boss Rally\Boss Rally.exe, icon.ico (the disc's), disc\, music\cd\
 *   Top Gear Rally\Top Gear Rally.exe, tgrdata.bin (Europe's and Japan's: Top Gear Rally (Japan)\...)
 *   Top Gear Rally Remastered\Top Gear Rally Remastered.exe, icon.ico, disc\, music\cd\, tgrdata.bin,
 *     tgrdata-jpn.bin
 * Linux: the same folder, the game without .exe and its icon a PNG (icon.png, the
 *   window's: host/linux), with a launcher for the desktop's menus beside them
 *   (Boss Rally.desktop: the game and its icon by their place once built)
 *
 * Top Gear Rally's data is converted here, once: the ROM's data is written to a temporary
 * file, the game just staged (for the iPhone and Android, this system's Remastered, which lays its
 * data out as the phone's does) is run with --convert to make the game's own tgrdata.bin from it,
 * and the temporary file is deleted; the game converts nothing when it runs.
 *
 * The build is made in a hidden folder beside its destination and renamed
 * into place when complete; an earlier build is replaced only when it carries
 * this builder's marker file. */
#include <stdlib.h>
#include <string.h>
#include "rb_int.h"

#ifdef __APPLE__
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

#ifndef RB_VERSION
#define RB_VERSION "0.0"
#endif

#define MARKER ".rally-builder"
#define BRGLIDE_MD5 "5d6417cd547097fd00954c6874f85e97"   /* BRGlide.dll on the retail disc */
#define TGR_ROM_SIZE 0x800000u
#define TGR_EXTRAS_CARS 0x40000u                          /* the extras: the tune, then the cars (regionextras.py) */
#define TGR_EXTRAS_LOGO 0x80000u                          /* then (the USA library's) Japan's title picture */
#define JPN_TITLE_IMAGE 0x732A0u                          /* Japan's BrRomImage of it (VA 0x802722A0), in its ROM */
#define JPN_TITLE_PALETTE 0x1F5EA0u                       /* its palette's packed record */

/* Top Gear Rally's cartridges: each one's MD5 (.z64 order), where its data begins (the port
 * reads from there to the end), where its front-end tune's packed record is, and its car
 * models table (0x60 bytes a car); the game each builds; a Mac app's identifier */
static const struct {
    const char *name, *md5;
    uint32_t data, tune, cars;
    const char *payload, *id;
} k_tgr[RB_REGIONS] = {
    { "USA", RB_TGR_ROM_MD5, 0x70AB0, 0xEBC00, 0x8BE0C, "tgrally", "com.strutb.tgrally" },
    { "Europe", RB_TGR_EUR_MD5, 0x72A80, 0xEB310, 0x8E0BC, "tgrally-eur", "com.strutb.tgrally-eur" },
    { "Japan", RB_TGR_JPN_MD5, 0x72530, 0x102B50, 0x8DAEC, "tgrally-jpn", "com.strutb.tgrally-jpn" },
};

const char *rb_region_name(int r) { return r >= 0 && r < RB_REGIONS ? k_tgr[r].name : "?"; }
#define IOS_APP RB_PRODUCT ".app"

const char *rb_game_name(int g) { return g == RB_BOSS_RALLY ? "Boss Rally" : g == RB_TOP_GEAR_RALLY ? "Top Gear Rally" : RB_PRODUCT; }

const char *rb_target_name(int t)
{
    return t == RB_MACOS ? "Mac" : t == RB_IOS ? "iPhone" : t == RB_LINUX ? "Linux" : t == RB_ANDROID ? "Android (ARM)"
           : t == RB_ANDROID_X86 ? "Android (x86-64)" : "Windows";
}

int rb_android_arg(const char *name, int other)
{
    return !strcmp(name, "android") || !strcmp(name, "android-arm64") ? RB_ANDROID
           : !strcmp(name, "android-x86_64") ? RB_ANDROID_X86 : other;
}

const char *rb_android_what(int target)
{
    return target == RB_ANDROID
        ? "An .apk for Android 8 or later on a 64-bit ARM processor, as nearly every phone and tablet has."
        : "An .apk for Android 8 or later on a 64-bit Intel or AMD processor, as some tablets, Chromebooks and Android on a PC have.";
}

void rb_android_ready(char *out, size_t n)
{
    char key[2048];
    rb_android_key_path(key, sizeof key);
    snprintf(out, n, "Copy it to your device and open it there; Android asks once whether that app may install others. Or, with a "
                     "cable and Android's platform tools: adb install -r, and the file.\n\n"
                     "It is signed with a key of your own, which the builder made and keeps at\n%s\n"
                     "Keep that file. Android puts a newer build over this one only when both have the same key; otherwise the "
                     "game has to be removed first, and its saves go with it.", key);
}

/* the game's name as the build has it: Top Gear Rally's with its cartridge but the USA's */
static const char *build_name(int g, int region)
{
    static char buf[64];
    if (g != RB_TOP_GEAR_RALLY || region <= RB_USA || region >= RB_REGIONS)
        return rb_game_name(g);
    snprintf(buf, sizeof buf, "%s (%s)", rb_game_name(g), k_tgr[region].name);
    return buf;
}

const char *rb_output_name(int g, int t, int region)
{
    static char buf[80];
    if (t == RB_IOS)
        return RB_PRODUCT ".ipa";
    if (rb_is_android(t))
        return t == RB_ANDROID ? RB_PRODUCT ".apk" : RB_PRODUCT " (x86-64).apk";
    if (t != RB_MACOS)
        return build_name(g, region);
    snprintf(buf, sizeof buf, "%s.app", build_name(g, region));
    return buf;
}

void rb_output_path(const rb_job *job, char *out, size_t n)
{
    rb_join(out, n, job->dest_dir, rb_output_name(job->game, job->target, job->region));
}

/* each game's executable in the payload */
static const char *game_payload(int g, int region)
{
    if (g == RB_TOP_GEAR_RALLY)
        return k_tgr[region >= 0 && region < RB_REGIONS ? region : RB_USA].payload;
    return g == RB_BOSS_RALLY ? "brally64" : "remastered";
}

/* ---- checks --------------------------------------------------------------------------- */
static int md5_file(const char *path, char hex[33], rb_progress cb, void *ctx, volatile int *cancel)
{
    /* each call its own buffer: the front ends check the BIN and the cue on two threads at once */
    enum { CHUNK = 1 << 20 };
    uint64_t total = rb_file_size(path), done = 0;
    FILE *f;
    uint8_t *buf;
    rb_md5 m;
    uint8_t d[16];
    size_t n;
    if (!(buf = malloc(CHUNK)))
        return 0;
    if (!(f = rb_fopen(path, "rb"))) {
        free(buf);
        return 0;
    }
    rb_md5_init(&m);
    while ((n = fread(buf, 1, CHUNK, f)) > 0) {
        if (cancel && *cancel) {
            fclose(f);
            free(buf);
            return 0;
        }
        rb_md5_update(&m, buf, n);
        done += n;
        if (cb)
            cb(ctx, total ? (double)done / (double)total : 1, NULL);
    }
    fclose(f);
    free(buf);
    rb_md5_final(&m, d);
    rb_md5_hex(d, hex);
    return 1;
}

int rb_check_bin(const char *path, rb_check *out, rb_progress cb, void *ctx, volatile int *cancel)
{
    memset(out, 0, sizeof *out);
    if (!md5_file(path, out->md5, cb, ctx, cancel)) {
        snprintf(out->note, sizeof out->note, "The file could not be read.");
        return 0;
    }
    out->ok = !strcmp(out->md5, RB_BR_BIN_MD5);
    if (!out->ok)
        snprintf(out->note, sizeof out->note, "This is not the retail Boss Rally disc image (a raw BIN of the whole CD).");
    return out->ok;
}

/* the retail disc's tracks: INDEX 01 of tracks 1..13 */
static const char *const RETAIL[] = { "00:00:00", "12:55:18", "16:22:22", "20:37:55", "24:08:09", "27:27:49",
                                      "32:25:28", "35:56:07", "39:53:05", "43:32:05", "47:12:07", "50:25:57", "55:15:52" };

int rb_check_cue(const char *path, rb_check *out)
{
    rb_cue c;
    int i, same;
    memset(out, 0, sizeof *out);
    if (!md5_file(path, out->md5, NULL, NULL, NULL)) {
        snprintf(out->note, sizeof out->note, "The file could not be read.");
        return 0;
    }
    if (!strcmp(out->md5, RB_BR_CUE_MD5))
        return out->ok = 1;
    /* another ripper's sheet: the same tracks at the same places will do */
    same = rb_cue_parse(path, &c, 0, NULL, 0) && c.ntracks == 13;
    for (i = 0; same && i < 13; i++) {
        int m, s, f;
        sscanf(RETAIL[i], "%d:%d:%d", &m, &s, &f);
        same = c.t[i].number == i + 1 && c.t[i].audio == (i > 0) && c.t[i].start == (uint32_t)((m * 60 + s) * 75 + f);
    }
    out->ok = same;
    snprintf(out->note, sizeof out->note, same ? "A different cue sheet, with the retail disc's track layout."
                                               : "This cue sheet does not describe the retail Boss Rally disc.");
    return out->ok;
}

/* the ROM in the cartridge's own (.z64) byte order */
static void rom_z64(uint8_t *r, size_t n, int *order)
{
    size_t i;
    *order = 0;
    if (n >= 4 && r[0] == 0x37 && r[1] == 0x80) {           /* .v64: bytes swapped in pairs */
        for (i = 0; i + 1 < n; i += 2) {
            uint8_t t = r[i];
            r[i] = r[i + 1];
            r[i + 1] = t;
        }
        *order = 1;
    } else if (n >= 4 && r[0] == 0x40 && r[1] == 0x12) {    /* .n64: words little-endian */
        for (i = 0; i + 3 < n; i += 4) {
            uint8_t a = r[i], b = r[i + 1];
            r[i] = r[i + 3];
            r[i + 1] = r[i + 2];
            r[i + 2] = b;
            r[i + 3] = a;
        }
        *order = 2;
    }
}

static uint8_t *load_rom(const char *path, size_t *n, char md5_as_is[33], int *order)
{
    uint8_t *r = rb_read_file(path, n), d[16];
    rb_md5 m;
    if (!r)
        return NULL;
    rb_md5_init(&m);
    rb_md5_update(&m, r, *n);
    rb_md5_final(&m, d);
    rb_md5_hex(d, md5_as_is);
    rom_z64(r, *n, order);
    return r;
}

/* the cartridge a ROM's header names (its country code, .z64 order), -1 none */
static int header_region(const uint8_t *r, size_t n)
{
    if (n < 0x40)
        return -1;
    switch (r[0x3E]) {
    case 'E': return RB_USA;
    case 'J': return RB_JAPAN;
    case 'P': case 'D': case 'F': case 'I': case 'S': case 'U': case 'X': case 'Y': return RB_EUROPE;
    }
    return -1;
}

int rb_check_rom(const char *path, rb_check *out, rb_progress cb, void *ctx, volatile int *cancel)
{
    size_t n;
    int order, i;
    uint8_t *r, d[16];
    char z[33];
    rb_md5 m;
    (void)cancel;
    memset(out, 0, sizeof *out);
    out->region = -1;
    if (cb)
        cb(ctx, 0, NULL);
    if (!(r = load_rom(path, &n, out->md5, &order))) {
        snprintf(out->note, sizeof out->note, "The file could not be read.");
        return 0;
    }
    rb_md5_init(&m);
    rb_md5_update(&m, r, n);
    rb_md5_final(&m, d);
    rb_md5_hex(d, z);
    if (cb)
        cb(ctx, 1, NULL);
    out->region = -1;
    for (i = 0; i < RB_REGIONS; i++)
        if (!strcmp(z, k_tgr[i].md5))
            out->region = i;
    out->ok = out->region >= 0;
    if (!out->ok)
        out->region = header_region(r, n);
    free(r);
    if (out->ok && order)
        snprintf(out->note, sizeof out->note, "Top Gear Rally (%s), a %s dump: in .z64 byte order its MD5 is %s.",
                 k_tgr[out->region].name, order == 1 ? ".v64" : ".n64", z);
    else if (out->ok)
        snprintf(out->note, sizeof out->note, "Top Gear Rally (%s).", k_tgr[out->region].name);
    else
        snprintf(out->note, sizeof out->note, "This is not Top Gear Rally (USA, Europe or Japan).");
    return out->ok;
}

/* ---- the output ------------------------------------------------------------------------- */
#ifdef __APPLE__
/* a tool, waited for: its exit status (-1 when it could not start); its
 * output to out (n bytes) when out is given */
static int run(char *const argv[], char *out, size_t n)
{
    pid_t pid;
    int st = 0, fd[2] = { -1, -1 };
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (out) {
        if (pipe(fd) != 0)
            return -1;
        posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
        posix_spawn_file_actions_addclose(&fa, fd[0]);
    }
    if (posix_spawn(&pid, argv[0], &fa, NULL, argv, environ) != 0) {
        posix_spawn_file_actions_destroy(&fa);
        if (out) {
            close(fd[0]);
            close(fd[1]);
        }
        return -1;
    }
    posix_spawn_file_actions_destroy(&fa);
    if (out) {
        size_t got = 0;
        ssize_t r;
        close(fd[1]);
        while (got + 1 < n && (r = read(fd[0], out + got, n - 1 - got)) > 0)
            got += (size_t)r;
        out[got] = 0;
        close(fd[0]);
    }
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int rb_ios_signing(char *desc, size_t n)
{
    char sh[2048], err[256], line[2048] = "";
    char *argv[] = { "/bin/sh", sh, "check", NULL };
    if (!rb_host_payload("ios-sign", sh, sizeof sh, err, sizeof err) || run(argv, line, sizeof line) != 0 || !line[0])
        return 0;
    if (strchr(line, '\t'))
        *strchr(line, '\t') = 0;                      /* the certificate's name */
    snprintf(desc, n, "%s", line);
    return 1;
}
#else
int rb_ios_signing(char *desc, size_t n)
{
    (void)desc, (void)n;
    return 0;
}
#endif

/* the marker sits in the app's Resources (Mac), the app inside the .ipa
 * (iPhone), the package's assets (Android), or the folder (Windows, Linux) */
static void marker_path(int target, const char *root, char *out, size_t n)
{
    char r[2048], a[2048];
    if (target == RB_MACOS) {
        rb_join(r, sizeof r, root, "Contents/Resources");
        rb_join(out, n, r, MARKER);
    } else if (target == RB_IOS) {
        rb_join(a, sizeof a, root, "Payload");
        rb_join(r, sizeof r, a, IOS_APP);
        rb_join(out, n, r, MARKER);
    } else {
        rb_join(out, n, root, MARKER);
    }
}

/* an .ipa is a zip: this builder's has its marker among the names */
static int ipa_ours(const char *path)
{
    static const char name[] = "Payload/" IOS_APP "/" MARKER;
    size_t n, i;
    char *d = rb_read_file(path, &n);
    int ours = 0;
    for (i = 0; d && !ours && i + sizeof name - 1 <= n; i++)
        ours = d[i] == 'P' && !memcmp(d + i, name, sizeof name - 1);
    free(d);
    return ours;
}

int rb_output_exists(const rb_job *job, int *ours)
{
    char out[2048], mk[2048];
    rb_output_path(job, out, sizeof out);
    if (ours) {
        if (job->target == RB_IOS) {
            *ours = ipa_ours(out);
        } else if (rb_is_android(job->target)) {
            *ours = rb_apk_has(out, "assets/" MARKER);
        } else {
            marker_path(job->target, out, mk, sizeof mk);
            *ours = rb_exists(mk);
        }
    }
    return rb_exists(out);
}

typedef struct ctx {
    const rb_job *job;
    rb_progress cb;
    void *cctx;
    volatile int *cancel;
    char *err;
    size_t errlen;
    char root[2048];           /* the staged build */
    char app[2048];            /* the app inside it (Mac, iPhone) */
    char res[2048];            /* where the data goes */
    char exe[2048];            /* the staged game (the iPhone's and Android's builds: none) */
    int  icon;                 /* Boss Rally: the disc's icon is in the build */
} ctx;

static void say(ctx *c, double f, const char *s)
{
    if (c->cb)
        c->cb(c->cctx, f, s);
}

/* the Mac app's Info.plist: each game its own name, identifier and icon */
static int mac_plist(ctx *c)
{
    const char *id = c->job->game == RB_BOSS_RALLY ? "com.strutb.bossrally64"
                     : c->job->game == RB_REMASTERED ? "com.strutb.tgrally-remastered"
                     : k_tgr[c->job->region >= 0 && c->job->region < RB_REGIONS ? c->job->region : RB_USA].id;
    const char *name = build_name(c->job->game, c->job->region);
    static const char *const min = "12.0";      /* every game and the builder: macOS 12 (builder/build.sh) */
    int g = c->job->game;
    const char *icon = g == RB_REMASTERED ? "AppIcon" : g == RB_BOSS_RALLY && c->icon ? "BossRally" : NULL;
    char path[2048], buf[4096], ic[256] = "", contents[2048];
    if (icon)
        snprintf(ic, sizeof ic, "    <key>CFBundleIconFile</key><string>%s</string>\n", icon);
    snprintf(buf, sizeof buf,
             "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
             "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
             "<plist version=\"1.0\">\n<dict>\n"
             "    <key>CFBundleName</key><string>%s</string>\n"
             "    <key>CFBundleDisplayName</key><string>%s</string>\n"
             "    <key>CFBundleIdentifier</key><string>%s</string>\n"
             "    <key>CFBundleExecutable</key><string>%s</string>\n"
             "%s"
             "    <key>CFBundlePackageType</key><string>APPL</string>\n"
             "    <key>CFBundleShortVersionString</key><string>%s</string>\n"
             "    <key>CFBundleVersion</key><string>%s</string>\n"
             "    <key>LSApplicationCategoryType</key><string>public.app-category.racing-games</string>\n"
             "    <key>LSMinimumSystemVersion</key><string>%s</string>\n"
             "    <key>NSHighResolutionCapable</key><true/>\n"
             "    <key>GCSupportsControllerUserInteraction</key><true/>\n"
             "</dict>\n</plist>\n",
             name, name, id, game_payload(g, c->job->region), ic, RB_VERSION, RB_VERSION, min);
    rb_join(contents, sizeof contents, c->root, "Contents");
    rb_join(path, sizeof path, contents, "Info.plist");
    if (!rb_write_file(path, buf, strlen(buf))) {
        rb_err(c->err, c->errlen, "cannot write the app's Info.plist");
        return 0;
    }
    rb_join(path, sizeof path, contents, "PkgInfo");
    return rb_write_file(path, "APPL????", 8);
}

/* a piece of the payload copied to `to` */
static int payload(ctx *c, const char *name, const char *to, int tree)
{
    char src[2048];
    if (!rb_host_payload(name, src, sizeof src, c->err, c->errlen))
        return 0;
#ifndef _WIN32
    if (tree ? !rb_copy_tree(src, to) : !rb_copy_file(src, to)) {
#else
    (void)tree;
    if (!rb_copy_file(src, to)) {
#endif
        rb_err(c->err, c->errlen, "cannot copy the builder's %s to %s", name, to);
        return 0;
    }
    return 1;
}

/* the staged layout, with the game and its icon in it */
static int stage(ctx *c)
{
    char tmpname[512], path[2048], dir[2048];
    int t = c->job->target, g = c->job->game;
    snprintf(tmpname, sizeof tmpname, ".%s.building", rb_output_name(g, t, c->job->region));
    rb_join(c->root, sizeof c->root, c->job->dest_dir, tmpname);
    if (rb_exists(c->root) && !rb_rmtree(c->root)) {        /* a build that stopped partway */
        rb_err(c->err, c->errlen, "cannot clear %s", c->root);
        return 0;
    }
    if (t == RB_MACOS) {
        snprintf(c->app, sizeof c->app, "%s", c->root);
        rb_join(c->res, sizeof c->res, c->root, "Contents/Resources");
        rb_join(dir, sizeof dir, c->root, "Contents/MacOS");
        if (!rb_mkdirs(dir) || !rb_mkdirs(c->res))
            goto nodir;
        rb_join(path, sizeof path, dir, game_payload(g, c->job->region));
        if (!payload(c, game_payload(g, c->job->region), path, 0))
            return 0;
        rb_set_exec(path);
        snprintf(c->exe, sizeof c->exe, "%s", path);
        if (g != RB_REMASTERED)
            return 1;
        rb_join(path, sizeof path, c->res, "AppIcon.icns");
        return payload(c, "icon", path, 0);
    }
    if (t == RB_IOS) {
        rb_join(dir, sizeof dir, c->root, "Payload");
        rb_join(c->app, sizeof c->app, dir, IOS_APP);
        snprintf(c->res, sizeof c->res, "%s", c->app);
        if (!rb_mkdirs(dir))
            goto nodir;
        return payload(c, "ios-app", c->app, 1);
    }
    snprintf(c->app, sizeof c->app, "%s", c->root);
    snprintf(c->res, sizeof c->res, "%s", c->root);
    if (!rb_mkdirs(c->root))
        goto nodir;
    if (rb_is_android(t))               /* (what is staged is what goes into the package: finish) */
        return 1;
    {
        char exe[512];
        snprintf(exe, sizeof exe, "%s%s", build_name(g, c->job->region), t == RB_LINUX ? "" : ".exe");
        rb_join(path, sizeof path, c->root, exe);
    }
    if (!payload(c, game_payload(g, c->job->region), path, 0))
        return 0;
    rb_set_exec(path);
    snprintf(c->exe, sizeof c->exe, "%s", path);
    if (g != RB_REMASTERED)
        return 1;
    /* the window's icon (host/windows, host/linux: host_resource_dir, beside the game) */
    rb_join(path, sizeof path, c->root, t == RB_LINUX ? "icon.png" : "icon.ico");
    return payload(c, "icon", path, 0);
nodir:
    rb_err(c->err, c->errlen, "cannot make folders in %s (is it writable?)", c->job->dest_dir);
    return 0;
}

/* a desktop entry's string value: a backslash doubled, a line break as \n */
static void de_string(char *out, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 3 < n; s++) {
        if (*s == '\\' || *s == '\n') {
            out[k++] = '\\';
            out[k++] = *s == '\n' ? 'n' : '\\';
        } else {
            out[k++] = *s;
        }
    }
    out[k] = 0;
}

/* one quoted argument of Exec: inside the quotes " ` $ \ each after a backslash, % as %%;
 * then the value's own string escaping (de_string) over the whole */
static void de_exec_arg(char *out, size_t n, const char *s)
{
    char q[4096];
    size_t k = 0;
    q[k++] = '"';
    for (; *s && k + 4 < sizeof q; s++) {
        if (*s == '"' || *s == '`' || *s == '$' || *s == '\\')
            q[k++] = '\\';
        else if (*s == '%')
            q[k++] = '%';
        q[k++] = *s;
    }
    q[k++] = '"';
    q[k] = 0;
    de_string(out, n, q);
}

/* Linux: a launcher for the desktop's menus (the freedesktop.org desktop entry), the game
 * and its icon named by where the build will be; its window's class is the one the game
 * gives its window (host/linux: the name of its save folder, lower case, dashed) */
static int linux_desktop(ctx *c)
{
    const char *name = build_name(c->job->game, c->job->region);
    const char *cls = c->job->game == RB_BOSS_RALLY ? "boss-rally-64"
                      : c->job->game == RB_REMASTERED ? "top-gear-rally-remastered" : "top-gear-rally";
    const char *what = c->job->game == RB_BOSS_RALLY ? "The 1999 PC rally game"
                       : c->job->game == RB_REMASTERED ? "Top Gear Rally's menus with Boss Rally's engine running the races"
                       : "The 1997 Nintendo 64 rally game";
    char out[2048], file[600], path[2048], game[2600], exec[8192], dir[4200], icon[4300] = "", buf[20000];
    int has_icon = c->job->game == RB_REMASTERED || (c->job->game == RB_BOSS_RALLY && c->icon);
    rb_output_path(c->job, out, sizeof out);
    rb_join(game, sizeof game, out, name);
    de_exec_arg(exec, sizeof exec, game);
    de_string(dir, sizeof dir, out);
    if (has_icon) {
        char p[2100], e[4200];
        rb_join(p, sizeof p, out, "icon.png");
        de_string(e, sizeof e, p);
        snprintf(icon, sizeof icon, "Icon=%s\n", e);
    }
    snprintf(buf, sizeof buf,
             "[Desktop Entry]\n"
             "Type=Application\n"
             "Name=%s\n"
             "Comment=%s\n"
             "Exec=%s\n"
             "Path=%s\n"
             "%s"
             "Terminal=false\n"
             "Categories=Game;\n"
             "StartupWMClass=%s\n",
             name, what, exec, dir, icon, cls);
    snprintf(file, sizeof file, "%s.desktop", name);
    rb_join(path, sizeof path, c->root, file);
    if (!rb_write_file(path, buf, strlen(buf))) {
        rb_err(c->err, c->errlen, "cannot write the launcher %s", path);
        return 0;
    }
    rb_set_exec(path);                 /* (a desktop that asks it to be trusted: it is the player's own) */
    return 1;
}

/* ---- Android: the staged files, as the package names them ---- */
typedef struct assets { rb_asset *a; int n, cap, bad; } assets;

static void add_asset(void *v, const char *path, const char *rel)
{
    assets *l = v;
    char *name = malloc(strlen(rel) + 8), *p = malloc(strlen(path) + 1), *s;
    if (l->n == l->cap) {
        int cap = l->cap ? 2 * l->cap : 256;
        rb_asset *a = realloc(l->a, sizeof *a * (size_t)cap);
        if (a) {
            l->a = a;
            l->cap = cap;
        }
    }
    if (!name || !p || l->n == l->cap) {
        free(name);
        free(p);
        l->bad = 1;
        return;
    }
    sprintf(name, "assets/%s", rel);
    for (s = name; *s; s++)
        if (*s == '\\')
            *s = '/';
    strcpy(p, path);
    l->a[l->n].name = name;
    l->a[l->n++].path = p;
}

static int android(ctx *c, const char *staged)
{
    char from[2048];
    assets l = { 0 };
    int ok = 0;
    if (!rb_host_payload(c->job->target == RB_ANDROID ? "android-arm64" : "android-x86_64", from, sizeof from, c->err, c->errlen))
        return 0;
    say(c, 0.95, "Packing and signing the .apk");
    if (!rb_walk(c->root, add_asset, &l) || l.bad)
        rb_err(c->err, c->errlen, "cannot read %s", c->root);
    else
        ok = rb_apk_make(from, l.a, l.n, staged, c->cb, c->cctx, 0.95, 0.99, c->cancel, c->err, c->errlen);
    while (l.n--) {
        free((char *)l.a[l.n].name);
        free((char *)l.a[l.n].path);
    }
    free(l.a);
    return ok;
}

/* sealed and moved into place */
static int finish(ctx *c)
{
    char out[2048], mk[2048], staged[2048];
    int ours = 0, t = c->job->target;
    if (t == RB_MACOS && !mac_plist(c))
        return 0;
    if (t == RB_LINUX && !linux_desktop(c))
        return 0;
    marker_path(t, c->root, mk, sizeof mk);
    if (!rb_write_file(mk, RB_VERSION "\n", strlen(RB_VERSION "\n"))) {
        rb_err(c->err, c->errlen, "cannot write in %s", c->root);
        return 0;
    }
    snprintf(staged, sizeof staged, "%s", c->root);
    if (rb_is_android(t)) {
        snprintf(staged, sizeof staged, "%s.apk", c->root);
        if (!android(c, staged))
            return 0;
        rb_rmtree(c->root);
        snprintf(c->root, sizeof c->root, "%s", staged);       /* what is left to clear on failure */
    }
#ifdef __APPLE__
    if (t == RB_MACOS) {       /* sign the bundle as a whole (ad hoc), so its parts are sealed together */
        char *argv[] = { "/usr/bin/codesign", "--force", "--sign", "-", c->root, NULL };
        say(c, 0.97, "Signing the app");
        run(argv, NULL, 0);
    } else if (t == RB_IOS) {
        char sh[2048], payload_dir[2048], dummy[16];
        char *sign[] = { "/bin/sh", sh, "sign", c->app, NULL };
        char *zip[] = { "/usr/bin/ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", payload_dir, staged, NULL };
        if (rb_ios_signing(dummy, sizeof dummy)) {
            say(c, 0.95, "Signing the app with your Xcode signing");
            if (!rb_host_payload("ios-sign", sh, sizeof sh, c->err, c->errlen) || run(sign, NULL, 0) != 0) {
                rb_err(c->err, c->errlen, "signing the iPhone app failed (codesign); check your certificate in Xcode");
                return 0;
            }
        }
        say(c, 0.97, "Packing the .ipa");
        rb_join(payload_dir, sizeof payload_dir, c->root, "Payload");
        snprintf(staged, sizeof staged, "%s.zip", c->root);
        if (run(zip, NULL, 0) != 0) {
            rb_err(c->err, c->errlen, "cannot pack the .ipa");
            return 0;
        }
        rb_rmtree(c->root);
        snprintf(c->root, sizeof c->root, "%s", staged);       /* what is left to clear on failure */
    }
#endif
    rb_output_path(c->job, out, sizeof out);
    if (rb_output_exists(c->job, &ours)) {
        if (!ours) {
            rb_err(c->err, c->errlen, "%s already exists and was not made by this builder; move it away or pick another folder", out);
            return 0;
        }
        if (!rb_rmtree(out)) {
            rb_err(c->err, c->errlen, "cannot replace the earlier build at %s", out);
            return 0;
        }
    }
    if (!rb_rename(staged, out)) {
        rb_err(c->err, c->errlen, "cannot move the build into place at %s", out);
        return 0;
    }
    return 1;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = (uint8_t)v; }

/* a ROM, read, in .z64 order and checked to be cartridge `want` (-1: any); its region in *got */
static uint8_t *tgr_rom(ctx *c, const char *path, int want, int *got)
{
    char md5[33], z[33];
    size_t n;
    int order, i;
    uint8_t *r, d[16];
    rb_md5 m;
    if (!(r = load_rom(path, &n, md5, &order))) {
        rb_err(c->err, c->errlen, "cannot read the ROM %s", path);
        return NULL;
    }
    rb_md5_init(&m);
    rb_md5_update(&m, r, n);
    rb_md5_final(&m, d);
    rb_md5_hex(d, z);
    *got = -1;
    for (i = 0; i < RB_REGIONS; i++)
        if (!strcmp(z, k_tgr[i].md5))
            *got = i;
    if (c->job->unchecked) {             /* the player's choice: read it as the cartridge wanted */
        if (n != TGR_ROM_SIZE) {
            free(r);
            rb_err(c->err, c->errlen, "%s is %lu bytes; a Top Gear Rally ROM is %u (8 MB)", path, (unsigned long)n, TGR_ROM_SIZE);
            return NULL;
        }
        if (want >= 0)
            *got = want;
        else if (*got < 0 && (*got = header_region(r, n)) < 0)
            *got = RB_USA;
        return r;
    }
    if (n != TGR_ROM_SIZE || *got < 0 || (want >= 0 && *got != want)) {
        free(r);
        rb_err(c->err, c->errlen, "%s is not Top Gear Rally (%s)", path, want >= 0 ? k_tgr[want].name : "USA, Europe or Japan");
        return NULL;
    }
    return r;
}

/* a packed record's length: its header (compressed length, unpacked size) and its bytes */
static uint32_t record_len(const uint8_t *rom, uint32_t off) { return 8 + be32(rom + off); }

/* Remastered: what one Top Gear Rally library takes from the other cartridge (`other`, its
 * region ro), placed at ROM 0x800000 after the library's own data, as
 * ports/remastered/tools/regionextras.py makes it: the other's front-end tune (a packed
 * record), then at 0x40000 its cars the two paint differently (kinds 0 to 10: all but the
 * CUPRA, Japan's three replacements among them): a count, each
 * one's kind, its 0x60-byte record (its name's address 0, its model's ROM offset moved to its
 * copy here) and its name (16 bytes), then the model files, each 16-aligned; and for
 * the USA library (the other Japan's), at 0x80000, Japan's title picture for the start
 * screen's logos: "LOGO", its width and height (16 bits), the picture's and its palette's
 * offsets (from 0x800000, 32 bits), then the two packed records */
static uint8_t *logo_block(const uint8_t *jp, uint8_t *b, size_t *len)
{
    const uint8_t *im = jp + JPN_TITLE_IMAGE;
    uint32_t start = be32(im), pl, ll, poff = TGR_EXTRAS_LOGO + 16, loff;
    uint8_t *nb, *h;
    if (*len > TGR_EXTRAS_LOGO || im[0x10] != 2 || im[0x11] != 1 || start > TGR_ROM_SIZE - 8 ||
        (pl = record_len(jp, start)) < 8 || (uint64_t)start + pl > TGR_ROM_SIZE ||
        (ll = record_len(jp, JPN_TITLE_PALETTE)) < 8 || (uint64_t)JPN_TITLE_PALETTE + ll > TGR_ROM_SIZE)
        return free(b), NULL;
    loff = poff + ((pl + 15) & ~15u);
    if (!(nb = realloc(b, loff + ll)))
        return free(b), NULL;
    memset(nb + *len, 0, loff + ll - *len);
    h = nb + TGR_EXTRAS_LOGO;
    memcpy(h, "LOGO", 4);
    h[4] = im[0x0C];                    /* width, height: big-endian as the record has them */
    h[5] = im[0x0D];
    h[6] = im[0x0E];
    h[7] = im[0x0F];
    put_be32(h + 8, poff);
    put_be32(h + 12, loff);
    memcpy(nb + poff, jp + start, pl);
    memcpy(nb + loff, jp + JPN_TITLE_PALETTE, ll);
    *len = loff + ll;
    return nb;
}

static uint8_t *extras(const uint8_t *other, int ro, size_t *len)
{
    enum { NK = 11 };                   /* kinds 0..10 */
    const uint32_t head = 4 + NK * (4 + 0x60 + 16), first = TGR_EXTRAS_CARS + head;
    uint32_t tune = k_tgr[ro].tune, tl = record_len(other, tune), files = 0, k;
    size_t cap = first + NK * 0x5000;
    uint8_t *b = calloc(1, cap), *h;
    if (!b || tl < 8 || tl > TGR_EXTRAS_CARS || (uint64_t)tune + tl > TGR_ROM_SIZE)
        return free(b), NULL;
    memcpy(b, other + tune, tl);
    h = b + TGR_EXTRAS_CARS;
    put_be32(h, NK);
    for (k = 0; k < NK; k++) {
        uint8_t *e = h + 4 + k * (4 + 0x60 + 16);
        const uint8_t *rec = other + k_tgr[ro].cars + k * 0x60;
        uint32_t name = be32(rec) - 0x80200000u + 0x1000u, model = be32(rec + 0x14), ml, i;
        /* (a dump that is not the cartridge, built anyway: its addresses may point anywhere) */
        if (name > TGR_ROM_SIZE - 16 || model > TGR_ROM_SIZE - 8 || (ml = record_len(other, model)) < 8 ||
            (uint64_t)model + ml > TGR_ROM_SIZE)
            return free(b), NULL;
        if (first + files + ml + 16 > cap) {
            uint8_t *nb = realloc(b, cap = first + files + ml + 16);
            if (!nb)
                return free(b), NULL;
            b = nb;
            h = b + TGR_EXTRAS_CARS;
            e = h + 4 + k * (4 + 0x60 + 16);
        }
        put_be32(e, k);
        memcpy(e + 4, rec, 0x60);
        put_be32(e + 4, 0);
        put_be32(e + 4 + 0x14, TGR_ROM_SIZE + first + files);
        for (i = 0; i < 15 && other[name + i]; i++)
            e[4 + 0x60 + i] = other[name + i];
        memcpy(b + first + files, other + model, ml);
        files += ml;
        files = (files + 15) & ~15u;
    }
    *len = first + files;
    if (ro == RB_JAPAN)                 /* (the USA library's extras) */
        return logo_block(other, b, len);
    return b;
}

/* a library's cartridge data, as the game reads it to convert it: its cartridge's data from where
 * its code ends, then (Remastered) what it takes from the other cartridge.  A temporary file
 * in the work folder; the game's own tgrdata.bin is made from it and it is deleted. */
static int write_data(ctx *c, const char *work, const char *name, const uint8_t *rom, int region, const uint8_t *other, int ro)
{
    char path[2048];
    uint32_t d = k_tgr[region].data;
    size_t xl = 0;
    uint8_t *x = other ? extras(other, ro, &xl) : NULL, *all;
    int ok;
    if (other && !x) {
        rb_err(c->err, c->errlen, "cannot take the other cartridge's tune and cars");
        return 0;
    }
    if (!(all = malloc(TGR_ROM_SIZE - d + xl))) {
        free(x);
        rb_err(c->err, c->errlen, "out of memory");
        return 0;
    }
    memcpy(all, rom + d, TGR_ROM_SIZE - d);
    if (x)
        memcpy(all + TGR_ROM_SIZE - d, x, xl);
    rb_join(path, sizeof path, work, name);
    ok = rb_write_file(path, all, TGR_ROM_SIZE - d + xl);
    free(all);
    free(x);
    if (!ok)
        rb_err(c->err, c->errlen, "cannot write %s", path);
    return ok;
}

/* the staged game run with --convert in the work folder (the names it is given are plain, so
 * that no path is passed through the system's narrow strings): it reads the cartridge data
 * written there (TGR_ROMDATA, TGRP_ROMDATA) and writes tgrdata.bin (and tgrdata-jpn.bin) beside it */
static int convert_data(ctx *c, const char *work, int two)
{
    char exe[2048], out[4096];
    const char *argv[] = { "convert", "--convert", ".", NULL };
    const char *env[] = { "TGR_ROMDATA=romdata.tmp", "TGRP_ROMDATA=romdata-jpn.tmp", NULL };
    int st;
    if (c->job->target == RB_IOS || rb_is_android(c->job->target)) {
        /* the phone's app cannot run here: this system's Remastered does, the same layouts */
#ifdef _WIN32
        rb_join(exe, sizeof exe, work, "remastered.exe");
#else
        rb_join(exe, sizeof exe, work, "remastered");
#endif
        if (!payload(c, "remastered", exe, 0))
            return 0;
        rb_set_exec(exe);
    } else {
        snprintf(exe, sizeof exe, "%s", c->exe);
    }
    (void)two;
    st = rb_run(exe, argv, work, env, out, sizeof out);
    if (st != 0) {
        char *l = out;
        size_t k = strlen(out);
        if (k > 600)
            l = out + k - 600;
        rb_err(c->err, c->errlen, "converting the game's data failed (%d)%s%s", st, out[0] ? ": " : "", l);
        return 0;
    }
    return 1;
}

/* the converted file moved from the work folder into the build */
static int place_data(ctx *c, const char *work, const char *name)
{
    char from[2048], to[2048];
    rb_join(from, sizeof from, work, name);
    rb_join(to, sizeof to, c->res, name);
    if (!rb_exists(from)) {
        rb_err(c->err, c->errlen, "the conversion made no %s", name);
        return 0;
    }
    if (!rb_rename(from, to)) {
        rb_err(c->err, c->errlen, "cannot write %s", to);
        return 0;
    }
    return 1;
}

/* Top Gear Rally's data, from the ROM (Remastered: from the USA's and Japan's), converted */
static int rom_data(ctx *c, double lo, double hi)
{
    uint8_t *usa, *jpn = NULL;
    char work[2048];
    int got, ok, two = c->job->game == RB_REMASTERED;
    say(c, lo, "Reading the ROM");
    if (!(usa = tgr_rom(c, c->job->rom, two ? RB_USA : c->job->region, &got)))
        return 0;
    if (two && !(jpn = tgr_rom(c, c->job->rom_jpn, RB_JAPAN, &got))) {
        free(usa);
        return 0;
    }
    rb_join(work, sizeof work, c->root, ".convert");
    if (!rb_mkdirs(work)) {
        free(usa);
        free(jpn);
        rb_err(c->err, c->errlen, "cannot make %s", work);
        return 0;
    }
    say(c, lo + (hi - lo) * 0.2, "Writing Top Gear Rally's data");
    if (!two)
        ok = write_data(c, work, "romdata.tmp", usa, got, NULL, 0);
    else
        ok = write_data(c, work, "romdata.tmp", usa, RB_USA, jpn, RB_JAPAN) &&
             write_data(c, work, "romdata-jpn.tmp", jpn, RB_JAPAN, usa, RB_USA);
    free(usa);
    free(jpn);
    if (ok) {
        say(c, lo + (hi - lo) * 0.4, "Converting Top Gear Rally's data for the game");
        ok = convert_data(c, work, two) && place_data(c, work, "tgrdata.bin") && (!two || place_data(c, work, "tgrdata-jpn.bin"));
    }
    rb_rmtree(work);                    /* the cartridge's data, temporary, and what the conversion left */
    return ok;
}

/* Boss Rally's data, from the disc: the data track's files, the audio tracks as FLAC (the
 * soundtrack: Boss Rally's music, and the PC's music of the Remaster Options), and its icon */
static int disc_data(ctx *c, double lo, double hi)
{
    char disc[2048], music[2048], path[2048], hex[33];
    rb_cue cue;
    FILE *bin;
    uint64_t audio = 0, done = 0;
    double mid = lo + 0.12 * (hi - lo);
    int i;
    if (!rb_cue_parse(c->job->cue, &cue, rb_file_size(c->job->bin), c->err, c->errlen))
        return 0;
    rb_join(disc, sizeof disc, c->res, "disc");
    if (!rb_extract_data_track(c->job->bin, disc, c->cb, c->cctx, lo, mid, c->cancel, c->err, c->errlen))
        return 0;
    rb_join(path, sizeof path, disc, "BRGlide.dll");
    if (!md5_file(path, hex, NULL, NULL, NULL)) {
        rb_err(c->err, c->errlen, "the disc has no BRGlide.dll");
        return 0;
    }
    if (strcmp(hex, BRGLIDE_MD5) && !c->job->unchecked) {
        rb_err(c->err, c->errlen, "the disc's BRGlide.dll is not the retail one");
        return 0;
    }
    /* the soundtrack */
    rb_join(path, sizeof path, c->res, "music");
    rb_join(music, sizeof music, path, "cd");
    if (!rb_mkdirs(music) || !(bin = rb_fopen(c->job->bin, "rb"))) {
        rb_err(c->err, c->errlen, "cannot make %s", music);
        return 0;
    }
    for (i = 0; i < cue.ntracks; i++)
        audio += cue.t[i].audio ? cue.t[i].count : 0;
    for (i = 0; i < cue.ntracks; i++) {
        char name[32], status[64];
        double a = mid + (hi - mid) * (double)done / (double)(audio ? audio : 1);
        double b = mid + (hi - mid) * (double)(done + cue.t[i].count) / (double)(audio ? audio : 1);
        if (!cue.t[i].audio)
            continue;
        snprintf(name, sizeof name, "track%02d.flac", cue.t[i].number);
        snprintf(status, sizeof status, "Encoding the soundtrack: track %d", cue.t[i].number);
        say(c, a, status);
        rb_join(path, sizeof path, music, name);
        if (!rb_seek(bin, (uint64_t)cue.t[i].start * 2352) ||
            !rb_flac_encode(bin, (uint64_t)cue.t[i].count * 588, path, c->cb, c->cctx, a, b, c->cancel, c->err, c->errlen)) {
            fclose(bin);
            return 0;
        }
        done += cue.t[i].count;
    }
    fclose(bin);
    /* the disc's icon: Boss Rally's app (Mac) or window (Windows, from icon.ico beside the game;
     * Linux, icon.png); Remastered has its own */
    rb_join(path, sizeof path, disc, "Boss.ico");
    if (c->job->game == RB_BOSS_RALLY && rb_file_size(path)) {
        char icon[2048];
        if (c->job->target == RB_MACOS) {
            rb_join(icon, sizeof icon, c->res, "BossRally.icns");
            if (!rb_ico_to_icns(path, icon, c->err, c->errlen))
                return 0;
        } else if (c->job->target == RB_LINUX) {
            rb_join(icon, sizeof icon, c->root, "icon.png");
            if (!rb_ico_to_png(path, icon, 256, c->err, c->errlen))
                return 0;
        } else {
            rb_join(icon, sizeof icon, c->root, "icon.ico");
            if (!rb_copy_file(path, icon)) {
                rb_err(c->err, c->errlen, "cannot write %s", icon);
                return 0;
            }
        }
        c->icon = 1;
    }
    if (rb_exists(path))
        remove(path);
    return 1;
}

/* the game's data, from the dumps */
static int data(ctx *c)
{
    int g = c->job->game;
    if (rb_needs_rom(g) && !rom_data(c, 0.02, g == RB_TOP_GEAR_RALLY ? 0.9 : 0.06))
        return 0;
    return !rb_needs_disc(g) || disc_data(c, g == RB_REMASTERED ? 0.06 : 0.02, 0.94);
}

int rb_build(const rb_job *job, rb_progress cb, void *cctx, volatile int *cancel, char *err, size_t errlen)
{
    ctx c;
    rb_job j = *job;
    int ok;
    memset(&c, 0, sizeof c);
    if (j.game == RB_TOP_GEAR_RALLY) {   /* the build is the ROM's cartridge's, whatever the front end said */
        rb_check ck;
        rb_check_rom(j.rom, &ck, NULL, NULL, NULL);
        if (!ck.ok && !j.unchecked) {
            rb_err(err, errlen, "%s", ck.note[0] ? ck.note : "the ROM is not Top Gear Rally");
            return 0;
        }
        j.region = ck.region >= 0 ? ck.region : RB_USA;   /* (built anyway: its header's, else the USA's) */
    }
    job = &j;
    c.job = job;
    c.cb = cb;
    c.cctx = cctx;
    c.cancel = cancel;
    c.err = err;
    c.errlen = errlen;
    if (err && errlen)
        err[0] = 0;
    if (!rb_is_dir(job->dest_dir) && !rb_mkdirs(job->dest_dir)) {
        rb_err(err, errlen, "cannot make the folder %s", job->dest_dir);
        return 0;
    }
    say(&c, 0, "Preparing");
    ok = stage(&c) && data(&c) && finish(&c);
    if (!ok) {
        if (c.root[0])
            rb_rmtree(c.root);                         /* leave nothing half-made behind */
        if (err && errlen && !err[0])
            rb_err(err, errlen, "the build failed");
    } else {
        say(&c, 1.0, "Done");
    }
    return ok;
}
