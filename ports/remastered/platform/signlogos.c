/* signlogos.c: Top Gear Rally Remastered: the signs in Boss Rally's tracks
 * that carry its studio's or its own logo show, mixed between them, Boss
 * Rally's logo, Top Gear Rally's USA logo and its Japanese one.
 *
 * Each such sign is one of the track's pictures, known by its bytes (the key
 * br_gfx.c decodes a picture under: FNV-1a over its largest level), so it is
 * met wherever the track loads it.  When Boss Rally decodes one (br_gfx.c,
 * tex_resolve), its logo's place in it (the whole picture, or the band its
 * logo stood in) is painted black and the sign's logo drawn there, as large
 * as fits, its proportions kept, its colours taken by area.  A sign made of
 * several pictures side by side (Desert's big sign, four) is painted as one,
 * each picture its own part of it.
 *
 * The logos:
 *   Boss Rally's   the disc's title picture (brlogo.c, rm_br_logo)
 *   USA            the N64 box art's (assets/logo_usa.bmp, in the app)
 *   Japan          the Japanese cartridge's title picture, handed on by the
 *                  start screen as it loads it (rmtitle.c, rm_sign_logo_jpn);
 *                  a sign meant for it keeps its own logo until then */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int rm_br_logo(uint8_t *out, int max_bytes, int *w, int *h);   /* brlogo.c */
int brr_png_write(const char *path, const uint8_t *px, int w, int h, int stride, int order);   /* (brr_png.c) */
#define BRR_PNG_RGBA 0

enum { L_BR, L_USA, L_JPN, L_N };

typedef struct {
    uint64_t key;           /* the picture's bytes */
    int group;              /* the sign it is part of (pictures of one sign choose one logo) */
    int cw, ch, ox;         /* the sign the picture is part of, and where (its x) */
    int x0, y0, x1, y1;     /* the logo's place on the sign, rows from the top as decoded */
    int flip;               /* 1: the picture is drawn its rows the other way up */
    int mirror;             /* 1: its columns run right to left on the screen */
} sign;

static const sign k_signs[] = {
    /* (each the way up the original's own lettering lies in its picture: the
       game shows the picture the way its lettering reads) */
    /* Desert's big sign: Boss Rally's logo across four pictures (upside down) */
    { 0x057edaa81576a678ull, 0, 128, 64, 0,  0, 0, 128, 64, 1, 0 },
    { 0xcfc610a5fc61f99bull, 0, 128, 64, 32, 0, 0, 128, 64, 1, 0 },
    { 0xb9a7d47c06b04205ull, 0, 128, 64, 64, 0, 0, 128, 64, 1, 0 },
    { 0x539f38df40f7b1b8ull, 0, 128, 64, 96, 0, 0, 128, 64, 1, 0 },
    /* Desert's balloon: BOSS across its top */
    { 0x08c0680b3f51c70eull, 1, 32, 32, 0, 1, 1, 31, 12, 0, 0 },
    /* Mountain's Boss Game Studios banner (its lettering upside down) */
    { 0x0f575a7c378847a2ull, 2, 64, 16, 0, 0, 0, 64, 16, 1, 0 },
    /* the bonus track's barrier: BOSS on its dark panel (upside down) */
    { 0x495d97e903752048ull, 3, 64, 16, 0, 21, 3, 52, 13, 1, 0 },
    /* Strip Mine: the Boss Studios, Pier 29 sign (upside down); the small BOSS mark */
    { 0x40169f885252ff2full, 4, 128, 32, 0, 0, 0, 128, 32, 1, 0 },
    { 0x20cf054e5690adc5ull, 5, 16, 64, 0, 0, 48, 16, 62, 0, 0 },
};
#define NGROUP 6
static int s_choice[NGROUP];            /* each sign's logo: 0 not chosen yet, L+1, or -1 none fits */
static float s_stretch[NGROUP];         /* each sign's: the world's length of a step across its picture over one down */
#define FIT 1.35f                       /* a logo fits a sign within this of its shape (the dead space under a quarter) */
float rm_sign_texel_aspect(int idx);    /* rm_signgeom.c: the world's length of a step of s over one of t */

