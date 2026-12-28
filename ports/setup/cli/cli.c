/* cli.c: the setup on a terminal (cli.h). */
#include <stdio.h>
#include <string.h>
#include "rb.h"
#include "cli.h"

static void progress(void *ctx, double f, const char *s)
{
    static int last = -1;
    static char said[256];
    int pct = (int)(f * 100);
    (void)ctx;
    if (s && strcmp(s, said)) {
        snprintf(said, sizeof said, "%s", s);
        printf("\r%3d%%  %-60s\n", pct, s);
    } else if (pct != last) {
        printf("\r%3d%%", pct);
    }
    last = pct;
    fflush(stdout);
}

int rb_cli(int game, const char *const files[4], const char *data_dir, const char *stamp, int anyway)
{
    static const char *const label[4] = { "disc image", "cue sheet", "ROM", "Japan's ROM" }, *const opt[4] = { "bin", "cue", "rom", "rom-jpn" };
    rb_job job = { 0 };
    char err[1024];
    int k, bad = 0;
    for (k = 0; k < 4; k++) {
        rb_check c;
        if (!(k == 2 ? rb_needs_rom(game) : k == 3 ? rb_needs_rom_jpn(game) : rb_needs_disc(game)))
            continue;
        if (!files[k] || !files[k][0]) {
            fprintf(stderr, "%s needs the %s (--%s FILE)\n", rb_game_name(game), label[k], opt[k]);
            return 2;
        }
        if (k == 0)
            rb_check_bin(files[k], &c, NULL, NULL, NULL);
        else if (k == 1)
            rb_check_cue(files[k], &c);
        else
            rb_check_rom(files[k], &c, NULL, NULL, NULL);
        if (game == RB_REMASTERED && k >= 2)
            rb_check_want(&c, k == 2 ? RB_USA : RB_JAPAN);
        printf("%s: %s  %s%s%s\n", files[k], c.md5, c.ok ? "matches" : "does not match", c.note[0] ? "  " : "", c.note);
        bad |= !c.ok;
    }
    if (bad && !anyway) {
        fprintf(stderr, "a file does not match the dumps %s is made for; --anyway goes on with it\n", rb_game_name(game));
        return 2;
    }
    job.game = game;
    job.bin = files[0];
    job.cue = files[1];
    job.rom = files[2];
    job.rom_jpn = files[3];
    job.data_dir = data_dir;
    job.stamp = stamp;
    job.unchecked = bad;
    if (!rb_setup(&job, progress, NULL, NULL, err, sizeof err)) {
        fprintf(stderr, "\n%s\n", err);
        return 1;
    }
    printf("\n%s is ready: its data is in %s. The files it was made from are no longer needed to play.\n", rb_game_name(game), data_dir);
    return 0;
}
