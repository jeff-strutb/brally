/* trackdraw.c -- drawing the track: the grid cells in view and the objects
 * standing in them
 */
#include "tgr/common.h"

/* -- declarations -- */
typedef struct BrDrawSortItem { /* sorted before drawing */
  short x0;
  short key;                    /* 0x02 */
} BrDrawSortItem;
/* -- end declarations -- */
/* -- declarations: BrTrackDraw -- */
#include "tgr/gbi.h"
#include "tgr/season.h"
#include "tgr/track.h"
typedef struct BrMtx { be32_t m[16]; } BrMtx;
typedef struct BrLights1 {      /* a light block (0x18 bytes): ambient, then one light */
  int a[2];
  int l[4];                     /* 0x08 */
} BrLights1;
extern unsigned short D_80352580[];  /* the objects to draw: near first, then far */
extern unsigned char D_80351D80[];   /* per object: its grid cell's draw data */
extern Gfx *D_8028A858;
extern void *D_8028A878;        /* the viewport */
extern int D_8028A8C0;          /* the identity matrix */
extern unsigned short D_8028A874;  /* the perspective normaliser */
extern int D_8028A898;
extern int D_8028A89C;
extern int D_8028A8A0;
extern int D_8028A8A8;
extern int D_8028A8AC;          /* the track is mirrored */
extern int D_8028AA08;          /* triangles, vertices and ... drawn */
extern int D_8028AA10;
extern int D_8028AA38;
extern int D_8028AA44;
extern int D_8028AA48;
extern int D_8028AA78;          /* fog */
extern int D_8028AA80;          /* rain */
extern int D_8028AA84;          /* snow */
extern int D_8028AA8C;          /* night */
extern int D_8028AB0C;          /* views on screen */
extern unsigned int D_8028AB58;        /* light colours */
extern unsigned int D_8028AB5C;
extern BrLights1 D_8028C640[];  /* lights, 0x18 bytes each */
extern int D_8028C6A0;          /* the light in use */
extern int D_8028C740;          /* objects in the list */
extern int D_8028C744;          /* where the far part starts */
extern int D_8028C748;          /* the last object kept for the second pass */
extern int D_8028C74C;          /* render mode, cycle 1 */
extern int D_8028C750;          /* render mode, cycle 2 */
extern int D_8028C754;          /* the object hidden by the selector */
extern int D_8028C758;          /* the selector is on */
extern unsigned short D_8028C770;
extern int D_8028C774;          /* the lights' block */
extern int D_8028C778;
extern int D_8028C77C;
extern int D_8028C780;
extern int D_8028C784;
extern int D_8028C788;
extern int D_8028C78C;
extern float D_8035D51C;        /* the view matrix's largest element */
extern int D_8035D520;          /* object flags not drawn this frame */
extern float D_8031AA50[16];    /* the view matrix */
extern float D_8031AB10[4][4];    /* an object's matrix times the view */
extern int D_8031B360[4];
extern int D_8026FF18;          /* the game mode */
extern int D_8028B940;          /* the track */
#define D_8031C5BC TGR_PTR(BrSeason *, *TGR_PTR(TgrAddr *, TGR_VA(8031C5BC)))   /* car 0\'s season (a member of D_8031B760) */    /* player one's season */
float BrMat4MaxAbs(float m[16]);
void BrFogSetup(void);
void BrViewportApply(void);
void BrPerfMark(int bar, int r, int g, int b, int a);
void BrTrackShadowDraw(int idx, unsigned int cars, int pass);
void BrTrackDrawSetup(void);
void BrObjSelCycle(void);
BrMtx *BrMtxAlloc(void);
void guMtxF2L(float *mf, BrMtx *m);
/* -- end declarations -- */
/* -- declarations: BrTrackDrawSetup -- */
#include "tgr/car.h"
#include "tgr/pad.h"
typedef struct BrDrawCell {     /* a grid cell near the camera (4 bytes) */
  unsigned char col;
  unsigned char row;
  short dist;                   /* 0x02  squared distance in cells */
} BrDrawCell;
typedef struct BrRaceEnt {      /* a race entity (0x78 bytes), as rank.c */
  char pad00[0x60];
  TgrAddr car;                   /* BrCar * -- 0x60 */
  char pad64[0x78 - 0x64];
} BrRaceEnt;
extern int D_8028BD94;          /* the rows the view's grid span covers */
extern int D_8028BD9C;
extern int D_8034E5B0[64];      /* per row: its first and last column */
extern int D_8034E6B0[64];
extern BrDrawCell D_8035D1D0[0xC1];  /* the cells to draw, nearest first */
extern int D_8028C76C;          /* the cell list overflowed */
extern int D_8026FF64;          /* the object the camera sits in, 0 for none */
extern float D_8028AACC;        /* the view's depth */
extern BrCarCam *D_8028AAF4;    /* the camera being drawn from */
extern BrCar *D_8028AAF0;       /* the car of the view being drawn */
extern int D_8028AAEC;
extern int D_8028B7F4;          /* cars racing */
extern int D_8028B7F0;          /* entities */
extern int D_80351C70[];        /* per car: draw it */
extern BrVec3 D_8035D500;
extern float D_8035D4D8[4];     /* the nearest cars ahead: distance, */
extern int D_8035D4E8[5];       /* and slot (one spare for the insertion) */
extern int D_8035D4FC;          /* and how many */
extern unsigned short D_8031B248[];  /* the objects around the camera */
extern int D_8028AB00;          /* and how many */
extern float D_802AA00C;
extern float D_8031B338[3];     /* the sun's direction */
extern BrVec3 D_8035D510;       /* the light direction this frame */
extern unsigned char D_8028A9F0[0x18];   /* the light template, as the RSP reads it */
extern BrRaceEnt D_803239A0[];
typedef struct BrViewRect { int x; int y; int w; int h; int x10; } BrViewRect;
extern BrViewRect D_8031B2C8[2];
unsigned int BrTrackGridCell(int col, int row);
unsigned short BrU16QueuePopB(unsigned short *q);
int BrGridSpanHasPoint(float x, float z);
void BrQsort(void *base, int n, int size, int (*cmp)());
void BrFill64(void *dst, int n, int value);
void BrVec3Sub(BrVec3 *out, BrVec3 *a, BrVec3 *b);
float BrVec3Dot(void *a, void *b);
void BrVec3Normalise(BrVec3 *v);
void BrVec3ScaleBy(BrVec3 *v, float s);
void * BrVpAlloc(void);
void guLookAtReflectF(float mf[4][4], void *l, float xEye, float yEye, float zEye, float xAt,
                      float yAt, float zAt, float xUp, float yUp, float zUp);
