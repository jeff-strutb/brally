/* textures.c -- the pictures the game's code binds itself, converted once by the builder
 *
 * Every texel and palette the game binds beyond what the models' and the track's display
 * lists name is here: the cars' highlight, chrome and environment palette, the snowflake and
 * the particles', the text fonts and their shading ramps, the front end's picture tables
 * (BrImg_*, BrRomImg*), the race's rev counters, and in Japan the glyphs and two palettes.
 * tgr_conv_textures reads the cartridge's formats once and makes native images of them
 * (tgr_image.h); the game finds them through BrTex() and each picture record's `tex'.
 * What the game draws into (the rain, the rev counter's palette) is a native image too,
 * written to in native colour.
 */
#include <stdlib.h>
#include <string.h>
#include "tgr/common.h"
#include "tgr/gbi.h"
#include "tgr/load.h"
#include "tgr/car.h"
#include "../../platform/os/pack.h"

/* -- declarations -- */
#include "tgr/textures.h"
#include "tgr/image.h"
#include "tgr/romimage.h"
/* the cartridge's textures, native objects the start-up lifts */
extern int D_8028C340;                  /* the environment-map palette */
extern int D_802A1968;                  /* the highlight textures: day, */
extern int D_802A2170;                  /* and wet */
extern const void *D_8028C308[];                /* the chrome textures per class, */
extern const void *D_8028C318[];                /* and their palettes */
extern int D_802A3790;                  /* the snowflake texture */
extern char D_802A2978[];               /* the skid-mark texture */
extern unsigned char D_8029DA00[];      /* the small font's glyph page */
extern unsigned char D_8028FE00[];      /* the large font's */
extern unsigned char D_8028C070[];      /* the small font's shading ramps */
extern unsigned char D_8028C1B0[];
extern unsigned char D_8028BDF0[];      /* the large font's */
extern unsigned char D_8028BF30[];
int BrRlePlanesUnpack(unsigned char *dst, int max, signed char *data, int n);
/* -- end declarations -- */

/* the pack file holding it all (startup's, with an id the other start-up files do not use) */
#define TEX_PACK_ID TGR_PK(TGR_PK_STARTUP, 0xF00000)

/* the front end's records, in the order the pack holds their images */
static BrImage *const s_front[BR_NFRONT] = {
    &BrImg_CB40,
    &BrImg_CB70,
    &BrImg_CBA0,
    &BrImg_CBD0,
    &BrImg_CC00,
    &BrImg_CC30,
    &BrImg_CC60,
    &BrImg_CC90,
    &BrImg_CCC0,
    &BrImg_CCF0,
    &BrImg_CD20,
    &BrImg_CD50,
    &BrImg_CD80,
    &BrImg_CDB0,
    &BrImg_CDE0,
    &BrImg_CE10,
    &BrImg_CE40,
    &BrImg_CE70,
    &BrImg_CEA0,
    &BrImg_CED0,
    &BrImg_CF00,
    &BrImg_CF30,
    &BrImg_CF60,
    &BrImg_CF90,
    &BrImg_CFC0,
    &BrImg_CFF0,
    &BrImg_D020,
    &BrImg_D050,
    &BrImg_D080,
    &BrImg_D0B0,
    &BrImg_D0E0,
    &BrImg_D110,
    &BrImg_D140,
    &BrImg_D170,
    &BrImg_D1A0,
    &BrImg_D1D0,
    &BrImg_D200,
    &BrImg_D230,
    &BrImg_D260,
    &BrImg_D290,
    &BrImg_D2C0,
    &BrImg_D2F0,
    &BrImg_D320,
    &BrImg_D350,
    &BrImg_D380,
    &BrImg_D3B0,
    &BrImg_D3E0,
    &BrImg_D410,
    &BrImg_D440,
    &BrImg_DD20
};
static BrRomImage *const s_romimg[BR_NROMIMG] = {
    &BrRomImgBackground, &BrRomImgPanel, &BrRomImgMainPanel, &BrRomImgBtnA, &BrRomImgBtnB,
    &BrRomImgLayoutA, &BrRomImgLayoutB, &BrRomImgLayoutC, &BrRomImgLayoutD, &BrRomImgWheel,
#if TGR_REGION_JPN
    &BrRomImgJpnTitle
#else
    0
#endif
};

