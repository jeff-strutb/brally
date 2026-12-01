/* rmsaves.c (port): Top Gear Rally Remastered's saved games, a carousel of the
 * game's own (BrMenu, as the options screen's), from the main menu's Saves row
 * (rmmainmenu.c), in place of the cartridge's DATA LOAD/SAVE.  The saves are
 * the app's (ports/remastered/platform/saves.c: ten slots, each the whole of
 * what is open and the championship as it stands); nothing is the Controller
 * Pak's.
 *
 * Each slot is an item of the ring: its icon, turning on the disc as icons do,
 * is the course the saved championship is on (its round's race, mirrored in a
 * mirrored season: the course menu's own model of it, from the cartridge); its
 * caption is the slot (SLOT n); under it, in white, the season and round and
 * when it was saved, or EMPTY (no icon).  Left and right turn the ring.
 *
 * A on an empty slot saves there.  On a used one a question comes up under the
 * caption: Load, Overwrite or Delete (left and right, or up and down), A takes
 * it and asks once more (Yes / No), B puts the question away; while it is up
 * the ring does not turn (the carousel takes no player's input: D_80271FA0).
 * B with none goes back to the main menu.  A load puts the saved game in for
 * both games at once (progress.c). */
#include "tgr/common.h"
#include "tgr/car.h"
#include "tgr/pad.h"
#include "tgr/menu.h"
#include "tgr/season.h"
#include "tgr/romimage.h"

/* -- declarations -- */
extern int D_80271FA0;                  /* the menu's player (-1: any) */
extern int D_80271FA4;                  /* the players the menu takes (a bit each) */
extern int D_80271FA8;                  /* the port of the controlling pad */
extern void (*D_80271FC8)(int);         /* the menu's row hook (under the caption) */
extern void *D_80271FB0;                /* the menu's panel */
extern int D_80271FB4, D_80271FB8, D_80271FBC, D_80271FC0;
extern BrRomImage D_802722C0;           /* the main menu's banner */
extern int D_8028AAB0;                  /* screen width */
extern int D_8028AAB4;                  /* screen height */
extern MenuItem *D_80271D1C[];          /* the course menu's rows (five courses, then mirrored) */
extern BrRound D_8028B944[];            /* the championship's rounds: each race's course */
extern int (*rm_menu_icon_hook)(MenuItem *item, int x, int y, float spin);   /* frontbuttons.c */
unsigned int BrIfaceMemAlloc(int size);
int  BrRomReadSize(int rom);
void *BrModelLoad(void *dst, int rom);
void BrFrontMenuEnter(MenuItem **items, int *count);
int  BrMenu(char *title, int n, MenuItem **items, int *sel, int (*ok)(int), int r1, int g1, int b1, int r2,
            int g2, int b2);
void BrModeSet(void (*mode)(void));
void BrMainMenu(void);
void BrPadConsume(BrPadRec *pad, unsigned int bits);
void BrPadStickToButtons(unsigned int pad);
void BrTextHighlightOff(void);
void BrTextAlignCentre(void);
void BrTextSetColours(int a, int b, int c, int d, int e, int f);
void BrTextSetFont(int font);
void BrTextPrint(char *s, int x, int y);
/* the app's (ports/remastered/platform/saves.c) */
int  rm_saves_slots(void);
void rm_saves_scan(void);
int  rm_saves_info(int i, int *season, int *round, int *race, char *when, int n);
int  rm_saves_save(int i);
int  rm_saves_load(int i);
void rm_saves_delete(int i);
/* -- end declarations -- */

#define PAD (&D_8036A8E0[D_80271FA8])
#define NSLOTS 10
#define NCOURSES 10                     /* the course menu's rows */

enum { ASK_NONE, ASK_WHAT, ASK_SURE };
enum { DO_LOAD, DO_OVERWRITE, DO_DELETE };

static MenuItem s_item[NSLOTS];
static MenuItem *s_items[NSLOTS + 1];
static char s_label[NSLOTS][32];
static int s_state[NSLOTS], s_season[NSLOTS], s_round[NSLOTS], s_race[NSLOTS];
static char s_when[NSLOTS][24];
static int s_count;                     /* the carousel's (BrFrontMenuEnter) */
static int s_sel;                       /* the chosen slot */
static int s_in;
static int s_ask, s_choice, s_yes;
static char s_said[40];
static float s_said_t;
static unsigned int s_icon[NCOURSES];  /* each course's model, loaded once a visit (0: not yet) */