void BrProjectExtent(BrVec3 *v, int n, short *min, short *max);
/* -- end declarations -- */
/* -- declarations: BrTrackShadowDraw -- */
extern Gfx *D_8028C75C;           /* the shadow display list: next command, */
extern Gfx *D_8028C760;           /* its start */
extern Vtx *D_8028C764;         /* the shadow vertices: next, */
extern Vtx *D_8028C768;         /* and their start */
extern int D_802A3790;          /* the shadow texture */
extern int D_8028AA60;          /* clipping off */
extern unsigned char D_8028AB20;  /* the fog colour */
extern unsigned char D_8028AB24;
extern unsigned char D_8028AB28;
extern float D_802AA004;        /* the shadow's size */
extern float D_802AA008;
extern BrVec3 D_8035D1C0;       /* a car's heading on the ground */
extern float D_8031AB50[16];    /* the shadow's texture projection */
int BrFloatToInt(float f);
float BrVec3LenXY(BrVec3 *v);
void BrMat4Mul(float *out, float *a, float *b);
void BrScissorSet(int x, int y, int w, int h);
void BrFatal(char *s);
/* -- end declarations -- */


/* WHAT IT DOES: Draw one track object.  Normally just its display list.  With
 * car shadows falling on it (cars is the object's cell's shadow mask, and not
 * from the bonnet camera or for objects flagged 0x200) it is drawn normally
 * and then once more for each car whose bit is set (not the viewed car from
 * its in-car cameras): the shadow texture modulated by the car's fog, the
 * object's matrix taken to the car and mapped through a ground projection
 * scaled to the car's wheelbase, then its display list walked -- every
 * vertex copied into the shadow vertex buffer with texture coordinates from
 * that projection and tagged with the edges of the texture it falls off,
 * triangles wholly off one edge dropped -- until the shadow buffers run out.
 * pass picks the second render mode (no lit fog on the first pass, in rain
 * or at night).  PC twin: BrObjDlBuild. */
