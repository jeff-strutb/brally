/* tgr_image.h: the game's pictures as the host draws them, converted once by the builder
 * (tgr --convert) from the cartridge's texels and palettes.
 *
 * An image is w by h pixels, top row first, no padding:
 *   - a true-colour one holds RGBA8 pixels (a uint32_t each, whose bytes in memory are
 *     r, g, b, a: what the renderers' rdr_texture takes), or
 *   - a colour-indexed one holds an 8-bit index a pixel and a native palette: its own
 *     (pal), or, when that is NULL, the palette banks the display lists load
 *     (gxPalette): a 4-bit image's index picks its entry in the bank its bind names,
 *     an 8-bit image's index is the entry.
 * A palette is n RGBA8 entries.
 *
 * Whatever changes an image's pixels or a palette's entries while the game runs
 * (the paint shop, the dial's palette, a track's animated textures) does so through
 * the functions below, which count the change (gen) so the drawer builds its texture
 * again.  Nothing here is in the cartridge's formats but the functions named n64:
 * the builder's converters, and the two that carry a Controller Pak's decal. */
#ifndef TGR_NATIVE_IMAGE_H
#define TGR_NATIVE_IMAGE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct TgrPalette {
    uint32_t  gen;          /* counts changes to the entries */
    int       n;            /* entries */
    uint32_t *c;            /* RGBA8: bytes r, g, b, a in memory */
    /* another converted from some of the same cartridge bytes (a ring through them all;
       NULL: none), and those bytes: a change is written back to them and the others
       converted again from them, as on the console all read the same memory */
    const uint8_t *src;
    struct TgrPalette *alias;
} TgrPalette;

typedef struct TgrImage {
    int       w, h;
    uint32_t  gen;          /* counts changes to the pixels */
    uint8_t   indexed;      /* 1: idx holds indices; 0: rgba holds colours */
    uint8_t   ci4;          /* indexed: its indices are a 4-bit image's (0..15), a bank's palette number
                               picks their 16 entries when the image has no palette of its own */
    uint8_t   fmt, siz;     /* the cartridge's layout it was made from (converting its frames again) */
    uint8_t   swapped;      /* ... odd rows' 4-byte halves exchanged */
    int       pitch;        /* ... bytes a row */
    const TgrPalette *pal;  /* indexed: its own palette; NULL: the banks' */
    uint8_t  *idx;          /* w * h indices (indexed) */
    uint32_t *rgba;         /* w * h colours (not indexed) */
    /* as a palette's: another image converted from some of the same texels (the car's
       lists bind its parts' texels as images of their own, the paint shop and a pak's
       decal write the part's), and the texels */
    const uint8_t *src;
    struct TgrImage *alias;
} TgrImage;

/* a colour with its bytes in memory as r, g, b, a */
static inline uint32_t tgr_rgba(unsigned r, unsigned g, unsigned b, unsigned a)
{
    uint8_t v[4];
    uint32_t u;
    v[0] = (uint8_t)r;
    v[1] = (uint8_t)g;
    v[2] = (uint8_t)b;
    v[3] = (uint8_t)a;
    memcpy(&u, v, 4);
    return u;
}
static inline unsigned tgr_rgba_r(uint32_t c) { return ((const uint8_t *)&c)[0]; }
static inline unsigned tgr_rgba_g(uint32_t c) { return ((const uint8_t *)&c)[1]; }
static inline unsigned tgr_rgba_b(uint32_t c) { return ((const uint8_t *)&c)[2]; }
static inline unsigned tgr_rgba_a(uint32_t c) { return ((const uint8_t *)&c)[3]; }
/* a 5-bit channel as the RDP widens it */
static inline unsigned tgr_c5(unsigned v) { return (v & 31) * 255 / 31; }
/* ... and 8 bits back to the 5 it came from */
static inline unsigned tgr_c8to5(unsigned v) { return (v * 31 + 127) / 255; }

