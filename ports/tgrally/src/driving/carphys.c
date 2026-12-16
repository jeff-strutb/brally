/* carphys.c -- the car's physical state
 */
#include "tgr/common.h"
#include "tgr/car.h"

/* -- declarations -- */
void BrMatToQuat(float *param_1, float *param_2);
void BrQuatToMat(float m[4][4], BrRbState *st);
void guRotateF(float m[4][4], float a, float x, float y, float z);
void guMtxCatF(float m[4][4], float n[4][4], float r[4][4]);
void BrMat3MulVecRows(float out[3], float m[4][4], float v[3]);
void BrPerfMark(int bar, int r, int g, int b, int a);
void BrTyreSprings(BrBody *body);
void BrWheelTyre(BrBody *body, BrBody *wheel, float *grip, unsigned char *slip, float dt);
void BrRbForcesClear(BrBody *body);
void BrRbIntegrate(BrRbState *state, BrBody *body, float dt);
void BrCarAxleGrip(BrBody *body, float dt, float *gripF, float *gripR, unsigned char *slipF, unsigned char *slipR);
void BrRbQuatDerivative(BrRbState *state);
void BrTyreSkidCheck(BrBody *body, BrRbForce *force);
void BrTyreLoads(BrBody *body);
void BrCarPhysAdvance(BrBody *body);
void BrTyreDepthAll(BrBody *body);
/* The physics step: two video frames, 1/30 s, or 1/25 s in Europe (PAL);
 * the steering rate per step scales with it. */
#if TGR_REGION_EUR
#define FRAME_DT 0.04f
#define STEER_RATE 0.008333333f
#else
#define FRAME_DT 0.033333335f
#define STEER_RATE 0.01f
#endif
void BrRbBodyInit(BrBody *body);
void BrRbSetParams(BrRbForce *force, float fx, float fy, float fz, float rx, float ry, float rz, int frame);
/* -- end declarations -- */

/* WHAT IT DOES: Place a car at a new position: copies the 4x4 placement
 * matrix into the car, sets its position and velocity from it and rebuilds
 * the car's orientation. */
/* @implements 0x80220150 tgr BrCarPlaceAt */
void BrCarPlaceAt(BrCar *car, float mtx[4][4])
{
  float x;
  float y;
  float z;
  float w;

  memcpy(car->mtx0, mtx, 0x40);
  BrMatToQuat(&mtx[0][0], car->body.st.q);
  x = car->body.st.q[0];
  y = car->body.st.q[1];
  z = car->body.st.q[2];
  w = car->body.st.q[3];
  car->body.stA.q[0] = car->body.stB.q[0] = x;
  car->body.stA.q[1] = car->body.stB.q[1] = y;
  car->body.stA.q[2] = car->body.stB.q[2] = z;
  car->body.stA.q[3] = car->body.stB.q[3] = w;
  BrQuatToMat(car->body.m, &car->body.st);
}


/* WHAT IT DOES: Advance one car's rigid-body physics by a frame: hang the
 * wheel force lists off the body and zero them, run the force generators
 * (springs, the four tyre passes at most once a frame, drive, skid, loads),
 * integrate the body's velocity and orientation into a scratch copy and the
 * live state with a sign-change damper between them, advance the car, keep
 * the suspension depths, and rebuild each wheel's matrix.  Ported from the
 * PC twin (BrCarPhysStep); tmp and u are declared and unused (the ROM frame
 * keeps their slots). */
