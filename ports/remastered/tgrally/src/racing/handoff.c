/* handoff.c (port): a race run by another engine (host_race.h).
 *
 * With TGR_FLAG_BR_RACES on and a host that carries Boss Rally's engine (Top
 * Gear Rally Remastered, ports/remastered, sets it with tgr_race_engine), a race the player starts from
 * the menus is not run here: at BrRaceTick's first call, before any of its
 * set-up, the race the menus chose (track, mirror, weather, laps, car and
 * its set-up) is handed over and this thread waits.  The two games share
 * their tracks and number their cars, weather, tires and suspension alike.
 * Each player's car goes over as it is painted: its colour, and its textures
 * when Boss Rally has no such livery (rmregion.c, rm_car_paint).
 *
 * The music is this game's: the track's own, started as the race's set-up
 * does (BrMusicLoadTrack), at full level at once (the fade is stepped by the
 * game loop, which waits; the results screen fades in again after).  The other
 * engine runs on a host thread while this one waits on a message queue, an
 * OS wait like any other, so the game's other threads (the audio) and its
 * clock run on and the music plays under the other engine's race.
 *
 * The outcome comes back as the race's own end would leave it: the player's
 * car record (place, total, laps, each lap, the best lap) and the lap and
 * course records (as BrRaceGateStep sets them, rank.c), then
 * BrRaceResultSave, and from there the post-race flow of racetick.c: the
 * results screen (BrRaceResultRestore adds a championship round's points and
 * place), or the main menu when the player quit.  What only this engine's
 * race could make is left out: no instant replay (it replays this engine's
 * physics) and no Time Attack ghost (an input recording for them).
 *
 * The attract demos and the season-end ceremony go over too, to Boss Rally's
 * own (demo A its intro, B its credits, C its ending; the ceremony on its
 * end-of-season track), and what follows each is this game's, as after its
 * own (racetick.c's end: the next season's save prompt, the options, the
 * intro, or the main menu when the player skipped the demo).
 *
 * Two players race as this game races them, split screen (Boss Rally's
 * engine, two people on one screen: race_handoff.c), each in their own car
 * and with their own controls (ports/remastered/platform/controls.h); both
 * outcomes come back.  Not handed over: the replay. */
#include "tgr/common.h"
int rm_car_br_code(int p, int kind);
#include "tgr/car.h"
#include "tgr/season.h"
#include "tgr_view.h"
#include "host_race.h"
void rm_car_paint(int p, const BrCar *car, HostCarPaint *out);   /* rmregion.c */

/* -- declarations -- */
extern int D_802707C8;                  /* the race is set up */
extern int D_80270788;                  /* this is the instant replay */
extern int D_8027078C;                  /* play the replay after */
extern int D_802707A8;                  /* a new Time Attack record (its ghost to save) */
extern int D_80270790;                  /* results are ready */
extern int D_8026FF18;                  /* the game mode */
extern int D_8026FF08;                  /* human players */
extern int D_8028B940;                  /* the track: 0-4, 5-9 mirrored */
extern int D_8028C800;                  /* the weather */
extern int D_8028B304;                  /* laps in the race */
extern int D_8028A8AC;                  /* the track is mirrored */
extern BrCar D_8031B760[];
extern int D_8026FF1C;                  /* which demo */
extern int D_80315E70;                  /* the demo was skipped */
extern int D_802724F4;                  /* the save screen's kind (1: the season) */
void BrScreenFlush2Layout1(void);
void BrSeasonPickRace(void);
void BrTrackSelectScreen(void);
void BrIntroScreen(void);
void BrDemoRaceStartC(void);
void BrRaceResultSave(void);
void BrRaceResultRestore(void);
void BrModeSet(void (*mode)(void));
void BrResultsRun(void);
void BrMainMenu(void);
void BrMusicLoadTrack(void);
extern float D_8028B760;                /* the music fade's target */
extern float D_8028B768;                /* and its level */
extern unsigned char D_802A49C8;        /* the level the mixer reads (BrFadeStep writes it) */
typedef struct host_thread host_thread;  /* the host's (host.h) */
host_thread *host_thread_start(void *(*fn)(void *), void *arg);
typedef struct host_mutex host_mutex;   /* the host's (host.h) */
typedef struct host_cond host_cond;
host_mutex *host_mutex_new(void);
void host_mutex_lock(host_mutex *m);
void host_mutex_unlock(host_mutex *m);
host_cond *host_cond_new(void);
int host_cond_wait(host_cond *c, host_mutex *m, unsigned int timeout_ms);
void host_cond_broadcast(host_cond *c);
char *getenv(const char *name);         /* the host's (a headless check's switch) */
/* -- end declarations -- */

