/* setup.c: a game's data folder, made from the player's dumps (rb.h).
 *
 * It is made in a folder beside its place (data.new) and renamed when whole, so that a setup that
 * stops partway, or an app closed in the middle of one, leaves either the old data or none. */
#include <stdlib.h>
#include <string.h>
#include "rb_int.h"

#define SETUP_TXT "setup.txt"
#define TGR_ROM_SIZE 0x800000u
#define TGR_EXTRAS_CARS 0x40000u                          /* the extras: the tune, then the cars (regionextras.py) */
#define TGR_EXTRAS_LOGO 0x80000u                          /* then (the USA library's) Japan's title picture */
#define JPN_TITLE_IMAGE 0x732A0u                          /* Japan's BrRomImage of it (VA 0x802722A0), in its ROM */
#define JPN_TITLE_PALETTE 0x1F5EA0u                       /* its palette's packed record */

/* Top Gear Rally's cartridges: each one's MD5 (.z64 order), where its data begins (the port
 * reads from there to the end), where its front-end tune's packed record is, and its car
 * models table (0x60 bytes a car); its game's executable */
static const struct {
    const char *name, *md5;
    uint32_t data, tune, cars;
    const char *exe;
} k_tgr[RB_REGIONS] = {
    { "USA", RB_TGR_ROM_MD5, 0x70AB0, 0xEBC00, 0x8BE0C, "tgrally" },
    { "Europe", RB_TGR_EUR_MD5, 0x72A80, 0xEB310, 0x8E0BC, "tgrally-eur" },
    { "Japan", RB_TGR_JPN_MD5, 0x72530, 0x102B50, 0x8DAEC, "tgrally-jpn" },
};

const char *rb_region_name(int r) { return r >= 0 && r < RB_REGIONS ? k_tgr[r].name : "?"; }
const char *rb_game_name(int g) { return g == RB_BOSS_RALLY ? "Boss Rally" : g == RB_TOP_GEAR_RALLY ? "Top Gear Rally" : "Top Gear Rally Remastered"; }

