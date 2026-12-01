/* ui.h: the app's own screens' drawing (ui.c): an RGBA picture drawn on the
 * CPU, in Top Gear Rally's look, for the pause screen and the saves (pause.c,
 * saves.c), which the renderers lay over the game (overlay.h).
 *
 * Text is Top Gear Rally's own, its letters from the cartridge (its fonts:
 * tgrally/platform/os/rmfont.c) drawn as its text code draws them: each glyph
 * shaded down its cell from the text's first colour to its second by the
 * font's shading ramp, darkened by the glyph's intensity, laid on by its
 * alpha.  The colours are its text codes' (UI_*: the %XY pairs of
 * drawing/textstate.c). */
#ifndef RM_UI_H
#define RM_UI_H
#include <stdint.h>

typedef struct UiCanvas {
    uint32_t *px;                       /* RGBA8 in memory (0xAABBGGRR), w x h, top row first */
    int w, h;
} UiCanvas;

/* a text colour: the top of a letter's cell (prim) and its foot (env) */
typedef struct UiInk { uint8_t top[3], foot[3]; } UiInk;
extern const UiInk UI_INK_MENU;         /* %ry: the menus' rows (red to yellow) */
extern const UiInk UI_INK_CURSOR;       /* %y1 (the highlighted row: yellow-white) */
extern const UiInk UI_INK_WHITE;        /* %ww */
extern const UiInk UI_INK_GREY;         /* %55 */
extern const UiInk UI_INK_TITLE;        /* the menus' title: the game's own (white over orange) */

enum { UI_LEFT, UI_CENTRE, UI_RIGHT };

void ui_clear(UiCanvas *c, uint32_t rgba);
/* a rectangle laid on by its colour's alpha (0xAABBGGRR) */
void ui_fill(UiCanvas *c, int x, int y, int w, int h, uint32_t rgba);
/* a rectangle's edge, t pixels thick */
void ui_frame(UiCanvas *c, int x, int y, int w, int h, int t, uint32_t rgba);
/* text at x (as align says) with its baseline at y, `size` pixels high (the
 * game's: 20 its small font as it is, 40 its large); its width */
int  ui_text(UiCanvas *c, int x, int y, int size, int align, const UiInk *ink, const char *s);
int  ui_text_width(int size, const char *s);
/* an RGBA picture (0xAABBGGRR) laid on by its alpha, scaled to w x h (each
 * pixel the mean of the picture's under it) */
void ui_image(UiCanvas *c, int x, int y, int w, int h, const uint32_t *img, int iw, int ih);

#endif