/* @implements 0x80221940 tgr BrCarPhysStep */
void BrCarPhysStep(BrCar *car)
{
  BrRbState tmp;
  short i;
  int u[2];
  BrBody *body = &car->body;
  int w;

  BrPerfMark(0, 0x80, 0x80, 0, 0xFF);
  body->forces = &car->force[0];
  body->wheel[0]->forces = &car->force[12];
  body->wheel[1]->forces = &car->force[14];
  body->wheel[2]->forces = &car->force[13];
  body->wheel[3]->forces = &car->force[15];
  for (w = 0; w < 4; w++) {
    body->wheel[w]->forces->f[0] = 0.0f;
    body->wheel[w]->forces->f[1] = 0.0f;
    body->wheel[w]->forces->f[2] = 0.0f;
  }
  BrTyreSprings(body);
  if (car->first == 0) {
    car->gripF = 0.0f;
    car->gripR = 0.0f;
    car->slipF = 0;
    BrWheelTyre(body, body->wheel[0], &car->gripF, &car->slipF, FRAME_DT);
    BrWheelTyre(body, body->wheel[1], &car->gripF, &car->slipF, FRAME_DT);
    BrWheelTyre(body, body->wheel[2], &car->gripR, &car->slipR, FRAME_DT);
    BrWheelTyre(body, body->wheel[3], &car->gripR, &car->slipR, FRAME_DT);
  }
  car->first = 0;
  body->force[0] = 0.0f;
  body->force[1] = 0.0f;
  body->force[2] = 0.0f;
  body->torque[0] = 0.0f;
  body->torque[1] = 0.0f;
  body->torque[2] = 0.0f;
  BrRbForcesClear(body);
  BrRbIntegrate(&body->st, body, FRAME_DT);
  BrCarAxleGrip(body, FRAME_DT, &car->gripF, &car->gripR, &car->slipF, &car->slipR);
  BrRbQuatDerivative(&body->st);
  body->forces = &car->force[4];
  body->wheel[0]->forces = 0;
  body->wheel[2]->forces = 0;
  body->wheel[1]->forces = 0;
  body->wheel[3]->forces = 0;
  BrTyreSkidCheck(body, &car->force[11]);
  BrTyreLoads(body);
  body->force[0] = 0.0f;
  body->force[1] = 0.0f;
  body->force[2] = 0.0f;
  body->torque[0] = 0.0f;
  body->torque[1] = 0.0f;
  body->torque[2] = 0.0f;
  BrRbForcesClear(body);
  body->stB = body->st;
  BrRbIntegrate(&body->stB, body, FRAME_DT);
  for (i = 0; i < 3; i++) {
    if (((&body->st.angVel.x)[i] == 0.0f ? 0.0f : ((&body->st.angVel.x)[i] > 0.0f ? 1.0f : -1.0f)) !=
        ((&body->stB.angVel.x)[i] == 0.0f ? 0.0f : ((&body->stB.angVel.x)[i] > 0.0f ? 1.0f : -1.0f))) {
      (&body->st.angVel.x)[i] = 0.0f;
    } else {
      (&body->st.angVel.x)[i] = (&body->stB.angVel.x)[i];
    }
    if (((&body->st.vel.x)[i] == 0.0f ? 0.0f : ((&body->st.vel.x)[i] > 0.0f ? 1.0f : -1.0f)) !=
        ((&body->stB.vel.x)[i] == 0.0f ? 0.0f : ((&body->stB.vel.x)[i] > 0.0f ? 1.0f : -1.0f))) {
      (&body->st.vel.x)[i] = 0.0f;
    } else {
      (&body->st.vel.x)[i] = (&body->stB.vel.x)[i];
    }
  }
  body->stA = body->st;
  BrRbQuatDerivative(&body->stA);
  BrRbQuatDerivative(&body->stA);
  BrCarPhysAdvance(body);
  body->st = body->stB;
  BrTyreDepthAll(body);
  BrQuatToMat(body->wheel[0]->m, &body->wheel[0]->st);
  BrQuatToMat(body->wheel[1]->m, &body->wheel[1]->st);
  BrQuatToMat(body->wheel[2]->m, &body->wheel[2]->st);
  BrQuatToMat(body->wheel[3]->m, &body->wheel[3]->st);
  BrPerfMark(0, 0, 0x80, 0, 0xFF);
}

/* -- declarations: BrCarDriveInput -- */
#include "tgr/pad.h"
extern float D_8028B720;                /* this frame's steering lock, degrees */
extern float D_8028B724;                /* the steering slew per frame */
extern float D_8028B728;                /* the lock at the centre of the stick */
extern float D_8028B72C;                /* lock lost at 90 forward */
extern short D_8028B730;
extern int D_8026FF18;                  /* game mode */
float sqrtf(float x);
void BrMat4RotateVec(float out[3], float m[4][4], BrVec3 *v);
/* -- end declarations -- */

#define SGN(x) ((x) == 0.0f ? 0.0f : ((x) > 0.0f ? 1.0f : -1.0f))

