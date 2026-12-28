/* main.c: a game's data folder made on this computer, for the release build (release/build.sh) and for
 * development: rally-setup --game br|tgr|remastered --data DIR --exe GAME [--bin F --cue F] [--rom F]
 * [--rom-jpn F] [--stamp S] [--anyway].  GAME is the game's executable, run to convert. */
#include <stdio.h>
#include <string.h>
#include "rb.h"
#include "cli.h"

static const char *s_exe;
int rb_host_icon(char *path, size_t n) { (void)path, (void)n; return 0; }
int rb_host_convert(int game, int region, const char *data, const char *work, char *err, size_t n)
{
    (void)game, (void)region;
    return rb_convert_with(s_exe, data, work, err, n);
}

int main(int argc, char **argv)
{
    const char *f[4] = { 0 }, *data = NULL, *stamp = "";
    static const char *const o[4] = { "--bin", "--cue", "--rom", "--rom-jpn" };
    int i, k, game = -1, anyway = 0;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "--anyway")) { anyway = 1; continue; }
        if (!strcmp(a, "--game")) game = !strcmp(v, "br") ? RB_BOSS_RALLY : !strcmp(v, "tgr") ? RB_TOP_GEAR_RALLY : RB_REMASTERED;
        else if (!strcmp(a, "--data")) data = v;
        else if (!strcmp(a, "--exe")) s_exe = v;
        else if (!strcmp(a, "--stamp")) stamp = v;
        for (k = 0; k < 4; k++)
            if (!strcmp(a, o[k]))
                f[k] = v;
        i++;
    }
    if (game < 0 || !data || (!s_exe && game != RB_BOSS_RALLY)) {
        fprintf(stderr, "usage: rally-setup --game br|tgr|remastered --data DIR --exe GAME [--bin F --cue F] [--rom F] [--rom-jpn F]\n");
        return 2;
    }
    return rb_cli(game, f, data, stamp, anyway);
}
