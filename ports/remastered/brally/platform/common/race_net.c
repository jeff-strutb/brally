/* race_net.c: a race with other machines (Top Gear Rally Remastered's network
 * play), in Boss Rally's engine.
 *
 * Every machine drives all the cars itself, tick by tick, by the same steps
 * and the same controls (ports/remastered/platform/net/rm_net.h brings those).
 * A player's controls that have not come yet are guessed to go on as they
 * were.  When they come and were otherwise, the race goes back to the tick
 * they are of and is driven from there again, all within the frame.  So one's
 * own car answers at once, and nobody waits for the slowest line.
 *
 * The race is Boss Rally's race of its people against each other (mode 1, the
 * split screen's) with up to four cars and one view.  Its step (BrRaceStep)
 * sets the race up, sounds and draws it as always; the part of a frame that
 * moves cars is br_net_frame here instead: the light script and the cars'
 * loops of that step, without what a season, a replay or the records need.
 *
 * What makes the same ticks give the same cars on every machine:
 *   - a tick reads nothing of its machine: not the clock (its length is the
 *     tick rate's), not the keys, not which kind of pad (a bit of the controls
 *     says that), not who is looked at;
 *   - its sines and powers are this file's (br_net_sin): each system's own
 *     differ in the last bit;
 *   - all of the race that a tick changes is in a Moment, which is kept for
 *     every tick that may have to be driven again.
 * Should they part all the same, a number made of how the cars stand shows it
 * (now and then every machine tells it) and a guest takes over the host's cars.
 *
 * The cars are the lobby's players in their order, without gaps: s_player.
 * Built with the core's flags, for its types. */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "br_addr32.h"
#include "br_coretypes.h"
#include "slice1_05.h"       /* g_aBrEnts */
#include "slice3_41.h"       /* BrDriverCar, BrDriver */
#include "br_race.h"         /* g_brRaceRules, g_aBrRacePlaceMsg */
#include "br_racebegin.h"
#include "br_racestep.h"     /* g_aBrRaceLightScript, g_aBrRaceBeepT */
#include "br_trkhdr.h"       /* g_brTrkHdr */
#include "slice2_19.h"       /* BrPad */
#include "race_net.h"
#include "rm_tick.h"
#include "../../../remastered/platform/net/rm_net.h"

uint64_t host_ticks_ns(void);           /* host.h (not includable beside the core's Win32 surface) */

enum {
    CARS = RM_NET_PLAYERS,
    KEPT = 64,                          /* ticks that can be driven again */
    MOST_AHEAD = KEPT - 4,              /* the furthest the race goes on guesses */
    JUMP = 4,                           /* this many ticks away from where the race should be, */
    CATCH_UP = 6,                       /* it goes on by up to this many at once */
    HASH_EVERY = 32,
    TIME_AFTER_FIRST = 60,              /* seconds for the others once the first is home */
    TIME_SHOWN = 30                     /* the last of them are counted on the screen */
};
#define FROZEN   1u                     /* BrDriver.f68: held at the start */
#define FINISHED 2u

/* bits of a player's controls beside rm_net.h's */
#define PAD_ANALOG_STEER 0x0008u
#define PAD_ANALOG_GAS   0x1000u
#define PAD_NOT_THE_GAMES 0x100Fu       /* the four C buttons and Start, which those stand in for */
/* With PAD_ANALOG_GAS the stick's y is the two pedals, 0 to 15 each: the gas in its low half, the brake in its
   high one (the stick's own y says nothing but Reverse, which is all of the gas and has the bit 0x0400). */
#define PAD_REVERSE      0x0400u
#define PAD_GAS(pad)     ((pad) >> 24 & 15u)
#define PAD_BRAKE(pad)   ((pad) >> 28 & 15u)

/* All of the race that a tick changes. */
typedef struct Moment {
    int tick;                           /* the next one to drive */
    int first;                          /* when the first car was home; -1: not yet */
    unsigned gone;                      /* a bit for each car whose player left */
    int gone_last;                      /* those of them that had not finished: they are last */
    int script, lights, hud_a, beeps, lit, mirror, finished;
    int hold, hold2, demo, cam18;       /* the finished car's camera */
    float light_t, fade;
    BrDriverCar car[CARS];
    BrDriver drv[CARS];
    BrRaceCtl ctl[CARS];
} Moment;

/* Where a car is drawn away from its place, on its way back to it. */
typedef struct Offset {
    float x, y, z, turn;
} Offset;

static struct {
    int on, n, me, race, player[CARS];
    char name[CARS][26];
    int tick, first, gone_last;
    unsigned gone;
    Moment *kept;                       /* KEPT moments, each at its tick's place */
    unsigned used[CARS][KEPT];          /* the controls each tick was driven with */
    int certain;                        /* the ticks before this one can not change */
    int over, outro, left, loaded;
    int hash_tick, differ;
    int again;                          /* the tick was driven before */
    double clock;                       /* milliseconds to be added to a tick, when there is a whole one */
    Offset offset[CARS];
    int view;                           /* 0 the car's own, 1 behind it, 2 from the bonnet */
    unsigned pad, press;                /* this player's controls */
    unsigned now[CARS];                 /* the tick's controls */
    BrEntRec rec[CARS];                 /* and as the engine's pad records */
    BrEntRec *was_rec[CARS];
    uint64_t held;                      /* the pause screen: the time its next tick is due */
    char text[64], left_text[64];
} s;

int br_net_on(void) { return s.on; }
int br_net_left(void) { return s.on && s.left; }
int br_net_cars(void) { return s.n; }
int br_net_me(void) { return s.me; }
int br_net_player(int car) { return s.player[car]; }
int br_net_again(void) { return s.on && s.again; }
int br_net_catch_up(void) { return g_rm_net.lobby.rules.catch_up; }
int br_net_tick_whole(int per) { return s.tick % per == 0; }