/* WHAT IT DOES: Turn a car's pad into its drive inputs for the frame.  A
 * steering wheel sets the wheel angle straight from the wheel (a 7/8 power
 * curve, 10 degrees of lock).  A stick is dead-zoned and gives a steering
 * target within a lock that narrows with forward speed (the handling mode
 * picks the lock, its fall-off and the slew rate); past three quarters it
 * is full lock, and in between the lock also narrows with the car's speed
 * when the mode allows; the wheel angle then slews towards the target, at
 * once back through the centre.  Then the gearbox (automatic on the
 * engine speed, or the gear buttons), the engine force from the torque
 * curve (in two-player arcade the car behind gets up to 30 more), and the
 * engine speed from the driven wheels' spin through the gear ratio (or
 * revved freely in neutral), clamped and slewed by at most 400; the
 * handbrake sets the brake force.  The PC twin is BrCtlInputApply (a
 * different tuning of the same idea). */
/* @implements 0x80222050 tgr BrCarDriveInput */
void BrCarDriveInput(BrCar *car)
{
  float rate;
  float s;
  float t;
  float a;
  float sp;
  float lim;
  float v[3];
  float x;
  float lo;
  float tgt;
  int ctlt;
  float old;
  unsigned int flags;
  short k;
  int g;

  s = car->pad->axis[2];
  if (car->pad->layout == 4) {
    a = s < 0.0f ? -s : s;
    car->xdf0 = -(SGN(s) * sqrtf(sqrtf(a) * sqrtf(sqrtf(a) * a))) * 10.0f * 3.1415927f / 180.0f;
  } else {
    if (0.0f < s) {
      s = s - 0.07f;
      if (s < 0.0f) {
        s = 0;
      }
    } else {
      s = s + 0.07f;
      if (0.0f < s) {
        s = 0;
      }
    }
    sp = car->xfe4[0];
    sqrtf(car->body.st.vel.z * car->body.st.vel.z + (car->body.st.vel.x * car->body.st.vel.x + car->body.st.vel.y * car->body.st.vel.y));
    BrMat4RotateVec(v, car->body.m, &car->body.st.vel);
    t = v[0];
    if (t < 10.0f) {
      t = 10.0f;
    }
    if (70.0f < t) {
      t = 70.0f;
    }
    if (sp < 140.0f) {
      sp = 140.0f;
    }
    if (340.0f < sp) {
      sp = 340.0f;
    }
    sp -= 140.0f;
    k = 1;
    switch (car->xe68) {
    case 0:
      D_8028B720 = 14.0f;
      D_8028B724 = STEER_RATE;
      D_8028B728 = 6.0f;
      D_8028B72C = 10.0f;
      D_8028B730 = 0;
      k = D_8028B730;
      x = D_8028B728;
      break;
    case 1:
      D_8028B720 = 14.0f;
      D_8028B724 = STEER_RATE;
      D_8028B728 = 6.0f;
      D_8028B72C = 10.0f;
      D_8028B730 = 0;
      k = D_8028B730;
      x = 3.0f;
      break;
    case 2:
      D_8028B720 = 17.0f;
      D_8028B724 = 0.1f;
      D_8028B728 = 16.0f;
      D_8028B72C = 14.0f;
      D_8028B730 = 0;
      k = D_8028B730;
      x = D_8028B728;
      break;
    }
    rate = D_8028B724;
    lim = D_8028B720 - t / 90.0f * D_8028B72C;
    if ((s < 0.0f ? -s : s) < 0.001f) {
      tgt = 0.0f;
      t = lim * 3.1415927f / 180.0f;
      lo = -lim * 3.1415927f / 180.0f;
    } else if (s < -0.75f) {
      t = lim * 3.1415927f / 180.0f;
      lo = -lim * 3.1415927f / 180.0f;
      tgt = t;
    } else if (0.75f < s) {
      lo = -lim * 3.1415927f / 180.0f;
      t = lim * 3.1415927f / 180.0f;
      tgt = lo;
    } else {
      x = x - k * (x / 2) * (sp / 200.0f);
      tgt = -s * (x * 3.1415927f / 180.0f);
      t = lim * 3.1415927f / 180.0f;
      lo = -lim * 3.1415927f / 180.0f;
    }
    if (t < tgt) {
      tgt = t;
    }
    if (tgt < lo) {
      tgt = lo;
    }
    k = SGN(tgt) != SGN(car->xdf0) || (0.0f < car->xdf0 && tgt < car->xdf0) || (car->xdf0 < 0.0f && car->xdf0 < tgt);
    if (car->xdf0 == 0.0f) {
      k = 0;
      car->steerDir = 0;
    }
    g = tgt < car->xdf0;
    ctlt = car->xdf0 < tgt;
    if (g && car->steerDir < 0) {
      k = 1;
    }
    if (ctlt && car->steerDir > 0) {
      k = 1;
    }
    if (k) {
      car->steerDir = g ? -1 : 1;
      rate = 1.0f;
      if (SGN(car->xdf0) != SGN(tgt)) {
        tgt = 0.0f;
      }
    } else {
      car->steerDir = 0;
    }
    if ((car->xdf0 < tgt ? -(car->xdf0 - tgt) : car->xdf0 - tgt) < rate) {
      car->xdf0 = tgt;
    } else if (tgt < car->xdf0) {
      car->xdf0 = car->xdf0 - rate;
    } else {
      car->xdf0 = car->xdf0 + rate;
    }
  }
  old = car->xdf4;
  if (car->xdf4 < 800.0f) {
    car->xdf4 = 800.0f;
  }
  if (car->xe30 != 0) {
    g = car->xe40;
    if (g >= 2 && car->xdf4 < 4000.0f) {
      car->xe40 = g - 1;
    } else if (g < car->xe28[0] && 6000.0f < car->xdf4 && !(car->pad->pressed & 0x20000)) {
      car->xe40 = g + 1;
    }
    flags = car->pad->pressed;
  } else if (car->xe40 > 0 && (car->pad->pressed & 0x200000)) {
    BrPadConsume(car->pad, 0x200000);
    car->xe40--;
    flags = car->pad->pressed;
  } else {
    flags = car->pad->pressed;
    if (car->xe40 < car->xe28[0] && (flags & 0x100000) && !(flags & 0x20000)) {
      BrPadConsume(car->pad, 0x100000);
      car->xe40++;
      flags = car->pad->pressed;
    }
  }
  lo = 0.0f;
  if (D_8026FF18 == 1 && car->xfac == 1) {
    a = (D_8031B760[car->slot ^ 1].xfa8 < car->xfa8 ? -(D_8031B760[car->slot ^ 1].xfa8 - car->xfa8)
                                                    : D_8031B760[car->slot ^ 1].xfa8 - car->xfa8) * 0.5f;
    lo = a - 18.0f;
    if (a < 18.0f) {
      lo = 0.0f;
    } else if (30.0f < lo) {
      lo = 30.0f;
    }
  }
  t = car->xe14 * car->xdf4 * car->xdf4 * car->xdf4 + car->xe18 * car->xdf4 * car->xdf4 +
      car->xe1c * car->xdf4 + car->xe20 + lo;
  if (car->xe30 == 0) {
    t = t * 1.03;
  }
  if (!(flags & 0x10000)) {
    t = 0.0f;
  }
  g = 0;
  car->xe38 = t * 7.0f;
  if (car->link->flags & 1) {
    car->xe40 = 0;
  } else {
    g = car->xe40;
    if (g == 0) {
      car->xe40 = 1;
      g = 1;
    }
  }
  if (g != 0) {
    car->xdf4 = (-(car->wheelBody[2].spin / 6.2831855f) * 60.0f * car->xe24) * car->xdf8[g];
  } else {
    if (car->pad->pressed & 0x10000) {
      car->xdf4 += 300.0f;
    } else {
      car->xdf4 -= 200.0f;
    }
    car->xe38 = 0.0f;
  }
  if (car->xdf4 < 0.0f) {
    car->xdf4 = -car->xdf4;
  }
  if (car->xdf4 < 900.0f) {
    car->xdf4 = 900.0f;
  }
  if (8000.0f < car->xdf4) {
    car->xdf4 = 8000.0f;
  }
  lim = car->xdf4 - old;
  if (400.0f < (lim < 0.0f ? -lim : lim)) {
    lim = SGN(lim) * 400.0f;
  }
  car->xdf4 = old + lim;
  car->xe3c = 0;
  if (car->pad->pressed & 0x40000) {
    car->xe3c = -140000.0f;
  }
}

