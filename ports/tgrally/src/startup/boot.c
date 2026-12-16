/* boot.c -- power-on threads, fatal errors, and model and track loading
 *
 * One object of the ROM, 0x8021D070-0x8021E61F: display-list and model
 * rebasing, a car's paint and colour, loading and installing car models,
 * model animation playback, loading the track, waiting for retrace, the
 * fatal-error halt, and the fault, idle and boot threads.
 *
 * Why one file: IDO pads an infinite loop's dead epilogue to 32 bytes from
 * the start of the object's .text, so the fault and idle threads only match
 * where they sit in the original object (it starts at 16 mod 32).  Gathered
 * here in ROM order from romread.c, entcolour.c, carselect.c, anim.c,
 * trackload.c, trackselect.c and the old boot.c; BrFaultThread then
 * matches.  Where those files declared one symbol with different types the
 * types are unified (BrFatal takes a message).
 */
#include "tgr/common.h"

/* -- declarations -- */
#include "tgr/gbi.h"
#include "tgr/load.h"
#include "tgr/model.h"
#include "tgr/track.h"
extern int D_8031B328;
extern int D_8031B330;
void BrModelRebase(BrModel *m);
int BrInflate(unsigned char *dst, int *dstLen, unsigned char *src, unsigned int srcLen);
extern unsigned char D_802F7F00[];
extern void *D_80368AC0;
extern void *D_80368AC4;
extern char D_80324550[];
extern char D_8033CBF0[];
void BrDlRebaseWord(be32_t *slot, unsigned int lo, unsigned int hi, unsigned int base);
void BrDlRebase(GfxData *dl, unsigned int lo, unsigned int hi, unsigned int base);

#include "tgr/car.h"

void BrCarPhysInit(BrCar *car);
void BrCarModelInstall(int slot, int car, void *src);
void BrFatal(char *msg);
void BrEntRebaseModel(BrCarModel *m);
void BrEntSetRecord(void *, int);
void BrEntRefreshColour(void *);
typedef struct { char raw[0xdf88]; } BrCarModelBuf;
extern BrCarModelBuf D_803C8000[];
extern int D_8031B238[];
extern unsigned char D_8028B904[][3];
void BrCarResetFrames(BrCar *car);
extern char D_803D5F88[];

int BrCarModelPresent(int param_1);
extern int D_80272070;
#define D_8031C5BC TGR_PTR(char *, *TGR_PTR(TgrAddr *, TGR_VA(8031C5BC)))   /* car 0\'s season (a member of D_8031B760) */
extern Gfx *D_8028A858;

void BrAnimSetFlags(BrAnimSet *set, int on, int off);
extern float D_8028AAD8;                /* seconds this frame */

#include "tgr/menu.h"

extern char D_80373EB0[];
extern char D_803736B0[];
extern char D_803746D0[];
extern char D_80373ED0[];
extern int D_8028A87C;
extern int D_8028A880;
extern int D_8028AA7C;
extern int D_8028AA88;
void BrMat4RotateDir(float *out, float *v, float (*m)[4]);
float BrVec3Length(float *v);
void BrScenePassRun(void);

int BrTrackIsPresent(int n);
extern int D_8026FF18;
extern int D_8028AE04;
extern int D_8028B940;
extern int D_80315EE0;

void BrHaltLoop(int arg0);
extern char *D_8028A88C;                 /* the fatal error's message */
void BrMainThread(void *arg);
extern int D_8028AAB0;
extern int D_8028AAB4;
extern TgrVideoMode D_802A5D70;          /* MPAL video mode */
extern TgrVideoMode D_802A54B0;          /* NTSC video mode */
#if TGR_REGION_EUR
#define VI_FLD(k, r) (9 + (k) * 5 + (r))   /* OSViMode: type word, comRegs[9], fldRegs[2] {origin, yScale, vStart, vBurst, vIntr} */
extern TgrVideoMode osViModePalHaf1;
extern TgrVideoMode osViModePalLan1;
extern TgrVideoMode eur_D_8028CD74;         /* the game's 640-wide PAL mode */
extern TgrVideoMode eur_D_8028CDC4;         /* and its 320-wide one */
extern int eur_D_8028CE14;
#define BR_VI_UP eur_D_8028CE14         /* set once the video is up */
#elif TGR_REGION_JPN
extern int jpn_D_8028C844;
#define BR_VI_UP jpn_D_8028C844
#endif
/* -- end declarations -- */

/* WHAT IT DOES: Correct one address inside data just loaded from ROM: if it
 * points into the old block [lo, hi) it is moved to the same offset from
 * the new base, otherwise it is left alone. */
