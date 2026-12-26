/* rm_snap.h -- Remastered: the grid a projected vertex is rounded to.  Not in
 * the original.
 *
 * The original rounds every vertex to a quarter of a pixel of its 640 x 480
 * picture, the Voodoo's own resolution.  Drawn at a modern window's size that
 * is most of a pixel: where a track piece's edge runs past a corner of the
 * next one, the corner is moved off the edge and a hairline of the black
 * behind shows between the two, across the road and the ground beside it.  Here the grid is
 * 1/256 of a pixel, finer than any window shows; what stood on a quarter of a
 * pixel (the 2D pictures) still does.  Every projection rounds alike, so a
 * corner shared by a whole triangle and a clipped one stays one corner. */
#ifndef RM_SNAP_H
#define RM_SNAP_H

#define RM_SNAP      256.0f
#define RM_SNAP_INV  (1.0f / 256.0f)

#endif
