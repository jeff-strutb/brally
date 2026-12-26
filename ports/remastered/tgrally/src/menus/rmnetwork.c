/* rmnetwork.c (port): Top Gear Rally Remastered's network play, from the main
 * menu's Network Play row (rmmainmenu.c): up to four players, each on their own
 * machine, on one network or from phone to phone.  Its network is the app's
 * (ports/remastered/platform/net/rm_net.h), its race Boss Rally's engine's
 * (ports/remastered/brally/platform/common/race_net.c).
 *
 *   NETWORK PLAY  the game's own carousel (BrMenu): Host Game, Find Game
 *   FIND GAME     the games that are heard of, a row each
 *   LOBBY         what is raced and who is in it, the colour of each one's car
 *                 beside the name, over the rows: Ready, Start Race (the
 *                 host's), Car, Track (the host's: the course, its laps and the
 *                 weather), Catch-Up (the host's), Name, Leave Game.  A car is
 *                 chosen here, not before: who has none yet can not be ready.
 *                 Everybody can take another, and the host another track, until
 *                 the race starts
 *   RESULTS       after a race, then the lobby again
 *
 * A car is chosen on the game's own car select, a track on its course and
 * weather screens: those run as for an arcade race, and where they would go on
 * to the next screen they come back here (rm_net_car_done, rm_net_track_done:
 * carselect.c, seasonmenu.c, weatherselect.c).
 *
 * The lists are drawn in the carousel's place (BrMenu's D_80271FCC: the title,
 * the prompts and the fades are its), and take their own input meanwhile, as
 * the saves' question does (rmsaves.c).  A row is tagged for touch
 * (tgr_touch.h): a tap moves the cursor there and chooses it.
 *
 * What is shown of the lobby is always g_rm_net, never a copy: whatever a
 * player changes comes back from there. */
#include <stdlib.h>
#include "tgr/common.h"
#include "tgr/car.h"
#include "tgr/pad.h"
#include "tgr/menu.h"
#include "tgr/season.h"
#include "tgr/romimage.h"
#include "tgr/model.h"
#include "tgr/gbi.h"
#include "tgr_touch.h"
#include "host_race.h"
#include "../../../remastered/platform/net/rm_net.h"
#include "../../../remastered/platform/net/net_name.h"

/* -- declarations -- */
extern int D_80271FA0;                  /* the menu's player (-1: any) */
extern int D_80271FA4;                  /* the players the menu takes (a bit each) */
extern int D_80271FA8;                  /* the port of the controlling pad */
extern void (*D_80271FC8)(int);         /* the menu's row hook (under the caption) */
extern void (*D_80271FCC)(void);        /* draws the middle in the carousel's place */
extern void *D_80271FB0;                /* the menu's panel */
extern int D_80271FB4, D_80271FB8, D_80271FBC, D_80271FC0;
extern int D_80271FD4;                  /* the menu runs (0: it has faded out) */
extern int D_8028AAB0;                  /* screen width */
extern float D_8028AAD8;                /* seconds this frame */
extern Gfx *D_8028A858;                 /* the display list */
extern int D_8031622C;                  /* the menu leaves forwards */
extern unsigned char *D_80316230;       /* its two sounds: move, choose */
extern int D_80316234;
extern unsigned char *D_80316238;
extern int D_8031623C;
extern int D_8026FF08;                  /* players */
extern int D_8026FF18;                  /* the game mode */
extern int D_80272070;                  /* the car select is the paint shop's */
extern int D_8028B304;                  /* laps */
extern int D_8028B940;                  /* the track */
extern int D_8028C800;                  /* the weather */
void BrFrontMenuEnter(MenuItem **items, int *count);
int  BrMenu(char *title, int n, MenuItem **items, int *sel, int (*ok)(int), int r1, int g1, int b1, int r2,
            int g2, int b2);
