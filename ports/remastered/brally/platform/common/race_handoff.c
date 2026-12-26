/* race_handoff.c: Boss Rally's races, run for another game's front end
 * (host_race.h: Top Gear Rally Remastered, ports/remastered, runs Top Gear
 * Rally's menus and hands each race here).
 *
 * Boss Rally already runs race after race in one process: its menus (app
 * state 4) leave by shutting their phase down, the next frame loads the race
 * (state 3, BrGlRaceStart) and installs BrRaceStep, and after the race and
 * its replay the step re-initialises the session and the menus are built
 * again.  This drives that loop from outside, at BrAppFrame's entry
 * (plat_app_frame):
 *
 *   idle    the menus are up: the thread waits here for a race; one comes,
 *           its settings go where the game's own command line puts them
 *           (chosenTrack= and the rest, br_basedir.c) and the menu phase is
 *           shut down as the attract demo does it
 *   start   the race step is installed: the countdown starts at once (the
 *           game would wait for the start key)
 *   race    the light script's finish-save (5) takes the player's result; the
 *           replay that follows is left at once (its Escape)
 *   back    the menus are up again: the result goes to the caller
 *
 * The attract demos (mode 4: the intro, the credits, the ending, each a
 * recorded race the game plays back) and the end-of-season ceremony (mode 5,
 * on its own track) go the same way.  Any key the caller sends skips one, as
 * the game's own pause key does (the race step's mode 4/5 branch); and the
 * ceremony returns to the menus, not to Boss Rally's own season or ending
 * (the caller has its own).
 *
 * Nothing here runs unless a caller asked for races (br_race_run), or
 * BR_HANDOFF_TEST asks for one (headless checks: the autopilot drives).
 * BR_HANDOFF_AUTOPILOT=1 lets the autopilot drive the caller's races too (a
 * check of the whole round trip).  BR_HANDOFF_TAPS=F:nx,ny[;...] taps at nx,
 * ny (0..1 across the window) F frames after the pause menu opened (a check
 * of the pause menu's taps).
 * Built with the core's flags, for its types. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#include "br_addr32.h"
#include "br_coretypes.h"
#include "slice3_41.h"     /* BrDriverCar, BrDriver */
#include "br_phase.h"
#include "br_race.h"         /* g_brRaceRules */
#include "br_gamestep.h"     /* g_pfnStep */
#include "../host/host.h"    /* host_pad_read */
#include "slice2_25.h"       /* g_brPAA29B8 */
void rm_progress_br(unsigned short *cars, unsigned short *tracks, unsigned short *weather);   /* the app's */
int  rm_progress_gen(void);
int  rm_progress_season_ver(void);
int  rm_progress_season_put_br(const void *p0, const void *p1);
void rm_progress_season_get_br(void *p0, void *p1);
void rm_progress_records_br(void *block);
#include "../host/host_race.h"
#include "pause_options.h"
#include "race_pads.h"
#include "rm_rumble.h"
#include "race_net.h"
#include "../../../remastered/platform/net/rm_net.h"

typedef struct host_mutex host_mutex;   /* host.h (not includable beside the core's Win32 surface) */
typedef struct host_cond host_cond;
host_mutex *host_mutex_new(void);
void        host_mutex_lock(host_mutex *m);
void        host_mutex_unlock(host_mutex *m);
host_cond  *host_cond_new(void);
int         host_cond_wait(host_cond *c, host_mutex *m, uint32_t timeout_ms);
void        host_cond_broadcast(host_cond *c);
void plat_script_autopilot(void);       /* script_game.c */
#ifdef __linux__
/* the renderer's swapchain let go (render/vulkan: Linux, where a window has one
   at a time and both games draw in one); none for the others */
__attribute__((weak)) void brr_window_release(void) {}
#endif
void plat_script_autopilot_off(void);
void plat_script_autopilot_want(int driver, int *want);
void plat_script_autopilot_keys(const int *want);
void plat_script_key(int vk, int dik, int down);   /* script.c */
void rm_menuopts_refresh(void);         /* src/core/menus/rm_menuopts.cpp */

enum { IDLE, START, RACE, BACK };

static host_mutex *s_m;
static host_cond *s_c;
static int s_serving;               /* a caller asked for races: wait for them at the menus */
static int s_menus;                 /* the menus are the app's (br_menus_run): they run, not wait */
static int s_pending, s_done;
static HostRace s_req;
static HostRaceResult s_res, s_res2;   /* the first player's, the second's */
static HostRaceResult s_net_res[RM_NET_PLAYERS];   /* a network race's, each of its cars' */
static int s_phase = IDLE, s_got, s_test;
static int s_skip;                   /* the demo or ceremony was skipped */
static int s_frames;                 /* frames the race step ran (a check's report) */
/* an environment setting read once: these are asked for every race tick */
#define ENV(name) __extension__({ static const char *v_; static int got_; if (!got_) { got_ = 1; v_ = getenv(name); } v_; })

#define PLAYBACK (s_req.mode == HOST_RACE_ATTRACT || s_req.mode == HOST_RACE_SEASON_END)
#define AUTOPILOT ((s_test || ENV("BR_HANDOFF_AUTOPILOT")) && !ENV("BR_PADFAKE"))
static int s_ap_paused;              /* the autopilot let go for the pause menu */
static int s_ap_driving, s_ap_want[4]; /* the autopilot drives the first car this frame, these */

/* (race_pads.c: the first car's record is the autopilot's then, not the keys it
   presses, which are the PC game's and not Remastered's bindings) */
const int *br_handoff_autopilot_want(void) { return s_ap_driving ? s_ap_want : NULL; }
static int s_underway;               /* this race reached its racing light (4): the light script
                                       holds the last race's finish until the step re-inits it */

static void init(void)
{
    if (!s_m) {
        s_m = host_mutex_new();
        s_c = host_cond_new();
    }
}

/* the app's one save (ports/remastered/platform/progress.h), each frame of
   these menus.  The season block holds what Boss Rally has opened, and the masks
   its menus read are copies of it, kept apart from the block; its arcade and
   network modes fill the block's three words for their race, not earned.  The
   championship goes by the game's own AutoSave.brf, which it writes after every
   race and continues from: a save here joins the one save (rm_br_season_saved),
   and when the one save has moved on elsewhere the file is written anew */
static int s_season_seen;

void rm_br_season_saved(void)
{
    if (g_aBrRaceCar[0].pEquip && g_aBrRaceCar[1].pEquip)
        s_season_seen = rm_progress_season_put_br(g_aBrRaceCar[0].pEquip, g_aBrRaceCar[1].pEquip);
}

static void season_out(void)
{
    static unsigned char b[2][0x200];
    char keep[260];
    uint8_t *p0 = g_aBrRaceCar[0].pEquip;
    int v = rm_progress_season_ver();

    if (v == 0 || v == s_season_seen)
        return;
    s_season_seen = v;
    rm_progress_season_get_br(b[0], b[1]);
    snprintf(keep, sizeof keep, "%s", DAT_117a6030);
    strcpy(DAT_117a6030, s_AutoSave_brf);
    g_aBrRaceCar[0].pEquip = b[0];       /* (what the writer writes from) */
    BrMenuSub100709A0();
    g_aBrRaceCar[0].pEquip = p0;
    strcpy(DAT_117a6030, keep);
    if (getenv("RM_LOG"))
        fprintf(stderr, "one save: AutoSave.brf round %d race %d\n", b[0][4], b[0][5]);
}

