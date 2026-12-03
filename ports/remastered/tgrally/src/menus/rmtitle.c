/* rmtitle.c (port): the start screen's logos as Top Gear Rally Remastered has
 * them: the three games side by side, Top Gear Rally's Japanese logo, its USA
 * logo, Boss Rally's.  Japan's and Boss Rally's pictures are drawn 100 wide;
 * the USA logo between them as high as Boss Rally's, with a gap either side.
 *
 *   Japan  the Japanese cartridge's title picture (400 x 300, 8-bit colour-
 *          indexed, its palette), carried in this library's extras
 *          (ports/remastered/tools/regionextras.py, ROM 0x880000)
 *   USA    the cartridge's own title card (credits.c, BrIntroScreen): its four
 *          models (the backdrop with RALLY cut out of it, the checks behind the
 *          cut, the gold outline and the chrome of TOP GEAR) flying in as
 *          ever, the whole scaled to its height in the row's middle
 *          (rm_title_group_begin), clipped to the logo's own box so its
 *          backdrop is no larger than the letters
 *   Boss Rally  the disc's title picture above its copyright line
 *          (ports/remastered/platform/brlogo.c), read when the screen is loaded
 *
 * The row is wider than the 4:3 screen (about 350 of its 320), so the two
 * pictures reach into a wide window's sides: they are drawn as flat 3D quads
 * in the screen's camera, which the port shows past the 4:3 edges, not as the
 * game's 2D pictures (a texture rectangle cannot start left of the screen).
 * They come on as the USA logo lands (its last piece in place, 16.2 s into
 * the sequence).  They are placed in the arena's upper half, which the game
 * never uses (above rmoptions.c's icons, below rmprompt.c's caps).  The screen
 * behind is black: the title card's own backdrop shrinks with its logo. */
#include "tgr/common.h"
#include "tgr/romimage.h"
#include "tgr/gbi.h"

/* -- declarations -- */
extern Gfx *D_8028A858;
extern float D_8031AB10[4][4];
void BrRomRead(void *dst, unsigned int rom, int n);
unsigned int BrRomUnpack(unsigned char *dst, unsigned int rom, void *s);
void BrScissorSet(int x, int y, int w, int h);
Mtx *BrMtxAlloc(void);
void guTranslateF(float mf[4][4], float x, float y, float z);
void guScaleF(float mf[4][4], float x, float y, float z);
void guMtxCatF(float m[4][4], float n[4][4], float r[4][4]);
void guMtxF2L(float mf[4][4], Mtx *m);
int rm_br_logo(unsigned char *out, int max_bytes, int *w, int *h);   /* the app's (platform/brlogo.c) */
void rm_sign_logo_jpn(const unsigned char *ci, const unsigned char *pal, int w, int h);   /* the app's (platform/signlogos.c): Japan's logo for Boss Rally's signs */
/* -- end declarations -- */

#define RM_LOGOS 0x80700000u            /* the pictures: Japan's, its palette, Boss Rally's, the quads */
#define RM_LOGOS_END 0x807B0000u        /* (rmprompt.c's caps) */
#define EXTRAS_LOGO 0x880000u           /* Japan's picture in this library's extras */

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
   one more loaded for the filter), its four corners in the arena */
typedef struct {
  BrRomImage im;
  int have;
  unsigned int vtx;                     /* its corners: four a strip */
  int lines;                            /* rows a strip */
} Side;

static Side s_jpn, s_br;
static unsigned int s_jpn_pal;
static float s_h = 39.0f;               /* the USA logo's height: Boss Rally's */
#define USA_SCALE (s_h / (USA_Y1 - USA_Y0))

static unsigned int rd32(const unsigned char *b) { return (unsigned int)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; }

static int bpp(const BrRomImage *im) { return im->siz == 1 ? 1 : 2; }
static int line_bytes(const BrRomImage *im) { return (im->w * bpp(im) + 7) / 8 * 8; }