/* @implements 0x8021D070 tgr BrDlRebaseWord */
void BrDlRebaseWord(be32_t *slot, unsigned int lo, unsigned int hi, unsigned int base)
{
  unsigned int v;

  v = BE32(*slot);
  if ((lo <= v) && (v < hi)) {
    SET32(*slot, (v - lo) + base);
  }
}


/* WHAT IT DOES: Walk a display list loaded from ROM and correct every
 * address in it that pointed into the old block (vertex and texture-image
 * commands) so it points at the new copy; stops at the end of the list. */
/* @implements 0x8021D098 tgr BrDlRebase */
void BrDlRebase(GfxData *dl, unsigned int lo, unsigned int hi, unsigned int base)
{
  if (dl == 0) {
    return;
  }
  for (;;) {
    switch ((unsigned char)(BE32(dl->words.w0) >> 24)) {
    case 0x04:
    case 0xfd:
      BrDlRebaseWord(&dl->words.w1, lo, hi, base);
      break;
    case 0xb8:
      return;
    }
    dl++;
  }
}

/* WHAT IT DOES: Paint a car model in a colour (5 bits a channel): each of
 * the six paint slots names two parts, and every one of those parts with a
 * paletted texture gets its first two palette entries rewritten, entry 0
 * to the colour and entry 1 to its half-bright shade.  Both keep the alpha
 * bit of a palette entry picked by the slot (entry 2k for the slot's first
 * part, 2k + 1 for its second), as the ROM does. */
/* @implements 0x8021D140 tgr BrEntPaintTexture */
void BrEntPaintTexture(BrCarModel *m, unsigned int r, unsigned int g, int b)
{
  int i;
  BrCarModelPart *parts;
  BrCarModelPart *p;
  BrCarModelPart *p2;
  unsigned char *pal;

  for (i = 0; i < 12; i += 2) {
    parts = BR_CARPARTS(m);
    p = &parts[m->decalPart[i]];
    pal = BEPTR(unsigned char *, p->b);
    if (pal != 0 && (p->fmt & 0xf) == 1) {
      tgr_wr16(pal + 0, (tgr_rd16(pal + 2 * i) & 1) | (r << 11) | (g << 6) | (b << 1));
      tgr_wr16(pal + 2, (tgr_rd16(pal + 2 * i) & 1) | ((r & 0x1e) << 10) | ((g & 0x1e) << 5) | (b & 0x1e));
    }
    p2 = &BR_CARPARTS(m)[m->decalPart[i + 1]];
    pal = BEPTR(unsigned char *, p2->b);
    if (pal != 0 && (p2->fmt & 0xf) == 1) {
      tgr_wr16(pal + 0, (tgr_rd16(pal + 2 * (i + 1)) & 1) | (r << 11) | (g << 6) | (b << 1));
      tgr_wr16(pal + 2, (tgr_rd16(pal + 2 * (i + 1)) & 1) | ((r & 0x1e) << 10) | ((g & 0x1e) << 5) | (b & 0x1e));
    }
  }
}

/* WHAT IT DOES: Take a car's body colour from its model: the first
 * palette entry of the paint part (when that part is paletted), widened
 * from RGBA5551 to 8 bits a channel (each 5-bit value shifted up and its
 * top 3 bits repeated below).  Each channel reads the entry afresh, which
 * puts all three ahead of the stores, as in the ROM. */
/* @implements 0x8021D2A0 tgr BrCarColourFromModel */
void BrCarColourFromModel(BrCar *car, BrCarModel *m)
{
  BrCarModelPart *p = m->decalPart[2] + BR_CARPARTS(m);
  unsigned char *pal = BEPTR(unsigned char *, p->b);
  int r;
  int g;
  int b;

  if (pal != 0 && (p->fmt & 0xf) == 1) {
    r = ((tgr_rd16(pal) >> 8) & 0xf8) | ((tgr_rd16(pal) >> 13) & 7);
    g = ((tgr_rd16(pal) >> 3) & 0xf8) | ((tgr_rd16(pal) >> 8) & 7);
    b = ((tgr_rd16(pal) << 2) & 0xf8) | ((tgr_rd16(pal) >> 3) & 7);
    car->colour[2] = b;
    car->colour[1] = g;
    car->colour[0] = r;
  }
}

/* WHAT IT DOES: Fix up a car model just loaded into its slot: every part's
 * address and display list is moved from the loading area to the slot's own
 * copy.  The rebase helpers are called without prototypes (declared old
 * style), so the two block addresses go in as pointers with no conversion;
 * a conversion each would reserve two spill slots and grow the frame. */
