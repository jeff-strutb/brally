/* Setup.c: what the setup core (ports/setup/core) asks of the iPhone app.
 *
 * An app here cannot start another program, so the cartridges' data is
 * converted by the games in this one, which then play in it. The conversion
 * runs Top Gear Rally's own loaders and leaves its variables as they left
 * them, so the games' variables are kept before it and put back after: they
 * are in a segment of their own, __GAMES (link.sh: lump). */
#include <dlfcn.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rb.h"
#include "Setup.h"

int rm_main(int argc, char **argv);              /* ports/remastered/platform/main.c */

static char s_sites[2][2048];

void rm_setup_sites(const char *usa, const char *jpn)
{
    strlcpy(s_sites[0], usa, sizeof s_sites[0]);
    strlcpy(s_sites[1], jpn, sizeof s_sites[1]);
}

int rb_host_icon(char *path, size_t n) { (void)path, (void)n; return 0; }

int rb_host_convert(int game, int region, const char *data, const char *work, char *err, size_t errlen)
{
    static const char *const name[4] = { "TGR_ROMDATA", "TGRP_ROMDATA", "TGR_SITES", "TGRP_SITES" };
    char rom[2][2048], arg[2048];
    char *argv[4] = { "remastered", "--convert", arg, NULL };
    unsigned long size = 0;
    uint8_t *games, *kept;
    Dl_info me;
    int i, r;
    (void)game, (void)region;
    games = dladdr((void *)rm_main, &me) ? getsegmentdata((const struct mach_header_64 *)me.dli_fbase, "__GAMES", &size) : NULL;
    if (!games || !size || !(kept = malloc(size))) {
        strlcpy(err, "the app has no room to convert the games' data", errlen);
        return 0;
    }
    memcpy(kept, games, size);
    snprintf(rom[0], sizeof rom[0], "%s/romdata.bin", data);
    snprintf(rom[1], sizeof rom[1], "%s/romdata-jpn.bin", data);
    strlcpy(arg, work, sizeof arg);
    for (i = 0; i < 4; i++)
        setenv(name[i], i < 2 ? rom[i] : s_sites[i - 2], 1);
    r = rm_main(3, argv);
    for (i = 0; i < 4; i++)
        unsetenv(name[i]);
    memcpy(games, kept, size);
    free(kept);
    if (r)
        snprintf(err, errlen, "converting the games' data failed (%d)", r);
    return r == 0;
}
