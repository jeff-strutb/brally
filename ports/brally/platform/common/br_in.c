/* br_in.c: the game's input devices (br_in.h) -- the keyboard and the mouse
 * from host events, and one joystick answered from the host's first game
 * controller (host_pad_read), always there, reading centred when none is
 * connected.  Force feedback is the controller's rumble (host_pad_rumble). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"
#include "host.h"
#include "br_in.h"

extern uint8_t g_plat_dik[256];       /* br_os_window.c: scan codes held down */

int br_in_have(int dev) { return dev == BR_IN_KEYBOARD || dev == BR_IN_MOUSE || dev == BR_IN_PAD; }

static int32_t s_rmin[3], s_rmax[3] = { 65535, 65535, 65535 };   /* the pad's axis ranges (default: 0..65535) */

void br_in_pad_range(int axis, int32_t lo, int32_t hi)
{
    if (axis >= 0 && axis < 3) {
        s_rmin[axis] = lo;
        s_rmax[axis] = hi;
    }
}

/* the controller now: BR_PADFAKE=x,y,z,buttons holds a fixed state instead
 * (checks without a controller attached) */
static void pad_now(host_pad *g)
{
    const char *fake = getenv("BR_PADFAKE");
    if (fake) {
        memset(g, 0, sizeof *g);
        g->pov = -1;
        sscanf(fake, "%f,%f,%f,%x", &g->x, &g->y, &g->z, &g->buttons);
        return;
    }
    host_pad_read(g);
}

static int s_mdx, s_mdy, s_mbtn, s_mlatch;
static int s_ax, s_ay, s_alive;               /* the window pointer the cursor follows */

/* The game keeps its own cursor and moves it only by the deltas it polls,
 * so the window pointer's own movement, fed as deltas, drifts from it (the
 * game clamps at its edges; the pointer leaves the window and comes back).
 * Instead, for a short while after the pointer moved, each poll hands the
 * game exactly the step from its cursor to the pointer; then it stops, so a
 * still mouse reads as still (the race reads the mouse as an axis). The
 * wasm lane did the same (host_dx.c abs_step). */
void plat_mouse_abs(int x, int y)
{
    s_ax = x;
    s_ay = y;
    s_alive = 30;
}

void plat_mouse_move(int dx, int dy)
{
    s_mdx += dx;
    s_mdy += dy;
}

void plat_mouse_button(int down)
{
    s_mbtn = down;
    s_mlatch |= down;
}

/* the device now, in the block the game reads: the keyboard's 256 scan
 * codes, the mouse's movement and buttons (x y z, 4 buttons), the
 * joystick's axes, POVs at 0x20 and buttons at 0x30 */
void br_in_keys(uint8_t keys[256])
{
    plat_pump(0);
    memcpy(keys, g_plat_dik, 256);
}

/* the mouse now: lX, lY, lZ, 4 buttons -- the movement since the last read,
 * and a press that came and went in between still counts */
void br_in_mouse(uint8_t block[16])
{
    int32_t xyz[3];
    uint8_t b[4] = { 0, 0, 0, 0 };
    plat_pump(0);
    if (s_alive > 0) {
        int cx, cy;
        s_alive--;
        if (plat_game_cursor(&cx, &cy)) {
            s_mdx += s_ax - cx;
            s_mdy += s_ay - cy;
        }
    }
    xyz[0] = s_mdx;
    xyz[1] = s_mdy;
    xyz[2] = 0;
    b[0] = (s_mbtn | s_mlatch) ? 0x80 : 0;
    memcpy(block, xyz, 12);
    memcpy(block + 12, b, 4);
    s_mdx = s_mdy = 0;
    s_mlatch = 0;
}

/* a shake that is running: the time it ends, in the clock's milliseconds */
static uint32_t s_shake_end;

int br_in_can_rumble(void) { return host_pad_can_rumble(0); }

void br_in_rumble(uint32_t us)
{
    if (us == 0) {
        s_shake_end = 0;
        host_pad_rumble(0, 0);
        return;
    }
    s_shake_end = plat_time_ms() + (us + 999) / 1000;
    host_pad_rumble(0, 1);
}

/* the pad now, in the block the game reads: the axes, POVs at 0x20 and
 * buttons at 0x30 (a shake past its time is stopped here, as the game reads
 * the pad every frame) */
void br_in_pad(uint8_t *p, uint32_t n)
{
    host_pad g;
    float ax[3];
    uint32_t i;
    plat_pump(0);
    if (s_shake_end && (int32_t)(plat_time_ms() - s_shake_end) >= 0) {
        s_shake_end = 0;
        host_pad_rumble(0, 0);
    }
    pad_now(&g);
    ax[0] = g.x;
    ax[1] = g.y;
    ax[2] = g.z;
    memset(p, 0, n);
    for (i = 0; i < 3 && i * 4 + 4 <= n; i++) {
        float v = ax[i] < -1 ? -1 : ax[i] > 1 ? 1 : ax[i];
        int32_t w = (int32_t)lroundf((float)s_rmin[i] + (v + 1) * 0.5f * (float)(s_rmax[i] - s_rmin[i]));
        memcpy(p + i * 4, &w, 4);
    }
    for (i = 0; i < 4 && 0x20 + i * 4 + 4 <= n; i++) {
        uint32_t pov = i == 0 && g.pov >= 0 ? (uint32_t)g.pov : 0xFFFFFFFFu;
        memcpy(p + 0x20 + i * 4, &pov, 4);
    }
    for (i = 0; i < 16 && 0x30 + i < n; i++)
        p[0x30 + i] = (g.buttons >> i) & 1 ? 0x80 : 0;
}
