/* tyre.c -- tyre grip, skids and surface effects
 */
#include "tgr/common.h"
#include "tgr/car.h"

/* -- declarations -- */
float sqrtf(float param_1);
extern int D_8025E8FC;
extern int D_8025E900;
extern int D_8028C800;
#define SIGN(x) ((x) == 0.0f ? 0.0 : ((x) > 0 ? 1.0 : -1.0))
float BrWheelGroundProbe(BrBody *b, BrBody *w);
typedef struct { float v[3]; } BrTyreVec;
extern BrTyreVec D_802A4B94;            /* (0, 0, -1): the body's down axis */
short BrCollGridCellAcquire(float, float);
void BrMat3MulVecRows(float out[3], float m[4][4], float v[3]);
void BrMat4RotateVecT(float out[3], float m[4][4], float v[3]);
float BrCrPlaneDist(float *n, float d, float *p);
short BrCrTriContainsPoint(BrCollPlane *, float *);
void BrRbVelAtFlatPoint(float out[3], BrBody *b, BrBody *at);
/* -- end declarations -- */

/* WHAT IT DOES: The body's drag: a force of -110 times its velocity, and
 * -220 times it more while it moves faster than 4 with any wheel on
 * surface 4, unless the race mode is 3. */
/* @implements 0x8025E820 tgr BrTyreSkidCheck */
void BrTyreSkidCheck(BrBody *b, BrRbForce *f)
{
  int s0;
  int s1;
  int s2;
  int s3;
  float d[3];

  f->f[0] = b->st.vel.x * -110.0f;
  f->f[1] = b->st.vel.y * -110.0f;
  f->f[2] = b->st.vel.z * -110.0f;
  s0 = b->wheel[0]->surface;
  s1 = b->wheel[1]->surface;
  s2 = b->wheel[2]->surface;
  s3 = b->wheel[3]->surface;
  if (sqrtf(b->st.vel.x * b->st.vel.x + b->st.vel.y * b->st.vel.y + b->st.vel.z * b->st.vel.z) > 4.0f
      && D_8028C800 != 3 && (s0 == 4 || s1 == 4 || s2 == 4 || s3 == 4)) {
    d[0] = b->st.vel.x * -220.0f;
    d[1] = b->st.vel.y * -220.0f;
    d[2] = b->st.vel.z * -220.0f;
    f->f[0] += d[0];
    f->f[1] += d[1];
    f->f[2] += d[2];
  }
}

/* WHAT IT DOES: How far one wheel can drop before it meets the ground: its
 * mount point (height ignored) into the world by the body's matrix and the
 * body's down axis rotated the same way, then every plane of the grid cell
 * under that point within 2 of it is hit along that axis; the nearest hit
 * within 2 on an upward-facing plane (normal z above 0.2) whose triangle
 * contains it is recorded on the wheel (plane, surface byte, normal and
 * constant).  Returns the drop, or 100.  The PC twin is BrWheelGroundProbe.
 * The normal's dot product with the world point goes into its own variable
 * e before h; that coloured value keeps f12, and the normal's components
 * take f14, f16 and f18.
 * All three mount additions are written mount[k] = mount[k] + world[k]:
 * ugen picks a temporary by the slot it is stored to, so the loop's stores
 * also decide the registers at the entry. */
/* @implements 0x8025E96C tgr BrWheelGroundProbe */
float BrWheelGroundProbe(BrBody *b, BrBody *w)
{
  float mount[3];
  float world[3];
  BrCollPlane *pPl;
  float best;
  float t;
  float h;
  float d;
  int cell;
  int i;
  int n;
  float dir[3];
  float e;
  int x;                        /* x, pad: declared, never used; */
  BrTyreVec down;
  char pad[16];                 /* the frame holds them */

  down = D_802A4B94;
  best = 100.0f;
  mount[0] = w->st.pos.x;
  mount[1] = w->st.pos.y;
  mount[2] = 0.0f;
  BrMat3MulVecRows(world, b->m, mount);
  BrMat4RotateVecT(dir, b->m, down.v);
  w->hit = 0;
  cell = BrCollGridCellAcquire(world[0], world[1]);
  pPl = D_80379F80[cell];
  n = D_8037EA88[cell];
  for (i = 0; i < n; i++, pPl++) {
    d = BrCrPlaneDist(&pPl->n.x, pPl->d, world);
    if (d > -2.0 && d < 2.0) {
      t = pPl->n.x * dir[0] + pPl->n.y * dir[1] + pPl->n.z * dir[2];
      if ((t < 0.0f ? -t : t) > 0.001) {
        e = pPl->n.x * world[0] + pPl->n.y * world[1] + pPl->n.z * world[2];
        h = -(pPl->d + e) / t;
        mount[0] = dir[0] * h;
        mount[1] = dir[1] * h;
        mount[2] = dir[2] * h;
        mount[0] = mount[0] + world[0];
        mount[1] = mount[1] + world[1];
        mount[2] = mount[2] + world[2];
        if (h > -2.0 && h < 2.0 && h < best && pPl->n.z > 0.2 && BrCrTriContainsPoint(pPl, mount) != 0) {
          w->hit = pPl;
          w->surface = pPl->kind;
          best = h;
          w->plane[0] = pPl->n.x;
          w->plane[1] = pPl->n.y;
          w->plane[2] = pPl->n.z;
          w->plane[3] = pPl->d;
        }
      }
    }
  }
  return best;
}