static int car_index(const void *car)
{
    int k = (int)((const BrDriverCar *)car - g_aBrRaceCar);
    return k >= 0 && k < s.n ? k : -1;
}

int br_net_own(const void *car) { return s.on && car_index(car) == s.me; }

int br_net_pad_slot(const void *car)
{
    if (!s.on)
        return ((const BrDriverCar *)car)->f140;
    return br_net_own(car) ? 0 : 99;
}

/* ---- sine, cosine, power: sums and products only, which every processor rounds alike ---- */
static double sin_poly(double x)
{
    double q = x * x;
    return x + x * q * (-1.0 / 6 + q * (1.0 / 120 + q * (-1.0 / 5040 + q * (1.0 / 362880 + q * (-1.0 / 39916800 +
               q * (1.0 / 6227020800.0 - q * (1.0 / 1307674368000.0)))))));
}

static double cos_poly(double x)
{
    double q = x * x;
    return 1.0 + q * (-0.5 + q * (1.0 / 24 + q * (-1.0 / 720 + q * (1.0 / 40320 + q * (-1.0 / 3628800 +
           q * (1.0 / 479001600.0 - q * (1.0 / 87178291200.0)))))));
}

/* x + quarter right angles more */
static double turned(double x, int quarter)
{
    double n;
    int k;
    if (!(x > -1e6 && x < 1e6))         /* (no angle of the race's is) */
        x = 0.0;
    n = floor(x * 0.63661977236758134308 + 0.5);
    k = (int)n + quarter;
    x = x - n * 1.57079632673412561417e+00;     /* half of pi in two parts, the first short enough */
    x = x - n * 6.07710050650619224932e-11;     /* for its products to be whole */
    x = k & 1 ? cos_poly(x) : sin_poly(x);
    return k & 2 ? -x : x;
}

double br_net_sin(double x) { return turned(x, 0); }
double br_net_cos(double x) { return turned(x, 1); }

typedef union Bits {
    double d;
    uint64_t u;
} Bits;

double br_net_pow(double x, double y)
{
    Bits b;
    double m, t, q, e, r;
    int k, i;
    if (!(x > 0.0))
        return 0.0;
    /* the logarithm: x is m * 2^k, m near 1 */
    b.d = x;
    k = (int)(b.u >> 52 & 2047) - 1023;
    b.u = (b.u & 0xFFFFFFFFFFFFFull) | 1023ull << 52;
    m = b.d;
    if (m > 1.41421356237309504880) {
        m = m * 0.5;
        k++;
    }
    t = (m - 1.0) / (m + 1.0);
    q = t * t;
    r = 0.0;
    for (i = 23; i >= 3; i -= 2)
        r = (r + 1.0 / i) * q;
    e = y * (2.0 * t * (1.0 + r) + k * 0.69314718055994530942);
    if (e > 700.0)
        e = 700.0;
    if (!(e > -700.0))
        return 0.0;
    /* and e to that */
    k = (int)floor(e * 1.44269504088896340736 + 0.5);
    e = (e - k * 6.93147180369123816490e-01) - k * 1.90821492927058770002e-10;
    r = 1.0;
    for (i = 14; i >= 1; i--)
        r = 1.0 + r * e / i;
    b.u = (uint64_t)(k + 1023) << 52;
    return r * b.d;
}

/* ---- a moment ---- */
static void save(Moment *m)
{
    m->tick = s.tick;
    m->first = s.first;
    m->gone = s.gone;
    m->gone_last = s.gone_last;
    m->script = g_brRaceScript;
    m->lights = g_brRaceLights;
    m->hud_a = g_brRaceHudA;
    m->beeps = DAT_105ccb68[3];
    m->lit = DAT_105ccb68[4];
    m->mirror = g_brRaceBeginMirrorOff;
    m->finished = g_brRaceNFinished;
    m->hold = g_BrCamHold;
    m->hold2 = g_BrCamHold2;
    m->demo = g_BrCamDemo;
    m->cam18 = DAT_10b1cf18;
    m->light_t = g_brRaceLightT;
    m->fade = g_brRaceFade;
    memcpy(m->car, g_aBrRaceCar, s.n * sizeof(BrDriverCar));
    memcpy(m->drv, g_aBrRaceDriver, s.n * sizeof(BrDriver));
    memcpy(m->ctl, g_aBrEnts, s.n * sizeof(BrRaceCtl));
}

static void load(const Moment *m)
{
    s.tick = m->tick;
    s.first = m->first;
    s.gone = m->gone;
    s.gone_last = m->gone_last;
    g_brRaceScript = m->script;
    g_brRaceLights = m->lights;
    g_brRaceHudA = m->hud_a;
    DAT_105ccb68[3] = m->beeps;
    DAT_105ccb68[4] = m->lit;
    g_brRaceBeginMirrorOff = m->mirror;
    g_brRaceNFinished = m->finished;
    g_BrCamHold = m->hold;
    g_BrCamHold2 = m->hold2;
    g_BrCamDemo = m->demo;
    DAT_10b1cf18 = m->cam18;
    g_brRaceLightT = m->light_t;
    g_brRaceFade = m->fade;
    memcpy(g_aBrRaceCar, m->car, s.n * sizeof(BrDriverCar));
    memcpy(g_aBrRaceDriver, m->drv, s.n * sizeof(BrDriver));
    memcpy(g_aBrEnts, m->ctl, s.n * sizeof(BrRaceCtl));
}

/* ---- a tick's controls ---- */
/* The engine asks its bindings whether the steering and the gas are sticks: the two of each. */
static const unsigned short k_mode[4][84] = {
    { 0 },
    { 0x8000 },
    { 0, 0, 0, 0, 0, 0, 0x8000 },
    { 0x8000, 0, 0, 0, 0, 0, 0x8000 },
};

