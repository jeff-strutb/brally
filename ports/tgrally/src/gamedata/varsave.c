/* varsave.c -- saving and restoring blocks of game variables: a list of
 * {address, size} entries copied into or out of a buffer
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "tgr/common.h"
#include "tgr/car.h"
#include "tgr/pad.h"
#include "tgr/entity.h"
#include "tgr/mixer.h"
#include "tgr/sfx.h"
#include "tgr/airplane.h"

/* -- declarations -- */
typedef struct BrVarEnt {       /* one registered variable */
  void *ptr;                      /* NULL ends the list */
  int size;
} BrVarEnt;
typedef struct BrVarRomEnt {    /* one of the cartridge's own lists (initialised data) */
  void *ptr;                      /* NULL ends the list */
  int size;
} BrVarRomEnt;
void BrFatal(char *msg);
extern char D_8034E570[];
extern int D_80270788;                  /* a replay is running */
extern int D_8026FF18;                  /* the game mode */
extern int D_8026FF08;                  /* players */
extern int D_8028B304;                  /* laps in the race */
extern unsigned char D_8028B300[4];
extern unsigned char D_8028B790[4];
extern unsigned char D_8028ADF8[8];
extern unsigned char D_8028AE00[4];
extern unsigned char D_8028AAD0[4];
extern unsigned char D_8028AAD4[4];
extern unsigned char D_8028AAD8[4];
extern unsigned char D_8028AADC[4];
extern unsigned char D_8028B7EC[4];
extern unsigned char D_802A4A30[4];

/* What a player's last lap leaves for the instant replay: each racer's
 * recording of the lap, and the game variables as the lap began. */
typedef struct BrLapSave {
  unsigned char rec[2][0x3840];
  unsigned char vars[0x10000];
} BrLapSave;
static BrLapSave s_lap[2];              /* by the player whose lap it is */

/* The game variables a race keeps for replaying a lap (BrVarSaveAll: the
 * cars, entities, the pads' buttons and settings, the clocks and the
 * sound's state), and the few the frame keeps in the small list.  Each
 * entry is the variable and its size in bytes. */
static BrVarEnt s_allVars[] = {
  { D_8031B760, 3 * sizeof(BrCar) },
  { D_803239A0, sizeof D_803239A0 },
  { D_8028B300, sizeof D_8028B300 },
  { D_8028B790, sizeof D_8028B790 },
  { &D_8036A8E0[0].held, sizeof D_8036A8E0[0].held },
  { &D_8036A8E0[1].held, sizeof D_8036A8E0[1].held },
  { &D_8036A8E0[2].held, sizeof D_8036A8E0[2].held },
  { &D_8036A8E0[0].layout, sizeof D_8036A8E0[0].layout },
  { &D_8036A8E0[1].layout, sizeof D_8036A8E0[1].layout },
  { &D_8036A8E0[2].layout, sizeof D_8036A8E0[2].layout },
  { D_8028ADF8, sizeof D_8028ADF8 },
  { D_8028AE00, sizeof D_8028AE00 },
  { D_8028AAD0, sizeof D_8028AAD0 },
  { D_8028AAD4, sizeof D_8028AAD4 },
  { D_8028AAD8, sizeof D_8028AAD8 },
  { D_8028AADC, sizeof D_8028AADC },
  { D_802A4920, sizeof D_802A4920 },
  { D_80378F50, sizeof D_80378F50 },
  { &D_8026FF64, sizeof D_8026FF64 },
  { D_8028B7EC, sizeof D_8028B7EC },
  { &D_8028B7A0, sizeof D_8028B7A0 },
  { D_802A4A30, sizeof D_802A4A30 },
  { 0, 0 }
};
static BrVarEnt s_smallVars[] = {
  { D_8028B790, sizeof D_8028B790 },
  { D_8028ADF8, sizeof D_8028ADF8 },
  { D_8028AE00, sizeof D_8028AE00 },
  { D_8028AAD0, sizeof D_8028AAD0 },
  { D_8028AAD4, sizeof D_8028AAD4 },
  { D_8028AAD8, sizeof D_8028AAD8 },
  { D_8028AADC, sizeof D_8028AADC },
  { 0, 0 }
};
/* -- end declarations -- */

