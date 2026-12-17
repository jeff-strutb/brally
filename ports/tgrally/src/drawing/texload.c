/* texload.c -- preparing RSP/RDP inputs: matrices scaled into the
 * fixed-point range, and texture loads
 */
#include "tgr/common.h"
#include "tgr/gbi.h"
#include "tgr/car.h"

/* -- declarations -- */
void BrFatal(char *msg);
#define TEX_MIRRORS(t) (((t)->bits >> 31) & 1)
#define TEX_MIRRORT(t) (((t)->bits >> 30) & 1)
#define TEX_CLAMPS(t)  (((t)->bits >> 29) & 1)
#define TEX_CLAMPT(t)  (((t)->bits >> 28) & 1)
#define TEX_TYPE(t)    BR_PART_TYPE(t)   /* 1: 4-bit colour index, 4: 8-bit intensity, else 16-bit RGBA */
extern Gfx *D_8028A858;
void BrTexSizeBits(unsigned int v, int *mask, int *bits);
/* -- end declarations -- */

/* WHAT IT DOES: The largest magnitude among a 4x4 matrix's first twelve
 * elements (its rotation rows). */
/* @implements 0x80217420 tgr BrMat4MaxAbs */
float BrMat4MaxAbs(float m[16])
{
  float *p;
  float max;
  float min;

  min = max = 0.0f;
  for (p = m; p < m + 12; p++) {
    if (*p < 0.0f) {
      if (*p < min) {
        min = *p;
      }
    } else if (max < *p) {
      max = *p;
    }
  }
  min = -min;
  if (max < min) {
    return min;
  }
  return max;
}

/* WHAT IT DOES: Scale a 4x4 matrix so the largest magnitude among its
 * rotation rows fits the RSP's fixed-point range (just under 2). */
/* @implements 0x802174B4 tgr BrMat4FitRange */
void BrMat4FitRange(float m[16])
{
  float *p;
  float max;
  float min;

  min = max = 0.0f;
  for (p = m; p < m + 12; p++) {
    if (*p < 0.0f) {
      if (*p < min) {
        min = *p;
      }
    } else if (max < *p) {
      max = *p;
    }
  }
  min = -min;
  if (max < min) {
    max = min;
  }
  max = 1.9997559f / (max + 0.375f);
  m[0] *= max;
  m[1] *= max;
  m[2] *= max;
  m[3] *= max;
  m[4] *= max;
  m[5] *= max;
  m[6] *= max;
  m[7] *= max;
  m[8] *= max;
  m[9] *= max;
  m[10] *= max;
  m[11] *= max;
  m[12] *= max;
  m[13] *= max;
  m[14] *= max;
  m[15] *= max;
}

/* WHAT IT DOES: For a texture v texels wide (1 to 1024), give the number
 * of address bits the RDP needs to wrap it (log2 rounded up) and a full
 * 16-bit mask; a larger size is a fatal error. */
/* @implements 0x80217614 tgr BrTexSizeBits */
void BrTexSizeBits(unsigned int v, int *mask, int *bits)
{
  char msg[40];

  v--;
  if (v >> 8) {
    if (v >> 10) {
      sprintf(msg, "ERROR: unhandled texture size: %d", v);
      BrFatal(msg);
    } else if (v >> 9) {
      *bits = 10;
    } else {
      *bits = 9;
    }
  } else if (v & 0xf0) {
    if (v & 0xc0) {
      if (v & 0x80) {
        *bits = 8;
      } else {
        *bits = 7;
      }
    } else if (v & 0xe0) {
      *bits = 6;
    } else {
      *bits = 5;
    }
  } else if (v & 0xfc) {
    if (v & 0xf8) {
      *bits = 4;
    } else {
      *bits = 3;
    }
  } else if (v & 0xfe) {
    *bits = 2;
  } else if (v) {
    *bits = 1;
  } else {
    *bits = 0;
  }
  *mask = 0xffff;
}

/* Convert mode: the image of a car model's texture part, as BrTexLoad binds it: a 4-bit
 * colour-indexed texture with its own 16 colours, an 8-bit intensity one, or a 16-bit
 * RGBA one; the cartridge stores the rows padded to 8 bytes with the odd rows' halves
 * exchanged. */
TgrImage *BrCarPartImage(const BrCarModelPart *p, const void *texels, const void *pal, int extra)
{
  int fmt;
  int siz;
  int w = p->w;
  int h = p->h;
  int wh = ((p->lrt - p->ult) & 0x3FF) + 1;
  const TgrPalette *np = 0;

  if (texels == 0) {
    return 0;
  }
  if (BR_PART_TYPE(p) == 1) {
    fmt = 2;
    siz = 0;
    np = tgr_palette_n64(pal, 16);
  } else if (BR_PART_TYPE(p) == 4) {
    fmt = 4;
    siz = 1;
  } else {
    fmt = 0;
    siz = 2;
  }
  if (extra) {
    h++;
  }
  if (wh > h) {
    h = wh;
  }
  return tgr_image_n64(fmt, siz, w, h, ((w * (4 << siz) + 63) >> 6) * 8, 1, texels, np);
}

/* WHAT IT DOES: Bind texture n of a table to its texture slot: wrap
 * (clamp/mirror) from its flags, a 4-bit colour-index texture with its
 * 16-colour palette, an 8-bit intensity one (clamped), or a 16-bit RGBA
 * one; mask sizes from the texture's width and height, read through the
 * window the texture names, and texturing on with the full scale.  The
 * textures are the model's converted images (BrCarPartImage).
 * The slot is this function's own static (nothing else touches it), so each
 * use reloads it.  `pal' is set only for the palette texture: it is the
 * palette number, which a texture with a palette of its own does not read. */
/* @implements 0x80217734 tgr BrTexLoad */
void BrTexLoad(int n, const BrCarModelPart *tbl)
{
  static int tile = 0;          /* 0x8028AB18: the slot (never set; zero) */
  const BrCarModelPart *tx;
  int maskS;
  int maskT;
  int bitsS;
  int bitsT;
  int cms;
  int cmt;
  int w;
  int h;
  int pal = 0;

  tx = &tbl[n];
  w = tx->w;
  BrTexSizeBits(w, &maskS, &bitsS);
  h = tx->h;
  BrTexSizeBits(h, &maskT, &bitsT);
  cms = TEX_CLAMPS(tx) ? GX_TX_CLAMP : GX_TX_WRAP;
  if (TEX_MIRRORS(tx)) {
    cms |= GX_TX_MIRROR;
  }
  cmt = TEX_CLAMPT(tx) ? GX_TX_CLAMP : GX_TX_WRAP;
  if (TEX_MIRRORT(tx)) {
    cmt |= GX_TX_MIRROR;
  }
  if (TEX_TYPE(tx) == 1) {
    pal = 15;
    gxPalette(D_8028A858++, 0xF0, 16, BR_PART_PAL(tx));   /* its colours are palette 15 for what follows, as the load left them */
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 14, 2, 0x8000);
  } else if (TEX_TYPE(tx) == 4) {
    cmt = cms = GX_TX_CLAMP;
    sins(0);
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 14, 2, 0);
  } else {
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 14, 2, 0);
  }
  gxBindTexture(D_8028A858++, tile, tx->img, 0, 0, pal, cms, cmt, bitsS, bitsT, 0, 0,
                tx->uls * 4 + 2, tx->ult * 4 + 2,
                ((tx->lrs - tx->uls) & 0x3FF) + 1, ((tx->lrt - tx->ult) & 0x3FF) + 1);
  gSPTexture(D_8028A858++, maskS, maskT, 0, tile, 1);
}
