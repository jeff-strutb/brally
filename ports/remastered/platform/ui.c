/* ui.c: the app's own screens' drawing (ui.h). */
#include <string.h>

#include "ui.h"

/* the Top Gear Rally object's fonts (tgrally/platform/os/rmfont.c): the game's native images,
 * RGBA8 in memory (intensity in r, g and b, alpha in a); 0 until its data is loaded */
int tgr_font_get(int large, const unsigned int **glyphs, int *texw, int *cell, int *pad, const int **tbl,
                 const unsigned char **map, const unsigned int **ramp);

/* the text codes' colours (drawing/textstate.c): prim at a cell's top, env at its foot */
const UiInk UI_INK_MENU   = { { 0xBE, 0x00, 0x00 }, { 0xD2, 0xBE, 0x00 } };   /* %ry */
const UiInk UI_INK_CURSOR = { { 0xFF, 0xF5, 0x00 }, { 0xFF, 0xFF, 0xFF } };   /* %y1 */
const UiInk UI_INK_WHITE  = { { 0xFF, 0xFF, 0xFF }, { 0xFF, 0xFF, 0xFF } };   /* %ww */
const UiInk UI_INK_GREY   = { { 0x80, 0x80, 0x80 }, { 0x80, 0x80, 0x80 } };   /* %55 */
const UiInk UI_INK_TITLE  = { { 0xBE, 0x00, 0x00 }, { 0xD2, 0xBE, 0x00 } };   /* the title: %ry, as BrMenu prints it */