static host_race_fn s_engine;

/* a host thread's end, which the game thread waits for */
typedef struct { host_mutex *m; host_cond *c; int done; } Done;

static void done_reset(Done *d)
{
  if (!d->m) {
    d->m = host_mutex_new();
    d->c = host_cond_new();
  }
  d->done = 0;
}

static void done_post(Done *d)
{
  host_mutex_lock(d->m);
  d->done = 1;
  host_cond_broadcast(d->c);
  host_mutex_unlock(d->m);
}

#ifdef __linux__
void tgr_gfx_lock(void);                /* gfx/gfx.c */
void tgr_gfx_unlock(void);
void rdr_window_release(void);          /* render/vulkan: the window has one renderer at a time */
#endif

/* (the game thread, which draws nothing more until then: it lets go of the window first, for the
 * other game's renderer) */
static void done_wait(Done *d)
{
#ifdef __linux__
  tgr_gfx_lock();
  rdr_window_release();
  tgr_gfx_unlock();
#endif
  host_mutex_lock(d->m);
  while (!d->done)
    host_cond_wait(d->c, d->m, 0xFFFFFFFFu);
  host_mutex_unlock(d->m);
}

/* the race, run on a host thread: the game thread waits for its end */
static struct {
  HostRace race;
  HostRaceResult res[4];              /* (host_race.h: the second player's beside the first's; a network race's four) */
  int ok;
} s_job;
static Done s_done;

static void *race_thread(void *arg)
{
  (void)arg;
  s_job.ok = s_engine(&s_job.race, s_job.res);
  done_post(&s_done);
  return 0;
}

/* TGR_HANDOFF_FAKE=place,total,best[,seconds]: a stand-in engine for headless
 * checks of this side: every race "finishes" with that place and times, the
 * laps even, after that many seconds of wall time */
void host_sleep_ms(unsigned int ms);
static int fake_engine(const HostRace *r, HostRaceResult *res)
{
  int place = 0, i, secs = 0;
  float total = 0, best = 0;
  sscanf(getenv("TGR_HANDOFF_FAKE"), "%d,%f,%f,%d", &place, &total, &best, &secs);
  host_sleep_ms((unsigned int)secs * 1000u);
  memset(res, 0, sizeof *res * (r->net ? 4 : r->players == 2 ? 2 : 1));
  res->outcome = r->mode == HOST_RACE_PRACTICE ? HOST_RACE_LEFT : HOST_RACE_FINISHED;
  res->place = place;
  res->laps = r->laps;
  res->total = total;
  res->best = best;
  res->best_lap = r->laps - 1;
  for (i = 0; i < r->laps && i < 12; i++) {
    res->lap[i] = i == r->laps - 1 ? best : (total - best) / (r->laps - 1);
  }
  if (r->players == 2) {
    res[1] = res[0];
    res[1].place = place == 0 ? 1 : 0;
  }
  tgr_print("handoff: mode %d track %d mirrored %d weather %d laps %d car %d auto %d tires %d susp %d players %d car2 %d\n",
               r->mode, r->track, r->mirrored, r->weather, r->laps, r->car, r->automatic, r->tires, r->suspension,
               r->players, r->car2);
  return 1;
}

/* the host: the engine that runs the races (NULL: this one does) */
void tgr_race_engine(host_race_fn fn) { s_engine = fn; }

/* The other game's menus (Top Gear Rally Remastered's Remaster Options:
 * Menus).  The host's menus engine runs on a host thread while this one waits
 * on a message queue, as for a race: the game's other threads and its clock
 * run on, and its music plays under the other game's menus.  It returns when
 * the player chooses this game's menus again there. */
static void (*s_menus)(void);
void tgr_shots_from_now(const char *offsets);   /* platform/os/view.c (checks) */
static Done s_menus_done;

