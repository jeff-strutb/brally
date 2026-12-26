/* options.c: the app's settings (options.h).  Kept as text in the app's save
 * folder, "remaster.cfg", one "name value" a line; a missing file or line is
 * the default (full screen, the N64's music at the USA cartridge's volumes,
 * 10 and 10, no frame rate shown, speeds in mph as the USA cartridge has
 * them; no FPS cap, the HUD at its own size, no anti-aliasing).  Widescreen, Menus and View Distance are fixed (on,
 * Top Gear Rally's, each track's own distance): a file's line for one is ignored.  Each game reads the frame
 * rate's switch itself (rm_option, from its own drawing). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "options.h"
#include "mux.h"
#include "tgr_view.h"                   /* Top Gear Rally's switches (its object's tgr_flag_set) */
void tgrp_flag_set(int flag, int on);   /* the same, the build from Japan's cartridge (rm_tgrp.h) */
#include "br_flags.h"                   /* Boss Rally's (its object's br_flag_set) */

static const struct { const char *name; int def, fixed; } k_opt[RM_OPT_COUNT] = {
    [RM_OPT_WIDESCREEN] = { "widescreen", 1, 1 },
    [RM_OPT_MUSIC]      = { "music", RM_MUSIC_N64, 0 },
    [RM_OPT_FPS]        = { "fps", 0, 0 },
    [RM_OPT_MENUS]      = { "menus", RM_MENUS_TGR, 1 },
    [RM_OPT_VIEWDIST]   = { "viewdist", RM_VIEW_TRACK, 1 },
    [RM_OPT_FULLSCREEN] = { "fullscreen", 1, 0 },
    [RM_OPT_MUSICVOL]   = { "musicvol", 10, 0 },
    [RM_OPT_SFXVOL]     = { "sfxvol", 10, 0 },
    [RM_OPT_UNITS]      = { "units", RM_UNITS_MPH, 0 },
    [RM_OPT_FPSCAP]     = { "fpscap", 0, 0 },
    [RM_OPT_HUDSIZE]    = { "hudsize", 100, 0 },
    [RM_OPT_AA]         = { "antialias", 0, 0 },
};

static volatile int s_val[RM_OPT_COUNT];
static int s_loaded;

static void apply(int which)
{
    int v = s_val[which];
    switch (which) {
    case RM_OPT_WIDESCREEN:
        tgr_flag_set(TGR_FLAG_ANY_ASPECT, v);
        tgrp_flag_set(TGR_FLAG_ANY_ASPECT, v);   /* Japan's cartridge's build too */
        br_flag_set(BR_FLAG_ANY_ASPECT, v);
        break;
    case RM_OPT_MUSIC:
        mux_music(v);
        break;
    case RM_OPT_VIEWDIST:
        br_flag_set(BR_FLAG_VIEW_UNLIMITED, 1);
        br_view_set(v);                 /* (0: the track's own) */
        break;
    case RM_OPT_FULLSCREEN:
        host_window_fullscreen(v);      /* (before the window opens: taken when it does) */
        break;
    case RM_OPT_MUSICVOL:
    case RM_OPT_SFXVOL:
        mux_volumes(s_val[RM_OPT_MUSICVOL], s_val[RM_OPT_SFXVOL]);
        break;
    }
}

/* a choice as the option takes it: Music and Menus have three, the volumes
 * eleven steps, the View Distance the track's or a distance (a kept "1",
 * from when it was Original or Unlimited, is the track's), the FPS cap those of
 * RM_FPS_CAPS, the HUD's size its steps, the others two; a fixed one its one */
static int clamp(int which, int v)
{
    if (k_opt[which].fixed)
        return k_opt[which].def;
    if (which == RM_OPT_MUSICVOL || which == RM_OPT_SFXVOL)
        return v < 0 ? 0 : v > 10 ? 10 : v;
    if (which == RM_OPT_MUSIC)
        return v >= 0 && v < RM_MUSIC_COUNT ? v : RM_MUSIC_N64;
    if (which == RM_OPT_MENUS)
        return v >= 0 && v < RM_MENUS_COUNT ? v : RM_MENUS_TGR;
    if (which == RM_OPT_VIEWDIST)
        return v >= RM_VIEW_MIN && v <= RM_VIEW_MAX && v % RM_VIEW_STEP == 0 ? v : RM_VIEW_TRACK;
    if (which == RM_OPT_FPSCAP) {
        static const int cap[RM_FPS_NCAPS] = RM_FPS_CAPS;
        int i;
        for (i = 0; i < RM_FPS_NCAPS; i++)
            if (v == cap[i])
                return v;
        return 0;
    }
    if (which == RM_OPT_HUDSIZE)
        return v >= RM_HUD_MIN && v <= RM_HUD_MAX && v % RM_HUD_STEP == 0 ? v : 100;
    return v != 0;
}

static void path(char *out, size_t n)
{
    snprintf(out, n, "%s/remaster.cfg", host_save_dir());
}

static void save(void)
{
    char p[1100];
    FILE *f;
    int i;
    path(p, sizeof p);
    if (!(f = fopen(p, "w")))
        return;
    for (i = 0; i < RM_OPT_COUNT; i++)
        if (!k_opt[i].fixed)
            fprintf(f, "%s %d\n", k_opt[i].name, s_val[i]);
    fclose(f);
}

void rm_options_load(void)
{
    char p[1100], line[128];
    FILE *f;
    int i;
    for (i = 0; i < RM_OPT_COUNT; i++)
        s_val[i] = k_opt[i].def;
    path(p, sizeof p);
    if ((f = fopen(p, "r"))) {
        while (fgets(line, sizeof line, f)) {
            char name[64];
            int v;
            if (sscanf(line, "%63s %d", name, &v) != 2)
                continue;
            for (i = 0; i < RM_OPT_COUNT; i++)
                if (!strcmp(name, k_opt[i].name))
                    s_val[i] = clamp(i, v);
        }
        fclose(f);
    }
    {   /* RM_OPT_<NAME>=N for a check: that choice, not the kept one */
        char e[64];
        for (i = 0; i < RM_OPT_COUNT; i++) {
            const char *s, *n = k_opt[i].name;
            int k;
            snprintf(e, sizeof e, "RM_OPT_");
            for (k = 0; n[k] && k < 40; k++)
                e[7 + k] = (char)(n[k] - 'a' + 'A');
            e[7 + k] = 0;
            if ((s = getenv(e)))
                s_val[i] = clamp(i, atoi(s));
        }
    }
    s_loaded = 1;
    for (i = 0; i < RM_OPT_COUNT; i++)
        apply(i);
}

int rm_option(int which)
{
    if (!s_loaded)
        rm_options_load();
    return which >= 0 && which < RM_OPT_COUNT ? s_val[which] : 0;
}

void rm_option_set(int which, int value)
{
    if (!s_loaded)
        rm_options_load();
    if (which < 0 || which >= RM_OPT_COUNT)
        return;
    value = clamp(which, value);
    if (s_val[which] == value)
        return;
    s_val[which] = value;
    apply(which);
    save();
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: option %s %d\n", k_opt[which].name, value);
}