static uint32_t rgba(int r, int g, int b, int a)
{
    return (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16 | (uint32_t)a << 24;
}

/* src (straight alpha a of 0..255) over the pixel */
static void over(uint32_t *d, int r, int g, int b, int a)
{
    uint32_t p = *d;
    int dr = p & 255, dg = p >> 8 & 255, db = p >> 16 & 255, da = p >> 24 & 255;
    int oa = a + da * (255 - a) / 255;
    if (a <= 0)
        return;
    if (oa <= 0) {
        *d = 0;
        return;
    }
    /* straight alpha out: the colours weighted by what each brings */
    dr = (r * a + dr * da * (255 - a) / 255) / oa;
    dg = (g * a + dg * da * (255 - a) / 255) / oa;
    db = (b * a + db * da * (255 - a) / 255) / oa;
    *d = rgba(dr, dg, db, oa);
}

void ui_clear(UiCanvas *c, uint32_t v)
{
    int i;
    for (i = 0; i < c->w * c->h; i++)
        c->px[i] = v;
}

void ui_fill(UiCanvas *c, int x, int y, int w, int h, uint32_t v)
{
    int i, j, r = v & 255, g = v >> 8 & 255, b = v >> 16 & 255, a = v >> 24 & 255;
    for (j = y < 0 ? 0 : y; j < y + h && j < c->h; j++)
        for (i = x < 0 ? 0 : x; i < x + w && i < c->w; i++)
            over(&c->px[j * c->w + i], r, g, b, a);
}

void ui_frame(UiCanvas *c, int x, int y, int w, int h, int t, uint32_t v)
{
    ui_fill(c, x, y, w, t, v);
    ui_fill(c, x, y + h - t, w, t, v);
    ui_fill(c, x, y + t, t, h - 2 * t, v);
    ui_fill(c, x + w - t, y + t, t, h - 2 * t, v);
}

/* ---- the game's letters ------------------------------------------------------------- */
typedef struct {
    const unsigned int *glyphs, *ramp;
    const unsigned char *map;
    const int *tbl;
    int texw, cell, pad;
} Font;

static const Font *font(int size)
{
    static Font f[2];
    static int got;
    int large = size >= 25;             /* as the game picks (textstate.c) */
    if (!got) {
        int i, ok = 1;
        for (i = 0; i < 2; i++)
            ok &= tgr_font_get(i, &f[i].glyphs, &f[i].texw, &f[i].cell, &f[i].pad, &f[i].tbl, &f[i].map, &f[i].ramp);
        got = ok;
    }
    return &f[large];
}

/* the advance of character c at size (and its glyph's place, when g is not NULL) */
static int glyph(const Font *f, int c, int size, int *g)
{
    int k, w;
    if (!f->map || c < 0x21 || c >= 0x80)
        return size * 12 / 40 + 1;      /* a space (and what the font lacks) */
    k = f->map[c - 0x21];
    w = f->tbl[k + 1] - f->tbl[k] + 1;
    if (g)
        *g = k;
    return (w - f->pad) * size / f->cell;
}

int ui_text_width(int size, const char *s)
{
    const Font *f = font(size);
    int w = 0;
    for (; *s; s++)
        w += glyph(f, (unsigned char)*s, size, NULL);
    return w;
}

/* one glyph g at (x, top), size high: each pixel the mean of 4 x 4 samples of
 * the glyph's texels under it, as the game's (point-sampled, bilinear when the
 * renderer filters) text reads at any size.  The shading is the game's second
 * tile (textstate.c): the ramp, eight texels a row, its rows the
 * glyph's texel rows and its columns the glyph's wrapped at eight (the tile's
 * mask), its intensity how far that texel is from env to prim, the same for
 * all three channels (the combiner's TEXEL1 colour) */
static void draw_glyph(UiCanvas *c, const Font *f, int g, int x, int top, int size, const UiInk *ink)
{
    int u0 = f->tbl[g], w = f->tbl[g + 1] - u0 + 1, row = g < 27 ? f->cell : 0;
    int dw = w * size / f->cell, i, j, si, sj;
    for (j = 0; j < size; j++) {
        if (top + j < 0 || top + j >= c->h)
            continue;
        for (i = 0; i < dw; i++) {
            float r = 0, gg = 0, b = 0, a = 0;
            if (x + i < 0 || x + i >= c->w)
                continue;
            for (sj = 0; sj < 4; sj++)
                for (si = 0; si < 4; si++) {
                    int tx = (int)(((float)i + (si + 0.5f) / 4) * (float)w / (float)dw);
                    /* the cell's rows bottom up: the game's rectangle starts at its last
                       row and steps t back (textstate.c: -dtdy) */
                    int ty = f->cell - 1 - (int)(((float)j + (sj + 0.5f) / 4) * (float)f->cell / (float)size);
                    unsigned int t = f->glyphs[(row + ty) * f->texw + u0 + tx];
                    float in = (float)(t & 255) / 255.0f, al = (float)(t >> 24) / 255.0f;
                    float k = (float)(f->ramp[ty * 8 + (tx & 7)] & 255) / 255.0f;   /* its intensity */
                    /* (prim - env) * ramp + env, then times the glyph's intensity */
                    r += (ink->foot[0] + (ink->top[0] - ink->foot[0]) * k) * in * al;
                    gg += (ink->foot[1] + (ink->top[1] - ink->foot[1]) * k) * in * al;
                    b += (ink->foot[2] + (ink->top[2] - ink->foot[2]) * k) * in * al;
                    a += al;
                }
            if (a > 0)                  /* (colours weighted by their alpha, then straight again) */
                over(&c->px[(top + j) * c->w + x + i], (int)(r / a + 0.5f), (int)(gg / a + 0.5f),
                     (int)(b / a + 0.5f), (int)(a / 16.0f * 255.0f + 0.5f));
        }
    }
}

int ui_text(UiCanvas *c, int x, int y, int size, int align, const UiInk *ink, const char *s)
{
    const Font *f = font(size);
    int w = ui_text_width(size, s), top = y - size * 30 / 40;   /* the baseline, as BrTextEmitString */
    if (align == UI_CENTRE)
        x -= w / 2;
    else if (align == UI_RIGHT)
        x -= w;
    for (; *s; s++) {
        int g = -1, adv = glyph(f, (unsigned char)*s, size, &g);
        if (g >= 0)
            draw_glyph(c, f, g, x, top, size, ink);
        x += adv;
    }
    return w;
}

void ui_image(UiCanvas *c, int x, int y, int w, int h, const uint32_t *img, int iw, int ih)
{
    int i, j;
    for (j = 0; j < h; j++) {
        int y0 = j * ih / h, y1 = (j + 1) * ih / h;
        if (y + j < 0 || y + j >= c->h)
            continue;
        if (y1 <= y0)
            y1 = y0 + 1;
        for (i = 0; i < w; i++) {
            int x0 = i * iw / w, x1 = (i + 1) * iw / w, n = 0, u, v;
            unsigned r = 0, g = 0, b = 0, a = 0;
            if (x + i < 0 || x + i >= c->w)
                continue;
            if (x1 <= x0)
                x1 = x0 + 1;
            for (v = y0; v < y1; v++)
                for (u = x0; u < x1; u++) {
                    uint32_t p = img[v * iw + u];
                    unsigned pa = p >> 24;
                    r += (p & 255) * pa;
                    g += (p >> 8 & 255) * pa;
                    b += (p >> 16 & 255) * pa;
                    a += pa;
                    n++;
                }
            if (a)
                over(&c->px[(y + j) * c->w + x + i], (int)(r / a), (int)(g / a), (int)(b / a), (int)(a / (unsigned)n));
        }
    }
}