/* @implements 0x8021D32C tgr BrEntRebaseModel */
void BrEntRebaseModel(BrCarModel *m)
{
  int i;
  int j;
  unsigned int lo = tgr_addr32(D_803C8000);
  unsigned int hi = tgr_addr32(D_803D5F88);
  unsigned int base = tgr_addr32(m);
  BrCarModelPart *parts;

  for (i = 0; i < 3; i++) {
    for (j = 0; j < 10; j++) {
      BrDlRebaseWord(&m->dl[i][j], lo, hi, base);
      BrDlRebase(BEPTR(GfxData *, m->dl[i][j]), lo, hi, base);
    }
    for (j = 0; j < 3; j++) {
      if (BE32(m->dl2[i][j]) != 0) {
        BrDlRebaseWord(&m->dl2[i][j], lo, hi, base);
        BrDlRebase(BEPTR(GfxData *, m->dl2[i][j]), lo, hi, base);
      }
    }
  }
  BrDlRebaseWord(&m->parts, lo, hi, base);
  BrDlRebaseWord(&m->x90, lo, hi, base);
  BrDlRebaseWord(&m->x94, lo, hi, base);
  parts = BR_CARPARTS(m);
  for (i = 0; i < BES32(m->nParts); i++) {
    BrDlRebaseWord(&parts[i].a, lo, hi, base);
    BrDlRebaseWord(&parts[i].b, lo, hi, base);
  }
  BrDlRebaseWord(&m->x11c, lo, hi, base);
  for (i = 0; i < 12; i++) {
    BrDlRebaseWord(&BEPTR(be32_t *, m->x11c)[i], lo, hi, base);
  }
  gx_mesh_begin(m, (char *)m + sizeof(BrCarModelBuf));   /* the slot's model, read natively */
  for (i = 0; i < 3; i++) {
    for (j = 0; j < 10; j++) {
      gx_mesh_list(BEPTR(const GfxData *, m->dl[i][j]));
    }
    for (j = 0; j < 3; j++) {
      gx_mesh_list(BEPTR(const GfxData *, m->dl2[i][j]));
    }
  }
  gx_mesh_end();
}


/* WHAT IT DOES: Load car n's model file from ROM into a model buffer,
 * recording its size; a file bigger than a buffer is a fatal error. */
/* @implements 0x8021D534 tgr BrCarModelLoad */
void BrCarModelLoad(void *buf, int car)
{
  char msg[80];

  if ((D_8028AE0C[car].size = BrRomReadSize(D_8028AE0C[car].rom)) > sizeof(BrCarModelBuf)) {
    sprintf(msg, "Car %d too big (%d vs. %d)", car, D_8028AE0C[car].size, sizeof(BrCarModelBuf));
    BrFatal(msg);
  } else {
    tgr_print("Loading car %d (%d / %d)\n", car, D_8028AE0C[car].size, sizeof(BrCarModelBuf));
  }
  BrRomUnpack(buf, D_8028AE0C[car].rom, 0);
}

/* WHAT IT DOES: Put car n's model into a slot's model buffer -- loaded
 * from ROM, or copied from a model already in memory -- rebase its
 * pointers there and record which car the slot holds. */
/* @implements 0x8021D5E4 tgr BrCarModelInstall */
void BrCarModelInstall(int slot, int car, void *src)
{
  if (src == 0) {
    BrCarModelLoad(&D_803C8000[slot], car);
  } else {
    memcpy(&D_803C8000[slot], src, D_8028AE0C[car].size);
  }
  BrEntRebaseModel((BrCarModel *)&D_803C8000[slot]);
  D_8031B238[slot] = car;
}

/* WHAT IT DOES: Tell whether car n has a model record loaded (its entry in
 * the car model table is non-zero). */
/* @implements 0x8021D6B8 tgr BrCarModelPresent */
int BrCarModelPresent(int param_1)
{
  return D_8028AE0C[param_1].present != 0;
}

/* WHAT IT DOES: Set and clear playback-mode bits on every animation in a
 * set (a set with no list is left alone). */
/* @implements 0x8021D6DC tgr BrAnimSetFlags */
void BrAnimSetFlags(BrAnimSet *set, int on, int off)
{
  int i;
  int n;
  BrAnimList *list;
  BrAnim *a;

  off = ~off;
  if (BE32(set->anims) != 0) {
    list = BEPTR(BrAnimList *, set->anims);
    n = BES32(list->n);
    for (i = 0; i < n; i++) {
      a = BEPTR(BrAnim *, list->anim[i]);
      SET16(a->flags, BE16(a->flags) | on);
      SET16(a->flags, BE16(a->flags) & off);
    }
  }
}

/* WHAT IT DOES: Play every animation in the set through once and stop at
 * the end: clears both the repeat and the bounce-back bits. */
