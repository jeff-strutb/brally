/* rmregion.c (port): what Top Gear Rally Remastered takes from the other
 * cartridges, as its Remaster Options choose (ports/remastered/platform/
 * options.h).  Remastered builds this game from the USA cartridge and from
 * Japan's (its PAL/Japan menus); each library carries a little of the
 * other from ROM 0x800000 (ports/remastered/tools/regionextras.py):
 *
 *   the front-end tune: Music Top Gear Rally (USA) plays the USA
 *   cartridge's, Top Gear Rally (PAL/Japan) Japan's (Europe's is the same
 *   tune; the races' pieces are the same in all three)
 *   the other cartridge's cars (below)
 */
#include "tgr/common.h"
#include "tgr/track.h"

/* -- declarations -- */
int  rm_option(int which);              /* the app's (ports/remastered/platform/options.h) */
void BrMusicStop(void);
unsigned int BrRomUnpack(unsigned char *dst, unsigned int rom, void *s);
void BrMusicStart(unsigned char *xm, unsigned char *buf);
extern char D_802AC400[];               /* the music's voices */
/* -- end declarations -- */

enum { RM_OPT_MUSIC = 1 };
enum { RM_MUSIC_PC, RM_MUSIC_N64, RM_MUSIC_N64_PAL };

#define RM_ROM_TUNE 0x800000            /* the other cartridge's tune */

/* the front-end tune's ROM offset, for the Music in force */
static int tune_want(void)
{
  int pal = rm_option(RM_OPT_MUSIC) == RM_MUSIC_N64_PAL;
#if TGR_REGION_JPN
  return pal ? TGR_AT(000EBC00) : RM_ROM_TUNE;
#else
  return pal ? RM_ROM_TUNE : TGR_AT(000EBC00);
#endif
}

/* the buffer the front-end tune is unpacked into: the track's own, so that a
 * track loaded over it (a race) is seen (the tune is not playing then) */
#define TUNE_BUF tgr_trackblob

/* the tune in the music's buffer: its ROM offset (-1: none known) and the
 * buffer's first bytes as it was put there, which tell whether the buffer
 * still holds it (the races' pieces and a track use the same buffer) */
#define RM_TUNE_SIG 64
static int s_tune = -1, s_tune_sig_due;
static unsigned char s_tune_sig[RM_TUNE_SIG];

/* the front-end tune to load now: the game's own loads of it, at start-up and
 * back on the main menu (startup/main.c, menus/mainmenu.c), unpack it into the
 * buffer straight after */
int rm_menu_tune(void)
{
  s_tune = tune_want();
  s_tune_sig_due = 1;
  return s_tune;
}

/* the front-end tune again, from its start */
void rm_menu_tune_restart(void)
{
  unsigned char *b = TUNE_BUF;

  BrMusicStop();
  BrRomUnpack(b, rm_menu_tune(), 0);
  memcpy(s_tune_sig, b, RM_TUNE_SIG);
  s_tune_sig_due = 0;
  BrMusicStart(b, (unsigned char *)D_802AC400);
}

/* each frame of the game, and of the pause screen over its menus: the
 * Soundtrack moved between the two cartridges' (or from Boss Rally's CD to
 * one of them) while the front-end tune plays, so the other cartridge's tune
 * starts.  Not while the buffer holds something else: the main menu loads the
 * tune the Soundtrack chose when the game is back there */
void rm_menu_tune_follow(void)
{
  unsigned char *b = TUNE_BUF;

  if (s_tune < 0) {
    return;
  }
  if (s_tune_sig_due) {
    memcpy(s_tune_sig, b, RM_TUNE_SIG);
    s_tune_sig_due = 0;
  }
  if (memcmp(b, s_tune_sig, RM_TUNE_SIG) != 0) {
    s_tune = -1;                        /* (the buffer was used for something else) */
    return;
  }
  if (rm_option(RM_OPT_MUSIC) != RM_MUSIC_PC && tune_want() != s_tune) {
    tgr_print("menu tune: 0x%x -> 0x%x\n", s_tune, tune_want());   /* (TGR_LOG) */
    rm_menu_tune_restart();
  }
}

/* ---- the other cartridge's cars --------------------------------------------
 * Japan's cartridge paints every car but the CUPRA its own way, and replaced
 * three cars with its own: Type-PJ for Type-RS (kind 3), Type-TR for Type-M3
 * (6), Type-MN for the Helmet (9).  Remastered offers both of each pair,
 * unlocked together (kinds 0 to 10): the three cars of Japan's own in the
 * car select's list beside the cars they replaced, the other cartridge's
 * liveries on up and down.  The game keeps the kind it knows (its tables,
 * its saves, its unlocks are by kind) and each player's choice says which of the two
 * cars that kind is.  The twin's record and model come from the other
 * cartridge (regionextras.py, ROM 0x840000).  Boss Rally, which runs the
 * races, has all six: Type-RS, M3 and the Helmet its cars 3, 6 and 9, Type-PJ,
 * TR and MN its 13, 14 and 15; the other cars it has once, and races the
 * same car for either cartridge's livery. */