/* WHAT IT DOES: The four wheels' spring loads: each wheel counts frames on
 * the ground (to 100); pushed in past 0.3999 it is taken as bottomed out
 * (count reset, depth -0.3); the compression past -0.3, never negative, is
 * squared (keeping its sign) and scaled by the body's spring rate.  A wheel
 * back on the ground after a frame off it flags a landing.  The bottom-out
 * test is -0.4 + 0.0001 (BrTyreDepthAll's clamp; the folded double differs
 * from a literal -0.3999 in its last bit).
 * One float d carries the depth through to the load (d *= SIGN(d) * d,
 * then the rate).  With a second variable for it, the constants were
 * constrained and took f2/f12 ahead of the sign temporaries.  The zero
 * stored into d is an int 0, so it shares its constant with SIGN's > 0,
 * apart from the 0.0f stores and tests.  The empty test on the count before
 * prev is read makes the count's load number ahead of prev, so it takes a2
 * and prev a3. */
/* @implements 0x8025EDBC tgr BrTyreSprings */
void BrTyreSprings(BrBody *b)
{
  BrRbForce *w;
  int i;
  BrBody *s;
  short prev;
  float d;

  w = b->forces;
  for (i = 0; i < 4; i++) {
    w->f[1] = w->f[0] = 0.0f;
    switch (i) {
    case 0:
      s = b->wheel[0];
      break;
    case 1:
      s = b->wheel[1];
      break;
    case 2:
      s = b->wheel[2];
      break;
    default:
      s = b->wheel[3];
      break;
    }
    if (s->ground) {             /* an empty check, compiled out */
    }
    prev = s->ground;
    d = s->depth;
    if (s->ground < 100) {
      s->ground++;
    }
    if (d <= -0.4 + 0.0001) {
      s->ground = 0;
      d = -0.3;
    }
    if (0.0 < d) {
      d = 0;
    }
    d = d - -0.3;
    if (d < 0.0f) {
      d = 0.0f;
    }
    d *= SIGN(d) * d;
    d *= b->spring;
    w->f[2] = d;
    w = w->next;
    if (s->ground != 0 && prev == 0) {
      b->landed = 0x80;
    }
  }
}

/* WHAT IT DOES: Work out each wheel's load for this step: for wheel i the
 * body's velocity at that wheel is taken, and a wheel on the ground whose
 * point is not moving down gets load z * x1bc; otherwise none. */
/* @implements 0x8025EF70 tgr BrTyreLoads */
void BrTyreLoads(BrBody *b)
{
  BrRbForce *w;
  int i;
  BrBody *s;
  float spare[3];                 /* unused: it only holds a stack slot */
  float v[3];
  float load;

  w = b->forces;
  for (i = 0; i < 4; i++) {
    w->f[1] = w->f[0] = 0.0f;
    switch (i) {
    case 0:
      BrRbVelAtFlatPoint(v, b, b->wheel[0]);
      s = b->wheel[0];
      break;
    case 1:
      BrRbVelAtFlatPoint(v, b, b->wheel[1]);
      s = b->wheel[1];
      break;
    case 2:
      BrRbVelAtFlatPoint(v, b, b->wheel[2]);
      s = b->wheel[2];
      break;
    default:
      BrRbVelAtFlatPoint(v, b, b->wheel[3]);
      s = b->wheel[3];
      break;
    }
    if (s->ground == 0) {
      load = 0.0f;
    } else if (v[2] < 0.0f) {
      load = 0.0f;
    } else {
      load = v[2] * b->damper;
    }
    w->f[2] = load;
    w = w->next;
  }
}

/* WHAT IT DOES: For each of the body's four wheels, take the negated
 * result of 0x8025E96C (asked with the body and that wheel), keep it at the
 * wheel's 0x1D8, and keep it held to [-0.4, 0] at the wheel's 0x80.  The
 * limits are double locals, set once before the loop. */
/* @implements 0x8025EC7C tgr BrTyreDepthAll */
void BrTyreDepthAll(BrBody *b)
{
  int i;
  double hi;
  BrBody *w;
  double lo;
  float f;

  hi = 0.0;
  lo = -0.4;
  for (i = 0; i < 4; i++) {
    switch (i) {
    case 0:
      w = b->wheel[0];
      break;
    case 1:
      w = b->wheel[1];
      break;
    case 2:
      w = b->wheel[2];
      break;
    case 3:
      w = b->wheel[3];
      break;
    }
    f = -BrWheelGroundProbe(b, w);
    w->depth = f;
    if (f > hi) {
      f = 0.0f;
    }
    if (f < lo) {
      w->st.pos.z = -0.4f;
    } else {
      w->st.pos.z = f;
    }
  }
}