static void progress(void)
{
    static int gen;
    unsigned char *p = (unsigned char *)g_aBrRaceCar[0].pEquip;
    unsigned short c = 0, t = 0, w = 0;
    int g = rm_progress_gen(), i;

    if (g != gen) {                  /* erased: afresh, as a new session */
        gen = g;
        for (i = 0; i < 2; i++) {
            unsigned char *q = (unsigned char *)g_aBrRaceCar[i].pEquip;
            if (q) {
                *(unsigned short *)(q + 0xf0) = 0x102;
                *(unsigned short *)(q + 0xf2) = 4;
                *(unsigned short *)(q + 0xf4) = 1;
            }
        }
        *(unsigned short *)&DAT_10ac5b38 = 0x102;
        DAT_10ac58f0 = 0x102;
        DAT_100aab84 = 0x102;
        DAT_10ac5d68 = 0x102;
        DAT_10ac5d6c = 4;
        DAT_100aab8c = 4;
    }
    if (p) {
        c = *(unsigned short *)(p + 0xf0);
        t = *(unsigned short *)(p + 0xf2);
        w = *(unsigned short *)(p + 0xf4);
        if (c == 0xffff && t == 0xffff && w == 0xffff)
            c = t = w = 0;
        rm_progress_records_br(p);
    }
    rm_progress_br(&c, &t, &w);
    for (i = 0; i < 2; i++) {
        unsigned char *q = (unsigned char *)g_aBrRaceCar[i].pEquip;
        if (q) {
            *(unsigned short *)(q + 0xf0) |= c;
            *(unsigned short *)(q + 0xf2) |= t;
            *(unsigned short *)(q + 0xf4) |= w;
        }
    }
    *(unsigned short *)&DAT_10ac5b38 |= c;
    *(unsigned short *)((char *)&DAT_10ac5b38 + 2) |= t;
    *(unsigned short *)((char *)&DAT_10ac5b38 + 4) |= w;
    DAT_10ac58f0 |= c;
    DAT_10ac40a0 |= t;
    DAT_100aab84 |= c;
    DAT_100aab8c |= t;
    DAT_10ac5d68 |= c;
    DAT_10ac5d6c |= t;
    season_out();
}

/* the caller's side (another thread): one race, waited for */
int br_race_run(const HostRace *race, HostRaceResult *res)
{
    init();
    host_mutex_lock(s_m);
    s_serving = 1;
    s_req = *race;
    s_done = 0;
    s_pending = 1;
    host_cond_broadcast(s_c);
    while (!s_done)
        host_cond_wait(s_c, s_m, 0xFFFFFFFFu);
    *res = s_res;
    if (race->players == 2)
        res[1] = s_res2;              /* (host_race.h: the second player's beside it) */
    if (race->net)
        memcpy(res, s_net_res, sizeof s_net_res);
    s_done = 0;
    host_mutex_unlock(s_m);
    return 1;
}

/* the caller's side (another thread): the game's menus are the app's until
 * the player chooses the caller's again (br_menus_leave, from the Remaster
 * Options page: menu_options.c); then they wait for races again */
void br_menus_run(void)
{
    init();
    host_mutex_lock(s_m);
    s_menus = 1;
    host_cond_broadcast(s_c);
    while (s_menus)
        host_cond_wait(s_c, s_m, 0xFFFFFFFFu);
    host_mutex_unlock(s_m);
}

/* the game's side: the caller's menus again (its next frame at the menus waits) */
void br_menus_leave(void)
{
    init();
    host_mutex_lock(s_m);
    s_menus = 0;
    host_cond_broadcast(s_c);
    host_mutex_unlock(s_m);
}

int br_menus_own(void) { return s_menus; }

/* the caller is there: from now on the game waits at its menus for races */
void br_race_serve(void)
{
    init();
    host_mutex_lock(s_m);
    s_serving = 1;
    host_cond_broadcast(s_c);
    host_mutex_unlock(s_m);
}

/* BR_HANDOFF_TEST=mode,track,mirrored,weather,laps,car[,piece,players,car2,automatic2,tires2,
 * suspension2,round,race][;...]: races one after another in the one process, driven by the
 * autopilot; each result printed */
static const char *s_test_next;

/* The caller's season in Boss Rally's.  Both games choose a championship's
 * other cars from the first player's season and race (Boss Rally 0x1005C490,
 * Top Gear Rally 0x80225F88: the season's lead car, then the lowest car it
 * opens) and set their pace by them (0x1005E690's table at 0x100B30A8), from
 * bytes 4 and 5 of the first player's season record.  Boss Rally's race start
 * fills that record from its own season (BrSeasonLoad(0): the copy at
 * 0x10AC5A48), which the caller's championship never moves, so the caller's
 * season and race go in after it and before the race step chooses the cars;
 * Boss Rally's own are put back when the race is over, so its season and
 * saves see nothing of it */
static unsigned char s_season_kept[2][2];
static int s_season_set;

static void season_in(const HostRace *r)
{
    int i;
    s_season_set = 0;
    if (r->mode != HOST_RACE_CHAMPIONSHIP || r->round < 0 || r->round > 5 || r->race < 0 || r->race > 3)
        return;
    for (i = 0; i < 2; i++)
        if (!g_aBrRaceCar[i].pEquip)
            return;
    for (i = 0; i < 2; i++) {
        s_season_kept[i][0] = g_aBrRaceCar[i].pEquip[4];
        s_season_kept[i][1] = g_aBrRaceCar[i].pEquip[5];
        g_aBrRaceCar[i].pEquip[4] = (unsigned char)r->round;
        g_aBrRaceCar[i].pEquip[5] = (unsigned char)r->race;
    }
    s_season_set = 1;
}

static void season_back(void)
{
    int i;
    if (!s_season_set)
        return;
    s_season_set = 0;
    for (i = 0; i < 2; i++) {
        if (!g_aBrRaceCar[i].pEquip)
            continue;
        g_aBrRaceCar[i].pEquip[4] = s_season_kept[i][0];
        g_aBrRaceCar[i].pEquip[5] = s_season_kept[i][1];
    }
}

static int test_request(void)
{
    const char *e = s_test ? s_test_next : getenv("BR_HANDOFF_TEST");
    HostRace r;
    if (!e || !*e)
        return 0;
    memset(&r, 0, sizeof r);
    r.handling = 1;
    r.automatic = 1;
    r.tires = 1;
    r.suspension = 1;
    r.car2 = -1;
    r.automatic2 = r.automatic;
    r.tires2 = r.tires;
    r.suspension2 = r.suspension;
    if (sscanf(e, "%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &r.mode, &r.track, &r.mirrored, &r.weather, &r.laps,
               &r.car, &r.piece, &r.players, &r.car2, &r.automatic2, &r.tires2, &r.suspension2, &r.round,
               &r.race) < 6)
        return 0;
    s_test = 1;
    s_test_next = strchr(e, ';') ? strchr(e, ';') + 1 : "";
    s_req = r;
    s_pending = 1;
    return 1;
}

/* the weather: both games number it alike (sunny, foggy, rainy, snowy, night;
 * Boss Rally's strings 131-135), and BrRaceDifficultySet (0x100627B0) sets
 * the same four flags in the same order as Top Gear Rally's BrRaceSetKind */
/* the race's settings, where the game's command line and menus put them */
static void controls(void);
static void configure(const HostRace *r)
{
    int track = r->track + (r->mirrored ? 6 : 0);
    g_brRaceRules.mode = r->mode >= 0 && r->mode <= HOST_RACE_SEASON_END ? r->mode : HOST_RACE_ARCADE;
    if (r->mode == HOST_RACE_ATTRACT)
        g_5bc760 = r->piece;          /* 0 the intro, 1 the credits, 2 the ending */
    g_Br0B380C = track;
    g_226e7c = r->car;
    g_226e80 = r->weather;
    g_7b320 = r->handling;
    g_7b324 = r->automatic;
    g_7b32c = r->tires;
    g_7b328 = r->suspension;
    g_CBE8 = r->laps > 0 ? r->laps : 3;
    g_brRaceNEntrant = r->players == 2 && r->mode <= HOST_RACE_PRACTICE ? 2 : 1;
    if (r->net)
        g_brRaceRules.mode = HOST_RACE_ARCADE;    /* (its race of people: as many cars as the lobby has: race_net.c) */
    {   /* the speed in the app's units (the pause screen's), as the game's own
           setting has it: non-zero miles (br_hudscene.c, HUD_f0ADF60) */
        extern int DAT_100ad768;
        int rm_option(int which);
        DAT_100ad768 = rm_option(8 /* RM_OPT_UNITS */) == 1 /* RM_UNITS_MPH */;
    }
    if (getenv("BR_HANDOFF_BINDINGS")) {          /* each profile's first actions' bindings */
        int pr, a;
        for (pr = 0; pr < 4; pr++) {
            fprintf(stderr, "handoff: profile %d:", pr);
            for (a = 0; a < 12; a++)
                fprintf(stderr, " %d=%04x/%04x/%04x", a, g_BrCtrlCfg.profile[pr].e[a][0],
                        g_BrCtrlCfg.profile[pr].e[a][1], g_BrCtrlCfg.profile[pr].e[a][2]);
            fprintf(stderr, "\n");
        }
    }
    controls();
}

