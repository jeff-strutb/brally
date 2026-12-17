/* tgr_image.c: the cartridge's texels and palettes as native images (tgr_image.h).
 *
 * The builder converts here, once (tgr --convert): the N64's formats (colour-indexed 4
 * and 8-bit with RGBA5551 palettes, intensity, intensity-alpha, RGBA 16 and 32-bit;
 * rows padded to 8 bytes, the odd rows' halves exchanged for the textures a block load
 * brings) become the images the drawer binds directly.  Play only changes the pixels
 * and palettes the game edits, and counts the change. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "tgr_image.h"
#include "pack.h"

/* ---- the formats the lists name (gbi.h's G_IM_FMT_* and G_IM_SIZ_*) ------------- */
enum { FMT_RGBA = 0, FMT_YUV = 1, FMT_CI = 2, FMT_IA = 3, FMT_I = 4 };

/* a palette entry, RGBA5551, as RGBA8 */
static uint32_t entry5551(unsigned c)
{
    return tgr_rgba5551(c);
}

/* ---- what has been converted, by where it came from ---------------------------------- *
 * Within one file's conversion the same texels bound again (the lists name a
 * texture once for each of the tiles that read it, and a track's thousands of
 * lists share its few hundred images) are one image. */
typedef struct {
    const void *src;
    int fmt, siz, w, h, pitch, swapped, n;
    const TgrPalette *pal;
    void *obj;                  /* the TgrImage or the TgrPalette */
    int next;                   /* the next with the same src (index + 1; 0: none) */
} Made;
static Made *s_img, *s_pal;
static int s_nimg, s_cimg, s_npal, s_cpal;
static int *s_ximg, *s_xpal;    /* hash of src -> first entry (index + 1) */
static int s_xcap;

#define XCAP 8192
static unsigned hash_src(const void *p)
{
    uint64_t h = (uint64_t)(uintptr_t)p * 0x9E3779B97F4A7C15ull;
    return (unsigned)(h >> 40) & (XCAP - 1);
}

void tgr_image_scope(void)
{
    if (!s_xcap) {
        s_xcap = XCAP;
        s_ximg = (int *)calloc(XCAP, sizeof(int));
        s_xpal = (int *)calloc(XCAP, sizeof(int));
    }
    memset(s_ximg, 0, XCAP * sizeof(int));
    memset(s_xpal, 0, XCAP * sizeof(int));
    s_nimg = s_npal = 0;
}

static int made_add(Made **arr, int *n, int *cap, int *index, const Made *m)
{
    unsigned h;
    if (!s_xcap)
        tgr_image_scope();
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 256;
        *arr = (Made *)realloc(*arr, (size_t)*cap * sizeof(Made));
    }
    (*arr)[*n] = *m;
    h = hash_src(m->src);
    (*arr)[*n].next = index[h];
    index[h] = ++*n;
    return *n - 1;
}

/* ---- change counts ----------------------------------------------------------------------- *
 * Every count comes from one clock and is never given twice.  The drawer keeps a texture by
 * its object's place and count, and a pack file put back (a car installed again, a track's
 * reset) returns its objects to their counts as converted: those stand for the converted
 * pixels only, and an object of another file at the same place has counts of its own.  The
 * builder's counts are below the game's. */
static uint32_t s_clock;
static uint32_t next_gen(void)
{
    if (!s_clock && !tgr_converting)
        s_clock = 0x80000000u;
    return ++s_clock;
}

/* the bytes [src, src + n) and [s2, s2 + n2) share one */
static int overlaps(const void *src, size_t n, const void *s2, size_t n2)
{
    const uint8_t *a = (const uint8_t *)src, *b = (const uint8_t *)s2;
    return a < b + n2 && b < a + n;
}

/* ---- what reads the same bytes -------------------------------------------------------- *
 * On the console a texture or a palette is its bytes: the car's lists load its parts'
 * texels and palettes from the file, and the paint shop, a pak's decal and the paint
 * colour write those bytes.  Converted, each bind is an object of its own, so the objects
 * made from overlapping bytes in one file are rings (alias), each knowing its bytes (src):
 * a change to one is written back to the bytes and the others are converted from them
 * again. */
#define RING_JOIN(T, a, b)                                                          \
    do {                                                                            \
        T *r_, *t_;                                                                 \
        if ((a) == (b))                                                             \
            break;                                                                  \
        if (!(a)->alias)                                                            \
            (a)->alias = (a);                                                       \
        if (!(b)->alias)                                                            \
            (b)->alias = (b);                                                       \
        for (r_ = (a)->alias; r_ != (a) && r_ != (b); r_ = r_->alias)               \
            ;                                                                       \
        if (r_ == (b))                                                              \
            break;                          /* already one ring */                  \
        t_ = (a)->alias;                                                            \
        (a)->alias = (b)->alias;                                                    \
        (b)->alias = t_;                                                            \
    } while (0)

