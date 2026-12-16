/* entity.h -- the race entity: one per racer (the cars first, then the rest of
 * the field), D_803239A0.  An entity stands for a racer whether or not a car
 * is simulating it: it keeps the route position, clocks and lap and gate
 * counts, and a car (BrCar.link points back at its entity) works from them
 * while it has one.  The ranking, the gate step and the slot swap move state
 * between the two.
 */
#ifndef TGR_ENTITY_H
#define TGR_ENTITY_H

#include "tgr/vec.h"

struct BrCar;
struct BrPathSeg;

#define BR_ENTS 20              /* room for this many entities */

#define BR_ENT_HELD     1       /* held at the start */
#define BR_ENT_FINISHED 2       /* has finished the race */

typedef struct BrRaceEnt {
    BrVec3 pos;                 /* 0x00  (a car-less entity: where it is on its route; a computer-driven
                                   slot: its car's position when saved) */
    BrVec3 posPrev;             /* last frame's */
    BrVec3 vel;
    float x24;                  /* the car's xfe4[0] */
    struct BrPathSeg *route;    /* the path segment it is on */
    int pt;                     /* and the point in it */
    float raceTime;             /* race clock, seconds */
    float bestLap;              /* its best lap so far (0 for none) */
    float lapTime;              /* the lap clock */
    float timeLeft;             /* arcade mode: the clock counting down */
    int laps;                   /* laps completed */
    int lapCount;               /* laps the gates have counted (runs a lap ahead while re-crossing
                                   the line backwards) */
    int gateMax;                /* the furthest gate reached */
    int gate;                   /* the gate it is at (counts across laps; negative before the
                                   start line) */
    float progress;             /* distance run (the ranking key of an entity with no car) */
    int rank;                   /* its race position (likewise) */
    char pad58[4];
    unsigned char colour[3];    /* the body colour of the slot's car */
    char pad5f;
    struct BrCar *car;          /* the car simulating it, NULL for an entity that has none */
    int slot;                   /* the racer's number: below the player count a player */
    unsigned int flags;         /* BR_ENT_HELD, BR_ENT_FINISHED */
    char pad6c[0x74 - 0x6C];
    int group;                  /* which half of the field (0 or 1) */
} BrRaceEnt;

extern BrRaceEnt D_803239A0[BR_ENTS];

void BrCarEntInit(BrRaceEnt *e);
void BrCarEntTick(BrRaceEnt *e);
void BrGhostPlaybackStep(BrRaceEnt *e);
void BrRaceGateStep(BrRaceEnt *e);

#endif