/* ---- the courses --------------------------------------------------------------- */
/* the course a saved championship is on: its round's race (the course menu's
   row, the other half's in a mirrored season, as the season screen shows it) */
static int course_of(int i)
{
  int round = s_round[i] < 6 ? s_round[i] : 5, race = s_race[i], k;

  if (race < 0 || race >= D_8028B944[round].x8 || race > 3) {
    race = 0;
  }
  k = D_8028B944[round].races[race][0];
  if (s_season[i] & 1) {
    k = k < 5 ? k + 5 : k - 5;
  }
  return k >= 0 && k < NCOURSES ? k : 0;
}

/* slot i's icon: its course's model, loaded the first time this visit (the
   menu's memory: BrFrontMenuEnter empties it on the way in); none when empty */
static void course_icon(int i)
{
  int k;

  s_item[i].icon = 0;
  s_item[i].iconRomStart = 0;
  s_item[i].iconRomEnd = 0;
  if (s_state[i] != 1) {
    return;
  }
  k = course_of(i);
  if (!s_icon[k]) {
    int rom = D_80271D1C[k]->iconRomStart;
    s_icon[k] = BrIfaceMemAlloc(BrRomReadSize(rom));
    BrModelLoad(TGR_PTR(void *, s_icon[k]), rom);
  }
  s_item[i].icon = s_icon[k];
  s_item[i].iconRomStart = D_80271D1C[k]->iconRomStart;
  s_item[i].iconRomEnd = D_80271D1C[k]->iconRomEnd;
}

/* an empty slot's icon: none (its caption says EMPTY SLOT), not its label drawn large */
static int no_icon(MenuItem *item, int x, int y, float spin)
{
  (void)x;
  (void)y;
  (void)spin;
  return item >= s_item && item < s_item + NSLOTS;
}

/* ---- the slots ------------------------------------------------------------------- */
static void refresh(void)
{
  int i;

  rm_saves_scan();
  for (i = 0; i < NSLOTS; i++) {
    s_state[i] = rm_saves_info(i, &s_season[i], &s_round[i], &s_race[i], s_when[i], sizeof s_when[i]);
    sprintf(s_label[i], "SLOT %d", i + 1);   /* the caption; the championship and when under it (row_hook) */
    s_item[i].label = tgr_addr32(s_label[i]);
    course_icon(i);
  }
}

static void say(const char *fmt, int slot)
{
  sprintf(s_said, fmt, slot + 1);       /* (fmt's %% keeps its colour code) */
  s_said_t = 2.5f;
}

/* the choices a slot offers: a saved game Load, Overwrite, Delete; a file that
   is not one Overwrite, Delete */
static int what_count(void) { return s_state[s_sel] == 1 ? 3 : 2; }
static int what_of(int k) { return what_count() == 3 ? k : k + 1; }

/* ---- the screen ------------------------------------------------------------------ */
static void choice_colours(int chosen)
{
  if (chosen) {
    BrTextSetColours(0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0);
  } else {
    BrTextSetColours(0xFF, 0xF5, 0, 200, 0, 0);
  }
}

/* under the caption: the slot and when, or the question, or what was done */
static void row_hook(int row)
{
  char buf[64];
  int cx = D_8028AAB0 / 2, y = D_8028AAB4 * 20 / 64 + 18;
  int k;

  BrTextHighlightOff();
  BrTextAlignCentre();
  if (s_ask == ASK_WHAT) {
    static char *const what[3] = { "LOAD", "OVERWRITE", "DELETE" };
    BrTextSetFont(14);
    for (k = 0; k < what_count(); k++) {
      choice_colours(k == s_choice);
      BrTextPrint(what[what_of(k)], cx + (k * 2 - (what_count() - 1)) * 44, y);
    }
    return;
  }
  if (s_ask == ASK_SURE) {
    static char *const sure[3] = { "LOAD SLOT %d?", "OVERWRITE SLOT %d?", "DELETE SLOT %d?" };
    BrTextSetFont(14);
    BrTextSetColours(0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0);
    sprintf(buf, sure[what_of(s_choice)], s_sel + 1);
    BrTextPrint(buf, cx, y);
    choice_colours(s_yes);
    BrTextPrint("YES", cx - 24, y + 14);
    choice_colours(!s_yes);
    BrTextPrint("NO", cx + 24, y + 14);
    return;
  }
  BrTextSetFont(11);
  if (s_said_t > 0) {
    BrTextPrint(s_said, cx, y);
    return;
  }
  if (s_state[row] == 1) {
    sprintf(buf, "%%wwSEASON %d ROUND %d   %s", s_season[row] + 1, s_round[row] + 1, s_when[row]);
  } else {
    sprintf(buf, "%%ww%s", s_state[row] == 0 ? "EMPTY" : "UNREADABLE");
  }
  BrTextPrint(buf, cx, y);
}