/* WHAT IT DOES: Copy every variable in a list into a buffer, one after the
 * other; using more than the space available is fatal, with both sizes in
 * the message.  Europe reads each variable at an offset from its registered
 * address (0 for the game's own copy) and returns the bytes used. */
/* @implements 0x8022ADCC tgr BrVarListSave */
#if TGR_REGION_EUR || TGR_REGION_JPN
int BrVarListSave(BrVarEnt *e, char *dst, int avail, int off)
#else
void BrVarListSave(BrVarEnt *e, char *dst, int avail)
#endif
{
  int i;
  char *start;
  char msg[80];

  start = dst;
  for (i = 0; e[i].ptr != 0; i++) {
#if TGR_REGION_EUR || TGR_REGION_JPN
    memcpy(dst, (char *)e[i].ptr + off, e[i].size);
#else
    memcpy(dst, e[i].ptr, e[i].size);
#endif
    dst += e[i].size;
  }
#if TGR_REGION_EUR || TGR_REGION_JPN
  i = dst - start;
  if (avail < i) {
    sprintf(msg, "VAR SAVE OVERFLOW (%d avail, %d used)", avail, i);
    BrFatal(msg);
  }
  return i;
#else
  if (avail < dst - start) {
    sprintf(msg, "VAR SAVE OVERFLOW (%d avail, %d used)", avail, dst - start);
    BrFatal(msg);
  }
#endif
}

/* WHAT IT DOES: Copy every variable in a list back out of a buffer
 * (Europe: to an offset from each registered address, returning the bytes
 * read). */
/* @implements 0x8022AE70 tgr BrVarListLoad */
#if TGR_REGION_EUR || TGR_REGION_JPN
int BrVarListLoad(BrVarEnt *e, char *src, int off)
#else
void BrVarListLoad(BrVarEnt *e, char *src)
#endif
{
  int i;
#if TGR_REGION_EUR || TGR_REGION_JPN
  char *start;

  start = src;
#endif

  for (i = 0; e[i].ptr != 0; i++) {
#if TGR_REGION_EUR || TGR_REGION_JPN
    memcpy((char *)e[i].ptr + off, src, e[i].size);
#else
    memcpy(e[i].ptr, src, e[i].size);
#endif
    src += e[i].size;
  }
#if TGR_REGION_EUR || TGR_REGION_JPN
  return src - start;
#endif
}

/* WHAT IT DOES: Copy every registered game variable into a player's last-lap
 * save, checking it fits the space reserved for it. */
/* @implements 0x8022AED8 tgr BrVarSaveAll */
void BrVarSaveAll(int slot)
{
#if TGR_REGION_EUR || TGR_REGION_JPN
  BrVarListSave(s_allVars, (char *)s_lap[slot].vars, sizeof s_lap[slot].vars, 0);
#else
  BrVarListSave(s_allVars, (char *)s_lap[slot].vars, sizeof s_lap[slot].vars);
#endif
}

/* WHAT IT DOES: Copy every registered game variable back out of a player's
 * last-lap save. */
/* @implements 0x8022AF08 tgr BrVarLoadAll */
void BrVarLoadAll(int slot)
{
#if TGR_REGION_EUR || TGR_REGION_JPN
  BrVarListLoad(s_allVars, (char *)s_lap[slot].vars, 0);
#else
  BrVarListLoad(s_allVars, (char *)s_lap[slot].vars);
#endif
}

/* WHAT IT DOES: Save the second variable list into its own 64-byte buffer. */
/* @implements 0x8022AF34 tgr BrVarSaveSmall */
void BrVarSaveSmall(void)
{
#if TGR_REGION_EUR || TGR_REGION_JPN
  BrVarListSave(s_smallVars, D_8034E570, 0x40, 0);
#else
  BrVarListSave(s_smallVars, D_8034E570, 0x40);
#endif
}

/* WHAT IT DOES: Restore the second variable list from its 64-byte buffer. */
/* @implements 0x8022AF64 tgr BrVarLoadSmall */
void BrVarLoadSmall(void)
{
#if TGR_REGION_EUR || TGR_REGION_JPN
  BrVarListLoad(s_smallVars, D_8034E570, 0);
#else
  BrVarListLoad(s_smallVars, D_8034E570);
#endif
}