/* @implements 0x80234050 tgr BrTrackShadowDraw */
void BrTrackShadowDraw(int idx, unsigned int cars, int pass)
{
  const Gfx *cmd;
  Gfx *save;
  int c;
  unsigned int c2;
  int n;
  int i;
  Vtx *vtx;
  unsigned char *fl;
  unsigned char f;
  unsigned int w;
  Gfx **gp;
  BrCarModel *model;
  float k;
  Gfx *dl;
  BrTrackObj *obj;
  const GfxData *start;

  dl = D_8028C75C;
  gp = &D_8028A858;
  vtx = D_8028C764;
  obj = &BR_TRACKOBJS()[idx];
  start = BEPTR(const GfxData *, obj->dl);
  if (cars != 0 && D_8028AAF4 != &D_8028AAF0->cam4 && (BE16(obj->flags) & 0x200) == 0) {
    BrPerfMark(0, 0x50, 0xFA, 0x50, 0xFF);
    {
      Gfx *g_ = D_8028A858++;

      gSPTexture(g_, 0xffff, 0xffff, 2, 0, 1);
    }
    gDPTileSync(D_8028A858++);
    {
      Gfx *g_ = D_8028A858++;

      gDPSetPrimColorRGBA(g_, 0x17, 0, 0xff0000ff);
    }
    {
      Gfx *g_ = D_8028A858++;

      gSPDisplayList(g_, start);
    }
    gDPPipeSync(D_8028A858++);
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 20, 2, 0);
    {
      Gfx *g_ = D_8028A858++;

      gDPSetTextureImage(g_, 4, 2, 1, &D_802A3790);
    }
    {
      Gfx *g_ = D_8028A858++;

      gDPSetTile(g_, 4, 2, 0, 0, 7, 0, 0, 6, 0, 0, 6, 0);
    }
    gDPLoadSync(D_8028A858++);
    {
      Gfx *g_ = D_8028A858++;

      gDPLoadBlock(g_, 7, 0, 0, 0x7ff, 0x100);
    }
    {
      Gfx *g_ = D_8028A858++;

      gDPSetTile(g_, 4, 1, 8, 0, 0, 0, 2, 6, 0xf, 2, 6, 0xf);
    }
    {
      Gfx *g_ = D_8028A858++;

      gDPSetTileSize(g_, 0, 0, 0, 0xfc, 0xfc);
    }
    {
      Gfx *g_ = D_8028A858++;

      gSPTexture(g_, 0xffff, 0xffff, 0, 0, 1);
    }
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 16, 1, 0);
    {
      Gfx *g_ = D_8028A858++;

      gDPSetPrimColorRGBA(g_, 0x17, 0, 0xff0000ff);
    }
    if (pass != 0 && D_8028AA80 == 0 && D_8028AA8C == 0) {
      {
        Gfx *g_ = D_8028A858++;

        gSPSetOtherMode(g_, G_SETOTHERMODE_L, 3, 29, 0x504b50);
      }
    } else {
      {
        Gfx *g_ = D_8028A858++;

        gSPSetOtherMode(g_, G_SETOTHERMODE_L, 3, 29, 0x504f50);
      }
    }
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_L, 0, 2, 1);
    gDPSetBlendColorRGBA(D_8028A858++, 8);
    gDPSetCombine(D_8028A858++, 0x567eac, 0xfffff3f9);
    gSPClearGeometryMode(D_8028A858++, 0x70004);
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 6, 2, 0xc0);
    gSPCallList(D_8028A858++, dl);
    gDPPipeSync(D_8028A858++);
    if (D_8028AA60 == 0) {
      BrScissorSet(D_8031B2C8[D_8028AAEC].x, D_8031B2C8[D_8028AAEC].y, D_8031B2C8[D_8028AAEC].w,
                   D_8031B2C8[D_8028AAEC].h);
    }
    {
      Gfx *g_ = D_8028A858++;

      gSPSetOtherMode(g_, G_SETOTHERMODE_H, 6, 2, D_8028A8A0);
    }
    gDPSetBlendColorRGBA(D_8028A858++, 0);
    if (D_8028AA78 != 0) {
      gSPSetGeometryMode(D_8028A858++, 0x30004);
    } else {
      gSPSetGeometryMode(D_8028A858++, 0x20004);
    }
    {
      Gfx *g_ = D_8028A858++;

      gSPSetOtherMode(g_, G_SETOTHERMODE_H, 16, 1, D_8028AA44 != 0 ? 0x10000 : 0);
    }
    {
      Gfx *g_ = D_8028A858++;

      gDPSetPrimColorRGBA(g_, 0x17, 0, 0xff0000ff);
    }
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 20, 2, 0x100000);
    gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_L, 3, 29, D_8028C74C | D_8028C750);
    gDPSetCombine(D_8028A858++, 0x26a004, 0x1ffc93f8);
    D_8028AA10 += BE16(obj->vtxs) * 3;
    D_8028AA08 += BE16(obj->tris) * 3;
    D_8028AA38 += BE16(obj->x52) * 3;
    {
      unsigned char clip[32];
      Gfx *mark;
      float s0;
      float s1;
      float a;
      Vtx *vtxBase;
      Gfx *p;
      float b;
      float d;
      float e;
      const Vtx *src;
      unsigned char *cl;
      float len2;
      float vx;
      float vy;
      float vz;
      float sz;
      float m00, m10, m20, m30, m01, m11, m21, m31;

      cl = clip;
      mark = 0;
      vtxBase = 0;
    for (i = 0; cars != 0; i++, cars = (int)cars >> 1) {
      if ((cars & 1) == 0 ||
          ((D_8028AAF4 == &D_8028AAF0->cams[0] || D_8028AAF4 == &D_8028AAF0->cams[2]) &&
           i == D_8028AAF0->slot)) {
        continue;
      }
      p = dl;
      gDPPipeSync(p++);
      {
        Gfx *g_ = p++;

        gDPSetEnvColorRGBA(g_, (_SHIFTL(D_8028AB20, 24, 8) | _SHIFTL(D_8028AB24, 16, 8) | _SHIFTL(D_8028AB28, 8, 8) | _SHIFTL(BrFloatToInt(D_8031B760[i].fog * 255.0f), 0, 8)));
      }
      cmd = gx_data_list(start);                     /* the model's commands */
      dl = p;
      D_8035D1C0.x = D_8031B760[i].mtx0[0][0];
      D_8035D1C0.y = D_8031B760[i].mtx0[0][1];
      D_8035D1C0.z = D_8031B760[i].mtx0[0][2];
      if (D_8035D1C0.x == 0.0f && D_8035D1C0.y == 0.0f) {
        D_8035D1C0.x = D_8031B760[i].mtx0[2][0];
        D_8035D1C0.y = D_8031B760[i].mtx0[2][1];
        D_8035D1C0.z = D_8031B760[i].mtx0[2][2];
      }
      D_8035D1C0.z = 0;
      s0 = BrVec3LenXY(&D_8035D1C0);
      if (s0 < 0.5f) {
        s0 = 0.5f;
      }
      s1 = BrVec3LenXY((BrVec3 *)D_8031B760[i].mtx0[1]);
      if (s1 < 0.5f) {
        s1 = 0.5f;
      }
      model = (BrCarModel *)TGR_PTR(char *, D_8031B760[i].model);
      s0 = D_802AA004 / BEF(model->wheel[0][0]) / s0;
      s1 = D_802AA008 / BEF(model->wheel[0][1]) / s1;
      BrVec3Normalise(&D_8035D1C0);
      a = D_8035D1C0.x * s0;
      b = -D_8035D1C0.y * s0;
      d = D_8035D1C0.x * s1;
      e = -D_8035D1C0.y * s1;
      br_mat4_from((float (*)[4])D_8031AB10, (const bef_t (*)[4])obj->m);
      D_8031AB10[3][0] -= D_8031B760[i].mtx0[3][0];
      D_8031AB10[3][1] -= D_8031B760[i].mtx0[3][1];
      D_8031AB50[0] = a;
      D_8031AB50[4] = -b;
      D_8031AB50[8] = 0;
      D_8031AB50[12] = 512.0f;
      D_8031AB50[1] = e;
      D_8031AB50[5] = d;
      D_8031AB50[9] = 0;
      D_8031AB50[13] = 512.0f;
      D_8031AB50[2] = 0;
      D_8031AB50[6] = 0;
      D_8031AB50[10] = 1.0f;
      D_8031AB50[14] = 0;
      D_8031AB50[3] = 0;
      D_8031AB50[7] = 0;
      D_8031AB50[11] = 0;
      D_8031AB50[15] = 1.0f;
      BrMat4Mul(D_8031AB10, D_8031AB10, D_8031AB50);
      k = D_8031AB10[0][3] + D_8031AB10[1][3] + D_8031AB10[2][3] + D_8031AB10[3][3];
      if (k != 0.0f) {
        k = 1.0f / k;
      } else {
        k = 1.0f;
      }
      D_8031AB10[0][0] *= k;
      D_8031AB10[1][0] *= k;
      D_8031AB10[2][0] *= k;
      D_8031AB10[3][0] *= k;
      D_8031AB10[0][1] *= k;
      D_8031AB10[1][1] *= k;
      D_8031AB10[2][1] *= k;
      D_8031AB10[3][1] *= k;
      if (D_8028AA60 == 0) {
        save = *gp;
        *gp = p;
        BrScissorSet(((short *)D_8031B760[i].pad2050)[0], ((short *)D_8031B760[i].pad2050)[3], ((short *)D_8031B760[i].pad2050)[2] - ((short *)D_8031B760[i].pad2050)[0], ((short *)D_8031B760[i].pad2050)[1] - ((short *)D_8031B760[i].pad2050)[3]);
        dl = D_8028A858;
        D_8028A858 = save;
      }
      for (;;) {
        if ((dl - D_8028C760) * 2 >= 0x3C9) {     /* (in the original's words, two a command) */
          break;
        }
        switch (cmd->op) {
        case GX_TRI2:                                 /* a triangle wholly off one edge goes */
          if (D_8028AA60 != 0) {
            *dl++ = *cmd++;
            break;
          }
          f = cl[cmd->x & 0x1F] & cl[cmd->y & 0x1F] & cl[cmd->z & 0x1F];
          c2 = cmd->a;
          if (f) {
            f = cl[(c2 >> 16) & 0x1F] & cl[(c2 >> 8) & 0x1F] & cl[c2 & 0x1F];
            if (f) {
              cmd++;
              break;
            }
            gSP1Triangle(dl++, (c2 >> 16) & 0xFF, (c2 >> 8) & 0xFF, c2 & 0xFF, 0);
            cmd++;
            break;
          }
          f = cl[(c2 >> 16) & 0x1F] & cl[(c2 >> 8) & 0x1F] & cl[c2 & 0x1F];
          if (f) {
            gSP1Triangle(dl++, cmd->x, cmd->y, cmd->z, 0);
            cmd++;
            break;
          }
          *dl++ = *cmd++;
          break;
        case GX_END:
          goto done;
        case GX_TRI1:
          if (D_8028AA60 != 0) {
            *dl++ = *cmd++;
            break;
          }
          f = cl[cmd->x & 0x1F] & cl[cmd->y & 0x1F] & cl[cmd->z & 0x1F];
          if (f) {
            cmd++;
            break;
          }
          *dl++ = *cmd++;
          break;
        case GX_VTX:
          c = cmd->x;
          m00 = D_8031AB10[0][0];
          m10 = D_8031AB10[1][0];
          m20 = D_8031AB10[2][0];
          m30 = D_8031AB10[3][0];
          m01 = D_8031AB10[0][1];
          m11 = D_8031AB10[1][1];
          m21 = D_8031AB10[2][1];
          m31 = D_8031AB10[3][1];
          if (dl == mark) {
            vtx = vtxBase;
            dl--;
          }
          c &= 0x3F;
          n = c;
          if (vtx + n - D_8028C768 > 1000) {
            goto next;
          }
          fl = clip;
          vtxBase = vtx;
          do {
            if (c > 32) {
              BrFatal("BAD VTX DL");
            }
          } while (0);
          src = (const Vtx *)cmd->p;
          gSPVertex(dl++, vtx, cmd->x, cmd->y);       /* the copies, at the same slots */
          cmd++;
          mark = dl;
          while (n--) {
            *vtx = *src++;
            vx = (short)BE16(vtx->v.ob[0]);
            vy = (short)BE16(vtx->v.ob[1]);
            vz = (short)BE16(vtx->v.ob[2]);
            SET16(vtx->v.tc[0], (short)(int)(vx * m00 + vy * m10 + vz * m20 + m30));
            SET16(vtx->v.tc[1], (short)(int)(vx * m01 + vy * m11 + vz * m21 + m31));
            c = (short)BE16(vtx->v.tc[0]);
            if (c < 0) {
              f = 1;
            } else if (c >= 0x400) {
              f = 2;
            } else {
              f = 0;
            }
            if ((short)BE16(vtx->v.tc[1]) < 0) {
              f |= 4;
            } else if ((short)BE16(vtx->v.tc[1]) >= 0x1000) {
              f |= 8;
            }
            *fl++ = f;
            vtx++;
          }
          break;
        default:
          cmd++;
          break;
        }
      }
    done:
      if (dl == mark) {
        vtx = vtxBase;
        dl--;
      }
    next:;
    }
      gSPEndDisplayList(dl++);
    }
    BrPerfMark(0, 0xFF, 0x80, 0x80, 0xFF);
  } else {
    {
      Gfx *g_ = D_8028A858++;

      gSPTexture(g_, 0xffff, 0xffff, 2, 0, 1);
    }
    gDPTileSync(D_8028A858++);
    gSPDisplayList(D_8028A858++, start);
    D_8028AA10 += BE16(obj->vtxs);
    D_8028AA08 += BE16(obj->tris);
    D_8028AA38 += BE16(obj->x52);
  }
  D_8028C764 = vtx;
  D_8028C75C = dl;
}