static void enter(void)
{
  int i;

  for (i = 0; i < NSLOTS; i++) {
    s_item[i].flags = 2;                /* chosen at once (BrMenu returns 1), no fade out */
    s_items[i] = &s_item[i];
  }
  s_items[NSLOTS] = 0;
  for (i = 0; i < NCOURSES; i++) {
    s_icon[i] = 0;
  }
  for (i = 0; i < NSLOTS; i++) {        /* (no icons yet: the menu's memory is emptied next) */
    s_item[i].icon = s_item[i].iconRomStart = s_item[i].iconRomEnd = 0;
  }
  D_80271FA4 = -1;
  D_80271FA0 = -1;
  BrFrontMenuEnter(s_items, &s_count);
  refresh();                            /* the slots, their courses' models loaded now */
  D_80271FC8 = row_hook;
  D_80271FB0 = &D_802722C0;             /* the main menu's banner and its place */
  D_80271FB4 = 25;
  D_80271FB8 = 14;
  D_80271FBC = 280;
  D_80271FC0 = 32;
  s_ask = ASK_NONE;
  s_said_t = 0;
  s_in = 1;
}

/* the question's input (the carousel takes none while it is up) */
static void ask_input(void)
{
  unsigned int p;

  BrPadStickToButtons(tgr_addr32(PAD));
  p = PAD->pressed;
  if (p & 0xF) {                        /* any way: the next choice */
    BrPadConsume(PAD, 0xF);
    if (s_ask == ASK_WHAT) {
      s_choice = (s_choice + (p & 0xC ? what_count() - 1 : 1)) % what_count();
    } else {
      s_yes ^= 1;
    }
  } else if (p & 0x20) {
    BrPadConsume(PAD, 0x20);
    s_ask--;
  } else if (p & 0x10) {
    BrPadConsume(PAD, 0x10);
    if (s_ask == ASK_WHAT) {
      s_ask = ASK_SURE;
      s_yes = 0;
    } else {
      if (s_yes) {
        switch (what_of(s_choice)) {
        case DO_LOAD:
          say(rm_saves_load(s_sel) ? "%%wwLOADED SLOT %d" : "%%wwSLOT %d COULD NOT BE LOADED", s_sel);
          break;
        case DO_OVERWRITE:
          say(rm_saves_save(s_sel) ? "%%wwSAVED IN SLOT %d" : "%%wwSLOT %d COULD NOT BE SAVED", s_sel);
          break;
        case DO_DELETE:
          rm_saves_delete(s_sel);
          say("%%wwSLOT %d DELETED", s_sel);
          break;
        }
        refresh();
      }
      s_ask = ASK_NONE;
    }
  }
}

void rm_saves_screen(void)
{
  int res;

  if (!s_in) {
    enter();
  }
  if (s_said_t > 0) {
    extern float D_8028AAD8;            /* seconds this frame */
    s_said_t -= D_8028AAD8;
  }
  if (s_ask != ASK_NONE) {
    ask_input();
  }
  D_80271FA0 = s_ask != ASK_NONE ? 0 : -1;   /* a question up: the carousel takes no one's input */
  D_80271FA4 = s_ask != ASK_NONE ? 0 : -1;
  rm_menu_icon_hook = no_icon;
  res = BrMenu("SAVES", s_count, s_items, &s_sel, 0, 0, 0, 0, 0x80, 0x40, 0x20);
  rm_menu_icon_hook = 0;
  D_80271FA0 = -1;
  D_80271FA4 = -1;
  switch (res) {
  case 1:                               /* A on a slot */
    if (s_state[s_sel] == 0) {
      say(rm_saves_save(s_sel) ? "%%wwSAVED IN SLOT %d" : "%%wwSLOT %d COULD NOT BE SAVED", s_sel);
      refresh();
    } else {
      s_ask = ASK_WHAT;
      s_choice = 0;
    }
    break;
  case 2:                               /* B: back to the main menu, faded out */
    s_in = 0;
    BrModeSet(BrMainMenu);
    break;
  }
}
