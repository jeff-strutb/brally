/* main.c: the process.  Two things it does:
 *   tgr --convert OUT   the conversion (os/pack.c), by the builder when it builds
 *                       the game: the cartridge's data (romdata.bin, os/romdata.c)
 *                       made native once, written as the pack tgrdata.bin
 *                       (--convert-pass2 TMP is its second run)
 *   play                the pack copied in and its pointers made (os/pack.c),
 *                       then the game's entry point, BrBoot, on the game's
 *                       thread; the host's own thread runs the window and the
 *                       keyboard. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "packrt.h"
#include "host.h"
#include "plat.h"
#include "../render/rdr.h"

TgrConfig g_tgr;
extern volatile int tgr_quit;       /* Exit Game (si.c) */

void BrBoot(void);                  /* src/startup/boot.c */
void tgr_script_load(const char *path);
void tgr_input_key(int vk, int down);
void tgr_input_release(void);
extern volatile int tgr_paused;

void tgr_log(const char *fmt, ...)
{
    va_list ap;
    if (!getenv("TGR_LOG"))
        return;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static void usage(void)
{
    fprintf(stderr,
            "usage: tgrally [--headless] [--frames N] [--script FILE]\n"
            "               [--shots DIR --shot-at F1,F2,...]\n"
            "       tgrally --convert OUT   (the cartridge's data, TGR_ROMDATA or romdata.bin, into the game's data)\n");
    exit(2);
}

int main(int argc, char **argv)
{
    int i;
    const char *convert = NULL;
    int pass2 = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--headless")) g_tgr.headless = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) g_tgr.frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) g_tgr.script = argv[++i];
        else if (!strcmp(argv[i], "--shots") && i + 1 < argc) g_tgr.shot_dir = argv[++i];
        else if (!strcmp(argv[i], "--shot-at") && i + 1 < argc) g_tgr.shot_at = argv[++i];
        else if (!strcmp(argv[i], "--convert") && i + 1 < argc) convert = argv[++i];
        else if (!strcmp(argv[i], "--convert-pass2") && i + 1 < argc) { convert = argv[++i]; pass2 = 1; }
        else usage();
    }
    if (convert)                        /* no window, no host: the data only */
        return tgr_convert(convert, pass2);
    host_set_app_name("Top Gear Rally", "Top Gear Rally");
#ifdef _WIN32
    if (!g_tgr.headless && !getenv("TGR_STATS"))
        _putenv("TGR_STATS=1");        /* the timing report goes to the log (host/windows) */
#endif
    host_init(argc, argv);
    if (g_tgr.script)
        tgr_script_load(g_tgr.script);
    if (!tgr_pack_load()) {
        if (!g_tgr.headless)
            host_message_box("The game's data (" TGR_PACK_NAME ") is missing or damaged. "
                             "Delete the data folder and start the game again to make it from your ROM.", "Top Gear Rally");
        return 1;
    }
    tgr_pak_init();
    tgr_sin_init();
    tgr_gfx_init();
    tgr_audio_init();
    if (!g_tgr.headless) {
        if (!host_window_open(640, 480, "Top Gear Rally")) {
            fprintf(stderr, "tgr: no window\n");
            return 1;
        }
        rdr_window();
    }
    tgr_os_start(BrBoot);
    if (g_tgr.headless) {
        tgr_os_wait();
    } else {
        while (!tgr_os_finished() && !tgr_quit) {
            host_event ev;
            if (host_poll_event(&ev, 10)) {
                if (ev.type == HOST_EV_CLOSE)
                    break;
                if (ev.type == HOST_EV_FOCUS) {   /* in the background: paused, nothing held */
                    tgr_os_lock();
                    tgr_input_release();
                    tgr_os_unlock();
                    tgr_paused = !ev.down;
                }
                if (ev.type == HOST_EV_KEY) {
                    tgr_os_lock();
                    tgr_input_key(ev.vk, ev.down);
                    tgr_os_unlock();
                }
            }
        }
    }
    fprintf(stderr, "tgr: %u retraces\n", tgr_frame());
    host_shutdown();
    return 0;
}