/* the race's controls: touch reaches the game as the joystick (dx.c), in the
   gamepad profile (2: the stick's x steers, button 0 accelerates, button 1
   brakes); a desktop's keyboard drives the keyboard profile (0: the arrows),
   its pad the gamepad profile while one is connected (looked at every frame);
   the headless check drives the keys */
static void controls(void)
{
    int pr;
#if defined(__APPLE__) && TARGET_OS_IPHONE
    pr = 2;
#else
    host_pad p;
    pr = host_pad_read(&p) ? 2 : 0;
#endif
    if (AUTOPILOT)
        pr = 0;
    if (g_BrCtrlCfg.active != pr || g_BrPadModeBytes != (const unsigned char *)&g_BrCtrlCfg.profile[pr]) {
        g_BrCtrlCfg.active = pr;
        g_BrPadModeBytes = (const unsigned char *)&g_BrCtrlCfg.profile[pr];
    }
}

/* ---- Europe's and Japan's FINISH! cheat, on the first player's own controls ------------
 * The cartridges watch the first pad for d-pad up, up, right, A, C-down, d-pad right, each
 * let go before the next, and end the race there: every lap done, the first player first
 * and the second second.  Remastered watches the actions that play those buttons' parts
 * (controls.h): Gear Up, Gear Up, Steer Right, Accelerate, Change View, Steer Right, and
 * finishes the players' cars as Boss Rally's finish line does (br_race.c), every lap
 * counted and the time as it stands. */
unsigned rm_player_actions(int player, const unsigned char *dik, const host_pad *pad);   /* the app's */
extern uint8_t g_plat_dik[256];         /* br_os_window.c: scan codes held down */
enum { ACT_ACCEL = 1 << 0, ACT_RIGHT = 1 << 4, ACT_GEAR_UP = 1 << 5, ACT_VIEW = 1 << 7 };
static const unsigned k_finish[] = {    /* newest first, as the cartridges keep them */
    ACT_RIGHT, 0, ACT_VIEW, 0, ACT_ACCEL, 0, ACT_RIGHT, 0, ACT_GEAR_UP, 0, ACT_GEAR_UP, 0,
};
#define NFINISH (int)(sizeof k_finish / sizeof k_finish[0])
static unsigned s_hist[NFINISH];        /* the first player's actions, a change each, newest first */

static void finish_now(void)
{
    int k, i, n = br_race_humans(), fresh = 0;
    for (k = 0; k < n; k++)
        if (!(g_aBrRaceDriver[k].f68 & BR_DRIVER_SKIP))
            fresh++;
    for (i = n; i < g_brRaceNDriver; i++)      /* (any car already in: behind them) */
        if ((g_aBrRaceDriver[i].f68 & BR_DRIVER_SKIP) && g_aBrRaceDriver[i].pCar)
            g_aBrRaceDriver[i].pCar->fFF8 += fresh;
    for (k = 0; k < n; k++) {
        BrDriver *d = &g_aBrRaceDriver[k];
        BrDriverCar *c = d->pCar;
        if (d->f68 & BR_DRIVER_SKIP)
            continue;
        d->f68 |= BR_DRIVER_SKIP;          /* (the driver's lap and clock are the car's, copied each frame) */
        if (c) {
            c->lap = c->lapB = g_CBE8;      /* the time stands as it is, as on the cartridges */
            c->f29B0 = 0.9f;
            c->fFF8 = k;
            c->pszBanner = g_brRaceRules.mode == 6 ? (char *)"" : BrStrGet(g_aBrRacePlaceMsg[k]);
            c->f1000 = 5.0f;
        }
        g_brRaceNFinished++;
    }
}

/* one racing frame: the first player's actions into the history; the race ends on the
   sequence's last press */
static void finish_cheat(void)
{
    host_pad p;
    int has = host_pad_read_n(0, &p), i;
    unsigned m = rm_player_actions(0, g_plat_dik, has ? &p : NULL);
    if (getenv("BR_FINISH_ACTS")) {      /* (a check: BR_FINISH_ACTS=F:mask,... the actions at race frame F) */
        const char *e = getenv("BR_FINISH_ACTS");
        int f;
        unsigned v;
        m = 0;
        while (e && sscanf(e, "%d:%x", &f, &v) == 2) {
            if (s_frames >= f)
                m = v;
            e = strchr(e, ',');
            e = e ? e + 1 : NULL;
        }
    }
    if (m == s_hist[0])
        return;
    memmove(s_hist + 1, s_hist, sizeof s_hist - sizeof s_hist[0]);
    s_hist[0] = m;
    for (i = 0; i < NFINISH && s_hist[i] == k_finish[i]; i++)
        ;
    if (i == NFINISH) {
        fprintf(stderr, "FINISH!\n");
        memset(s_hist, 0, sizeof s_hist);
        finish_now();
    }
}

static void result_of(int k, HostRaceResult *r)
{
    BrDriverCar *car = g_aBrRaceDriver[k].pCar;
    int i, n;
    memset(r, 0, sizeof *r);
    r->outcome = HOST_RACE_FINISHED;
    if (!car)
        return;
    r->place = car->fFF8;
    r->laps = car->lap;
    r->total = car->tFinal;
    r->best = car->tBest;
    r->best_lap = car->lapBest;
    n = car->lap < 12 ? car->lap : 12;
    for (i = 0; i < n; i++)
        r->lap[i] = car->aLapTime[i];
}

/* the players' outcomes (the second's when two raced: the second driver, the
   second human car) */
static void result(void)
{
    if (br_net_on()) {
        int k;
        memset(s_net_res, 0, sizeof s_net_res);
        for (k = 0; k < br_net_cars(); k++)
            result_of(k, &s_net_res[k]);
        s_res = s_net_res[br_net_me()];
        return;
    }
    result_of(0, &s_res);
    if (g_brRaceNEntrant > 1)
        result_of(1, &s_res2);
    else
        memset(&s_res2, 0, sizeof s_res2);
}

static int s_raced_track, s_raced_weather, s_raced_mode;

static void finish(void)
{
    if (s_test) {
        int i;
        fprintf(stderr, "handoff: %d frames, mode %d track %d weather %d: %s, place %d, laps %d, total %.2f, best %.2f (lap %d):",
                s_frames, s_raced_mode, s_raced_track, s_raced_weather,
                s_res.outcome == HOST_RACE_FINISHED ? "finished" : "left", s_res.place + 1, s_res.laps,
                s_res.total, s_res.best, s_res.best_lap + 1);
        for (i = 0; i < s_res.laps && i < 12; i++)
            fprintf(stderr, " %.2f", s_res.lap[i]);
        if (s_req.players == 2)
            fprintf(stderr, "; player 2: place %d, laps %d, total %.2f", s_res2.place + 1, s_res2.laps, s_res2.total);
        fprintf(stderr, "\n");
        if (!*s_test_next)
            exit(0);
        return;
    }
    host_mutex_lock(s_m);
    s_done = 1;
    s_pending = 0;
    host_cond_broadcast(s_c);
    host_mutex_unlock(s_m);
}

/* 1 while the player drives: the race on, not its replay, not paused, not yet
 * finished (a touch host steers then; elsewhere a touch is a menu's) */
int br_race_driving(void)
{
    /* (a caller's race, or one the game's own menus started while they are the app's) */
    return (s_phase == RACE || (s_phase == IDLE && s_menus && g_brRaceRules.mode != 4)) &&
           g_pfnStep == (BrGameStepFn)BrRaceStep && DAT_105ccb68[8] == 0 &&
           g_BrX06909B4 == 0 && g_brRaceLights < 5;
}

/* a key pressed for a moment, for the race's own menus (the pause menu reads
 * the keyboard): BR_KEY_* */
static const struct { int vk, dik; } k_keys[] = {
    { 0x26, 0xC8 }, { 0x28, 0xD0 }, { 0x25, 0xCB }, { 0x27, 0xCD },   /* the arrows */
    { 0x0D, 0x1C }, { 0x1B, 0x01 },                                    /* Return, Escape */
};
static volatile int s_key = -1, s_key_frames;

void br_race_key(int key)
{
    if (key >= 0 && key < (int)(sizeof k_keys / sizeof k_keys[0]))
        s_key = key;
}