void tgr_menus_engine(void (*fn)(void)) { s_menus = fn; }

static void *menus_thread(void *arg)
{
  (void)arg;
  s_menus();
  done_post(&s_menus_done);
  return 0;
}

/* The other cartridge's Top Gear Rally (Remastered builds the game from the
 * USA cartridge and from Japan's: Menus TGR (USA) and TGR (PAL/Japan)):
 * the host runs it while this one waits, as for Boss Rally's menus, and
 * comes back when the player chooses this one's menus again */
static void (*s_other)(int menus);
static int s_other_menus;

void tgr_other_engine(void (*fn)(int menus)) { s_other = fn; }

static void *other_thread(void *arg)
{
  (void)arg;
  s_other(s_other_menus);
  done_post(&s_menus_done);
  return 0;
}

int rm_option(int which);               /* the app's (ports/remastered/platform/options.h) */
#define RM_OPT_MENUS 3                  /* (options.h: keep in step) */
#define RM_MENUS_TGR 0
#define RM_MENUS_BR 1
#define RM_MENUS_TGR_PAL 2
#if TGR_REGION_JPN
#define RM_MENUS_OWN RM_MENUS_TGR_PAL   /* this game's menus: the Menus choice that is ours */
#else
#define RM_MENUS_OWN RM_MENUS_TGR
#endif
#define RM_MENUS_AT_LAUNCH 0x100        /* (to the other cartridge's: the app has only just started) */

/* back from a wait (another game's menus, or its race): the game clock goes
 * on from now, not from before it (BrClockTick takes a frame's length from its
 * last reading: the wait whole would be one frame, and a menu idle that long
 * goes to the attract sequence) */
static void clock_resume(void)
{
  extern unsigned long long D_8028ADF8; /* the clock, in counts (0: not started) */
  extern unsigned int D_8028AE00;       /* its last reading */
  extern unsigned int D_8028AAD4;       /* the clock in milliseconds, as last ticked */
  unsigned int now = tgr_clock();

  if (D_8028ADF8 == 0) {                /* (left at launch, before the clock's first tick) */
    D_8028ADF8 = now;
    D_8028AAD4 = D_8028ADF8 * 1000000 / tgr_clock_rate / 1000;
  }
  D_8028AE00 = now;
}

/* the same, after the pause screen held the game (gfx/rcp.c, tgr_pause_hold) */
void tgr_clock_resume(void) { clock_resume(); }

static void wait_away(void *(*fn)(void *))
{
  done_reset(&s_menus_done);
  host_thread_start(fn, 0);
  done_wait(&s_menus_done);
  clock_resume();
}

/* on the game thread: the other cartridge's menus, until the player is back */
void tgr_menus_other(int menus)
{
  if (s_other == 0) {
    return;
  }
  s_other_menus = menus;
  wait_away(other_thread);
  if (getenv("TGR_MENUS_SHOTS")) {     /* (a check: shots counted from the return) */
    tgr_shots_from_now(getenv("TGR_MENUS_SHOTS"));
  }
}

/* on the game thread: the other game's menus, until the player is back; a
 * player who chose the other cartridge's menus there goes on to them */
void tgr_menus_away(void)
{
  int m;

  if (s_menus == 0) {
    return;
  }
  wait_away(menus_thread);
  m = rm_option(RM_OPT_MENUS);
  if (m != RM_MENUS_OWN && m != RM_MENUS_BR && s_other != 0) {
    tgr_menus_other(m);
    return;
  }
  if (getenv("TGR_MENUS_SHOTS")) {     /* (a check: shots counted from the return) */
    tgr_shots_from_now(getenv("TGR_MENUS_SHOTS"));
  }
}

/* At launch with the other game's menus kept (rm_option: Menus), the game goes
 * straight to its main menu, not the intro (startup/main.c), and leaves for
 * the other game's on that menu's first frame, its music started
 * (menus/mainmenu.c): the main menu is where the player comes back to. */
void BrFadeTo(float level, float secs);
void BrSfxFadeTo(float level, float secs);
static int s_menus_boot;
static int s_boot_to_menu;              /* started by the other cartridge's Top Gear Rally from its options */

