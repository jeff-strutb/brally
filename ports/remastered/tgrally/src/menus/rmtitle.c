/* rmtitle.c (port): the start screen's logos as Top Gear Rally Remastered has
 * them: the three games side by side, Top Gear Rally's Japanese logo, its USA
 * logo, Boss Rally's.  Japan's and Boss Rally's pictures are drawn 100 wide;
 * the USA logo between them as high as Boss Rally's, with a gap either side.
 *
 *   Japan  the Japanese cartridge's title picture (400 x 300, 8-bit colour-
 *          indexed, its palette), carried in this library's extras
 *          (ports/remastered/tools/regionextras.py, ROM 0x880000), converted
 *          into the pack when the game is built (rm_conv_title)
 *   USA    the cartridge's own title card (credits.c, BrIntroScreen): its four
 *          models (the backdrop with RALLY cut out of it, the checks behind the
 *          cut, the gold outline and the chrome of TOP GEAR) flying in as
 *          ever, the whole scaled to its height in the row's middle
 *          (rm_title_group_begin), clipped to the logo's own box so its
 *          backdrop is no larger than the letters
 *   Boss Rally  the disc's title picture above its copyright line
 *          (ports/remastered/platform/brlogo.c), read when the screen is loaded
 *          (the disc's, not the cartridge's: native colours)
 *
 * The row is wider than the 4:3 screen (about 350 of its 320), so the two
 * pictures reach into a wide window's sides: they are drawn as flat 3D quads
 * in the screen's camera, which the port shows past the 4:3 edges, not as the
 * game's 2D pictures (a texture rectangle cannot start left of the screen).
 * They come on as the USA logo lands (its last piece in place, 16.2 s into
 * the sequence).  Boss Rally's is kept in a buffer of this file's own.  The screen
 * behind is black: the title card's own backdrop shrinks with its logo. */
#include <stdlib.h>
#include "tgr/common.h"
#include "tgr/romimage.h"
#include "tgr/gbi.h"
#include "tgr/load.h"
#include "tgr_image.h"
#include "../../platform/os/pack.h"

/* -- declarations -- */
extern Gfx *D_8028A858;
extern float D_8031AB10[4][4];
void BrScissorSet(int x, int y, int w, int h);
Mtx *BrMtxAlloc(void);
void guTranslateF(float mf[4][4], float x, float y, float z);
void guScaleF(float mf[4][4], float x, float y, float z);
void guMtxCatF(float m[4][4], float n[4][4], float r[4][4]);
void guMtxF2L(float mf[4][4], Mtx *m);
int rm_br_logo(unsigned char *out, int max_bytes, int *w, int *h);   /* the app's (platform/brlogo.c): native colours, the foot first */
void rm_sign_logo_jpn(const unsigned char *ci, const unsigned int *pal, int w, int h);   /* the app's (platform/signlogos.c): Japan's logo for Boss Rally's signs */
/* -- end declarations -- */

#define JPN_BYTES 0x20000               /* room for Japan's picture as the cartridge has it (the builder's) */
#define BR_TEXELS 0x40000               /* room for Boss Rally's picture */
#define QUAD_VTX 4096
#define EXTRAS_LOGO 0x880000u           /* Japan's picture in this library's extras (and its file in the pack) */

#define SIDE_W 100                      /* a side picture's width, of the 320-wide screen */
#define GAP 10                          /* between two logos */
#define MID_Y 112                       /* the logos' middle, down the screen */
#define SUB 16                          /* a quad's corner in 1/16ths of the screen's units */
#define PLANE_Z (-100)                  /* the screen's plane in the intro's model space: its
                                           camera (BrScreenCameraSet) at z 290 sees z 0 a unit
                                           to a unit, and the intro moves its models 100 nearer */

/* the USA title card's own box (its letters, as the cartridge places them, in
   the 320 x 240 screen) */
#define USA_X0 17
#define USA_X1 307
#define USA_Y0 80
#define USA_Y1 152

