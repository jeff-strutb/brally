/* where.c: the release's folder and its data's (where.h), and what the core asks of a Linux front end. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "rb.h"
#include "where.h"

char g_here[2048], g_data[2048], g_note[2048], g_saves[2048], g_user[2048];

void where_init(void)
{
    char exe[1500], own[1500], *s;
    const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[k > 0 ? k : 0] = 0;
    if ((s = strrchr(exe, '/')) != NULL)
        *s = 0;
    if ((s = strrchr(exe, '/')) != NULL && !strcmp(s, "/bin"))
        *s = 0;
    snprintf(g_here, sizeof g_here, "%s", exe[0] ? exe : ".");
    if (x && x[0] == '/')
        snprintf(g_user, sizeof g_user, "%s", x);
    else
        snprintf(g_user, sizeof g_user, "%s/.local/share", home ? home : ".");
    snprintf(own, sizeof own, "%.1400s/%s", g_user, rb_game_name(RB_GAME));
    snprintf(g_note, sizeof g_note, "%s/data.txt", own);
    snprintf(g_saves, sizeof g_saves, "%s/saves.txt", own);
    snprintf(g_data, sizeof g_data, "%s/data", g_here);
    if (rb_data_state(RB_GAME, g_data, RB_STAMP, NULL) == RB_DATA_NONE && !rb_can_write(g_here))
        snprintf(g_data, sizeof g_data, "%s/data", own);
}

int rb_host_icon(char *path, size_t n)
{
    snprintf(path, n, "%s/bin/icon.png", g_here);
    return RB_GAME == RB_REMASTERED;
}

int rb_host_convert(int game, int region, const char *data, const char *work, char *err, size_t errlen)
{
    char exe[2200];                     /* (the OpenGL build: it starts on a machine without Vulkan too) */
    (void)game;
    snprintf(exe, sizeof exe, "%s/bin/%s-gl", g_here, rb_game_exe(RB_GAME, region));
    return rb_convert_with(exe, data, work, err, errlen);
}