static void mode_of(unsigned pad)
{
    int part = (pad & PAD_ANALOG_GAS) && PAD_GAS(pad) > 0 && PAD_GAS(pad) < 15;
    g_BrPadModeBytes = (const unsigned char *)k_mode[(pad & PAD_ANALOG_STEER ? 1 : 0) | (part ? 2 : 0)];
}

void br_net_pad_mode(const void *car)
{
    int k = car_index(car);
    if (s.on && k >= 0)
        mode_of(s.now[k]);
}

float br_net_brake(const void *car)
{
    int k = car_index(car);
    unsigned pad = k >= 0 ? s.now[k] : 0;
    return (pad & PAD_ANALOG_GAS) && PAD_BRAKE(pad) ? (float)PAD_BRAKE(pad) / 15.0f : 1.0f;
}

int br_net_reset_take(const void *car)
{
    int k = car_index(car);
    int asked = k >= 0 && (s.now[k] & RM_NET_RESET);
    if (asked)
        s.now[k] &= ~RM_NET_RESET;
    return asked;
}

int br_net_horn(const void *car)
{
    int k = car_index(car);
    return k >= 0 && (s.now[k] & RM_NET_HORN) != 0;
}

static void controls_of(int k)
{
    unsigned pad = s.now[k], b = pad & 0xFFFF & ~PAD_NOT_THE_GAMES;
    unsigned char *r = s.rec[k].b;
    if (s.gone >> k & 1)
        return;
    r[0] = (unsigned char)b;
    r[1] = (unsigned char)(b >> 8);
    r[2] = (unsigned char)(pad >> 16);
    r[3] = (unsigned char)(pad >> 24);
    if (pad & PAD_ANALOG_GAS)               /* (the engine's gas axis: the stick up, 80 all of it) */
        r[3] = (unsigned char)(PAD_GAS(pad) * 80u / 15u);
    r[4] = 0;
    mode_of(pad);
    BrPadTranslate((BrPad *)&g_aBrEnts[k]);
    BrBitEdgeSplit((BrBitPair *)&g_aBrEnts[k]);
}

/* ---- a tick ---- */
/* A player is gone: the car leaves the road. */
static void leaves(int k)
{
    BrDriverCar *c = &g_aBrRaceCar[k], *mine = &g_aBrRaceCar[s.me];
    s.gone |= 1u << k;
    c->pfnControl = 0;
    c->b29AF = 2;                       /* nothing hits it, and it is drawn as thin as f29B0 says */
    c->f0E24 = 0.0f;
    c->f1030 = 0.0f;
    c->aBody[0].f0209 = 0;
    if (!(g_aBrRaceDriver[k].f68 & FINISHED)) {
        g_aBrRaceDriver[k].f68 |= FINISHED;
        c->fFF8 = s.n - 1 - s.gone_last++;
    }
    if (k != s.me) {
        snprintf(s.left_text, sizeof s.left_text, "%s left the race", s.name[k]);
        mine->psz1004 = s.left_text;
        mine->f1008 = 3.0f;
    }
}

static int all_home(void)
{
    int k;
    for (k = 0; k < s.n; k++)
        if (!(g_aBrRaceDriver[k].f68 & FINISHED))
            return 0;
    return 1;
}

/* the light script, as BrRaceStep runs it in a race of its people */
static void script(void)
{
    int k, next = 0;
    g_brRaceHudA = 0;
    DAT_105ccb68[4] = 0;
    switch (g_brRaceLights) {
    case 0:
    case 1:
    case 2:
        DAT_105ccb68[4] = 1;
        for (k = 0; k < s.n; k++) {
            BrDriverCar *c = &g_aBrRaceCar[k];
            g_aBrRaceDriver[k].f68 |= FROZEN;
            c->psz1004 = 0;
            c->f1008 = 0.01f;
            c->f1000 = 1.0f;
        }
        if (g_brRaceLights == 0) {
            g_brRaceHudA = -1;
            DAT_105ccb68[3] = 0;
        } else if (g_brRaceLights == 2) {
            g_brRaceHudA = 1;
            if (DAT_105ccb68[3] < BR_RS_BEEP_COUNT && g_aBrRaceBeepT[DAT_105ccb68[3]] > g_brRaceLightT) {
                DAT_105ccb68[3]++;
                if (s.again)
                    ;
                else if (DAT_105ccb68[3] == 4)
                    BrSfxSrcBeep2();
                else
                    BrSfxSrcBeep();
            }
        }
        g_brRaceFade = 0.0f;
        break;
    case 3: {
        float t = g_aBrRaceLightScript[g_brRaceScript].dur, a = (t - g_brRaceLightT) / t;
        g_brRaceHudA = 1;
        DAT_105ccb68[4] = 1;
        for (k = 0; k < s.n; k++)
            g_aBrRaceDriver[k].f68 &= ~FROZEN;
        g_brRaceFade = a * a * BR_RS_FADE_SCALE;
        break;
    }
    case 4:                             /* the race: it is over once that is certain (s.outro) */
        if (!s.outro)
            return;
        next = 1;
        break;
    case 5:
        next = 1;
        break;
    case 6:
        break;
    default:
        if (g_brRaceLights == 7 && DAT_105ccb68[12] == 0) {
            BrFadeSetTargetA(0, 0.2f);
            BrFadeSetTargetB(0, 0.2f);
            BrFadeSetTarget(0, 0.2f);
            DAT_105ccb68[12] = 1;
            DAT_105ccb68[9] = 0;            /* no replay: the ticks are not recorded */
        }
        return;
    }
    if (!next) {
        g_brRaceLightT = g_brRaceLightT - g_brRaceFlyStep;
        next = g_brRaceLightT < BR_RS_TIMER_END;
    }
    if (next && g_brRaceScript + 1 < BR_RS_SCRIPT_LEN) {
        k = ++g_brRaceScript;
        g_brRaceLightT = g_aBrRaceLightScript[k].dur;
        g_brRaceLights = g_aBrRaceLightScript[k].state;
    }
}

