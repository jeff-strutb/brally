/* rcp.c: the game's renderer.  It runs the list of drawing commands the
 * game builds each frame (include/tgr/gbi.h: typed records with native
 * pointers) onto a renderer (render/rdr.h).
 *
 * The transform half keeps the matrix stacks, the 32 vertex slots, the
 * lights and look-at directions, the geometry mode, fog and the viewport,
 * transforms and lights each vertex as it is given, and turns triangles into
 * clip-space vertices.  The pixel half keeps the other modes, the combiner,
 * the colour registers and the eight tiles a primitive's texels come from.
 *
 * A texture is the game's own image, decoded where it lies: a command binds
 * an image to one of eight slots with its format, row length, palette, wrap
 * and the window of it that is read (bind_texture), and the decoded texture is
 * kept by that description and the bytes it covers.
 *
 * The game's models (the cartridge's F3DEX words and big-endian vertices) are
 * read into native commands and vertices when the game loads them (gx_mesh_*);
 * the texture loads in them are folded into binds as they are read. */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "pack.h"
#include "tgr_core.h"
#include "tgr/gbi.h"
#include "../render/rdr.h"

/* ---- debugging switches (environment, read once) ------------------------------ *
 *   TGR_RCPLOG=1         log each primitive's state to stderr
 *   TGR_WORLDDUMP=FILE   record the world-placed triangles, the camera and the textures (tools)
 *   TGR_TEXDUMP=DIR      write every decoded texture as a PNG
 *   TGR_ONLYTRIS=N / TGR_SKIPTRIS=N   draw only the first N / skip the first N
 *                        triangles of each frame (to find what draws a region) */
static int s_log, s_only = -1, s_skip;
int tgr_rcp_tri;
uint32_t tgr_vi_ctrl(void);                         /* platform/os/io.c */
uint64_t host_ticks_ns(void);
uint32_t tgr_rcp_frames;                            /* frames finished (TGR_STATS) */
uint64_t tgr_rcp_end_ns, tgr_rcp_end_max_ns;        /* time in rdr_frame_end: the present */

/* The race HUD's state was once written out here, read by byte offset out of the
 * original's car record; the game's records are native structures now, so there is
 * nothing to read through (Remastered still calls this once a finished frame). */
static void hud_state(void)
{
}

static void frame_end(void)
{
    uint64_t t0 = host_ticks_ns(), t;
    hud_state();
    rdr_vi(tgr_vi_ctrl());
    rdr_frame_end();
    t = host_ticks_ns() - t0;
    tgr_rcp_frames++;
    tgr_rcp_end_ns += t;
    if (t > tgr_rcp_end_max_ns)
        tgr_rcp_end_max_ns = t;
}
static const char *s_texdump;
static int s_wdump_on;                              /* TGR_WORLDDUMP (below) */

/* ---- the game's data, as the cartridge lays it out (big-endian) ---------------- */
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* ---- the transform's state -------------------------------------------------------- */
#define G_ZBUFFER            0x00000001
#define G_SHADE              0x00000004
#define G_SHADING_SMOOTH     0x00000200
#define G_CULL_FRONT         0x00001000
#define G_CULL_BACK          0x00002000
#define G_FOG                0x00010000
#define G_LIGHTING           0x00020000
#define G_TEXTURE_GEN        0x00040000
#define G_TEXTURE_GEN_LINEAR 0x00080000

typedef struct { float m[4][4]; } M4;

static M4 s_mv[10];
static int s_mvn;
static M4 s_proj, s_mvp;
static int s_mvp_forced;
static uint32_t s_geom;
static struct { float sx, sy, sz, tx, ty, tz; } s_vp;
static struct { uint8_t col[3]; int8_t dir[3]; } s_light[8];
static int s_nlights = 1;
static int8_t s_lookat[2][3];
static int s_fog_mul, s_fog_ofs;
static struct { int on, tile, level; uint16_t ss, ts; } s_tex;

typedef struct { RdrVtx v; int clip; float wx, wy, wz, ww; int world; uint32_t addr; } Vert;
static Vert s_vtx[32];

static void m4_mul(M4 *r, const M4 *a, const M4 *b)
{
    M4 t;
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            t.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j] +
                        a->m[i][3] * b->m[3][j];
    *r = t;
}

static void m4_load(M4 *r, const Mtx *m)
{
    memcpy(r->m, m->m, sizeof r->m);
}

static void mvp_update(void)
{
    if (s_mvp_forced)
        return;
    m4_mul(&s_mvp, &s_mv[s_mvn], &s_proj);
}

/* a light's direction in model space (the modelview's transpose applied) */
static void model_dir(const int8_t d[3], float out[3])
{
    const M4 *m = &s_mv[s_mvn];
    float x = d[0] / 127.0f, y = d[1] / 127.0f, z = d[2] / 127.0f, l;
    int i;
    for (i = 0; i < 3; i++)
        out[i] = x * m->m[i][0] + y * m->m[i][1] + z * m->m[i][2];
    l = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (l > 0) {
        out[0] /= l;
        out[1] /= l;
        out[2] /= l;
    }
}

static void load_vertices(const Vtx *src, int n, int v0)
{
    float ldir[8][3], lk[2][3];
    int i, k;
    if (s_geom & G_LIGHTING) {
        for (k = 0; k < s_nlights; k++)
            model_dir(s_light[k].dir, ldir[k]);
        model_dir(s_lookat[0], lk[0]);
        model_dir(s_lookat[1], lk[1]);
    }
    for (i = 0; i < n && v0 + i < 32; i++) {
        const Vtx *p = &src[i];
        float x = p->ob[0], y = p->ob[1], z = p->ob[2];
        float s = p->tc[0], t = p->tc[1];
        const uint8_t *c = p->cn;
        Vert *v = &s_vtx[v0 + i];
        const M4 *m = &s_mvp;
        float cx = x * m->m[0][0] + y * m->m[1][0] + z * m->m[2][0] + m->m[3][0];
        float cy = x * m->m[0][1] + y * m->m[1][1] + z * m->m[2][1] + m->m[3][1];
        float cz = x * m->m[0][2] + y * m->m[1][2] + z * m->m[2][2] + m->m[3][2];
        float cw = x * m->m[0][3] + y * m->m[1][3] + z * m->m[2][3] + m->m[3][3];
        v->v.x = cx * s_vp.sx + cw * s_vp.tx;         /* framebuffer pixels, times w */
        v->v.y = -cy * s_vp.sy + cw * s_vp.ty;
        v->v.z = cz;
        v->v.w = cw;
        v->clip = (cx < -cw) | (cx > cw) << 1 | (cy < -cw) << 2 | (cy > cw) << 3 | (cw < 0.001f) << 4;
        v->world = !s_mvp_forced;                     /* the modelview places it in the world */
        v->addr = s_wdump_on ? (uint32_t)(uintptr_t)p : 0;
        if (v->world) {
            const M4 *w = &s_mv[s_mvn];
            v->wx = x * w->m[0][0] + y * w->m[1][0] + z * w->m[2][0] + w->m[3][0];
            v->wy = x * w->m[0][1] + y * w->m[1][1] + z * w->m[2][1] + w->m[3][1];
            v->wz = x * w->m[0][2] + y * w->m[1][2] + z * w->m[2][2] + w->m[3][2];
            v->ww = 1.0f;
        } else {                                      /* a forced matrix: its clip position */
            v->wx = cx;
            v->wy = cy;
            v->wz = cz;
            v->ww = cw;
        }
        if (s_geom & G_LIGHTING) {
            float nv[3] = { (int8_t)c[0] / 127.0f, (int8_t)c[1] / 127.0f, (int8_t)c[2] / 127.0f };
            float r = s_light[s_nlights].col[0], g = s_light[s_nlights].col[1], b = s_light[s_nlights].col[2];
            for (k = 0; k < s_nlights; k++) {
                float d = nv[0] * ldir[k][0] + nv[1] * ldir[k][1] + nv[2] * ldir[k][2];
                if (d > 0) {
                    r += d * s_light[k].col[0];
                    g += d * s_light[k].col[1];
                    b += d * s_light[k].col[2];
                }
            }
            v->v.r = (r > 255 ? 255 : r) / 255.0f;
            v->v.g = (g > 255 ? 255 : g) / 255.0f;
            v->v.b = (b > 255 ? 255 : b) / 255.0f;
            if (s_geom & G_TEXTURE_GEN) {
                float dx = nv[0] * lk[0][0] + nv[1] * lk[0][1] + nv[2] * lk[0][2];
                float dy = nv[0] * lk[1][0] + nv[1] * lk[1][1] + nv[2] * lk[1][2];
                if (s_geom & G_TEXTURE_GEN_LINEAR) {  /* the arc-cosine form */
                    dx = acosf(-(dx < -1 ? -1 : dx > 1 ? 1 : dx)) / 4.0f;
                    dy = acosf(-(dy < -1 ? -1 : dy > 1 ? 1 : dy)) / 4.0f;
                } else {
                    dx = (dx + 1.0f) / 4.0f;
                    dy = (dy + 1.0f) / 4.0f;
                }
                s = dx * s_tex.ss;
                t = dy * s_tex.ts;
                v->v.s = s / 32.0f;
                v->v.t = t / 32.0f;
            }
        } else {
            v->v.r = c[0] / 255.0f;
            v->v.g = c[1] / 255.0f;
            v->v.b = c[2] / 255.0f;
        }
        v->v.a = c[3] / 255.0f;
        if (!((s_geom & G_LIGHTING) && (s_geom & G_TEXTURE_GEN))) {
            v->v.s = s * s_tex.ss / 65536.0f / 32.0f;
            v->v.t = t * s_tex.ts / 65536.0f / 32.0f;
        }
        if (s_geom & G_FOG) {
            float winv = cw > 0 ? 1.0f / cw : 32767.0f, f = cz * winv * s_fog_mul + s_fog_ofs;
            v->v.a = (f < 0 ? 0 : f > 255 ? 255 : f) / 255.0f;
        }
    }
}

/* ---- the pixel half's state --------------------------------------------------------- */
static uint32_t s_omh, s_oml, s_fill;
static const void *s_cimg, *s_zimg;                 /* the colour image and the depth image */
static int s_cimg_w;
static uint32_t s_cc0, s_cc1;
static float s_prim[4], s_env[4], s_fogc[4], s_blendc[4], s_prim_lod;
static int s_scissor[4];
static int s_fb_w, s_fb_h, s_frame_open;

static void rgba32f(uint32_t c, float out[4])
{
    out[0] = (c >> 24) / 255.0f;
    out[1] = ((c >> 16) & 0xFF) / 255.0f;
    out[2] = ((c >> 8) & 0xFF) / 255.0f;
    out[3] = (c & 0xFF) / 255.0f;
}

/* ---- textures: the game's images, as the commands bind them -------------------------- *
 * A texture is bound to one of eight slots (GX_BIND, GX_BIND_WRAP, GX_WINDOW): the
 * image's first texel and bytes a row, its format and texel size, the palette it
 * brings or the palette bank it names, how it wraps, and the window of it that is
 * read.  It is decoded where it lies, to RGBA, and the decoded texture is kept by
 * that description and a hash of the bytes it was decoded from (an image may
 * change). */