#include "tgr/car.h"

void BrRomRead(void *dst, unsigned int rom, int n);
extern BrCarModelRec D_8028AE0C[];      /* car n's record */
extern int D_8028AE08;                  /* cars */
int BrCarSelectable(int n);

#define RM_ROM_TWINS 0x840000
#define RM_TW 11                        /* kinds 0..10 (regionextras.py, TWINS) */

static struct { int kind; BrCarModelRec rec; char name[16]; } s_tw[RM_TW];
static int s_ntw = -1;
static BrCarModelRec s_saved;
static int s_saved_kind = -1;
unsigned char rm_twin_car[4];             /* each player's: the other cartridge's car of its kind */
static unsigned char rm_slot_twin[16];    /* a model buffer holds the other cartridge's car of its kind */

static unsigned int rd32(const unsigned char *b) { return (unsigned int)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; }
static int rdi(const unsigned char *b) { return (int)rd32(b); }
static float rdf(const unsigned char *b) { unsigned int w = rd32(b); float f; memcpy(&f, &w, 4); return f; }

static void twin_load(void)
{
  unsigned char buf[4 + RM_TW * (4 + 0x60 + 16)];
  int i, k;

  if (s_ntw >= 0) {
    return;
  }
  BrRomRead(buf, RM_ROM_TWINS, sizeof buf);
  s_ntw = (int)rd32(buf);
  if (s_ntw < 0 || s_ntw > RM_TW) {
    s_ntw = 0;                          /* (no extras: a library built without them) */
  }
  for (i = 0; i < s_ntw; i++) {
    const unsigned char *e = buf + 4 + i * (4 + 0x60 + 16);
    BrCarModelRec *r = &s_tw[i].rec;
    const unsigned char *c = e + 4;     /* the record as the cartridge has it (0x60 bytes) */

    s_tw[i].kind = (int)rd32(e);
    memset(r, 0, sizeof *r);
    for (k = 0; k < 4; k++) {
      r->x04[k] = rdi(c + 0x04 + k * 4);
    }
    r->rom = rdi(c + 0x14);
    r->present = rdi(c + 0x18);
    r->size = rd32(c + 0x1C);
    r->dialRom = rdi(c + 0x20);
    r->x24 = rdi(c + 0x24);
    r->dialW = c[0x28];                 /* (the dial's and the lamps' sizes and places: bytes) */
    r->dialH = c[0x29];
    r->lampX = (signed char)c[0x2A];
    r->lampY = (signed char)c[0x2B];
    r->lampW = c[0x2C];
    r->lampH = c[0x2D];
    r->dialMode = c[0x2E];
    r->needleX = c[0x2F];
    r->needleY = c[0x30];
    r->needleMax = rdf(c + 0x34);
    r->needleRest = rdf(c + 0x38);
    r->drive = rdi(c + 0x3C);
    r->x40 = rdi(c + 0x40);
    r->maxSpeed = rdf(c + 0x44);
    r->accel = rdf(c + 0x48);
    r->x4c[0] = rdi(c + 0x4C);
    r->x4c[1] = rdi(c + 0x50);
    r->gears = rdi(c + 0x54);
    r->len = rdf(c + 0x58);
    r->wid = rdf(c + 0x5C);
    memcpy(s_tw[i].name, c + 0x60, 16);
    s_tw[i].name[15] = 0;
    r->name = s_tw[i].name;
  }
}

static BrCarModelRec *twin_rec(int kind)
{
  int i;

  twin_load();
  for (i = 0; i < s_ntw; i++) {
    if (s_tw[i].kind == kind) {
      return &s_tw[i].rec;
    }
  }
  return 0;
}

/* player p's car's record: the twin's when that is the player's choice */
BrCarModelRec *rm_car_rec(int p, int kind)
{
  BrCarModelRec *j = rm_twin_car[p & 3] ? twin_rec(kind) : 0;
  return j ? j : &D_8028AE0C[kind];
}

/* while the game loads player p's car of `kind` (its model streamed or read
 * by the kind's record), that record is the twin's if the player chose it */
void rm_car_rec_begin(int p, int kind, int slot)
{
  BrCarModelRec *j = rm_twin_car[p & 3] ? twin_rec(kind) : 0;
  rm_slot_twin[slot & 15] = j != 0;
  if (j) {
    s_saved = D_8028AE0C[kind];
    s_saved_kind = kind;
    D_8028AE0C[kind] = *j;
  }
}

void rm_car_rec_end(int p, int kind)
{
  (void)p;
  if (s_saved_kind == kind) {
    twin_rec(kind)->size = D_8028AE0C[kind].size;
    D_8028AE0C[kind] = s_saved;
    s_saved_kind = -1;
  }
}

/* the record of the car in model buffer `slot` (of kind k) */
BrCarModelRec *rm_slot_rec(int slot, int k)
{
  BrCarModelRec *j = rm_slot_twin[slot & 15] ? twin_rec(k) : 0;
  return j ? j : &D_8028AE0C[k];
}

