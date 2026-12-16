/* br_dicmd.c -- controls: the shake the wheel gives.
 *
 * BrFfbCommitDuration sends the chosen shake length to the pad's rumble. */

#include "slice3_42.h"   /* br_globals: its objects */
#include <string.h>

#include "br_match.h"
#include "slice1_10.h"

/* 0x10078ED0 */
/* WHAT IT DOES: actually delivers the shake -- it tells the pad to rumble for
 * the length that was chosen above, which is what the player feels on a bump
 * or a collision. */
/* @implements 0x10078ED0 d3d BrFfbCommitDuration */
void BrFfbCommitDuration(void)
{
    if ((*(int32_t *)&g_BrCtrlCfg.active) != 1 && (*(int32_t *)&g_BrCtrlCfg.active) != 2) {
        return;
    }
    if ((*(int32_t *)&DAT_10b71540) == 0) {
        return;
    }
    if ((*(int32_t *)&DAT_118eeed4) == 0) {
        return;
    }
    if ((*(int *)&DAT_105ccb68[8]) != 0) {
        return;
    }
    br_in_rumble((uint32_t)g_br0BD438);
}
