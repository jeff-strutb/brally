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
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "tgr/common.h"
#include "../../platform/os/pack.h"

/* -- declarations -- */
#include "tgr/gbi.h"
#include "tgr/load.h"
#include "tgr/model.h"
#include "tgr/track.h"
extern int D_8031B328;
extern int D_8031B330;
int BrInflate(unsigned char *dst, int *dstLen, unsigned char *src, unsigned int srcLen);
extern unsigned char D_802F7F00[];
extern void *D_80368AC0;
extern void *D_80368AC4;
extern char D_80324550[];
extern char D_8033CBF0[];

#include "tgr/car.h"

void BrCarPhysInit(BrCar *car);
void BrCarModelInstall(int slot, int car);
void BrFatal(char *msg);
extern int D_8028AE08;                   /* cars */
void BrEntSetRecord(void *, int);
void BrEntRefreshColour(void *);
extern int D_8031B238[];
extern unsigned char D_8028B904[][3];
void BrCarResetFrames(BrCar *car);

int BrCarModelPresent(int param_1);
extern int D_80272070;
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

BrCarModelSlot BrCarModels[4];          /* each car slot's model: the header of the pack's model for the car it holds */

/* a part's 16-colour palette's first two entries, painted: entry 0 the colour, entry 1
 * its half-bright shade, each keeping the alpha of palette entry k */
static void BrPartPaint(BrCarModelPart *p, int k, unsigned int r, unsigned int g, int b)
{
  TgrPalette *pal = BR_PART_PAL(p);
  int a;

  if (pal != 0 && BR_PART_TYPE(p) == 1) {
    tgr_palette_get5(pal, k, 0, 0, 0, &a);
    tgr_palette_set5(pal, 0, r, g, b, a);
    tgr_palette_set5(pal, 1, (r & 0x1e) >> 1, (g & 0x1e) >> 1, (b & 0x1e) >> 1, a);
  }
}

/* WHAT IT DOES: Paint a car model in a colour (5 bits a channel): each of
 * the six paint slots names two parts, and every one of those parts with a
 * paletted texture gets its first two palette entries rewritten, entry 0
 * to the colour and entry 1 to its half-bright shade.  Both keep the alpha
 * bit of a palette entry picked by the slot (entry 2k for the slot's first
 * part, 2k + 1 for its second), as the ROM does.  (A palette is the part's
 * native one: tgr_image.h.) */
/* @implements 0x8021D140 tgr BrEntPaintTexture */
void BrEntPaintTexture(BrCarModel *m, unsigned int r, unsigned int g, int b)
{
  int i;

  for (i = 0; i < 12; i += 2) {
    BrPartPaint(&m->parts[m->decalPart[i]], i, r, g, b);
    BrPartPaint(&m->parts[m->decalPart[i + 1]], i + 1, r, g, b);
  }
}

/* WHAT IT DOES: Take a car's body colour from its model: the first
 * palette entry of the paint part (when that part is paletted), widened
 * from 5 bits a channel to 8 (each 5-bit value shifted up and its
 * top 3 bits repeated below).  Each channel reads the entry afresh, which
 * puts all three ahead of the stores, as in the ROM. */
/* @implements 0x8021D2A0 tgr BrCarColourFromModel */
void BrCarColourFromModel(BrCar *car, BrCarModel *m)
{
  BrCarModelPart *p = &m->parts[m->decalPart[2]];
  TgrPalette *pal = BR_PART_PAL(p);
  int r;
  int g;
  int b;

  if (pal != 0 && BR_PART_TYPE(p) == 1) {
    tgr_palette_get5(pal, 0, &r, &g, &b, 0);
    r = (r << 3) | (r >> 2);
    g = (g << 3) | (g >> 2);
    b = (b << 3) | (b >> 2);
    car->colour[2] = b;
    car->colour[1] = g;
    car->colour[0] = r;
  }
}

/* The model file is built for this address (slot 0 of the original's model
 * buffers): every address in it is an offset from there. */
#define BR_CARMODEL_BASE 0x803C8000u

static float BrCarFileFloat(const unsigned char *p)
{
  union { unsigned int u; float f; } v;

  v.u = tgr_rd32(p);
  return v.f;
}

/* an address in the file, as a pointer into it (NULL for none) */
static unsigned char *BrCarFilePtr(unsigned char *raw, unsigned int size, unsigned int a)
{
  if (a < BR_CARMODEL_BASE || a >= BR_CARMODEL_BASE + size) {
    return NULL;
  }
  return raw + (a - BR_CARMODEL_BASE);
}

/* WHAT IT DOES: (The builder's, tgr --convert.)  Build car n's native model
 * from its file, in the pack: the file is unpacked there (its textures,
 * palettes and masks stay in it, as the drawer reads them), and the header
 * with the part records, the display-list pointers, the camera and wheel
 * offsets, the decal slots and their masks are read once from the
 * cartridge's byte order and addresses into host-order fields and real
 * pointers.  Each display list is read into native commands and vertices
 * (gx_mesh_*), its addresses being offsets from the file's load address, and
 * the header points at the commands. */