void BrModeSet(void (*mode)(void));
void BrMainMenu(void);
void BrCarSelect(void);
void BrTrackSelectScreen(void);
void BrFadeTo(float level, float secs);
void BrSfxFadeTo(float level, float secs);
void BrMusicFadeTo(float level, float secs);
short BrSfxFreeVoice(void);
void BrSfxVoiceStart(short, const signed char *, unsigned int, unsigned int);
void BrTextHighlightOff(void);
void BrTextAlignCentre(void);
void BrTextAlignLeft(void);
void BrTextAlignRight(void);
void BrTextSetColours(int a, int b, int c, int d, int e, int f);
void BrTextSetFont(int font);
void BrTextPrint(char *s, int x, int y);
void BrTimeFormat(char *psz, float t);
BrModel *rm_options_icon_net(int which);        /* rmoptions.c: 0 the row's, 1 Host Game's, 2 Find Game's */
int  rm_car_br_code(int p, int kind);           /* rmregion.c */
const char *rm_car_name_br(int code);
void rm_car_paint(int p, const BrCar *car, HostCarPaint *out);
void rm_menu_tune_restart(void);
int  rm_net_handoff(const HostRace *race, HostRaceResult *res);  /* src/racing/handoff.c */
/* -- end declarations -- */

#define PAD (&D_8036A8E0[D_80271FA8])
enum { UP = 8, DOWN = 2, LEFT = 4, RIGHT = 1, A = 0x10, B = 0x20 };     /* BrPadRec.pressed */
#define CX (D_8028AAB0 / 2)

enum { PAGE_FIRST, PAGE_FIND, PAGE_LOBBY, PAGE_NAME, PAGE_RESULTS };
enum { FIRST_HOST, FIRST_FIND, FIRST_ROWS };
enum { DO_READY, DO_START, DO_CAR, DO_TRACK, DO_CATCH_UP, DO_NAME, DO_LEAVE };

void rm_net_screen(void);
static void race(void);

static MenuItem s_item[FIRST_ROWS];
static MenuItem *s_items[FIRST_ROWS + 1];
static int s_count, s_sel;              /* the carousel's */
static int s_in;                        /* the screen is set up */
static int s_page;
static int s_row;                       /* the list's cursor */
static int s_lobby_row;                 /* the lobby's, while another page is open */
static void (*s_next)(void);            /* the mode that follows the fade out (0: none) */
static int s_picks;                     /* the car select and the track's screens are this screen's */
static int s_kept_mode, s_kept_track, s_kept_weather, s_kept_laps;     /* the menus' own, meanwhile */
static char s_said[64];
static float s_said_t;
static float s_blink;

static RmNetPlayer s_own = { 0, RM_NET_NO_CAR };
#define HAS_CAR (s_own.car != RM_NET_NO_CAR)   /* (s_own, s_paint) */
static HostCarPaint s_paint;
static HostCarPart s_part[BR_CARPART_MAX];
static void *s_kept_part[BR_CARPART_MAX * 2];
static RmNetRules s_rules = { 0, 0, 0, 3, 1 };

static char s_name[RM_NET_NAME_MOST + 1];       /* the name as it is written */
static int s_letter;

typedef struct Result {
  char name[RM_NET_NAME];
  int car, me, laps, left;
  float total, best;
} Result;
static Result s_result[RM_NET_PLAYERS];
static int s_results;
static RmNetRules s_raced;             /* what those are of */

/* ---- the car --------------------------------------------------------------- */
/* the car select has the player's car: the lobby hears of it, and its paint is
   kept (the model's memory goes to the next screen that loads one) */
static void take_car(void)
{
  BrCar *car = &D_8031B760[0];
  BrSeason *season = car->season;
  HostCarPaint p;
  int i, k, n;

  for (i = 0; i < BR_CARPART_MAX * 2; i++) {
    free(s_kept_part[i]);
    s_kept_part[i] = NULL;
  }
  rm_car_paint(0, car, &p);
  s_paint = p;
  s_paint.part = s_part;
  for (i = 0; i < p.nparts && i < BR_CARPART_MAX; i++) {
    s_part[i] = p.part[i];
    if (p.part[i].idx == NULL) {
      continue;
    }
    for (k = 0; k < i && p.part[k].pal != p.part[i].pal; k++) {
    }
    if (k < i) {                        /* (parts with the same colours share them) */
      s_part[i].pal = s_part[k].pal;
    } else {
      s_kept_part[i * 2 + 1] = malloc(16 * 4);
      memcpy(s_kept_part[i * 2 + 1], p.part[i].pal, 16 * 4);
      s_part[i].pal = (const unsigned int *)s_kept_part[i * 2 + 1];
    }
    n = p.part[i].stride * p.part[i].h;
    s_kept_part[i * 2] = malloc((unsigned int)n);
    memcpy(s_kept_part[i * 2], p.part[i].idx, (unsigned int)n);
    s_part[i].idx = (const unsigned char *)s_kept_part[i * 2];
  }
  s_own.car = (unsigned char)rm_car_br_code(0, car->kind);
  s_own.coloured = (unsigned char)p.coloured;
  for (i = 0; i < 3; i++) {
    s_own.rgb[i] = p.colour[i];
  }
  s_own.automatic = season->xd8 != 0;
  s_own.tires = (unsigned char)season->xdc;
  s_own.suspension = (unsigned char)season->xe0;
  strcpy(s_own.name, rm_net_name());
}