/* a tap at nx, ny (0..1 across the game's screen), from another thread: taken
 * by the next frame (taps) */
static volatile int s_tap, s_tap_menu;
static volatile float s_tap_x, s_tap_y;

void br_race_tap(float nx, float ny)
{
    s_tap_x = nx;
    s_tap_y = ny;
    s_tap_menu = 0;
    s_tap = 1;
}

/* a mouse click: the same on the pause menu, nothing elsewhere */
void br_race_click(float nx, float ny)
{
    s_tap_x = nx;
    s_tap_y = ny;
    s_tap_menu = 1;
    s_tap = 1;
}

/* a touch on the game's own menus while they are the app's: the pointer
 * there and a click, as a mouse would (the button down the frame after the
 * pointer moved, up two frames later) */
void plat_mouse_abs(int x, int y);      /* dx.c */
void plat_mouse_button(int down);
static int s_menu_click;                 /* frames into the click */

static void menu_click(void)
{
    if (s_menu_click <= 0)
        return;
    if (s_menu_click == 3)
        plat_mouse_button(1);
    else if (s_menu_click == 1)
        plat_mouse_button(0);
    s_menu_click--;
}

/* the pause menu's rows and the Remaster Options page take it
 * (pause_options.c); on the game's own menus while they are the app's a
 * touch clicks where it lands; anywhere else in a race it is Return, as before */
static void taps(void)
{
    int press = 0;
    menu_click();
    if (!s_tap)
        return;
    s_tap = 0;
    if (s_menus && s_phase == IDLE && DAT_105ccb68[21] == 4 && g_brPAA29B8 != 0) {
        if (!s_tap_menu) {           /* (a mouse's click is the game's own already) */
            static const float all[4] = { 0, 0, 640, 480 };
            float gx, gy;
            plat_tap_to_game(s_tap_x, s_tap_y, all, &gx, &gy);
            plat_mouse_abs((int)gx, (int)gy);
            s_menu_click = 4;
        }
        return;
    }
    if (g_BrX06909B4 == 1) {
        if (rm_pause_tap(s_tap_x, s_tap_y, g_scrW4 / 2, g_brRaceCueBase, &press) && press)
            s_key = BR_KEY_ENTER;
        return;
    }
    if (!s_tap_menu)
        s_key = BR_KEY_ENTER;
}

static void keys(void)
{
    static int down = -1;
    if (s_phase == RACE && PLAYBACK)
        return;                      /* (read as a skip, plat_race_frame) */
    if (down >= 0 && --s_key_frames <= 0) {
        plat_script_key(k_keys[down].vk, k_keys[down].dik, 0);
        down = -1;
    }
    if (down < 0 && s_key >= 0) {
        down = s_key;
        s_key = -1;
        s_key_frames = 3;
        plat_script_key(k_keys[down].vk, k_keys[down].dik, 1);
    }
}

/* BR_HANDOFF_TAPS: each tap at its frame after the pause menu opened */
static void check_taps(void)
{
    static int opened = -1;
    static const char *next;
    int f;
    float x, y;
    if (!ENV("BR_HANDOFF_TAPS"))
        return;
    if (g_BrX06909B4 == 0) {
        opened = -1;
        return;
    }
    if (opened < 0) {
        opened = s_frames;
        if (!next)
            next = ENV("BR_HANDOFF_TAPS");
    }
    if (next && *next && sscanf(next, "%d:%f,%f", &f, &x, &y) == 3 && s_frames - opened == f) {
        fprintf(stderr, "handoff: tap %.4f %.4f\n", x, y);
        br_race_tap(x, y);
        next = strchr(next, ';') ? strchr(next, ';') + 1 : "";
    }
}

/* the second player's car, for the race step's set-up (race_pads.h) */
int br_race_car2(int car)
{
    return s_phase == RACE && s_req.players == 2 && s_req.car2 >= 0 && s_req.car2 < 16 ? s_req.car2 : car;
}

void br_race_setup2(int *handling, int *automatic, int *tires, int *suspension)
{
    if (s_phase != RACE || s_req.players != 2)
        return;
    *handling = s_req.handling;
    *automatic = s_req.automatic2;
    *tires = s_req.tires2;
    *suspension = s_req.suspension2;
    if (getenv("RM_LOG"))
        fprintf(stderr, "handoff: player 2 set-up: handling %d automatic %d tires %d suspension %d\n", *handling,
                *automatic, *tires, *suspension);
}

/* ---- the players' cars as the caller's menus painted them (host_race.h) ----
 * The colour is the car's own (+0x29AC, which the race's reset fills from the
 * game's table of sixteen): the car's load tints its bitmaps with it and paints
 * its palettes, and the HUD's dots and the damage read it after.
 * The textures, when they come too, go into the car's file before it is fixed
 * up.  It is the cartridge's model behind a 0x8000-byte header: a table of 0x24
 * byte records (texels, palette, size, kind) and display lists that bind the
 * same texels, each one's palette straight after it.  Cars here may share one
 * palette among parts the caller paints apart (the Type-MT's body), so each of
 * the caller's palettes gets a place of its own at the slot's end, which no car's
 * file reaches, and the records and the lists are turned to it. */
static void paint_colours(void)
{
    int i, n = s_req.players == 2 ? 2 : 1;
    if (br_net_on()) {               /* (the lobby has everybody's) */
        br_net_paint();
        return;
    }
    for (i = 0; i < n; i++) {
        const HostCarPaint *c = &s_req.paint[i];
        if (!c->coloured)
            continue;
        g_aBrRaceCar[i].f29AC = c->colour[0];
        g_aBrRaceCar[i].f29AD = c->colour[1];
        g_aBrRaceCar[i].f29AE = c->colour[2];
    }
}

#define RCA_SLOT  0x15F88               /* a model slot */
#define RCA_MODEL 0x8000                /* the model in the file */
#define RCA_BASE  0x803C8000u           /* the address it was made for */
#define RCA_PARTS 64

