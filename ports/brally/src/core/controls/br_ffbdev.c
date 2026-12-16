/* br_ffbdev.c -- controls: finding the player's wheel or joystick.
 *
 * BrFfbInit (glide 0x100724C0, d3d 0x100791D0) decides which controller the
 * game uses and gets it ready: a pad that can rumble when force feedback is
 * wanted, else any pad; either way both axes are set to the range the game
 * expects.  It only does the work once no matter how many times it is called.
 */

#include "slice1_10.h"   /* br_globals: its objects */
#include "slice3_42.h"   /* br_globals: its objects */
#include <string.h>

#include "br_match.h"

/* 0x100791D0 */
/* WHAT IT DOES: finds the player's wheel or joystick and gets it ready. It
 * looks first for one that can do force feedback (rumble), and if it finds
 * one it marks force feedback available; failing that it settles for any
 * controller at all.  Then it sets both axes to the range the game expects.
 * It only does the work once no matter how many times it is called. */
/* @implements 0x100724C0 d3d BrFfbInit */
int32_t BrFfbInit(void)
{
    int32_t ret;

    ret = (*(int32_t *)&g_BrCtrlCfg.active);
    if (ret != 0) {
        g_brFfb.initCount += 1;
        if (g_brFfb.initCount == 1) {
            if ((*(int32_t *)&DAT_10b71540) != 0 && br_in_can_rumble()) {
                (*(int32_t *)&DAT_118eeed4) = 1;
            } else {
                (*(int32_t *)&DAT_118eeed4) = 0;
            }
            g_brFfb.joystick = br_in_have(BR_IN_PAD);
            if (g_brFfb.joystick == 0) {
                return 0;
            }

            /* both axes: range +-0x80 */
            br_in_pad_range(0, -0x80, 0x80);
            br_in_pad_range(1, -0x80, 0x80);
            ret = (*(int32_t *)&g_BrCtrlCfg.active);
        }
    }
    return ret;
}
