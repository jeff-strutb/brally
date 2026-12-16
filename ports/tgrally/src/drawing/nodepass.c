/* nodepass.c -- walking the scene tree
 */
#include "tgr/common.h"
#include "tgr/track.h"

/* -- declarations -- */
/* the scene tree is the track's path segments: child is the segment's next,
 * next its alternative; a node's kind is its y0 */
typedef BrPathSeg BrNode;
void BrNodeMarkPass(BrNode *n);
void BrNodeClearMarkPass(BrNode *n);
extern int D_8028B940;
/* -- end declarations -- */

/* WHAT IT DOES: Walk the scene tree once, stamping each node and applying
 * the per-mode fix-up, then walk it again taking the stamps off so the tree
 * is ready for the next pass. */
/* @implements 0x80255CA0 tgr BrScenePassRun */
void BrScenePassRun(void)
{
  BrNodeMarkPass(tgr_track.path);
  BrNodeClearMarkPass(tgr_track.path);
}

/* WHAT IT DOES: Walk the scene tree, stamping each node not yet visited
 * (and not marked skip) before descending into its children; on tracks 3
 * and 8 nodes of kind 2 are turned into kind 0 on the way. */
/* @implements 0x80255BA0 tgr BrNodeMarkPass */
void BrNodeMarkPass(BrNode *n)
{
  while (n != 0) {
    if (!(n->flags & 0x8000) && !(n->flags & 1)) {
      n->flags |= 0x8000;
      if (n->y0 == 2 && (D_8028B940 == 3 || D_8028B940 == 8)) {
        n->y0 = 0;
      }
      BrNodeMarkPass(n->next);
    }
    n = n->alt;
  }
}


/* WHAT IT DOES: Walk the scene tree taking off every visit stamp the
 * marking pass left, ready for the next walk. */
/* @implements 0x80255C50 tgr BrNodeClearMarkPass */
void BrNodeClearMarkPass(BrNode *n)
{
  while (n != 0) {
    if (n->flags & 0x8000) {
      n->flags &= 0x7fff;
      BrNodeClearMarkPass(n->next);
    }
    n = n->alt;
  }
}

