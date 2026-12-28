/* brlogo.c: Boss Rally's logo for the start screen's three logos
 * (tgrally/src/menus/rmtitle.c): the disc's own title picture, Title.BMP in
 * Boss Rally's disc folder (host_cd_dir: the first launch makes it, ports/setup/core/
 * disc.c, or package_app.sh), the logo above its copyright line.
 *
 * The file is a Windows bitmap, 24 bits a pixel, rows from the foot.  The logo
 * is its rows from the top to the first band of at least four rows with nothing
 * in them (every channel at most 40 of 255), which on the disc's is rows 0 to
 * 153 (the copyright line follows at 165); its width the whole picture's, cut to
 * a multiple of four (the game's pictures load 16-bit rows in 8-byte lines).
 * Given as the game's native images are (tgr_image.h), RGBA8 with the bytes r, g,
 * b, a in memory, each channel kept to the 5 bits the game's pictures have,
 * its bottom row first (the game draws a picture from its foot up, as its font),
 * every texel opaque: its black stands on the start screen's black. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"

#define BLANK 40                        /* a channel at most this: nothing there */
#define BAND 4                          /* rows of nothing that end the logo */

static unsigned le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

int rm_br_logo(uint8_t *out, int max_bytes, int *w, int *h)
{
    char path[1100];
    FILE *f;
    uint8_t *b;
    long n;
    uint32_t off, bw;
    int32_t bh;
    int x, y, rows = 0, run = 0, seen = 0, ww, stride, top_down;
    snprintf(path, sizeof path, "%s/Title.BMP", host_cd_dir());
    if (!(f = fopen(path, "rb")))
        return 0;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 54 || n > (16l << 20) || !(b = malloc((size_t)n))) {
        fclose(f);
        return 0;
    }
    if (fread(b, 1, (size_t)n, f) != (size_t)n || b[0] != 'B' || b[1] != 'M' || le16(b + 28) != 24 || le32(b + 30) != 0) {
        fclose(f);
        free(b);
        return 0;
    }
    fclose(f);
    off = le32(b + 10);
    bw = le32(b + 18);
    bh = (int32_t)le32(b + 22);
    top_down = bh < 0;
    if (bh < 0)
        bh = -bh;
    stride = (int)((bw * 3 + 3) & ~3u);
    if (bw == 0 || bh == 0 || off + (uint64_t)stride * bh > (uint64_t)n) {
        free(b);
        return 0;
    }
#define PX(xx, yy) (b + off + (size_t)stride * (size_t)(top_down ? (yy) : bh - 1 - (yy)) + (size_t)(xx) * 3)
    for (y = 0; y < bh; y++) {          /* the logo: down to the first band of nothing */
        int blank = 1;
        for (x = 0; x < (int)bw && blank; x++) {
            const uint8_t *p = PX(x, y);
            blank = p[0] <= BLANK && p[1] <= BLANK && p[2] <= BLANK;
        }
        if (!blank) {
            seen = 1;
            run = 0;
            rows = y + 1;
        } else if (seen && ++run >= BAND)
            break;
    }
    ww = (int)bw & ~3;
    if (!rows || ww * rows * 4 > max_bytes) {
        free(b);
        return 0;
    }
    for (y = 0; y < rows; y++)
        for (x = 0; x < ww; x++) {
            const uint8_t *p = PX(x, rows - 1 - y);   /* (blue, green, red); the foot first */
            uint8_t *o = out + ((size_t)y * ww + x) * 4;
            o[0] = (uint8_t)((p[2] >> 3) * 255 / 31);
            o[1] = (uint8_t)((p[1] >> 3) * 255 / 31);
            o[2] = (uint8_t)((p[0] >> 3) * 255 / 31);
            o[3] = 255;
        }
#undef PX
    free(b);
    *w = ww;
    *h = rows;
    return 1;
}