extern int D_8028A898;                  /* the texture filter mode */
void BrTexSizeBits(unsigned int v, int *mask, int *bits);
#define TXL2WORDS(txls, b_txl)  MAX(1, ((txls) * (b_txl) / 8))
#define CALC_DXT(width, b_txl)  (((1 << 11) + TXL2WORDS(width, b_txl) - 1) / (unsigned)TXL2WORDS(width, b_txl))

/* a picture's quads: one a strip of rows (as many as the texture memory holds,
   one more loaded for the filter), its four corners in s_vtx */
typedef struct {
  const TgrImage *tex;                  /* its pixels, native: the pack's (Japan's) or this file's (Boss Rally's) */
  int w, h;
  int fmt, siz;                         /* the layout its strips are cut by: 2, 1 colour-indexed; 0, 2 RGBA */
  int have;
  Vtx *vtx;                             /* its corners: four a strip */
  int lines;                            /* rows a strip */
} Side;

/* Japan's picture as the builder made it: the pack's TGR_PK(TGR_PK_FRONT, EXTRAS_LOGO).  The
 * USA library alone carries it (the Japan library's extras have none: have is 0) */
typedef struct RmLogo {
  int have;
  int w, h;
  TgrImage *img;                        /* colour-indexed, its palette its own (img->pal) */
} RmLogo;

static Side s_jpn, s_br;
static uint32_t s_br_px[BR_TEXELS];     /* Boss Rally's: RGBA, the foot first */
static TgrImage s_br_img;
static Vtx s_vtx[QUAD_VTX];
static float s_h = 39.0f;               /* the USA logo's height: Boss Rally's */
#define USA_SCALE (s_h / (USA_Y1 - USA_Y0))

static unsigned int rd32(const unsigned char *b) { return (unsigned int)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; }

static int bpp(const Side *im) { return im->siz == 1 ? 1 : 2; }
static int line_bytes(const Side *im) { return (im->w * bpp(im) + 7) / 8 * 8; }

/* WHAT IT DOES: (The builder's.)  Japan's title picture, from this library's extras: the
 * picture colour-indexed 8 bits a texel and its palette (RGBA 5551), converted to a native
 * image with its own palette. */
void rm_conv_title(void)
{
  unsigned char h[16];
  RmLogo *lg;

  tgr_pack_begin(TGR_PK(TGR_PK_FRONT, EXTRAS_LOGO));
  tgr_image_scope();
  lg = (RmLogo *)tgr_pack_alloc(sizeof *lg);
  BrRomRead(h, EXTRAS_LOGO, sizeof h);
  if (!memcmp(h, "LOGO", 4) && (h[4] << 8 | h[5]) * (h[6] << 8 | h[7]) <= JPN_BYTES) {
    int w = h[4] << 8 | h[5], hh = h[6] << 8 | h[7];
    unsigned char *px = (unsigned char *)calloc(1, JPN_BYTES);
    unsigned char pal[512];

    BrRomUnpack(px, 0x800000u + rd32(h + 8), 0);
    BrRomUnpack(pal, 0x800000u + rd32(h + 12), 0);
    lg->w = w;
    lg->h = hh;
    lg->img = tgr_image_n64(G_IM_FMT_CI, 1, w, hh, (w + 7) / 8 * 8, 0, px, tgr_palette_n64(pal, 256));
    lg->have = lg->img != NULL;
    free(px);
  }
  tgr_pack_end(lg);
}

/* the picture's quads, its box at (x, y) w by h on the screen: the screen's
   plane (PLANE_Z), x right and y up from the middle (as the card's models are
   placed), in 1/SUB units; each strip's rows up from its foot in t (the
   picture is kept foot first); the next free place */