/* the game's own screens, as for one player's arcade race; what they change of
   the menus' choices is put back after */
static void picks_begin(void)
{
  s_kept_mode = D_8026FF18;
  s_kept_track = D_8028B940;
  s_kept_weather = D_8028C800;
  s_kept_laps = D_8028B304;
  D_8026FF18 = 1;
  D_8026FF08 = 1;
  D_80272070 = 0;
  D_8028B940 = s_rules.track + (s_rules.mirrored ? 5 : 0);
  D_8028C800 = s_rules.weather;
  D_8028B304 = s_rules.laps;
  s_picks = 1;
}

static void picks_end(void)
{
  D_8026FF18 = s_kept_mode;
  D_8028B940 = s_kept_track;
  D_8028C800 = s_kept_weather;
  D_8028B304 = s_kept_laps;
  s_picks = 0;
  BrModeSet(rm_net_screen);
}

/* carselect.c: the car select is left (ok: with a car).  1 when it was this
   screen's, and the game's next mode is set */
int rm_net_car_done(int ok)
{
  if (!s_picks) {
    return 0;
  }
  if (ok) {
    take_car();
    if (g_rm_net.state == RM_NET_IN_GAME) {
      rm_net_set_own(&s_own);
    }
    s_lobby_row = 0;                    /* (on to Ready) */
  }
  picks_end();
  return 1;
}

/* seasonmenu.c, weatherselect.c: the same for the track */
int rm_net_track_done(int ok)
{
  if (!s_picks) {
    return 0;
  }
  if (ok) {
    s_rules.track = (unsigned char)(D_8028B940 % 5);
    s_rules.mirrored = D_8028B940 >= 5;
    s_rules.weather = (unsigned char)D_8028C800;
    s_rules.laps = (unsigned char)D_8028B304;
    if (g_rm_net.host) {
      rm_net_set_rules(&s_rules);
    }
  }
  picks_end();
  return 1;
}

/* ---- sounds, fades, words -------------------------------------------------- */
static void sound(int choose)
{
  short v = BrSfxFreeVoice();

  if (v != -1) {
    BrSfxVoiceStart(v, (const signed char *)(choose ? D_80316238 : D_80316230), choose ? D_8031623C : D_80316234, 0);
  }
}

static void say(const char *s)
{
  sprintf(s_said, "%s", s);
  s_said_t = 4.0f;
}

static void leave_for(void (*mode)(void))
{
  s_next = mode;
  D_8031622C = 1;
  BrFadeTo(0.0f, 0.2f);
  BrSfxFadeTo(0.0f, 0.2f);
}

static void go(int page, int row)
{
  s_page = page;
  s_row = row;
}

static const char *ended_words(int ended)
{
  switch (ended) {
  case RM_NET_END_NO_NETWORK: return "NO NETWORK";
  case RM_NET_END_HOST_LEFT: return "THE HOST LEFT THE GAME";
  case RM_NET_END_LOST: return "THE CONNECTION WAS LOST";
  case RM_NET_END_FULL: return "THAT GAME IS FULL";
  case RM_NET_END_RACING: return "THAT GAME IS RACING";
  case RM_NET_END_VERSION: return "THAT GAME IS ANOTHER VERSION";
  }
  return "";
}

/* into the lobby: on Ready, or first on Car */
static void go_lobby(void)
{
  go(PAGE_LOBBY, HAS_CAR ? 0 : g_rm_net.host ? 2 : 1);
}