/* @implements 0x8021D7E0 tgr BrAnimSetOnce */
void BrAnimSetOnce(BrAnimSet *set)
{
  BrAnimSetFlags(set,0,3);
}

/* WHAT IT DOES: Play every animation in the set on repeat, restarting from
 * the beginning each time round: sets repeat, clears bounce-back. */
/* @implements 0x8021D804 tgr BrAnimSetLoop */
void BrAnimSetLoop(BrAnimSet *set)
{
  BrAnimSetFlags(set,1,2);
}

/* WHAT IT DOES: Play every animation in the set back and forth: sets both
 * the repeat and the bounce-back bits. */
/* @implements 0x8021D828 tgr BrAnimSetPingPong */
void BrAnimSetPingPong(BrAnimSet *set)
{
  BrAnimSetFlags(set,3,0);
}

/* WHAT IT DOES: Advance every animation in the set by the frame time and
 * morph its vertices: find the two keys either side of the time and blend
 * their positions and colours (12-bit fraction).  Before the start the
 * first key is shown; past the end the last key, unless repeating, when the
 * time wraps back (or, bouncing, turns round and runs backwards to the
 * start).  Written in the ROM's block order: the search and blend sit inside
 * the backwards branch; the time doubles as the blend fraction; `* 2` is an
 * integer so IDO keeps the multiply (a float 2.0f becomes x + x).
 * Source facts: the wrap period is written out as a->end - a->start each
 * time it is used (before the bounce test, in the plain arm and in the final
 * t -= ...), as the PC twin's unoptimised code has it; uopt makes it one
 * common subexpression (f16) and step a copy of it (f14) that copy
 * propagation never sees.  The search region has j = a->nKeys; if (j) {}:
 * the empty test emits nothing but keeps j live, which gives a enough
 * interference to be coloured before the outer loop's values (a in t1).
 * The animation list is walked with an explicit byte offset, mentioned
 * first (fl = off, dead) so it is numbered before i and takes t2.  The
 * blend writes the model's native Vtx fields (ob, cn); the colour pointers are
 * computed from the position pointers (nv * 3 shorts on). */
/* @implements 0x8021D84C tgr BrAnimUpdate */
void BrAnimUpdate(BrAnimSet *set)
{
  int i;
  int n;
  BrAnim *a;
  float t;
  float step;
  float lim;
  int k;
  unsigned char *ka;
  unsigned char *kb;
  be16_t *pa;                   /* the keys are cartridge data, big-endian */
  be16_t *pb;
  signed char *ca;
  signed char *cb;
  Vtx *out;
  int j;
  int f;
  int nv;
  int fl;
  int off;
  BrAnimList *list;

  if (BE32(set->anims) != 0) {
    list = BEPTR(BrAnimList *, set->anims);
    n = BES32(list->n);
    for (i = 0, off = 0; i < n; i++, off += 4) {
      a = BEPTR(BrAnim *, *(be32_t *)((char *)list->anim + off));
      if (BE16(a->flags) & 4) {
        SETF(a->time, BEF(a->time) - D_8028AAD8);
        t = BEF(a->time);
        if (BEF(a->start) <= t) {
        } else {
          goto back_to_start;
        }
        if (!(t < BEF(a->end))) {
          continue;
        }
      search:
        j = BES32(a->nKeys);
        if (j) {
        }
        nv = BES32(a->nKeys);
        for (k = BE16(a->key); k < nv; k++) {
          if (t < tgr_rdf(BEPTR(unsigned char *, a->keys[k]))) {
            break;
          }
        }
        kb = BEPTR(unsigned char *, a->keys[k]);
        k--;
        ka = BEPTR(unsigned char *, a->keys[k]);
        t = (t - tgr_rdf(ka)) / (tgr_rdf(kb) - tgr_rdf(ka));
        k = 0;
      blend:
        f = t * 4096.0f;
        nv = BES32(a->n);
        pa = (be16_t *)(ka + 4);
        pb = (be16_t *)(kb + 4);
        ca = (signed char *)(pa + nv * 3);
        cb = (signed char *)(pb + nv * 3);
        out = gx_vtx_native(BEPTR(void *, a->out));   /* the model's native vertices */
        for (k = 0; out != 0 && k < nv; k++) {
          out[k].ob[0] = ((BES16(pb[0]) - BES16(pa[0])) * f >> 12) + BES16(pa[0]);
          out[k].ob[1] = ((BES16(pb[1]) - BES16(pa[1])) * f >> 12) + BES16(pa[1]);
          out[k].ob[2] = ((BES16(pb[2]) - BES16(pa[2])) * f >> 12) + BES16(pa[2]);
          out[k].cn[0] = ((cb[0] - ca[0]) * f >> 12) + ca[0];
          out[k].cn[1] = ((cb[1] - ca[1]) * f >> 12) + ca[1];
          out[k].cn[2] = ((cb[2] - ca[2]) * f >> 12) + ca[2];
          pa += 3;
          pb += 3;
          ca += 3;
          cb += 3;
        }
        continue;
      back_to_start:
        fl = BE16(a->flags);
        if (!(fl & 1)) {
          continue;
        }
        SET16(a->flags, fl & ~4);
        SET16(a->key, 0);
        t = BEF(a->start) * 2 - t;
        SETF(a->time, t);
        goto search;
      } else {
        SETF(a->time, BEF(a->time) + D_8028AAD8);
        t = BEF(a->time);
        if (t < BEF(a->start)) {
          t = 0.0f;
          kb = ka = BEPTR(unsigned char *, a->keys[0]);
          k = 0;
          goto blend;
        }
        if (t < BEF(a->end)) {
          if (BEF(a->start) <= t) {
            goto search;
          }
          continue;
        }
        if (BE16(a->flags) & 1) {
          step = BEF(a->end) - BEF(a->start);
          lim = BEF(a->end) + step;
          if (BE16(a->flags) & 2) {
            step = (BEF(a->end) - BEF(a->start)) * 2;
            lim = BEF(a->end) + step;
            while (lim < t) {
              t -= step;
            }
            step *= 0.5f;
            lim -= step;
            if (lim < t) {
              goto wrap;
            }
            SET16(a->flags, BE16(a->flags) | 4);
            t = BEF(a->end) * 2 - t;
            SETF(a->time, t);
          } else {
            step = BEF(a->end) - BEF(a->start);
            lim = BEF(a->end) + step;
          wrap:
            while (lim < t) {
              t -= step;
            }
            t -= BEF(a->end) - BEF(a->start);
            SETF(a->time, t);
          }
          SET16(a->key, 0);
          goto search;
        } else {
          t = 0.0f;
          kb = ka = BEPTR(unsigned char *, a->keys[BES32(a->nKeys) - 1]);
          k = 0;
          goto blend;
        }
      }
    }
  }
}


