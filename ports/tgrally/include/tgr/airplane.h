/* airplane.h -- the airplane some tracks fly over the course (D_8026FF64):
 * its track object, the trigger that sends it, and the path it follows.
 */
#ifndef TGR_AIRPLANE_H
#define TGR_AIRPLANE_H

#include "tgr/vec.h"
#include "tgr/track.h"

typedef struct BrAirplane {
    int obj;                    /* its track object, 0 for none */
    int trigger;                /* the trigger that sends it */
    int lap;                    /* on this lap */
    int sent;                   /* it has been sent */
    int point;                  /* the path point it is past */
    int count;                  /* path points */
    float scale;
    const BrVec3be *left;       /* its path, the left and right edges, as the track holds them */
    const BrVec3be *right;
    float dist;                 /* distance along the current path segment */
    float segLen;               /* the segment's length */
    BrVec3 prev;                /* the previous, current and next segment directions */
    BrVec3 dir;
    BrVec3 next;
} BrAirplane;

extern BrAirplane D_8026FF64;

#endif
