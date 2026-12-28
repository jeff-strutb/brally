/* launch.c: what a Linux release of a game starts with.
 *
 * With the game's data there this becomes the game: its Vulkan build where the
 * machine has a Vulkan device, else its OpenGL one. Without, it becomes
 * bin/setup (setup.c), the window that asks for the player's dumps, which
 * comes back here to play. This program needs nothing of the desktop's, so
 * GTK is used the once.
 *
 * After an update that reads the converted data differently, it is converted
 * again here from the data folder itself (rb_update). A new version unpacked in
 * another folder brings the old one's data (rb_take_data).
 *
 * --setup asks for the dumps again (another cartridge, say). Anything else
 * goes to the game. */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "rb.h"
#include "where.h"

/* 1 when this machine has a Vulkan device the games can draw with: then the
 * game's Vulkan build runs, else its OpenGL one (a build linked to
 * libvulkan.so.1 does not start without it) */
typedef void *(*vk_gipa)(void *, const char *);
typedef int (*vk_create)(const void *, const void *, void **);
typedef int (*vk_enum)(void *, uint32_t *, void *);
typedef void (*vk_destroy)(void *, const void *);
static int vulkan_usable(void)
{
    static int known = -1;
    struct { int sType; const void *pNext; uint32_t flags; const void *app; uint32_t nl; const char *const *l;
             uint32_t ne; const char *const *e; } ci;
    struct { int sType; const void *pNext; const char *name; uint32_t ver; const char *eng; uint32_t ever;
             uint32_t api; } app;
    void *m;
    vk_gipa gipa;
    vk_create create;
    void *inst = NULL;
    uint32_t n = 0;
    if (known >= 0)
        return known;
    known = 0;
    if (!(m = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL)) || !(gipa = (vk_gipa)dlsym(m, "vkGetInstanceProcAddr")))
        return 0;
    create = (vk_create)gipa(NULL, "vkCreateInstance");
    memset(&app, 0, sizeof app);
    app.sType = 0;                                 /* VK_STRUCTURE_TYPE_APPLICATION_INFO */
    app.api = 1u << 22;                            /* VK_API_VERSION_1_0 */
    memset(&ci, 0, sizeof ci);
    ci.sType = 1;                                  /* VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO */
    ci.app = &app;
    if (create && create(&ci, NULL, &inst) == 0 && inst) {
        vk_enum en = (vk_enum)gipa(inst, "vkEnumeratePhysicalDevices");
        vk_destroy de = (vk_destroy)gipa(inst, "vkDestroyInstance");
        if (en && en(inst, &n, NULL) == 0 && n > 0)
            known = 1;
        if (de)
            de(inst, NULL);
    }
    return known;                                  /* (the library stays loaded: a loader may not unload) */
}

int main(int argc, char **argv)
{
    static const char *const o[4] = { "--bin", "--cue", "--rom", "--rom-jpn" };
    char exe[2300], saves[2100], from[2048], err[1024];
    int i, k, again = 0, region = 0, state;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) { printf("%s %s\n", rb_game_name(RB_GAME), RB_STAMP); return 0; }
        if (!strcmp(argv[i], "--setup")) again = 1;
        for (k = 0; k < 4; k++)
            if (!strcmp(argv[i], o[k]) && i + 1 < argc) {
                i++;                    /* (the setup window reads them) */
                again = 1;
                break;
            }
    }
    where_init();
    state = rb_data_state(RB_GAME, g_data, RB_STAMP, &region);
    if (state == RB_DATA_NONE && !again && rb_noted_data(RB_GAME, g_note, from, sizeof from)) {
        fprintf(stderr, "%s: bringing its data from %s\n", rb_game_name(RB_GAME), from);
        if (rb_take_data(RB_GAME, from, g_data, RB_STAMP, NULL, NULL, NULL, err, sizeof err))
            state = rb_data_state(RB_GAME, g_data, RB_STAMP, &region);
        else
            fprintf(stderr, "%s\n", err);
    }
    if (state == RB_DATA_OLD && !again) {
        fprintf(stderr, "%s: converting its data for this version\n", rb_game_name(RB_GAME));
        if (rb_update(RB_GAME, g_data, RB_STAMP, NULL, NULL, NULL, err, sizeof err))
            state = RB_DATA_READY;
        else
            fprintf(stderr, "%s\n", err);
    }
    if (state != RB_DATA_READY || again) {
        snprintf(exe, sizeof exe, "%s/bin/setup", g_here);
        execv(exe, argv);
        fprintf(stderr, "cannot start %s\n", exe);
        return 1;
    }
    snprintf(saves, sizeof saves, "%s/saves", g_here);
    rb_game_saves(RB_GAME, saves, g_saves, g_user);
    rb_note_data(g_note, g_data);
    rb_game_env(RB_GAME, g_data);
    snprintf(exe, sizeof exe, "%s/bin/%s%s", g_here, rb_game_exe(RB_GAME, region), vulkan_usable() ? "" : "-gl");
    execv(exe, argv);
    fprintf(stderr, "cannot start %s\n", exe);
    return 1;
}