/* A model just loaded and rebased: read its parts' display lists and its
 * animations' vertices into native commands and vertices (gx_mesh_*), so the
 * drawer and the animation play on those. */
static void BrModelMeshLoad(BrModel *m)
{
  int i;
  BrAnimList *list;
  BrAnim *a;

  gx_mesh_begin(0, 0);
  for (i = 0; i < BE32(m->nDl); i++) {
    gx_mesh_list(BEPTR(const GfxData *, m->dls[i].dl));
  }
  if (BE32(m->anims) != 0) {
    list = BEPTR(BrAnimList *, m->anims);
    for (i = 0; i < BES32(list->n); i++) {
      a = BEPTR(BrAnim *, list->anim[i]);
      gx_mesh_vertices(BEPTR(void *, a->out), BES32(a->n));
    }
  }
  gx_mesh_end();
}

/* WHAT IT DOES: Turn the offsets stored in a model just loaded from ROM
 * into real addresses: its part table, each part's geometry and each part's
 * display list. */
/* @implements 0x8021DC34 tgr BrModelRebase */
void BrModelRebase(BrModel *m)
{
  int i;
  int j;
  unsigned int base = tgr_addr32(m);
  BrAnimList *list;
  BrAnim *a;

  if (BE32(m->anims) != 0) {
    BrDlRebaseWord(&m->anims, 0, 0x7fffffff, base);
    list = BEPTR(BrAnimList *, m->anims);
    for (i = 0; i < BES32(list->n); i++) {
      BrDlRebaseWord(&list->anim[i], 0, 0x7fffffff, base);
      a = BEPTR(BrAnim *, list->anim[i]);
      BrDlRebaseWord(&a->out, 0, 0x7fffffff, base);
      BrDlRebaseWord(&a->x8, 0, 0x7fffffff, base);
      for (j = 0; j < BES32(a->nKeys); j++) {
        BrDlRebaseWord(&a->keys[j], 0, 0x7fffffff, base);
      }
    }
  }
  for (i = 0; i < BE32(m->nDl); i++) {
    BrDlRebaseWord(&m->dls[i].dl, 0, 0x7fffffff, base);
    if (BE32(m->dls[i].dl) != 0) {
      BrDlRebaseWord(&m->dls[i].dl, 0, 0x7fffffff, base);
      BrDlRebase(BEPTR(GfxData *, m->dls[i].dl), 0, 0x7fffffff, base);
    }
  }
  BrModelMeshLoad(m);
}

