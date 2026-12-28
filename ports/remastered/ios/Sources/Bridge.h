/* Bridge.h: what the app's Swift sees of the games and the platform layer.
 * The games are libgames.a (ports/remastered/link.sh, HOST=ios); the Swift
 * files are the host under them (ports/brally/platform/host/host.h), shared
 * between the two by the multiplexer (ports/remastered/platform/mux.c). */
#include "host.h"
#include "tgr_touch.h"                 /* the menus by touch (platform/os/touch.c) */
#include "rb.h"                        /* the first launch's setup (ports/setup/core) */
#include "Setup.h"
#include "mux.h"                       /* which game is in front, and what a finger is */

/* the process (ports/remastered/platform/main.c, built as rm_main): run on its own thread */
int rm_main(int argc, char **argv);

/* Top Gear Rally: the one whose menus are in use, USA's cartridge's or
 * Europe's (platform/mux.c sends each call on) */
/* the sound's low-pass cut, Hz (0: none; platform/audio/out.c) */
void rm_tgr_audio_lowpass(int hz);
/* the player's speed, km/h, negative backing up (src/racing/handoff.c) */
float rm_tgr_race_speed(void);
/* the paint shop's pointer (tgr_touch.h); the rest of the touch goes by mux.h's rm_touch_* */
void rm_tgr_pointer(float u, float v, int buttons);
