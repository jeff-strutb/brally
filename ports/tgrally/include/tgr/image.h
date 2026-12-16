/* image.h -- a front-end image: a picture drawn in texture-sized strips
 * (native game state, its pixels loaded cartridge data).  The pictures the
 * paint shop and the Controller Pak screens use are defined in
 * menus/frontdata.c, as the cartridge has them; BrAllocPaintShopGfxMem
 * gives each its pixels.
 */
#ifndef TGR_IMAGE_H
#define TGR_IMAGE_H
#include "tgr_image.h"

typedef struct BrImage {
    const TgrImage *tex;        /* its pixels as the host draws them, converted once by the builder
                                 * (tgr_conv_textures, textures.h) */
    int rom;                    /* its compressed file in the ROM */
    int romEnd;
    unsigned char siz;          /* bits per pixel */
    int w;                      /* pixels */
    unsigned int h;             /* rows */
    unsigned int stripH;        /* rows per strip (one texture load) */
    int x;                      /* where it is drawn */
    int y;
    int drawW;                  /* drawn size */
    int drawH;
    unsigned char kind;         /* 'c': drawn with the car-select combiner; a tool button
                                 * picture also holds its setting here (the brush shape, ...) */
} BrImage;

extern BrImage BrImg_CB40;
extern BrImage BrImg_CB70;
extern BrImage BrImg_CBA0;
extern BrImage BrImg_CBD0;
extern BrImage BrImg_CC00;
extern BrImage BrImg_CC30;
extern BrImage BrImg_CC60;
extern BrImage BrImg_CC90;
extern BrImage BrImg_CCC0;
extern BrImage BrImg_CCF0;
extern BrImage BrImg_CD20;
extern BrImage BrImg_CD50;
extern BrImage BrImg_CD80;
extern BrImage BrImg_CDB0;
extern BrImage BrImg_CDE0;
extern BrImage BrImg_CE10;
extern BrImage BrImg_CE40;
extern BrImage BrImg_CE70;
extern BrImage BrImg_CEA0;
extern BrImage BrImg_CED0;
extern BrImage BrImg_CF00;
extern BrImage BrImg_CF30;
extern BrImage BrImg_CF60;
extern BrImage BrImg_CF90;
extern BrImage BrImg_CFC0;
extern BrImage BrImg_CFF0;
extern BrImage BrImg_D020;
extern BrImage BrImg_D050;
extern BrImage BrImg_D080;
extern BrImage BrImg_D0B0;
extern BrImage BrImg_D0E0;
extern BrImage BrImg_D110;
extern BrImage BrImg_D140;
extern BrImage BrImg_D170;
extern BrImage BrImg_D1A0;
extern BrImage BrImg_D1D0;
extern BrImage BrImg_D200;
extern BrImage BrImg_D230;
extern BrImage BrImg_D260;
extern BrImage BrImg_D290;
extern BrImage BrImg_D2C0;
extern BrImage BrImg_D2F0;
extern BrImage BrImg_D320;
extern BrImage BrImg_D350;
extern BrImage BrImg_D380;
extern BrImage BrImg_D3B0;
extern BrImage BrImg_D3E0;
extern BrImage BrImg_D410;
extern BrImage BrImg_D440;
extern BrImage BrImg_DD20;   /* the START button */
extern BrImage *BrImgsDecal[10];   /* each decal slot's preview picture */
extern BrImage *BrImgsTool[13];   /* the paint shop's tool pictures, the brush sizes first */
extern BrImage *BrImgsStyleRect[4];   /* the four rectangle style pictures */
extern BrImage *BrImgsStyleOval[4];   /* the four oval style pictures */
extern BrImage *BrImgsDecal[10];       /* each decal slot's preview picture */
extern BrImage *BrImgsTool[13];        /* the paint shop's tool pictures, the brush sizes first */
extern BrImage *BrImgsStyleRect[4];    /* the four rectangle style pictures */
extern BrImage *BrImgsStyleOval[4];    /* the four oval style pictures */

void BrImageDrawAt(BrImage *img, int x, int y);
/* Europe and Japan pass each strip's palette (a TLUT) along: 0 is none */
#if TGR_REGION_EUR || TGR_REGION_JPN
void BrImageDraw(BrImage *img, void *tlut);
void BrImageStrip(BrImage *img, int row, void *tlut, int w, int h, int x, int y, int dw,
                  int dh, unsigned char r, unsigned char g, unsigned char b);
#define BR_IMAGE_DRAW(img) BrImageDraw(img, 0)
#define STRIP_TLUT(t) t,
#else
void BrImageDraw(BrImage *img);
void BrImageStrip(BrImage *img, int row, int w, int h, int x, int y, int dw, int dh,
                  unsigned char r, unsigned char g, unsigned char b);
#define BR_IMAGE_DRAW(img) BrImageDraw(img)
#define STRIP_TLUT(t)
#endif
#endif