/* WHAT IT DOES: Copy an unpacked model straight out of ROM, from start to
 * end, into buf and turn its stored offsets into real addresses. Returns
 * buf. */
/* @implements 0x8021DDFC tgr BrModelReadRaw */
void *BrModelReadRaw(void *buf, int rom, int end)
{
  BrRomRead(buf, rom, end - rom);
  BrModelRebase((BrModel *)buf);
  return buf;
}

/* WHAT IT DOES: Unpack a packed model from ROM into buf and turn its stored
 * offsets into real addresses. Returns buf. */
/* @implements 0x8021DE2C tgr BrModelLoad */
void *BrModelLoad(void *buf, int rom)
{
  BrRomUnpack((unsigned char *)buf, rom, 0);
  BrModelRebase((BrModel *)buf);
  return buf;
}

/* The loaded track is cartridge data, big-endian as unpacked.  Its header,
 * objects, path segments and their points, camera checkpoints and the
 * airplane's path are turned to host order here, once, as the track loads;
 * the rest (vertices, triangles, the grid and trigger tables, display lists
 * and textures) stays as loaded and is read through the be*_t accessors.  A
 * word or halfword is swapped at most once (a path's point after its last may
 * be read, so a neighbour's field can be reached twice). */
#define TRK_SIZE 0x171400
_Static_assert(sizeof(BrTrackHdr) == 0x230, "the track header");
_Static_assert(sizeof(BrTrackObj) == 0x54, "a track object");
_Static_assert(sizeof(BrPathPt) == 0x28, "a path point");
_Static_assert(sizeof(BrSpecial) == 12, "a special");
static unsigned char s_trkDone[TRK_SIZE / 2 / 8];

static int trk_half_at(const void *p)
{
  long o = (const unsigned char *)p - (const unsigned char *)&D_80025C00;
  return o < 0 || o + 2 > TRK_SIZE ? -1 : (int)(o / 2);
}

static void trk_w(void *p)
{
  int h = trk_half_at(p);
  unsigned int v;

  if (h < 0 || trk_half_at((unsigned char *)p + 2) < 0) {
    return;
  }
  if ((s_trkDone[h >> 3] >> (h & 7) & 1) && (s_trkDone[(h + 1) >> 3] >> ((h + 1) & 7) & 1)) {
    return;
  }
  s_trkDone[h >> 3] |= 1 << (h & 7);
  s_trkDone[(h + 1) >> 3] |= 1 << ((h + 1) & 7);
  v = tgr_rd32(p);
  memcpy(p, &v, 4);
}

static void trk_h(void *p)
{
  int h = trk_half_at(p);
  unsigned short v;

  if (h < 0 || (s_trkDone[h >> 3] >> (h & 7) & 1)) {
    return;
  }
  s_trkDone[h >> 3] |= 1 << (h & 7);
  v = tgr_rd16(p);
  memcpy(p, &v, 2);
}

/* a path segment: the links, the counts, the points */
static void trk_seg(BrPathSeg *seg)
{
  int h = seg ? trk_half_at(&seg->count) : -1;
  int j, k, n;

  if (h < 0 || (s_trkDone[h >> 3] >> (h & 7) & 1)) {
    return;
  }
  trk_w(&seg->next);
  trk_w(&seg->alt);
  trk_h(&seg->count);
  trk_h(&seg->flags);
  n = seg->count;
  for (j = 0; j < n; j++) {
    for (k = 0; k < 10; k++) {
      trk_w((float *)&seg->pt[j] + k);
    }
  }
  trk_w(&seg->pt[n].dist);   /* read by the location search past the last point */
}