typedef struct {
    const uint8_t *img;       /* the first texel of the part of the image used */
    const uint8_t *pal;       /* its own palette (NULL: the banks') */
    int fmt, siz, pitch;      /* format, texel size (0 4-bit .. 3 32-bit), bytes a row */
    int swapped;              /* the odd rows' 4-byte halves are exchanged in the image */
    int palno;                /* a 4-bit image's palette bank */
    int cms, cmt, masks, maskt, shifts, shiftt;
    int s0, t0, w, h;         /* the window: origin in quarter texels, size in texels */
    int hashed, hash_w, hash_h;
    uint64_t hash;            /* the bytes it covers at that size (texture_key) */
} Slot;
static Slot s_slot[8];
static uint16_t s_bank[256];  /* the palette banks: RGBA16 entries */
static uint64_t s_bank_hash[16];

static uint64_t fnv(const uint8_t *p, size_t n, uint64_t h)
{
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

static void palette_banks(int first, int n, const uint8_t *p)
{
    int i, b;
    for (i = 0; i < n && first + i < 256; i++)
        s_bank[first + i] = be16(p + i * 2);
    for (b = first >> 4; b <= (first + n - 1) >> 4 && b < 16; b++)
        s_bank_hash[b] = fnv((const uint8_t *)&s_bank[b * 16], 32, 14695981039346656037ull);
}

static int slot_ci(const Slot *s)
{
    return s->fmt == 2 || (s->fmt == 0 && s->siz < 2);      /* (RGBA 4 and 8-bit are unused: read as colour-indexed) */
}

static int row_bytes(const Slot *s, int w)
{
    int n = s->siz == 0 ? (w + 1) / 2 : w << (s->siz - 1);
    return s->swapped ? (n + 7) & ~7 : n;                  /* a swapped row's halves reach the 8-byte unit's end */
}

/* a texel of the slot at (x, y) in its window's image, as RGBA8 */
static void texel(const Slot *s, int x, int y, uint8_t out[4])
{
    const uint8_t *row = s->img + (size_t)y * s->pitch;
    int xr = (s->swapped && (y & 1)) ? 4 : 0, v, o;
    switch (s->siz) {
    case 0: v = row[(x >> 1) ^ xr]; v = (x & 1) ? v & 0xF : v >> 4; break;
    case 1: v = row[x ^ xr]; break;
    case 2: o = (x * 2) ^ xr; v = row[o] << 8 | row[o + 1]; break;
    default:                                       /* 32-bit: the bytes as they lie */
        out[0] = row[x * 4];
        out[1] = row[x * 4 + 1];
        out[2] = row[x * 4 + 2];
        out[3] = row[x * 4 + 3];
        return;
    }
    if (slot_ci(s)) {
        int idx = s->pal ? v : s->siz == 0 ? (s->palno << 4) | v : v;
        uint16_t c = s->pal ? be16(s->pal + idx * 2) : s_bank[idx];
        if ((s_omh >> 14 & 3) == 3) {        /* IA16 palette */
            out[0] = out[1] = out[2] = (uint8_t)(c >> 8);
            out[3] = (uint8_t)c;
        } else {
            out[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
            out[1] = (uint8_t)(((c >> 6) & 31) * 255 / 31);
            out[2] = (uint8_t)(((c >> 1) & 31) * 255 / 31);
            out[3] = (c & 1) ? 255 : 0;
        }
        return;
    }
    switch (s->fmt << 4 | s->siz) {
    case 0x02:                                     /* RGBA16 */
        out[0] = (uint8_t)(((v >> 11) & 31) * 255 / 31);
        out[1] = (uint8_t)(((v >> 6) & 31) * 255 / 31);
        out[2] = (uint8_t)(((v >> 1) & 31) * 255 / 31);
        out[3] = (v & 1) ? 255 : 0;
        break;
    case 0x30:                                     /* IA4 */
        out[0] = out[1] = out[2] = (uint8_t)((v >> 1) * 255 / 7);
        out[3] = (v & 1) ? 255 : 0;
        break;
    case 0x31:                                     /* IA8 */
        out[0] = out[1] = out[2] = (uint8_t)((v >> 4) * 17);
        out[3] = (uint8_t)((v & 15) * 17);
        break;
    case 0x32:                                     /* IA16 */
        out[0] = out[1] = out[2] = (uint8_t)(v >> 8);
        out[3] = (uint8_t)v;
        break;
    case 0x40:                                     /* I4 */
        out[0] = out[1] = out[2] = out[3] = (uint8_t)(v * 17);
        break;
    case 0x41:                                     /* I8 */
    default:
        out[0] = out[1] = out[2] = out[3] = (uint8_t)v;
        break;
    }
}

/* ---- decoded textures, kept by what they were decoded from ------------------------------ */
#define TEXCACHE 1024                                 /* a power of two */
#define TEXPROBE 8
static struct { uint64_t key; int tex, w, h; uint32_t used; } s_cache[TEXCACHE];
static uint32_t s_cache_clock;
static uint64_t s_cur_key;                            /* the last texture looked up (TGR_WORLDDUMP) */
static FILE *s_wdump;                                 /* TGR_WORLDDUMP: the world geometry, for tools */

/* the size a slot's texture is decoded at: its window, cut to the wrap mask's period */
static void tile_dims(int t, int *w, int *h)
{
    const Slot *s = &s_slot[t];
    int ww = s->w, hh = s->h;
    if (s->masks && (1 << s->masks) < ww)
        ww = 1 << s->masks;
    if (s->maskt && (1 << s->maskt) < hh)
        hh = 1 << s->maskt;
    if (ww < 1)
        ww = 1;
    if (hh < 1)
        hh = 1;
    if (ww > 1024)
        ww = 1024;
    if (hh > 1024)
        hh = 1024;
    *w = ww;
    *h = hh;
}

/* what a slot's texture is decoded from: the image's format and layout, the
 * bytes of the w by h texels (hashed once for as long as the binding stands),
 * and the palette */
static uint64_t texture_key(Slot *s, int w, int h)
{
    uint64_t key = 14695981039346656037ull;
    int d[9] = { s->fmt, s->siz, s->pitch, s->swapped, w, h, s->img != NULL, s->pal != NULL, 0 };
    int ci = slot_ci(s), b;
    if (ci)
        d[8] = (s->pal || s->siz != 0) ? 0 : s->palno;
    key = fnv((const uint8_t *)d, sizeof d, key);
    if (ci) {
        int lut = s_omh >> 14 & 3;
        key = fnv((const uint8_t *)&lut, sizeof lut, key);
    }
    if (!s->hashed || s->hash_w != w || s->hash_h != h) {
        uint64_t hh = 14695981039346656037ull;
        int y, rb = row_bytes(s, w);
        if (s->img)
            for (y = 0; y < h; y++)
                hh = fnv(s->img + (size_t)y * s->pitch, (size_t)rb, hh);
        if (ci && s->pal)
            hh = fnv(s->pal, s->siz == 0 ? 32 : 512, hh);
        s->hash = hh;
        s->hashed = 1;
        s->hash_w = w;
        s->hash_h = h;
    }
    key = fnv((const uint8_t *)&s->hash, sizeof s->hash, key);
    if (ci && !s->pal) {                              /* the banks it reads */
        if (s->siz == 0)
            key = fnv((const uint8_t *)&s_bank_hash[s->palno], 8, key);
        else
            for (b = 0; b < 16; b++)
                key = fnv((const uint8_t *)&s_bank_hash[b], 8, key);
    }
    return key;
}

static int tile_texture(int t, int *pw, int *ph)
{
    Slot *s = &s_slot[t];
    int w, h, x, y, i, slot, oldest_i = 0;
    uint32_t oldest = 0xFFFFFFFFu;
    uint64_t key;
    uint8_t *rgba;
    tile_dims(t, &w, &h);
    key = texture_key(s, w, h);
    slot = (int)(key & (TEXCACHE - 1));
    for (i = 0; i < TEXPROBE; i++) {
        int k = (slot + i) & (TEXCACHE - 1);
        if (s_cache[k].tex && s_cache[k].key == key) {
            s_cache[k].used = ++s_cache_clock;
            s_cur_key = key;
            *pw = s_cache[k].w;
            *ph = s_cache[k].h;
            return s_cache[k].tex;
        }
        if (!s_cache[k].tex) {
            oldest = 0;
            oldest_i = k;
        } else if (s_cache[k].used < oldest) {
            oldest = s_cache[k].used;
            oldest_i = k;
        }
    }
    slot = oldest_i;
    rgba = (uint8_t *)calloc((size_t)w * h, 4);       /* (no image bound: clear) */
    if (s->img)
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                texel(s, x, y, rgba + (y * w + x) * 4);
    s_cur_key = key;
    if (s_wdump) {                                    /* 'X' key w h rgba: each texture once per decode */
        int32_t wh[2] = { w, h };
        fputc('X', s_wdump);
        fwrite(&key, 8, 1, s_wdump);
        fwrite(wh, 4, 2, s_wdump);
        fwrite(rgba, 4, (size_t)w * h, s_wdump);
    }
    if (s_cache[slot].tex)
        rdr_texture_free(s_cache[slot].tex);
    s_cache[slot].tex = rdr_texture(rgba, w, h);
    if (s_texdump) {
        static int n;
        char path[512];
        int brr_png_write(const char *path, const uint8_t *px, int w, int h, int stride, int order);
        int za = 0, q;
        for (q = 0; q < w * h; q++)
            za += rgba[q * 4 + 3] == 0;
        snprintf(path, sizeof path, "%s/tex%04d_h%d_f%d_s%d_%dx%d_a0-%d_pal%d.png", s_texdump, n++, s_cache[slot].tex, s->fmt,
                 s->siz, w, h, za, s->palno);
        brr_png_write(path, rgba, w, h, w * 4, 0);
    }
    s_cache[slot].key = key;
    s_cache[slot].w = w;
    s_cache[slot].h = h;
    s_cache[slot].used = ++s_cache_clock;
    free(rgba);
    *pw = w;
    *ph = h;
    return s_cache[slot].tex;
}

/* a binding's commands */
static void bind_texture(const Gfx *c)
{
    Slot *s = &s_slot[c->x & 7];
    s->fmt = c->y;
    s->siz = c->z & 3;
    s->pitch = (int)c->a;
    s->swapped = c->b & 1;
    if (c->p) {
        s->img = (const uint8_t *)c->p;
        s->pal = NULL;
    } else if (c->b & 2) {                            /* the image of another slot (and its window) */
        const Slot *o = &s_slot[(c->b >> 8) & 7];
        s->img = o->img;
        s->pal = o->pal;
        s->s0 = o->s0;
        s->t0 = o->t0;
        s->w = o->w;
        s->h = o->h;
    }
    s->hashed = 0;
}

static void bind_wrap(const Gfx *c)
{
    Slot *s = &s_slot[c->x & 7];
    s->cms = c->y;
    s->cmt = c->z;
    s->masks = c->a & 0xFF;
    s->maskt = (c->a >> 8) & 0xFF;
    s->shifts = (c->a >> 16) & 0xFF;
    s->shiftt = (c->a >> 24) & 0xFF;
    s->palno = (int)c->b & 15;
    if (c->p)
        s->pal = (const uint8_t *)c->p;
    s->hashed = 0;
}

static void bind_window(const Gfx *c)
{
    Slot *s = &s_slot[c->x & 7];
    s->s0 = (int16_t)c->a;
    s->t0 = (int16_t)(c->a >> 16);
    s->w = (int)(c->b & 0xFFFF);
    s->h = (int)(c->b >> 16);
}

/* ---- the state a primitive draws under ------------------------------------------------- */
static const uint8_t CC_A[16] = { RDR_CC_COMBINED, RDR_CC_TEXEL0, RDR_CC_TEXEL1, RDR_CC_PRIM, RDR_CC_SHADE,
                                  RDR_CC_ENV, RDR_CC_ONE, RDR_CC_NOISE, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO,
                                  RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO };
static const uint8_t CC_B[16] = { RDR_CC_COMBINED, RDR_CC_TEXEL0, RDR_CC_TEXEL1, RDR_CC_PRIM, RDR_CC_SHADE,
                                  RDR_CC_ENV, RDR_CC_KEYCENTER, RDR_CC_K4, RDR_CC_ZERO, RDR_CC_ZERO,
                                  RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO };
static const uint8_t CC_C[32] = { RDR_CC_COMBINED, RDR_CC_TEXEL0, RDR_CC_TEXEL1, RDR_CC_PRIM, RDR_CC_SHADE,
                                  RDR_CC_ENV, RDR_CC_KEYSCALE, RDR_CC_COMBINED_A, RDR_CC_TEXEL0_A,
                                  RDR_CC_TEXEL1_A, RDR_CC_PRIM_A, RDR_CC_SHADE_A, RDR_CC_ENV_A,
                                  RDR_CC_LOD_FRAC, RDR_CC_PRIM_LOD_FRAC, RDR_CC_K5, RDR_CC_ZERO, RDR_CC_ZERO,
                                  RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO,
                                  RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO, RDR_CC_ZERO,
                                  RDR_CC_ZERO, RDR_CC_ZERO };
static const uint8_t CC_D[8] = { RDR_CC_COMBINED, RDR_CC_TEXEL0, RDR_CC_TEXEL1, RDR_CC_PRIM, RDR_CC_SHADE,
                                 RDR_CC_ENV, RDR_CC_ONE, RDR_CC_ZERO };
static const uint8_t AC_ABD[8] = { RDR_CC_COMBINED, RDR_CC_TEXEL0, RDR_CC_TEXEL1, RDR_CC_PRIM, RDR_CC_SHADE,
                                   RDR_CC_ENV, RDR_CC_ONE, RDR_CC_ZERO };
static const uint8_t AC_C[8] = { RDR_CC_LOD_FRAC, RDR_CC_TEXEL0, RDR_CC_TEXEL1, RDR_CC_PRIM, RDR_CC_SHADE,
                                 RDR_CC_ENV, RDR_CC_PRIM_LOD_FRAC, RDR_CC_ZERO };

static int uses_texel(const RdrState *st, int which)
{
    int c, k;
    int t = which ? RDR_CC_TEXEL1 : RDR_CC_TEXEL0, ta = which ? RDR_CC_TEXEL1_A : RDR_CC_TEXEL0_A;
    for (c = 0; c < st->cycle; c++)
        for (k = 0; k < 4; k++)
            if (st->cc.rgb[c][k] == t || st->cc.rgb[c][k] == ta || st->cc.a[c][k] == t)
                return 1;
    return 0;
}

static void fill_tile(RdrTile *rt, int t)
{
    const Slot *s = &s_slot[t];
    int w, h;
    memset(rt, 0, sizeof *rt);
    rt->tex = tile_texture(t, &w, &h);
    rt->w = w;
    rt->h = h;
    rt->s0 = s->s0 / 4.0f;
    rt->t0 = s->t0 / 4.0f;
    rt->sscale = s->shifts <= 10 ? 1.0f / (1 << s->shifts) : (float)(1 << (16 - s->shifts));
    rt->tscale = s->shiftt <= 10 ? 1.0f / (1 << s->shiftt) : (float)(1 << (16 - s->shiftt));
    rt->clamp_s = (s->cms & 2) != 0 || s->masks == 0;
    rt->clamp_t = (s->cmt & 2) != 0 || s->maskt == 0;
    rt->mirror_s = (s->cms & 1) != 0;
    rt->mirror_t = (s->cmt & 1) != 0;
    rt->mask_s = (int16_t)(s->masks ? 1 << s->masks : 0);
    rt->clamp_w = (int16_t)s->w;
    rt->clamp_h = (int16_t)s->h;
    rt->mask_t = (int16_t)(s->maskt ? 1 << s->maskt : 0);
}

static void state(RdrState *st, int tile0)
{
    int cyc = (s_omh >> 20) & 3, c;
    uint32_t bl;
    memset(st, 0, sizeof *st);
    st->cycle = cyc == 1 ? 2 : 1;
    st->cc.rgb[0][0] = CC_A[(s_cc0 >> 20) & 15];
    st->cc.rgb[0][1] = CC_B[(s_cc1 >> 28) & 15];
    st->cc.rgb[0][2] = CC_C[(s_cc0 >> 15) & 31];
    st->cc.rgb[0][3] = CC_D[(s_cc1 >> 15) & 7];
    st->cc.a[0][0] = AC_ABD[(s_cc0 >> 12) & 7];
    st->cc.a[0][1] = AC_ABD[(s_cc1 >> 12) & 7];
    st->cc.a[0][2] = AC_C[(s_cc0 >> 9) & 7];
    st->cc.a[0][3] = AC_ABD[(s_cc1 >> 9) & 7];
    st->cc.rgb[1][0] = CC_A[(s_cc0 >> 5) & 15];
    st->cc.rgb[1][1] = CC_B[(s_cc1 >> 24) & 15];
    st->cc.rgb[1][2] = CC_C[s_cc0 & 31];
    st->cc.rgb[1][3] = CC_D[(s_cc1 >> 6) & 7];
    st->cc.a[1][0] = AC_ABD[(s_cc1 >> 21) & 7];
    st->cc.a[1][1] = AC_ABD[(s_cc1 >> 3) & 7];
    st->cc.a[1][2] = AC_C[(s_cc1 >> 18) & 7];
    st->cc.a[1][3] = AC_ABD[s_cc1 & 7];
    if (st->cycle == 2) {                             /* the second cycle sees the texels
                                                         swapped: its TEXEL0 is texel 1 and its
                                                         TEXEL1 texel 0 */
        static const uint8_t sw[] = { [RDR_CC_TEXEL0] = RDR_CC_TEXEL1, [RDR_CC_TEXEL1] = RDR_CC_TEXEL0,
                                      [RDR_CC_TEXEL0_A] = RDR_CC_TEXEL1_A, [RDR_CC_TEXEL1_A] = RDR_CC_TEXEL0_A };
        int k;
        for (k = 0; k < 4; k++) {
            uint8_t *r = &st->cc.rgb[1][k], *a = &st->cc.a[1][k];
            if (*r < sizeof sw && sw[*r])
                *r = sw[*r];
            if (*a < sizeof sw && sw[*a])
                *a = sw[*a];
        }
    }
    for (c = 0; c < 4; c++) {
        st->prim[c] = s_prim[c];
        st->env[c] = s_env[c];
        st->fog[c] = s_fogc[c];
        st->blend[c] = s_blendc[c];
    }
    st->prim_lod_frac = s_prim_lod;
    if (uses_texel(st, 0))
        fill_tile(&st->tile[0], tile0);
    if (st->cycle == 2 && uses_texel(st, 1)) {
        /* the second texel is the next tile, except with texture LOD on and
           no further level (G_TEXTURE's level 0): then the same tile */
        int lod = (s_omh >> 16) & 1;
        fill_tile(&st->tile[1], (lod && s_tex.level == 0) ? tile0 : (tile0 + 1) & 7);
    }
    if (((s_omh >> 16) & 1) && s_tex.level > 0 && (uses_texel(st, 0) || uses_texel(st, 1))) {
        int k;
        st->lod_levels = s_tex.level + 1;             /* tiles t .. t + level */
        if (st->lod_levels > 8)
            st->lod_levels = 8;
        for (k = 0; k < st->lod_levels; k++)
            fill_tile(&st->lod[k], (tile0 + k) & 7);
    }
    st->filter = ((s_omh >> 12) & 3) == 2;
    bl = s_oml >> 16;
    /* cycle 1's blender: P * A + M * B */
    {
        int p = (bl >> 14) & 3, a = (bl >> 10) & 3, m = (bl >> 6) & 3, b = (bl >> 2) & 3;
        int force = (s_oml & 0x4000) != 0;
        if (p == 3 && a == 2)                         /* fog colour by shade alpha */
            st->fog_blend = 1;
        if (st->cycle == 2) {                         /* the second cycle decides the mix */
            p = (bl >> 12) & 3;
            a = (bl >> 8) & 3;
            m = (bl >> 4) & 3;
            b = bl & 3;
        }
        if (p == 0 && m == 1 && a != 3 && b == 0 && force) {
            st->blend_mode = RDR_BLEND_ALPHA;         /* IN * A + MEM * (1 - A) */
            st->blend_alpha = a;                      /* A: 0 IN, 1 FOG, 2 SHADE */
        } else if (p == 0 && m == 1 && b == 2) {
            st->blend_mode = RDR_BLEND_ADD;
            st->blend_alpha = a == 3 ? 0 : a;
        }
        else if (p == 1 && m == 1)
            st->blend_mode = RDR_BLEND_MEM;
        else
            st->blend_mode = RDR_BLEND_OPAQUE;
    }
    st->alpha_compare = (s_oml & 3) == 1 ? 1 : (s_oml & 3) == 3 ? 2 : 0;
    /* coverage times alpha (CVG_X_ALPHA, the texture-edge modes): a texel's alpha
       scales the pixel's coverage, so anti-aliased it blends by that alpha and
       none drops it (poles, foliage, dust); without anti-aliasing it cuts at half.
       ALPHA_CVG_SEL alone (the opaque-surface modes) makes the pixel's alpha its
       coverage: the combiner's alpha does not thin it. */
    if ((s_oml & 0x1000) && (s_oml & 0x8) && st->blend_mode == RDR_BLEND_OPAQUE) {
        st->blend_mode = RDR_BLEND_ALPHA;
        st->blend_alpha = 0;
        st->alpha_compare = 4;
    } else if (s_oml & 0x1000) {
        st->alpha_compare = st->alpha_compare ? st->alpha_compare : 3;
    }
    st->z_test = (s_geom & G_ZBUFFER) && (s_oml & 0x10);
    st->z_write = (s_geom & G_ZBUFFER) && (s_oml & 0x20);
    st->z_decal = ((s_oml >> 10) & 3) == 3;
    st->aa = (s_oml & 0x8) != 0;
    st->force_bl = (s_oml & 0x4000) != 0;
    st->cvg_dst = (s_oml >> 8) & 3;
    st->cvg_x_alpha = (s_oml & 0x1000) != 0;
    st->rgb_dither = (s_omh >> 6) & 3;
    st->scissor[0] = s_scissor[0];
    st->scissor[1] = s_scissor[1];
    st->scissor[2] = s_scissor[2];
    st->scissor[3] = s_scissor[3];
}

static void frame_open(void)
{
    if (!s_frame_open) {
        rdr_frame_begin(s_fb_w, s_fb_h);
        s_frame_open = 1;
    }
}

/* A pixel is drawn when any of 8 coverage samples (4 sub-scanlines, 2 across)
 * falls inside the triangle, so a mesh seam narrower than a pixel never
 * opens.  A renderer that samples pixel centres covers the same pixels with
 * the triangle grown by half a pixel (its edges pushed out) and cut to its
 * bounding box grown by half a pixel (so a sharp corner cannot spike): the
 * result is a convex polygon, its attributes found perspective-correctly from
 * the triangle.  It is drawn just behind the triangle itself, so it fills a
 * seam but never paints over the neighbour sharing an edge.  Triangles of
 * under a pixel are left alone (the samples mostly miss them).
 * Returns the polygon's vertex count (0: not grown). */
static int cover_like_rdp(const RdrVtx v[3], RdrVtx out[8])
{
    float x[3], y[3], iw[3], nx[3], ny[3], px[16], py[16], qx[16], qy[16];
    float x0, y0, x1, y1, cross;
    int k, n, e;
    for (k = 0; k < 3; k++) {
        if (v[k].w <= 0.001f)
            return 0;                                 /* clipped later: left as is */
        iw[k] = 1.0f / v[k].w;
        x[k] = v[k].x * iw[k];
        y[k] = v[k].y * iw[k];
    }
    cross = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
    if (fabsf(cross) < 2.0f)
        return 0;
    for (k = 0; k < 3; k++) {                         /* edge k: vertex k to k + 1, outward normal */
        int j = (k + 1) % 3, o = (k + 2) % 3;
        float dx = x[j] - x[k], dy = y[j] - y[k], l = sqrtf(dx * dx + dy * dy);
        nx[k] = -dy / l;
        ny[k] = dx / l;
        if (nx[k] * (x[o] - x[k]) + ny[k] * (y[o] - y[k]) > 0) {   /* away from the third vertex */
            nx[k] = -nx[k];
            ny[k] = -ny[k];
        }
    }
    for (k = 0; k < 3; k++) {                         /* vertex k joins edges k - 1 and k */
        int i = (k + 2) % 3;
        float d = 1.0f + nx[i] * nx[k] + ny[i] * ny[k], f = 0.5f / (d < 1e-4f ? 1e-4f : d);
        px[k] = x[k] + (nx[i] + nx[k]) * f;
        py[k] = y[k] + (ny[i] + ny[k]) * f;
    }
    x0 = fminf(x[0], fminf(x[1], x[2])) - 0.5f;
    x1 = fmaxf(x[0], fmaxf(x[1], x[2])) + 0.5f;
    y0 = fminf(y[0], fminf(y[1], y[2])) - 0.5f;
    y1 = fmaxf(y[0], fmaxf(y[1], y[2])) + 0.5f;
    n = 3;
    for (e = 0; e < 4 && n > 0; e++) {                /* cut to the box, one side at a time */
        int m = 0;
        for (k = 0; k < n; k++) {
            int j = (k + 1) % n;
            float dk = e == 0 ? px[k] - x0 : e == 1 ? x1 - px[k] : e == 2 ? py[k] - y0 : y1 - py[k];
            float dj = e == 0 ? px[j] - x0 : e == 1 ? x1 - px[j] : e == 2 ? py[j] - y0 : y1 - py[j];
            if (dk >= 0) {
                qx[m] = px[k];
                qy[m++] = py[k];
            }
            if ((dk >= 0) != (dj >= 0)) {
                float t = dk / (dk - dj);
                qx[m] = px[k] + (px[j] - px[k]) * t;
                qy[m++] = py[k] + (py[j] - py[k]) * t;
            }
        }
        n = m > 8 ? 8 : m;
        memcpy(px, qx, sizeof px);
        memcpy(py, qy, sizeof py);
    }
    for (k = 0; k < n; k++) {                         /* each corner's attributes, from the triangle */
        float l0 = ((x[1] - px[k]) * (y[2] - py[k]) - (y[1] - py[k]) * (x[2] - px[k])) / cross;
        float l1 = ((x[2] - px[k]) * (y[0] - py[k]) - (y[2] - py[k]) * (x[0] - px[k])) / cross;
        float l2 = 1.0f - l0 - l1, q = l0 * iw[0] + l1 * iw[1] + l2 * iw[2], w;
        RdrVtx *o = &out[k];
        if (q <= 1e-6f)
            return 0;
        w = 1.0f / q;
#define PC(f) ((l0 * v[0].f * iw[0] + l1 * v[1].f * iw[1] + l2 * v[2].f * iw[2]) * w)
        o->w = w;
        o->x = px[k] * w;
        o->y = py[k] * w;
        o->z = PC(z);
        o->s = PC(s);
        o->t = PC(t);
        o->r = PC(r);
        o->g = PC(g);
        o->b = PC(b);
        o->a = PC(a);
#undef PC
    }
    return n;
}

static void triangle(int a, int b, int c)
{
    Vert *v[3];
    RdrState st;
    RdrVtx out[3];
    int k, skip;
    if (a >= 32 || b >= 32 || c >= 32)
        return;
    v[0] = &s_vtx[a];
    v[1] = &s_vtx[b];
    v[2] = &s_vtx[c];
    if (v[0]->clip & v[1]->clip & v[2]->clip & 15) {
        if (s_log)
            fprintf(stderr, "offscreen clip %d %d %d\n", v[0]->clip, v[1]->clip, v[2]->clip);
        return;                                       /* wholly off one side */
    }
    {
        /* the facing, from the homogeneous coordinates: det(x, y, w) is the
           screen-space cross product times w0 w1 w2, so it is the same test
           in front of the camera, and it still holds for a triangle reaching
           behind it */
        const RdrVtx *p = &v[0]->v, *q = &v[1]->v, *r = &v[2]->v;
        float det = p->x * (q->y * r->w - r->y * q->w) - p->y * (q->x * r->w - r->x * q->w) +
                    p->w * (q->x * r->y - r->x * q->y);
        if (((s_geom & G_CULL_BACK) && det >= 0) || ((s_geom & G_CULL_FRONT) && det <= 0)) {
            if (s_log)                                /* screen y runs down: clockwise is < 0 */
                fprintf(stderr, "culled geom %08X det %g w %.2f %.2f %.2f\n", s_geom, det, p->w, q->w, r->w);
            return;
        }
    }
    {
        static int count;
        static uint32_t frame = 0xFFFFFFFF;
        if (frame != tgr_frame()) {
            frame = tgr_frame();
            count = 0;
            if (s_log)
                fprintf(stderr, "frame %u\n", frame);
        }
        count++;
        tgr_rcp_tri = count;
        skip = (s_only >= 0 && count > s_only) || count <= s_skip;
    }
    frame_open();
    state(&st, s_tex.tile);
    if (s_wdump) {
        /* 'C' frame proj[16] vp[6] when the projection changes, then 'T' frame textured key world(bits)
           xyzw[12] (world, or clip under a forced matrix) rgba[12] st[6] vertex addresses[3]
           tile: s0 t0 sscale tscale, clamp s/t mirror s/t, mask s/t clamp w/h */
        static uint32_t cam_frame = 0xFFFFFFFF;
        static M4 cam_proj;
        uint32_t fr = tgr_frame();
        float rec[30];
        int32_t textured = st.tile[0].tex != 0, world = v[0]->world | v[1]->world << 1 | v[2]->world << 2;
        int q;
        if (cam_frame != fr || memcmp(&cam_proj, &s_proj, sizeof s_proj)) {   /* each projection in use */
            cam_frame = fr;
            cam_proj = s_proj;
            fputc('C', s_wdump);
            fwrite(&fr, 4, 1, s_wdump);
            fwrite(&s_proj, 4, 16, s_wdump);
            fwrite(&s_vp, 4, 6, s_wdump);
        }
        for (q = 0; q < 3; q++) {
            rec[q * 4] = v[q]->wx;
            rec[q * 4 + 1] = v[q]->wy;
            rec[q * 4 + 2] = v[q]->wz;
            rec[q * 4 + 3] = v[q]->ww;
            rec[12 + q * 4] = v[q]->v.r;
            rec[13 + q * 4] = v[q]->v.g;
            rec[14 + q * 4] = v[q]->v.b;
            rec[15 + q * 4] = v[q]->v.a;
            rec[24 + q * 2] = v[q]->v.s;
            rec[25 + q * 2] = v[q]->v.t;
        }
        if (textured) {                               /* texel 0's own image, not the last tile looked up */
            for (q = 0; q < TEXCACHE; q++)
                if (s_cache[q].tex == st.tile[0].tex) {
                    s_cur_key = s_cache[q].key;
                    break;
                }
        }
        fputc('T', s_wdump);
        fwrite(&fr, 4, 1, s_wdump);
        fwrite(&textured, 4, 1, s_wdump);
        fwrite(&world, 4, 1, s_wdump);
        fwrite(&s_cur_key, 8, 1, s_wdump);
        fwrite(rec, 4, 30, s_wdump);
        for (q = 0; q < 3; q++)
            fwrite(&v[q]->addr, 4, 1, s_wdump);
        {                                             /* how texel 0's tile maps the coordinates */
            const RdrTile *tl = &st.tile[0];
            float ft[4] = { tl->s0, tl->t0, tl->sscale, tl->tscale };
            uint8_t fl[4] = { tl->clamp_s, tl->clamp_t, tl->mirror_s, tl->mirror_t };
            int16_t mk[4] = { tl->mask_s, tl->mask_t, tl->clamp_w, tl->clamp_h };
            fwrite(ft, 4, 4, s_wdump);
            fwrite(fl, 1, 4, s_wdump);
            fwrite(mk, 2, 4, s_wdump);
        }
    }
    if (s_log)
        fprintf(stderr, "tri #%d geom %08X omh %08X oml %08X cc %06X %08X tex %d %dx%d tex1 %d x %.1f %.1f %.1f y %.2f %.2f %.2f w %.2f %.2f %.2f\n",
                tgr_rcp_tri, s_geom, s_omh, s_oml, s_cc0, s_cc1, st.tile[0].tex, st.tile[0].w, st.tile[0].h, st.tile[1].tex,
                v[0]->v.x / v[0]->v.w, v[1]->v.x / v[1]->v.w, v[2]->v.x / v[2]->v.w,
                v[0]->v.y / v[0]->v.w, v[1]->v.y / v[1]->v.w, v[2]->v.y / v[2]->v.w, v[0]->v.w, v[1]->v.w, v[2]->v.w);
    for (k = 0; k < 3; k++) {
        out[k] = v[k]->v;
        if (!(s_geom & G_SHADING_SMOOTH)) {           /* flat: the first vertex's colour */
            out[k].r = v[0]->v.r;
            out[k].g = v[0]->v.g;
            out[k].b = v[0]->v.b;
        }
    }
    if (skip)
        return;
    if (!rdr_covers() && st.z_test && !st.z_decal && (st.blend_mode == RDR_BLEND_OPAQUE || st.alpha_compare == 4)) {
        RdrVtx poly[8], fan[18];                      /* not translucent: the coverage first */
        int n = cover_like_rdp(out, poly), m = 0;
        for (k = 0; k < n; k++)
            poly[k].z += 2e-4f * poly[k].w;           /* a hair behind the triangle */
        for (k = 1; k + 1 < n; k++) {
            fan[m++] = poly[0];
            fan[m++] = poly[k];
            fan[m++] = poly[k + 1];
        }
        if (m)
            rdr_triangles(&st, fan, m);
    }
    rdr_triangles(&st, out, 3);
}

/* ---- rectangles ------------------------------------------------------------------------ *
 * corners in 10.2 (x0 y0 the upper left, x1 y1 the lower right); a textured
 * one's s t in 10.5 and steps in 5.10 */
static void rect_tex(int tile, uint32_t ul, uint32_t lr, uint32_t st0, uint32_t steps)
{
    RdrState st;
    float x0 = (ul & 0xFFF) / 4.0f, y0 = ((ul >> 16) & 0xFFF) / 4.0f;
    float x1 = (lr & 0xFFF) / 4.0f, y1 = ((lr >> 16) & 0xFFF) / 4.0f;
    int cyc = (s_omh >> 20) & 3;
    float s = (int16_t)(st0 >> 16) / 32.0f, t = (int16_t)st0 / 32.0f;
    float dsdx = (int16_t)(steps >> 16) / 1024.0f, dtdy = (int16_t)steps / 1024.0f;
    frame_open();
    state(&st, tile);
    if (s_log)
        fprintf(stderr, "texrect cyc %d omh %08X oml %08X cc %06X %08X slot%d fmt %d siz %d pitch %d mask %d/%d blend %d ac %d tex %d %dx%d\n",
                cyc, s_omh, s_oml, s_cc0, s_cc1, tile, s_slot[tile].fmt, s_slot[tile].siz, s_slot[tile].pitch,
                s_slot[tile].masks, s_slot[tile].maskt, st.blend_mode, st.alpha_compare,
                st.tile[0].tex, st.tile[0].w, st.tile[0].h);
    if (cyc == 2) {                                   /* copy mode: inclusive, 4 texels a step */
        dsdx /= 4.0f;
        x1 += 1;
        y1 += 1;
        st.cycle = 1;
        memset(&st.cc, 0, sizeof st.cc);
        st.cc.rgb[0][0] = st.cc.rgb[0][1] = st.cc.rgb[0][2] = RDR_CC_ZERO;
        st.cc.rgb[0][3] = RDR_CC_TEXEL0;
        st.cc.a[0][0] = st.cc.a[0][1] = st.cc.a[0][2] = RDR_CC_ZERO;
        st.cc.a[0][3] = RDR_CC_TEXEL0;
        fill_tile(&st.tile[0], tile);
        st.blend_mode = RDR_BLEND_OPAQUE;
        st.alpha_compare = (s_oml & 3) ? 1 : 0;
        st.filter = 0;                                /* copy mode does not filter */
        st.z_test = st.z_write = 0;
    } else {
        st.z_test = 0;                                /* rectangles take the primitive depth: unused */
        if (!st.tile[0].tex)
            fill_tile(&st.tile[0], tile);
    }
    rdr_rect(&st, x0, y0, x1, y1, s, t, dsdx, dtdy, 0, NULL);
}

static void rect_fill(uint32_t ul, uint32_t lr)
{
    RdrState st;
    float x0 = (ul & 0xFFF) / 4.0f, y0 = ((ul >> 16) & 0xFFF) / 4.0f;
    float x1 = (lr & 0xFFF) / 4.0f, y1 = ((lr >> 16) & 0xFFF) / 4.0f;
    int cyc = (s_omh >> 20) & 3;
    frame_open();
    if (s_log)
        fprintf(stderr, "fillrect cyc %d %.0f,%.0f-%.0f,%.0f fill %08X cimg %p zimg %p cc %06X %08X prim %.2f %.2f %.2f oml %08X\n",
                cyc, x0, y0, x1, y1, s_fill, s_cimg, s_zimg, s_cc0, s_cc1, s_prim[0], s_prim[1], s_prim[2], s_oml);
    if (cyc == 3 && s_cimg == s_zimg) {               /* the depth buffer filled: a depth clear */
        rdr_clear_depth();
        return;
    }
    if (cyc == 3 && s_cimg != s_zimg) {
        /* a 16-bit fill writes the colour's high half to even pixels and its low half
         * to odd ones: the car-select stat bars set only the low half (green and black
         * columns) */
        uint16_t hl[2] = { (uint16_t)(s_fill >> 16), (uint16_t)s_fill };
        float cc[2][4];
        int k, x, xa = (int)x0, xb = (int)x1;
        for (k = 0; k < 2; k++) {
            cc[k][0] = ((hl[k] >> 11) & 31) / 31.0f;
            cc[k][1] = ((hl[k] >> 6) & 31) / 31.0f;
            cc[k][2] = ((hl[k] >> 1) & 31) / 31.0f;
            cc[k][3] = (float)(hl[k] & 1);            /* the alpha bit: full coverage, or none */
        }
        memset(&st, 0, sizeof st);
        st.scissor[0] = s_scissor[0];
        st.scissor[1] = s_scissor[1];
        st.scissor[2] = s_scissor[2];
        st.scissor[3] = s_scissor[3];
        if (hl[0] == hl[1]) {
            rdr_rect(&st, x0, y0, x1 + 1, y1 + 1, 0, 0, 0, 0, 1, cc[0]);
            return;
        }
        for (x = xa; x <= xb; x++)
            rdr_rect(&st, (float)x, y0, (float)(x + 1), y1 + 1, 0, 0, 0, 0, 1, cc[x & 1]);
        return;
    }
    state(&st, 0);                                    /* 1/2-cycle: the combiner's colour */
    st.tile[0].tex = st.tile[1].tex = 0;
    rdr_rect(&st, x0, y0, x1, y1, 0, 0, 0, 0, 2, NULL);
}

/* ---- the game's models, read when they are loaded ----------------------------------- *
 * A model (a car, the track, a menu icon) comes off the cartridge as F3DEX
 * words and big-endian vertices.  When the game has loaded one it names its
 * lists and animated vertices (gx_mesh_*) and they are read once, into native
 * commands and native vertices (Vtx): a command that takes vertices points
 * at the native ones.  The game finds a list's commands by the address of the
 * list it was loaded as (gx_data_list), as it finds any loaded asset.  A
 * vertex array the game itself fills (a menu's ring) is not read: its list
 * is named live, and its commands point at the game's own array. */
typedef struct {
    const GfxData *src;
    Gfx *cmd;                 /* its commands; NULL: not loaded */
    int n;
    int batch;                /* the load that named it last */
} DataList;
static DataList *s_dl;
static int s_ndl, s_capdl;

/* a stretch of a model's vertices, read to native ones */
typedef struct {
    const uint8_t *src;       /* the file's first vertex */
    int n;
    Vtx *vtx;
} VtxRun;
static VtxRun *s_run;         /* by src */
static int s_nrun;

/* the load being made: its lists, the vertices wanted, and the stretch of
 * memory it replaces */
typedef struct { const GfxData *dl; int live; } Pend;
typedef struct { const uint8_t *src; int n; } VtxWant;
static Pend *s_pend;
static VtxWant *s_want;
static int s_npend, s_cappend, s_nwant, s_capwant, s_batch;
static const uint8_t *s_lo, *s_hi;

/* What a model is read into: the heap as the game plays; while the builder
 * converts (tgr --convert), the pack, which keeps it and is never freed from. */
static void *mesh_mem(size_t n)
{
    return tgr_converting ? tgr_pack_alloc(n) : malloc(n);
}

static void mesh_release(void *p)
{
    if (!tgr_converting)
        free(p);
}

static int dl_len(const GfxData *d)
{
    int n = 0;
    while (n < 65536 && (be32((const uint8_t *)&d[n]) >> 24) != 0xB8)
        n++;
    return n + 1;
}

static int dl_find(const GfxData *d)
{
    uintptr_t h = ((uintptr_t)d >> 3) * 0x9E3779B97F4A7C15ull;
    int i;
    if (!s_capdl) {
        s_capdl = 4096;
        s_dl = (DataList *)calloc((size_t)s_capdl, sizeof *s_dl);
    }
    for (i = (int)(h >> 40) & (s_capdl - 1);; i = (i + 1) & (s_capdl - 1))
        if (s_dl[i].src == d || !s_dl[i].src)
            return i;
}

static void dl_grow(void)
{
    DataList *old = s_dl;
    int n = s_capdl, i;
    s_capdl *= 2;
    s_dl = (DataList *)calloc((size_t)s_capdl, sizeof *s_dl);
    for (i = 0; i < n; i++)
        if (old[i].src)
            s_dl[dl_find(old[i].src)] = old[i];
    free(old);
}

static const void *word_ptr(uint32_t a);
/* the memory a model's file addresses name (gx_mesh_base) */
static struct { uint32_t addr, size; const void *mem; } s_base[8];
static int s_nbase;
void gx_mesh_base(uint32_t addr, const void *mem, uint32_t size)
{
    int i;
    for (i = 0; i < s_nbase && s_base[i].addr != addr; i++)
        ;
    if (i == 8)
        return;
    if (i == s_nbase)
        s_nbase++;
    s_base[i].addr = addr;
    s_base[i].size = size;
    s_base[i].mem = mem;
}
static void read_plain(Gfx *g, uint32_t w0, uint32_t w1);

/* ---- the cartridge's texture loads, folded into binds ----------------------------------- *
 * The lists on the cartridge load a texture the way the console's texture
 * memory wants: an image to a span of it (a block, or a tile of rows), a tile
 * naming a span, its format and row length, and the window read.  Reading a list
 * follows those commands, as the loads reach the tiles, and says what each tile
 * comes to: which image, from which byte, how long its rows are -- a bind.  The
 * drawer never sees the loads.  A palette load is a palette bank set.
 * Tiles 0-4 are the textures a list draws with; 5-7 only load.  A list starts
 * as the game leaves the loading tiles: 7 at the store's start, 6 and 5 at the
 * two palette places (entries 0xF0 and 0). */
enum { LD_BLOCK, LD_TILE };
typedef struct {
    const uint8_t *img;       /* the image */
    int kind, tmem, words;    /* where it went, in 8-byte units */
    int siz, img_w;           /* the image's texel size and width */
    int uls, ult, dxt;        /* block: the first texel and the step */
    int line, x0, y0;         /* tile: the rows' length in the store, the first texel */
} FoldLoad;
#define FOLD_LOADS 16
typedef struct Fold {
    Gfx *out;
    int n, cap;
    struct { const uint8_t *img; int siz, w; } timg;
    struct {
        int fmt, siz, line, tmem, pal, cmt, maskt, shiftt, cms, masks, shifts;
        int set;              /* named by a SETTILE in this list */
    } tile[8];
    FoldLoad load[FOLD_LOADS];           /* newest last */
    int nload;
} Fold;

static Fold *fold_new(void)
{
    Fold *f = (Fold *)calloc(1, sizeof *f);
    f->tile[5].tmem = 0x100;
    f->tile[6].tmem = 0x1F0;
    return f;
}

static Gfx *fold_emit(Fold *f)
{
    Gfx *g;
    if (f->n == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 64;
        f->out = (Gfx *)realloc(f->out, (size_t)f->cap * sizeof(Gfx));
    }
    g = &f->out[f->n++];
    memset(g, 0, sizeof *g);
    return g;
}

static Gfx *fold_finish(Fold *f, int *n)
{
    size_t bytes = (size_t)(f->n ? f->n : 1) * sizeof(Gfx);
    Gfx *out = (Gfx *)mesh_mem(bytes);
    if (f->n)
        memcpy(out, f->out, bytes);
    *n = f->n;
    free(f->out);
    free(f);
    return out;
}

static void fold_add_load(Fold *f, const FoldLoad *nl)
{
    int i, j;
    for (i = j = 0; i < f->nload; i++) {              /* a load wholly under the new one is gone */
        const FoldLoad *o = &f->load[i];
        if (o->tmem >= nl->tmem && o->tmem + o->words <= nl->tmem + nl->words)
            continue;
        f->load[j++] = *o;
    }
    f->nload = j;
    if (f->nload == FOLD_LOADS) {
        memmove(f->load, f->load + 1, sizeof f->load[0] * (FOLD_LOADS - 1));
        f->nload--;
    }
    f->load[f->nload++] = *nl;
}

/* the bind of tile t: the image its store span was loaded from */
static void fold_bind(Fold *f, int t)
{
    int tmem = f->tile[t].tmem, pitch = f->tile[t].line * 8, swapped = 0, flags = 0, i;
    const uint8_t *img = NULL;
    Gfx *g;
    for (i = f->nload - 1; i >= 0 && !img; i--) {
        const FoldLoad *l = &f->load[i];
        int off = tmem - l->tmem, bpp = l->siz == 0 ? 4 : 4 << l->siz;
        if (off < 0 || off >= l->words)
            continue;
        if (l->kind == LD_BLOCK) {
            /* a block is laid as the image is: rows of the tile's length.  The block
               step says whether the load exchanges the odd rows' halves (a tile reads
               them exchanged): with none, the image is stored that way */
            img = l->img + (size_t)(l->ult * l->img_w + l->uls) * bpp / 8 + (size_t)off * 8;
            swapped = l->dxt == 0;
        } else if (l->line > 0) {
            int row = off / l->line, unit = off % l->line;
            img = l->img + ((size_t)(l->y0 + row) * l->img_w + l->x0) * bpp / 8 + (size_t)unit * 8;
            pitch = l->img_w * bpp / 8;
        }
    }
    if (!img && tmem == 0 && t != 0)                  /* what the game loaded for tile 0 */
        flags = 2;
    g = fold_emit(f);
    g->op = GX_BIND;
    g->x = (uint8_t)t;
    g->y = (uint8_t)f->tile[t].fmt;
    g->z = (uint8_t)f->tile[t].siz;
    g->a = (uint32_t)pitch;
    g->b = (uint32_t)(swapped | flags);
    g->p = img;
    g = fold_emit(f);
    g->op = GX_BIND_WRAP;
    g->x = (uint8_t)t;
    g->y = (uint8_t)f->tile[t].cms;
    g->z = (uint8_t)f->tile[t].cmt;
    g->a = (uint32_t)f->tile[t].masks | (uint32_t)f->tile[t].maskt << 8 | (uint32_t)f->tile[t].shifts << 16 |
           (uint32_t)f->tile[t].shiftt << 24;
    g->b = (uint32_t)f->tile[t].pal;
}

/* a load reaches the tiles named over its span: they bind again */
static void fold_loaded(Fold *f, const FoldLoad *l)
{
    int t;
    fold_add_load(f, l);
    for (t = 0; t < 5; t++)
        if (f->tile[t].set && f->tile[t].tmem >= l->tmem && f->tile[t].tmem < l->tmem + l->words)
            fold_bind(f, t);
}

static void fold_cmd(Fold *f, int op, uint32_t w0, uint32_t w1);

static void read_cmd(Fold *f, uint32_t w0, uint32_t w1);

static const Gfx s_end_list[1] = { { GX_END } };

/* the commands a loaded list was read to */
Gfx *gx_data_list(const GfxData *d)
{
    static int reported;
    if (!d)
        return NULL;
    if (s_capdl) {
        DataList *e = &s_dl[dl_find(d)];
        if (e->src == d && e->cmd)
            return e->cmd;
    }
    if (reported++ < 16)
        fprintf(stderr, "tgr: display list %p was never loaded\n", (const void *)d);
    return (Gfx *)s_end_list;
}

/* how many commands a loaded list was read to (0: it was not) */
int gx_data_list_len(const GfxData *d)
{
    if (d && s_capdl) {
        DataList *e = &s_dl[dl_find(d)];
        if (e->src == d && e->cmd)
            return e->n;
    }
    return 0;
}

/* a list the builder read (tgr --convert) and the pack holds: the game finds it as one it loaded */
void gx_data_list_set(const GfxData *d, Gfx *cmd, int n)
{
    DataList *e;
    if (!d)
        return;
    if (s_ndl * 2 >= s_capdl && s_capdl)
        dl_grow();
    e = &s_dl[dl_find(d)];
    if (e->src != d) {
        e->src = d;
        s_ndl++;
    }
    e->cmd = cmd;
    e->n = n;
}

/* a command given as the cartridge's two words (the game's tables of them) */
void gx_cmd_read(Gfx *g, unsigned int w0, unsigned int w1)
{
    read_plain(g, w0, w1);
}

/* the run a file's vertex was read in (NULL: none was) */
static const VtxRun *run_at(const uint8_t *p)
{
    int lo = 0, hi = s_nrun - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const VtxRun *r = &s_run[mid];
        if (p < r->src)
            hi = mid - 1;
        else if (p >= r->src + (size_t)r->n * 16)
            lo = mid + 1;
        else
            return r;
    }
    return NULL;
}

/* the native vertex a file's vertex was read to (NULL: not one that was) */
Vtx *gx_vtx_native(const void *src)
{
    const VtxRun *r = run_at((const uint8_t *)src);
    return r ? &r->vtx[((const uint8_t *)src - r->src) / 16] : NULL;
}

/* n of a file's vertices (big-endian, 16 bytes each) as native ones */
static void vtx_read(Vtx *d, const uint8_t *q, int n)
{
    int k;
    for (k = 0; k < n; k++, d++, q += 16) {
        d->ob[0] = (int16_t)be16(q);
        d->ob[1] = (int16_t)be16(q + 2);
        d->ob[2] = (int16_t)be16(q + 4);
        d->flag = be16(q + 6);
        d->tc[0] = (int16_t)be16(q + 8);
        d->tc[1] = (int16_t)be16(q + 10);
        d->cn[0] = q[12];
        d->cn[1] = q[13];
        d->cn[2] = q[14];
        d->cn[3] = q[15];
    }
}

static int run_cmp(const void *a, const void *b)
{
    const uint8_t *x = ((const VtxRun *)a)->src, *y = ((const VtxRun *)b)->src;
    return x < y ? -1 : x > y;
}

static int want_cmp(const void *a, const void *b)
{
    const uint8_t *x = ((const VtxWant *)a)->src, *y = ((const VtxWant *)b)->src;
    return x < y ? -1 : x > y;
}

static int in_region(const void *p)
{
    return (const uint8_t *)p >= s_lo && (const uint8_t *)p < s_hi;
}

/* A load begins: what was read from [lo, hi) before (a model's buffer being
 * loaded again) is gone.  The renderer is held off until it ends. */
void gx_mesh_begin(const void *lo, const void *hi)
{
    int i, j;
    if (!tgr_converting)
        tgr_gfx_lock();
    s_lo = (const uint8_t *)lo;
    s_hi = (const uint8_t *)hi;
    s_batch++;
    s_npend = s_nwant = 0;
    if (s_lo >= s_hi)
        return;
    for (i = 0; i < s_capdl; i++)
        if (s_dl[i].src && s_dl[i].cmd && in_region(s_dl[i].src)) {
            mesh_release(s_dl[i].cmd);
            s_dl[i].cmd = NULL;
            s_dl[i].n = 0;
        }
    for (i = j = 0; i < s_nrun; i++) {
        if (s_run[i].src < s_hi && s_lo < s_run[i].src + (size_t)s_run[i].n * 16)
            mesh_release(s_run[i].vtx);
        else
            s_run[j++] = s_run[i];
    }
    s_nrun = j;
}

static void mesh_add(const GfxData *d, int live)
{
    DataList *e;
    if (!d)
        return;
    if (s_ndl * 2 >= s_capdl && s_capdl)
        dl_grow();
    e = &s_dl[dl_find(d)];
    if (e->src != d) {
        e->src = d;
        s_ndl++;
    }
    if (e->batch == s_batch)
        return;                                       /* named already */
    e->batch = s_batch;
    if (s_npend == s_cappend) {
        s_cappend = s_cappend ? s_cappend * 2 : 256;
        s_pend = (Pend *)realloc(s_pend, (size_t)s_cappend * sizeof *s_pend);
    }
    s_pend[s_npend].dl = d;
    s_pend[s_npend].live = live;
    s_npend++;
}

static void mesh_want(const void *src, int n)
{
    if (!src || n <= 0)
        return;
    if (s_nwant == s_capwant) {
        s_capwant = s_capwant ? s_capwant * 2 : 1024;
        s_want = (VtxWant *)realloc(s_want, (size_t)s_capwant * sizeof *s_want);
    }
    s_want[s_nwant].src = (const uint8_t *)src;
    s_want[s_nwant].n = n;
    s_nwant++;
}

/* a display list of the model */
void gx_mesh_list(const GfxData *d)
{
    mesh_add(d, 0);
}

/* a display list whose vertex arrays are the game's own, native ones */
void gx_mesh_live(const GfxData *d)
{
    mesh_add(d, 1);
}

/* vertices of the model that no list names but the game moves (an animation's) */
void gx_mesh_vertices(const void *v, int n)
{
    mesh_want(v, n);
}

/* The load is named: read what it named, and the lists those call. */
void gx_mesh_end(void)
{
    int i, k;
    /* which vertices, and which lists they and the calls lead to */
    for (i = 0; i < s_npend; i++) {
        const GfxData *d = s_pend[i].dl;
        int live = s_pend[i].live, n = dl_len(d);
        const uint8_t *p = (const uint8_t *)d;
        for (k = 0; k < n; k++) {
            uint32_t w0 = be32(p + k * 8), w1 = be32(p + k * 8 + 4);
            if ((w0 >> 24) == 0x04) {
                if (!live)
                    mesh_want(word_ptr(w1), (int)((w0 >> 10) & 0x3F));
            } else if ((w0 >> 24) == 0x06) {
                mesh_add((const GfxData *)word_ptr(w1), live);
            }
        }
    }
    /* the vertices, in runs of what the lists and animations use together: a
     * run already there is read again in place, else it is made */
    if (s_nwant) {
        VtxRun *add = NULL;
        int nadd = 0;
        qsort(s_want, (size_t)s_nwant, sizeof *s_want, want_cmp);
        for (i = 0; i < s_nwant;) {
            const uint8_t *a = s_want[i].src, *b = a + (size_t)s_want[i].n * 16;
            const VtxRun *old = run_at(a);
            VtxRun r;
            for (i++; i < s_nwant && s_want[i].src <= b; i++)
                if (s_want[i].src + (size_t)s_want[i].n * 16 > b)
                    b = s_want[i].src + (size_t)s_want[i].n * 16;
            r.src = a;
            r.n = (int)((b - a) / 16);
            if (old && old == run_at(b - 16)) {       /* (one run holds it all) */
                vtx_read(gx_vtx_native(a), a, r.n);
                continue;
            }
            for (k = 0; k < s_nrun;) {                /* what the new run lies over is gone */
                if (s_run[k].src < b && a < s_run[k].src + (size_t)s_run[k].n * 16) {
                    mesh_release(s_run[k].vtx);
                    s_run[k] = s_run[--s_nrun];
                } else {
                    k++;
                }
            }
            r.vtx = (Vtx *)mesh_mem((size_t)r.n * sizeof(Vtx));
            vtx_read(r.vtx, a, r.n);
            add = (VtxRun *)realloc(add, (size_t)(nadd + 1) * sizeof *add);
            add[nadd++] = r;
        }
        if (nadd) {
            s_run = (VtxRun *)realloc(s_run, (size_t)(s_nrun + nadd) * sizeof *s_run);
            memcpy(s_run + s_nrun, add, (size_t)nadd * sizeof *add);
            s_nrun += nadd;
            qsort(s_run, (size_t)s_nrun, sizeof *s_run, run_cmp);
        }
        free(add);
    }
    /* the lists, to commands */
    for (i = 0; i < s_npend; i++) {
        const GfxData *d = s_pend[i].dl;
        int live = s_pend[i].live, n = dl_len(d);
        const uint8_t *p = (const uint8_t *)d;
        DataList *e = &s_dl[dl_find(d)];
        Fold *f = fold_new();
        Gfx *cmd;
        int ncmd;
        for (k = 0; k < n; k++)
            read_cmd(f, be32(p + k * 8), be32(p + k * 8 + 4));
        cmd = fold_finish(f, &ncmd);
        if (tgr_converting) {                         /* the pack keeps the commands */
            Gfx *kept = (Gfx *)tgr_pack_alloc((size_t)ncmd * sizeof *kept);
            memcpy(kept, cmd, (size_t)ncmd * sizeof *kept);
            free(cmd);
            cmd = kept;
        }
        for (k = 0; k < ncmd; k++) {
            if (cmd[k].op == GX_VTX && !live) {
                cmd[k].p = gx_vtx_native(cmd[k].p);
                if (!cmd[k].p)
                    cmd[k].x = 0;
            }
        }
        mesh_release(e->cmd);
        e->cmd = cmd;
        e->n = ncmd;
    }
    if (tgr_converting) {
        /* a called list becomes a native call: the pack holds no table of the lists
           the cartridge's addresses named, and nothing in it is looked up by address */
        for (i = 0; i < s_npend; i++) {
            const DataList *e = &s_dl[dl_find(s_pend[i].dl)];
            for (k = 0; k < e->n; k++) {
                Gfx *c = &e->cmd[k];
                if (c->op == GX_CALL_DATA || c->op == GX_JUMP_DATA) {
                    const DataList *t = &s_dl[dl_find((const GfxData *)c->p)];
                    if (t->src == (const GfxData *)c->p && t->cmd) {
                        c->op = c->op == GX_CALL_DATA ? GX_CALL : GX_JUMP;
                        c->p = t->cmd;
                    } else {
                        fprintf(stderr, "tgr: convert: a list calls a list that was never loaded\n");
                    }
                }
            }
        }
    }
    s_npend = s_nwant = 0;
    if (!tgr_converting)
        tgr_gfx_unlock();
}

/* an address a command word holds, as the native pointer it names.  The
 * words are the cartridge's own file data: the addresses in a model the game
 * loads are those it set them to (gx_mesh_base names where they lie), the
 * addresses in the lists of its initialised data and the areas it keeps at
 * fixed places are the cartridge's (generated tables: lift.c).  Segment 0
 * is RAM from 0: the game sets no other. */
static const void *word_ptr(uint32_t a)
{
    int i;
    for (i = 0; i < s_nbase; i++)
        if (a - s_base[i].addr < s_base[i].size)
            return (const uint8_t *)s_base[i].mem + (a - s_base[i].addr);
    if (!a)
        return NULL;
    return tgr_data_ptr(a < 0x800000u ? a | 0x80000000u : a);
}

/* a matrix a model's list names, in the cartridge's s15.16 layout (16 integer
 * halves, then 16 fraction halves), as the float matrix the drawer takes: read
 * once, with the list */
static const Mtx *data_mtx(const uint8_t *p)
{
    Mtx *m = (Mtx *)mesh_mem(sizeof *m);
    int i, j;
    if (!m)
        return NULL;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            int32_t hi = (int16_t)be16(p + (i * 4 + j) * 2);
            uint32_t lo = be16(p + 32 + (i * 4 + j) * 2);
            m->m[i][j] = (float)((hi * 65536 + (int32_t)lo) / 65536.0);
        }
    return m;
}

