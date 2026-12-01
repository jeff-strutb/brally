/* saves.c: the app's saved games, kept in the save folder; their screen is
 * Top Gear Rally's own kind of menu screen (tgrally/src/menus/rmsaves.c, from
 * the main menu's Saves row: a carousel of ten), which asks here.
 *
 * The app keeps one progress as the player plays (progress.c: what is open and
 * the championship as it stands, both games'); a saved game is the whole of it
 * at a moment, in a slot, and loading one puts it all back.  Ten slots, each a
 * file in the save folder ("save_00.sav" .. "save_09.sav"):
 *
 *   "RMSLOT1\n", the time it was saved (seconds since 1970, 64 bits), the
 *   progress's size (32 bits), the progress (progress.c's blob), and an
 *   FNV-1a 64 of all before it
 *
 * A file of another shape, or whose hash differs, is shown as unreadable and
 * never loaded.  The screen shows a slot's championship as it stands (the
 * course of its race, turning, and its season and round) and when it was saved. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "progress.h"



#define SLOTS 10

typedef struct {
    int state;                          /* 0 empty, 1 used, 2 unreadable */
    int64_t when;
    int season, round, race;
} Slot;

static Slot s_slot[SLOTS];
static void path(char *out, size_t n, int i)
{
    snprintf(out, n, "%s/save_%02d.sav", host_save_dir(), i);
}

static uint64_t fnv(const uint8_t *p, size_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;
    while (n--) {
        h ^= *p++;
        h *= 0x100000001B3ull;
    }
    return h;
}

#define HEAD 20                         /* magic 8, time 8, size 4 */

/* slot i's file read whole: the progress blob (rm_progress_blob_size bytes)
   and when, or 0 if it is not one */
static int slot_read(int i, uint8_t *blob, int64_t *when, int *exists)
{
    char p[1100];
    int n = rm_progress_blob_size(), got;
    uint8_t *f = malloc((size_t)(HEAD + n + 8 + 1));
    uint64_t h;
    uint32_t sz;
    FILE *fp;
    *exists = 0;
    if (!f)
        return 0;
    path(p, sizeof p, i);
    if (!(fp = fopen(p, "rb"))) {
        free(f);
        return 0;
    }
    *exists = 1;
    got = (int)fread(f, 1, (size_t)(HEAD + n + 8 + 1), fp);   /* (one more than it can hold: a longer file is refused) */
    fclose(fp);
    memcpy(&sz, f + 16, 4);
    memcpy(&h, f + HEAD + n, 8);
    if (got != HEAD + n + 8 || memcmp(f, "RMSLOT1\n", 8) || sz != (uint32_t)n || h != fnv(f, (size_t)(HEAD + n))) {
        free(f);
        return 0;
    }
    memcpy(when, f + 8, 8);
    memcpy(blob, f + HEAD, (size_t)n);
    free(f);
    return 1;
}

static void scan(void)
{
    int i, n = rm_progress_blob_size();
    uint8_t *blob = malloc((size_t)n);
    for (i = 0; i < SLOTS; i++) {
        int exists = 0;
        Slot *s = &s_slot[i];
        memset(s, 0, sizeof *s);
        if (blob && slot_read(i, blob, &s->when, &exists)) {
            s->state = 1;
            rm_progress_summary(blob, &s->season, &s->round, &s->race);
        } else
            s->state = exists ? 2 : 0;
    }
    free(blob);
}

static int slot_write(int i)
{
    char p[1100], tmp[1110];
    int n = rm_progress_blob_size();
    uint8_t *f = malloc((size_t)(HEAD + n + 8));
    int64_t now = (int64_t)time(NULL);
    uint32_t sz = (uint32_t)n;
    uint64_t h;
    FILE *fp;
    int ok;
    if (!f)
        return 0;
    memcpy(f, "RMSLOT1\n", 8);
    memcpy(f + 8, &now, 8);
    memcpy(f + 16, &sz, 4);
    rm_progress_blob_get(f + HEAD);
    h = fnv(f, (size_t)(HEAD + n));
    memcpy(f + HEAD + n, &h, 8);
    path(p, sizeof p, i);
    snprintf(tmp, sizeof tmp, "%s.new", p);   /* written whole, then put in its place */
    ok = (fp = fopen(tmp, "wb")) != NULL;
    if (ok) {
        ok = fwrite(f, 1, (size_t)(HEAD + n + 8), fp) == (size_t)(HEAD + n + 8);
        ok = fclose(fp) == 0 && ok;
    }
    free(f);
#ifdef _WIN32
    if (ok)
        remove(p);                      /* (Windows' rename does not replace) */
#endif
    if (ok)
        ok = rename(tmp, p) == 0;
    else
        remove(tmp);
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: saves: slot %d saved: %s\n", i + 1, ok ? "ok" : "FAILED");
    return ok;
}

static int slot_load(int i)
{
    int n = rm_progress_blob_size(), exists = 0, ok;
    int64_t when;
    uint8_t *blob = malloc((size_t)n);
    ok = blob && slot_read(i, blob, &when, &exists) && rm_progress_blob_put(blob);
    free(blob);
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: saves: slot %d loaded: %s\n", i + 1, ok ? "ok" : "FAILED");
    return ok;
}

static void slot_delete(int i)
{
    char p[1100];
    path(p, sizeof p, i);
    remove(p);
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: saves: slot %d deleted\n", i + 1);
}

/* ---- for the screen (Top Gear Rally's: tgrally/src/menus/rmsaves.c) ------------------------ */
int rm_saves_slots(void) { return SLOTS; }

void rm_saves_scan(void) { scan(); }

/* slot i as last scanned: 0 empty, 1 a saved game, 2 a file that is not one;
   for a saved game its championship (season, round and race, from 0) and when
   (local time, "2026-12-01 12:33") */
int rm_saves_info(int i, int *season, int *round, int *race, char *when, int n)
{
    const Slot *s;
    if (i < 0 || i >= SLOTS)
        return 0;
    s = &s_slot[i];
    *season = s->season;
    *round = s->round;
    *race = s->race;
    when[0] = 0;
    if (s->state == 1) {
        time_t t = (time_t)s->when;
        struct tm tmv, *tm;
#ifdef _WIN32
        tm = localtime(&t);
        if (tm)
            tmv = *tm;
#else
        tm = localtime_r(&t, &tmv);
#endif
        if (tm)
            strftime(when, (size_t)n, "%Y-%m-%d %H:%M", &tmv);
    }
    return s->state;
}

/* the progress as it stands into slot i, slot i's put in its place, or slot i
   gone; 1 when done (the slots scanned again) */
int rm_saves_save(int i)
{
    int ok = i >= 0 && i < SLOTS && slot_write(i);
    scan();
    return ok;
}

int rm_saves_load(int i)
{
    return i >= 0 && i < SLOTS && slot_load(i);
}

void rm_saves_delete(int i)
{
    if (i >= 0 && i < SLOTS)
        slot_delete(i);
    scan();
}
