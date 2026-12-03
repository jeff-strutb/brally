/* rm_view.h -- Remastered: how far a race view sees (the app's pause screen,
 * View Distance; BR_FLAG_VIEW_UNLIMITED).  Not in the original.
 *
 * The original cuts every view off at a fixed distance (DAT_100aa040, 400;
 * a split view 0.65 of it, the mirror 0.2 for its culling and 0.3 for its
 * lens): the camera's culling wedge (BrCamFrustumBuild, BrSpanBuildHull)
 * reaches no further, and the far plane (BrCamMatrixSetup) clips there, so
 * a landmark appears all at once as the wedge reaches it.  Remastered sets
 * one distance for every view, split screens and the mirror alike: the one
 * chosen on the pause screen, or by default the track's own (flags.c, a
 * table by track: past it a track's far pieces, built never to be seen,
 * hang over the sky).  The fog is the game's own either way: Glide's table
 * by distance, not by the far plane. */
#ifndef RM_VIEW_H
#define RM_VIEW_H

#include "br_flags.h"

#define RM_VIEW_SKY 4096.0f             /* past every distance: the sky (drawn at w 65536) */

void rm_view_track(const char *file);   /* flags.c: at a track's load, its file's name (its distance) */
int  rm_view_dist(void);                /* flags.c: the distance now: the pause screen's, else the track's */

/* the view's far distance: the game's, or Remastered's (above) */
static inline float rm_view_far(float far_)
{
    return plat_flag(BR_FLAG_VIEW_UNLIMITED) ? (float)rm_view_dist() : far_;
}

#endif