#undef SGN

/* WHAT IT DOES: Set up a car's rigid bodies for a race: the chassis (a
 * 3.5 by 2 by 1.5 box of 1000 at 2 up, level, with its spring set from the
 * car's class and its damper), each wheel (a fixed body at its mount from
 * the model, 0.1 down, the right side mirrored) and the force lists (the
 * four corners then weight, a drag list, the wheels' tyre nodes on shared
 * weight nodes); the tyre pass is skipped on the first frame.  The PC
 * twin is BrCarPhysInit (a port-side reconstruction).
 * The wheel bodies' x1d8/x1c4 and the two trailing fields are cleared
 * with an integer 0 (a second zero constant, which leaves f22 free for the
 * 2.0 across the chassis init); each wheel sets pos[2] right after its
 * mount position; the link stores follow the ROM's order. */
/* @implements 0x80222D54 tgr BrCarPhysInit */
void BrCarPhysInit(BrCar *car)
{
  BrBody *body = &car->body;
  /* the wheels, in the order the game keeps them: front left, right, rear left, right */
  BrBody *wheel[4] = { &car->wheelBody[0], &car->wheelBody[2], &car->wheelBody[1], &car->wheelBody[3] };
  const float *front = 0;
  const float *rear = 0;
  int i;

  car->first = 1;
  car->xe40 = 0;
  car->xdf0 = 0.0f;
  car->xdf4 = 0.0f;
  if (car->model != 0) {
    front = car->model->mount[2];
    rear = car->model->mount[1];
    body->shape = 1;
    body->h = 2.0f;
    body->mass = 1000.0f;
    body->w = 3.5f;
    body->d = 1.5f;
    BrRbBodyInit(body);
    body->st.pos.x = 0.0f;
    body->st.pos.y = 0.0f;
    body->st.pos.z = 2.0f;
    body->st.vel.x = 0.0f;
    body->st.vel.y = 0.0f;
    body->st.vel.z = 0.0f;
    body->st.q[1] = 0.0f;
    body->st.q[2] = 0.0f;
    body->st.q[3] = 0.0f;
    body->st.angVel.x = 0.0f;
    body->st.angVel.y = 0.0f;
    body->st.angVel.z = 0.0f;
    body->st.q[0] = 1.0f;
    BrQuatToMat(body->m, &body->st);
    body->spring = (car->xe64 * 4.0f + 20.0f) * 16000.0f;
    body->damper = -3000.0f;
    for (i = 0; i < 4; i++) {
      BrBody *w = wheel[i];

      w->depth = 0;
      w->hit = 0;
      w->spin = 0;
      w->shape = 2;
      w->mass = 0.0f;
      w->w = 0.0f;
      w->h = 0.0f;
      w->d = 0.0f;
      BrRbBodyInit(w);
      w->st.pos.x = i < 2 ? front[0] : rear[0];
      w->st.pos.y = i < 2 ? front[1] : rear[1];
      if (i & 1) {
        w->st.pos.y = -w->st.pos.y;
      }
      w->st.pos.z = -0.1f;
      w->st.vel.z = 0.0f;
      w->st.vel.y = 0.0f;
      w->st.vel.x = 0.0f;
      w->st.q[3] = 0.0f;
      w->st.q[2] = 0.0f;
      w->st.q[1] = 0.0f;
      w->st.q[0] = 1.0f;
      w->st.angVel.z = 0.0f;
      w->st.angVel.y = 0.0f;
      w->st.angVel.x = 0.0f;
      BrQuatToMat(w->m, &w->st);
    }
    body->wheel[0] = wheel[0];
    body->wheel[1] = wheel[1];
    body->wheel[2] = wheel[2];
    body->wheel[3] = wheel[3];
    BrRbSetParams(&car->force[0], 0.0f, 0.0f, 0.0f, -1.5f, -1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[2], 0.0f, 0.0f, 0.0f, -1.5f, 1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[1], 0.0f, 0.0f, 0.0f, 1.5f, -1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[3], 0.0f, 0.0f, 0.0f, 1.5f, 1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[8], 0.0f, 0.0f, -15450.75f, 0.0f, 0.0f, 0.0f, 0);
    BrRbSetParams(&car->force[9], 0.0f, 0.0f, -103.005005f, 0.0f, 0.0f, 0.0f, 0);
    BrRbSetParams(&car->force[10], 0.0f, 0.0f, -103.005005f, 0.0f, 0.0f, 0.0f, 0);
    car->force[0].next = &car->force[2];
    car->force[2].next = &car->force[1];
    car->force[1].next = &car->force[3];
    car->force[3].next = &car->force[8];
    car->force[8].next = 0;
    body->forces = &car->force[0];
    BrRbSetParams(&car->force[12], 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1);
    BrRbSetParams(&car->force[14], 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1);
    BrRbSetParams(&car->force[13], 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1);
    BrRbSetParams(&car->force[15], 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1);
    car->wheelBody[0].forces = &car->force[12];
    car->wheelBody[2].forces = &car->force[14];
    car->wheelBody[1].forces = &car->force[13];
    car->wheelBody[3].forces = &car->force[15];
    car->force[10].next = 0;
    car->force[9].next = 0;
    car->force[12].next = &car->force[10];
    car->force[14].next = &car->force[10];
    car->force[13].next = &car->force[9];
    car->force[15].next = &car->force[9];
    BrRbSetParams(&car->force[4], 0.0f, 0.0f, 0.0f, -1.5f, -1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[6], 0.0f, 0.0f, 0.0f, -1.5f, 1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[5], 0.0f, 0.0f, 0.0f, 1.5f, -1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[7], 0.0f, 0.0f, 0.0f, 1.5f, 1.0f, 0.0f, 1);
    BrRbSetParams(&car->force[11], 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0);
    car->force[4].next = &car->force[6];
    car->force[6].next = &car->force[5];
    car->force[5].next = &car->force[7];
    car->force[11].next = 0;
    car->steerDir = 0;
    car->gripR = 0;
    car->gripF = 0;
    car->force[7].next = &car->force[11];
    car->body.tyres = car->xe60;
  }
  car->slipF = 0;
  car->slipR = 0;
}