/* the places of those still racing, behind those who are home (BrRankAssign, but two that are level always
   in the same order, and before the ones who left) */
static void places(void)
{
    int order[CARS], n = 0, i, k;
    for (k = 0; k < s.n; k++) {
        if (g_aBrRaceDriver[k].f68 & FINISHED)
            continue;
        for (i = n++; i > 0 && g_aBrRaceCar[order[i - 1]].fFF4 < g_aBrRaceCar[k].fFF4; i--)
            order[i] = order[i - 1];
        order[i] = k;
    }
    for (i = 0; i < n; i++)
        g_aBrRaceCar[order[i]].fFF8 = s.n - s.gone_last - n + i;
}

/* the first is home: the others have a minute */
static void time_limit(void)
{
    BrDriverCar *mine = &g_aBrRaceCar[s.me];
    int k, left;
    if (s.first < 0) {
        for (k = 0; k < s.n; k++)
            if ((g_aBrRaceDriver[k].f68 & FINISHED) && !(s.gone >> k & 1))
                s.first = s.tick;
        return;
    }
    left = TIME_AFTER_FIRST * rm_tick_hz() - (s.tick - s.first);
    if (left <= 0) {
        for (k = 0; k < s.n; k++)
            if (!(g_aBrRaceDriver[k].f68 & FINISHED)) {
                g_aBrRaceDriver[k].f68 |= FINISHED;
                g_brRaceNFinished++;
                g_aBrRaceCar[k].pszBanner = (char *)"TIME UP";
                g_aBrRaceCar[k].f1000 = 5.0f;
            }
    } else if (left <= TIME_SHOWN * rm_tick_hz() && !(g_aBrRaceDriver[s.me].f68 & FINISHED) && mine->f1008 <= 0.05f) {
        snprintf(s.text, sizeof s.text, "%d seconds left", (left + rm_tick_hz() - 1) / rm_tick_hz());
        mine->psz1004 = s.text;
        mine->f1008 = 0.05f;
    }
}

static void step(void)
{
    const unsigned char *bindings = g_BrPadModeBytes;
    int k;
    g_brRaceTick = 1;
    g_brRaceFlyStep = rm_tick_dt();
    g_brRaceBeginMirrorOff ^= 1;
    for (k = 0; k < s.n; k++)
        if ((s.now[k] & RM_NET_GONE) && !(s.gone >> k & 1))
            leaves(k);
    for (k = 0; k < s.n; k++)
        controls_of(k);
    script();
    BrZeroRegions();
    for (k = 0; k < s.n; k++)
        BrRaceCarPre(&g_aBrRaceCar[k]);
    for (k = 0; k < s.n; k++)
        BrGhostPlaybackStep(&g_aBrRaceDriver[k]);
    for (k = 0; k < s.n; k++)
        BrRaceDriverPost(&g_aBrRaceDriver[k]);
    for (k = 0; k < s.n; k++)
        if (s.gone >> k & 1) {          /* it fades */
            BrDriverCar *c = &g_aBrRaceCar[k];
            c->f29B0 = c->f29B0 > g_brRaceFlyStep ? c->f29B0 - g_brRaceFlyStep : 0.0f;
        }
    places();
    if (g_brRaceLights == 4)
        time_limit();
    g_BrPadModeBytes = bindings;
    s.tick++;
}

/* What a tick leaves for the sounds of its frame: one that was heard before leaves nothing. */
static void hush(BrCarBody *b)
{
    b->f01FE = 0;
    b->f01FF = 0;
    b->f0202 = 0;
    b->f0203 = 0;
    b->f0204 = 0;
    b->f0205 = 0;
    b->f0208 = 0;
}

/* The next tick, by what is known of everybody's controls now; it is remembered as it began. */
static void drive(int again)
{
    int k, at = s.tick % KEPT;
    save(&s.kept[at]);
    for (k = 0; k < s.n; k++) {
        s.used[k][at] = s.now[k] = rm_net_input_get(s.player[k], s.tick);
        g_aBrRaceCar[k].aBody[0].f0206 = 0;
    }
    s.again = again;
    step();
    s.again = 0;
    if (again)
        for (k = 0; k < s.n; k++)
            hush(&g_aBrRaceCar[k].aBody[0]);
}

/* ---- drawing over a correction ---- */
typedef struct Place {
    BrVec3 at;
    float heading;
} Place;

/* what the sounds remember of a car from frame to frame: it stays as it is over a correction */
#define SOUND_FROM offsetof(BrDriverCar, f0F5C)
#define SOUND_TO   offsetof(BrDriverCar, fF78)
static unsigned char s_sound[CARS][SOUND_TO - SOUND_FROM];
static char s_horn_was[CARS];
static short s_skid[CARS];

static float heading_of(int k) { return atan2f(g_aBrRaceCar[k].fwd.y, g_aBrRaceCar[k].fwd.x); }

static void note_places(Place p[CARS])
{
    int k;
    for (k = 0; k < s.n; k++) {
        BrDriverCar *c = &g_aBrRaceCar[k];
        p[k].at = c->pos;
        p[k].heading = heading_of(k);
        memcpy(s_sound[k], (char *)c + SOUND_FROM, sizeof s_sound[k]);
        s_horn_was[k] = c->aBody[0].f0207;
        s_skid[k] = c->f0162;
    }
}

/* The cars were driven again: what that moved them by is added to where they are drawn.  Further than twenty
   units (some ten metres) they jump. */