/* WHAT IT DOES: The qsort comparison the track drawer sorts with: by the
 * 16-bit key at +2, ascending. */
/* @implements 0x80234FC0 tgr BrDrawSortCmp */
int BrDrawSortCmp(BrDrawSortItem *a, BrDrawSortItem *b)
{
  if (a->key > b->key) {
    return 1;
  }
  if (a->key < b->key) {
    return -1;
  }
  return 0;
}



/* WHAT IT DOES: Set up a view's track drawing: list the grid cells the view's
 * span covers (at most 192), each with its squared distance in cells from the
 * camera, and sort them nearest first; then walk them collecting the track
 * objects to draw (the object the camera is inside first, when it shows),
 * noting where the list passes 8 cells, the close-camera range and the view
 * depth; mark the objects near the four nearest cars ahead of the camera
 * (their shadows), gather the hide flags of the objects around the camera,
 * build the reflection look-at and the light (the sun, or at night a light
 * hung in front of the car), and clamp each car's screen extent to the
 * view. */
/* @t4-pass 0x80234FF8 1 2026-10-03 compiles 116 best 689 moved 0  (tools/tgrally/n64permute.py) */
/* @t4-pass 0x80234FF8 2 2026-10-03 compiles 116 best 689 moved 0  (tools/tgrally/n64permute.py) */
/* @t3 0x80234FF8 */
/* @implements 0x80234FF8 tgr BrTrackDrawSetup */
void BrTrackDrawSetup(void)
{
  int c;
  int r;
  int n;
  int i;
  int k;
  int d;
  int dx;
  int dy;
  int near2;
  unsigned short q[2];
  unsigned short o;
  int lim;
  int slot;
  unsigned int cell;
  float dot;
  BrCar *car;
  float lx;
  float ly;
  bef_t *pos;                   /* the object's translation row: cartridge data */
  BrVec3 v;

  D_8028C76C = 0;
  n = 0;
  for (r = D_8028BD94; r <= D_8028BD9C; r++) {
    for (c = D_8034E5B0[r]; c <= D_8034E6B0[r]; c++) {
      if (n == 0xC0) {
        D_8028C76C = 1;
        goto full;
      }
      D_8035D1D0[n].col = c;
      D_8035D1D0[n].row = r;
      n++;
    }
  }
full:
  D_8035D1D0[n].col = 0xFF;
  D_8035D1D0[n].row = 0xFF;
  c = D_8028AAF4->mtx[3][0] / 32.0f;
  if (c == 64) {
    c--;
  }
  r = D_8028AAF4->mtx[3][1] / 32.0f;
  if (r == 64) {
    r--;
  }
  for (i = 0; i < n; i++) {
    dx = D_8035D1D0[i].col - c;
    dy = D_8035D1D0[i].row - r;
    D_8035D1D0[i].dist = dx * dx + dy * dy;
  }
  BrQsort(D_8035D1D0, n, 4, BrDrawSortCmp);
  BrFill64(D_80351D80, BES32(D_80025C00.nObjs), -1);
  D_8028C740 = 0;
  D_8028C778 = -1;
  D_8028C780 = -1;
  D_8028C788 = -1;
  near2 = D_8028AACC / (float)32;
  near2 -= 3;
  near2 *= near2;
  if (((BrPadRec *)TGR_PTR(unsigned int *, D_8028AAF0->pad))->ghost != 0 && D_8028AAF4 == &D_8028AAF0->cams[3]) {
    lim = 9;
  } else {
    lim = 1;
  }
  for (n = 0; (c = D_8035D1D0[n].col) != 0xFF; n++) {
    d = D_8035D1D0[n].dist;
    if (8 < d && D_8028C778 == -1) {
      D_8028C778 = D_8028C740;
    }
    if (lim < d && D_8028C788 == -1) {
      D_8028C788 = D_8028C740;
    }
    if (near2 < d && D_8028C780 == -1) {
      D_8028C780 = D_8028C740;
    }
    r = D_8035D1D0[n].row;
    if (D_8026FF64 != 0 && D_80351D80[D_8026FF64] != 0) {
      pos = BR_TRACKOBJS()[D_8026FF64].m[3];
      if (BrGridSpanHasPoint(BEF(pos[0]), BEF(pos[1]))) {
        D_80352580[D_8028C740++] = D_8026FF64;
        D_80351D80[D_8026FF64] = 0;
      }
    }
    cell = BrTrackGridCell(c, r);
    q[0] = cell & 0xffff; q[1] = cell >> 16;
    if (cell != 0) {
      while ((o = BrU16QueuePopB(q)) != 0) {
        if (D_80351D80[o] != 0 && D_8026FF64 != o) {
          D_80352580[D_8028C740++] = o;
          D_80351D80[o] = 0;
        }
      }
    }
  }
  D_8035D4FC = 0;
  for (i = 0; i < D_8028B7F4; i++) {
    if (D_80351C70[i] == 0) {
      continue;
    }
    BrVec3Sub(&D_8035D500, (BrVec3 *)D_8031B760[i].mtx0[3], (BrVec3 *)D_8028AAF4->mtx[3]);
    dot = BrVec3Dot(D_8028AAF4, &D_8035D500);
    if (dot < 2.0f) {
      continue;
    }
    slot = D_8035D4FC - 1;
    for (k = slot; k >= 0 && dot < D_8035D4D8[k]; k--) {
      D_8035D4D8[k + 1] = D_8035D4D8[k];
      D_8035D4E8[k + 1] = D_8035D4E8[k];
    }
    D_8035D4D8[k + 1] = dot;
    D_8035D4E8[k + 1] = i;
    D_8035D4FC++;
  }
  if (D_8035D4FC > 4) {
    D_8035D4FC = 4;
  }
  for (i = 0; i < D_8035D4FC; i++) {
    slot = D_8035D4E8[i];
    for (k = 0; k < D_8031B760[slot].x2044; k++) {
      D_80351D80[D_8031B760[slot].x2004[k]] |= 1 << slot;
    }
  }
  D_8028C770 = 0;
  for (k = 0; k < D_8028AB00; k++) {
    D_8028C770 |= BE16(BR_TRACKOBJS()[D_8031B248[k]].x4a);
  }
  lx = D_8028AAF4->mtx[0][0];
  ly = D_8028AAF4->mtx[0][1];
  if (lx == 0.0 && ly == 0.0) {
    lx = D_802AA00C;
  }
  D_8028C774 = tgr_addr32(BrVpAlloc());
  guLookAtReflectF((float (*)[4])D_8031AB10, TGR_PTR(void *, D_8028C774), lx * 50.0f, ly * 50.0f, 0.0f, 0, 0, 0, 0, 0, 1.0f);
  if (D_8028AA80 != 0) {
    D_8035D510.x = D_8028AAF0->mtx0[2][0] + D_8028AAF0->mtx0[0][0] * -4.0f;
    D_8035D510.y = D_8028AAF0->mtx0[2][1] + D_8028AAF0->mtx0[0][1] * -4.0f;
    D_8035D510.z = D_8028AAF0->mtx0[2][2] + D_8028AAF0->mtx0[0][2] * -4.0f;
  } else {
    D_8035D510.x = D_8031B338[0];
    D_8035D510.y = D_8031B338[1];
    D_8035D510.z = D_8031B338[2];
  }
  BrVec3Normalise(&D_8035D510);
  BrVec3ScaleBy(&D_8035D510, 120.0f);
  D_8028C6A0 = (D_8028C6A0 + 1) % 4;
  memcpy(&D_8028C640[D_8028C6A0], D_8028A9F0, 0x18);   /* six words, as they are */
  ((signed char *)D_8028C640[D_8028C6A0].l)[8] = (int)D_8035D510.x;   /* trunc.w.s then sb, as the ROM */
  ((signed char *)D_8028C640[D_8028C6A0].l)[9] = (int)D_8035D510.y;   /* trunc.w.s then sb, as the ROM */
  ((signed char *)D_8028C640[D_8028C6A0].l)[10] = (int)D_8035D510.z;   /* trunc.w.s then sb, as the ROM */
  for (i = 0; i < D_8028B7F0; i++) {
    car = TGR_PTR(BrCar *, D_803239A0[i].car);
    if (car != 0) {
      v.x = car->mtx0[3][0];
      v.y = car->mtx0[3][1];
      v.z = car->mtx0[3][2] - car->x2048;
      BrProjectExtent(&v, 8, (short *)car->pad2050, (short *)car->pad2050 + 2);
      if (((short *)car->pad2050)[0] < D_8031B2C8[D_8028AAEC].x) {
        ((short *)car->pad2050)[0] = D_8031B2C8[D_8028AAEC].x;
      }
      if (((short *)car->pad2050)[2] < D_8031B2C8[D_8028AAEC].x) {
        ((short *)car->pad2050)[2] = D_8031B2C8[D_8028AAEC].x;
      }
      if (((short *)car->pad2050)[1] < D_8031B2C8[D_8028AAEC].y) {
        ((short *)car->pad2050)[1] = D_8031B2C8[D_8028AAEC].y;
      }
      if (((short *)car->pad2050)[3] < D_8031B2C8[D_8028AAEC].y) {
        ((short *)car->pad2050)[3] = D_8031B2C8[D_8028AAEC].y;
      }
      if (D_8031B2C8[D_8028AAEC].w + D_8031B2C8[D_8028AAEC].x < ((short *)car->pad2050)[0]) {
        ((short *)car->pad2050)[0] = D_8031B2C8[D_8028AAEC].w + D_8031B2C8[D_8028AAEC].x;
      }
      if (D_8031B2C8[D_8028AAEC].w + D_8031B2C8[D_8028AAEC].x < ((short *)car->pad2050)[2]) {
        ((short *)car->pad2050)[2] = D_8031B2C8[D_8028AAEC].w + D_8031B2C8[D_8028AAEC].x;
      }
      if (D_8031B2C8[D_8028AAEC].h + D_8031B2C8[D_8028AAEC].y < ((short *)car->pad2050)[1]) {
        ((short *)car->pad2050)[1] = D_8031B2C8[D_8028AAEC].h + D_8031B2C8[D_8028AAEC].y;
      }
      if (D_8031B2C8[D_8028AAEC].h + D_8031B2C8[D_8028AAEC].y < ((short *)car->pad2050)[3]) {
        ((short *)car->pad2050)[3] = D_8031B2C8[D_8028AAEC].h + D_8031B2C8[D_8028AAEC].y;
      }
    }
  }
}