typedef struct { uint8_t *px; int w, h; } pic;   /* RGBA, rows from the top */
static pic s_logo[L_N];
static int s_tried[L_N];

/* ---- the logos ---- */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
static const unsigned char k_usa_bmp[] = {
#embed "../assets/logo_usa.bmp"
};
#pragma clang diagnostic pop

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static int shift_of(uint32_t m) { int s = 0; if (!m) return 0; while (!(m & 1)) { m >>= 1; s++; } return s; }

/* a 32-bit bitmap with its four masks (as sips writes one) */
static void usa_load(void)
{
    const uint8_t *b = k_usa_bmp;
    uint32_t off, mr, mg, mb, ma;
    int32_t w, h;
    int x, y, top;
    if (sizeof k_usa_bmp < 0x46 || b[0] != 'B' || b[1] != 'M' || (b[0x1C] | b[0x1D] << 8) != 32)
        return;
    off = le32(b + 10);
    w = (int32_t)le32(b + 18);
    h = (int32_t)le32(b + 22);
    top = h < 0;
    if (top)
        h = -h;
    mr = le32(b + 0x36); mg = le32(b + 0x3A); mb = le32(b + 0x3E); ma = le32(b + 0x42);
    if (w <= 0 || h <= 0 || off + (uint64_t)w * h * 4 > sizeof k_usa_bmp)
        return;
    s_logo[L_USA].px = (uint8_t *)malloc((size_t)w * h * 4);
    if (!s_logo[L_USA].px)
        return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint32_t v = le32(b + off + ((size_t)(top ? y : h - 1 - y) * w + x) * 4);
            uint8_t *o = s_logo[L_USA].px + ((size_t)y * w + x) * 4;
            o[0] = (uint8_t)((v & mr) >> shift_of(mr));
            o[1] = (uint8_t)((v & mg) >> shift_of(mg));
            o[2] = (uint8_t)((v & mb) >> shift_of(mb));
            o[3] = ma ? (uint8_t)((v & ma) >> shift_of(ma)) : 255;
        }
    s_logo[L_USA].w = w;
    s_logo[L_USA].h = h;
}

/* RGBA 5551, big-endian, to 8 bits a channel */
static void c5551(unsigned v, uint8_t *o)
{
    o[0] = (uint8_t)(((v >> 11) & 31) * 255 / 31);
    o[1] = (uint8_t)(((v >> 6) & 31) * 255 / 31);
    o[2] = (uint8_t)(((v >> 1) & 31) * 255 / 31);
    o[3] = (v & 1) ? 255 : 0;
}

/* Boss Rally's: the game's 16-bit picture, its bottom row first */
static void br_load(void)
{
    int w = 0, h = 0, x, y, max = 1 << 22;
    uint8_t *buf = (uint8_t *)malloc((size_t)max);
    if (!buf)
        return;
    if (rm_br_logo(buf, max, &w, &h) && w > 0 && h > 0 && (s_logo[L_BR].px = (uint8_t *)malloc((size_t)w * h * 4))) {
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                const uint8_t *p = buf + ((size_t)(h - 1 - y) * w + x) * 2;
                uint8_t *o = s_logo[L_BR].px + ((size_t)y * w + x) * 4;
                c5551((unsigned)(p[0] << 8 | p[1]), o);
                o[3] = 255;             /* (every texel opaque: its black is the sign's) */
            }
        s_logo[L_BR].w = w;
        s_logo[L_BR].h = h;
    }
    free(buf);
}

/* Japan's: its 8-bit colour-indexed picture and palette (RGBA 5551, big-endian),
   its bottom row first (the game draws a picture from its foot up) */