/* a viewport a model's list names, in the cartridge's byte order, as the native one */
static const Vp *data_vp(const uint8_t *p)
{
    Vp *v = (Vp *)mesh_mem(sizeof *v);
    int i;
    if (!v)
        return NULL;
    for (i = 0; i < 4; i++) {
        v->vp.vscale[i] = (int16_t)be16(p + 2 * i);
        v->vp.vtrans[i] = (int16_t)be16(p + 8 + 2 * i);
    }
    return v;
}

/* one of a data list's F3DEX commands, as the native command it says (the texture
   loads are folded: read_cmd) */
static void read_plain(Gfx *g, uint32_t w0, uint32_t w1)
{
    int op = (int)(w0 >> 24);
    memset(g, 0, sizeof *g);
    switch (op) {
    case 0x01:
        g->op = GX_MTX;
        g->x = (uint8_t)(w0 >> 16);
        g->p = w1 ? data_mtx((const uint8_t *)word_ptr(w1)) : NULL;
        break;
    case 0x03: {
        int idx = (w0 >> 16) & 0xFF;
        g->p = word_ptr(w1);
        if (idx == 0x80) {
            g->op = GX_VIEWPORT;
            g->p = g->p ? data_vp((const uint8_t *)g->p) : NULL;
        }
        else if (idx == 0x82 || idx == 0x84) {
            g->op = GX_LOOKAT;
            g->x = idx == 0x82;
        } else if (idx >= 0x86 && idx <= 0x94) {
            g->op = GX_LIGHT;
            g->x = (uint8_t)((idx - 0x86) / 2 + 1);
        }
        break;
    }
    case 0x04:
        g->op = GX_VTX;
        g->x = (uint8_t)((w0 >> 10) & 0x3F);
        g->y = (uint8_t)(((w0 >> 16) & 0xFF) / 2);
        g->p = word_ptr(w1);
        break;
    case 0x06:
        g->op = ((w0 >> 16) & 0xFF) == 1 ? GX_JUMP_DATA : GX_CALL_DATA;
        g->p = word_ptr(w1);
        break;
    case 0xB1:
        g->op = GX_TRI2;
        g->x = (uint8_t)(((w0 >> 16) & 0xFF) / 2);
        g->y = (uint8_t)(((w0 >> 8) & 0xFF) / 2);
        g->z = (uint8_t)((w0 & 0xFF) / 2);
        g->a = (((w1 >> 16) & 0xFF) / 2) << 16 | (((w1 >> 8) & 0xFF) / 2) << 8 | (w1 & 0xFF) / 2;
        break;
    case 0xBF:
        g->op = GX_TRI1;
        g->x = (uint8_t)(((w1 >> 16) & 0xFF) / 2);
        g->y = (uint8_t)(((w1 >> 8) & 0xFF) / 2);
        g->z = (uint8_t)((w1 & 0xFF) / 2);
        break;
    case 0xB3: g->op = GX_HALF2; g->a = w1; break;
    case 0xB4: g->op = GX_HALF1; g->a = w1; break;
    case 0xB6: g->op = GX_GEOM_CLEAR; g->a = w1; break;
    case 0xB7: g->op = GX_GEOM_SET; g->a = w1; break;
    case 0xB8: g->op = GX_END; break;
    case 0xB9: case 0xBA:
        g->op = op == 0xB9 ? GX_OTHERMODE_L : GX_OTHERMODE_H;
        g->x = (uint8_t)(w0 >> 8);
        g->y = (uint8_t)w0;
        g->a = w1;
        break;
    case 0xBB:
        g->op = GX_TEXTURE;
        g->x = (uint8_t)(w0 & 0xFF);
        g->y = (uint8_t)((w0 >> 8) & 7);
        g->z = (uint8_t)((w0 >> 11) & 7);
        g->a = w1;
        break;
    case 0xBC: {
        int idx = w0 & 0xFF, ofs = (w0 >> 8) & 0xFFFF;
        if (idx == 0x02) {
            int n = (int)((w1 - 0x80000000u) / 32) - 1;
            g->op = GX_NUMLIGHTS;
            g->x = (uint8_t)(n < 0 ? 0 : n > 7 ? 7 : n);
        } else if (idx == 0x08) {
            g->op = GX_FOGFACTOR;
            g->a = w1;
        } else if (idx == 0x0A) {
            g->op = GX_LIGHTCOL;
            g->x = (uint8_t)(ofs / 0x20 + 1);
            g->y = (uint8_t)(ofs & 0x1F);
            g->a = w1;
        }                                             /* the segment (0 only), clip ratio and
                                                         perspective scale: nothing to draw by */
        break;
    }
    case 0xBD: g->op = GX_POPMTX; break;
    case 0xE4: case 0xE5:
        g->op = GX_TEXRECT;
        g->x = (uint8_t)((w1 >> 24) & 7);
        g->a = ((w1 >> 12) & 0xFFF) | (w1 & 0xFFF) << 16;
        g->b = ((w0 >> 12) & 0xFFF) | (w0 & 0xFFF) << 16;
        break;
    case 0xED:
        g->op = GX_SCISSOR;
        g->x = (uint8_t)((w1 >> 24) & 3);
        g->a = ((w0 >> 12) & 0xFFF) | (w0 & 0xFFF) << 16;
        g->b = ((w1 >> 12) & 0xFFF) | (w1 & 0xFFF) << 16;
        break;
    case 0xEE: g->op = GX_PRIMDEPTH; g->a = w1; break;
    case 0xEF: g->op = GX_SETOTHERMODE; g->a = w0 & 0xFFFFFF; g->b = w1; break;
    case 0xF6:
        g->op = GX_FILLRECT;
        g->a = ((w1 >> 12) & 0xFFF) | (w1 & 0xFFF) << 16;
        g->b = ((w0 >> 12) & 0xFFF) | (w0 & 0xFFF) << 16;
        break;
    case 0xF7: g->op = GX_FILLCOLOR; g->a = w1; break;
    case 0xF8: g->op = GX_FOGCOLOR; g->a = w1; break;
    case 0xF9: g->op = GX_BLENDCOLOR; g->a = w1; break;
    case 0xFA:
        g->op = GX_PRIMCOLOR;
        g->x = (uint8_t)(w0 >> 8);
        g->y = (uint8_t)w0;
        g->a = w1;
        break;
    case 0xFB: g->op = GX_ENVCOLOR; g->a = w1; break;
    case 0xFC: g->op = GX_COMBINE; g->a = w0 & 0xFFFFFF; g->b = w1; break;
    case 0xFE: g->op = GX_ZIMG; g->p = word_ptr(w1); break;
    case 0xFF:
        g->op = GX_CIMG;
        g->x = (uint8_t)((w0 >> 21) & 7);
        g->y = (uint8_t)((w0 >> 19) & 3);
        g->a = (w0 & 0xFFF) + 1;
        g->p = word_ptr(w1);
        break;
    default:
        g->op = GX_NOP;                               /* the syncs: nothing to wait for */
        break;
    }
}