/* WHAT IT DOES: Draw the track's objects for one view, in two passes (the
 * near objects first, then those kept back).  The first pass culls the list
 * and sets which object flags are skipped for the weather and time of day;
 * both set up the RSP (viewport, lights, fog, render mode) and then, for each
 * object in the list: skip it if hidden or selected away, give it its own
 * matrix (a billboard-scaled one built here for objects flagged 0x2000,
 * clamped into the fixed-point range with a debug dump when it overflows),
 * switch the lighting, texture and fog state its flags ask for, draw it, and
 * undo those state changes.  (The box reaches it in one-player races in
 * clear weather: the split-screen settings, the fixed-point overflow and the
 * weather-dependent flag paths are not run yet.)  PC twin: BrSceneDlBuild.
 * Source facts: the billboard arm reaches the view matrix through a pointer
 * set at its top (mm), so its reads are variables that uopt keeps in five
 * stack homes and reloads the rest, one lui each.  uopt merges float
 * constants by their spelling: hi starts at 0.0f, lo at 0.f, s is tested
 * against 0, and the scan's first pair compares against .0f, so only that
 * pair shares a register.  The else arm's matrix packet goes through the
 * function's Gfx pointer g and writes (unsigned int)mtx - 0x80000000; with
 * that the restore block's light colours load D_8028AB58 with a lui each and
 * the frame is the declaration order.  Japan drops the overflow dump, and
 * its frame homes mtx directly below billboard. */