/* the carousel chose */
static void begin(int what)
{
  s_said_t = 0;
  strcpy(s_own.name, rm_net_name());
  if ((what == FIRST_HOST ? rm_net_host(&s_own, &s_rules) : rm_net_search(&s_own)) != 0) {
    say(ended_words(RM_NET_END_NO_NETWORK));
    rm_net_leave();
    return;
  }
  g_rm_net.ended = RM_NET_END_NONE;
  if (what == FIRST_HOST) {
    go_lobby();
  } else {
    go(PAGE_FIND, 0);
  }
}

/* what happened on the network since the last frame */
static void watch(void)
{
  if (g_rm_net.state == RM_NET_IN_GAME) {
    if (s_page == PAGE_FIND || s_page == PAGE_FIRST) {
      s_said_t = 0;
      go_lobby();
    }
    if (g_rm_net.lobby.phase != RM_NET_PHASE_LOBBY && rm_net_is_racer(g_rm_net.me)) {
      BrMusicFadeTo(0.0f, 0.2f);
      leave_for(race);
    }
    return;
  }
  if (g_rm_net.ended != RM_NET_END_NONE) {
    say(ended_words(g_rm_net.ended));
    g_rm_net.ended = RM_NET_END_NONE;
  }
  if (g_rm_net.state == RM_NET_OFF) {
    if (s_page != PAGE_FIRST && s_page != PAGE_RESULTS) {
      go(PAGE_FIRST, 0);
    }
  } else if (s_page == PAGE_LOBBY || s_page == PAGE_NAME) {
    go(PAGE_FIND, 0);
  }
}

/* ---- drawing --------------------------------------------------------------- */
static void colours(int chosen, int off)
{
  if (off) {
    BrTextSetColours(0x70, 0x70, 0x70, 0x50, 0x50, 0x50);
  } else if (chosen) {
    BrTextSetColours(0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0);
  } else {
    BrTextSetColours(0xFF, 0xF5, 0, 200, 0, 0);
  }
}

static void white(void) { BrTextSetColours(0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF); }
static void yellow(void) { BrTextSetColours(0xFF, 0xF0, 0x50, 0xFF, 0xF0, 0x50); }

static void text(int align, const char *s, int x, int y)
{
  if (align < 0) {
    BrTextAlignLeft();
  } else if (align > 0) {
    BrTextAlignRight();
  } else {
    BrTextAlignCentre();
  }
  BrTextPrint((char *)s, x, y);
}

static void rows_font(void)
{
  BrTextHighlightOff();
  BrTextSetFont(12);
}

/* a row of a list, centred */
static void row(int i, const char *s, int y, int off)
{
  rows_font();
  colours(i == s_row, off);
  tgr_touch_row(i, s_row);
  text(0, s, CX, y);
}