/* the host: this game starts at its main menu (it was asked for from the
 * other cartridge's options screen, where the player is already past the
 * intro) */
void tgr_boot_to_menu(int on) { s_boot_to_menu = on; }

int tgr_menus_at_boot(void)
{
  int m = rm_option(RM_OPT_MENUS);
  s_menus_boot = m != RM_MENUS_OWN && (m == RM_MENUS_BR ? s_menus != 0 : s_other != 0);
  return s_menus_boot || s_boot_to_menu;
}

void tgr_menus_boot_leave(void)
{
  if (!s_menus_boot) {
    return;
  }
  s_menus_boot = 0;
  BrFadeTo(1.0f, 0.2f);                /* (as the intro fades in, which was skipped) */
  BrSfxFadeTo(1.0f, 0.2f);
  D_8028B760 = D_8028B768 = 1.0f;      /* the music at full level at once: the fade is stepped */
  D_802A49C8 = 255;                    /* by the game loop, which waits (as for a race) */
  if (rm_option(RM_OPT_MENUS) == RM_MENUS_BR) {
    tgr_menus_away();
  } else {
    tgr_menus_other(rm_option(RM_OPT_MENUS) | RM_MENUS_AT_LAUNCH);
  }
}

/* BrRaceTick's first call: 1 when the race was run by the other engine and
 * the game has moved on to what follows it */
int BrRaceHandoff(void)
{
  BrCar *car = &D_8031B760[0];
  BrSeason *season = car->season;
  HostRace r;
  HostRaceResult res;
  int i, n, p;

  if (getenv("TGR_HANDOFF_FAKE")) {     /* (a check: the stand-in, even where an engine is there) */
    s_engine = fake_engine;
  }
  if (s_engine == 0 || !tgr_flag(TGR_FLAG_BR_RACES) || D_802707C8 != 0 || D_80270788 != 0) {
    return 0;
  }
  if (D_8026FF18 > 5 || (D_8026FF18 <= 3 && (D_8026FF08 < 1 || D_8026FF08 > 2 || D_8028B940 < 0 || D_8028B940 >= 10))) {
    return 0;
  }
  memset(&r, 0, sizeof r);
  r.mode = D_8026FF18;                 /* HOST_RACE_*: the same numbers */
  r.piece = D_8026FF1C;
  r.track = D_8028B940 % 5;
  r.mirrored = D_8028B940 >= 5;
  r.weather = D_8028C800;
  if (D_8026FF18 == 2) {
    r.weather = r.track == 3 ? 0 : 1;   /* Time Attack's, as the race set-up picks it */
  }
  r.laps = D_8026FF18 == 1 ? D_8028B304 : 3;
  r.car = rm_car_br_code(0, car->kind);
  r.handling = 1;                      /* Boss Rally's own (it has no handling choice) */
  r.automatic = season->xd8;
  r.tires = season->xdc;
  r.suspension = season->xe0;
  r.round = season->round;             /* (BrCarPickKind and the computer cars' pace read them) */
  r.race = season->race;
  r.players = D_8026FF18 <= 3 ? D_8026FF08 : 1;
  r.car2 = -1;
  if (D_8026FF18 != 4) {               /* (the demos have their own cars; the ceremony shows the player's) */
    for (p = 0; p < r.players; p++) {
      rm_car_paint(p, &D_8031B760[p], &r.paint[p]);
    }
  }
  if (r.players == 2) {                /* the second player's car and set-up */
    BrSeason *s2 = D_8031B760[1].season;
    r.car2 = rm_car_br_code(1, D_8031B760[1].kind);
    r.automatic2 = s2->xd8;
    r.tires2 = s2->xdc;
    r.suspension2 = s2->xe0;
  }
  if (D_8026FF18 != 4) {
    BrMusicLoadTrack();                /* (as the race's set-up: not for the demos) */
  }
  D_8028B760 = D_8028B768 = 1.0f;
  D_802A49C8 = 255;
  s_job.race = r;
  done_reset(&s_done);
  host_thread_start(race_thread, 0);
  done_wait(&s_done);
  clock_resume();
  if (!s_job.ok) {
    return 0;
  }
  res = s_job.res[0];

  if (D_8026FF18 >= 4) {
    /* what follows a demo or the ceremony (racetick.c, at the race's end) */
    BrScreenFlush2Layout1();
    D_8028A8AC = 0;
    D_80270788 = 0;
    if (res.outcome == HOST_RACE_LEFT && D_8026FF18 == 4) {
      D_80315E70 = 1;
    }
    if ((D_8026FF18 == 5 && season->round != 0) || (D_8026FF18 == 4 && D_8026FF1C == 2)) {
      D_8026FF18 = 0;                  /* the next season: track select (Remastered: no save prompt; the */
      BrSeasonPickRace();              /* championship is kept as it goes, progress.c, and saved games are the Saves') */
      BrModeSet(BrTrackSelectScreen);
    } else if (D_8026FF18 == 5) {
      BrDemoRaceStartC();              /* the last season won: the ending */
    } else if (D_8026FF1C == 1) {
      BrModeSet(BrMainMenu);           /* (the credits: Remastered has no options screen to go back to) */
    } else if (D_8026FF1C == 0 && D_80315E70 == 0) {
      BrModeSet(BrIntroScreen);
    } else {
      BrModeSet(BrMainMenu);
    }
    return 1;
  }

  D_8028B304 = r.laps;
  D_8028A8AC = 0;
  D_8027078C = 0;
  D_802707A8 = 0;
  D_80270790 = 0;
  if (res.outcome == HOST_RACE_FINISHED && D_8026FF18 <= 2) {
    /* each player's car record as the finish line leaves it, and the records */
    for (p = 0; p < r.players; p++) {
      HostRaceResult *o = &s_job.res[p];
      BrCar *c = &D_8031B760[p];
      BrSeason *sn = c->season;
      n = o->laps < 5 ? o->laps : 5;
      for (i = 0; i < 5; i++) {
        c->lapTimes[i] = i < n ? o->lap[i] : 0.0f;
      }
      c->laps = o->laps;
      c->lapTime = o->total;
      c->xf98 = o->best;
      c->xf9c = o->best_lap;
      c->xfac = o->place;
      if (o->best > 0.0f && (sn->x8c[D_8028B940] == 0.0f || o->best < sn->x8c[D_8028B940])) {
        sn->x8c[D_8028B940] = o->best;
      }
      if (D_8028B304 == 3 && o->laps >= 3 && (sn->xe8[D_8028B940] == 0.0f || o->total < sn->xe8[D_8028B940])) {
        sn->xe8[D_8028B940] = o->total;
      }
    }
    BrRaceResultSave();
    BrScreenFlush2Layout1();
    BrRaceResultRestore();
    BrModeSet(BrResultsRun);
  } else {
    BrModeSet(BrMainMenu);
  }
  return 1;
}