/* the picture's quads, its box at (x, y) w by h on the screen: the screen's
   plane (PLANE_Z), x right and y up from the middle (as the card's models are
   placed), in 1/SUB units; each strip's rows up from its foot in t (the
   picture is kept foot first); the next free place */
static unsigned int quads(Side *sd, unsigned int at, float x, float y, float w, float h)
{
  const BrRomImage *im = &sd->im;
  float px = h / im->h, bot = y + h;
  int row, n, k = 0;

  sd->lines = (im->fmt == 2 ? 0x800 : 0x1000) / line_bytes(im) - 1;
  sd->vtx = at;
  for (row = 0; row < im->h; row += n, k++) {
    Vtx *v = TGR_PTR(Vtx *, at) + 4 * k;
    float yb = bot - row * px, yt;
    int c, xs[4], ys[4], ss[4], ts[4];

    n = im->h - row < sd->lines ? im->h - row : sd->lines;
    yt = bot - (row + n) * px;
    xs[0] = xs[3] = (int)((x - 160.0f) * SUB);         /* foot left, foot right, top right, top left */
    xs[1] = xs[2] = (int)((x + w - 160.0f) * SUB);
    ys[0] = ys[1] = (int)((120.0f - yb) * SUB);
    ys[2] = ys[3] = (int)((120.0f - yt) * SUB);
    ss[0] = ss[3] = 0;
    ss[1] = ss[2] = im->w << 5;
    ts[0] = ts[1] = 0;
    ts[2] = ts[3] = n << 5;
    for (c = 0; c < 4; c++) {
      SET16(v[c].v.ob[0], (short)xs[c]);
      SET16(v[c].v.ob[1], (short)ys[c]);
      SET16(v[c].v.ob[2], (short)(PLANE_Z * SUB));
      SET16(v[c].v.flag, 0);
      SET16(v[c].v.tc[0], (short)ss[c]);
      SET16(v[c].v.tc[1], (short)ts[c]);
      v[c].v.cn[0] = v[c].v.cn[1] = v[c].v.cn[2] = v[c].v.cn[3] = 0xFF;
    }
  }
  return (at + 4 * k * sizeof(Vtx) + 15) & ~15u;
}