const char *rb_game_exe(int g, int region)
{
    if (g == RB_TOP_GEAR_RALLY)
        return k_tgr[region >= 0 && region < RB_REGIONS ? region : RB_USA].exe;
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

void rb_check_want(rb_check *c, int want)
{
    if (!c->ok || want < 0 || c->region == want)
        return;
    snprintf(c->note, sizeof c->note, "This is Top Gear Rally (%s); this one is Top Gear Rally (%s).", rb_region_name(c->region),
             rb_region_name(want));
    c->ok = 0;
}

/* ---- the folder ------------------------------------------------------------------------- */
typedef struct ctx {
    const rb_job *job;
    rb_progress cb;
    void *cctx;
    volatile int *cancel;
    char *err;
    size_t errlen;
    char root[2048];           /* the folder as it is made */
    int  region;               /* Top Gear Rally: the cartridge */
} ctx;

static void say(ctx *c, double f, const char *s)
{
    if (c->cb)
        c->cb(c->cctx, f, s);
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
 * its code ends, then (Remastered) what it takes from the other cartridge.  It stays in
 * the folder: a later build of the game converts it again (rb_update). */
static int write_data(ctx *c, const char *name, const uint8_t *rom, int region, const uint8_t *other, int ro)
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
    rb_join(path, sizeof path, c->root, name);
    ok = rb_write_file(path, all, TGR_ROM_SIZE - d + xl);
    free(all);
    free(x);
    if (!ok)
        rb_err(c->err, c->errlen, "cannot write %s", path);
    return ok;
}

static int has(const char *dir, const char *name)
{
    char path[2048];
    rb_join(path, sizeof path, dir, name);
    return rb_file_size(path) > 0;
}

/* Boss Rally's data, from the disc: the data track's files, the audio tracks as FLAC (the
 * soundtrack: Boss Rally's music, and the PC's music of the Remaster Options), and its icon */
static int disc_data(ctx *c, double lo, double hi)
{
    char disc[2048], music[2048], path[2048];
    rb_cue cue;
    FILE *bin;
    uint64_t audio = 0, done = 0;
    double mid = lo + 0.12 * (hi - lo);
    int i;
    if (!rb_cue_parse(c->job->cue, &cue, rb_file_size(c->job->bin), c->err, c->errlen))
        return 0;
    rb_join(disc, sizeof disc, c->root, "disc");
    if (!rb_extract_data_track(c->job->bin, disc, c->cb, c->cctx, lo, mid, c->cancel, c->err, c->errlen))
        return 0;
    if (!has(disc, "BRGlide.dat") || !has(disc, "BRString.dat")) {
        rb_err(c->err, c->errlen, "the disc has no BRGlide.dll or no BRString.dll");
        return 0;
    }
    /* the soundtrack */
    rb_join(path, sizeof path, c->root, "music");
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
    /* Boss Rally's icon is the disc's: the window's on Windows and Linux, the Dock's on the Mac */
    rb_join(path, sizeof path, disc, "Boss.ico");
    if (rb_file_size(path)) {
        if (c->job->game == RB_BOSS_RALLY) {
            char icon[2048], none[256];
            rb_join(icon, sizeof icon, c->root, "icon.ico");
            rb_copy_file(path, icon);
            rb_join(icon, sizeof icon, c->root, "icon.png");
            rb_ico_to_png(path, icon, 256, none, sizeof none);
            rb_join(icon, sizeof icon, c->root, "icon.icns");
            rb_ico_to_icns(path, icon, none, sizeof none);
        }
        remove(path);
    }
    return 1;
}

/* ---- the conversion ----------------------------------------------------------------------- */
int rb_convert_with(const char *exe, const char *data_dir, const char *work, char *err, size_t errlen)
{
    /* run in the work folder, the names it is given plain, so that no path goes through the system's narrow
     * strings: the work folder is in the data folder */
    char out[4096];
    const char *argv[] = { "convert", "--convert", ".", NULL };
    const char *env[] = { "TGR_ROMDATA=../romdata.bin", "TGRP_ROMDATA=../romdata-jpn.bin", NULL };
    int st = rb_run(exe, argv, work, env, out, sizeof out);
    (void)data_dir;
    if (st != 0) {
        size_t k = strlen(out);
        rb_err(err, errlen, "converting the game's data failed (%d)%s%s", st, out[0] ? ": " : "", k > 600 ? out + k - 600 : out);
        return 0;
    }
    return 1;
}

/* dir's romdata.bin converted into its tgrdata.bin (Remastered: both cartridges') */
static int convert(int game, int region, const char *dir, char *err, size_t errlen)
{
    static const char *const names[] = { "tgrdata.bin", "tgrdata-jpn.bin" };
    char work[2048], from[2048], to[2048];
    int i, n = game == RB_REMASTERED ? 2 : 1, ok;
    rb_join(work, sizeof work, dir, "convert.tmp");
    rb_rmtree(work);
    if (!rb_mkdirs(work)) {
        rb_err(err, errlen, "cannot make %s", work);
        return 0;
    }
    ok = rb_host_convert(game, region, dir, work, err, errlen);
    for (i = 0; ok && i < n; i++) {
        rb_join(from, sizeof from, work, names[i]);
        if (!rb_file_size(from)) {
            rb_err(err, errlen, "the conversion made no %s", names[i]);
            ok = 0;
        }
    }
    for (i = 0; ok && i < n; i++) {
        rb_join(from, sizeof from, work, names[i]);
        rb_join(to, sizeof to, dir, names[i]);
        remove(to);                         /* (rename() does not replace on Windows) */
        if (!rb_rename(from, to)) {
            rb_err(err, errlen, "cannot write %s", to);
            ok = 0;
        }
    }
    rb_rmtree(work);
    return ok;
}

/* the cartridge's data: from the ROM (Remastered: from the USA's and Japan's), and converted */
static int rom_data(ctx *c, double lo, double hi)
{
    uint8_t *usa, *jpn = NULL;
    int got, ok, two = c->job->game == RB_REMASTERED;
    say(c, lo, "Reading the ROM");
    if (!(usa = tgr_rom(c, c->job->rom, two ? RB_USA : -1, &c->region)))
        return 0;
    if (two && !(jpn = tgr_rom(c, c->job->rom_jpn, RB_JAPAN, &got))) {
        free(usa);
        return 0;
    }
    say(c, lo + (hi - lo) * 0.2, "Writing Top Gear Rally's data");
    if (!two)
        ok = write_data(c, "romdata.bin", usa, c->region, NULL, 0);
    else
        ok = write_data(c, "romdata.bin", usa, RB_USA, jpn, RB_JAPAN) && write_data(c, "romdata-jpn.bin", jpn, RB_JAPAN, usa, RB_USA);
    free(usa);
    free(jpn);
    if (ok && c->cancel && *c->cancel)
        ok = 0;
    if (ok) {
        say(c, lo + (hi - lo) * 0.4, "Converting Top Gear Rally's data for this computer or device");
        ok = convert(c->job->game, c->region, c->root, c->err, c->errlen);
    }
    return ok;
}


/* ---- setup.txt: written last, so a folder without it is not whole ---------------------------- */
static int write_setup(const char *dir, int game, int region, const char *stamp, char *err, size_t errlen)
{
    char path[2048], text[512];
    rb_join(path, sizeof path, dir, SETUP_TXT);
    snprintf(text, sizeof text, "game=%s\ncartridge=%s\nbuild=%s\n", rb_game_exe(game, RB_USA),
             rb_needs_rom(game) ? rb_region_name(region) : "none", stamp ? stamp : "");
    if (rb_write_file(path, text, strlen(text)))
        return 1;
    rb_err(err, errlen, "cannot write %s", path);
    return 0;
}

/* a line's value; 0 when there is none */
static int value(const char *text, const char *key, char *out, size_t n)
{
    size_t k = strlen(key), i = 0;
    const char *p = text;
    while (p && strncmp(p, key, k))
        if ((p = strchr(p, '\n')) != NULL)
            p++;
    if (!p)
        return 0;
    for (p += k; *p && *p != '\r' && *p != '\n' && i + 1 < n; p++)
        out[i++] = *p;
    out[i] = 0;
    return 1;
}

int rb_data_state(int game, const char *dir, const char *stamp, int *region)
{
    char path[2048], text[1024], v[256], *t;
    size_t n;
    int i, r = RB_USA;
    rb_join(path, sizeof path, dir, SETUP_TXT);
    if (!(t = rb_read_file(path, &n)))
        return RB_DATA_NONE;
    if (n >= sizeof text)
        n = sizeof text - 1;
    memcpy(text, t, n);
    text[n] = 0;
    free(t);
    if (!value(text, "game=", v, sizeof v) || strcmp(v, rb_game_exe(game, RB_USA)))
        return RB_DATA_NONE;
    if (value(text, "cartridge=", v, sizeof v))
        for (i = 0; i < RB_REGIONS; i++)
            if (!strcmp(v, rb_region_name(i)))
                r = i;
    if (region)
        *region = r;
    if (rb_needs_disc(game) && !has(dir, "disc/BRGlide.dat"))
        return RB_DATA_NONE;
    if (!rb_needs_rom(game))
        return RB_DATA_READY;                 /* (the disc's files are read as they are by every build) */
    if (!has(dir, "romdata.bin") || (rb_needs_rom_jpn(game) && !has(dir, "romdata-jpn.bin")))
        return RB_DATA_NONE;
    if (!has(dir, "tgrdata.bin") || (rb_needs_rom_jpn(game) && !has(dir, "tgrdata-jpn.bin")) ||
        !value(text, "build=", v, sizeof v) || strcmp(v, stamp ? stamp : ""))
        return RB_DATA_OLD;
    return RB_DATA_READY;
}

int rb_update(int game, const char *dir, const char *stamp, rb_progress cb, void *cctx, volatile int *cancel, char *err,
              size_t errlen)
{
    int region = RB_USA;
    (void)cancel;
    if (err && errlen)
        err[0] = 0;
    if (rb_data_state(game, dir, stamp, &region) == RB_DATA_NONE) {
        rb_err(err, errlen, "%s is not whole", dir);
        return 0;
    }
    if (cb)
        cb(cctx, 0.1, "Converting Top Gear Rally's data for this version");
    if (!convert(game, region, dir, err, errlen) || !write_setup(dir, game, region, stamp, err, errlen))
        return 0;
    if (cb)
        cb(cctx, 1, "Done");
    return 1;
}

/* the window's icon that ships with the game */
static void ship_icon(ctx *c)
{
    char from[2048], to[2048];
    const char *dot;
    if (c->job->game == RB_BOSS_RALLY || !rb_host_icon(from, sizeof from) || !(dot = strrchr(from, '.')))
        return;
    rb_join(to, sizeof to, c->root, !strcmp(dot, ".ico") ? "icon.ico" : "icon.png");
    rb_copy_file(from, to);
}

int rb_setup(const rb_job *job, rb_progress cb, void *cctx, volatile int *cancel, char *err, size_t errlen)
{
    ctx c;
    char old[2048];
    int g = job->game, ok;
    memset(&c, 0, sizeof c);
    c.job = job;
    c.cb = cb;
    c.cctx = cctx;
    c.cancel = cancel;
    c.err = err;
    c.errlen = errlen;
    if (err && errlen)
        err[0] = 0;
    say(&c, 0, "Preparing");
    snprintf(c.root, sizeof c.root, "%s.new", job->data_dir);
    snprintf(old, sizeof old, "%s.old", job->data_dir);
    rb_rmtree(c.root);                         /* (what a setup that stopped partway left) */
    if (!rb_mkdirs(c.root)) {
        rb_err(err, errlen, "cannot make the folder %s", c.root);
        return 0;
    }
    ok = (!rb_needs_rom(g) || rom_data(&c, 0.02, g == RB_TOP_GEAR_RALLY ? 0.95 : 0.12)) &&
         (!rb_needs_disc(g) || disc_data(&c, g == RB_REMASTERED ? 0.12 : 0.02, 0.97));
    if (ok) {
        say(&c, 0.98, "Finishing");
        ship_icon(&c);
        ok = write_setup(c.root, g, c.region, job->stamp, err, errlen);
    }
    if (ok) {                                  /* into place, the old one kept until the new one is there */
        rb_rmtree(old);
        if (rb_exists(job->data_dir) && !rb_rename(job->data_dir, old)) {
            rb_err(err, errlen, "cannot replace %s (is a file in it open?)", job->data_dir);
            ok = 0;
        } else if (!rb_rename(c.root, job->data_dir)) {
            rb_err(err, errlen, "cannot write %s", job->data_dir);
            rb_rename(old, job->data_dir);
            ok = 0;
        } else {
            rb_rmtree(old);
        }
    }
    if (!ok) {
        rb_rmtree(c.root);
        if (err && errlen && !err[0])
            rb_err(err, errlen, cancel && *cancel ? "stopped" : "the setup failed");
        return 0;
    }
    say(&c, 1.0, "Done");
    return 1;
}

/* ---- the data of another copy of the game --------------------------------------------------- */
void rb_note_data(const char *note, const char *dir)
{
    char up[2048], was[2048];
    if (rb_noted_data(-1, note, was, sizeof was) && !strcmp(was, dir))
        return;
    rb_dirname(up, sizeof up, note);
    if (rb_mkdirs(up))
        rb_write_file(note, dir, strlen(dir));
}

/* (game -1: whatever the note says) */
int rb_noted_data(int game, const char *note, char *dir, size_t n)
{
    size_t k;
    char *t = rb_read_file(note, &k);
    if (!t || !k || k >= n) {
        free(t);
        return 0;
    }
    memcpy(dir, t, k);
    dir[k] = 0;
    free(t);
    return game < 0 || rb_data_state(game, dir, NULL, NULL) != RB_DATA_NONE;
}

typedef struct taking {
    const char *to;
    uint64_t total, done;
    int copy, ok;
    rb_progress cb;
    void *ctx;
    volatile int *cancel;
} taking;

static void take_file(void *v, const char *path, const char *rel)
{
    taking *t = (taking *)v;
    char to[2048], up[2048];
    uint64_t size = rb_file_size(path);
    if (!t->copy) {
        t->total += size;
        return;
    }
    if (!t->ok || (t->cancel && *t->cancel)) {
        t->ok = 0;
        return;
    }
    rb_join(to, sizeof to, t->to, rel);
    rb_dirname(up, sizeof up, to);
    t->ok = rb_mkdirs(up) && (size ? rb_copy_file(path, to) : rb_write_file(to, "", 0));
    t->done += size;
    if (t->cb)
        t->cb(t->ctx, 0.9 * (double)t->done / (double)(t->total ? t->total : 1), "Bringing the game's data from the version you had");
}

int rb_take_data(int game, const char *from, const char *dir, const char *stamp, rb_progress cb, void *cctx,
                 volatile int *cancel, char *err, size_t errlen)
{
    char tmp[2048];
    taking t = { tmp, 0, 0, 0, 1, cb, cctx, cancel };
    if (err && errlen)
        err[0] = 0;
    snprintf(tmp, sizeof tmp, "%s.new", dir);
    rb_rmtree(tmp);
    rb_walk(from, take_file, &t);
    t.copy = 1;
    if (!rb_mkdirs(tmp) || !rb_walk(from, take_file, &t) || !t.ok || rb_data_state(game, tmp, stamp, NULL) == RB_DATA_NONE ||
        rb_exists(dir) || !rb_rename(tmp, dir)) {
        rb_rmtree(tmp);
        rb_err(err, errlen, "cannot copy the game's data from %s", from);
        return 0;
    }
    return rb_data_state(game, dir, stamp, NULL) == RB_DATA_READY || rb_update(game, dir, stamp, cb, cctx, cancel, err, errlen);
}

/* ---- the player's saves ----------------------------------------------------------------------- */
typedef struct saving { const char *to; int ok; } saving;

/* (the user's folder of the game may hold its data and its notes too: those are not saves) */
static void take_save(void *v, const char *path, const char *rel)
{
    static const char *const not[] = { "data", "data.new", "data.old", "data.txt", "saves.txt" };
    saving *t = (saving *)v;
    char to[2048], up[2048];
    size_t k = strcspn(rel, "/\\"), i;
    for (i = 0; i < sizeof not / sizeof *not; i++)
        if (strlen(not[i]) == k && !strncmp(rel, not[i], k))
            return;
    if (!t->ok)
        return;
    rb_join(to, sizeof to, t->to, rel);
    rb_dirname(up, sizeof up, to);
    t->ok = rb_mkdirs(up) && (rb_file_size(path) ? rb_copy_file(path, to) : rb_write_file(to, "", 0));
}

void rb_game_saves(int game, const char *dir, const char *note, const char *user)
{
    static const char *const was_name[] = { "Boss Rally 64", "Top Gear Rally", "Top Gear Rally Remastered" };
    char from[2048], system[2048], tmp[2100];
    saving t = { tmp, 1 };
    if (getenv("BR_SAVEDIR"))
        return;                                /* (a check's own) */
    rb_join(system, sizeof system, user, was_name[game]);
    if (!rb_noted_data(-1, note, from, sizeof from) || !rb_exists(from))
        snprintf(from, sizeof from, "%s", system);
    if (!rb_exists(dir) && rb_exists(from)) {
        snprintf(tmp, sizeof tmp, "%s.new", dir);
        rb_rmtree(tmp);
        if (!rb_mkdirs(tmp) || !rb_walk(from, take_save, &t) || !t.ok || !rb_rename(tmp, dir))
            rb_rmtree(tmp);
    }
    /* its own folder, or when that cannot be written (or the saves not copied there) the system's */
    if ((!rb_exists(dir) && rb_exists(from)) || !rb_can_write(dir))
        dir = system;
    rb_setenv("BR_SAVEDIR", dir);
    rb_note_data(note, dir);
}

int rb_can_write(const char *dir)
{
    char path[2048];
    int ok;
    if (!rb_mkdirs(dir))
        return 0;
    rb_join(path, sizeof path, dir, ".rally-write-test");
    ok = rb_write_file(path, "x", 1);
    remove(path);
    return ok;
}

void rb_game_env(int game, const char *dir)
{
    char p[2048], m[2048];
    rb_setenv("BR_RESDIR", dir);
    if (rb_needs_disc(game)) {
        rb_join(p, sizeof p, dir, "disc");
        rb_setenv("BR_CDROOT", p);
        rb_join(p, sizeof p, dir, "music");
        rb_join(m, sizeof m, p, "cd");
        rb_setenv("BR_MUSICDIR", m);
    }
}