static TgrTextures *s_tex;

/* The pack's textures, their picture records pointing at them: the first time they are asked for */
const TgrTextures *BrTex(void)
{
    int i;

    if (s_tex == 0) {
        s_tex = (TgrTextures *)tgr_pack_root(TEX_PACK_ID);
        if (s_tex == 0) {
            return 0;
        }
        for (i = 0; i < BR_NFRONT; i++) {
            s_front[i]->tex = s_tex->front[i];
        }
        for (i = 0; i < BR_NROMIMG; i++) {
            if (s_romimg[i] != 0) {
                s_romimg[i]->tex = s_tex->romImg[i];
            }
        }
    }
    return s_tex;
}

TgrTextures *BrTexEdit(void)
{
    BrTex();
    return s_tex;
}

/* ---- convert mode ------------------------------------------------------------------ */

/* a picture converted already, by where it was in the ROM and how it was read (the decal previews of
 * the two sides share one) */
typedef struct Done {
    int rom, fmt, siz, w, h;
    const TgrPalette *pal;
    TgrImage *img;
} Done;
static Done s_done[128];
static int s_ndone;

/* The ROM file at `rom', unpacked into a buffer of at least `min' bytes (kept: images made of it are
 * identified by its address while the file is converted) */
static unsigned char *rom_file(int rom, int min)
{
    int n = BrRomReadSize(rom);
    unsigned char *buf;

    if (n < min) {
        n = min;
    }
    buf = (unsigned char *)calloc(1, (size_t)n + 64);
    BrRomUnpack(buf, (unsigned int)rom, 0);
    return buf;
}

/* `len' bytes of the ROM as they are, in a buffer of their own */
static unsigned char *rom_raw(int rom, int len)
{
    unsigned char *buf = (unsigned char *)calloc(1, (size_t)len + 64);

    BrRomRead(buf, (unsigned int)rom, len);
    return buf;
}

/* One image of an unpacked ROM file: fmt/siz the cartridge's, laid out `pitch' bytes a row */
static TgrImage *conv_rom(int rom, int fmt, int siz, int w, int h, int pitch, const TgrPalette *pal)
{
    int i;
    unsigned char *buf;
    TgrImage *im;

    for (i = 0; i < s_ndone; i++) {
        if (s_done[i].rom == rom && s_done[i].fmt == fmt && s_done[i].siz == siz && s_done[i].w == w &&
            s_done[i].h == h && s_done[i].pal == pal) {
            return s_done[i].img;
        }
    }
    buf = rom_file(rom, pitch * h);
    tgr_image_scope();
    im = tgr_image_n64(fmt, siz, w, h, pitch, 0, buf, pal);
    if (s_ndone < 128) {
        s_done[s_ndone].rom = rom;
        s_done[s_ndone].fmt = fmt;
        s_done[s_ndone].siz = siz;
        s_done[s_ndone].w = w;
        s_done[s_ndone].h = h;
        s_done[s_ndone].pal = pal;
        s_done[s_ndone].img = im;
        s_ndone++;
    }
    return im;
}

/* an image of a texture the start-up lifted */
static TgrImage *conv_obj(int fmt, int siz, int w, int h, int pitch, int swapped, const void *texels,
                          const TgrPalette *pal)
{
    tgr_image_scope();
    return tgr_image_n64(fmt, siz, w, h, pitch, swapped, texels, pal);
}

/* where a front-end picture's size and format are set as the game runs, the paint shop's tools and styles:
 * the converter has them as the screens set them up */
static void front_shape(const BrImage *im, int *w, int *h, int *siz)
{
    int i;

    *w = im->w;
    *h = (int)im->h;
    *siz = im->siz;
    for (i = 1; i < 13; i++) {
        if (im == BrImgsTool[i]) {
            *w = 0x40;
            *h = 0xe;
        }
    }
    for (i = 0; i < 4; i++) {
        if (im == BrImgsStyleRect[i] || im == BrImgsStyleOval[i]) {
            *siz = 4;
            *w = 0x40;
            *h = 0x2a;
        }
    }
}