static void read_cmd(Fold *f, uint32_t w0, uint32_t w1)
{
    int op = (int)(w0 >> 24);
    switch (op) {
    case 0xF0: case 0xF2: case 0xF3: case 0xF4: case 0xF5: case 0xFD:
        fold_cmd(f, op, w0, w1);
        break;
    default:
        read_plain(fold_emit(f), w0, w1);
        break;
    }
}

/* the commands that load and describe textures, followed as the store would have them */
static void fold_cmd(Fold *f, int op, uint32_t w0, uint32_t w1)
{
    int t = (int)((w1 >> 24) & 7);
    switch (op) {
    case 0xFD:                                        /* the image the next load takes from */
        f->timg.img = (const uint8_t *)word_ptr(w1);
        f->timg.siz = (int)((w0 >> 19) & 3);
        f->timg.w = (int)(w0 & 0xFFF) + 1;
        break;
    case 0xF5:                                        /* a tile: format, row length, store place, wrap */
        f->tile[t].fmt = (int)((w0 >> 21) & 7);
        f->tile[t].siz = (int)((w0 >> 19) & 3);
        f->tile[t].line = (int)((w0 >> 9) & 0x1FF);
        f->tile[t].tmem = (int)(w0 & 0x1FF);
        f->tile[t].pal = (int)((w1 >> 20) & 15);
        f->tile[t].cmt = (int)((w1 >> 18) & 3);
        f->tile[t].maskt = (int)((w1 >> 14) & 15);
        f->tile[t].shiftt = (int)((w1 >> 10) & 15);
        f->tile[t].cms = (int)((w1 >> 8) & 3);
        f->tile[t].masks = (int)((w1 >> 4) & 15);
        f->tile[t].shifts = (int)(w1 & 15);
        if (t < 5) {
            f->tile[t].set = 1;
            fold_bind(f, t);
        }
        break;
    case 0xF2:                                        /* the window of a tile (10.2) */
        if (t < 5) {
            int uls = (int)((w0 >> 12) & 0xFFF), ult = (int)(w0 & 0xFFF);
            int lrs = (int)((w1 >> 12) & 0xFFF), lrt = (int)(w1 & 0xFFF);
            int s0 = uls > lrs ? uls - 4096 : uls, t0 = ult > lrt ? ult - 4096 : ult;   /* wrapped round 1024 texels */
            int w = (((lrs - uls) & 0xFFF) >> 2) + 1, h = (((lrt - ult) & 0xFFF) >> 2) + 1;
            Gfx *g = fold_emit(f);
            g->op = GX_WINDOW;
            g->x = (uint8_t)t;
            g->a = (uint32_t)(s0 & 0xFFFF) | (uint32_t)(t0 & 0xFFFF) << 16;
            g->b = (uint32_t)w | (uint32_t)h << 16;
        }
        break;
    case 0xF3: case 0xF4: {                           /* a block or a tile of the image to the store */
        FoldLoad l;
        int uls = (int)((w0 >> 12) & 0xFFF), ult = (int)(w0 & 0xFFF);
        int lrs = (int)((w1 >> 12) & 0xFFF), lrt_dxt = (int)(w1 & 0xFFF);
        memset(&l, 0, sizeof l);
        l.img = f->timg.img;
        l.tmem = f->tile[t].tmem;
        l.siz = f->timg.siz;
        l.img_w = f->timg.w;
        if (op == 0xF3) {
            int texels = lrs - uls + 1;
            int bytes = l.siz == 0 ? (texels + 1) / 2 : texels * ((4 << l.siz) / 8);
            l.kind = LD_BLOCK;
            l.words = (bytes + 7) / 8;
            l.uls = uls;
            l.ult = ult;
            l.dxt = lrt_dxt;
        } else {
            int x0 = uls >> 2, y0 = ult >> 2, y1 = lrt_dxt >> 2;
            l.kind = LD_TILE;
            l.line = f->tile[t].line;
            l.words = (y1 - y0 + 1) * l.line;
            l.x0 = x0;
            l.y0 = y0;
        }
        if (l.img && (op == 0xF3 || l.line > 0))
            fold_loaded(f, &l);
        break;
    }
    case 0xF0: {                                      /* a palette to the store's upper half */
        int first = f->tile[t].tmem - 0x100, n = (int)((w1 >> 12) & 0xFFF) / 4 + 1;
        if (f->timg.img && first >= 0 && first < 256) {
            Gfx *g = fold_emit(f);
            g->op = GX_PALETTE;
            g->x = (uint8_t)first;
            g->y = (uint8_t)(n > 256 - first ? 255 - first : n - 1);
            g->p = f->timg.img;
        }
        break;
    }
    }
}