static uint32_t rca_rd(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void rca_wr(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}
/* an address in the model as an offset in the file; 0: not `size' bytes of it */
static uint32_t rca_at(uint32_t a, uint32_t size)
{
    uint32_t o = a - RCA_BASE;
    return a >= RCA_BASE && o < RCA_SLOT - RCA_MODEL && size <= RCA_SLOT - RCA_MODEL - o ? o + RCA_MODEL : 0;
}

/* a part's indices as the cartridge keeps them, two to a byte; step 2: its half-size level */
static void rca_texels(uint8_t *to, int pitch, const HostCarPart *p, int step)
{
    int x, y;
    for (y = 0; y * step < p->h; y++) {
        int xr = p->swapped && (y & 1) ? 4 : 0;
        for (x = 0; x * step < p->w; x++) {
            uint8_t *b = &to[y * pitch + ((x >> 1) ^ xr)];
            int v = p->idx[y * step * p->stride + x * step] & 15;
            *b = (uint8_t)(x & 1 ? (*b & 0xF0) | v : (*b & 0x0F) | v << 4);
        }
    }
}

int br_race_paint(void *file, int slot)
{
    uint8_t *f = file, *rec;
    const HostCarPaint *c;
    const unsigned int *pal[RCA_PARTS];
    int use[RCA_PARTS];                 /* each part's palette among them; -1: the part stays as it is */
    uint32_t tab, pals, a;
    int n, np = 0, i, k, done = 0;

    if (s_phase != RACE || s_req.mode == HOST_RACE_ATTRACT || slot < 0 ||
        (br_net_on() ? slot != br_net_me() : slot >= (s_req.players == 2 ? 2 : 1)))
        return 0;
    c = &s_req.paint[br_net_on() ? 0 : slot];    /* (a network race: this machine's own car) */
    n = (int)rca_rd(f + RCA_MODEL + 0x10);
    if (c->nparts <= 0 || n != c->nparts || n > RCA_PARTS ||
        !(tab = rca_at(rca_rd(f + RCA_MODEL + 0x14), (uint32_t)n * 0x24)))
        return 0;
    for (i = 0; i < n; i++) {
        const HostCarPart *p = &c->part[i];
        rec = f + tab + i * 0x24;
        use[i] = -1;
        /* (the few-pixel parts differ between the games, and hold no livery) */
        if (!p->idx || p->w * p->h < 64 || (rca_rd(rec + 0x20) >> 24 & 15) != 1 || rca_rd(rec + 4) == 0 ||
            (rec[0x0C] << 8 | rec[0x0D]) != p->w || (rec[0x0E] << 8 | rec[0x0F]) != p->h)
            continue;
        for (k = 0; k < np && pal[k] != p->pal; k++)
            ;
        if (k == np)
            pal[np++] = p->pal;
        use[i] = k;
    }
    pals = (RCA_SLOT - (uint32_t)np * 32) & ~31u;
    for (k = 0; k < np; k++)
        for (i = 0; i < 16; i++) {
            const uint8_t *q = (const uint8_t *)&pal[k][i];
            unsigned v = (q[0] * 31u + 127) / 255 << 11 | (q[1] * 31u + 127) / 255 << 6 |
                         (q[2] * 31u + 127) / 255 << 1 | (q[3] >= 128);
            f[pals + k * 32 + i * 2] = (uint8_t)(v >> 8);
            f[pals + k * 32 + i * 2 + 1] = (uint8_t)v;
        }
    for (i = 0; i < n; i++) {
        const HostCarPart *p = &c->part[i];
        int pitch = (p->w / 2 + 7) & ~7, half = (p->w / 4 + 7) & ~7;
        uint32_t base = (uint32_t)(pitch * p->h), mip = (uint32_t)(half * ((p->h + 1) / 2)), size;
        if (use[i] < 0)
            continue;
        rec = f + tab + i * 0x24;
        size = rca_rd(rec + 0x20) & 0x3FFFF;        /* (0: a part without texels, its address another's) */
        if (size < base + mip)
            mip = 0;
        a = rca_at(rca_rd(rec), base + mip);
        if (size < base || !a || a + base + mip > pals) {
            use[i] = -1;
            continue;
        }
        rca_texels(f + a, pitch, p, 1);
        if (mip)
            rca_texels(f + a + base, half, p, 2);
        rca_wr(rec + 4, RCA_BASE + pals - RCA_MODEL + (uint32_t)use[i] * 32);
        done++;
    }
    /* the display lists: three levels of ten at +0x18, the wheels' nine at +0xBC */
    for (k = 0; k < 39; k++) {
        uint32_t to = 0;
        a = rca_at(rca_rd(f + RCA_MODEL + (k < 30 ? 0x18 + k * 4 : 0xBC + (k - 30) * 4)), 8);
        for (; a && a + 8 <= RCA_SLOT && f[a] != 0xB8; a += 8) {
            if (f[a] != 0xFD)
                continue;
            if (to) {                   /* the palette of the texture just bound */
                rca_wr(f + a + 4, to);
                to = 0;
                continue;
            }
            for (i = 0; i < n; i++)
                if (use[i] >= 0 && rca_rd(f + tab + i * 0x24) == rca_rd(f + a + 4)) {
                    to = rca_rd(f + tab + i * 0x24 + 4);
                    break;
                }
        }
    }
    if (getenv("RM_LOG"))
        fprintf(stderr, "handoff: player %d's livery: %d of %d parts, %d palettes\n", slot + 1, done, n, np);
    return done > 0;
}

/* a race the game's own menus started, while they are the app's: the players
   drive with the app's controls, as in the caller's races (race_pads.c; its
   recorded demos play themselves).  The pause menu's "quit game" closes the
   app, as the game's quit does (BrExt_10038F30); on the iPhone, where an app
   does not close itself, it ends the race */
static void own_race(int racing)
{
    static int on;
    int drive = racing && g_brRaceRules.mode != 4;
    if (drive != on) {
        br_race_pads_on(drive);
        on = drive;
    }
    if (drive) {
        static int n;
        BrDriverCar *c = g_aBrRaceDriver[0].pCar;
        controls();
        if (c && ++n % 300 == 0 && getenv("RM_LOG"))   /* (a check: the player's car under the app's controls) */
            fprintf(stderr, "handoff: own race frame %d lights %d lap %d along %.0f speed %.1f\n", n,
                    g_brRaceLights, c->lap, c->fFF4, hypotf(c->f1024.x, c->f1024.y));
#if defined(__APPLE__) && TARGET_OS_IPHONE
        if (DAT_105ccb68[12] == 2)
            DAT_105ccb68[12] = 1;
#endif
    }
}

/* the iPhone's menus (RM_PHONE=1: a check of them anywhere): no Quit, no
 * Multiplayer (BrUiRootEnter_100425E0.cpp), no Quit Game on the pause menu */
int rm_phone(void)
{
#if defined(__APPLE__) && TARGET_OS_IPHONE
    return 1;
#else
    static int e = -1;
    if (e < 0)
        e = getenv("RM_PHONE") != NULL;
    return e;
#endif
}

int rm_pause_rows(void) { return rm_phone() ? 6 : 7; }

/* Boss Rally's strings that name a key, naming instead what the first player has
 * that control on (controls.h): the replay's "Press ESC to exit" (244) is the
 * Pause / Start control, which leaves it (pad_keys, below); the key, or the pad
 * button while a pad is plugged in; on the iPhone a tap.  NULL: the game's own
 * string. */
int rm_bind(int player, int act, int kind);
const char *rm_bind_label(int kind, int code, char *buf, int n);
const char *rm_br_string(int id)
{
    host_pad p;
    int pad;
    const char *e = getenv("RM_PROMPT");        /* (a check: key, pad or touch) */
    if (id != 244)
        return NULL;
#if defined(__APPLE__) && TARGET_OS_IPHONE
    if (!e)
        e = "touch";
#endif
    if (e && !strcmp(e, "touch"))
        return "%wwTap to exit";             /* (a tap is Return: taps) */
    /* any key or button leaves a demo (pad_keys) */
    pad = e ? !strcmp(e, "pad") : host_pad_read(&p);
    return pad ? "%wwPress any button to exit" : "%wwPress any key to exit";
}

/* the first player's controls (controls.h) on Boss Rally's own screens, which
 * read keys: on its menus while they are the app's, Up, Down and the steering
 * are the arrow keys and Accelerate / Select Return (the menus have no key for
 * Back: the page's Back row is chosen as any other); in a race Pause / Start is
 * the game's pause key, Escape; on the pause menu the arrows and Return as on
 * the menus (straight into its presses, rm_pause_note), and Brake / Back or
 * Pause / Start close it (Back on the Remaster Options page: that page); in a demo Pause /
 * Start is Escape, which leaves it (the menu has no key
 * for that: its Continue row, or a network player's resume, the same steps,
 * DAT_105ccb68[6]).  Each
 * key is held as long as its control is (the menus repeat a held arrow
 * themselves); a control already held when the screen comes up counts only
 * once it has been let go (the accelerator held into the pause menu). */
enum { PK_NONE, PK_MENUS, PK_RACE, PK_PAUSED, PK_DEMO };
void rm_player_menu(int player, const unsigned char *dik, const host_pad *pad, unsigned short *buttons,
                    int *sx, int *sy);   /* the app's (controls.h) */

static void pad_keys(int ctx)
{
    static const struct { int vk, dik; } k[] = {
        { 0x26, 0xC8 }, { 0x28, 0xD0 }, { 0x25, 0xCB }, { 0x27, 0xCD }, { 0x0D, 0x1C }, { 0x1B, 0x01 },
    };
    static int was[7], frame, prev = PK_NONE;
    static unsigned block;
    int want[7] = { 0, 0, 0, 0, 0, 0, 0 }, i, has, x, y;
    unsigned short b;
    unsigned now = 0;
    host_pad p;
    const char *e = ENV("RM_MENUPAD");
    has = host_pad_read(&p);
    frame++;
    if (e) {        /* (a check: RM_MENUPAD=F:buttons[;...], the pad's buttons from frame F on) */
        unsigned v0 = 0;
        for (; *e; e = strchr(e, ';') ? strchr(e, ';') + 1 : e + strlen(e)) {
            int f = 0;
            unsigned v = 0;
            if (sscanf(e, "%d:%x", &f, &v) == 2 && f <= frame)
                v0 = v;
        }
        memset(&p, 0, sizeof p);
        p.buttons = v0;
        has = 1;
    }
    rm_player_menu(0, g_plat_dik, has ? &p : NULL, &b, &x, &y);
    if (ctx == PK_MENUS || ctx == PK_PAUSED) {
        want[0] = y > 40;
        want[1] = y < -40;
        want[2] = x < -40;
        want[3] = x > 40;
        want[4] = (b & 0x8000) != 0;                      /* A */
    }
    if (ctx == PK_PAUSED)
        want[6] = (b & 0x4000) || (b & 0x1000);           /* B, Start: resume */
    if (ctx == PK_DEMO) {
        /* a demo: any key or button leaves it (as the attract demos always did) */
        for (i = 1; i < 256 && !want[5]; i++)
            want[5] = g_plat_dik[i] != 0;
        if (has && p.buttons)
            want[5] = 1;
    }
    /* (no Start in a race or a demo: the app's pause screen has the controller's Menu
       button and Escape, and holds the race: plat_race_frame) */
    for (i = 0; i < 7; i++)
        now |= (unsigned)want[i] << i;
    if (ctx != prev) {
        block = now;
        prev = ctx;
    }
    block &= now;
    now &= ~block;
    for (i = 0; i < 7; i++) {
        int on = (now >> i) & 1;
        if (on != was[i] && ctx == PK_PAUSED) {
            /* the pause menu: its presses straight in (up, down, left, right, Return,
               and Back: the Remaster Options page's close, else the race's resume) */
            static const int k_bits[5] = { 0x1000, 0x2000, 1, 2, 0x8000 };
            if (on && i < 5)
                rm_pause_note(k_bits[i]);
            else if (on && i == 6) {
                if (rm_pause_active() && (b & 0x4000))
                    rm_pause_note(0x4000);
                else
                    DAT_105ccb68[6] = 1;
            }
            was[i] = on;
            continue;
        }
        if (on != was[i]) {
            if (i == 5 && ctx == PK_DEMO) {
                if (on)
                    br_race_key(5);       /* (a demo's skip: the host's keys come this way) */
            } else if (i < 6)
                plat_script_key(k[i].vk, k[i].dik, on);
            else if (on)
                DAT_105ccb68[6] = 1;
            was[i] = on;
        }
    }
}

/* The races' tick rate: Top Gear Rally Remastered runs Boss Rally's simulation
 * at 60 ticks a second where the game ran 30 (RM_TICK=30: the game's own, its
 * values exactly).  What the game made a constant of its 30 (the physics' step,
 * the tick clock's period, the frame clock's fixed step, the blend between two
 * ticks' snapshots) asks here instead, a network race's too (its clock, the
 * ticks its packets carry, counts at the rate: rm_ms_to_ticks). */
static int s_tick_hz;

int rm_tick_hz(void)
{
    if (!s_tick_hz) {
        const char *e = getenv("RM_TICK");
        s_tick_hz = e && atoi(e) == 30 ? 30 : 60;
    }
    return s_tick_hz;
}

/* the step, seconds: 1/30 the game's own float */
float rm_tick_dt(void) { return rm_tick_hz() == 30 ? 0.03333333507180214f : 0.016666667535901070f; }

/* (a network race: the same bits on every machine, race_net.c) */
#define POW(x, y) (br_net_on() ? br_net_pow(x, y) : pow(x, y))

/* a fraction taken every tick, the same a second at this rate (rm_tick.h) */
float rm_per_tick(float k)
{
    if (rm_tick_hz() == 30)
        return k;
    return (float)(1.0 - POW(1.0 - (double)k, 30.0 / rm_tick_hz()));
}

/* an amount added every tick, the same a second at this rate (rm_tick.h) */
float rm_step(float x)
{
    if (rm_tick_hz() == 30)
        return x;
    return (float)((double)x * 30.0 / rm_tick_hz());
}

/* a factor applied every tick, the same a second at this rate (rm_tick.h) */
float rm_per_tick_mul(float s)
{
    if (rm_tick_hz() == 30 || !(s > 0.0f))
        return s;
    return (float)POW((double)s, 30.0 / rm_tick_hz());
}

/* milliseconds as ticks of the rate, and back: the game's own sums at 30
   (3 a tenth of a second, a tick 33 ms; BrTicks30FromMs) */
unsigned rm_ms_to_ticks(unsigned ms)
{
    if (rm_tick_hz() == 30)
        return 3u * (ms / 100u) + (ms % 100u) / 33u;
    return (unsigned)((unsigned long long)ms * (unsigned)rm_tick_hz() / 1000u);
}

int rm_ticks_to_ms(int t)
{
    if (rm_tick_hz() == 30)
        return (t % 3) * 0x21 + (t / 3) * 100;
    return (int)((long long)t * 1000 / rm_tick_hz());
}

/* the race ticks counted (plat_race_frame), for rm_tick_whole */
static unsigned s_ticks;

int rm_tick_whole(void)
{
    if (br_net_on())
        return br_net_tick_whole(rm_tick_hz() / 30);
    return s_ticks % (unsigned)(rm_tick_hz() / 30) == 0;
}

/* the tick clock's period, milliseconds, k = 0, 1, 2 in turn (the game's 33, 33, 34) */
int rm_tick_ms(int k)
{
    static const int t30[3] = { 33, 33, 34 }, t60[3] = { 17, 17, 16 };
    int ms = rm_tick_hz() == 30 ? t30[k] : t60[k];
    return br_net_on() ? br_net_tick_ms(ms) : ms;
}

/* BR_TICKLOG=1 (a check): on stderr, each race tick from the racing light on, the race
 * clock and the first cars' place on the track, position and speed; two runs'
 * files compare tick for tick (the same race at another tick rate: by clock) */
static void ticklog(void)
{
    static int on = -1;
    FILE *f = stderr;
    int k, n;
    if (on < 0)
        on = getenv("BR_TICKLOG") != NULL;
    if (!on || g_pfnStep != (BrGameStepFn)BrRaceStep || g_brRaceLights < 4 || DAT_105ccb68[8] != 0)
        return;
    fprintf(f, "TICK %u %.4f", (*(unsigned int *)&DAT_106ec768), g_brRaceFlyStep);
    n = g_BrCarCount < 4 ? g_BrCarCount : 4;
    for (k = 0; k < n; k++) {
        BrDriverCar *c = &g_aBrRaceCar[k];
        fprintf(f, " | %d %.3f %.3f %.3f %.3f %.3f %.3f %.3f", c->lap, c->fFF4, c->pos.x, c->pos.y, c->pos.z,
                c->f1024.x, c->f1024.y, c->f1024.z);
    }
    if (getenv("BR_TICKLOG_CAR")) {             /* the first car's drive: gear, revs, wheels down, upright */
        BrDriverCar *c = &g_aBrRaceCar[0];
        fprintf(f, " || g%d rpm %.0f w %d %d %d %d up %.2f rs %d", c->fE70, c->f0E24,
                *(int *)&c->aBody[0].rb.child[0]->f1B4, *(int *)&c->aBody[0].rb.child[1]->f1B4,
                *(int *)&c->aBody[0].rb.child[2]->f1B4, *(int *)&c->aBody[0].rb.child[3]->f1B4,
                c->aBody[0].rb.m.m[2][2], *(int *)&c->aBody[0].f01F8);
        fprintf(f, " spin %.2f %.2f %.2f %.2f tq %.1f %.1f fe68 %.1f", c->aBody[0].rb.child[0]->f1C4,
                c->aBody[0].rb.child[2]->f1C4, c->aBody[0].rb.child[0]->f1CC, c->aBody[0].rb.child[2]->f1CC,
                c->aBody[0].rb.child[0]->f1CC, c->aBody[0].rb.child[2]->f1CC, c->fE68);
        fprintf(f, " steer %.4f wa %.4f %.4f yaw %.3f", c->f0E20, c->aBody[0].rb.child[0]->f1C0,
                c->aBody[0].rb.child[2]->f1C0, c->aBody[0].rb.st.angVel.z);
    }
    if (getenv("BR_TICKLOG_CAM")) {             /* the chase camera: its angle off its car's own line behind, degrees */
        int best = -1;                          /* its car: the one the camera's place is nearest (only the viewed car's moves) */
        float bd = 0, bs = 1.0f;
        for (k = 0; k < g_BrCarCount; k++) {
            BrDriverCar *c = &g_aBrRaceCar[k];
            const float *ax = (const float *)c, *cam = &c->aSnap[1].m[3][0];   /* row 0; the camera's place (the chase step's frame) */
            float d[3] = { cam[0] - c->pos.x, cam[1] - c->pos.y, cam[2] - c->pos.z };
            float dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), al = sqrtf(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
            if (best < 0 || dl < bd) {
                best = k;
                bd = dl;
                bs = (dl > 0 && al > 0) ? -(d[0] * ax[0] + d[1] * ax[1] + d[2] * ax[2]) / (dl * al) : 1.0f;
            }
        }
        fprintf(f, " || cam %.3f %.3f car %d", acosf(bs > 1 ? 1 : bs < -1 ? -1 : bs) * 57.29578f, bd, best);
    }
    fputc('\n', f);
}

/* BR_HANDOFF_SHOTS=dir:F,...: the race's own frame at race frame F (a check) */
static void race_shots(void)
{
    char dir[512], path[600];
    const char *e = ENV("BR_HANDOFF_SHOTS"), *c;
    int brr_shot(const char *path);
    if (!e || !(c = strchr(e, ':')) || c - e >= (int)sizeof dir)
        return;
    memcpy(dir, e, (size_t)(c - e));
    dir[c - e] = 0;
    for (c++; *c; c = strchr(c, ',') ? strchr(c, ',') + 1 : c + strlen(c))
        if (atoi(c) == s_frames) {
            snprintf(path, sizeof path, "%s/race%05d.png", dir, s_frames);
            brr_shot(path);
            if (getenv("RM_LOG"))
                fprintf(stderr, "handoff: shot race frame %d\n", s_frames);
        }
}

/* Top Gear Rally Remastered: the race held under the app's pause screen
 * (ports/remastered/platform/pause.h).  At a race frame's start, while the
 * player drives, a demo plays or the result shows, the screen is asked for; while
 * it is open the race does nothing, its clock stands still (br_os_clock_hold:
 * no time passes for it) and each display frame is the screen's, over the
 * race's last picture (brr_overlay_present).  Its Quit Race leaves the race as
 * Boss Rally's own pause menu's Quit did (br_race_quit); its Restart Race
 * leaves it the same way and, the menus built again, starts the same request
 * at once, the caller none the wiser (br_race_restart: no result goes back). */
int  rm_pause_poll(int where);
int  rm_pause_frame(void);
int  rm_pause_take(void);
void rm_pause_shut(void);
int  rm_fps_wait(unsigned long long ns);   /* the FPS cap (the app's pace.c) */
void rm_fps_shown(void);
unsigned rm_br_presses(void);           /* the app's (mux.c): keys and buttons since this game came to the front */
void br_os_clock_hold(int on);
void host_sleep_ms(uint32_t ms);
int  brr_overlay_present(void);         /* (render/brr.h) */
static volatile int s_quit_req, s_restart_req;
static int s_restart;                   /* the race left to run again: the menus start it at once */

void br_race_quit(void) { s_quit_req = 1; }
void br_race_restart(void) { s_restart_req = 1; s_quit_req = 1; }

static void pause_hold(void)
{
    if (!rm_pause_poll(1 /* RM_PAUSE_RACE */))
        return;
    br_os_clock_hold(1);
    while (rm_pause_frame()) {
        if (br_net_on()) {              /* a network race: it goes on under the screen, by its own clock */
            br_net_held_frame();
            if (br_net_left() || g_brRaceLights >= 5)
                rm_pause_shut();        /* it is over */
        }
        rm_fps_wait(50000000u);
        if (!brr_overlay_present())
            host_sleep_ms(16);          /* (no overlay: a check without a GPU) */
        rm_fps_shown();
    }
    br_os_clock_hold(0);
}

/* BrAppFrame's entry */
void plat_race_frame(void)
{
    if (g_pfnStep == (BrGameStepFn)BrRaceStep)
        s_ticks++;
    ticklog();
    rm_rumble_frame();               /* the Rumble Pak's view of the race (rm_rumble.c) */
    int state = DAT_105ccb68[21];
    int racing = g_pfnStep == (BrGameStepFn)BrRaceStep;
    init();
    if (s_req.net && s_phase != IDLE)
        rm_net_step();                  /* (while it loads and after it, too: the others must hear of this machine) */
    if (s_phase == RACE && racing && !PLAYBACK)
        pause_hold();
    else if (s_phase == RACE && racing && rm_pause_take())
        br_race_key(5);                 /* (a demo: Escape leaves it, as any key does) */
    taps();
    keys();
    if (s_phase == RACE)
        controls();
    if (s_phase == IDLE && s_menus) {
        progress();
        own_race(racing);
    }
    if (s_phase == RACE && ENV("RM_LOG")) {   /* (a check: the pause menu's coming and going) */
        static int was_paused;
        if ((g_BrX06909B4 != 0) != was_paused)
            fprintf(stderr, "handoff: race frame %d %s\n", s_frames, g_BrX06909B4 ? "paused" : "resumed");
        was_paused = g_BrX06909B4 != 0;
    }
    pad_keys(s_menus && s_phase == IDLE && state == 4 && g_brPAA29B8 != 0 ? PK_MENUS
             : s_phase == RACE && racing && PLAYBACK ? PK_DEMO
             : s_phase == RACE && racing ? (g_BrX06909B4 != 0 ? PK_PAUSED : PK_RACE) : PK_NONE);
    switch (s_phase) {
    case IDLE:
        /* the menus are up (state 4, a phase built) */
        if (state != 4 || g_brPAA29B8 == 0)
            return;
        if (s_restart) {
            s_restart = 0;            /* (s_req as it was: the same race again) */
            if (getenv("RM_LOG"))
                fprintf(stderr, "handoff: race restarted\n");
        } else if (!test_request()) {
            host_mutex_lock(s_m);
            if (!s_serving) {
                host_mutex_unlock(s_m);
                return;
            }
#ifdef __linux__
            if (!s_pending && !s_menus) {   /* the window another game's while this one waits */
                host_mutex_unlock(s_m);
                brr_window_release();
                host_mutex_lock(s_m);
            }
#endif
            while (!s_pending && !s_menus)
                host_cond_wait(s_c, s_m, 0xFFFFFFFFu);
            if (!s_pending) {         /* the app's menus: they run */
                host_mutex_unlock(s_m);
                rm_menuopts_refresh();
                return;
            }
            host_mutex_unlock(s_m);
            if (s_req.mode == HOST_RACE_ATTRACT) {
                host_pad p;
                host_pad_read(&p);       /* (a button newly held counts: mux.c) */
                if (rm_br_presses() != 0) {
                    /* a key or button pressed while the demo was on its way (the
                       title's fade, this game starting up): the player starting
                       the game, not watching; left before it shows, as a skip */
                    if (getenv("RM_LOG"))
                        fprintf(stderr, "handoff: demo left before it began (a press on its way)\n");
                    rm_pause_take();     /* (an Escape among them: not the menus' pause screen) */
                    memset(&s_res, 0, sizeof s_res);
                    s_res.outcome = HOST_RACE_LEFT;
                    finish();
                    return;
                }
            }
        }
        configure(&s_req);
        ((BrPhase_ *)g_brPAA29B8)->f68 = 0;
        BrPhaseShutdown_10048B20(0);
        configure(&s_req);           /* (after the shutdown, which may write the mode) */
        s_got = 0;
        s_underway = 0;
        s_phase = START;
        return;
    case START:
        if (!racing)
            return;
        /* before the step's first frame loads the track: a championship round
           took its track and weather from Boss Rally's own season schedule
           (BrSelLookup, in BrGlRaceStart) */
        if (!PLAYBACK) {             /* (the demos' recordings and the ceremony set their own) */
            g_Br0B380C = s_req.track + (s_req.mirrored ? 6 : 0);
            g_226e80 = s_req.weather;
            DAT_104b15e8 = s_req.weather;
            g_CBE8 = s_req.laps > 0 ? s_req.laps : 3;
            season_in(&s_req);       /* (the caller's season: the other cars and their pace) */
        }
        if (s_req.mode == HOST_RACE_SEASON_END)   /* (the ceremony's car is whichever raced last: the caller's) */
            BrEntitySetIndex(&g_aBrRaceCar[0], s_req.car);
        if (s_req.net)
            br_net_begin();          /* the lobby's cars */
        if (s_req.mode != HOST_RACE_ATTRACT)
            paint_colours();         /* the players' cars' colours, over the reset's */
        s_skip = 0;
        s_quit_req = 0;
        s_restart_req = 0;
        s_key = -1;
        if (s_req.mode == HOST_RACE_ATTRACT && !s_test && rm_br_presses() != 0)
            s_key = BR_KEY_ENTER;    /* (pressed while it loaded: skipped once it can be) */
        s_frames = 0;
        s_raced_track = g_Br0B380C;
        s_raced_weather = DAT_104b15e8;
        s_raced_mode = g_brRaceRules.mode;
        g_brRaceNEntrant = s_req.players == 2 && s_req.mode <= HOST_RACE_PRACTICE ? 2 : 1;   /* split screen */
        br_race_pads_on(!PLAYBACK);  /* the players drive with the app's controls (race_pads.c) */
        g_brRaceTick = 1;            /* no waiting for the start key */
        s_phase = RACE;
        return;
    case RACE:
        /* the ceremony over: Boss Rally goes on to its own ending (mode 4,
           the ending's recording: BrRaceEnterOutro) or its next season
           (BrSetMode5); the caller has its own, so to the menus instead,
           as the race step goes after a demo (its BrInit220B20 step) */
        if (s_req.mode == HOST_RACE_SEASON_END &&
            ((g_brRaceRules.mode == 4 && g_5bc760 == 2) || g_pfnStep == (BrGameStepFn)BrSetMode5)) {
            g_brRaceRules.mode = 1;
            g_5bc760 = 0;
            BrGameStepSet(BrInit220B20);
        }
        if (racing && PLAYBACK) {
            g_brRaceTick = 1;
            s_frames++;
            race_shots();
            if (s_test && getenv("BR_HANDOFF_SKIP_AT") && s_frames == atoi(getenv("BR_HANDOFF_SKIP_AT")))
                s_key = BR_KEY_ENTER;
            if (s_quit_req) {        /* the pause screen's Quit Race: as the skip */
                s_quit_req = 0;
                s_key = BR_KEY_ENTER;
            }
            if (s_key >= 0 && !s_skip && BrFadeIsClosing() == 0) {
                /* skipped: what the race step does on the pause key in mode 4/5 */
                s_key = -1;
                s_skip = 1;
                g_brRaceBeginMovieDone = 1;
                DAT_105ccb68[12] = 1;
                DAT_105ccb68[9] = 0;
                BrFadeSetTargetA(0, 0.2f);
                BrFadeSetTarget(0, 0.2f);
            }
            return;
        }
        if (racing) {
            g_brRaceTick = 1;
            s_frames++;
            s_ap_driving = 0;
            check_taps();
            race_shots();
            if (DAT_105ccb68[12] == 2)
                DAT_105ccb68[12] = 1;   /* the pause menu's "quit game" ends the app's race, not the app */
            if (br_net_left() && DAT_105ccb68[12] == 0)
                s_quit_req = 1;      /* the others are gone, or the host called it off */
            if (s_quit_req && BrFadeIsClosing() == 0) {   /* the pause screen's Quit Race: as the game's
                                           own pause menu's quit (its fade out, then the menus) */
                s_quit_req = 0;
                DAT_105ccb68[12] = 1;
                DAT_105ccb68[9] = 0;
                BrFadeSetTargetA(0, 0.2f);
                BrFadeSetTarget(0, 0.2f);
            }
            if ((AUTOPILOT || s_test) && s_underway && DAT_105ccb68[8] == 0 && g_brRaceLights < 5 &&
                g_BrX06909B4 != 0) {
                if (!s_ap_paused && AUTOPILOT)
                    plat_script_autopilot_off();   /* paused: its keys let go, the menu's own */
                s_ap_paused = 1;
            } else if ((AUTOPILOT || s_test) && s_underway && DAT_105ccb68[8] == 0 && g_brRaceLights < 5) {
                s_ap_paused = 0;
                static int n;
                int own = br_net_on() ? br_net_me() : 0;
                BrDriverCar *c = g_aBrRaceDriver[own].pCar;
                int rev = ENV("BR_HANDOFF_REVERSE_AT") ? atoi(ENV("BR_HANDOFF_REVERSE_AT")) : 0;
                if (AUTOPILOT && !(rev && n >= rev)) {
                    plat_script_autopilot_want(own, s_ap_want);   /* plat_script_autopilot's, kept */
                    plat_script_autopilot_keys(s_ap_want);
                    s_ap_driving = 1;
                }
                if (rev && n == rev) {                /* the reverse action held from here (a check) */
                    plat_script_autopilot_off();
                    plat_script_key(0x28, 0xD0, 1);
                }
                if (rev && n >= rev && n < rev + 600 && n % 30 == 0 && c)
                    fprintf(stderr, "handoff: reverse held %d: along %.0f speed %.1f\n", n - rev, c->fFF4,
                            hypotf(c->f1024.x, c->f1024.y));
                if (c && ++n % 300 == 0)
                    fprintf(stderr, "handoff: frame %d lights %d lap %d along %.0f speed %.1f\n", n,
                            g_brRaceLights, c->lap, c->fFF4, hypotf(c->f1024.x, c->f1024.y));
            }
            if (DAT_105ccb68[8] == 0 && g_brRaceLights == 4) {
                if (!s_underway && getenv("RM_LOG")) {   /* (a check: the cars the race step chose) */
                    int k;
                    uint8_t *q = g_aBrRaceCar[0].pEquip;
                    fprintf(stderr, "handoff: mode %d season %d race %d cars", g_brRaceRules.mode,
                            q ? q[4] : -1, q ? q[5] : -1);
                    for (k = 0; k < g_BrCarCount && k < 16; k++)
                        fprintf(stderr, " %d", g_aBrRaceCar[k].f29A8);
                    fprintf(stderr, "\n");
                }
                s_underway = 1;
                if (g_BrX06909B4 == 0 && !br_net_on())       /* (not paused) */
                    finish_cheat();
            }
            if (!s_got && s_underway && DAT_105ccb68[8] == 0 && g_brRaceLights >= 5) {
                result();
                s_got = 1;
                /* the replay that follows is one view, the first player's: its set-up must
                   not look for the second car's equipment (the PC game never replayed two) */
                if (!br_net_on())            /* (nor has a network race one: its cars go on till the end) */
                    g_brRaceNEntrant = 1;
                if (AUTOPILOT)
                    plat_script_autopilot_off();
            }
            if (s_got && DAT_105ccb68[8] != 0)
                DAT_10226a50 = 1;    /* the replay: Escape leaves it */
            /* the result is the caller's: its championship round is not one of Boss
               Rally's own season.  The finish's BrCarStateSave flag would send the
               race's end through BrRaceSelFromMenu, which counts the round in Boss
               Rally's standings and, at its season's last, has the front end start
               Boss Rally's end-of-season ceremony (BrSeasonApply: mode 5) before the
               caller has the result; without it the end goes to the menus as an
               arcade race's does (BrInit220B20) */
            if (s_got)
                DAT_105ccb60 = 0;
            /* nor Boss Rally's replay: the race's end goes on to the menus, as the
               caller's way back (the replay would restore the race from snapshots the
               port never takes: BrWrap_10067940, the per-car slots; a car without its
               equipment, and the race's set-up reads it).  The caller replays nothing */
            if (s_got)
                DAT_105ccb68[9] = 0;
            return;
        }
        if (s_restart_req && !PLAYBACK) {   /* the pause screen's Restart Race: no result */
            s_restart_req = 0;
            s_restart = 1;
        } else if (PLAYBACK) {
            memset(&s_res, 0, sizeof s_res);
            s_res.outcome = s_skip ? HOST_RACE_LEFT : HOST_RACE_FINISHED;
        } else if (!s_got) {         /* left from the pause menu */
            memset(&s_res, 0, sizeof s_res);
            s_res.outcome = HOST_RACE_LEFT;
            s_res2 = s_res;
            for (int k = 0; k < RM_NET_PLAYERS; k++)
                s_net_res[k] = s_res;
        }
        if (br_net_on()) {
            br_net_end();
            g_brRaceNEntrant = 1;
        }
        season_back();               /* (Boss Rally's own season again) */
        s_phase = BACK;
        br_race_pads_on(0);
        return;
    case BACK:
        if (state != 4 || g_brPAA29B8 == 0)
            return;                  /* the session restarts, the menus are built */
        s_phase = IDLE;
        if (!s_restart)              /* (a restart: the menus start it again, the caller waits on) */
            finish();
        return;
    }
}