/* a BrImage: 4-bit intensity, 8-bit intensity-alpha, or 16-bit colour (intensity-alpha for BrImg_CB70) */
static TgrImage *conv_front(const BrImage *im)
{
    int w;
    int h;
    int siz;
    int fmt;
    int sz;
    const TgrPalette *pal = 0;

    front_shape(im, &w, &h, &siz);
    if (im->rom == 0 || w == 0 || h == 0) {
        return 0;
    }
#if TGR_REGION_JPN
    {
        int i;

        for (i = 1; i < 13; i++) {
            if (im == BrImgsTool[i]) {
                pal = s_tex->jpSwatch;
            }
        }
    }
#endif
    switch (siz) {
    case 4:
        fmt = pal != 0 ? G_IM_FMT_CI : G_IM_FMT_I;
        sz = 0;
        break;
    case 8:
        fmt = G_IM_FMT_IA;
        sz = 1;
        break;
    default:
        fmt = im == &BrImg_CB70 ? G_IM_FMT_IA : G_IM_FMT_RGBA;
        sz = 2;
        break;
    }
    return conv_rom(im->rom, fmt, sz, w, h, w * siz / 8, pal);
}

/* a BrRomImage: its fmt and siz as the record has them, the rows padded to 8 bytes */
static TgrImage *conv_romimg(const BrRomImage *im)
{
    static const int tpw[3] = { 16, 8, 4 };
    int pitch = (im->w + tpw[im->siz] - 1) / tpw[im->siz] * 8;

    return conv_rom(im->file.start, im->fmt, im->siz, im->w, im->h, pitch, 0);
}

/* the race's rev counters: per car kind the face, its day and night palettes, and the lamps' frames */
static void conv_dials(TgrTextures *t)
{
    int k;
    int f;

    for (k = 0; k < BR_NKINDS; k++) {
        const BrCarModelRec *r = &D_8028AE0C[k];
        int w = r->dialW;
        int h = r->dialH;
        int lw = r->lampW;
        int lh = r->lampH;
        int frames = r->gears + 2;
        unsigned char *buf;

        if (r->dialRom == 0 || w == 0 || h == 0) {
            continue;
        }
        buf = rom_raw(r->dialRom, 0x400 + w * h);
        tgr_image_scope();
        t->dialBase[k][0] = tgr_palette_n64(buf, 256);
        t->dialBase[k][1] = tgr_palette_n64(buf + 0x200, 256);
        t->dialFace[k] = tgr_image_n64(G_IM_FMT_CI, 1, w, h, (w + 7) / 8 * 8, 0, buf + 0x400, 0);
        if (lw == 0 || lh == 0) {
            continue;
        }
        if (frames > BR_DIAL_FRAMES) {
            frames = BR_DIAL_FRAMES;
        }
        for (f = 0; f < BR_DIAL_FRAMES; f++) {
            int n = f < frames ? f : frames - 1;
            unsigned char *lamp = rom_raw(r->dialRom + 0x400 + w * h + lw * lh * n, lw * lh);

            tgr_image_scope();
            t->dialLamp[k][f] = tgr_image_n64(G_IM_FMT_CI, 1, lw, lh, (lw + 7) / 8 * 8, 0, lamp, 0);
        }
    }
}

#if TGR_REGION_JPN
#define JPN_GLYPHS 0x000DCF40           /* the Japanese glyphs in ROM */

