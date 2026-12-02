/* rmfont.c (port): Top Gear Rally's two fonts, for the app's own screens
 * (ports/remastered/platform/ui.c: the pause screen and the saves), so they
 * are drawn in the game's letters wherever they show, over Boss Rally's races
 * too.  The fonts are the cartridge's (its data, in memory from the start):
 *
 *   glyphs  an IA8 page (4-bit intensity, 4-bit alpha a texel), texw texels a
 *           row, two rows of cells (cell texels high): glyph g < 27 in the
 *           second, the rest the first, columns tbl[g] .. tbl[g + 1]
 *   map     a character's glyph, map[c - 0x21] for '!' .. 0x7F
 *   ramp    the shading down a cell, read as IA8 (the game loads it as 16-bit
 *           texels and reads it through an IA8 tile), eight texels a row, a row
 *           a texel row of the cell: a texel's intensity says how far it is
 *           from the text's second colour (env) to its first (prim)
 *
 * (drawing/textstate.c draws them so: large cell 40, small 20.) */
#include "tgr/common.h"

extern unsigned char D_8028FE00[];      /* the large font's glyph page */
extern unsigned char D_8029DA00[];      /* the small font's */
extern int D_802A17A0[];                /* the large font's columns */
extern int D_802A187C[];                /* the small font's */
extern unsigned char D_802A1740[];      /* a character's glyph */
extern unsigned char D_8028BDF0[];      /* the large font's shading */
extern unsigned char D_8028C070[];      /* the small font's */

void tgr_font_get(int large, const unsigned char **glyphs, int *texw, int *cell, int *pad, const int **tbl,
                  const unsigned char **map, const unsigned char **ramp)
{
  *glyphs = large ? D_8028FE00 : D_8029DA00;
  *texw = large ? 704 : 392;
  *cell = large ? 40 : 20;
  *pad = large ? 7 : 4;
  *tbl = large ? D_802A17A0 : D_802A187C;
  *map = D_802A1740;
  *ramp = large ? D_8028BDF0 : D_8028C070;
}