/* ---- the list ---------------------------------------------------------------------- */
static void run(const Gfx *g)
{
    const Gfx *stack[18];
    int sp = 0, guard = 0;
    while (g && guard++ < 400000) {
        const Gfx *c = g++;
        switch (c->op) {
        case GX_MTX: {
            M4 m;
            int p = c->x;
            m4_load(&m, (const Mtx *)c->p);
            if (p & 1) {                              /* projection */
                if (p & 2)
                    s_proj = m;
                else
                    m4_mul(&s_proj, &m, &s_proj);
            } else {
                if ((p & 4) && s_mvn < 9) {
                    s_mv[s_mvn + 1] = s_mv[s_mvn];
                    s_mvn++;
                }
                if (p & 2)
                    s_mv[s_mvn] = m;
                else
                    m4_mul(&s_mv[s_mvn], &m, &s_mv[s_mvn]);
            }
            s_mvp_forced = 0;
            mvp_update();
            if (s_log)
                fprintf(stderr, "mtx p %d depth %d  %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f\n",
                        p, s_mvn, m.m[0][0], m.m[0][1], m.m[0][2], m.m[0][3], m.m[1][0], m.m[1][1], m.m[1][2], m.m[1][3],
                        m.m[2][0], m.m[2][1], m.m[2][2], m.m[2][3], m.m[3][0], m.m[3][1], m.m[3][2], m.m[3][3]);
            break;
        }
        case GX_VIEWPORT: {
            const Vp_t *v = &((const Vp *)c->p)->vp;
            s_vp.sx = v->vscale[0] / 4.0f;
            s_vp.sy = v->vscale[1] / 4.0f;
            s_vp.sz = v->vscale[2] / 4.0f;
            s_vp.tx = v->vtrans[0] / 4.0f;
            s_vp.ty = v->vtrans[1] / 4.0f;
            s_vp.tz = v->vtrans[2] / 4.0f;
            if (s_log)
                fprintf(stderr, "viewport scale %g %g %g trans %g %g %g\n", s_vp.sx, s_vp.sy, s_vp.sz, s_vp.tx, s_vp.ty, s_vp.tz);
            break;
        }
        case GX_LOOKAT: {
            const int8_t *d = (const int8_t *)c->p + 8;
            int j;
            for (j = 0; j < 3; j++)
                s_lookat[c->x & 1][j] = d[j];
            break;
        }
        case GX_LIGHT: {
            const uint8_t *l = (const uint8_t *)c->p;
            int k = (c->x - 1) & 7, j;
            for (j = 0; j < 3; j++) {
                s_light[k].col[j] = l[j];
                s_light[k].dir[j] = (int8_t)l[8 + j];
            }
            break;
        }
        case GX_FORCEMTX:
            m4_load(&s_mvp, (const Mtx *)c->p);
            s_mvp_forced = 1;
            break;
        case GX_VTX:
            load_vertices((const Vtx *)c->p, c->x, c->y);
            break;
        case GX_TRI2:
            triangle(c->x, c->y, c->z);
            triangle((c->a >> 16) & 0xFF, (c->a >> 8) & 0xFF, c->a & 0xFF);
            break;
        case GX_TRI1:
            triangle(c->x, c->y, c->z);
            break;
        case GX_CALL:
        case GX_CALL_DATA:
            if (sp < 18)
                stack[sp++] = g;
            /* fall through */
        case GX_JUMP_DATA:
            g = c->op == GX_CALL ? (const Gfx *)c->p : gx_data_list((const GfxData *)c->p);
            break;
        case GX_JUMP:
            g = (const Gfx *)c->p;
            break;
        case GX_END:
            if (sp == 0)
                return;
            g = stack[--sp];
            break;
        case GX_GEOM_SET: s_geom |= c->a; break;
        case GX_GEOM_CLEAR: s_geom &= ~c->a; break;
        case GX_OTHERMODE_L: case GX_OTHERMODE_H: {
            int sh = c->x, len = c->y;
            uint32_t mask = (len >= 32 ? 0xFFFFFFFFu : ((1u << len) - 1)) << sh;
            uint32_t *m = c->op == GX_OTHERMODE_L ? &s_oml : &s_omh;
            /* the field cleared and the whole value ORed in: bits of the value
               outside the field land too (the dust's render mode, 0x0F0A0233
               at shift 3, sets dithered alpha compare that way) */
            *m = (*m & ~mask) | c->a;
            break;
        }
        case GX_SETOTHERMODE: s_omh = c->a; s_oml = c->b; break;
        case GX_TEXTURE:
            s_tex.on = c->x;
            s_tex.tile = c->y;
            s_tex.level = c->z;
            s_tex.ss = (uint16_t)(c->a >> 16);
            s_tex.ts = (uint16_t)c->a;
            break;
        case GX_NUMLIGHTS:
            s_nlights = c->x > 7 ? 7 : c->x;
            break;
        case GX_FOGFACTOR:
            s_fog_mul = (int16_t)(c->a >> 16);
            s_fog_ofs = (int16_t)c->a;
            break;
        case GX_LIGHTCOL: {
            int k = c->x - 1;
            if (c->y == 0 && k >= 0 && k < 8) {
                s_light[k].col[0] = (uint8_t)(c->a >> 24);
                s_light[k].col[1] = (uint8_t)(c->a >> 16);
                s_light[k].col[2] = (uint8_t)(c->a >> 8);
            }
            break;
        }
        case GX_POPMTX:
            if (s_mvn > 0)
                s_mvn--;
            if (s_log)
                fprintf(stderr, "popmtx depth %d\n", s_mvn);
            s_mvp_forced = 0;
            mvp_update();
            break;
        case GX_TEXRECT:                              /* its coordinates follow */
            rect_tex(c->x, c->a, c->b, g[0].a, g[1].a);
            g += 2;
            break;
        case GX_SCISSOR:
            s_scissor[0] = (int)(c->a & 0xFFF) / 4;
            s_scissor[1] = (int)((c->a >> 16) & 0xFFF) / 4;
            s_scissor[2] = (int)(c->b & 0xFFF) / 4;
            s_scissor[3] = (int)((c->b >> 16) & 0xFFF) / 4;
            break;
        case GX_BIND: bind_texture(c); break;
        case GX_BIND_WRAP: bind_wrap(c); break;
        case GX_WINDOW: bind_window(c); break;
        case GX_PALETTE: palette_banks(c->x, c->y + 1, (const uint8_t *)c->p); break;
        case GX_FILLRECT: rect_fill(c->a, c->b); break;
        case GX_FILLCOLOR: s_fill = c->a; break;
        case GX_FOGCOLOR: rgba32f(c->a, s_fogc); break;
        case GX_BLENDCOLOR: rgba32f(c->a, s_blendc); break;
        case GX_PRIMCOLOR:
            rgba32f(c->a, s_prim);
            s_prim_lod = c->y / 255.0f;
            break;
        case GX_ENVCOLOR: rgba32f(c->a, s_env); break;
        case GX_COMBINE: s_cc0 = c->a & 0xFFFFFF; s_cc1 = c->b; break;
        case GX_ZIMG: s_zimg = c->p; break;
        case GX_CIMG:
            s_cimg = c->p;
            s_cimg_w = (int)c->a;
            if (s_cimg != s_zimg) {
                int w = s_cimg_w, h = w * 3 / 4;
                if (s_frame_open && (w != s_fb_w || h != s_fb_h)) {
                    frame_end();
                    s_frame_open = 0;
                }
                s_fb_w = w;
                s_fb_h = h;
            }
            break;
        default:
            break;
        }
    }
}

