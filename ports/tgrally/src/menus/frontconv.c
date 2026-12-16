/* frontconv.c -- the front end's files from the cartridge, converted once by the builder
 * (tgr --convert): the images and sound banks the menus load, the rev counters' art, the
 * demos' recordings and (Japan) the glyphs.  Each file is unpacked into the pack as one
 * TGR_PK(TGR_PK_FRONT, its ROM offset); the game takes them from it (BrFrontFile and the
 * hud accessors) and reads no cartridge byte.  Texels and palettes are kept as the
 * cartridge has them.
 */
#include <stdlib.h>
#include "tgr/common.h"
#include "tgr/load.h"
#include "tgr/image.h"
#include "tgr/romimage.h"
#include "tgr/car.h"
#include "../../platform/os/pack.h"

/* -- declarations -- */
extern int D_8028AE08;                  /* cars */
#define BR_ROM_DEMO_A TGR_AT(000AD400)          /* the three demos' recordings */
#define BR_ROM_DEMO_B TGR_AT(000AD740)
#define BR_ROM_DEMO_C TGR_AT(000ADB00)
#define BR_ROM_BANK_A TGR_AT(001BF480)          /* the menus' move and choose sounds */
#define BR_ROM_BANK_B TGR_AT(001BFEC0)
#define BR_ROM_LOGO_A TGR_AT(001B5440)          /* the title's whoosh and hit */
#define BR_ROM_LOGO_B TGR_AT(001B93C0)
#if TGR_REGION_EUR || TGR_REGION_JPN
void BrDemoVarsConvert(unsigned char *ghost, int len);
#endif
#if TGR_REGION_JPN
extern unsigned short D_80315E8C[256];  /* the title picture's palette */
#define jpn_D_001F5EA0 0x001F5EA0       /* its palette in ROM */
#define jpn_D_000DCF40 0x000DCF40       /* the Japanese glyphs in ROM */
#define jpn_D_001DC050 0x001DC050       /* the decal swatches' palette */
#define jpn_D_001DC070 0x001DC070
int BrRlePlanesUnpack(void *dst, int max, void *data, int n);
#endif
/* -- end declarations -- */

/* a file as the pack holds it: its length, then its bytes, then 0x100 zeros (a sound's
 * overrun) */
typedef struct FrontHead {
  unsigned int size;
  unsigned int pad[3];
} FrontHead;

/* ---- the game: what the builder made */

/* A file's bytes, and how many. */
unsigned char *BrFrontFile(unsigned int rom, int *size)
{
  FrontHead *h;

  h = (FrontHead *)tgr_pack_root(TGR_PK(TGR_PK_FRONT, rom));
  *size = h->size;
  return (unsigned char *)(h + 1);
}

/* A car's dashboard art: the day and night palettes, the dial's face and the rev lamps'
 * frames, one after the other, each as the cartridge has it. */
#define HUD_FRAMES 9                    /* the lamps' frames, the gears and one over */
typedef struct HudArt {
  unsigned int dial;                    /* the face's offset from the end of this header */
  unsigned int lamp;                    /* the lamps' */
  unsigned int lampSize;                /* one frame's bytes */
  unsigned int pad;
} HudArt;

const unsigned char *BrHudPalette(unsigned int dialRom, int night)
{
  return (const unsigned char *)((HudArt *)tgr_pack_root(TGR_PK(TGR_PK_FRONT, dialRom)) + 1) + night * 0x200;
}

const unsigned char *BrHudDialTexels(unsigned int dialRom)
{
  HudArt *a;

  a = (HudArt *)tgr_pack_root(TGR_PK(TGR_PK_FRONT, dialRom));
  return (const unsigned char *)(a + 1) + a->dial;
}

const unsigned char *BrHudLampFrame(unsigned int dialRom, int frame)
{
  HudArt *a;

  a = (HudArt *)tgr_pack_root(TGR_PK(TGR_PK_FRONT, dialRom));
  return (const unsigned char *)(a + 1) + a->lamp + a->lampSize * frame;
}