static void pal_changed(TgrPalette *p)
{
    TgrPalette *a;
    int i;
    p->gen = next_gen();
    if (!p->alias || !p->src)
        return;
    tgr_palette_to_n64(p, (void *)p->src, p->n);
    for (a = p->alias; a != p; a = a->alias) {
        for (i = 0; i < a->n; i++)
            a->c[i] = entry5551((unsigned)a->src[i * 2] << 8 | a->src[i * 2 + 1]);
        a->gen = next_gen();
    }
}

/* ---- palettes -------------------------------------------------------------------------- */
TgrPalette *tgr_palette_new(int n)
{
    TgrPalette *p = (TgrPalette *)tgr_pack_alloc(sizeof(TgrPalette) + (size_t)(n > 0 ? n : 1) * 4);
    p->n = n;
    p->c = (uint32_t *)(p + 1);
    p->gen = next_gen();
    return p;
}

uint32_t *tgr_palette_n64_entries(const void *be16, int n)
{
    const uint8_t *b = (const uint8_t *)be16;
    uint32_t *c = (uint32_t *)tgr_pack_alloc((size_t)(n > 0 ? n : 1) * 4);
    int i;
    for (i = 0; i < n; i++)
        c[i] = entry5551((unsigned)b[i * 2] << 8 | b[i * 2 + 1]);
    return c;
}

TgrPalette *tgr_palette_n64(const void *be16, int n)
{
    Made m;
    TgrPalette *p;
    int i;
    if (!be16 || n <= 0)
        return NULL;
    if (!s_xcap)
        tgr_image_scope();
    for (i = s_xpal[hash_src(be16)]; i; i = s_pal[i - 1].next)
        if (s_pal[i - 1].src == be16 && s_pal[i - 1].n == n)
            return (TgrPalette *)s_pal[i - 1].obj;
    p = tgr_palette_new(n);
    tgr_palette_from_n64(p, be16, n);
    for (i = 0; i < s_npal; i++) {                  /* the others read from some of these bytes */
        TgrPalette *o = (TgrPalette *)s_pal[i].obj;
        if (overlaps(be16, (size_t)n * 2, s_pal[i].src, (size_t)s_pal[i].n * 2)) {
            o->src = (const uint8_t *)s_pal[i].src;
            p->src = (const uint8_t *)be16;
            RING_JOIN(TgrPalette, p, o);
        }
    }
    memset(&m, 0, sizeof m);
    m.src = be16;
    m.n = n;
    m.obj = p;
    made_add(&s_pal, &s_npal, &s_cpal, s_xpal, &m);
    return p;
}

void tgr_palette_set(TgrPalette *p, const uint32_t *c)
{
    memcpy(p->c, c, (size_t)p->n * 4);
    pal_changed(p);
}

void tgr_palette_touch(TgrPalette *p)
{
    pal_changed(p);
}

void tgr_palette_put(TgrPalette *p, int i, uint32_t c)
{
    if (i >= 0 && i < p->n && p->c[i] != c) {
        p->c[i] = c;
        pal_changed(p);
    }
}

void tgr_palette_set5(TgrPalette *p, int i, int r5, int g5, int b5, int a)
{
    unsigned al = (a == 0 || a == 1) ? (a ? 255u : 0u) : tgr_rgba_a(p->c[i]);
    p->c[i] = tgr_rgba(tgr_c5((unsigned)r5), tgr_c5((unsigned)g5), tgr_c5((unsigned)b5), al);
    pal_changed(p);
}

void tgr_palette_get5(const TgrPalette *p, int i, int *r5, int *g5, int *b5, int *a)
{
    uint32_t c = p->c[i];
    if (r5)
        *r5 = (int)tgr_c8to5(tgr_rgba_r(c));
    if (g5)
        *g5 = (int)tgr_c8to5(tgr_rgba_g(c));
    if (b5)
        *b5 = (int)tgr_c8to5(tgr_rgba_b(c));
    if (a)
        *a = tgr_rgba_a(c) >= 128;
}

void tgr_palette_from_n64(TgrPalette *p, const void *be16, int n)
{
    const uint8_t *b = (const uint8_t *)be16;
    int i;
    for (i = 0; i < n && i < p->n; i++)
        p->c[i] = entry5551((unsigned)b[i * 2] << 8 | b[i * 2 + 1]);
    pal_changed(p);
}