/* an RGBA5551 colour, as the game writes its literals, widened */
static inline uint32_t tgr_rgba5551(unsigned c)
{
    return tgr_rgba(tgr_c5(c >> 11), tgr_c5(c >> 6), tgr_c5(c >> 1), (c & 1) ? 255 : 0);
}

/* ---- convert mode (every allocation is the pack's: tgr_pack_alloc) ---------------- */
/* A new file's conversion begins: what the functions below shared by address is not
 * shared with the file before.  (gx_mesh_begin calls it for each model, track and car;
 * tgr_conv_textures for its own.) */
void tgr_image_scope(void);

TgrPalette *tgr_palette_new(int n);                               /* n entries, all clear */
/* n RGBA5551 entries as the cartridge holds them (big-endian), converted; one for the
 * same bytes and count in this file's scope */
TgrPalette *tgr_palette_n64(const void *be16, int n);
/* the same entries as bare native colours, to be copied in later (tgr_palette_set) */
uint32_t *tgr_palette_n64_entries(const void *be16, int n);

TgrImage *tgr_image_new(int w, int h);                            /* true colour, clear */
TgrImage *tgr_image_new_indexed(int w, int h, int ci4, const TgrPalette *pal);
/* The texels of a cartridge image, w by h of them, `pitch' bytes a row, format fmt
 * (G_IM_FMT_*) and size siz (0 4-bit .. 3 32-bit); swapped: the odd rows' halves are
 * exchanged (how block-loaded textures lie).  A colour-indexed one (fmt 2) takes its
 * own palette or none (the banks'). One for the same texels and layout in this
 * file's scope. */
TgrImage *tgr_image_n64(int fmt, int siz, int w, int h, int pitch, int swapped, const void *texels,
                        const TgrPalette *pal);
/* the image converted from the texels at this address (the first of them), NULL if none */
TgrImage *tgr_image_find(const void *texels);
/* A new set of texels for an image of the same layout (a texture's animation frame),
 * as the native pixels tgr_image_set takes: tgr_image_bytes(im) of them */
void *tgr_image_frame(const TgrImage *im, const void *texels);

/* ---- play ------------------------------------------------------------------------ */
size_t tgr_image_bytes(const TgrImage *im);                       /* the size of its pixels */
void tgr_image_set(TgrImage *im, const void *pixels);             /* its pixels replaced (tgr_image_frame's) */
void tgr_image_touch(TgrImage *im);                               /* its pixels were written to */
void tgr_image_clear(TgrImage *im);                               /* all pixels 0 */
void tgr_palette_set(TgrPalette *p, const uint32_t *c);           /* its entries replaced (n of them) */
void tgr_palette_touch(TgrPalette *p);
/* an entry set (counted as a change only when the colour is not the one it held) */
void tgr_palette_put(TgrPalette *p, int i, uint32_t c);
/* an entry set to 5-bit channels (the way the paint shop's colours are: widened as the
 * RDP does), the alpha as it was unless `a' is 0 or 1 */
void tgr_palette_set5(TgrPalette *p, int i, int r5, int g5, int b5, int a);
/* an entry's 5-bit channels, and whether it is opaque */
void tgr_palette_get5(const TgrPalette *p, int i, int *r5, int *g5, int *b5, int *a);

/* a Controller Pak's decal is the cartridge's own 4-bit texels (the format of the save)
 * for an image made from them: its native pixels, or them */
void tgr_image_from_n64(TgrImage *im, const void *texels);
void tgr_image_to_n64(const TgrImage *im, void *texels);
/* a palette as the save holds it: 16-bit RGBA5551 entries, big-endian */
void tgr_palette_from_n64(TgrPalette *p, const void *be16, int n);
void tgr_palette_to_n64(const TgrPalette *p, void *be16, int n);

/* the drawer: the palette banks, and the colour of an indexed pixel */
static inline uint32_t tgr_image_pixel(const TgrImage *im, int x, int y)
{
    int i = y * im->w + x;
    if (!im->indexed)
        return im->rgba[i];
    return im->pal && im->idx[i] < im->pal->n ? im->pal->c[im->idx[i]] : 0;
}
#endif
