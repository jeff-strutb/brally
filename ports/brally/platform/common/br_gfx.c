/* br_gfx.c: the game's drawing (br_gfx.h), over the renderer interface (brr.h).
 *
 * A draw is made with the game's state (g_brGfx), which is turned into the
 * renderer's brr_state for it. A texture is a handle the game keeps: the
 * image it was made from is decoded to RGBA8 once and kept as a renderer
 * texture, found again by its bytes (the font is one image set again for
 * every character drawn, an animated texture cycles through a few frames);
 * the least recently used goes when they are all taken. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"
#include "br_gfx.h"
#include "brr.h"

BrGfxState g_brGfx;                     /* the game's drawing state */

static brr_state s_st;                  /* the renderer's, made from it for each draw */
static int s_w = 640, s_h = 480;
static const int s_lower_left = 1;      /* the game's y runs up from the bottom */
static int s_rw = 640, s_rh = 480;      /* the target (the screen map below) */
static int s_depth_mode;

/* ---- the call log ------------------------------------------------------------- */
/* BR_GLLOG=PATH: during the frames BR_TRACE_FRAMES=A:B selects (script.c),
 * the drawing calls one per line with the vertices expanded. */
int g_plat_tracing;
static FILE *s_gllog;

static void gllog(const char *fmt, ...)
{
    static int init;
    va_list ap;
    if (!g_plat_tracing)
        return;
    if (!init) {
        const char *p = getenv("BR_GLLOG");
        init = 1;
        if (p && (s_gllog = fopen(p, "w")) != NULL)
            setvbuf(s_gllog, NULL, _IONBF, 0);
    }
    if (!s_gllog)
        return;
    va_start(ap, fmt);
    vfprintf(s_gllog, fmt, ap);
    va_end(ap);
    fputc('\n', s_gllog);
}

static void gllog_vtx(const BrGfxVertex *v)
{
    if (g_plat_tracing && s_gllog)
        fprintf(s_gllog, "  v %.4g %.4g z%.4g w%.4g st %.4g %.4g rgba %.4g %.4g %.4g %.4g\n",
                v->x, v->y, v->ooz, v->oow, v->tc[0].sow, v->tc[0].tow, v->r, v->g, v->b, v->a);
}

/* ---- colours: the game's RGBA (red in the top byte) to ARGB ------------------- */
static uint32_t argb(uint32_t c)
{
    return (c & 0xFF) << 24 | c >> 8;
}

/* ---- start-up ------------------------------------------------------------------- */
void br_gfx_shutdown(void) { brr_close(); }

int br_gfx_open(int w, int h)
{
    s_w = w;
    s_h = h;
    g_brGfx.clip = (BrGfxRect){ 0, 0, s_w, s_h };
    g_brGfx.blend = (BrGfxBlend){ 4 /* one */, 0 /* zero */, 4, 0 };
    g_brGfx.alpha_test = 7;     /* always */
    g_brGfx.depth_func = 1;     /* less */
    g_brGfx.depth_mask = 1;
    if (!brr_open(s_w, s_h))
        return 0;
    brr_target(&s_rw, &s_rh);
    return 1;
}

/* ---- the renderer's state, from the game's ------------------------------------------ */
static uint32_t tex_resolve(BrGfxTexture t, int *w, int *h);

