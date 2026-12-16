/* ghoststep.c -- stepping a race entity: a car's fade and control call, or
 * a carless entity (the ghost) along its recorded route
 */
#include "tgr/common.h"
#include "tgr/car.h"
#include "tgr/mixer.h"

/* -- declarations -- */
#include "tgr/track.h"
extern int D_8026FF08;                  /* players */
extern int D_8026FF10;                  /* set: silence the channels and stop */
extern int D_8026FF18;                  /* game mode */
extern float D_8028AAD8;                /* the frame time */
extern float D_802A9D54;
extern float D_802A9D58;
#define D_80025C70 TGR_PTR(BrPathSeg *, D_80025C00.path)
extern BrCar D_8031B760[];
extern BrPathSeg *D_8028B824;             /* the path walk's route and point */
extern int D_8028B828;
extern BrVec3 D_8031B750;               /* and position */
float BrVec3Length(BrVec3 *v);
void BrPathWalk(BrPathSeg *route, int pt, float t, float step);
void BrVec3Sub(BrVec3 *pOut, BrVec3 *pA, BrVec3 *pB);
void BrVec3ScaleBy(BrVec3 *v, float s);
#define VEC3_COPY(d, s)                                                 \
{                                                                       \
  float *_d = (float *)(d);                                             \
  float *_s = (float *)(s);                                             \
                                                                        \
  _d[0] = _s[0];                                                        \
  _d[1] = _s[1];                                                        \
  _d[2] = _s[2];                                                        \
}
/* -- end declarations -- */

/* WHAT IT DOES: Step one race entity for the frame. An AI car outside mode
 * 5 has its pad cleared first; the silence flag clears five sound
 * channels and stops. A car held at the start keeps its pad pressed and
 * runs its control function; a finished car brakes (in a race it fades
 * out over a second), saves its position and runs its control; a racing car fades back in,
 * saves its position, runs its control and accumulates its distance. An
 * entity with no car walks its route: the fraction along the current
 * segment where its distance falls, advanced by the watched car's speed (or
 * a fixed step), then takes the walk's route, point and position, derives
 * its velocity and runs the timing gates.
 * The position saves read both addresses through e->car, so the store
 * through one may change the other and each load is stored before the
 * next.  The held-at-start arm keeps its own car and control locals; the
 * path fraction is built up in place in a local of the carless arm. */
/* @implements 0x8022C9FC tgr BrGhostPlaybackStep */
void BrGhostPlaybackStep(BrRaceEnt *e)
{
  BrCar *car;
  unsigned int flags;
  void (*ctl)(BrCar *);

  if (e->car != 0 && e->car->xed8 == BrCtlAi && D_8026FF18 != 5) {
    e->car->pad->pressed &= 0xF000000;
    e->car->pad->axis[2] = 0;
  }
  if (D_8026FF10 != 0) {
    D_802A4920[0].rate = 0;
    D_802A4920[0].baseVol = 0;
    D_802A4920[1].rate = 0;
    D_802A4920[1].baseVol = 0;
    D_802A4920[2].rate = 0;
    D_802A4920[2].baseVol = 0;
    D_802A4920[3].rate = 0;
    D_802A4920[3].baseVol = 0;
    D_802A4920[4].rate = 0;
    D_802A4920[4].baseVol = 0;
    return;
  }
  flags = e->flags;
  if (flags & 1) {
    if (e->car != 0) {
      BrCar *car;
      void (*ctl)(BrCar *);

      e->car->pad->pressed |= 0x40000;
      e->car->xe40 = 0;
      VEC3_COPY(&e->car->posPrev, e->car->mtx0[3]);
      car = e->car;
      ctl = car->xed8;
      if (ctl != 0) {
        ctl(car);
      }
      e->car->xe40 = 0;
    }
  } else if (flags & 2) {
    if (e->car != 0) {
      if (D_8026FF18 != 0 || e->slot < D_8026FF08) {
        e->car->pad->pressed = 0xC0000;
        e->car->pad->steer = -0x7F;
        e->car->pad->axis[2] = -1.0f;
      }
      if (D_8026FF18 == 0 && e->slot >= D_8026FF08) {
        e->car->colour[3] = 2;
        e->car->x2064 -= D_8028AAD8;
        if (e->car->x2064 < 0.0f) {
          e->car->x2064 = 0.0f;
        }
      }
      VEC3_COPY(&e->car->posPrev, e->car->mtx0[3]);
      car = e->car;
      ctl = car->xed8;
      if (ctl != 0) {
        ctl(car);
      }
    }
  } else if (e->car != 0) {
    if (e->car->colour[3] == 2) {
      e->car->x2064 += D_8028AAD8 * D_802A9D54;
      if (D_8026FF18 == 2 && e->slot != 0) {
        if (e->car->x2064 > 0.375f) {
          e->car->x2064 = 0.375f;
        }
      } else if (e->car->x2064 >= 1.0f) {
        e->car->x2064 = 1.0f;
        e->car->colour[3] = 0;
      }
    }
    VEC3_COPY(&e->car->posPrev, e->car->mtx0[3]);
    car = e->car;
    ctl = car->xed8;
    if (ctl != 0) {
      ctl(car);
    }
    e->car->xfe4[1] += e->car->xfe4[0] * D_8028AAD8;
  } else {
    float t;

    e->posPrev.x = e->pos.x;
    e->posPrev.y = e->pos.y;
    e->posPrev.z = e->pos.z;
    t = D_80025C70->pt[0].dist * (e->lapCount + 1) - e->progress;
    t -= e->route->pt[e->pt + 1].dist;
    t /= e->route->pt[e->pt].dist - e->route->pt[e->pt + 1].dist;
    if (D_8031B760[D_8026FF08 + e->group].link != 0) {
      BrPathWalk(e->route, e->pt, t, BrVec3Length(&D_8031B760[D_8026FF08 + e->group].velfd8) * D_8028AAD8);
      e->progress += BrVec3Length(&D_8031B760[D_8026FF08 + e->group].velfd8) * D_8028AAD8;
    } else {
      BrPathWalk(e->route, e->pt, t, 2.22f);
      e->progress = e->progress + D_802A9D58;
    }
    e->route = D_8028B824;
    e->pt = D_8028B828;
    VEC3_COPY(&e->pos, &D_8031B750);
    BrVec3Sub(&e->vel, &e->pos, &e->posPrev);
    BrVec3ScaleBy(&e->vel, 1.0f / D_8028AAD8);
    BrRaceGateStep(e);
  }
}
