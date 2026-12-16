/* coll.h -- the collision triangle cache and the contact list.
 *
 * The cache holds the planes of the triangles of the four grid cells the
 * physics last asked for (BrCollGridCellAcquire fills a slot of 150 from the
 * track's triangles; tricache.c recycles the slots).  A plane keeps its
 * corners as pointers to the track's vertices.  A wheel's contact is a
 * pointer to a plane in the cache, and the contact list the car-to-track
 * collision builds is a list of such pointers.
 */
#ifndef TGR_COLL_H
#define TGR_COLL_H
#include "tgr/vec.h"
#include "tgr/track.h"

extern BrCollPlane D_80379F80[4][150];    /* each slot's planes */
extern unsigned short D_8037EA88[];     /* and how many */

typedef struct BrCrNode {       /* a node of the contact list */
    BrCollPlane *plane;
    struct BrCrNode *next;
} BrCrNode;
extern BrCrNode D_80379940[200];        /* the contact-list nodes (200: 50 records of four) */

#endif