/* one frame's list: drawn, then the frame shown */
void tgr_rcp_task(const void *dl)
{
    static int inited;
    int i;
    if (!inited) {
        s_log = getenv("TGR_RCPLOG") != NULL;
        s_texdump = getenv("TGR_TEXDUMP");
        if (getenv("TGR_WORLDDUMP"))
            s_wdump = fopen(getenv("TGR_WORLDDUMP"), "wb");
        s_wdump_on = s_wdump != NULL;
        if (getenv("TGR_ONLYTRIS"))
            s_only = atoi(getenv("TGR_ONLYTRIS"));
        if (getenv("TGR_SKIPTRIS"))
            s_skip = atoi(getenv("TGR_SKIPTRIS"));
        for (i = 0; i < 8; i++)
            s_slot[i].w = s_slot[i].h = 1;
        inited = rdr_init();
        s_mvn = 0;
        memset(&s_mv[0], 0, sizeof s_mv[0]);
        s_fb_w = 320;
        s_fb_h = 240;
        s_scissor[2] = 320;
        s_scissor[3] = 240;
        if (!inited)
            return;
    }
    s_mvn = 0;                                        /* each frame starts the matrix stack empty */
    for (i = 0; i < 8; i++)
        s_slot[i].hashed = 0;                         /* the images may have changed since */
    run((const Gfx *)dl);
    if (s_frame_open) {
        frame_end();
        s_frame_open = 0;
    }
}