static void load_state(const BrGfxState *g)
{
    brr_state *r = &s_st;
    r->cc_fn = g->color.fn; r->cc_factor = g->color.factor; r->cc_local = g->color.local;
    r->cc_other = g->color.other; r->cc_invert = g->color.invert;
    r->ac_fn = g->alpha.fn; r->ac_factor = g->alpha.factor; r->ac_local = g->alpha.local;
    r->ac_other = g->alpha.other; r->ac_invert = g->alpha.invert;
    r->tc_rgb_fn = g->tex.rgb_fn; r->tc_rgb_factor = g->tex.rgb_factor;
    r->tc_alpha_fn = g->tex.alpha_fn; r->tc_alpha_factor = g->tex.alpha_factor;
    r->tc_rgb_invert = g->tex.rgb_invert; r->tc_alpha_invert = g->tex.alpha_invert;
    r->constant = argb(g->constant);
    r->blend_rgb_src = g->blend.rgb_src; r->blend_rgb_dst = g->blend.rgb_dst;
    r->blend_a_src = g->blend.a_src; r->blend_a_dst = g->blend.a_dst;
    r->atest_fn = g->alpha_test;
    r->atest_ref = g->alpha_ref;
    r->depth_mode = g->depth_mode; r->depth_fn = g->depth_func; r->depth_mask = g->depth_mask;
    r->cull = g->cull;
    r->fog_mode = g->fog_mode;
    r->fog_color = argb(g->fog_color);
    memcpy(r->fog_table, g->fog_table, BR_GFX_FOG_TABLE_SIZE);
    r->min_filter = g->min_filter; r->mag_filter = g->mag_filter;
    r->clamp_s = g->clamp_s; r->clamp_t = g->clamp_t;
    r->texture = tex_resolve(g->texture, &r->tex_w, &r->tex_h);
    /* the clip window: the game's y runs up from the bottom */
    r->clip_x0 = g->clip.x0;
    r->clip_x1 = g->clip.x1;
    if (s_lower_left) {
        r->clip_y0 = s_h - g->clip.y1;
        r->clip_y1 = s_h - g->clip.y0;
    } else {
        r->clip_y0 = g->clip.y0;
        r->clip_y1 = g->clip.y1;
    }
    s_depth_mode = g->depth_mode;
}

/* ---- the screen map ---------------------------------------------------------------- */
/* Where each draw goes on a target of any shape, as the wasm lane placed it
 * (ports/brally-wasm/wasm/host/host_glide.m): the game's picture at its own
 * shape, as large as fits, centred.  The renderer takes it as a map table of
 * one entry (brr_xf), set at the swap. */
typedef struct { double ax, bx, ay, by; } xmap;     /* target pixels = a * game pixels + b */
static float s_xt[1][4];

static xmap map_box(void)
{
    double u = fmin((double)s_rw / s_w, (double)s_rh / s_h);
    return (xmap){ u, (s_rw - s_w * u) * 0.5, u, (s_rh - s_h * u) * 0.5 };
}

void plat_pointer_to_game(int *x, int *y)
{
    xmap m = map_box();
    int uw, uh;
    double tx, ty;
    plat_pointer_units(&uw, &uh);         /* (the window's units, not the game's resolution) */
    tx = (double)*x * s_rw / uw;
    ty = (double)*y * s_rh / uh;
    *x = (int)floor((tx - m.bx) / m.ax);
    *y = (int)floor((ty - m.by) / m.ay);
}

static void map_ndc(xmap m, float *T)
{
    T[0] = (float)(2.0 * m.ax / s_rw);
    T[1] = (float)(2.0 * m.bx / s_rw - 1.0);
    T[2] = (float)(-2.0 * m.ay / s_rh);
    T[3] = (float)(1.0 - 2.0 * m.by / s_rh);
}

/* the clip window as a scissor in target pixels */
static void scissor(void)
{
    int x0 = s_st.clip_x0 < 0 ? 0 : s_st.clip_x0, y0 = s_st.clip_y0 < 0 ? 0 : s_st.clip_y0;
    int x1 = s_st.clip_x1 > s_w ? s_w : s_st.clip_x1, y1 = s_st.clip_y1 > s_h ? s_h : s_st.clip_y1;
    long px0, py0, px1, py1;
    xmap m = map_box();
    s_st.xf = 0;
    if (x1 <= x0 || y1 <= y0) {
        s_st.sx0 = s_st.sy0 = s_st.sx1 = s_st.sy1 = 0;
        return;
    }
    px0 = lround(m.ax * x0 + m.bx); px1 = lround(m.ax * x1 + m.bx);
    py0 = lround(m.ay * y0 + m.by); py1 = lround(m.ay * y1 + m.by);
    if (px0 < 0) px0 = 0;
    if (py0 < 0) py0 = 0;
    if (px1 > s_rw) px1 = s_rw;
    if (py1 > s_rh) py1 = s_rh;
    if (px1 <= px0 || py1 <= py0)
        px0 = py0 = px1 = py1 = 0;
    s_st.sx0 = (int32_t)px0; s_st.sy0 = (int32_t)py0;
    s_st.sx1 = (int32_t)px1; s_st.sy1 = (int32_t)py1;
}