static Vtx *quads(Side *sd, Vtx *at, float x, float y, float w, float h)
{
  float px = h / sd->h, bot = y + h;
  int row, n, k = 0;

  sd->lines = (sd->fmt == 2 ? 0x800 : 0x1000) / line_bytes(sd) - 1;
  sd->vtx = at;
  for (row = 0; row < sd->h; row += n, k++) {
    Vtx *v = at + 4 * k;
    float yb = bot - row * px, yt;
    int c, xs[4], ys[4], ss[4], ts[4];

    n = sd->h - row < sd->lines ? sd->h - row : sd->lines;
    yt = bot - (row + n) * px;
    xs[0] = xs[3] = (int)((x - 160.0f) * SUB);         /* foot left, foot right, top right, top left */
    xs[1] = xs[2] = (int)((x + w - 160.0f) * SUB);
    ys[0] = ys[1] = (int)((120.0f - yb) * SUB);
    ys[2] = ys[3] = (int)((120.0f - yt) * SUB);
    ss[0] = ss[3] = 0;
    ss[1] = ss[2] = sd->w << 5;
    ts[0] = ts[1] = 0;
    ts[2] = ts[3] = n << 5;
    for (c = 0; c < 4; c++) {
      v[c].ob[0] = (short)xs[c];
      v[c].ob[1] = (short)ys[c];
      v[c].ob[2] = (short)(PLANE_Z * SUB);
      v[c].flag = 0;
      v[c].tc[0] = (short)ss[c];
      v[c].tc[1] = (short)ts[c];
      v[c].cn[0] = v[c].cn[1] = v[c].cn[2] = v[c].cn[3] = 0xFF;
    }
  }
  return at + 4 * k;
}

/* the pictures and their quads (the start screen's first frame): Japan's from the pack, Boss
 * Rally's read from the disc */
void rm_title_load(void)
{
  const RmLogo *lg = (const RmLogo *)tgr_pack_root(TGR_PK(TGR_PK_FRONT, EXTRAS_LOGO));
  Vtx *vt = s_vtx;
  float usa_w, jh, bh;
  int w, hh;

  s_jpn.have = s_br.have = 0;
  if (lg != NULL && lg->have) {
    s_jpn.w = lg->w;
    s_jpn.h = lg->h;
    s_jpn.fmt = 2;                      /* colour-indexed */
    s_jpn.siz = 1;                      /* 8 bits */
    s_jpn.tex = lg->img;
    rm_sign_logo_jpn(lg->img->idx, lg->img->pal->c, s_jpn.w, s_jpn.h);
    s_jpn.have = 1;
  }
  if (rm_br_logo((unsigned char *)s_br_px, (int)sizeof s_br_px, &w, &hh)) {
    s_br_img.w = w;
    s_br_img.h = hh;
    s_br_img.indexed = 0;
    s_br_img.rgba = s_br_px;
    s_br_img.gen++;                     /* (the drawer builds it again) */
    s_br.w = w;
    s_br.h = hh;
    s_br.fmt = 0;                       /* RGBA */
    s_br.siz = 2;                       /* 16 bits a texel, as the strips are cut */
    s_br.tex = &s_br_img;
    s_br.have = 1;
  }
  bh = s_br.have ? (float)SIDE_W * s_br.h / s_br.w : 39.0f;
  s_h = bh;
  usa_w = s_h * (USA_X1 - USA_X0) / (USA_Y1 - USA_Y0);
  if (s_jpn.have) {
    jh = (float)SIDE_W * s_jpn.h / s_jpn.w;
    vt = quads(&s_jpn, vt, 160.0f - usa_w * 0.5f - GAP - SIDE_W, MID_Y - jh * 0.5f, SIDE_W, jh);
  }
  if (s_br.have) {
    vt = quads(&s_br, vt, 160.0f + usa_w * 0.5f + GAP, MID_Y - bh * 0.5f, SIDE_W, bh);
  }
}

/* the USA logo's place: its box s_h high, its middle at (160, MID_Y) (the
   screen's camera: x right and y up from the middle, as the card's models are
   placed) */
void rm_title_scissor(int x, int y, int w, int h);

void rm_title_group_begin(void)
{
  Mtx *mtx = BrMtxAlloc();
  float t[4][4];
  float cx = (USA_X0 + USA_X1) * 0.5f - 160.0f, cy = 120.0f - (USA_Y0 + USA_Y1) * 0.5f;

  guScaleF(D_8031AB10, USA_SCALE, USA_SCALE, USA_SCALE);
  guTranslateF(t, -cx * USA_SCALE, (120.0f - MID_Y) - cy * USA_SCALE, 0.0f);
  guMtxCatF(D_8031AB10, t, D_8031AB10);
  guMtxF2L(D_8031AB10, mtx);
  gSPMatrix(D_8028A858++, mtx, G_MTX_MODELVIEW | G_MTX_MUL | G_MTX_PUSH);
  rm_title_scissor(USA_X0, USA_Y0, USA_X1 - USA_X0, USA_Y1 - USA_Y0);
}