static BrCarModel *BrCarModelConvert(int car)
{
  BrCarModel *m;
  BrCarModelPart *parts;
  const GfxData *dl[3][10];
  const GfxData *dl2[3][3];
  unsigned char *raw;
  unsigned char *rec;
  unsigned char *tab;
  unsigned int size;
  char msg[80];
  int nParts;
  int i;
  int j;

  size = (unsigned int)BrRomReadSize(D_8028AE0C[car].rom);
  if (size > BR_CARMODEL_FILE) {
    sprintf(msg, "Car %d too big (%d vs. %d)", car, (int)size, BR_CARMODEL_FILE);
    BrFatal(msg);
    return NULL;
  }
  raw = (unsigned char *)tgr_pack_alloc(size + 0x100);      /* (a texture's last row may be read past the file) */
  BrRomUnpack(raw, D_8028AE0C[car].rom, 0);
  m = (BrCarModel *)tgr_pack_alloc(sizeof *m);
  nParts = (int)tgr_rd32(raw + 0x10);
  if (nParts < 0 || nParts > BR_CARPART_MAX) {
    BrFatal("Car model has too many parts");
    nParts = 0;
  }
  parts = (BrCarModelPart *)tgr_pack_alloc((nParts ? nParts : 1) * sizeof *parts);
  m->polys = (int)tgr_rd32(raw);
  m->nParts = nParts;
  m->parts = parts;
  for (i = 0; i < 12; i++) {
    m->decalPart[i] = raw[0x110 + i];
  }
  rec = BrCarFilePtr(raw, size, tgr_rd32(raw + 0x14));
  for (i = 0; i < nParts; i++, rec += 0x24) {
    BrCarModelPart *p = &parts[i];

    p->w = tgr_rd16(rec + 0x0c);
    p->h = tgr_rd16(rec + 0x0e);
    p->ult = (short)tgr_rd16(rec + 0x10);
    p->uls = (short)tgr_rd16(rec + 0x12);
    p->lrt = (short)tgr_rd16(rec + 0x14);
    p->lrs = (short)tgr_rd16(rec + 0x16);
    p->bits = tgr_rd32(rec + 0x20);
  }
  for (i = 0; i < 3; i++) {
    for (j = 0; j < 10; j++) {
      dl[i][j] = (const GfxData *)BrCarFilePtr(raw, size, tgr_rd32(raw + 0x18 + 4 * (10 * i + j)));
    }
    for (j = 0; j < 3; j++) {
      dl2[i][j] = (const GfxData *)BrCarFilePtr(raw, size, tgr_rd32(raw + 0xbc + 4 * (3 * i + j)));
    }
  }
  m->x90 = BrCarFilePtr(raw, size, tgr_rd32(raw + 0x90));
  m->x94 = BrCarFilePtr(raw, size, tgr_rd32(raw + 0x94));
  for (i = 0; i < 3; i++) {
    m->cam[i] = BrCarFileFloat(raw + 0xb0 + 4 * i);
  }
  for (i = 0; i < 4; i++) {
    for (j = 0; j < 3; j++) {
      m->mount[i][j] = BrCarFileFloat(raw + 0xe0 + 12 * i + 4 * j);
    }
  }
  tab = BrCarFilePtr(raw, size, tgr_rd32(raw + 0x11c));
  for (i = 0; i < 12; i++) {
    m->mask[i] = tab != NULL ? BrCarFilePtr(raw, size, tgr_rd32(tab + 4 * i)) : NULL;
  }
  gx_mesh_base(BR_CARMODEL_BASE, raw, size);   /* the file's addresses are offsets from its load address */
  gx_mesh_begin(NULL, NULL);
  for (i = 0; i < 3; i++) {
    for (j = 0; j < 10; j++) {
      gx_mesh_list(dl[i][j]);
    }
    for (j = 0; j < 3; j++) {
      gx_mesh_list(dl2[i][j]);
    }
  }
  gx_mesh_end();
  gx_mesh_base(BR_CARMODEL_BASE, NULL, 0);     /* (they mean nothing once it is read) */
  /* each part's image and palette, made in the car's own file (so a slot's copy of it has its own), now
   * that the lists are read: what they bound for the same texels is shared */
  rec = BrCarFilePtr(raw, size, tgr_rd32(raw + 0x14));
  for (i = 0; i < nParts; i++, rec += 0x24) {
    parts[i].img = BrCarPartImage(&parts[i], BrCarFilePtr(raw, size, tgr_rd32(rec + 0x00)),
                                  BrCarFilePtr(raw, size, tgr_rd32(rec + 0x04)),
                                  i == m->decal[0] || i == m->decal[1]);
  }
  for (i = 0; i < 3; i++) {
    for (j = 0; j < 10; j++) {
      m->dl[i][j] = gx_data_list(dl[i][j]);
    }
    for (j = 0; j < 3; j++) {
      m->dl2[i][j] = gx_data_list(dl2[i][j]);
    }
  }
  return m;
}

/* WHAT IT DOES: (The builder's.)  Convert every car model the cartridge has:
 * car n's is the pack's file TGR_PK_CAR, n. */
void tgr_conv_cars(void)
{
  int n;

  for (n = 0; n < D_8028AE08; n++) {
    BrCarModel *m;

    if (D_8028AE0C[n].rom == 0 || D_8028AE0C[n].present == 0) {
      continue;
    }
    tgr_pack_begin(TGR_PK(TGR_PK_CAR, n));
    m = BrCarModelConvert(n);
    tgr_pack_end(m);
  }
}

/* each slot's private copy of its car's model (grown by the pack as needed) */
static void *s_slotMem[4];

/* WHAT IT DOES: Put car n's model into a slot -- a private copy of the model
 * the builder converted, so that the slot's paint, palette writes, race-kind
 * patch and dents are its own -- and record which car the slot holds.  The
 * slot takes the copy's header; what it points to is the copy's. */