/* @implements 0x80235BAC tgr BrTrackDraw */
void BrTrackDraw(int pass)
{
  extern float D_8035D51C;
  extern int D_8035D520;
  int clear;
  int split;
  int last;
  int i;
  unsigned short obj;
  int billboard;
#if TGR_REGION_JPN
  BrMtx *mtx;
  int fl;
  BrTrackObj *o;
#else
  int fl;
  BrTrackObj *o;
  BrMtx *mtx;
#endif
  int j;
  Gfx *g;
  float om[4][4];                /* an object's matrix, natively */

  billboard = 0;
  clear = D_8028AA80 == 0 && D_8028AA8C == 0;
  if (pass == 0) {
    BrTrackDrawSetup();
    split = D_8028C744 = D_8028C740;
    last = D_8028C748 = -1;
    D_8035D51C = BrMat4MaxAbs(D_8031AA50);
    D_8035D520 = 0;
    if (clear) {
      D_8035D520 = 0x800;
    }
    if (D_8026FF18 != 1 && (D_8026FF18 != 5 || D_8031C5BC->round != 0)) {
      D_8035D520 |= 0x4000;
    }
    if (D_8028AA78 != 0 && (D_8028AA84 != 0 || D_8028AA8C != 0 || D_8028AA80 != 0)
        && D_8028B940 != 2 && D_8028B940 != 7) {
      D_8035D520 |= 0x20;
    }
    D_8028C784 = 0x1000;
    D_8028C77C = 0x1000;
    D_8028C78C = 0x1000;
  }
  BrPerfMark(0, 0xFF, 0x80, 0x80, 0xFF);
  if (D_8028AA78 != 0) {
    D_8028C74C = 0xC8000000;
    D_8028C750 = 0x112038;
  } else {
    D_8028C74C = 0x0C080000;
    D_8028C750 = 0x112038;
  }
  gSPMatrix(D_8028A858++, D_8028A878, 3);
  {
    Gfx *g_ = D_8028A858++;

    gSPMatrix(g_, TGR_VA(0028A8C0), 6);
  }
  gDPNoOp(D_8028A858++);
  gSPLookAtX(D_8028A858++, D_8028C774);
  gSPLookAtY(D_8028A858++, D_8028C774 + 0x10);
  gSPNumLights(D_8028A858++, 1);
  gSPLight(D_8028A858++, &D_8028C640[D_8028C6A0].l, 1);
  gSPLight(D_8028A858++, &D_8028C640[D_8028C6A0], 2);
  gSPLightColorCopy(D_8028A858++, 1, 0, D_8028AB58);
  gSPLightColorCopy(D_8028A858++, 1, 4, D_8028AB58);
  gSPLightColorCopy(D_8028A858++, 2, 0, D_8028AB5C);
  gSPLightColorCopy(D_8028A858++, 2, 4, D_8028AB5C);
  gDPPipeSync(D_8028A858++);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 19, 1, 0x80000);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 9, 3, 0xc00);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 8, 1, 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_L, 0, 2, 1);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 6, 2, D_8028A8A0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 4, 2, D_8028A89C);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 20, 2, 0);
  gDPSetBlendColorRGBA(D_8028A858++, 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 20, 2, 0x100000);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_L, 3, 29, D_8028C74C | D_8028C750);
  gDPSetCombine(D_8028A858++, 0x26a004, 0x1ffc93f8);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 17, 2, 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 16, 1, D_8028AA44 != 0 ? 0x10000 : 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 14, 2, 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 12, 2, D_8028A898);
  gDPNoOp(D_8028A858++);
  {
    Gfx *g_ = D_8028A858++;

    gSPClearGeometryMode(g_, 0x853200);
  }
  gSPSetGeometryMode(D_8028A858++, (D_8028AA78 != 0 ? 0x10000 : 0) | ((D_8028AA48 != 0 ? 0x200 : 0) | ((D_8028A8AC ^ D_8028A8A8 ? 0x1000 : 0x2000) | 0xA0005)));
  BrViewportApply();
  gSPMatrix(D_8028A858++, D_8028A878, 3);
  gDPNoOp(D_8028A858++);
  gSPMatrix(D_8028A858++, TGR_VA(0028A8C0), 6);
  gSPNumLights(D_8028A858++, 1);
  gSPLight(D_8028A858++, &D_8028C640[D_8028C6A0].l, 1);
  gSPLight(D_8028A858++, &D_8028C640[D_8028C6A0], 2);
  gSPLightColorCopy(D_8028A858++, 1, 0, D_8028AB58);
  gSPLightColorCopy(D_8028A858++, 1, 4, D_8028AB58);
  gSPLightColorCopy(D_8028A858++, 2, 0, D_8028AB5C);
  gSPLightColorCopy(D_8028A858++, 2, 4, D_8028AB5C);
  BrFogSetup();
  BrFogSetup();
  gDPSetBlendColorRGBA(D_8028A858++, 0);
  {
    Gfx *g_ = D_8028A858++;

    gSPClearGeometryMode(g_, 0x53200);
  }
  gSPSetGeometryMode(D_8028A858++, (D_8028AA78 != 0 ? 0x10000 : 0) | ((D_8028AA48 != 0 ? 0x200 : 0) | ((D_8028A8AC ^ D_8028A8A8 ? 0x1000 : 0x2000) | 0xA0005)));
  gDPPipeSync(D_8028A858++);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 20, 2, 0x100000);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_L, 3, 29, D_8028C74C | D_8028C750);
  gDPSetCombine(D_8028A858++, 0x26a004, 0x1ffc93f8);
  {
    Gfx *g_ = D_8028A858++;

    gDPSetPrimColorRGBA(g_, 0x17, 0, 0xff0000ff);
  }
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 17, 2, 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 16, 1, D_8028AA44 != 0 ? 0x10000 : 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 14, 2, 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 12, 2, D_8028A898);
  if (D_8028AB0C == 1) {
    gDPNoOp(D_8028A858++);
    gDPNoOp(D_8028A858++);
    gDPNoOp(D_8028A858++);
    gDPNoOp(D_8028A858++);
  } else {
    gDPNoOp(D_8028A858++);
    gDPNoOp(D_8028A858++);
    gDPNoOp(D_8028A858++);
    gDPNoOp(D_8028A858++);
  }
  gSPTexture(D_8028A858++, 0xffff, 0xffff, 2, 0, 1);
  gSPClearGeometryMode(D_8028A858++, 0xc0000);
  gDPTileSync(D_8028A858++);
  gDPSetTile(D_8028A858++, 0, 2, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0);
  gDPSetTile(D_8028A858++, 0, 0, 0, 0x1f0, 6, 0, 0, 0, 0, 0, 0, 0);
  gDPSetTile(D_8028A858++, 0, 0, 0, 0x100, 5, 0, 0, 0, 0, 0, 0, 0);
  if (pass != 0) {
    last = D_8028C748;
    i = split = D_8028C744;
    D_8028C740 = i + last + 1;
  } else {
    BrObjSelCycle();
    i = 0;
  }
  for (; i < D_8028C740; i++) {
    if (i == D_8028C778 || i == D_8028C780) {
      if (D_8028AB0C == 1) {
        gDPNoOp(D_8028A858++);
        gDPNoOp(D_8028A858++);
        gDPNoOp(D_8028A858++);
        gDPNoOp(D_8028A858++);
      } else {
        gDPNoOp(D_8028A858++);
        gDPNoOp(D_8028A858++);
        gDPNoOp(D_8028A858++);
        gDPNoOp(D_8028A858++);
      }
      if (i == D_8028C780) {
        gSPSetGeometryMode(D_8028A858++, 0x800000);
      }
    }
    if (i < split) {
      /* the first pass: an object flagged 8 is kept back for the second */
      obj = D_80352580[i];
      o = &BR_TRACKOBJS()[obj];
      if ((BE16(o->hide) & D_8028C770) || (D_8028C758 != 0 && D_8028C754 == obj)) {
        continue;
      }
      fl = BE16(o->flags);
      if (fl & D_8035D520) {
        continue;
      }
      if (fl & 8) {
        if (D_8028C78C == 0x1000 && D_8028C788 < i) {
          D_8028C78C = last + 1;
        }
        D_80352580[++last] = obj;
        continue;
      }
    } else {
      obj = D_80352580[last - i + split];
      o = &BR_TRACKOBJS()[obj];
      fl = BE16(o->flags);
    }
    if (fl & 0x2000) {
      float s;
      float (*mm)[4];
      float hi;
      float lo;
      /* a billboard: the view's rotation scaled to the object's size, the
       * whole matrix brought back into the fixed-point range */
      mm = (float (*)[4])D_8031AA50;   /* the view; the ROM's mm[3] is D_8031AB10, the next symbol */
      hi = 0.0f;
      lo = 0.f;
      if (!billboard) {
        gSPMatrix(D_8028A858++, TGR_VA(0028A8C0), 2);
        billboard = 1;
      }
      s = BEF(o->m[0][0]) * D_8035D51C + 0.375f;
      if (s == 0) {
        s = BEF(o->m[0][0]) * (1.1 * D_8035D51C) + 0.375;
      }
      s = 1.99975586f / s;
      D_8031AB10[3][0] = ((BEF(o->m[3][0]) * mm[0][0] + BEF(o->m[3][1]) * mm[1][0] + BEF(o->m[3][2]) * mm[2][0]) + BEF(o->m[3][3]) * mm[3][0]) * s;
      D_8031AB10[3][1] = ((BEF(o->m[3][0]) * mm[0][1] + BEF(o->m[3][1]) * mm[1][1] + BEF(o->m[3][2]) * mm[2][1]) + BEF(o->m[3][3]) * mm[3][1]) * s;
      D_8031AB10[3][2] = ((BEF(o->m[3][0]) * mm[0][2] + BEF(o->m[3][1]) * mm[1][2] + BEF(o->m[3][2]) * mm[2][2]) + BEF(o->m[3][3]) * mm[3][2]) * s;
      D_8031AB10[3][3] = ((BEF(o->m[3][0]) * mm[0][3] + BEF(o->m[3][1]) * mm[1][3] + BEF(o->m[3][2]) * mm[2][3]) + BEF(o->m[3][3]) * mm[3][3]) * s;
      s *= BEF(o->m[0][0]);
      D_8031AB10[0][0] = mm[0][0] * s;
      D_8031AB10[0][1] = mm[0][1] * s;
      D_8031AB10[0][2] = mm[0][2] * s;
      D_8031AB10[0][3] = mm[0][3] * s;
      D_8031AB10[1][0] = mm[1][0] * s;
      D_8031AB10[1][1] = mm[1][1] * s;
      D_8031AB10[1][2] = mm[1][2] * s;
      D_8031AB10[1][3] = mm[1][3] * s;
      D_8031AB10[2][0] = mm[2][0] * s;
      D_8031AB10[2][1] = mm[2][1] * s;
      D_8031AB10[2][2] = mm[2][2] * s;
      D_8031AB10[2][3] = mm[2][3] * s;
      mtx = BrMtxAlloc();
      /* the translation row's extremes (hi >= 0 >= lo) */
      if (D_8031AB10[3][0] >= .0f) {
        hi = D_8031AB10[3][0];
      }
      if (D_8031AB10[3][0] <= .0f) {
        lo = D_8031AB10[3][0];
      }
      if (hi <= D_8031AB10[3][1]) {
        hi = D_8031AB10[3][1];
      }
      if (D_8031AB10[3][1] <= lo) {
        lo = D_8031AB10[3][1];
      }
      if (hi <= D_8031AB10[3][2]) {
        hi = D_8031AB10[3][2];
      }
      if (D_8031AB10[3][2] <= lo) {
        lo = D_8031AB10[3][2];
      }
      if (hi <= D_8031AB10[3][3]) {
        hi = D_8031AB10[3][3];
      }
      if (D_8031AB10[3][3] <= lo) {
        lo = D_8031AB10[3][3];
      }
      if (32767.0 < hi || lo < -32767.0) {
#if !TGR_REGION_JPN
        if (i == 1) {
          tgr_print("Bad Final Matrix: in=%d (%s), s=%f\n-------------\n%f %f %f %f\n%f %f %f %f\n%f %f %f %f\n%f %f %f %f\n-------------\n%f %f %f %f\n%f %f %f %f\n%f %f %f %f\n%f %f %f %f\n-------------\n%f %f %f %f\n%f %f %f %f\n%f %f %f %f\n%f %f %f %f\n-------------\n",
                       obj, BE32(D_80025C00.names) == 0 ? "???" : BEPTR(char *, BEPTR(be32_t *, D_80025C00.names)[obj]), s,
                       BEF(o->m[0][0]), BEF(o->m[0][1]), BEF(o->m[0][2]), BEF(o->m[0][3]),
                       BEF(o->m[1][0]), BEF(o->m[1][1]), BEF(o->m[1][2]), BEF(o->m[1][3]),
                       BEF(o->m[2][0]), BEF(o->m[2][1]), BEF(o->m[2][2]), BEF(o->m[2][3]),
                       BEF(o->m[3][0]), BEF(o->m[3][1]), BEF(o->m[3][2]), BEF(o->m[3][3]),
                       mm[0][0], mm[0][1], mm[0][2], mm[0][3],
                       mm[1][0], mm[1][1], mm[1][2], mm[1][3],
                       mm[2][0], mm[2][1], mm[2][2], mm[2][3],
                       mm[3][0], mm[3][1], mm[3][2], mm[3][3],
                       D_8031AB10[0][0], D_8031AB10[0][1], D_8031AB10[0][2], D_8031AB10[0][3],
                       D_8031AB10[1][0], D_8031AB10[1][1], D_8031AB10[1][2], D_8031AB10[1][3],
                       D_8031AB10[2][0], D_8031AB10[2][1], D_8031AB10[2][2], D_8031AB10[2][3],
                       D_8031AB10[3][0], D_8031AB10[3][1], D_8031AB10[3][2], D_8031AB10[3][3]);
        }
#endif
        if (-lo < hi) {
          s = 32767.0f / hi;
        } else {
          s = -32767.0f / lo;
        }
        D_8031AB10[0][0] *= s;
        D_8031AB10[0][1] *= s;
        D_8031AB10[0][2] *= s;
        D_8031AB10[0][3] *= s;
        D_8031AB10[1][0] *= s;
        D_8031AB10[1][1] *= s;
        D_8031AB10[1][2] *= s;
        D_8031AB10[1][3] *= s;
        D_8031AB10[2][0] *= s;
        D_8031AB10[2][1] *= s;
        D_8031AB10[2][2] *= s;
        D_8031AB10[2][3] *= s;
        D_8031AB10[3][0] *= s;
        D_8031AB10[3][1] *= s;
        D_8031AB10[3][2] *= s;
        D_8031AB10[3][3] *= s;
      }
      guMtxF2L(D_8031AB10, mtx);
      gSPForceMatrixQuarter(D_8028A858++, 0x9e, mtx);
      gSPForceMatrixQuarter(D_8028A858++, 0x98, (const char *)mtx + 0x10);
      gSPForceMatrixQuarter(D_8028A858++, 0x9a, (const char *)mtx + 0x20);
      gSPForceMatrixQuarter(D_8028A858++, 0x9c, (const char *)mtx + 0x30);
    } else {
      billboard = 0;
      mtx = BrMtxAlloc();
      br_mat4_from(om, (const bef_t (*)[4])o->m);   /* the cartridge's matrix, natively */
      guMtxF2L(&om[0][0], mtx);
      g = D_8028A858++;
      gSPMatrix(g, mtx, 2);
    }
    /* the state the object's flags ask for */
    fl = BE16(o->flags);
    if (fl & 0x4A4) {
      if (fl & 0x400) {
        if (D_8028AA80 != 0 && (fl & 0x100)) {
          gSPLightColorCopy(D_8028A858++, 1, 0, (D_8028AB58 >> 1) & 0x7F7F7F00);
          gSPLightColorCopy(D_8028A858++, 1, 4, (D_8028AB58 >> 1) & 0x7F7F7F00);
          gSPLightColorCopy(D_8028A858++, 2, 0, D_8031B360[BE16(o->flags) & 3]);
          gSPLightColorCopy(D_8028A858++, 2, 4, D_8031B360[BE16(o->flags) & 3]);
          fl = BE16(o->flags);
        } else {
          {
            Gfx *g_ = D_8028A858++;

            gSPLightColorCopy(g_, 1, 0, 0);
          }
          {
            Gfx *g_ = D_8028A858++;

            gSPLightColorCopy(g_, 1, 4, 0);
          }
          gSPLightColorCopy(D_8028A858++, 2, 0, D_8031B360[BE16(o->flags) & 3]);
          gSPLightColorCopy(D_8028A858++, 2, 4, D_8031B360[BE16(o->flags) & 3]);
          fl = BE16(o->flags);
        }
      }
      if (fl & 4) {
        gSPClearGeometryMode(D_8028A858++, 0x3000);
        fl = BE16(o->flags);
      }
      if ((fl & 0x20) && D_8028AA78 != 0 && D_8028AA80 == 0 && D_8028AA84 == 0
          && D_8028AA8C == 0) {
        gSPClearGeometryMode(D_8028A858++, 0x10000);
        fl = BE16(o->flags);
      }
      if ((fl & 0x80) && D_8028AA48 != 0) {
        gSPClearGeometryMode(D_8028A858++, 0x200);
      }
    }
    if (D_8028C788 < i && i < D_8028C78C) {
      gSPTexture(D_8028A858++, 0xffff, 0xffff, 2, 0, 1);
      gDPTileSync(D_8028A858++);
      gSPDisplayList(D_8028A858++, BE32(o->dl));
      D_8028AA10 += BES16(o->vtxs);
      D_8028AA08 += BES16(o->tris);
      D_8028AA38 += BES16(o->x52);
    } else {
      BrTrackShadowDraw(obj, D_80351D80[obj], pass);
    }
    fl = BE16(o->flags);
    if (fl & 0x4A4) {
      if ((fl & 0x80) && D_8028AA48 != 0) {
        gSPSetGeometryMode(D_8028A858++, 0x200);
        fl = BE16(o->flags);
      }
      if (fl & 0x400) {
        gSPLightColorCopy(D_8028A858++, 1, 0, D_8028AB58);
        gSPLightColorCopy(D_8028A858++, 1, 4, D_8028AB58);
        gSPLightColorCopy(D_8028A858++, 2, 0, D_8028AB5C);
        gSPLightColorCopy(D_8028A858++, 2, 4, D_8028AB5C);
        fl = BE16(o->flags);
      }
      if (fl & 4) {
        gSPSetGeometryMode(D_8028A858++, D_8028A8AC ^ D_8028A8A8 ? 0x1000 : 0x2000);
      }
      if (D_8028AA78 != 0 && D_8028AA80 == 0 && D_8028AA84 == 0 && D_8028AA8C == 0
          && (BES16(o->flags) & 0x20)) {
        gSPSetGeometryMode(D_8028A858++, 0x10000);
      }
    }
  }
  if (pass == 0) {
    if (D_8028C78C == 0x1000) {
      D_8028C78C = last;
    }
    D_8028C78C = last - D_8028C78C + split;
  }
  gSPMatrix(D_8028A858++, TGR_VA(0028A8C0), 2);
  gSPClearGeometryMode(D_8028A858++, 0x10000);
  gDPPipeSync(D_8028A858++);
  BrPerfMark(0, 0, 0xB4, 0, 0xFF);
  D_8028C748 = last;
}