/* the other cartridge's car of `kind` is this one's car in its own livery
 * (the same name: Type-CE and Japan's Type-CE), not a car of its own
 * (Type-RS and Type-PJ) */
static int twin_is_livery(int kind)
{
  BrCarModelRec *j = twin_rec(kind);

  return j && strcmp(j->name, D_8028AE0C[kind].name) == 0;
}

static unsigned char s_livery[4];       /* each player's: the other cartridge's livery (up and down) */

/* the car select's left and right: the next selectable car, each kind with
 * the other cartridge's car of its own beside it (Type-RS, then Type-PJ; the
 * Helmet, then Type-MN), so every car of both cartridges is in the one list;
 * a car the other cartridge only paints its own way is one car, in the
 * livery the player last chose (up and down, rm_car_livery).  A pair opens
 * together (BrCarSelectable is by kind).  1 when the choice moved */
int rm_car_step(BrCar *car, int p, int dir)
{
  int n = D_8028AE08, i;
  int k0 = car->x2058, t0 = rm_twin_car[p & 3] && twin_rec(k0) ? 1 : 0;
  int k = k0, pos = t0 && !twin_is_livery(k0), t;

  for (i = 0; i < 2 * n; i++) {
    if (dir > 0) {                      /* this kind's other car, else the next kind */
      if (!pos && twin_rec(k) && !twin_is_livery(k)) {
        pos = 1;
      } else {
        k = (k + 1) % n;
        pos = 0;
      }
    } else {                            /* the previous kind, its other car last */
      if (pos) {
        pos = 0;
      } else {
        k = (k + n - 1) % n;
        pos = twin_rec(k) && !twin_is_livery(k);
      }
    }
    if (BrCarSelectable(k)) {
      break;
    }
  }
  t = twin_is_livery(k) ? s_livery[p & 3] : pos;
  tgr_print("car step: player %d %d%s -> %d%s\n", p, k0, t0 ? " (twin)" : "", k, t ? " (twin)" : "");   /* (TGR_LOG) */
  car->x2058 = k;
  rm_twin_car[p & 3] = (unsigned char)t;
  return k != k0 || t != t0;
}

/* the car select's up and down: the car in the other cartridge's livery, or
 * back in this one's; 1 when the car has one */
int rm_car_livery(BrCar *car, int p)
{
  int k = car->x2058;

  if (!twin_is_livery(k)) {
    return 0;
  }
  s_livery[p & 3] ^= 1;
  rm_twin_car[p & 3] = s_livery[p & 3];
  tgr_print("car livery: player %d %d%s\n", p, k, rm_twin_car[p & 3] ? " (twin)" : "");   /* (TGR_LOG) */
  return 1;
}

/* the livery player p's car of `kind` wears, for the car select's title
 * ("TYPE-CE: JAPAN"); 0 when the car has one livery */
const char *rm_car_livery_name(int p, int kind)
{
  int japans;

  if (!twin_is_livery(kind)) {
    return 0;
  }
#if TGR_REGION_JPN
  japans = !rm_twin_car[p & 3];         /* the twin is the USA's */
#else
  japans = rm_twin_car[p & 3] != 0;     /* the twin is Japan's */
#endif
  return japans ? "Japan" : "USA";
}

/* the car select's line under the title, as the season screen's laps line
 * ("Push up or down to adjust number of laps"); 0 when the car has one
 * livery.  It goes through rm_ptext (rmprompt.c), which names the controls */
const char *rm_car_livery_hint(int p, int kind)
{
  (void)p;
  return twin_is_livery(kind) ? "%wwPush {UP} or {DOWN} to change livery" : 0;
}

/* the car Boss Rally races for player p of `kind`: kinds 3, 6 and 9 are its
 * 3, 6 and 9 on the USA's cartridge and its 13, 14 and 15 on Japan's */
int rm_car_br_code(int p, int kind)
{
  int japans = (kind == 3 || kind == 6 || kind == 9) &&
#if TGR_REGION_JPN
               !(rm_twin_car[p & 3] && twin_rec(kind));
#else
               rm_twin_car[p & 3] && twin_rec(kind);
#endif
  return japans ? 13 + (kind / 3 - 1) : kind;
}

/* the name of Boss Rally's car `code` (its 0..9, and 13, 14 and 15 Japan's
 * three), as this cartridge names its cars: for the app's saves
 * (ports/remastered/platform/saves.c); "" for none */
const char *rm_car_name_br(int code)
{
  int kind = code >= 13 && code <= 15 ? (code - 12) * 3 : code;
  BrCarModelRec *r;

  if (kind < 0 || kind >= D_8028AE08) {
    return "";
  }
#if TGR_REGION_JPN
  r = code >= 13 ? &D_8028AE0C[kind] : (twin_rec(kind) ? twin_rec(kind) : &D_8028AE0C[kind]);
#else
  r = code >= 13 && twin_rec(kind) ? twin_rec(kind) : &D_8028AE0C[kind];
#endif
  return r->name;
}