void rm_sign_logo_jpn(const unsigned char *ci, const unsigned char *pal, int w, int h)
{
    int x, y;
    if (s_logo[L_JPN].px || !ci || !pal || w <= 0 || h <= 0)
        return;
    s_logo[L_JPN].px = (uint8_t *)malloc((size_t)w * h * 4);
    if (!s_logo[L_JPN].px)
        return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            unsigned c = ci[(size_t)(h - 1 - y) * w + x];
            c5551((unsigned)(pal[c * 2] << 8 | pal[c * 2 + 1]), s_logo[L_JPN].px + ((size_t)y * w + x) * 4);
        }
    s_logo[L_JPN].w = w;
    s_logo[L_JPN].h = h;
}

/* a picture cut to its drawn part: the box of its pixels neither clear nor
   near black (each channel over 24), a pixel round it */
static void crop(pic *p)
{
    int x, y, x0 = p->w, y0 = p->h, x1 = -1, y1 = -1, w, h;
    uint8_t *n;
    for (y = 0; y < p->h; y++)
        for (x = 0; x < p->w; x++) {
            const uint8_t *q = p->px + ((size_t)y * p->w + x) * 4;
            if (q[3] > 16 && (q[0] > 24 || q[1] > 24 || q[2] > 24)) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
        }
    if (x1 < 0)
        return;
    x0 = x0 > 0 ? x0 - 1 : 0;
    y0 = y0 > 0 ? y0 - 1 : 0;
    x1 = x1 < p->w - 1 ? x1 + 1 : x1;
    y1 = y1 < p->h - 1 ? y1 + 1 : y1;
    w = x1 - x0 + 1;
    h = y1 - y0 + 1;
    n = (uint8_t *)malloc((size_t)w * h * 4);
    if (!n)
        return;
    for (y = 0; y < h; y++)
        memcpy(n + (size_t)y * w * 4, p->px + ((size_t)(y0 + y) * p->w + x0) * 4, (size_t)w * 4);
    free(p->px);
    p->px = n;
    p->w = w;
    p->h = h;
}

static const pic *logo(int which)
{
    if (!s_tried[which]) {
        if (which == L_USA)
            usa_load();
        else if (which == L_BR)
            br_load();
        if (s_logo[which].px) {
            crop(&s_logo[which]);
            if (getenv("RM_SIGN_LOG"))
                fprintf(stderr, "rm_sign: logo %d: %d by %d (%.2f wide to 1 high)\n", which, s_logo[which].w, s_logo[which].h,
                        (float)s_logo[which].w / s_logo[which].h);
        }
        s_tried[which] = which != L_JPN || s_logo[which].px;   /* (Japan's: once handed on) */
    }
    return s_logo[which].px ? &s_logo[which] : NULL;
}

/* ---- the painting ---- */
/* the logo's colour over the area of a sign's pixel (its footprint in the logo
   [u0, u1) x [v0, v1)), over black by its alpha */
static void sample(const pic *p, float u0, float v0, float u1, float v1, uint8_t *o)
{
    int x0 = (int)u0, y0 = (int)v0, x1 = (int)(u1 + 0.999f), y1 = (int)(v1 + 0.999f), x, y;
    float r = 0, g = 0, b = 0, n = 0;
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            const uint8_t *q;
            float a;
            if (x < 0 || y < 0 || x >= p->w || y >= p->h)
                continue;
            q = p->px + ((size_t)y * p->w + x) * 4;
            a = q[3] / 255.0f;
            r += q[0] * a;
            g += q[1] * a;
            b += q[2] * a;
            n += 1;
        }
    o[0] = (uint8_t)(n ? r / n : 0);
    o[1] = (uint8_t)(n ? g / n : 0);
    o[2] = (uint8_t)(n ? b / n : 0);
    o[3] = 255;
}

/* the logo for sign s, drawn with the track's texture idx: the one whose shape
   is nearest the logo's place as it stands in the track (its width by the
   world's length of a step across over one down), if within FIT of it; of
   those that fit about as well (within a tenth), the first in an order turned
   by the sign (so like signs share the logos out, the same every time) */