/* a filled rectangle, in the text's pixels (the picture is drawn at twice those) */
static void fill(int x, int y, int w, int h, int r, int g, int b)
{
  gDPPipeSync(D_8028A858++);
  gDPSetCycleType(D_8028A858++, G_CYC_FILL);
  gDPSetRenderMode(D_8028A858++, 0, 0);
  gDPSetCombine(D_8028A858++, 0xffffff, 0xfffdf6fb);
  gDPSetFillColor(D_8028A858++, (r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | 1);
  gDPFillRectangle(D_8028A858++, x * 2, y * 2, (x + w) * 2, (y + h) * 2);
  gDPPipeSync(D_8028A858++);
}

static void said(int y)
{
  if (s_said_t > 0) {
    BrTextHighlightOff();
    BrTextSetFont(11);
    yellow();
    text(0, s_said, CX, y);
  }
}

static const char *track_name(int track, int mirrored) { return BrMenuTracks[track % 5 + (mirrored ? 5 : 0)]->label; }

/* what is raced, in a line */
static void draw_rules(const RmNetRules *r, int y)
{
  char buf[96];

  BrTextHighlightOff();
  BrTextSetFont(14);
  yellow();
  sprintf(buf, "%s", track_name(r->track, r->mirrored));
  text(0, buf, CX, y);
  BrTextSetFont(10);
  white();
  sprintf(buf, "%s   %d %s   Catch-Up %s", BrMenuWeather[r->weather % 5]->label, r->laps, r->laps == 1 ? "lap" : "laps",
          r->catch_up ? "On" : "Off");
  text(0, buf, CX, y + 12);
}

/* ---- the lobby's rows ------------------------------------------------------ */
static int s_do[8], s_rows;

static int ready(void) { return g_rm_net.lobby.player[g_rm_net.me].ready; }

static void lobby_rows(void)
{
  s_rows = 0;
  s_do[s_rows++] = DO_READY;
  if (g_rm_net.host) {
    s_do[s_rows++] = DO_START;
  }
  s_do[s_rows++] = DO_CAR;
  if (g_rm_net.host) {
    s_do[s_rows++] = DO_TRACK;
    s_do[s_rows++] = DO_CATCH_UP;
  }
  s_do[s_rows++] = DO_NAME;
  s_do[s_rows++] = DO_LEAVE;
  if (s_row >= s_rows) {
    s_row = s_rows - 1;
  }
}

static void draw_lobby(void)
{
  static const char *const k_word[] = { "", "Start Race", "Car", "Track", "", "Name", "Leave Game" };
  const RmNetLobby *l = &g_rm_net.lobby;
  char buf[64], name[RM_NET_NAME];
  int i, y;

  draw_rules(&l->rules, 60);
  for (i = 0, y = 86; i < RM_NET_PLAYERS; i++, y += 11) {
    const RmNetPlayer *p = &l->player[i];

    if (!p->present) {
      BrTextHighlightOff();
      BrTextSetFont(10);
      colours(0, 1);
      text(-1, "Open", 52, y);
      continue;
    }
    if (p->coloured) {
      fill(36, y - 8, 12, 8, 0, 0, 0);
      fill(37, y - 7, 10, 6, p->rgb[0], p->rgb[1], p->rgb[2]);
    }
    BrTextHighlightOff();
    BrTextSetFont(10);
    if (i == g_rm_net.me) {
      yellow();
    } else {
      white();
    }
    rm_net_name_clean(name, p->name);
    text(-1, name, 52, y);
    text(-1, p->car == RM_NET_NO_CAR ? "No car yet" : rm_car_name_br(p->car), 124, y);
    if (i == 0) {
      text(1, "Host", 226, y);
    } else {
      sprintf(buf, "%d ms", p->ping);
      text(1, buf, 226, y);
    }
    if (p->ready) {
      BrTextSetColours(0x60, 0xFF, 0x60, 0x20, 0xC0, 0x20);
    } else {
      colours(0, 1);
    }
    text(1, p->ready ? "Ready" : "Not Ready", 286, y);
  }
  lobby_rows();
  y = 198 - (s_rows - 1) * 11;
  for (i = 0; i < s_rows; i++, y += 11) {
    int what = s_do[i];

    if (what == DO_READY) {
      row(i, ready() ? "Ready: Yes" : "Ready: No", y, !HAS_CAR);
    } else if (what == DO_CATCH_UP) {
      row(i, l->rules.catch_up ? "Catch-Up: On" : "Catch-Up: Off", y, 0);
    } else {
      row(i, k_word[what], y, what == DO_START && !rm_net_can_start());
    }
  }
  if (s_said_t > 0) {
    said(210);
  } else {
    BrTextHighlightOff();
    BrTextSetFont(10);
    white();
    text(0, !HAS_CAR ? "Choose a car" :
            rm_net_players() < 2 ? "Waiting for other players" :
            !ready() ? "Ready when you are" :
            !rm_net_can_start() ? "Waiting for everybody to be ready" :
            g_rm_net.host ? "Everybody is ready" : "The host starts the race", CX, 210);
  }
}

static void draw_find(void)
{
  char buf[96], name[RM_NET_NAME];
  int i, y = 84;

  if (g_rm_net.state == RM_NET_JOINING) {
    rows_font();
    white();
    text(0, "JOINING", CX, 120);
    return;
  }
  for (i = 0; i < g_rm_net.games; i++, y += 15) {
    const RmNetGame *g = &g_rm_net.found[i];
    int off = !g->same || g->racing || g->players >= RM_NET_PLAYERS;

    BrTextHighlightOff();
    BrTextSetFont(11);
    colours(i == s_row, off);
    rm_net_name_clean(name, g->host);
    tgr_touch_row(i, s_row);
    text(-1, name, 40, y);
    text(-1, track_name(g->track, g->mirrored), 124, y);
    if (!g->same) {
      strcpy(buf, "Other Version");
    } else if (g->racing) {
      strcpy(buf, "Racing");
    } else {
      sprintf(buf, "%d of %d", g->players, RM_NET_PLAYERS);
    }
    text(1, buf, 284, y);
  }
  if (s_said_t > 0) {
    said(210);
    return;
  }
  BrTextHighlightOff();
  BrTextSetFont(11);
  white();
  if (g_rm_net.games == 0) {
    if (s_blink < 0.6f) {
      text(0, "SEARCHING FOR GAMES", CX, 120);
    }
    BrTextSetFont(10);
    if (rm_net_has_near()) {
      text(0, "On this network, and phones close by", CX, 140);
      text(0, "with Bluetooth and Wi-Fi on", CX, 152);
    } else {
      text(0, "On this network", CX, 140);
    }
  } else {
    BrTextSetFont(10);
    text(0, "Choose a game to join", CX, 210);
  }
}

static void draw_name(void)
{
  char c[2] = { 0, 0 };
  int i, x = CX - RM_NET_NAME_MOST * 16 / 2 + 8;

  tgr_touch_value_row();                /* a swipe up is the next letter */
  for (i = 0; i < RM_NET_NAME_MOST; i++, x += 16) {
    fill(x - 6, 124, 12, 2, i == s_letter ? 0xFF : 0x80, i == s_letter ? 0xFF : 0x80, i == s_letter ? 0 : 0x80);
    c[0] = s_name[i];
    if (c[0] != ' ') {
      BrTextHighlightOff();
      BrTextSetFont(20);
      colours(i == s_letter, 0);
      text(0, c, x, 120);
    }
  }
  BrTextHighlightOff();
  BrTextSetFont(10);
  white();
  text(0, "Up and down for the letter,", CX, 152);
  text(0, "left and right for the place", CX, 164);
}

static void draw_results(void)
{
  char buf[64];
  int i, y = 100;

  draw_rules(&s_raced, 66);
  for (i = 0; i < s_results; i++, y += 26) {
    const Result *r = &s_result[i];

    BrTextHighlightOff();
    BrTextSetFont(14);
    if (r->me) {
      yellow();
    } else {
      white();
    }
    sprintf(buf, "%d", i + 1);
    text(-1, buf, 40, y);
    text(-1, r->name, 58, y);
    if (r->left) {
      strcpy(buf, "Left");
    } else if (r->total <= 0.0f) {
      strcpy(buf, "Time Up");
    } else {
      BrTimeFormat(buf, r->total);
    }
    text(1, buf, 284, y);
    BrTextSetFont(10);
    text(-1, rm_car_name_br(r->car), 58, y + 11);
    if (r->best > 0.0f) {
      strcpy(buf, "Best Lap ");
      BrTimeFormat(buf + strlen(buf), r->best);
      text(1, buf, 284, y + 11);
    }
  }
}

static void draw(void)
{
  switch (s_page) {
  case PAGE_FIND: draw_find(); break;
  case PAGE_LOBBY: draw_lobby(); break;
  case PAGE_NAME: draw_name(); break;
  case PAGE_RESULTS: draw_results(); break;
  }
}

/* the carousel's line: what went wrong */
static void under_caption(int item)
{
  (void)item;
  said(90);
}

/* ---- input ----------------------------------------------------------------- */
static void name_open(void)
{
  int n;

  strcpy(s_name, rm_net_name());
  for (n = (int)strlen(s_name); n < RM_NET_NAME_MOST; n++) {
    s_name[n] = ' ';
  }
  s_name[RM_NET_NAME_MOST] = 0;
  s_letter = 0;
  s_lobby_row = s_row;
  rm_net_set_ready(0);
  go(PAGE_NAME, 0);
}

static void name_input(unsigned int p)
{
  static const char k_letters[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.";
  int n = (int)sizeof k_letters - 1, k;
  const char *at = strchr(k_letters, s_name[s_letter]);

  if (p & (UP | DOWN)) {
    k = at ? (int)(at - k_letters) : 0;
    s_name[s_letter] = k_letters[(k + (p & UP ? 1 : n - 1)) % n];
    sound(0);
  } else if (p & (LEFT | RIGHT)) {
    s_letter = (s_letter + (p & RIGHT ? 1 : RM_NET_NAME_MOST - 1)) % RM_NET_NAME_MOST;
    sound(0);
  } else if (p & (A | B)) {
    sound(1);
    if (p & A) {
      rm_net_name_set(s_name);
      strcpy(s_own.name, rm_net_name());
      rm_net_set_own(&s_own);
    }
    go(PAGE_LOBBY, s_lobby_row);
  }
}

static void lobby_choose(void)
{
  switch (s_do[s_row]) {
  case DO_READY:
    if (HAS_CAR) {
      rm_net_set_ready(!ready());
    } else {
      say("CHOOSE A CAR FIRST");
    }
    break;
  case DO_START:
    if (rm_net_can_start()) {
      rm_net_start(tgr_clock());
    } else {
      say(rm_net_players() < 2 ? "NOBODY HAS JOINED YET" : "NOT EVERYBODY IS READY");
    }
    break;
  case DO_CAR:
    rm_net_set_ready(0);
    s_lobby_row = s_row;
    picks_begin();
    leave_for(BrCarSelect);
    break;
  case DO_TRACK:
    s_lobby_row = s_row;
    picks_begin();
    leave_for(BrTrackSelectScreen);
    break;
  case DO_CATCH_UP:
    s_rules.catch_up ^= 1;
    rm_net_set_rules(&s_rules);
    break;
  case DO_NAME:
    name_open();
    break;
  case DO_LEAVE:
    rm_net_leave();
    go(PAGE_FIRST, 0);
    break;
  }
}

static void input(void)
{
  unsigned int p;
  int n;

  BrPadStickToButtons(PAD);
  p = PAD->pressed & (UP | DOWN | LEFT | RIGHT | A | B);
  if (p == 0) {
    return;
  }
  BrPadConsume(PAD, p);
  if (s_page == PAGE_NAME) {
    name_input(p);
    return;
  }
  if (s_page == PAGE_LOBBY) {
    lobby_rows();
  }
  n = s_page == PAGE_LOBBY ? s_rows : s_page == PAGE_FIND ? g_rm_net.games : 0;
  if (p & (UP | DOWN)) {
    if (n > 1) {
      s_row = (s_row + (p & UP ? n - 1 : 1)) % n;
      sound(0);
    }
    return;
  }
  if (s_page == PAGE_RESULTS) {
    if (p & (A | B)) {
      sound(1);
      go(g_rm_net.state == RM_NET_IN_GAME ? PAGE_LOBBY : PAGE_FIRST, 0);
    }
    return;
  }
  if (p & B) {                          /* out of the game, or of the search */
    sound(1);
    rm_net_leave();
    go(PAGE_FIRST, 0);
  } else if (p & A) {
    sound(1);
    if (s_page == PAGE_LOBBY) {
      lobby_choose();
    } else if (s_row < n && g_rm_net.state == RM_NET_SEARCHING) {
      const RmNetGame *g = &g_rm_net.found[s_row];

      if (!g->same || g->racing || g->players >= RM_NET_PLAYERS) {
        say(ended_words(!g->same ? RM_NET_END_VERSION : g->racing ? RM_NET_END_RACING : RM_NET_END_FULL));
      } else {
        s_said_t = 0;
        rm_net_join(g);
      }
    }
  } else if (s_page == PAGE_LOBBY && s_do[s_row] == DO_CATCH_UP) {      /* left and right */
    sound(1);
    lobby_choose();
  }
}

/* ---- the race -------------------------------------------------------------- */
/* one frame as a mode: the race whole, on Boss Rally's engine, then its results */
static void race(void)
{
  HostRace r;
  HostRaceResult res[RM_NET_PLAYERS];
  RmNetLobby l = g_rm_net.lobby;        /* (who is in it, and in what, as it began) */
  const RmNetPlayer *own = &l.player[g_rm_net.me];
  int i, k = 0, n = 0, ok;

  memset(&r, 0, sizeof r);
  r.net = 1;
  r.mode = HOST_RACE_ARCADE;
  r.track = l.rules.track;
  r.mirrored = l.rules.mirrored;
  r.weather = l.rules.weather;
  r.laps = l.rules.laps;
  r.car = own->car;
  r.handling = 1;
  r.automatic = own->automatic;
  r.tires = own->tires;
  r.suspension = own->suspension;
  r.players = 1;
  r.car2 = -1;
  r.paint[0] = s_paint;
  ok = rm_net_handoff(&r, res);
  if (!ok) {
    rm_net_leave();
    say("THE RACE COULD NOT START");
  } else if (g_rm_net.state == RM_NET_IN_GAME && rm_net_called_off()) {
    say("THE HOST ENDED THE RACE");
  }
  s_results = 0;
  s_raced = l.rules;
  if (ok && res[0].outcome == HOST_RACE_FINISHED) {
    for (i = 0; i < RM_NET_PLAYERS; i++) {
      Result a;

      if (!(l.racers >> i & 1)) {
        continue;
      }
      rm_net_name_clean(a.name, l.player[i].name);
      a.car = l.player[i].car;
      a.me = i == g_rm_net.me;
      a.laps = res[k].laps;
      a.total = res[k].laps >= l.rules.laps ? res[k].total : 0.0f;
      a.best = res[k].best;
      a.left = a.total <= 0.0f && !g_rm_net.lobby.player[i].present;
      n = res[k].place >= 0 && res[k].place < RM_NET_PLAYERS ? res[k].place : RM_NET_PLAYERS - 1;
      s_result[n] = a;
      s_results++;
      k++;
    }
    rm_net_set_done();
  }
  rm_menu_tune_restart();               /* (the race's set-up loaded its track's) */
  go(s_results ? PAGE_RESULTS : g_rm_net.state == RM_NET_IN_GAME ? PAGE_LOBBY : PAGE_FIRST, 0);
  s_lobby_row = 0;
  BrModeSet(rm_net_screen);
}

/* ---- the screen ------------------------------------------------------------ */
static void enter(void)
{
  int i;

  s_item[FIRST_HOST].label = "Host Game";
  s_item[FIRST_FIND].label = "Find Game";
  for (i = 0; i < FIRST_ROWS; i++) {
    s_item[i].flags = 2;                /* chosen at once (BrMenu returns 1), no fade out */
    s_item[i].icon = rm_options_icon_net(i + 1);
    s_item[i].iconRomStart = s_item[i].iconRomEnd = 0;
    s_items[i] = &s_item[i];
  }
  s_items[FIRST_ROWS] = 0;
  D_80271FA4 = -1;
  D_80271FA0 = -1;
  D_8026FF08 = 2;                       /* (either pad: as the main menu) */
  BrFrontMenuEnter(s_items, &s_count);
  D_80271FC8 = under_caption;
  D_80271FB0 = &BrRomImgMainPanel;      /* the main menu's banner and its place */
  D_80271FB4 = 25;
  D_80271FB8 = 14;
  D_80271FBC = 280;
  D_80271FC0 = 32;
  s_next = 0;
  s_in = 1;
}

/* the main menu's row */
void rm_net_enter(void)
{
  s_page = PAGE_FIRST;
  s_sel = 0;
  s_said_t = 0;
  BrModeSet(rm_net_screen);
}

void rm_net_screen(void)
{
  static char *const title[] = { "NETWORK PLAY", "FIND GAME", "LOBBY", "NAME", "RESULTS" };
  int res, list;

  if (!s_in) {
    enter();
    if (s_page == PAGE_LOBBY) {
      s_row = s_lobby_row;
    }
  }
  if (s_said_t > 0) {
    s_said_t -= D_8028AAD8;
  }
  s_blink += D_8028AAD8;
  while (s_blink > 0.9f) {
    s_blink -= 0.9f;
  }
  if (s_next == 0) {
    watch();
  }
  if (s_next == 0 && s_page != PAGE_FIRST && D_80271FD4 != 0) {
    input();
  }
  if (s_page == PAGE_FIND && s_row >= g_rm_net.games) {
    s_row = g_rm_net.games ? g_rm_net.games - 1 : 0;
  }
  list = s_page != PAGE_FIRST;
  D_80271FCC = list ? draw : 0;
  D_80271FA0 = list || s_next ? 0 : -1; /* a list up: the carousel takes no one's input */
  D_80271FA4 = list || s_next ? 0 : -1;
  res = BrMenu(title[s_page], s_count, s_items, &s_sel, 0, 0, 0, 0, 0, 0x50, 0x70);
  D_80271FA0 = -1;
  D_80271FA4 = -1;
  if (res == 0) {
    return;
  }
  if (D_80271FD4 == 0) {                /* faded out */
    s_in = 0;
    if (s_next != 0) {
      BrModeSet(s_next);
      s_next = 0;
    } else {                            /* B on the carousel */
      BrModeSet(BrMainMenu);
    }
  } else if (res == 1) {
    begin(s_sel);
  }
}