void BrTrackHostOrder(void)
{
  unsigned char *hdr = (unsigned char *)&D_80025C00;
  BrTrackObj *objs;
  TgrAddr *segs;
  unsigned char *p;
  int i, k, n, planeN = 0;

  memset(s_trkDone, 0, sizeof(s_trkDone));
  for (i = 0; i < 0x230; i += 4) {
    if (i == 0x80 || (i >= 0x164 && i < 0x224 && (i - 0x164) % 12 == 8)) {
      continue;   /* the fog colour bytes; a special's kind byte */
    }
    trk_w(hdr + i);
  }
  n = D_80025C00.nObjs > 0x800 ? 0x800 : (int)D_80025C00.nObjs;
  objs = BR_TRACKOBJS();
  for (i = 0; i < n; i++) {
    p = (unsigned char *)&objs[i];
    for (k = 0; k < 0x48; k += 4) {
      trk_w(p + k);
    }
    for (k = 0x48; k < 0x54; k += 2) {
      trk_h(p + k);
    }
  }
  segs = TGR_PTR(TgrAddr *, D_80025C00.segs);
  n = D_80025C00.nSegs > 0x1000 ? 0x1000 : (int)D_80025C00.nSegs;
  for (i = 0; segs != 0 && i < n; i++) {
    trk_w(&segs[i]);
  }
  for (i = 0; segs != 0 && i < n; i++) {
    trk_seg(TGR_PTR(BrPathSeg *, segs[i]));
  }
  trk_seg(TGR_PTR(BrPathSeg *, D_80025C00.path));
  p = TGR_PTR(unsigned char *, D_80025C00.cams);
  n = D_80025C00.nCams > 0x1000 ? 0x1000 : (int)D_80025C00.nCams;
  for (i = 0; p != 0 && i < n * 3; i++) {
    trk_w(p + 4 * i);
  }
  n = D_80025C00.nSpecials > 16 ? 16 : (int)D_80025C00.nSpecials;
  for (i = 0; i < n; i++) {
    if (D_80025C00.specials[i].kind == 4) {
      planeN = (int)D_80025C00.specials[i].arg.n;
    }
  }
  for (i = 0; i < n; i++) {
    if (D_80025C00.specials[i].kind == 4 || D_80025C00.specials[i].kind == 5) {
      p = TGR_PTR(unsigned char *, D_80025C00.specials[i].obj);   /* the airplane's path: BrVec3[count] */
      for (k = 0; p != 0 && k < planeN * 3; k++) {
        trk_w(p + 4 * k);
      }
    }
  }
}

/* WHAT IT DOES: Load a track: read its packed size (fatal if over 0x171400),
 * unpack it to 0x80025C00, load the two 0x20-byte headed blocks after it,
 * note its ROM offset and texture base, reset the texture state, then give
 * every object its scale (1 / the length of its rotated x axis), flagging
 * the ones whose matrix is unscaled; fatal on too many objects or the wrong
 * header size.  Runs the scene setup pass. */
/* @implements 0x8021DE5C tgr BrTrackLoad */
void BrTrackLoad(int track)
{
  char buf[80];
  float v[3];
  int n;
  float len;
  char buf2[84];
  char buf3[80];
  float m[4][4];
  BrTrackObj *objs;

  D_80025C00.x00 = BrRomReadSize(D_80270854[track].x14);
  if (D_80025C00.x00 > 0x171400) {
    sprintf(buf, "Track %d too big (%d vs. %d)", track, D_80025C00.x00, 0x171400);
    BrFatal(buf);
  } else {
    tgr_print("Loading track %d (%d / %d)\n", track, D_80025C00.x00, 0x171400);
  }
  BrRomUnpack((unsigned char *)&D_80025C00, D_80270854[track].x14, 0);
  tgr_print("hmm = %04x %04x\n", tgr_rd16(TGR_PTR(void *, TGR_VA(80029560))), tgr_rd16(TGR_PTR(void *, TGR_VA(80029568))));
  BrTrackHostOrder();
  BrRomRead(D_80373EB0, D_80270854[track].x1c, 0x20);
  BrRomUnpack((unsigned char *)D_803736B0, D_80270854[track].x1c + 0x20, 0);
  BrRomRead(D_803746D0, D_80270854[track].x24, 0x20);
  BrRomUnpack((unsigned char *)D_80373ED0, D_80270854[track].x24 + 0x20, 0);
  D_8028A87C = D_80270854[track].x14;
  D_8028A880 = D_80270854[track].x14 + BrRomReadWord(D_80270854[track].x14);
  D_8028AA7C = -1;
  D_8028AA88 = -1;
  n = 0;
  objs = BR_TRACKOBJS();
  for (track = 0; track < (int)D_80025C00.nObjs; track++) {
    v[0] = 1.0f;
    v[1] = 0.0f;
    v[2] = 0.0f;
    br_mat4_from(m, objs[track].m);
    BrMat4RotateDir(v, v, m);
    len = BrVec3Length(v);
    if (len != 0) {
      len = 1.0f / len;
      if (1.0f == m[0][0] * len && 1.0f == m[1][1] * len && 1.0f == m[2][2] * len) {
        n++;
        objs[track].flags = objs[track].flags | 0x2000;
      }
      objs[track].scale = len;
    }
  }
  tgr_print("Scalars: %d/%d\n", n, (int)D_80025C00.nObjs);
  if ((int)D_80025C00.nObjs > 0x800) {
    sprintf(buf2, "ERROR: instances (%d) > MAX_INSTANCES (%d)", (int)D_80025C00.nObjs, 0x800);
    BrFatal(buf2);
  }
  if ((int)D_80025C00.hdrSize != 0x230) {
    sprintf(buf3, "ERROR: Track header size mismatch! (%d!=%d)", (int)D_80025C00.hdrSize, 0x230);
    BrFatal(buf3);
  }
  gx_mesh_begin(&D_80025C00, (char *)&D_80025C00 + 0x171400);   /* the track's models, read natively */
  gx_mesh_list(TGR_PTR(const GfxData *, D_80025C00.x50));
  for (track = 0; track < (int)D_80025C00.nObjs; track++) {
    gx_mesh_list(TGR_PTR(const GfxData *, objs[track].dl));
  }
  gx_mesh_end();
  BrScenePassRun();
}