/* WHAT IT DOES: Build the car's draw matrices from its body state: the body
 * rolled by its spin angle; each wheel spun about its axle (the front two
 * also steered, at twice the steering angle), placed at its mount point in
 * the body's frame; the mount points are lowered 0.254 while this runs. */
/* @implements 0x80221E0C tgr BrCarBuildMatrices */
void BrCarBuildMatrices(BrCar *car)
{
  float spin[4][4];
  float m[4][4];
  float steer[4][4];

  guRotateF(m, car->body.angle, 1.0f, 0.0f, 0.0f);
  guMtxCatF(m, car->body.m, car->mtx0);
  car->wheelBody[0].m[3][2] += 0.254f;
  car->wheelBody[1].m[3][2] += 0.254f;
  car->wheelBody[2].m[3][2] += 0.254f;
  car->wheelBody[3].m[3][2] += 0.254f;
  guRotateF(m, car->wheelBody[0].angle, 0.0f, 1.0f, 0.0f);
  guMtxCatF(m, car->body.m, car->wheelMtx[2]);
  BrMat3MulVecRows(car->wheelMtx[2][3], car->body.m, car->wheelBody[0].m[3]);
  guRotateF(m, car->wheelBody[2].angle, 0.0f, 1.0f, 0.0f);
  guMtxCatF(m, car->body.m, car->wheelMtx[3]);
  BrMat3MulVecRows(car->wheelMtx[3][3], car->body.m, car->wheelBody[2].m[3]);
  guRotateF(spin, car->wheelBody[1].angle, 0.0f, 1.0f, 0.0f);
  guRotateF(steer, car->wheelBody[1].steer * 114.59155f, 0.0f, 0.0f, 1.0f);
  guMtxCatF(spin, steer, m);
  guMtxCatF(m, car->body.m, car->wheelMtx[1]);
  BrMat3MulVecRows(car->wheelMtx[1][3], car->body.m, car->wheelBody[1].m[3]);
  guRotateF(spin, car->wheelBody[3].angle, 0.0f, 1.0f, 0.0f);
  guRotateF(steer, car->wheelBody[3].steer * 114.59155f, 0.0f, 0.0f, 1.0f);
  guMtxCatF(spin, steer, m);
  guMtxCatF(m, car->body.m, car->wheelMtx[0]);
  BrMat3MulVecRows(car->wheelMtx[0][3], car->body.m, car->wheelBody[3].m[3]);
  car->wheelBody[0].m[3][2] -= 0.254f;
  car->wheelBody[1].m[3][2] -= 0.254f;
  car->wheelBody[2].m[3][2] -= 0.254f;
  car->wheelBody[3].m[3][2] -= 0.254f;
}