void tgr_palette_to_n64(const TgrPalette *p, void *be16, int n)
{
    uint8_t *b = (uint8_t *)be16;
    int i;
    for (i = 0; i < n && i < p->n; i++) {
        uint32_t c = p->c[i];
        unsigned v = tgr_c8to5(tgr_rgba_r(c)) << 11 | tgr_c8to5(tgr_rgba_g(c)) << 6 |
                     tgr_c8to5(tgr_rgba_b(c)) << 1 | (tgr_rgba_a(c) >= 128);
        b[i * 2] = (uint8_t)(v >> 8);
        b[i * 2 + 1] = (uint8_t)v;
    }
}

/* ---- images ---------------------------------------------------------------------------- */
static TgrImage *image_alloc(int w, int h, int indexed)
{
    size_t px = (size_t)w * (size_t)h;
    TgrImage *im;
    if (px == 0)
        px = 1;
    im = (TgrImage *)tgr_pack_alloc(sizeof(TgrImage) + px * (indexed ? 1 : 4) + 16);
    im->w = w;
    im->h = h;
    im->indexed = (uint8_t)indexed;
    im->gen = next_gen();
    if (indexed)
        im->idx = (uint8_t *)(im + 1);
    else
        im->rgba = (uint32_t *)(((uintptr_t)(im + 1) + 15) & ~(uintptr_t)15);
    return im;
}

TgrImage *tgr_image_new(int w, int h)
{
    return image_alloc(w, h, 0);
}

TgrImage *tgr_image_new_indexed(int w, int h, int ci4, const TgrPalette *pal)
{
    TgrImage *im = image_alloc(w, h, 1);
    im->ci4 = (uint8_t)ci4;
    im->pal = pal;
    return im;
}

/* a texel's raw value at (x, y): its bits, or for a 32-bit texel the colour */
static unsigned texel_at(const uint8_t *tex, int pitch, int swapped, int siz, int x, int y)
{
    const uint8_t *row = tex + (size_t)y * (size_t)pitch;
    int xr = (swapped && (y & 1)) ? 4 : 0, o;
    unsigned v;
    switch (siz) {
    case 0:
        v = row[(x >> 1) ^ xr];
        return (x & 1) ? v & 0xF : v >> 4;
    case 1:
        return row[x ^ xr];
    case 2:
        o = (x * 2) ^ xr;
        return (unsigned)row[o] << 8 | row[o + 1];
    default:
        return 0;
    }
}

/* the cartridge's texels converted into the pixels of an image of the layout `fmt'... */
static void convert(int fmt, int siz, int w, int h, int pitch, int swapped, const uint8_t *tex, int ci, uint8_t *idx,
                    uint32_t *rgba)
{
    int x, y;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            unsigned v;
            uint32_t c;
            if (siz == 3) {                           /* 32-bit: the bytes as they lie */
                const uint8_t *p = tex + (size_t)y * (size_t)pitch + (size_t)x * 4;
                rgba[y * w + x] = tgr_rgba(p[0], p[1], p[2], p[3]);
                continue;
            }
            v = texel_at(tex, pitch, swapped, siz, x, y);
            if (ci) {
                idx[y * w + x] = (uint8_t)v;
                continue;
            }
            switch (fmt << 4 | siz) {
            case 0x02:                                /* RGBA16 */
                c = entry5551(v);
                break;
            case 0x30:                                /* IA4 */
                c = tgr_rgba((v >> 1) * 255 / 7, (v >> 1) * 255 / 7, (v >> 1) * 255 / 7, (v & 1) ? 255 : 0);
                break;
            case 0x31:                                /* IA8 */
                c = tgr_rgba((v >> 4) * 17, (v >> 4) * 17, (v >> 4) * 17, (v & 15) * 17);
                break;
            case 0x32:                                /* IA16 */
                c = tgr_rgba(v >> 8, v >> 8, v >> 8, v & 255);
                break;
            case 0x40:                                /* I4 */
                c = tgr_rgba(v * 17, v * 17, v * 17, v * 17);
                break;
            case 0x41:                                /* I8 */
            default:
                c = tgr_rgba(v, v, v, v);
                break;
            }
            rgba[y * w + x] = c;
        }
    }
}

/* (RGBA 4 and 8-bit are never used: the RDP reads them as colour-indexed) */
static int is_ci(int fmt, int siz)
{
    return siz < 2 && (fmt == FMT_CI || fmt == FMT_RGBA);
}

/* the bytes an image's texels span */
static size_t texel_span(int siz, int w, int h, int pitch)
{
    return (size_t)pitch * (size_t)(h - 1) + (size_t)((w * (4 << siz) + 63) / 64) * 8;
}

static void img_changed(TgrImage *im)
{
    TgrImage *a;
    im->gen = next_gen();
    if (!im->alias || !im->src || !im->indexed)
        return;
    tgr_image_to_n64(im, (void *)im->src);
    for (a = im->alias; a != im; a = a->alias) {
        convert(a->fmt, a->siz, a->w, a->h, a->pitch, a->swapped, a->src, a->indexed, a->idx, a->rgba);
        a->gen = next_gen();
    }
}

