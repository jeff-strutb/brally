/* romimage.h -- a ROM file holding an image: BrRomFile's range and load
 * address, then the image's size and format.  The records are defined in
 * menus/frontdata.c; BrRomImageDraw (gamedata/romfile.c) draws them.
 */
#ifndef TGR_ROMIMAGE_H
#define TGR_ROMIMAGE_H
#include "tgr/load.h"

typedef struct BrRomImage {
    BrRomFile file;             /* its ROM range and where it was loaded */
    unsigned short w;
    unsigned short h;
    unsigned char fmt;          /* G_IM_FMT_*; 2 = colour-indexed */
    unsigned char siz;          /* 0 4-bit, 1 8-bit, 2 16-bit */
} BrRomImage;

extern BrRomImage BrRomImgBackground;   /* the menu background */
extern BrRomImage BrRomImgPanel;   /* the title bar */
extern BrRomImage BrRomImgMainPanel;   /* the main menu's panel */
extern BrRomImage BrRomImgBtnA;   /* the A button */
extern BrRomImage BrRomImgBtnB;   /* the B button */
extern BrRomImage BrRomImgLayoutA;   /* the controller diagram, type A */
extern BrRomImage BrRomImgLayoutB;   /* type B */
extern BrRomImage BrRomImgLayoutC;   /* type C */
extern BrRomImage BrRomImgLayoutD;   /* type D */
extern BrRomImage BrRomImgWheel;   /* the steering wheel */
#if TGR_REGION_JPN
extern BrRomImage BrRomImgJpnTitle;     /* the Japanese title picture */
#endif

#endif