/* WHAT IT DOES: Tell whether track number n exists in this build's track
 * table (below the track count and with a record present). */
/* @implements 0x8021E180 tgr BrTrackIsPresent */
int BrTrackIsPresent(int n)
{
  return n < D_8028AE04 && D_80270854[n].present != 0;
}

/* WHAT IT DOES: Wait for the next vertical retrace. */
/* @implements 0x8021E1C0 tgr BrWaitRetrace */
void BrWaitRetrace(void)
{
  tgr_retrace_wait();
}

/* WHAT IT DOES: The end of the line after a fatal error: takes the error
 * code and returns straight away in the retail build (its body was compiled
 * out). */
/* @implements 0x8021E1EC tgr BrHaltLoop */
void BrHaltLoop(int arg0)
{
}

/* WHAT IT DOES: Stop the game with an error message: store the message for
 * the error screen and hand over to the halt loop. Used for out-of-memory
 * and overflow checks. */
/* @implements 0x8021E1F4 tgr BrFatal */
void BrFatal(char *msg)
{
  D_8028A88C = msg;
  BrHaltLoop(0);
}

/* WHAT IT DOES: The game's entry point after the boot stub clears memory:
 * set the screen size, start the video (MPAL or NTSC, 320x240) and run the
 * main game thread's work for good.
 * Europe first sets the TV type to PAL, whatever the console says, and also
 * makes the game's two PAL video modes (640 and 320 wide, the picture's
 * vertical window and scale set for 240 lines), starting in the 320-wide PAL
 * mode unless the console is MPAL, and clears the frame buffers (the words
 * from 0x800D4000 to the code). */
/* @implements 0x8021E5C4 tgr BrBoot */
void BrBoot(void)
{
#if TGR_REGION_EUR
  tgr_tv_type = 0;                 /* OS_TV_PAL */
#endif
  D_8028AAB0 = 320;
  D_8028AAB4 = 240;
#if TGR_REGION_EUR
  /* the game's own PAL modes: libultra's, with the picture's vertical
   * window and scale set for 240 lines (fld[k].vStart, .yScale) */
  memcpy(&eur_D_8028CD74, &osViModePalHaf1, sizeof(TgrVideoMode));
  memcpy(&eur_D_8028CDC4, &osViModePalLan1, sizeof(TgrVideoMode));
  eur_D_8028CD74.regs[VI_FLD(0, 2)] = (osViModePalHaf1.regs[VI_FLD(0, 2)] & 0xFC00FC00) | 0x390000 | 0x25B;
  eur_D_8028CD74.regs[VI_FLD(1, 2)] = (osViModePalHaf1.regs[VI_FLD(1, 2)] & 0xFC00FC00) | 0x3B0000 | 0x25D;
  eur_D_8028CD74.regs[VI_FLD(0, 1)] = 0x6F0;
  eur_D_8028CD74.regs[VI_FLD(1, 1)] = 0x6F0;
  eur_D_8028CDC4.regs[VI_FLD(0, 2)] = (osViModePalLan1.regs[VI_FLD(0, 2)] & 0xFC00FC00) | 0x390000 | 0x25B;
  eur_D_8028CDC4.regs[VI_FLD(1, 2)] = (osViModePalLan1.regs[VI_FLD(1, 2)] & 0xFC00FC00) | 0x3B0000 | 0x25D;
  eur_D_8028CDC4.regs[VI_FLD(0, 1)] = 0x378;
  eur_D_8028CDC4.regs[VI_FLD(1, 1)] = 0x378;
#endif
  if (tgr_tv_type == 2) {
    tgr_video_mode(&D_802A5D70);
  } else {
#if TGR_REGION_EUR
    tgr_video_mode(&osViModePalLan1);
#else
    tgr_video_mode(&D_802A54B0);
#endif
  }
#if TGR_REGION_EUR || TGR_REGION_JPN
  BR_VI_UP = 1;                         /* blanked; the frame buffers it clears start clear here */
#endif
  BrMainThread(0);
}