static void take_up_moves(const Place before[CARS])
{
    int k;
    for (k = 0; k < s.n; k++) {
        BrDriverCar *c = &g_aBrRaceCar[k];
        Offset *o = &s.offset[k];
        float turn = o->turn + before[k].heading - heading_of(k);
        memcpy((char *)c + SOUND_FROM, s_sound[k], sizeof s_sound[k]);
        c->aBody[0].f0207 = s_horn_was[k];
        c->f0162 = s_skid[k];
        o->x += before[k].at.x - c->pos.x;
        o->y += before[k].at.y - c->pos.y;
        o->z += before[k].at.z - c->pos.z;
        while (turn > 3.14159265f)
            turn -= 6.28318531f;
        while (turn < -3.14159265f)
            turn += 6.28318531f;
        o->turn = turn;
        if (!(o->x * o->x + o->y * o->y + o->z * o->z < 20.0f * 20.0f))
            memset(o, 0, sizeof *o);
    }
}

static void fade_offsets(void)
{
    int k;
    for (k = 0; k < CARS; k++) {
        Offset *o = &s.offset[k];
        o->x *= 0.88f;
        o->y *= 0.88f;
        o->z *= 0.88f;
        o->turn *= 0.88f;
    }
}

/* a matrix of rows, its place the last: turned about the upright axis through a point, and moved */
static void move_mat(float m[4][4], const BrVec3 *about, const Offset *o, float sine, float cosine)
{
    int r;
    m[3][0] -= about->x;
    m[3][1] -= about->y;
    for (r = 0; r < 4; r++) {
        float x = m[r][0], y = m[r][1];
        m[r][0] = x * cosine - y * sine;
        m[r][1] = y * cosine + x * sine;
    }
    m[3][0] += about->x + o->x;
    m[3][1] += about->y + o->y;
    m[3][2] += o->z;
}

void br_net_show(BrDriverCar *out, int i)
{
    static const int k_view[4] = { 0, 1, 2, 5 };        /* those that go with the car */
    const Offset *o;
    BrVec3 about;
    float sine, cosine;
    int k;
    if (!s.on || i >= s.n)
        return;
    o = &s.offset[i];
    if (o->x * o->x + o->y * o->y + o->z * o->z < 1e-6f && o->turn * o->turn < 1e-8f)
        return;
    about = out->pos;
    sine = sinf(o->turn);
    cosine = cosf(o->turn);
    move_mat((float (*)[4])&out->fwd, &about, o, sine, cosine);
    for (k = 0; k < 4; k++)
        move_mat(out->aWheel[k].m, &about, o, sine, cosine);
    for (k = 0; k < 4; k++)
        move_mat(out->aSnap[k_view[k]].m, &about, o, sine, cosine);
}