TgrImage *tgr_image_n64(int fmt, int siz, int w, int h, int pitch, int swapped, const void *texels,
                        const TgrPalette *pal)
{
    Made m;
    TgrImage *im;
    int i, ci = is_ci(fmt, siz);
    if (!texels || w <= 0 || h <= 0)
        return NULL;
    if (!s_xcap)
        tgr_image_scope();
    for (i = s_ximg[hash_src(texels)]; i; i = s_img[i - 1].next) {
        const Made *o = &s_img[i - 1];
        if (o->src == texels && o->fmt == fmt && o->siz == siz && o->w == w && o->h == h && o->pitch == pitch &&
            o->swapped == swapped && o->pal == pal)
            return (TgrImage *)o->obj;
    }
    im = ci ? tgr_image_new_indexed(w, h, siz == 0, pal) : tgr_image_new(w, h);
    im->fmt = (uint8_t)fmt;
    im->siz = (uint8_t)siz;
    im->swapped = (uint8_t)swapped;
    im->pitch = pitch;
    convert(fmt, siz, w, h, pitch, swapped, (const uint8_t *)texels, ci, im->idx, im->rgba);
    for (i = 0; i < s_nimg; i++) {                  /* the others read from some of these texels */
        const Made *o = &s_img[i];
        TgrImage *oi = (TgrImage *)o->obj;
        if (overlaps(texels, texel_span(siz, w, h, pitch), o->src, texel_span(o->siz, o->w, o->h, o->pitch))) {
            oi->src = (const uint8_t *)o->src;
            im->src = (const uint8_t *)texels;
            RING_JOIN(TgrImage, im, oi);
        }
    }
    memset(&m, 0, sizeof m);
    m.src = texels;
    m.fmt = fmt;
    m.siz = siz;
    m.w = w;
    m.h = h;
    m.pitch = pitch;
    m.swapped = swapped;
    m.pal = pal;
    m.obj = im;
    made_add(&s_img, &s_nimg, &s_cimg, s_ximg, &m);
    return im;
}

TgrImage *tgr_image_find(const void *texels)
{
    int i;
    if (!s_xcap || !texels)
        return NULL;
    for (i = s_ximg[hash_src(texels)]; i; i = s_img[i - 1].next)
        if (s_img[i - 1].src == texels)
            return (TgrImage *)s_img[i - 1].obj;
    return NULL;
}

size_t tgr_image_bytes(const TgrImage *im)
{
    return (size_t)im->w * (size_t)im->h * (im->indexed ? 1 : 4);
}

void *tgr_image_frame(const TgrImage *im, const void *texels)
{
    void *px = tgr_pack_alloc(tgr_image_bytes(im) + 16);
    convert(im->fmt, im->siz, im->w, im->h, im->pitch, im->swapped, (const uint8_t *)texels, im->indexed,
            (uint8_t *)px, (uint32_t *)px);
    return px;
}

void tgr_image_set(TgrImage *im, const void *pixels)
{
    memcpy(im->indexed ? (void *)im->idx : (void *)im->rgba, pixels, tgr_image_bytes(im));
    img_changed(im);
}

void tgr_image_touch(TgrImage *im)
{
    img_changed(im);
}

void tgr_image_clear(TgrImage *im)
{
    memset(im->indexed ? (void *)im->idx : (void *)im->rgba, 0, tgr_image_bytes(im));
    img_changed(im);
}

/* a Controller Pak's decal: 4-bit (or 8-bit) indices as the cartridge lays them out */
void tgr_image_from_n64(TgrImage *im, const void *texels)
{
    int x, y;
    if (!im->indexed)
        return;
    for (y = 0; y < im->h; y++)
        for (x = 0; x < im->w; x++)
            im->idx[y * im->w + x] =
                (uint8_t)texel_at((const uint8_t *)texels, im->pitch, im->swapped, im->siz, x, y);
    img_changed(im);
}

void tgr_image_to_n64(const TgrImage *im, void *texels)
{
    uint8_t *tex = (uint8_t *)texels;
    int x, y;
    if (!im->indexed)
        return;
    for (y = 0; y < im->h; y++) {
        int xr = (im->swapped && (y & 1)) ? 4 : 0;
        for (x = 0; x < im->w; x++) {
            uint8_t v = im->idx[y * im->w + x];
            uint8_t *row = tex + (size_t)y * (size_t)im->pitch;
            if (im->siz == 0) {
                uint8_t *p = &row[(x >> 1) ^ xr];
                *p = (x & 1) ? (uint8_t)((*p & 0xF0) | (v & 15)) : (uint8_t)((*p & 0x0F) | (v << 4));
            } else {
                row[x ^ xr] = v;
            }
        }
    }
}