/* @implements 0x8021D5E4 tgr BrCarModelInstall */
void BrCarModelInstall(int slot, int car)
{
  BrCarModel *m = (BrCarModel *)tgr_pack_clone(TGR_PK(TGR_PK_CAR, car), &s_slotMem[slot]);

  if (m == NULL) {
    BrFatal("Car model missing from the pack");
    return;
  }
  BrCarModels[slot].hdr = *m;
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
 * set (a set with no animations is left alone). */
/* @implements 0x8021D6DC tgr BrAnimSetFlags */
void BrAnimSetFlags(BrAnimSet *set, int on, int off)
{
  int i;

  for (i = 0; i < set->nAnims; i++) {
    set->anims[i].flags = (set->anims[i].flags | on) & ~off;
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

/* a key's time */
static float key_time(const unsigned char *k)
{
  float t;

  memcpy(&t, k, sizeof t);
  return t;
}

/* WHAT IT DOES: Advance every animation in the set by the frame time and
 * morph its vertices: find the two keys either side of the time and blend
 * their positions and colours (12-bit fraction).  Before the start the
 * first key is shown; past the end the last key, unless repeating, when the
 * time wraps back (or, bouncing, turns round and runs backwards to the
 * start).  Written in the ROM's block order: the search and blend sit inside
 * the backwards branch, and the time doubles as the blend fraction.  The
 * blend writes the model's native Vtx fields (ob, cn); a key's colours
 * follow its positions (nv * 3 shorts on). */
/* @implements 0x8021D84C tgr BrAnimUpdate */
void BrAnimUpdate(BrAnimSet *set)
{
  int i;
  BrAnim *a;
  float t;
  float step;
  float lim;
  int k;
  unsigned char *ka;
  unsigned char *kb;
  const short *pa;
  const short *pb;
  const signed char *ca;
  const signed char *cb;
  Vtx *out;
  int f;
  int nv;
  int fl;

  for (i = 0; i < set->nAnims; i++) {
    a = &set->anims[i];
    if (a->flags & 4) {
      a->time -= D_8028AAD8;
      t = a->time;
      if (!(a->start <= t)) {
        goto back_to_start;
      }
      if (!(t < a->end)) {
        continue;
      }
    search:
      nv = a->nKeys;
      for (k = a->key; k < nv; k++) {
        if (t < key_time(a->keys[k])) {
          break;
        }
      }
      kb = a->keys[k];
      k--;
      ka = a->keys[k];
      t = (t - key_time(ka)) / (key_time(kb) - key_time(ka));
    blend:
      f = t * 4096.0f;
      nv = a->n;
      pa = (const short *)(ka + 4);
      pb = (const short *)(kb + 4);
      ca = (const signed char *)(pa + nv * 3);
      cb = (const signed char *)(pb + nv * 3);
      out = a->out;
      for (k = 0; out != 0 && k < nv; k++) {
        out[k].ob[0] = ((pb[0] - pa[0]) * f >> 12) + pa[0];
        out[k].ob[1] = ((pb[1] - pa[1]) * f >> 12) + pa[1];
        out[k].ob[2] = ((pb[2] - pa[2]) * f >> 12) + pa[2];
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
      fl = a->flags;
      if (!(fl & 1)) {
        continue;
      }
      a->flags = fl & ~4;
      a->key = 0;
      t = a->start * 2 - t;
      a->time = t;
      goto search;
    } else {
      a->time += D_8028AAD8;
      t = a->time;
      if (t < a->start) {
        t = 0.0f;
        kb = ka = a->keys[0];
        goto blend;
      }
      if (t < a->end) {
        if (a->start <= t) {
          goto search;
        }
        continue;
      }
      if (a->flags & 1) {
        if (a->flags & 2) {
          step = (a->end - a->start) * 2;
          lim = a->end + step;
          while (lim < t) {
            t -= step;
          }
          step *= 0.5f;
          lim -= step;
          if (lim < t) {
            goto wrap;
          }
          a->flags |= 4;
          t = a->end * 2 - t;
          a->time = t;
        } else {
          step = a->end - a->start;
          lim = a->end + step;
        wrap:
          while (lim < t) {
            t -= step;
          }
          t -= a->end - a->start;
          a->time = t;
        }
        a->key = 0;
        goto search;
      } else {
        t = 0.0f;
        kb = ka = a->keys[a->nKeys - 1];
        goto blend;
      }
    }
  }
}

/* a place in the file, from an offset the file stores (0: none) */
static unsigned char *model_at(unsigned char *raw, unsigned int size, unsigned int off)
{
  if (off == 0 || off >= size) {
    return NULL;
  }
  return raw + off;
}

/* WHAT IT DOES: (The builder's, tgr --convert.)  Build the model a file just
 * read into raw (pack memory) holds: its parts' display lists read into
 * native commands (the file's addresses are offsets from its start) and its
 * animations, their keys put in host order where they lie and their vertices
 * the native ones the lists draw.  The model and everything it points to are
 * the pack's. */
/* @implements 0x8021DC34 tgr BrModelRebase */
BrModel *BrModelRebase(unsigned char *raw, unsigned int size)
{
  BrModel *m;
  unsigned char *list;
  unsigned char *rec;
  unsigned char *key;
  unsigned char **keys;
  int nDl;
  int nAnims;
  int nKeys;
  int i;
  int j;
  int v;

  nDl = (int)tgr_rd32(raw);
  list = model_at(raw, size, tgr_rd32(raw + 4));
  nAnims = list ? (int)tgr_rd32(list) : 0;
  nKeys = 0;
  for (i = 0; i < nAnims; i++) {
    rec = model_at(raw, size, tgr_rd32(list + 4 + 4 * i));
    nKeys += rec ? (int)tgr_rd32(rec + 0x0C) : 0;
  }
  m = (BrModel *)tgr_pack_alloc(sizeof *m + nDl * sizeof(BrModelDl) + nAnims * sizeof(BrAnim) +
                                nKeys * sizeof(unsigned char *));
  m->raw = raw;
  m->size = size;
  m->nDl = nDl;
  m->dls = (BrModelDl *)(m + 1);
  m->nAnims = nAnims;
  m->anims = (BrAnim *)(m->dls + nDl);
  keys = (unsigned char **)(m->anims + nAnims);

  gx_mesh_base(0, raw, size);             /* the lists' addresses are offsets into the file */
  gx_mesh_begin(NULL, NULL);
  for (i = 0; i < nDl; i++) {
    rec = raw + 8 + 0x14 * i;
    gx_mesh_list((const GfxData *)model_at(raw, size, tgr_rd32(rec)));
  }
  for (i = 0; i < nAnims; i++) {
    rec = model_at(raw, size, tgr_rd32(list + 4 + 4 * i));
    if (rec) {
      gx_mesh_vertices(model_at(raw, size, tgr_rd32(rec + 0x04)), (int)tgr_rd32(rec));
    }
  }
  gx_mesh_end();
  gx_mesh_base(0, NULL, 0);               /* the file's offsets mean nothing once it is read */

  for (i = 0; i < nDl; i++) {
    rec = raw + 8 + 0x14 * i;
    key = model_at(raw, size, tgr_rd32(rec));
    m->dls[i].dl = key ? gx_data_list((const GfxData *)key) : NULL;
    m->dls[i].flags = tgr_rd16(rec + 0x04);
    m->dls[i].pos[0] = tgr_rdf(rec + 0x08);
    m->dls[i].pos[1] = tgr_rdf(rec + 0x0C);
    m->dls[i].pos[2] = tgr_rdf(rec + 0x10);
  }
  for (i = 0; i < nAnims; i++) {
    BrAnim *a = &m->anims[i];

    rec = model_at(raw, size, tgr_rd32(list + 4 + 4 * i));
    if (rec == NULL) {
      continue;
    }
    a->n = (int)tgr_rd32(rec);
    a->out = gx_vtx_native(model_at(raw, size, tgr_rd32(rec + 0x04)));
    a->nKeys = (int)tgr_rd32(rec + 0x0C);
    a->flags = tgr_rd16(rec + 0x10);
    a->key = tgr_rd16(rec + 0x12);
    a->start = tgr_rdf(rec + 0x14);
    a->end = tgr_rdf(rec + 0x18);
    a->time = tgr_rdf(rec + 0x1C);
    a->keys = keys;
    keys += a->nKeys;
    for (j = 0; j < a->nKeys; j++) {
      key = model_at(raw, size, tgr_rd32(rec + 0x20 + 4 * j));
      a->keys[j] = key;
      if (key == NULL) {
        continue;
      }
      /* the key in host order, where it lies: its time, then n xyz shorts
         (its n rgb bytes need nothing) */
      {
        float t = tgr_rdf(key);
        memcpy(key, &t, sizeof t);
      }
      for (v = 0; v < 3 * a->n; v++) {
        short s = (short)tgr_rd16(key + 4 + 2 * v);
        memcpy(key + 4 + 2 * v, &s, sizeof s);
      }
    }
  }
  return m;
}

/* the model file at ROM offset rom, converted into the pack as that file: a
 * packed file (end 0), or the bytes from rom to end as they lie */
static void model_convert(unsigned int rom, int end, unsigned int *done, int *ndone)
{
  unsigned char *raw;
  unsigned int size;
  int i;

  if (rom == 0) {
    return;
  }
  for (i = 0; i < *ndone; i++) {
    if (done[i] == rom) {
      return;                             /* (a file named twice is one) */
    }
  }
  done[(*ndone)++] = rom;
  tgr_pack_begin(TGR_PK(TGR_PK_MODEL, rom));
  if (end == 0) {
    size = (unsigned int)BrRomReadSize((int)rom);
    raw = (unsigned char *)tgr_pack_alloc(size);
    BrRomUnpack(raw, rom, 0);
  } else {
    size = (unsigned int)(end - (int)rom);
    raw = (unsigned char *)tgr_pack_alloc(size);
    BrRomRead(raw, rom, (int)size);
  }
  tgr_pack_end(BrModelRebase(raw, size));
}

/* the files of a menu's icons */
static void model_icons(MenuItem **items, unsigned int *done, int *ndone)
{
  for (; *items != NULL; items++) {
    model_convert((*items)->iconRomStart, 0, done, ndone);
  }
}

/* WHAT IT DOES: (The builder's.)  Convert every model file the game loads
 * (BrModelLoad, BrModelReadRaw): the intro's and the credits' logos and
 * title cards, the race's scene model, and the icon of every row of every
 * menu (BrMenuLoadItems).  A file is the pack's TGR_PK_MODEL, its ROM offset. */
void tgr_conv_models(void)
{
  unsigned int done[128];
  int ndone = 0;
  int i;
  static const unsigned int logos[] = {
#if TGR_REGION_EUR
    0x001DB870u, 0x001DA840u,                 /* Europe's two publisher logos */
    TGR_AT(001E09F0), TGR_AT(001E3DB0), TGR_AT(001E1CA0), TGR_AT(001E2B40),
#elif TGR_REGION_JPN
    TGR_AT(001DCD70), TGR_AT(001DBA40),
#else
    TGR_AT(001DCD70), TGR_AT(001DBA40), TGR_AT(001DA030),
    TGR_AT(001E09F0), TGR_AT(001E3DB0), TGR_AT(001E1CA0), TGR_AT(001E2B40),
#endif
  };
  MenuItem **menus[] = { BrMenuHandling, BrMenuTransmission, BrMenuTyres, BrMenuSuspension, BrMenuPreset,
                         BrMenuWeather, BrMenuMain, BrMenuPlayers, BrMenuOptions, BrMenuControllers,
                         BrMenuTracks };

  for (i = 0; i < (int)(sizeof logos / sizeof logos[0]); i++) {
    model_convert(logos[i], 0, done, &ndone);
  }
  model_convert(TGR_AT(001CB410), (int)TGR_AT(001D9CF0), done, &ndone);   /* the race's scene model */
  for (i = 0; i < (int)(sizeof menus / sizeof menus[0]); i++) {
    model_icons(menus[i], done, &ndone);
  }
}

/* The model the pack holds for a file, as it was converted: what the game
 * does to a model (an animation's play state and its vertices) is undone. */
static BrModel *model_install(unsigned int rom)
{
  uint32_t id = TGR_PK(TGR_PK_MODEL, rom);
  BrModel *m;

  tgr_pack_reset(id);
  m = (BrModel *)tgr_pack_root(id);
  if (m == NULL) {
    BrFatal("Model missing from the pack");
  }
  return m;
}

/* WHAT IT DOES: Install the model read from ROM from rom to end (buf is no
 * longer used). */
/* @implements 0x8021DDFC tgr BrModelReadRaw */
BrModel *BrModelReadRaw(void *buf, int rom, int end)
{
  return model_install((unsigned int)rom);
}

/* WHAT IT DOES: Install the model of the packed file at rom (buf is no
 * longer used). */
/* @implements 0x8021DE2C tgr BrModelLoad */
BrModel *BrModelLoad(void *buf, int rom)
{
  return model_install((unsigned int)rom);
}

/* The track.  The cartridge's file is unpacked into tgr_trackblob as it is
 * on the cartridge: big-endian, its addresses built for the address it was
 * loaded to (TRK_BASE).  Everything the game reads of it is then built into
 * the native structures of track.h, once: numbers in host order, addresses as
 * pointers (into the blob for the texture bytes and strings, into the tables
 * built here for the rest), counts from the header.  The display lists are
 * handed to the drawer to be read into native commands, and the track keeps
 * their commands.  Only the models' own data (the lists, the vertices) and
 * the textures' bytes are used from the blob afterwards. */
/* The track.  The builder (tgr --convert: tgr_conv_tracks) reads each of the
 * cartridge's track files once.  The file is unpacked as it is on the
 * cartridge: big-endian, its addresses built for the address it was loaded to
 * (TRK_BASE).  Everything the game reads of it is then built into the native
 * structures of track.h: numbers in host order, addresses as pointers (into
 * the file's bytes, which the pack keeps for the texture bytes and strings,
 * into the tables built here for the rest), counts from the header.  The
 * display lists are handed to the drawer to be read into native commands, and
 * the track keeps their commands.  All of it is allocated from the pack, and
 * BrTrackLoad only installs it.  The mirrored tracks are their tracks' own
 * files: the pack has each file once. */
#define TRK_BASE 0x80025C00u            /* where the file was built to be loaded */
#define TRK_HDR 0x230
BrTrackHdr tgr_track;
unsigned char tgr_trackblob[BR_TRACK_BLOB];     /* where the music modules are staged before a track loads */

/* what a track is in the pack: the structures the game installs, and the two
 * blocks that follow the track's files (D_803736B0, D_80373ED0, each with its
 * 0x20-byte header) */
typedef struct BrTrackPack {
  BrTrackHdr hdr;
  int rom;                              /* the file's ROM offset (D_8028A87C) */
  int romExtra;                         /* where its frames and palettes begin (D_8028A880) */
  unsigned char blkHdr[2][0x20];
  unsigned char *blk[2];
  unsigned int blkLen[2];
} BrTrackPack;

/* the file being converted, and the cartridge's data after it that its
 * textures' frames and palettes are taken from */
static unsigned char *s_blob;
static unsigned int s_blobSize;
static unsigned char *s_extra;
static unsigned int s_extraSize;

/* a track that cannot be converted stops the builder */
static void trk_bad(const char *msg)
{
  BrFatal((char *)msg);
  write(2, "tgr: convert: ", 14);
  write(2, msg, strlen(msg));
  write(2, "\n", 1);
  abort();
}

/* memory for the structures of the track being converted: the pack's, zeroed */
static void *trk_alloc(unsigned int n)
{
  return tgr_pack_alloc(n);
}

/* the file's bytes at an address of its own (NULL for none, or for n bytes that do not lie in it) */
static const unsigned char *trk_at(unsigned int a, unsigned int n)
{
  if (a == 0) {
    return 0;
  }
  if (a < TRK_BASE || a - TRK_BASE > s_blobSize || n > s_blobSize - (a - TRK_BASE)) {
    trk_bad("Track data out of range");
  }
  return s_blob + (a - TRK_BASE);
}

/* n bytes of the data after the file, at an offset from its end (NULL for -1) */
static const unsigned char *trk_extra(unsigned int off, unsigned int n)
{
  if (off == 0xFFFFFFFFu) {
    return 0;
  }
  if (off > s_extraSize || n > s_extraSize - off) {
    trk_bad("Track texture data out of range");
  }
  return s_extra + off;
}

static unsigned int trk_u32(unsigned int a)
{
  return tgr_rd32(trk_at(a, 4));
}

/* an object's name (NULL for none: a track's last entry may hold what is no address of the file) */
static const unsigned char *trk_name(unsigned int a)
{
  if (a < TRK_BASE || a - TRK_BASE >= s_blobSize) {
    return 0;
  }
  return s_blob + (a - TRK_BASE);
}

/* a table of n halfwords */
static unsigned short *trk_u16s(unsigned int a, unsigned int n)
{
  const unsigned char *p = trk_at(a, n * 2);
  unsigned short *t;
  unsigned int i;

  if (p == 0) {
    return 0;
  }
  t = (unsigned short *)trk_alloc(n * sizeof(unsigned short));
  for (i = 0; i < n; i++) {
    t[i] = tgr_rd16(p + 2 * i);
  }
  return t;
}

/* a table of n vectors */
static BrVec3 *trk_vec3s(unsigned int a, unsigned int n)
{
  const unsigned char *p = trk_at(a, n * 12);
  BrVec3 *t;
  unsigned int i;

  if (p == 0) {
    return 0;
  }
  t = (BrVec3 *)trk_alloc(n * sizeof(BrVec3));
  for (i = 0; i < n; i++) {
    t[i].x = tgr_rdf(p + 12 * i);
    t[i].y = tgr_rdf(p + 12 * i + 4);
    t[i].z = tgr_rdf(p + 12 * i + 8);
  }
  return t;
}

static void trk_pt(BrPathPt *d, const unsigned char *p)
{
  float *f = &d->left.x;
  int k;

  for (k = 0; k < 10; k++) {
    f[k] = tgr_rdf(p + 4 * k);
  }
}

/* a path segment (its spans' points and its links), by the address it has
 * in the file: built once, however many links name it */
static struct { unsigned int addr; BrPathSeg *seg; } s_trkSeg[0x1000];
static int s_trkSegs;

static BrPathSeg *trk_seg(unsigned int a)
{
  const unsigned char *p;
  BrPathSeg *seg;
  unsigned int n;
  int i;

  if (a == 0) {
    return 0;
  }
  for (i = 0; i < s_trkSegs; i++) {
    if (s_trkSeg[i].addr == a) {
      return s_trkSeg[i].seg;
    }
  }
  n = tgr_rd16(trk_at(a + 0x14, 2));
  p = trk_at(a, 0x40 + (n + 1) * sizeof(BrPathPt));
  seg = (BrPathSeg *)trk_alloc(sizeof(BrPathSeg) + n * sizeof(BrPathPt));
  if (s_trkSegs == 0x1000) {
    BrFatal("Track data out of range");
  }
  s_trkSeg[s_trkSegs].addr = a;
  s_trkSeg[s_trkSegs].seg = seg;
  s_trkSegs++;
  seg->x0 = p[0x10];
  seg->y0 = p[0x11];
  seg->x1 = p[0x12];
  seg->y1 = p[0x13];
  seg->count = (unsigned short)n;
  seg->flags = tgr_rd16(p + 0x16);
  trk_pt(&seg->head, p + 0x18);
  for (i = 0; i <= (int)n; i++) {
    trk_pt(&seg->pt[i], p + 0x40 + i * sizeof(BrPathPt));
  }
  seg->next = trk_seg(tgr_rd32(p));            /* (the links may come round to this one: it is listed) */
  seg->alt = trk_seg(tgr_rd32(p + 4));
  seg->prev = trk_seg(tgr_rd32(p + 8));
  seg->altPrev = trk_seg(tgr_rd32(p + 12));
  return seg;
}

/* a texture slot's animation: its frames' pixels and palettes' entries, converted for the
 * slot's image (one for each place after the file that more than one key names) */
static BrTexAnim *trk_anim(unsigned int a, const TgrImage *img, unsigned int texSize, unsigned int palSize)
{
  const unsigned char *p;
  BrTexAnim *an;
  unsigned int n, i, j;

  if (a == 0) {
    return 0;
  }
  n = tgr_rd16(trk_at(a + 2, 2));
  if (n < 2) {
    n = 2;
  }
  p = trk_at(a, 0xC + n * 12);
  an = (BrTexAnim *)trk_alloc(sizeof(BrTexAnim) + n * sizeof(BrTexKey));
  an->x0 = tgr_rd16(p);
  an->n = tgr_rd16(p + 2);
  an->x4 = tgr_rd32(p + 4);
  an->t0 = tgr_rd32(p + 8);
  an->cur = -1;
  for (i = 0; i < n; i++) {
    unsigned int texOff = tgr_rd32(p + 0xC + 12 * i);
    unsigned int palOff = tgr_rd32(p + 0xC + 12 * i + 4);

    if (img != 0 && texSize != 0 && texOff != 0xFFFFFFFFu) {
      for (j = 0; j < i && tgr_rd32(p + 0xC + 12 * j) != texOff; j++) {
      }
      an->key[i].tex = j < i ? an->key[j].tex : tgr_image_frame(img, trk_extra(texOff, texSize));
    }
    if (palSize != 0 && palOff != 0xFFFFFFFFu) {
      for (j = 0; j < i && tgr_rd32(p + 0xC + 12 * j + 4) != palOff; j++) {
      }
      an->key[i].pal = j < i ? an->key[j].pal : tgr_palette_n64_entries(trk_extra(palOff, palSize), (int)(palSize / 2));
    }
    an->key[i].time = tgr_rd32(p + 0xC + 12 * i + 8);
  }
  return an;
}

/* the structures of the track just unpacked, into t; the display lists the
 * file names are returned through lists (the sky's, then each object's) */
static void trk_build(BrTrackHdr *t, unsigned int *lists)
{
  const unsigned char *h = s_blob;
  const unsigned char *p;
  unsigned int a, n, i, k, planeN = 0;

  s_trkSegs = 0;
  memset(t, 0, sizeof *t);
  if (tgr_rd32(h + 4) != TRK_HDR) {
    char buf3[80];

    sprintf(buf3, "ERROR: Track header size mismatch! (%d!=%d)", (int)tgr_rd32(h + 4), TRK_HDR);
    BrFatal(buf3);
  }
  t->nTris = tgr_rd32(h + 0x08);
  t->nVerts = tgr_rd32(h + 0x10);
  t->nTex = tgr_rd32(h + 0x18);
  t->nObjs = tgr_rd32(h + 0x64);
  t->nSegs = tgr_rd32(h + 0x7C);
  t->nCams = tgr_rd32(h + 0x88);
  t->nGates = tgr_rd32(h + 0x160);
  t->nSpecials = tgr_rd32(h + 0x224);
  if (t->nObjs > 0x800) {
    char buf2[84];

    sprintf(buf2, "ERROR: instances (%d) > MAX_INSTANCES (%d)", (int)t->nObjs, 0x800);
    BrFatal(buf2);
  }
  if (t->nGates > 10 || t->nSpecials > 16 || t->nSegs > 0x1000 || t->nCams > 0x1000) {
    BrFatal("Track data out of range");
  }
  t->x28 = tgr_rdf(h + 0x28);
  t->x2c = tgr_rdf(h + 0x2C);
  t->x30 = tgr_rdf(h + 0x30);
  t->x34 = tgr_rdf(h + 0x34);
  t->fogLo = tgr_rdf(h + 0x38);
  t->fogHi = tgr_rdf(h + 0x3C);
  t->start.x = tgr_rdf(h + 0x40);
  t->start.y = tgr_rdf(h + 0x44);
  t->start.z = tgr_rdf(h + 0x48);
  t->heading = tgr_rdf(h + 0x4C);
  t->x54 = tgr_rd32(h + 0x54);
  t->x58 = tgr_rd32(h + 0x58);
  t->fogColour[0] = h[0x80];
  t->fogColour[1] = h[0x81];
  t->fogColour[2] = h[0x82];
  t->x83 = h[0x83];

  /* the collision triangles, their vertices, surfaces and trigger lists */
  p = trk_at(tgr_rd32(h + 0x0C), t->nTris * 8);
  t->tris = (BrTrackTri *)trk_alloc(t->nTris * sizeof(BrTrackTri));
  for (i = 0; p != 0 && i < t->nTris; i++) {
    t->tris[i].v[0] = tgr_rd16(p + 8 * i);
    t->tris[i].v[1] = tgr_rd16(p + 8 * i + 2);
    t->tris[i].v[2] = tgr_rd16(p + 8 * i + 4);
    t->tris[i].surface = tgr_rd16(p + 8 * i + 6);
  }
  t->verts = trk_vec3s(tgr_rd32(h + 0x14), t->nVerts);
  p = trk_at(tgr_rd32(h + 0x94), t->nTris);
  t->surf = (unsigned char *)trk_alloc(t->nTris);
  if (p != 0) {
    memcpy(t->surf, p, t->nTris);
  }
  t->triTrigger = trk_u16s(tgr_rd32(h + 0x90), t->nTris);
  a = tgr_rd32(h + 0x8C);
  if (a != 0 && t->triTrigger != 0) {
    for (n = i = 0; i < t->nTris; i++) {
      if (t->triTrigger[i] != 0xFFFF && t->triTrigger[i] > n) {      /* (-1: a triangle with none) */
        n = t->triTrigger[i];
      }
    }
    while (tgr_rd16(trk_at(a + 2 * n, 2)) != 0) {      /* to the end of the last list */
      n++;
    }
    t->triggers = trk_u16s(a - 2, n + 2);              /* (the halfword before it too: a triangle's -1 reads it) */
    if (t->triggers != 0) {
      t->triggers++;
    }
  }

  /* the grid: each cell's range of entries, in the two tables */
  t->gridCells = trk_u16s(tgr_rd32(h + 0x24), 64 * 64 + 1);
  if (t->gridCells != 0) {
    t->gridEntries = trk_u16s(tgr_rd32(h + 0x20), t->gridCells[64 * 64]);
  }
  t->x6c = trk_u16s(tgr_rd32(h + 0x6C), 64 * 64 + 1);
  if (t->x6c != 0) {
    t->queue2 = trk_u16s(tgr_rd32(h + 0x68), t->x6c[64 * 64]);
  }

  /* the textures: their images are known once the lists are read (trk_textures) */
  t->tex = (BrTexSlot *)trk_alloc(t->nTex * sizeof(BrTexSlot));

  /* the objects, and the names of them */
  p = trk_at(tgr_rd32(h + 0x60), t->nObjs * 0x54);
  t->objs = (BrTrackObj *)trk_alloc(t->nObjs * sizeof(BrTrackObj));
  for (i = 0; p != 0 && i < t->nObjs; i++) {
    BrTrackObj *o = &t->objs[i];
    const unsigned char *q = p + 0x54 * i;

    for (k = 0; k < 16; k++) {
      (&o->m[0][0])[k] = tgr_rdf(q + 4 * k);
    }
    o->scale = tgr_rdf(q + 0x40);
    lists[1 + i] = tgr_rd32(q + 0x44);
    o->hide = tgr_rd16(q + 0x48);
    o->x4a = tgr_rd16(q + 0x4A);
    o->flags = tgr_rd16(q + 0x4C);
    o->tris = tgr_rd16(q + 0x4E);
    o->vtxs = tgr_rd16(q + 0x50);
    o->x52 = tgr_rd16(q + 0x52);
  }
  a = tgr_rd32(h + 0x5C);
  if (a >= TRK_BASE && a - TRK_BASE <= s_blobSize && t->nObjs * 4 <= s_blobSize - (a - TRK_BASE)) {   /* (no names: not an address of the file) */
    const unsigned char *tab = trk_at(a, t->nObjs * 4);
    unsigned int len = 0;
    char *pool;

    for (i = 0; i < t->nObjs; i++) {                    /* each name's length, then the names together */
      const unsigned char *s = trk_name(tgr_rd32(tab + 4 * i));
      len += s == 0 ? 1 : (unsigned int)strnlen((const char *)s, s_blob + s_blobSize - s) + 1;
    }
    t->names = (char **)trk_alloc(t->nObjs * sizeof(char *));
    pool = (char *)trk_alloc(len);
    for (i = 0; i < t->nObjs; i++) {
      const unsigned char *s = trk_name(tgr_rd32(tab + 4 * i));
      unsigned int l = s == 0 ? 0 : (unsigned int)strnlen((const char *)s, s_blob + s_blobSize - s);

      memcpy(pool, s, l);
      t->names[i] = pool;
      pool += l + 1;
    }
  }
  lists[0] = tgr_rd32(h + 0x50);

  /* the path */
  t->segs = (BrPathSeg **)trk_alloc(t->nSegs * sizeof(BrPathSeg *));
  p = trk_at(tgr_rd32(h + 0x78), t->nSegs * 4);
  for (i = 0; p != 0 && i < t->nSegs; i++) {
    t->segs[i] = trk_seg(tgr_rd32(p + 4 * i));
  }
  t->path = trk_seg(tgr_rd32(h + 0x70));
  t->pathEnd = trk_seg(tgr_rd32(h + 0x74));
  t->cams = trk_vec3s(tgr_rd32(h + 0x84), t->nCams);

  /* the gates and the specials */
  for (i = 0; i < t->nGates; i++) {
    p = h + 0x98 + 0x14 * i;
    t->gate[i].a[0] = tgr_rdf(p);
    t->gate[i].a[1] = tgr_rdf(p + 4);
    t->gate[i].b[0] = tgr_rdf(p + 8);
    t->gate[i].b[1] = tgr_rdf(p + 12);
    t->gate[i].award = tgr_rdf(p + 16);
  }
  for (i = 0; i < t->nSpecials; i++) {
    p = h + 0x164 + 12 * i;
    t->specials[i].kind = p[8];
    t->specials[i].arg.n = tgr_rd32(p + 4);
    if (t->specials[i].kind == 4) {
      planeN = t->specials[i].arg.n;
    }
  }
  for (i = 0; i < t->nSpecials; i++) {
    p = h + 0x164 + 12 * i;
    if (t->specials[i].kind == 4 || t->specials[i].kind == 5) {
      t->specials[i].path = trk_vec3s(tgr_rd32(p), planeN);   /* the airplane's path: BrVec3[count] */
    } else {
      t->specials[i].obj = tgr_rd32(p);
    }
  }
}

/* The track's textures: each slot's image and palette are the ones the lists bound (found by where
 * the texture and its palette lay in the file), its frames and palettes converted for them.  After
 * the lists are read: what they bound is known then. */
static void trk_textures(BrTrackHdr *t)
{
  const unsigned char *p = trk_at(tgr_rd32(s_blob + 0x1C), t->nTex * 0x24);
  unsigned int i;

  for (i = 0; p != 0 && i < t->nTex; i++) {
    BrTexSlot *s = &t->tex[i];
    const unsigned char *q = p + 0x24 * i;
    const unsigned char *dst = trk_at(tgr_rd32(q), 0);
    const unsigned char *palDst = trk_at(tgr_rd32(q + 4), 0);

    s->bits = tgr_rd32(q + 0x20);
    if (dst != 0) {                                     /* (a slot with no texture is never updated) */
      unsigned int texSize = BR_TEXSLOT_SIZE(s);
      unsigned int palSize = palDst == 0 ? 0 : BR_TEXSLOT_FMT(s) == 1 ? 0x20 : 0x200;

      s->img = tgr_image_find(dst);
      s->pal = palSize != 0 ? tgr_palette_n64(palDst, (int)(palSize / 2)) : 0;
      if (BR_TEXSLOT_ANIMATED(s)) {
        s->anim = trk_anim(tgr_rd32(q + 8), s->img, texSize, palSize);
      } else if (palSize != 0) {
        s->palSrc = tgr_palette_n64_entries(trk_extra((tgr_rd32(q + 8) & 0xFFF) << 5, palSize), (int)(palSize / 2));
      }
    }
    s->w = tgr_rd16(q + 0x0C);
    s->h = tgr_rd16(q + 0x0E);
    s->ult = tgr_rd16(q + 0x10);
    s->uls = tgr_rd16(q + 0x12);
    s->lrt = tgr_rd16(q + 0x14);
    s->lrs = tgr_rd16(q + 0x16);
    s->x18 = tgr_rd32(q + 0x18);
    s->x1c = tgr_rd32(q + 0x1C);
  }
}

/* the track whose file a track number's is (the mirrored tracks share their
 * tracks'): the number the pack names it by */
static int trk_canon(int track)
{
  int m;

  for (m = 0; m < track; m++) {
    if (BrTracks[m].x14 == BrTracks[track].x14 && BrTracks[m].present == BrTracks[track].present &&
        BrTracks[m].x1c == BrTracks[track].x1c && BrTracks[m].x24 == BrTracks[track].x24) {
      return m;
    }
  }
  return track;
}

/* Convert track n's files into the pack: its structures, the file's bytes
 * the textures are drawn from, the frames and palettes its textures change
 * to, the two blocks after it, and its models as native commands. */
static void trk_convert(int track)
{
  BrTrack *bt = &BrTracks[track];
  BrTrackPack *pk;
  BrTrackObj *objs;
  float v[3];
  float len;
  int n;
  int i;
  int size;
  int base;
  static unsigned int lists[1 + 0x800];

  size = BrRomReadSize(bt->x14);
  if (size <= 0 || size > BR_TRACK_BLOB) {
    trk_bad("Track too big");
  }
  tgr_pack_begin(TGR_PK(TGR_PK_TRACK, track));
  pk = (BrTrackPack *)tgr_pack_alloc(sizeof *pk);
  s_blobSize = ((unsigned int)size + 15) & ~15u;
  s_blobSize += 0x100;                           /* (what a read just past the file finds) */
  s_blob = (unsigned char *)tgr_pack_alloc(s_blobSize);
  if (BrRomUnpack(s_blob, bt->x14, 0) != (unsigned int)size) {
    trk_bad("Track unpacked to the wrong size");
  }
  base = bt->x14 + BrRomReadWord(bt->x14);
  s_extraSize = bt->present > base ? (unsigned int)(bt->present - base) : 0;
  if (s_extraSize < 0x20200) {
    s_extraSize = 0x20200;                       /* (as far as a palette bank can name) */
  }
  s_extraSize += 0x800;
  s_extra = (unsigned char *)tgr_pack_alloc(s_extraSize);
  BrRomRead(s_extra, base, s_extraSize);
  pk->rom = bt->x14;
  pk->romExtra = base;
  trk_build(&pk->hdr, lists);
  for (i = 0; i < 2; i++) {
    int rom = i ? bt->x24 : bt->x1c;

    if (rom != 0) {
      BrRomRead(pk->blkHdr[i], rom, 0x20);
      pk->blkLen[i] = (unsigned int)BrRomReadSize(rom + 0x20);
      pk->blk[i] = (unsigned char *)tgr_pack_alloc(pk->blkLen[i]);
      BrRomUnpack(pk->blk[i], rom + 0x20, 0);
    }
  }
  n = 0;
  objs = pk->hdr.objs;
  for (i = 0; i < (int)pk->hdr.nObjs; i++) {
    v[0] = 1.0f;
    v[1] = 0.0f;
    v[2] = 0.0f;
    BrMat4RotateDir(v, v, objs[i].m);
    len = BrVec3Length(v);
    if (len != 0) {
      len = 1.0f / len;
      if (1.0f == objs[i].m[0][0] * len && 1.0f == objs[i].m[1][1] * len && 1.0f == objs[i].m[2][2] * len) {
        n++;
        objs[i].flags = objs[i].flags | 0x2000;
      }
      objs[i].scale = len;
    }
  }
  tgr_print("Scalars: %d/%d\n", n, (int)pk->hdr.nObjs);
  /* the track's models, read natively: the file's lists name the memory the file was built for */
  gx_mesh_begin(s_blob, s_blob + s_blobSize);
  gx_mesh_base(TRK_BASE, s_blob, s_blobSize);
  gx_mesh_list((const GfxData *)trk_at(lists[0], 8));
  for (i = 0; i < (int)pk->hdr.nObjs; i++) {
    gx_mesh_list((const GfxData *)trk_at(lists[1 + i], 8));
  }
  gx_mesh_end();
  gx_mesh_base(TRK_BASE, 0, 0);                  /* the file's addresses mean nothing after it is read */
  trk_textures(&pk->hdr);
  pk->hdr.sky = gx_data_list((const GfxData *)trk_at(lists[0], 8));
  for (i = 0; i < (int)pk->hdr.nObjs; i++) {
    objs[i].dl = gx_data_list((const GfxData *)trk_at(lists[1 + i], 8));
  }
  tgr_pack_end(pk);
}

/* WHAT IT DOES (the builder): convert every track file the cartridge has,
 * each once: a mirrored track is its track's file. */
void tgr_conv_tracks(void)
{
  int n;

  for (n = 0; n < (int)(sizeof BrTracks / sizeof BrTracks[0]); n++) {
    if (BrTracks[n].x14 != 0 && BrTracks[n].present != 0 && trk_canon(n) == n) {
      trk_convert(n);
    }
  }
}

/* WHAT IT DOES: Load a track: install what the builder made of its files
 * (tgr_conv_tracks): the game's track structure, the two blocks after the
 * file, its ROM offsets and texture state.  What the race changes of it
 * (texture frames, object flags) is put back as converted first.  Runs the
 * scene setup pass. */
/* @implements 0x8021DE5C tgr BrTrackLoad */
void BrTrackLoad(int track)
{
  uint32_t id = TGR_PK(TGR_PK_TRACK, trk_canon(track));
  BrTrackPack *pk;
  int i;

  tgr_print("Loading track %d\n", track);
  tgr_pack_reset(id);
  pk = (BrTrackPack *)tgr_pack_root(id);
  if (pk == 0) {
    BrFatal("Track missing from the pack");
    return;
  }
  tgr_track = pk->hdr;
  for (i = 0; i < 2; i++) {
    if (pk->blk[i] != 0) {
      memcpy(i ? D_803746D0 : D_80373EB0, pk->blkHdr[i], 0x20);
      memcpy(i ? D_80373ED0 : D_803736B0, pk->blk[i], pk->blkLen[i]);
    }
  }
  D_8028A87C = pk->rom;
  D_8028A880 = pk->romExtra;
  D_8028AA7C = -1;
  D_8028AA88 = -1;
  BrScenePassRun();
}


/* WHAT IT DOES: Tell whether track number n exists in this build's track
 * table (below the track count and with a record present). */
/* @implements 0x8021E180 tgr BrTrackIsPresent */
int BrTrackIsPresent(int n)
{
  return n < D_8028AE04 && BrTracks[n].present != 0;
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