/* a word of the cartridge's glyph data, which is stored big-endian */
static unsigned int jp_rom_word(const unsigned char *p)
{
    return (unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 | (unsigned int)p[2] << 8 | p[3];
}

/* the glyphs: each character's 36 by 40 intensity-alpha texels, stored as they are (a negative offset) or
 * run-length packed */
static void conv_glyphs(TgrTextures *t)
{
    int off[0x344 / 4];
    unsigned char *tab = rom_raw(JPN_GLYPHS, 0x344);
    int c;

    for (c = 0; c < 0x344 / 4; c++) {
        off[c] = (int)jp_rom_word(tab + c * 4);
    }
    for (c = 0x20; c < 0x20 + 0x344 / 4 - 1 && c < 256; c++) {
        int a = off[c - 0x20];
        int b = off[c - 0x20 + 1];
        unsigned char *glyph = (unsigned char *)calloc(1, 0x5A0 + 64);

        if (b < 0) {
            b = -b;
        }
        if (a < 0) {
            BrRomRead(glyph, (unsigned int)(JPN_GLYPHS - a), a + b);
        } else {
            unsigned char *packed = rom_raw(a + JPN_GLYPHS, b - a);
            unsigned int len = jp_rom_word(packed);      /* the plane's length word is stored big-endian */

            memcpy(packed, &len, 4);
            BrRlePlanesUnpack(glyph, 0x5A0, (signed char *)packed, 1);
        }
        t->jpGlyph[c] = conv_obj(G_IM_FMT_IA, 1, 36, 40, 36, 0, glyph, 0);
    }
}
#endif

/* All of the above, once, into the pack */
void tgr_conv_textures(void)
{
    TgrTextures *t;
    int i;

    tgr_pack_begin(TEX_PACK_ID);
    t = (TgrTextures *)tgr_pack_alloc(sizeof(TgrTextures));
    s_tex = t;
    s_ndone = 0;

    /* the cars' */
    tgr_image_scope();
    t->carEnv = tgr_palette_n64(&D_8028C340, 16);
    t->hilite[0] = conv_obj(G_IM_FMT_I, 0, 64, 64, 32, 0, &D_802A1968, 0);
    t->hilite[1] = conv_obj(G_IM_FMT_I, 0, 64, 64, 32, 0, &D_802A2170, 0);
    for (i = 0; i < 4; i++) {
        const TgrPalette *pal;

        tgr_image_scope();
        pal = tgr_palette_n64(D_8028C318[i], 16);
        t->chrome[i] = conv_obj(G_IM_FMT_CI, 0, 32, 128, 16, 0, D_8028C308[i], pal);
    }

    /* the weather's and the particles' */
    t->snow = conv_obj(G_IM_FMT_I, 1, 64, 64, 64, 0, &D_802A3790, 0);
    t->spark = conv_obj(G_IM_FMT_I, 0, 32, 64, 16, 0, D_802A2978, 0);
    for (i = 0; i < 2; i++) {
        t->rain[i] = tgr_image_new(64, 64);
    }

    /* the fonts and their shading ramps */
    t->font[0] = conv_obj(G_IM_FMT_IA, 1, 392, 40, 392, 0, D_8029DA00, 0);
    t->font[1] = conv_obj(G_IM_FMT_IA, 1, 704, 80, 704, 0, D_8028FE00, 0);
    t->ramp[0][0] = conv_obj(G_IM_FMT_IA, 1, 8, 40, 8, 1, D_8028C070, 0);
    t->ramp[0][1] = conv_obj(G_IM_FMT_IA, 1, 8, 40, 8, 1, D_8028C1B0, 0);
    t->ramp[1][0] = conv_obj(G_IM_FMT_IA, 1, 8, 40, 8, 1, D_8028BDF0, 0);
    t->ramp[1][1] = conv_obj(G_IM_FMT_IA, 1, 8, 40, 8, 1, D_8028BF30, 0);

    /* the race's rev counters; each view's palette is one the game edits */
    conv_dials(t);
    for (i = 0; i < 2; i++) {
        t->dialPal[i] = tgr_palette_new(256);
    }

#if TGR_REGION_JPN
    /* the title picture's palette (packed), the decal swatches' (as they are) */
    {
        unsigned char *pal = rom_file(0x1F5EA0, 0x200);

        tgr_image_scope();
        t->jpTitle = tgr_palette_n64(pal, 256);
        pal = rom_raw(0x1DC050, 0x20);
        t->jpSwatch = tgr_palette_n64(pal, 16);
    }
    conv_glyphs(t);
#endif

    /* the front end's pictures */
    for (i = 0; i < BR_NFRONT; i++) {
        t->front[i] = conv_front(s_front[i]);
    }
    for (i = 0; i < BR_NROMIMG; i++) {
        t->romImg[i] = s_romimg[i] != 0 ? conv_romimg(s_romimg[i]) : 0;
    }

    tgr_pack_end(t);
}