void br_gfx_clear(uint32_t color, uint8_t alpha, uint16_t depth)
{
    uint32_t c = (argb(color) & 0x00FFFFFFu) | (uint32_t)alpha << 24;
    gllog("clear %08X %u %u", color, alpha, depth);
    load_state(&g_brGfx);
    scissor();
    brr_clear(c, depth / 65536.0f, 1, s_st.depth_mode != 0, &s_st);
}

void plat_text_swap(void);         /* script_game.c */

void br_gfx_present(void)
{
    gllog("present");
    plat_text_swap();
    map_ndc(map_box(), s_xt[0]);
    brr_xf((const float (*)[4])s_xt, 1);
    brr_present();
    brr_target(&s_rw, &s_rh);           /* the next frame's target */
    plat_pump(0);
}

/* ---- fog ---------------------------------------------------------------------------------- */
/* table entry i covers w = 2^(3 + i/4) / (8 - i%4) */
static float fog_w(int i) { return (float)(pow(2.0, 3.0 + (double)(i >> 2)) / (8 - (i & 3))); }

void br_gfx_fog_linear(uint8_t ft[BR_GFX_FOG_TABLE_SIZE], float nearZ, float farZ)
{
    int i;
    for (i = 0; i < BR_GFX_FOG_TABLE_SIZE; i++) {
        float f = (fog_w(i) - nearZ) / (farZ - nearZ);
        ft[i] = (uint8_t)(f < 0 ? 0 : f > 1 ? 255 : f * 255.0f);
    }
}

/* ---- textures ----------------------------------------------------------------------------- */
static int lod_side(int32_t l) { return 256 >> l; }

