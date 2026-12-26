/* pace.c: the FPS cap (options.h, RM_OPT_FPSCAP).  The renderers show their frames
 * as the display takes them, which is the only pace without a cap (and none at all
 * where the graphics driver has been told not to wait for the display).  With one,
 * the game in front asks before it draws a frame whether one is due (rm_fps_due, or
 * rm_fps_wait where it has nothing else to do) and says when it has shown it: Boss
 * Rally's race between its ticks (BrRaceStep), so its ticks keep their time at any
 * cap, Top Gear Rally's menus between their frames (gfx/rcp.c, tgr_tween_present),
 * and both under the pause screen.  One game draws at a time. */
#include <stdint.h>

#include "host.h"
#include "options.h"

static volatile uint64_t s_next;        /* when the next frame is due */

int rm_fps_due(void)
{
    return rm_option(RM_OPT_FPSCAP) <= 0 || host_ticks_ns() >= s_next;
}

int rm_fps_wait(unsigned long long ns)
{
    uint64_t now = host_ticks_ns(), end = now + ns;
    if (rm_option(RM_OPT_FPSCAP) <= 0)
        return 1;
    for (;;) {
        uint64_t to = s_next < end ? s_next : end;
        if (now >= s_next)
            return 1;
        if (now >= end)
            return 0;
        if (to - now > 2000000u)        /* to within a millisecond, then waited out exactly (os/thread.c's way) */
            host_sleep_ms((uint32_t)((to - now) / 1000000u) - 1);
        now = host_ticks_ns();
    }
}

void rm_fps_shown(void)
{
    int cap = rm_option(RM_OPT_FPSCAP);
    uint64_t now, period;
    if (cap <= 0)
        return;
    now = host_ticks_ns();
    period = 1000000000u / (uint64_t)cap;
    s_next += period;                   /* (counted from when it was due, so that the average is the cap) */
    if (s_next + period < now || s_next > now + period)
        s_next = now + period;          /* a frame that took its time, or another cap: from here */
}
