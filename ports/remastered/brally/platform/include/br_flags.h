/* br_flags.h: Remastered's switches in Boss Rally (flags.c).
 *
 * Each place where Top Gear Rally Remastered draws Boss Rally's races in a way
 * the original could not is one switch here, on until the app's Remaster
 * Options set it (ports/remastered/platform/options.c, through br_flag_set);
 * BR_FLAG_<NAME>=0|1 sets one at start (checks), e.g. BR_FLAG_ANY_ASPECT=0. */
#ifndef BR_FLAGS_H
#define BR_FLAGS_H

#ifdef __cplusplus
extern "C" {
#endif

enum br_flag {
    /* any window shape: the race fills the window, its camera widened (wider
     * than 4:3 sees more to the sides, taller sees more above and below) and
     * the HUD kept at its own shape at its edges. Off: the original's 4:3
     * picture, letterboxed or pillarboxed. */
    BR_FLAG_ANY_ASPECT,
    /* View Distance (rm_view.h): every view's far distance, split screens'
     * and the mirror's too, the one the app sets (br_view_set) or the
     * track's own. Off: the original's distances. */
    BR_FLAG_VIEW_UNLIMITED,
    BR_FLAG_COUNT
};

int  plat_flag(int flag);               /* flags.c: 1 when on */
void br_flag_set(int flag, int on);     /* the app's: on or off, now */
void br_view_set(int dist);             /* the app's View Distance: that distance, or 0 the track's (rm_view.h) */

#ifdef __cplusplus
}
#endif
#endif