static void dims(int32_t lod, int32_t ar, int *w, int *h)
{
    int s = lod_side(lod);
    *w = *h = s;
    if (ar < 3)
        *h = s >> (3 - ar);       /* 8x1, 4x1, 2x1 */
    else if (ar > 3)
        *w = s >> (ar - 3);       /* 1x2, 1x4, 1x8 */
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

static int texel_bytes(int32_t f) { return f >= 8 ? 2 : 1; }

uint32_t br_gfx_image_bytes(int32_t small, int32_t large, int32_t ar, int32_t f)
{
    uint32_t n = 0;
    int32_t l;
    for (l = large; l <= small; l++) {
        int w, h;
        dims(l, ar, &w, &h);
        n += (uint32_t)(w * h * texel_bytes(f));
    }
    return (n + 7) & ~7u;
}

/* The renderer's textures, by the bytes they were decoded from: the same
 * bytes again take the texture already made.  Each is held by the handles
 * made from it (refs) and goes, least recently used first, only when none
 * holds it. */
typedef struct pkept { uint64_t key; int32_t fmt; int w, h; uint32_t id, used; int refs; } pkept;
#define PKEPT_MAX 1536
static pkept s_kept[PKEPT_MAX];
static uint32_t s_kept_clock;

/* a handle: the image's shape and the renderer texture it is held on */
typedef struct ptex { int used; int w, h; int k; } ptex;
#define PTEX_MAX 4096
static ptex s_obj[PTEX_MAX];

static uint64_t bytes_key(const uint8_t *p, uint32_t n)
{
    uint64_t h = 0x9E3779B97F4A7C15ull ^ n, v;      /* eight bytes a step */
    for (; n >= 8; p += 8, n -= 8) {
        memcpy(&v, p, 8);
        h = (h ^ v) * 0x9DDFEA08EB382D69ull;
        h ^= h >> 32;
    }
    if (n) {
        v = 0;
        memcpy(&v, p, n);
        h = (h ^ v) * 0x9DDFEA08EB382D69ull;
        h ^= h >> 32;
    }
    return h;
}

/* the kept textures by key: chains of slot numbers + 1 (0 ends one) */
#define KHASH 2048
static uint16_t s_khead[KHASH], s_knext[PKEPT_MAX];

/* the slot kept for these bytes, or -1 */
static int kept_find(uint64_t key, int32_t fmt, int w, int h)
{
    int k;
    for (k = s_khead[key % KHASH] - 1; k >= 0; k = s_knext[k] - 1)
        if (s_kept[k].key == key && s_kept[k].fmt == fmt && s_kept[k].w == w && s_kept[k].h == h)
            return k;
    return -1;
}

static void kept_link(int k)
{
    uint16_t *head = &s_khead[s_kept[k].key % KHASH];
    s_knext[k] = *head;
    *head = (uint16_t)(k + 1);
}

static void kept_unlink(int k)
{
    uint16_t *at = &s_khead[s_kept[k].key % KHASH];
    while (*at && *at != k + 1)
        at = &s_knext[*at - 1];
    if (*at)
        *at = s_knext[k];
}

/* a slot for a new texture: an empty one, else the least recently used that
 * no handle holds; -1 when every one is held */
static int kept_slot(void)
{
    int k, old = -1;
    for (k = 0; k < PKEPT_MAX; k++) {
        if (!s_kept[k].id)
            return k;
        if (s_kept[k].refs == 0 &&
            (old < 0 || s_kept_clock - s_kept[k].used > s_kept_clock - s_kept[old].used))   /* (by age: the clock wraps) */
            old = k;
    }
    if (old < 0)
        return -1;
    kept_unlink(old);
    brr_texture_free(s_kept[old].id);
    memset(&s_kept[old], 0, sizeof s_kept[old]);
    return old;
}

static void decode(int32_t f, const uint8_t *src, uint8_t *dst, int n)
{
    int i;
    for (i = 0; i < n; i++, dst += 4) {
        uint32_t v;
        switch (f) {
        case 0:  /* RGB_332 */
            v = src[i];
            dst[0] = (uint8_t)((v >> 5) * 255 / 7); dst[1] = (uint8_t)(((v >> 2) & 7) * 255 / 7);
            dst[2] = (uint8_t)((v & 3) * 255 / 3); dst[3] = 255;
            break;
        case 2:  /* ALPHA_8 */
            dst[0] = dst[1] = dst[2] = 255; dst[3] = src[i];
            break;
        case 3:  /* INTENSITY_8 */
            dst[0] = dst[1] = dst[2] = src[i]; dst[3] = 255;
            break;
        case 4:  /* ALPHA_INTENSITY_44 */
            dst[0] = dst[1] = dst[2] = (uint8_t)((src[i] & 15) * 17); dst[3] = (uint8_t)((src[i] >> 4) * 17);
            break;
        case 8:  /* ARGB_8332 */
            v = (uint32_t)src[2 * i] | (uint32_t)src[2 * i + 1] << 8;
            dst[0] = (uint8_t)(((v >> 5) & 7) * 255 / 7); dst[1] = (uint8_t)(((v >> 2) & 7) * 255 / 7);
            dst[2] = (uint8_t)((v & 3) * 255 / 3); dst[3] = (uint8_t)(v >> 8);
            break;
        case 10: /* RGB_565 */
            v = (uint32_t)src[2 * i] | (uint32_t)src[2 * i + 1] << 8;
            dst[0] = (uint8_t)((v >> 11) * 255 / 31); dst[1] = (uint8_t)(((v >> 5) & 63) * 255 / 63);
            dst[2] = (uint8_t)((v & 31) * 255 / 31); dst[3] = 255;
            break;
        case 11: /* ARGB_1555 */
            v = (uint32_t)src[2 * i] | (uint32_t)src[2 * i + 1] << 8;
            dst[0] = (uint8_t)(((v >> 10) & 31) * 255 / 31); dst[1] = (uint8_t)(((v >> 5) & 31) * 255 / 31);
            dst[2] = (uint8_t)((v & 31) * 255 / 31); dst[3] = (v & 0x8000) ? 255 : 0;
            break;
        case 12: /* ARGB_4444 */
            v = (uint32_t)src[2 * i] | (uint32_t)src[2 * i + 1] << 8;
            dst[0] = (uint8_t)(((v >> 8) & 15) * 17); dst[1] = (uint8_t)(((v >> 4) & 15) * 17);
            dst[2] = (uint8_t)((v & 15) * 17); dst[3] = (uint8_t)((v >> 12) * 17);
            break;
        case 13: /* ALPHA_INTENSITY_88 */
            dst[0] = dst[1] = dst[2] = src[2 * i]; dst[3] = src[2 * i + 1];
            break;
        default:
            dst[0] = dst[1] = dst[2] = dst[3] = 255;
            break;
        }
    }
}

uint8_t *br_gfx_image_rgba(const BrGfxTexInfo *info, int *w, int *h)
{
    uint8_t *rgba;
    if (!info || !info->data)
        return NULL;
    dims(info->largeLod, info->aspectRatio, w, h);
    rgba = (uint8_t *)malloc((size_t)*w * (size_t)*h * 4);
    if (rgba)
        decode(info->format, (const uint8_t *)info->data, rgba, *w * *h);
    return rgba;
}

BrGfxTexture br_gfx_texture_set(BrGfxTexture t, const BrGfxTexInfo *info)
{
    int w, h, k;
    uint32_t n;
    uint64_t key;
    uint8_t *zero = NULL;
    const uint8_t *bytes;
    ptex *o;
    if (!info)
        return t;
    if (!t) {
        for (t = 1; t <= PTEX_MAX && s_obj[t - 1].used; t++)
            ;
        if (t > PTEX_MAX)
            return 0;
        s_obj[t - 1] = (ptex){ 1, 0, 0, -1 };
    }
    o = &s_obj[t - 1];
    dims(info->largeLod, info->aspectRatio, &w, &h);
    n = (uint32_t)(w * h * texel_bytes(info->format));
    bytes = (const uint8_t *)info->data;
    if (!bytes)                     /* nothing downloaded yet: texels of zero */
        bytes = zero = (uint8_t *)calloc(1, n);
    if (!bytes)
        return t;
    key = bytes_key(bytes, n);      /* the largest level, as decoded */
    k = kept_find(key, info->format, w, h);
    if (k < 0) {
        uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
        if (rgba && (k = kept_slot()) >= 0) {
            decode(info->format, bytes, rgba, w * h);
            s_kept[k].id = brr_texture(0, rgba, w, h);
            if (!s_kept[k].id)
                k = -1;
            else {
                s_kept[k].key = key;
                s_kept[k].fmt = info->format;
                s_kept[k].w = w;
                s_kept[k].h = h;
                s_kept[k].refs = 0;
                kept_link(k);
            }
        } else {
            k = -1;
        }
        free(rgba);
    }
    free(zero);
    if (k >= 0 && k != o->k) {
        s_kept[k].refs++;
        if (o->k >= 0)
            s_kept[o->k].refs--;
        o->k = k;
    }
    o->w = w;
    o->h = h;
    return t;
}

void br_gfx_texture_free(BrGfxTexture t)
{
    if (t == 0 || t > PTEX_MAX || !s_obj[t - 1].used)
        return;
    if (s_obj[t - 1].k >= 0)
        s_kept[s_obj[t - 1].k].refs--;
    s_obj[t - 1].used = 0;
}

/* the renderer's texture for a handle, and its shape; 0 when it has none */
static uint32_t tex_resolve(BrGfxTexture t, int *w, int *h)
{
    const ptex *o;
    *w = *h = 0;
    if (t == 0 || t > PTEX_MAX || !s_obj[t - 1].used)
        return 0;
    o = &s_obj[t - 1];
    *w = o->w;
    *h = o->h;
    if (o->k < 0)
        return 0;
    s_kept[o->k].used = ++s_kept_clock;
    return s_kept[o->k].id;
}

/* ---- drawing ------------------------------------------------------------------------------ */
static void vert(brr_vertex *o, const BrGfxVertex *v)
{
    int big = s_st.tex_w > s_st.tex_h ? s_st.tex_w : s_st.tex_h;
    float su = big ? 256.0f * (float)s_st.tex_w / (float)big : 256.0f;
    float sv = big ? 256.0f * (float)s_st.tex_h / (float)big : 256.0f;
    float w = v->oow != 0.0f ? 1.0f / v->oow : 1.0f;
    o->x = v->x;
    o->y = s_lower_left ? (float)s_h - v->y : v->y;
    o->z = s_depth_mode == 2 ? (v->oow > 0 ? 1.0f - v->oow : 1.0f) : v->ooz / 65535.0f;
    o->oow = v->oow;
    o->r = v->r; o->g = v->g; o->b = v->b; o->a = v->a;
    o->s = v->tc[0].sow * w / su;
    o->t = v->tc[0].tow * w / sv;
}

/* Triangle setup drops a triangle with no area, and with culling on
 * drops the one facing away: the sign of its area in the coordinates the
 * application passed (before the lower-left origin turns y over).  The
 * start banners, the shadows and every other two-sided model depend on it;
 * drawing both faces left them to fight in the depth buffer. */
static int culled(const BrGfxVertex *a, const BrGfxVertex *b, const BrGfxVertex *c)
{
    float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
    if (area == 0.0f)
        return 1;
    return (s_st.cull == 1 /* negative */ && area < 0.0f)
        || (s_st.cull == 2 /* positive */ && area > 0.0f);
}

void br_gfx_triangle(const BrGfxVertex *a, const BrGfxVertex *b, const BrGfxVertex *c)
{
    brr_vertex v[3];
    gllog("triangle");
    gllog_vtx(a);
    gllog_vtx(b);
    gllog_vtx(c);
    load_state(&g_brGfx);
    if (culled(a, b, c))
        return;
    vert(&v[0], a);
    vert(&v[1], b);
    vert(&v[2], c);
    scissor();
    brr_draw(&s_st, v, 3);
}

void br_gfx_polygon(int n, const BrGfxVertex vl[])
{
    br_gfx_draw(&g_brGfx, n, vl);
}

void br_gfx_draw(const BrGfxState *st, int n, const BrGfxVertex vl[])
{
    brr_vertex v[3 * 64];
    int i, k = 0;
    gllog("polygon %d", n);
    for (i = 0; i < n && i < 16; i++)
        gllog_vtx(&vl[i]);
    load_state(st);
    for (i = 1; i + 1 < n; i++) {
        if (culled(&vl[0], &vl[i], &vl[i + 1]))
            continue;
        if (k == 3 * 64) {
            scissor();
            brr_draw(&s_st, v, k);
            k = 0;
        }
        vert(&v[k++], &vl[0]);
        vert(&v[k++], &vl[i]);
        vert(&v[k++], &vl[i + 1]);
    }
    if (k) {
        scissor();
        brr_draw(&s_st, v, k);
    }
}

void br_gfx_pixels(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int32_t stride, const void *data)
{
    int gy = s_lower_left ? s_h - (int)y - (int)h : (int)y, d[4];
    xmap m = map_box();
    gllog("pixels x %u y %u w %u h %u stride %d", x, y, w, h, stride);
    d[0] = (int)lround(m.ax * x + m.bx);
    d[1] = (int)lround(m.ay * gy + m.by);
    d[2] = (int)lround(m.ax * (x + w) + m.bx);
    d[3] = (int)lround(m.ay * (gy + (int)h) + m.by);
    brr_lfb_write((int)x, gy, (int)w, (int)h, (const uint16_t *)data, stride, d);
}