/* the pictures and their quads (the start screen's first frame) */
void rm_title_load(void)
{
  unsigned char h[16];
  unsigned int at = RM_LOGOS;
  float usa_w, jh, bh;
  int w, hh;

  s_jpn.have = s_br.have = 0;
  BrRomRead(h, EXTRAS_LOGO, sizeof h);
  if (!memcmp(h, "LOGO", 4)) {
    s_jpn.im.w = (unsigned short)(h[4] << 8 | h[5]);
    s_jpn.im.h = (unsigned short)(h[6] << 8 | h[7]);
    s_jpn.im.fmt = 2;                   /* colour-indexed */
    s_jpn.im.siz = 1;                   /* 8 bits */
    s_jpn.im.data = at;
    BrRomUnpack(TGR_PTR(unsigned char *, at), 0x800000u + rd32(h + 8), 0);
    at = (at + s_jpn.im.w * s_jpn.im.h + 15) & ~15u;
    s_jpn_pal = at;
    BrRomUnpack(TGR_PTR(unsigned char *, at), 0x800000u + rd32(h + 12), 0);
    rm_sign_logo_jpn(TGR_PTR(unsigned char *, s_jpn.im.data), TGR_PTR(unsigned char *, at), s_jpn.im.w, s_jpn.im.h);
    at = (at + 512 + 15) & ~15u;
    s_jpn.have = 1;
  }
  if (rm_br_logo(TGR_PTR(unsigned char *, at), (int)(RM_LOGOS_END - 0x4000u - at), &w, &hh)) {
    s_br.im.w = (unsigned short)w;
    s_br.im.h = (unsigned short)hh;
    s_br.im.fmt = 0;                    /* RGBA */
    s_br.im.siz = 2;                    /* 16 bits */
    s_br.im.data = at;
    s_br.have = 1;
    at = (at + w * hh * 2 + 15) & ~15u;
  }
  bh = s_br.have ? (float)SIDE_W * s_br.im.h / s_br.im.w : 39.0f;
  s_h = bh;
  usa_w = s_h * (USA_X1 - USA_X0) / (USA_Y1 - USA_Y0);
  if (s_jpn.have) {
    jh = (float)SIDE_W * s_jpn.im.h / s_jpn.im.w;
    at = quads(&s_jpn, at, 160.0f - usa_w * 0.5f - GAP - SIDE_W, MID_Y - jh * 0.5f, SIDE_W, jh);
  }
  if (s_br.have) {
    at = quads(&s_br, at, 160.0f + usa_w * 0.5f + GAP, MID_Y - bh * 0.5f, SIDE_W, bh);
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
  const BrRomImage *im = &sd->im;
  int bitsS, bitsT, maskS, maskT, b = bpp(im), line = line_bytes(im), row, n, k = 0;
  Mtx *mtx = BrMtxAlloc();

  BrTexSizeBits(im->w, &maskS, &bitsS);
  BrTexSizeBits(im->h, &maskT, &bitsT);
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
  gSPSetOtherMode(D_8028A858++, G_SETOTHERMODE_H, 14, 2, im->fmt == 2 ? 0x8000 : 0);
  for (row = 0; row < im->h; row += n, k++) {
    Gfx *g;

    n = im->h - row < sd->lines ? im->h - row : sd->lines;
    gDPSetTextureImage(D_8028A858++, im->fmt, G_IM_SIZ_16b, 1, TGR_PTR(unsigned char *, im->data) + line * row);
    gDPSetTile(D_8028A858++, im->fmt, G_IM_SIZ_16b, 0, 0, 7, 0, 2, bitsT, 0, 2, bitsS, 0);
    gDPLoadSync(D_8028A858++);
    if (b == 1) {
      gDPLoadBlock(D_8028A858++, 7, 0, 0, ((im->w * (n + 1) + 1) >> 1) - 1, CALC_DXT(im->w, 1));
    } else {
      gDPLoadBlock(D_8028A858++, 7, 0, 0, im->w * (n + 1) - 1, CALC_DXT(im->w, 2));
    }
    gDPPipeSync(D_8028A858++);
    gDPSetTile(D_8028A858++, im->fmt, b, (im->w * b + 7) >> 3, 0, 0, 0, 2, bitsT, 0, 2, bitsS, 0);
    /* the row above, for the filter: the next strip's first, or (the last strip)
       none: clamped to its own top row, what lies past the picture unread */
    gDPSetTileSize(D_8028A858++, 0, 0, 0, (im->w - 1) << 2, (row + n < im->h ? n : n - 1) << 2);
    g = (Gfx *)(D_8028A858++);                           /* G_VTX: the strip's four corners at 0 */
    SET32(g->words.w0, 0x04000000u | 4u << 10 | (4u * 16u - 1u));
    SET32(g->words.w1, sd->vtx + 4u * 16u * (unsigned)k);
    g = (Gfx *)(D_8028A858++);                           /* G_TRI2: 0 1 2, 0 2 3 */
    SET32(g->words.w0, 0xB1000000u | 0u << 16 | 2u << 8 | 4u);
    SET32(g->words.w1, 0u << 16 | 4u << 8 | 6u);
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
    gDPPipeSync(D_8028A858++);
    gDPSetTextureImage(D_8028A858++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, s_jpn_pal);
    gDPTileSync(D_8028A858++);
    gDPSetTile(D_8028A858++, 0, 0, 0, 256, 7, 0, 0, 0, 0, 0, 0, 0);
    gDPLoadSync(D_8028A858++);
    gDPLoadTLUTCmd(D_8028A858++, 7, 255);
    gDPPipeSync(D_8028A858++);
    side_draw(&s_jpn);
  }
  if (s_br.have) {
    side_draw(&s_br);
  }
}
