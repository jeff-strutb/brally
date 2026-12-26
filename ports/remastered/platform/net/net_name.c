/* net_name.c: the name this machine's player has in network games, kept in the save folder (player.cfg) once it was
 * changed; until then the name of the system's user, where there is one.  Capital letters, digits and a few signs:
 * what both games' fonts have. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "net_name.h"

static char s_name[RM_NET_NAME];

static void path(char *out, size_t n) { snprintf(out, n, "%s/player.cfg", host_save_dir()); }

void rm_net_name_clean(char *out, const char *name)
{
    int n = 0;

    for (; *name && n < RM_NET_NAME_MOST; name++) {
        char c = *name;

        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || (c == ' ' && n))
            out[n++] = c;
    }
    while (n && out[n - 1] == ' ')
        n--;
    out[n] = 0;
    if (!n)
        strcpy(out, "PLAYER");
}

const char *rm_net_name(void)
{
    char p[1100], line[64] = "";
    FILE *f;

    if (s_name[0])
        return s_name;
    path(p, sizeof p);
    if ((f = fopen(p, "r"))) {
        if (!fgets(line, sizeof line, f))
            line[0] = 0;
        fclose(f);
    }
#if defined(_WIN32)
    if (!line[0] && getenv("USERNAME"))
        snprintf(line, sizeof line, "%s", getenv("USERNAME"));
#else
    if (!line[0] && getenv("USER"))
        snprintf(line, sizeof line, "%s", getenv("USER"));
#endif
    rm_net_name_clean(s_name, line);
    return s_name;
}

void rm_net_name_set(const char *name)
{
    char p[1100];
    FILE *f;

    rm_net_name_clean(s_name, name);
    path(p, sizeof p);
    if (!(f = fopen(p, "w")))
        return;
    fprintf(f, "%s\n", s_name);
    fclose(f);
}