static int choose(const sign *s, int idx)
{
    float r = rm_sign_texel_aspect(idx), want, best = 1e30f, d[L_N];
    int l, k, pick = -1;
    if (r <= 0)
        return -1;
    s_stretch[s->group] = r;
    want = (s->x1 - s->x0) * r / (float)(s->y1 - s->y0);
    for (l = 0; l < L_N; l++) {
        const pic *p = logo(l);
        d[l] = p ? fabsf(logf((float)p->w / p->h / want)) : 1e30f;
        if (d[l] < best)
            best = d[l];
    }
    for (k = 0; k < L_N && pick < 0; k++) {
        l = (s->group + k) % L_N;
        if (d[l] <= best + 0.1f && d[l] <= logf(FIT))
            pick = l;
    }
    if (getenv("RM_SIGN_LOG"))
        fprintf(stderr, "rm_sign: sign %d (texture %d): its logo's place %.2f wide to 1 high; %s\n", s->group, idx, want,
                pick >= 0 && best <= logf(FIT) ? (pick == L_BR ? "Boss Rally's logo" : pick == L_USA ? "the USA logo" : "Japan's logo")
                                               : "no logo fits");
    if (pick < 0 || best > logf(FIT))
        return -1;
    return pick;
}

int rm_sign_paint(unsigned long long key, unsigned char *rgba, int w, int h, int texidx)
{
    size_t i;
    for (i = 0; i < sizeof k_signs / sizeof k_signs[0]; i++) {
        const sign *s = &k_signs[i];
        const pic *p;
        float rw, rh, sc, lw, lh, lx, ly, r;
        int x, y;
        if (s->key != key)
            continue;
        if (!s_choice[s->group]) {
            int c = choose(s, texidx);
            s_choice[s->group] = c < 0 ? -1 : c + 1;
        }
        if (s_choice[s->group] < 0)
            return 0;                   /* (no logo fits it: the sign keeps its own) */
        p = logo(s_choice[s->group] - 1);
        if (!p)
            return 0;
        /* the logo as large as fits the place as it stands (its width by the
           stretch), a pixel's margin round it, centred; in the picture it is
           drawn squeezed by the stretch so it stands in its own proportions */
        r = s_stretch[s->group];
        rw = ((float)(s->x1 - s->x0) - 2) * r;
        rh = (float)(s->y1 - s->y0) - 2;
        sc = rw / p->w < rh / p->h ? rw / p->w : rh / p->h;   /* (the logo's pixel, as it stands) */
        lw = p->w * sc / r;
        lh = p->h * sc;
        lx = s->x0 + ((s->x1 - s->x0) - lw) * 0.5f;
        ly = s->y0 + ((s->y1 - s->y0) - lh) * 0.5f;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                int cx = s->mirror ? s->cw - 1 - (s->ox + x) : s->ox + x;   /* the pixel's place on the sign */
                int cy = s->flip ? s->ch - 1 - y : y;
                uint8_t *o = rgba + ((size_t)y * w + x) * 4;
                if (cx < s->x0 || cx >= s->x1 || cy < s->y0 || cy >= s->y1)
                    continue;
                if (cx < lx || cx + 1 > lx + lw + 1 || cy < ly || cy + 1 > ly + lh + 1) {
                    o[0] = o[1] = o[2] = 0;
                    o[3] = 255;
                    continue;
                }
                sample(p, (cx - lx) * r / sc, (cy - ly) / sc, (cx + 1 - lx) * r / sc, (cy + 1 - ly) / sc, o);
            }
        {   /* (a check: RM_SIGN_DUMP=dir writes each sign painted) */
            const char *dd = getenv("RM_SIGN_DUMP");
            if (dd) {
                char path[600];
                snprintf(path, sizeof path, "%s/%016llx_%dx%d.png", dd, key, w, h);
                brr_png_write(path, rgba, w, h, w * 4, BRR_PNG_RGBA);
            }
        }
        return 1;
    }
    return 0;
}