#if TGR_REGION_JPN
/* The Japanese glyphs: 0x5A0 bytes for each character from 0x20 up, as the glyph cache holds them. */
#define JPN_GLYPHS 208
const unsigned char *BrJpGlyphData(int c)
{
  FrontHead *h;

  h = (FrontHead *)tgr_pack_root(TGR_PK(TGR_PK_FRONT, jpn_D_000DCF40));
  return (const unsigned char *)(h + 1) + (c - 0x20) * 0x5A0;
}
#endif

/* ---- the builder */

static unsigned int s_done[512];
static int s_ndone;

/* whether the file was converted already, else marked */
static int FrontDone(unsigned int rom)
{
  int i;

  for (i = 0; i < s_ndone; i++) {
    if (s_done[i] == rom) {
      return 1;
    }
  }
  if (s_ndone < 512) {
    s_done[s_ndone++] = rom;
  }
  return 0;
}

/* a packed file, unpacked once; a demo's recording has its variables turned native too */
static void FrontPack(unsigned int rom, int ghost)
{
  FrontHead *h;
  int n;

  if (rom == 0 || FrontDone(rom)) {
    return;
  }
  n = BrRomReadSize(rom);
  tgr_pack_begin(TGR_PK(TGR_PK_FRONT, rom));
  h = (FrontHead *)tgr_pack_alloc(sizeof *h + n + 0x100);
  h->size = n;
  BrRomUnpack((unsigned char *)(h + 1), rom, 0);
#if TGR_REGION_EUR || TGR_REGION_JPN
  if (ghost) {
    BrDemoVarsConvert((unsigned char *)(h + 1), n);
  }
#endif
  tgr_pack_end(h);
}

/* a stretch of the cartridge as it is (not packed) */
static void FrontRaw(unsigned int rom, int n)
{
  FrontHead *h;

  if (FrontDone(rom)) {
    return;
  }
  tgr_pack_begin(TGR_PK(TGR_PK_FRONT, rom));
  h = (FrontHead *)tgr_pack_alloc(sizeof *h + n + 0x100);
  h->size = n;
  BrRomRead((unsigned char *)(h + 1), rom, n);
  tgr_pack_end(h);
}

/* one car's dashboard art, from its dial file */
static void FrontHud(const BrCarModelRec *c)
{
  HudArt *a;
  unsigned char *p;
  unsigned int dial;
  unsigned int lamp;
  unsigned int rom;

  rom = c->dialRom;
  if (rom == 0 || FrontDone(rom)) {
    return;
  }
  dial = c->dialW * c->dialH;
  lamp = c->lampW * c->lampH;
  tgr_pack_begin(TGR_PK(TGR_PK_FRONT, rom));
  a = (HudArt *)tgr_pack_alloc(sizeof *a + 0x400 + dial + lamp * HUD_FRAMES);
  a->dial = 0x400;
  a->lamp = 0x400 + dial;
  a->lampSize = lamp;
  p = (unsigned char *)(a + 1);
  BrRomRead(p, rom, 0x400);                                 /* the day palette, then the night's */
  BrRomRead(p + 0x400, rom + 0x400, dial);
  BrRomRead(p + 0x400 + dial, rom + 0x400 + dial, lamp * HUD_FRAMES);
  tgr_pack_end(a);
}

#if TGR_REGION_JPN
/* the glyphs: each character's, stored as it is or run-length packed, unpacked as the glyph
 * cache wants them */