#if TGR_REGION_EUR || TGR_REGION_JPN
#if TGR_REGION_EUR
extern int eur_D_8028DEC0;              /* demo frames played */
extern BrVarRomEnt eur_D_8028DEC4[];    /* the demo's resync lists */
extern BrVarRomEnt eur_D_8028E22C[];
extern BrVarRomEnt eur_D_8028E2CC[];
#define DEMO_FRAMES eur_D_8028DEC0
#define DEMO_VARS_A eur_D_8028E2CC
#define DEMO_VARS_B eur_D_8028E22C
#define DEMO_VARS_C eur_D_8028DEC4
#define DEMO_VA_A 0x8028E2CCu              /* (their original addresses: the builder reads them) */
#define DEMO_VA_B 0x8028E22Cu
#define DEMO_VA_C 0x8028DEC4u
#else
extern int jpn_D_8028D8F0;              /* demo frames played */
extern BrVarRomEnt jpn_D_8028D8F4[];    /* the demo's resync lists */
extern BrVarRomEnt jpn_D_8028DC5C[];
extern BrVarRomEnt jpn_D_8028DCFC[];
#define DEMO_FRAMES jpn_D_8028D8F0
#define DEMO_VARS_A jpn_D_8028DCFC
#define DEMO_VARS_B jpn_D_8028DC5C
#define DEMO_VARS_C jpn_D_8028D8F4
#define DEMO_VA_A 0x8028DCFCu
#define DEMO_VA_B 0x8028DC5Cu
#define DEMO_VA_C 0x8028D8F4u
#endif
extern int D_8026FF1C;                  /* which demo */
void BrCamTracksidePick(BrCar *car);
void BrCamTracksideAim(BrCar *car, BrCarCam *cam);

/* port: a resync list is the cartridge's own table (its pointers are native once the data
 * is lifted), naming fields inside records the port lays out its own way (the cars, the
 * entities, the pads), with the cartridge's sizes.  So the builder stores each variable's
 * bytes from the recording where the port has them (tgr_data_store: unit by unit) and keeps
 * the native bytes after the recording, one run a resync; the recording's own copy, which
 * the game passes over, holds where that run is (its distance from the recording's start).
 * A variable in the run: its native length, the padding before its bytes (they keep their
 * place's alignment, so a pointer among them is one), the bytes. */
typedef struct { uint32_t len, skip; } DemoVar;

/* the cartridge bytes a list takes in a recording */
static int DemoVarsBytes(BrVarRomEnt *e)
{
  int i, n = 0;

  for (i = 0; e[i].ptr != NULL; i++) {
    n += e[i].size;
  }
  return n;
}

/* a resync's run of one list copied in */
static void DemoVarsLoad(BrVarRomEnt *e, const unsigned char **run)
{
  DemoVar v;
  int i;

  for (i = 0; e[i].ptr != NULL; i++) {
    memcpy(&v, *run, sizeof v);
    memcpy(e[i].ptr, *run + sizeof v + v.skip, v.len);
    *run += (sizeof v + v.skip + v.len + 7) & ~(size_t)7;
  }
}

/* BUILDER (tgr --convert): one list of a resync, from the recording's bytes (src) to the
 * run's (at *at in blob, NULL: only counted); each variable is put back.  Answers the
 * recording's bytes the list takes. */
static int DemoVarsConvert(BrVarRomEnt *e, uint32_t va, const unsigned char *src, unsigned char *blob, size_t *at)
{
  static unsigned char save[0x10000];
  DemoVar v;
  int i, n = 0;
  uint32_t a;
  unsigned char *p;

  for (i = 0; e[i].ptr != NULL; i++) {
    a = tgr_data_word(va + i * 8);
    p = (unsigned char *)tgr_data_store(a, NULL, e[i].size, &v.len);
    if (p == NULL || p != (unsigned char *)e[i].ptr || v.len > sizeof save) {
      fprintf(stderr, "tgr: the demo's resync variable at %08X is not where its list says\n", a);
      exit(1);
    }
    v.skip = (uint32_t)(((uintptr_t)p - (*at + sizeof v)) & 7);
    if (blob != NULL) {
      memcpy(save, p, v.len);
      tgr_data_store(a, src + n, e[i].size, &v.len);
      memcpy(blob + *at, &v, sizeof v);
      memcpy(blob + *at + sizeof v + v.skip, p, v.len);
      memcpy(p, save, v.len);
    }
    *at += (sizeof v + v.skip + v.len + 7) & ~(size_t)7;
    n += e[i].size;
  }
  return n;
}

