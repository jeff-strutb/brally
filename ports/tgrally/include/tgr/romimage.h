/* romimage.h -- a ROM file holding an image: BrRomFile's range, then the image's size
 * and format, and its pixels (the builder's: textures.h).  The records are defined in
 * menus/frontdata.c; BrRomImageDraw (gamedata/romfile.c) draws them.
 */
#ifndef TGR_ROMIMAGE_H
#define TGR_ROMIMAGE_H
#include "tgr/load.h"
#include "tgr_image.h"

typedef struct BrRomImage {
    BrRomFile file;             /* its ROM range */
    unsigned short w;
    unsigned short h;
    unsigned char fmt;          /* G_IM_FMT_*; 2 = colour-indexed */
    unsigned char siz;          /* 0 4-bit, 1 8-bit, 2 16-bit */
    const TgrImage *tex;        /* its pixels as the host draws them (converted once by the builder: textures.h);
                                 * a colour-indexed one's palette is the banks' */
} BrRomImage;

/* draw a picture w by h at (x, y): tinted from the (pr, pg, pb, pa) at the top to the (er, eg, eb, ea) at the bottom, by mode */
void BrRomImageDraw(BrRomImage *img, int x, int y, int w, int h, int pr, int pg, int pb, int pa,
                    int er, int eg, int eb, int ea, int mode);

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

extern BrRomImage BrHudDial[2];   /* the race's rev counter faces, one a view */
extern BrRomImage BrHudLamp[2];   /* and their rev-lamp frames */

#endif