void rm_title_group_end(void)
{
  gSPPopMatrix(D_8028A858++, 0);
  BrScissorSet(0, 0, 320, 240);
}

/* a scissor the title card sets, in its own (whole-size) screen: where it is
   with the card s_h high, its box's middle at (160, MID_Y) */
void rm_title_scissor(int x, int y, int w, int h)
{
  float cx = (USA_X0 + USA_X1) * 0.5f, cy = (USA_Y0 + USA_Y1) * 0.5f;
  float x0 = 160.0f + (x - cx) * USA_SCALE, x1 = 160.0f + (x + w - cx) * USA_SCALE;
  float y0 = MID_Y + (y - cy) * USA_SCALE, y1 = MID_Y + (y + h - cy) * USA_SCALE;

  BrScissorSet((int)x0, (int)y0, (int)(x1 - x0 + 0.5f), (int)(y1 - y0 + 0.5f));
}

/* a picture's quads in its own colours (BrRomImageDraw's mode 0 combiner and
   blender), each strip loaded as BrRomImageDraw loads one, flat (no light,
   depth or culling) under a 1/SUB scale */
static void side_draw(const Side *sd)
{
  int bitsS, bitsT, maskS, maskT, row, n, k = 0;
  Mtx *mtx = BrMtxAlloc();

  BrTexSizeBits(sd->w, &maskS, &bitsS);
  BrTexSizeBits(sd->h, &maskT, &bitsT);
  guScaleF(D_8031AB10, 1.0f / SUB, 1.0f / SUB, 1.0f / SUB);
  guMtxF2L(D_8031AB10, mtx);
  gSPMatrix(D_8028A858++, mtx, G_MTX_MODELVIEW | G_MTX_MUL | G_MTX_PUSH);
  gDPPipeSync(D_8028A858++);
  gDPSetCycleType(D_8028A858++, G_CYC_1CYCLE);
  gSPTexture(D_8028A858++, 0xFFFF, 0xFFFF, 0, 0, 1);
  gSPClearGeometryMode(D_8028A858++, 0xF3205);           /* depth, culling, fog, light, texture generation */
  gSPSetGeometryMode(D_8028A858++, 0x4);                 /* shade (white) */
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 12, 2, D_8028A898);
  gDPSetCombine(D_8028A858++, 0xffffff, 0xfffcf279);
  gDPSetRenderMode(D_8028A858++, 0x00504240, 0);
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 14, 2, sd->fmt == 2 ? 0x8000 : 0);
  for (row = 0; row < sd->h; row += n, k++) {
    n = sd->h - row < sd->lines ? sd->h - row : sd->lines;
    /* the strip, and the row above it for the filter: the next strip's first,
       or (the last strip) none, clamped to its own top row */
    gxBindTexture(D_8028A858++, 0, sd->tex, 0, row, 0, GX_TX_CLAMP, GX_TX_CLAMP, bitsS, bitsT, 0, 0, 0, 0, sd->w,
                  row + n < sd->h ? n + 1 : n);
    gSPVertex(D_8028A858++, sd->vtx + 4 * k, 4, 0);   /* the strip's four corners */
    gSP2Triangles(D_8028A858++, 0, 1, 2, 0, 0, 2, 3, 0);
  }
  gDPPipeSync(D_8028A858++);
  gSPPopMatrix(D_8028A858++, 0);
}

/* the two pictures either side, from when `on` (the USA logo has landed) */
void rm_title_logos(int on)
{
  if (!on) {
    return;
  }
  if (s_jpn.have) {
    side_draw(&s_jpn);              /* its 256 colours are its own */
  }
  if (s_br.have) {
    side_draw(&s_br);
  }
}
