/* rmfont.c (port): Top Gear Rally's two fonts, for the app's own screens
 * (ports/remastered/platform/ui.c: the pause screen and the saves), so they
 * are drawn in the game's letters wherever they show, over Boss Rally's races
 * too.  The fonts are the cartridge's, converted when the game was built into
 * the native images the game's own text binds (startup/textures.c, BrTex):
 *
 *   glyphs  the page: texw texels a row (RGBA8 in memory: intensity in each
 *           of r, g and b, alpha in a), two rows of cells (cell texels high):
 *           glyph g < 27 in the second, the rest the first, columns
 *           tbl[g] .. tbl[g + 1]
 *   map     a character's glyph, map[c - 0x21] for '!' .. 0x7F
 *   ramp    the shading down a cell, eight texels a row, a row a texel row of
 *           the cell (the same format): a texel's intensity says how far it
 *           is from the text's second colour (env) to its first (prim)
 *
 * (drawing/textstate.c draws them so: large cell 40, small 20.)  1 when they
 * are there, 0 when the pack is not loaded yet. */
#include "tgr/common.h"
#include "tgr/textures.h"

extern int D_802A17A0[];                /* the large font's columns */
extern int D_802A187C[];                /* the small font's */
extern unsigned char D_802A1740[];      /* a character's glyph */

int tgr_font_get(int large, const unsigned int **glyphs, int *texw, int *cell, int *pad, const int **tbl,
                 const unsigned char **map, const unsigned int **ramp)
{
  const TgrTextures *t = BrTex();

  if (t == 0 || t->font[large] == 0 || t->ramp[large][0] == 0) {
    return 0;
  }
  *glyphs = (const unsigned int *)t->font[large]->rgba;
  *texw = large ? 704 : 392;
  *cell = large ? 40 : 20;
  *pad = large ? 7 : 4;
  *tbl = large ? D_802A17A0 : D_802A187C;
  *map = D_802A1740;
  *ramp = (const unsigned int *)t->ramp[large][0]->rgba;
  return 1;
}