static void FrontGlyphs(void)
{
  FrontHead *h;
  unsigned char *dst;
  unsigned char *tmp;
  unsigned char w[4];
  int off[JPN_GLYPHS + 1];
  int i;
  int a;
  int b;

  tgr_pack_begin(TGR_PK(TGR_PK_FRONT, jpn_D_000DCF40));
  h = (FrontHead *)tgr_pack_alloc(sizeof *h + JPN_GLYPHS * 0x5A0);
  h->size = JPN_GLYPHS * 0x5A0;
  tmp = (unsigned char *)malloc(0x2000);
  for (i = 0; i <= JPN_GLYPHS; i++) {
    BrRomRead(w, jpn_D_000DCF40 + i * 4, 4);                /* the offsets, as stored: big-endian */
    off[i] = (int)((unsigned int)w[0] << 24 | (unsigned int)w[1] << 16 | (unsigned int)w[2] << 8 | w[3]);
  }
  for (i = 0; i < JPN_GLYPHS; i++) {
    dst = (unsigned char *)(h + 1) + i * 0x5A0;
    a = off[i];
    b = off[i + 1];
    if (b < 0) {
      b = -b;
    }
    if (a < 0) {
      if (a + b > 0 && a + b <= 0x5A0) {
        BrRomRead(dst, jpn_D_000DCF40 - a, a + b);
      }
    } else if (b - a > 0 && b - a <= 0x2000) {
      BrRomRead(tmp, jpn_D_000DCF40 + a, b - a);
      /* the plane's length word is stored big-endian; the unpacker reads it natively */
      {
        unsigned int len = (unsigned int)tmp[0] << 24 | (unsigned int)tmp[1] << 16 | (unsigned int)tmp[2] << 8 | tmp[3];

        memcpy(tmp, &len, 4);
      }
      BrRlePlanesUnpack(dst, 0x5A0, tmp, 1);
    }
  }
  free(tmp);
  tgr_pack_end(h);
}
#endif

/* The builder (tgr --convert): every file the front end loads. */
void tgr_conv_front(void)
{
  static BrImage *const images[] = {
    &BrImg_CB40, &BrImg_CB70, &BrImg_CBA0, &BrImg_CBD0, &BrImg_CC00, &BrImg_CC30, &BrImg_CC60,
    &BrImg_CC90, &BrImg_CCC0, &BrImg_CCF0, &BrImg_CD20, &BrImg_CD50, &BrImg_CD80, &BrImg_CDB0,
    &BrImg_CDE0, &BrImg_CE10, &BrImg_CE40, &BrImg_CE70, &BrImg_CEA0, &BrImg_CED0, &BrImg_CF00,
    &BrImg_CF30, &BrImg_CF60, &BrImg_CF90, &BrImg_CFC0, &BrImg_CFF0, &BrImg_D020, &BrImg_D050,
    &BrImg_D080, &BrImg_D0B0, &BrImg_D0E0, &BrImg_D110, &BrImg_D140, &BrImg_D170, &BrImg_D1A0,
    &BrImg_D1D0, &BrImg_D200, &BrImg_D230, &BrImg_D260, &BrImg_D290, &BrImg_D2C0, &BrImg_D2F0,
    &BrImg_D320, &BrImg_D350, &BrImg_D380, &BrImg_D3B0, &BrImg_D3E0, &BrImg_D410, &BrImg_D440,
    &BrImg_DD20,
  };
  static BrRomImage *const pictures[] = {
    &BrRomImgBackground, &BrRomImgPanel, &BrRomImgMainPanel, &BrRomImgBtnA, &BrRomImgBtnB,
    &BrRomImgLayoutA, &BrRomImgLayoutB, &BrRomImgLayoutC, &BrRomImgLayoutD, &BrRomImgWheel,
#if TGR_REGION_JPN
    &BrRomImgJpnTitle,
#endif
  };
  int i;

  for (i = 0; i < (int)(sizeof images / sizeof images[0]); i++) {
    FrontPack(images[i]->rom, 0);
  }
  for (i = 0; i < (int)(sizeof pictures / sizeof pictures[0]); i++) {
    FrontPack(pictures[i]->file.start, 0);
  }
  FrontPack(BR_ROM_BANK_A, 0);
  FrontPack(BR_ROM_BANK_B, 0);
  FrontPack(BR_ROM_LOGO_A, 0);
  FrontPack(BR_ROM_LOGO_B, 0);
  FrontPack(BR_ROM_DEMO_A, 1);
  FrontPack(BR_ROM_DEMO_B, 1);
  FrontPack(BR_ROM_DEMO_C, 1);
  for (i = 0; i < D_8028AE08; i++) {
    FrontHud(&D_8028AE0C[i]);
  }
#if TGR_REGION_JPN
  FrontGlyphs();
  FrontRaw(jpn_D_001DC050, jpn_D_001DC070 - jpn_D_001DC050);
  BrRomUnpack((unsigned char *)D_80315E8C, jpn_D_001F5EA0, 0);   /* the title's palette, as the cartridge has it */
#endif
}