/* a race with other machines (menus/rmnetwork.c): run by the other engine, its
 * results the lobby's racers' in their order; 0 when it could not be */
int rm_net_handoff(const HostRace *race, HostRaceResult *res)
{
  if (getenv("TGR_HANDOFF_FAKE")) {
    s_engine = fake_engine;
  }
  if (s_engine == 0) {
    return 0;
  }
  D_8028B940 = race->track + (race->mirrored ? 5 : 0);   /* (its music) */
  BrMusicLoadTrack();
  D_8028B760 = D_8028B768 = 1.0f;
  D_802A49C8 = 255;
  s_job.race = *race;
  done_reset(&s_done);
  host_thread_start(race_thread, 0);
  done_wait(&s_done);
  clock_resume();
  memcpy(res, s_job.res, sizeof s_job.res);
  BrScreenFlush2Layout1();
  D_8028A8AC = 0;
  return s_job.ok;
}

/* the player's speed, km/h (negative backing up): what the speedometer reads
 * (BrHudDraw).  A touch host's brake pedal turns to reverse below a walk, as
 * Boss Rally's reverse does by itself (TGR reverses only from first gear,
 * with the stick pulled back and A) */
float tgr_race_speed(void)
{
  return D_8031B760[0].xfe4[0];
}

/* the races go to the other engine (the 1P/2P screen offers one player) */
int tgr_race_handoff_on(void)
{
  return s_engine != 0 && tgr_flag(TGR_FLAG_BR_RACES);
}
