/* gfx.c: the game's frames to the renderer (gfx/rcp.c draws each list) and
 * to the screen, a shot or a frame hash. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "plat.h"
#include "../render/rdr.h"
#include "brr_png.h"
#include "host.h"
#include "tgr_core.h"

static const void *s_fb;                  /* the frame buffer the display shows */

static host_mutex *s_gfx;

void tgr_gfx_init(void) { s_gfx = host_mutex_new(); }
void tgr_gfx_lock(void)   { host_mutex_lock(s_gfx); }
void tgr_gfx_unlock(void) { host_mutex_unlock(s_gfx); }

static int s_task;

/* Game memory as the original holds it, to a file, was read by byte offset
 * out of one 8 MB image of the N64's RAM; the game's memory is native objects
 * now, in no such layout, so there is nothing to write.  The name stays for
 * the callers (the task dump, tools, lldb). */
void tgr_dump_state(const char *path, uint32_t dl)
{
    (void)path;
    (void)dl;
}

static int s_task;

/* TGR_DUMP_TASK=k: game memory when the k-th frame's list is submitted */
static void dump_task(void)
{
    const char *e = getenv("TGR_DUMP_TASK");
    char path[512];
    if (!e || atoi(e) != s_task)
        return;
    snprintf(path, sizeof path, "%s.task%d.bin", getenv("TGR_DUMP") ? getenv("TGR_DUMP") : "tgr", s_task);
    tgr_dump_state(path, 0);
}

void tgr_gfx_task(const void *dl)
{
    tgr_gfx_lock();
    dump_task();
    s_task++;
    if (!g_tgr.headless || g_tgr.shot_dir || getenv("TGR_FRAMEHASH"))
        /* drawn only if a window, a shot or a frame hash will show it */
        tgr_rcp_task(dl);
    tgr_gfx_unlock();
}

void tgr_gfx_swap(const void *fb) { s_fb = fb; }

/* a named screenshot: --shots DIR --shot-at F1,F2,... */
static int shot_wanted(uint32_t frame)
{
    const char *p = g_tgr.shot_at;
    while (p && *p) {
        if ((uint32_t)strtoul(p, NULL, 10) == frame)
            return 1;
        p = strchr(p, ',');
        if (p)
            p++;
    }
    return 0;
}

/* TGR_FRAMEHASH=FILE: each retrace, the frame shown as a hash of its pixels
 * ("frame hash" lines), so two builds that draw the same write the same file */
static void frame_hash(uint32_t f, const uint32_t *px, int w, int h)
{
    static FILE *out;
    static int init;
    uint64_t hv = 1469598103934665603ull;
    const uint8_t *b = (const uint8_t *)px;
    size_t i, n = (size_t)w * (size_t)h * 4;
    if (!init) {
        const char *e = getenv("TGR_FRAMEHASH");
        init = 1;
        if (e && *e)
            out = fopen(e, "w");
    }
    if (!out)
        return;
    for (i = 0; i < n; i++)
        hv = (hv ^ b[i]) * 1099511628211ull;
    fprintf(out, "%u %016llx\n", f, (unsigned long long)hv);
    fflush(out);
}

/* the retrace: the last finished frame to the window, and a shot if one is asked for */
static void present(void);

void tgr_gfx_present(void)
{
    tgr_gfx_lock();
    present();
    tgr_gfx_unlock();
}

static void present(void)
{
    int w, h, shot = g_tgr.shot_dir && shot_wanted(tgr_frame());
    const uint32_t *px;
    uint32_t f = tgr_frame();
    if (rdr_presents() && !shot)
        return;                                 /* the renderer shows its own frames */
    px = rdr_frame_pixels(&w, &h);
    if (!px || !w)
        return;
    frame_hash(f, px, w, h);
    if (shot) {
        char path[512];
        snprintf(path, sizeof path, "%s/frame%05u.png", g_tgr.shot_dir, f);
        brr_png_write(path, (const uint8_t *)px, w, h, w * 4, BRR_PNG_BGRA);
    }
    if (!g_tgr.headless && !rdr_presents())
        host_present(px, w, h);
}