/* BUILDER: a demo's recording (len bytes, its first eight the header): wherever it holds the
 * 0xFF 0xFF marker the three variable lists follow; their runs go to blob (8-aligned; NULL:
 * only counted) and each resync's copy holds where its run is.  Answers the runs' bytes. */
size_t BrDemoVarsConvert(unsigned char *ghost, int len, unsigned char *blob)
{
  int pos, n;
  size_t at = 0;
  long long rel;

  for (pos = 8; pos + 2 <= len;) {
    if (ghost[pos] == 0xff && ghost[pos + 1] == 0xff) {
      pos += 2;
      rel = blob != NULL ? (long long)((blob + at) - ghost) : 0;
      n = DemoVarsConvert(DEMO_VARS_A, DEMO_VA_A, ghost + pos, blob, &at);
      n += DemoVarsConvert(DEMO_VARS_B, DEMO_VA_B, ghost + pos + n, blob, &at);
      n += DemoVarsConvert(DEMO_VARS_C, DEMO_VA_C, ghost + pos + n, blob, &at);
      if (blob != NULL) {
        memcpy(ghost + pos, &rel, sizeof rel);
      }
      pos += (n + 1) & ~1;
    } else {
      pos += 2;
    }
  }
  return at;
}

/* WHAT IT DOES: The intro demo (mode 4, demo 0; Europe and Japan) resyncs itself from
 * its recording: count the frame, and where the recording being played
 * for the first car has an 0xFF 0xFF marker at its read position, skip it
 * and copy three variable lists back out of the recording (the read
 * position steps over them, rounded up to even), then put the first car on
 * its trackside camera. */
/* @implements eur:0x8022C340 tgr BrDemoVarsLoad */
/* @implements jpn:0x8022BAF8 tgr BrDemoVarsLoad */
void BrDemoVarsLoad(void)
{
  BrPadRec *p;
  int n;

  DEMO_FRAMES++;
  if (D_8026FF18 == 4 && D_8026FF1C == 0) {
    p = D_8031B760[0].pad;
    if (p->ghostPos < p->ghostLen && p->ghost[p->ghostPos] == 0xff
        && p->ghost[p->ghostPos + 1] == 0xff) {
      p->ghostPos += 2;
      {
        long long rel;
        const unsigned char *run;

        memcpy(&rel, p->ghost + p->ghostPos, sizeof rel);     /* (the builder's: where its run is) */
        run = p->ghost + rel;
        DemoVarsLoad(DEMO_VARS_A, &run);
        DemoVarsLoad(DEMO_VARS_B, &run);
        DemoVarsLoad(DEMO_VARS_C, &run);
      }
      n = DemoVarsBytes(DEMO_VARS_A) + DemoVarsBytes(DEMO_VARS_B) + DemoVarsBytes(DEMO_VARS_C);
      p = D_8031B760[0].pad;
      p->ghostPos += (n + 1) & ~1;
      D_8031B760[0].xf48 = 1;
      BrCamTracksidePick(&D_8031B760[0]);
      BrCamTracksideAim(&D_8031B760[0], &D_8031B760[0].cams[3]);
    }
  }
}
#endif

/* WHAT IT DOES: When a player starts the last lap (or the race is one lap)
 * in a mode that keeps laps, and nothing is being recorded for them yet:
 * give every car's pad record a 0x3840-byte recording slot for that player
 * in the player's last-lap save, and save the game variables into the same
 * save so the lap can be replayed from its start. */
/* @implements 0x8022AF90 tgr BrLastLapSave */
void BrLastLapSave(BrCar *car)
{
  int i;

  if (D_80270788 == 0 && D_8026FF18 != 2 && D_8026FF18 != 4 && car->slot < D_8026FF08
      && (D_8028B304 == car->laps + 1 || D_8028B304 < 2)
      && car->pad->rec[car->slot] == 0) {
    tgr_print("SAVING LAST LAP INFO\n");
    for (i = 0; i < D_8026FF08; i++) {
      D_8031B760[i].pad->recLen[car->slot] = 0;
      D_8031B760[i].pad->recMax[car->slot] = sizeof s_lap[0].rec[0];
      D_8031B760[i].pad->rec[car->slot] = s_lap[car->slot].rec[i];
    }
    BrVarSaveAll(car->slot);
  }
}