/* ---- the same race everywhere ---- */
static unsigned mix(unsigned h, const void *p, size_t n)
{
    const unsigned char *b = p;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

/* How the cars stand, as a number. */
static unsigned hash_of(const Moment *m)
{
    unsigned h = 2166136261u;
    int k;
    h = mix(h, &m->script, sizeof m->script);
    h = mix(h, &m->light_t, sizeof m->light_t);
    h = mix(h, &m->gone, sizeof m->gone);
    for (k = 0; k < s.n; k++) {
        const BrDriverCar *c = &m->car[k];
        const BrRbState *st = &c->aBody[0].rb.st;
        if (m->gone >> k & 1)
            continue;
        h = mix(h, &st->pos, sizeof st->pos);
        h = mix(h, &st->vel, sizeof st->vel);
        h = mix(h, &st->angVel, sizeof st->angVel);
        h = mix(h, &c->fE70, sizeof c->fE70);
        h = mix(h, &c->f0E24, sizeof c->f0E24);
        h = mix(h, &c->fFF4, sizeof c->fFF4);
        h = mix(h, &c->lap, sizeof c->lap);
    }
    return h;
}

/* A car as it is sent: whole.  What means nothing to another machine (addresses), and what is only its own to
   hear and see, it keeps of its own; a place on the track's path goes as a number. */
typedef struct StateHead {
    int32_t tick, first, gone, gone_last, script, lights, hud_a, beeps, lit, mirror, finished;
    float light_t, fade;
    int32_t node[CARS], park[CARS];
} StateHead;
typedef struct StateCar {
    BrDriverCar car;
    BrDriver drv;
    BrRaceCtl ctl;
} StateCar;
/* the same on every machine this is built for, or the cars could not be sent like this */
_Static_assert(sizeof(BrDriverCar) == 11552 && sizeof(BrDriver) == 152 && sizeof(BrRaceCtl) == 368, "a car as it is sent");

static int32_t node_out(const void *p)
{
    return p ? (int32_t)((const char *)p - (const char *)BR_PTR32(void *, g_brTrkHdr.aPathRoot)) : -1;
}

static struct BrAiPathNode *node_in(int32_t at)
{
    return at < 0 ? 0 : (struct BrAiPathNode *)((char *)BR_PTR32(void *, g_brTrkHdr.aPathRoot) + at);
}

#define KEEP(field) memcpy(&to->field, &from->field, sizeof to->field)
static void keep_own(StateCar *t, const StateCar *f)
{
    BrDriverCar *to = &t->car;
    const BrDriverCar *from = &f->car;
    int i;
    for (i = 0; i < 5; i++) {
        KEEP(aBody[i].rb.child);
        KEEP(aBody[i].rb.pForces);
        KEEP(aBody[i].rb.pPlane);
    }
    for (i = 0; i < 16; i++)
        KEEP(aForce[i].pNext);
    KEEP(iNetPlayer);
    KEEP(szName);
    KEEP(f0162);
    KEEP(pEquip);
    KEEP(apRank);
    KEEP(pProfile);
    KEEP(pfnControl);
    memcpy((char *)to + SOUND_FROM, (const char *)from + SOUND_FROM, SOUND_TO - SOUND_FROM);
    KEEP(fF78);
    KEEP(pNode);
    KEEP(pszBanner);
    KEEP(f1000);
    KEEP(psz1004);
    KEEP(f1008);
    KEEP(sz100C);
    KEEP(sz2ABC);
    KEEP(aHist);                        /* the wheels' marks */
    KEEP(aWHist);
    KEEP(a2680);
    KEEP(pMatA);
    KEEP(pMatB);
    KEEP(aSnap);
    KEEP(f28D4);
    KEEP(f28D8);
    KEEP(f28EC);
    KEEP(f28F4);
    KEEP(f28F8);
    KEEP(pCtl);
    KEEP(pModel);
    {
        BrDriver *to = &t->drv;
        const BrDriver *from = &f->drv;
        KEEP(pPathNode);
        KEEP(pCar);
        KEEP(aptex);
    }
    {
        BrRaceCtl *to = &t->ctl;
        const BrRaceCtl *from = &f->ctl;
        KEEP(apRec);
        KEEP(aLen);
        KEEP(aCap);
        KEEP(pHdr);
        KEEP(f158);
    }
}

static void give_state(const Moment *m)
{
    static const StateCar none;
    static unsigned char out[sizeof(StateHead) + CARS * sizeof(StateCar)];
    static StateCar c;
    StateHead h;
    int k;
    memset(&h, 0, sizeof h);
    h.tick = m->tick;
    h.first = m->first;
    h.gone = (int32_t)m->gone;
    h.gone_last = m->gone_last;
    h.script = m->script;
    h.lights = m->lights;
    h.hud_a = m->hud_a;
    h.beeps = m->beeps;
    h.lit = m->lit;
    h.mirror = m->mirror;
    h.finished = m->finished;
    h.light_t = m->light_t;
    h.fade = m->fade;
    for (k = 0; k < s.n; k++) {
        memcpy(&c.car, &m->car[k], sizeof c.car);
        memcpy(&c.drv, &m->drv[k], sizeof c.drv);
        memcpy(&c.ctl, &m->ctl[k], sizeof c.ctl);
        h.node[k] = node_out(c.car.pNode.p);
        h.park[k] = node_out(c.drv.pPathNode);
        keep_own(&c, &none);
        memcpy(out + sizeof h + k * sizeof c, &c, sizeof c);
    }
    memcpy(out, &h, sizeof h);
    rm_net_race_give_state(m->tick, out, (int)(sizeof h + s.n * sizeof c));
}

/* Takes the host's cars, at a tick that is past and certain. */
static int take_state(void)
{
    static StateCar c, mine;
    const void *data;
    const unsigned char *p;
    StateHead h;
    int size, k;
    if (rm_net_race_take_state(&data, &size) < 0 || size != (int)(sizeof h + s.n * sizeof c))
        return 0;
    memcpy(&h, data, sizeof h);
    if (h.tick > s.tick || h.tick > rm_net_input_certain() || h.tick < s.tick - RM_NET_INPUTS / 2) {
        s.differ = 0;                   /* it asks again */
        return 0;
    }
    if (h.tick < s.tick && s.kept[h.tick % KEPT].tick == h.tick)
        load(&s.kept[h.tick % KEPT]);   /* (what stays of this machine's own is of the same moment) */
    s.tick = h.tick;
    s.first = h.first;
    s.gone = (unsigned)h.gone;
    s.gone_last = h.gone_last;
    g_brRaceScript = h.script >= 0 && h.script < BR_RS_SCRIPT_LEN ? h.script : 0;
    g_brRaceLights = h.lights;
    g_brRaceHudA = h.hud_a;
    DAT_105ccb68[3] = h.beeps >= 0 ? h.beeps : 0;
    DAT_105ccb68[4] = h.lit;
    g_brRaceBeginMirrorOff = h.mirror;
    g_brRaceNFinished = h.finished >= 0 && h.finished < CARS ? h.finished : 0;
    g_brRaceLightT = h.light_t;
    g_brRaceFade = h.fade;
    p = (const unsigned char *)data + sizeof h;
    for (k = 0; k < s.n; k++) {
        memcpy(&c, p + k * sizeof c, sizeof c);
        memcpy(&mine.car, &g_aBrRaceCar[k], sizeof mine.car);
        memcpy(&mine.drv, &g_aBrRaceDriver[k], sizeof mine.drv);
        memcpy(&mine.ctl, &g_aBrEnts[k], sizeof mine.ctl);
        keep_own(&c, &mine);
        c.car.pNode.p = node_in(h.node[k]);
        c.drv.pPathNode = node_in(h.park[k]);
        c.car.pfnControl = s.gone >> k & 1 ? 0 : BrCtlHuman;
        memcpy(&g_aBrRaceCar[k], &c.car, sizeof c.car);
        memcpy(&g_aBrRaceDriver[k], &c.drv, sizeof c.drv);
        memcpy(&g_aBrEnts[k], &c.ctl, sizeof c.ctl);
    }
    return 1;
}

/* RM_NETLOG=1 (a check): on stderr, at each tick whose numbers are compared, this machine's number and where the cars
   are, how often it has driven ticks again so far, how many at once at most, and how often it took the host's cars.
   Two machines' lines compare tick for tick. */
static struct {
    int again, most, states;
} s_log;

static void net_log(const Moment *m, unsigned hash)
{
    static int on = -1;
    int k;
    if (on < 0)
        on = getenv("RM_NETLOG") != NULL;
    if (!on)
        return;
    fprintf(stderr, "NET %d %08x lights %d again %d most %d states %d", m->tick, hash, m->lights, s_log.again, s_log.most,
            s_log.states);
    for (k = 0; k < s.n; k++)
        fprintf(stderr, " | %d %.1f %.3f %.3f %.3f", m->car[k].lap, m->car[k].fFF4, m->car[k].pos.x, m->car[k].pos.y,
                m->car[k].pos.z);
    fputc('\n', stderr);
}

/* A tick has become certain: m is how it began (0: that is now). */
static void take_certain(const Moment *m)
{
    static Moment now;
    int k, tick = m ? m->tick : s.tick, over = (m ? m->lights : g_brRaceLights) == 4;
    for (k = 0; k < s.n; k++)
        if (!((m ? m->drv[k].f68 : g_aBrRaceDriver[k].f68) & FINISHED))
            over = 0;
    s.over = over;
    if (tick % HASH_EVERY == 0) {
        unsigned hash, right;
        if (!m) {
            save(&now);
            m = &now;
        }
        hash = hash_of(m);
        net_log(m, hash);
        if (g_rm_net.host) {
            rm_net_race_set_hash(tick, hash);
            if (rm_net_race_state_asked())
                give_state(m);
        } else if (rm_net_race_host_hash(tick, &right)) {
            s.hash_tick = tick;
            s.differ = right != hash;
        }
    }
}

/* The host's number for a tick may come after the tick has become certain here. */
static void compare_with_host(void)
{
    int tick;
    unsigned right;
    if (g_rm_net.host)
        return;
    for (tick = (s.certain - 1) / HASH_EVERY * HASH_EVERY; tick > s.hash_tick && tick > s.tick - KEPT; tick -= HASH_EVERY)
        if (s.kept[tick % KEPT].tick == tick && rm_net_race_host_hash(tick, &right)) {
            s.hash_tick = tick;
            s.differ = right != hash_of(&s.kept[tick % KEPT]);
            break;
        }
    if (s.differ)
        rm_net_race_ask_state();
}

/* ---- the frame ---- */
/* Finds the first tick that was driven with controls that are known better now, and drives on from there again. */
static void correct(void)
{
    int now = s.tick, certain = rm_net_input_certain(), from = now, tick, k;
    Place before[CARS];
    note_places(before);
    if (!g_rm_net.host && take_state()) {
        s_log.states++;
        s.differ = 0;
        s.hash_tick = s.tick;
        s.certain = s.tick;
        while (s.tick < now) {
            drive(1);
            if (s.tick <= certain) {
                s.certain = s.tick;
                take_certain(0);
            }
        }
        take_up_moves(before);
    }
    for (tick = s.certain; tick < now && from == now; tick++)
        for (k = 0; k < s.n; k++)
            if (s.used[k][tick % KEPT] != rm_net_input_get(s.player[k], tick)) {
                from = tick;
                break;
            }
    if (from < now) {
        load(&s.kept[from % KEPT]);
        s_log.again++;
        if (now - from > s_log.most)
            s_log.most = now - from;
        while (s.tick < now)
            drive(1);
        take_up_moves(before);
    }
    if (certain > now)
        certain = now;
    while (s.certain < certain) {
        tick = ++s.certain;
        take_certain(tick == now ? 0 : &s.kept[tick % KEPT]);
    }
    compare_with_host();
}

/* How many ticks to go on by, so that the race is where the host's is.  A guest's own ticks are made a little
   longer or shorter for that (br_net_tick_ms), which nobody sees; only when it is far off it drives several, or
   waits. */
static int ticks_to_go(void)
{
    double now, off, most = 0.05, by;
    if (g_rm_net.host)
        return g_rm_net.lobby.phase == RM_NET_PHASE_RACE;
    now = rm_net_race_now();
    if (now < 0.0)
        return 0;
    off = now - (s.tick + 1);
    by = -off * 0.05;
    s.clock += (by > most ? most : by < -most ? -most : by) * 1000.0 / rm_tick_hz();
    if (off > JUMP)
        return off > CATCH_UP ? CATCH_UP : (int)off;
    return off < -JUMP ? 0 : 1;
}

int br_net_tick_ms(int ms)
{
    if (s.clock >= 1.0) {
        s.clock -= 1.0;
        return ms + 1;
    }
    if (s.clock <= -1.0) {
        s.clock += 1.0;
        return ms - 1;
    }
    return ms;
}

/* The race can not go on: the host called it off or is gone. */
static int cut_off(void)
{
    if (s.outro)
        return 0;                       /* (its end is only this machine's to show) */
    return g_rm_net.state != RM_NET_IN_GAME || g_rm_net.lobby.race != s.race || g_rm_net.lobby.phase == RM_NET_PHASE_LOBBY;
}

static void look(void)
{
    static BrSnapMtx *was;
    BrDriverCar *c = &g_aBrRaceCar[s.me];
    if (g_aBrRaceDriver[s.me].f68 & FINISHED)
        return;                         /* (the engine shows the finished car from the roadside) */
    c->pMatA = c->pMatB = &c->aSnap[s.view];
    if (c->pMatA != was)
        c->fF78 = 1;                    /* a cut: the sounds do not slide */
    was = c->pMatA;
}

static void frame(int hands_off)
{
    BrDriverCar *mine = &g_aBrRaceCar[s.me];
    unsigned input = hands_off ? s.pad & (PAD_ANALOG_STEER | PAD_ANALOG_GAS) : s.pad | s.press;
    int k, n, ticks = s.tick;
    g_BrX18ABAD0 &= ~0xF0080;           /* the PC game's own keys for its horn and its calls: not in a tick */
    DAT_118eeee4 = 0;
    rm_net_step();
    if (s.left || cut_off()) {
        s.left = 1;
        return;
    }
    if (!s.loaded) {
        s.loaded = 1;
        rm_net_set_loaded();
    }
    if (s.outro) {
        for (k = 0; k < s.n; k++)
            s.now[k] = 0;
        fade_offsets();
        step();
        look();
        return;
    }
    fade_offsets();
    correct();
    if (s.over) {                       /* everybody is home, and nothing can change that */
        s.outro = 1;
        look();
        return;
    }
    n = ticks_to_go();
    if (n == 0 && s.tick == 0) {
        mine->psz1004 = BrStrGet(0xed); /* it waits for the others */
        mine->f1008 = 0.01f;
    }
    if (s.tick - rm_net_input_certain() >= MOST_AHEAD)
        n = 0;
    if (n > 0) {
        rm_net_input_put(s.tick + n - 1, input);
        s.press = 0;
    }
    while (n-- > 0 && s.tick - s.certain < MOST_AHEAD)
        drive(0);
    if (g_rm_net.host)
        rm_net_race_set_tick(s.tick);
    rm_net_race_send();
    if (s.tick == ticks)                /* no tick, but the horns go on */
        for (k = 0; k < s.n; k++)
            g_aBrRaceCar[k].aBody[0].f0206 = g_aBrRaceCar[k].aBody[0].f0207;
    look();
}

void br_net_frame(void)
{
    s.held = 0;
    frame(0);
}

void br_net_held_frame(void)
{
    uint64_t now = host_ticks_ns(), tick = 1000000000u / (unsigned)rm_tick_hz();
    int k, n;
    if (!s.held || now > s.held + 250000000u)
        s.held = now;
    for (n = 0; now >= s.held && n < 4; n++) {
        frame(1);
        s.held += tick;
        while (s.clock >= 1.0) {
            s.clock -= 1.0;
            s.held += 1000000u;
        }
        while (s.clock <= -1.0) {
            s.clock += 1.0;
            s.held -= 1000000u;
        }
    }
    for (k = 0; k < s.n; k++) {         /* (nobody hears it) */
        hush(&g_aBrRaceCar[k].aBody[0]);
        g_aBrRaceCar[k].aBody[0].f0206 = 0;
    }
}

/* ---- this player's controls ---- */
/* a pedal's 15 steps: any of it is one at least */
static unsigned steps(float v)
{
    int n = (int)(v * 15.0f + 0.5f);
    return v <= 0.0f ? 0u : n < 1 ? 1u : n > 15 ? 15u : (unsigned)n;
}

void br_net_pad(unsigned buttons, int x, int y, float gas, float brake, int horn, int reset)
{
    const unsigned short *m = (const unsigned short *)g_BrPadModeBytes;
    s.pad = (buttons & 0xFFFF & ~PAD_NOT_THE_GAMES) | (unsigned)(x & 0xFF) << 16 | (unsigned)(y & 0xFF) << 24;
    if (m && ((m[0] | m[3]) & 0x8000))
        s.pad |= PAD_ANALOG_STEER;
    if (!(buttons & PAD_REVERSE) && ((gas > 0.0f && gas < 1.0f) || (brake > 0.0f && brake < 1.0f)))
        s.pad = (s.pad & 0x00FFFFFFu) | PAD_ANALOG_GAS | steps(gas) << 24 | steps(brake) << 28;
    if (horn)
        s.pad |= RM_NET_HORN;
    if (reset)
        s.press |= RM_NET_RESET;
}

void br_net_view_next(void) { s.view = (s.view + 1) % 3; }

/* ---- its life ---- */
int br_net_car(int i) { return g_rm_net.lobby.player[s.player[i]].car; }

void br_net_setup(int i, int *handling, int *automatic, int *tires, int *suspension)
{
    const RmNetPlayer *p = &g_rm_net.lobby.player[s.player[i]];
    *handling = 1;                      /* the players' own is the menus' for everybody (tgrally's handoff.c) */
    *automatic = p->automatic != 0;
    *tires = p->tires <= 2 ? p->tires : 1;
    *suspension = p->suspension <= 2 ? p->suspension : 1;
}

void br_net_paint(void)
{
    int i;
    for (i = 0; i < s.n; i++) {
        const RmNetPlayer *p = &g_rm_net.lobby.player[s.player[i]];
        BrDriverCar *c = &g_aBrRaceCar[i];
        snprintf(c->szName, sizeof c->szName, "%s", s.name[i]);
        if (!p->coloured)
            continue;
        c->f29AC = p->rgb[0];
        c->f29AD = p->rgb[1];
        c->f29AE = p->rgb[2];
    }
}

void br_net_begin(void)
{
    int i;
    char *c;
    br_net_end();
    memset(&s, 0, sizeof s);
    s.kept = calloc(KEPT, sizeof *s.kept);
    if (!s.kept)
        abort();
    for (i = 0; i < KEPT; i++)
        s.kept[i].tick = -1;
    for (i = 0; i < CARS; i++)
        if (rm_net_is_racer(i)) {
            if (i == g_rm_net.me)
                s.me = s.n;
            snprintf(s.name[s.n], sizeof s.name[s.n], "%.15s", g_rm_net.lobby.player[i].name);
            for (c = s.name[s.n]; *c; c++)
                if (*c == '%')          /* (the engine's text has its colours behind one) */
                    *c = ' ';
            s.player[s.n++] = i;
        }
    for (i = 0; i < s.n; i++) {
        s.was_rec[i] = (BrEntRec *)g_aBrEnts[i].f158;
        g_aBrEnts[i].f158 = &s.rec[i];
    }
    s.race = g_rm_net.lobby.race;
    s.first = -1;
    s.left = s.n < 1;
    s.on = 1;
}

void br_net_end(void)
{
    int i;
    if (!s.on)
        return;
    s.on = 0;
    for (i = 0; i < s.n; i++)
        g_aBrEnts[i].f158 = s.was_rec[i];
    free(s.kept);
    s.kept = 0;
}
