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
 * A texture is the game's own image, decoded where it lies: a load says
 * which part of an image a tile's texels come from and how its rows are laid
 * (load_texel), and the decoded texture is kept by that description and the
 * bytes it covers.
 *
 * The game's models (the cartridge's F3DEX words and big-endian vertices) are
 * read into native commands and vertices when the game loads them (gx_mesh_*). */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "tgr_addr.h"
#include "tgr_core.h"
#include "tgr/gbi.h"
#include "../render/rdr.h"

/* ---- debugging switches (environment, read once) ------------------------------ *
 *   TGR_RCPLOG=1         log each primitive's state to stderr
 *   TGR_RAMDUMP=FILE@N   write game memory at frame N (tools; 64 zero bytes first)
 *   TGR_WORLDDUMP=FILE   record the world-placed triangles, the camera and the textures (tools)
 *   TGR_HUDSTATE=FILE    record what the race HUD reads, each frame (tools)
 *   TGR_TEXDUMP=DIR      write every decoded texture as a PNG
 *   TGR_ONLYTRIS=N / TGR_SKIPTRIS=N   draw only the first N / skip the first N
 *                        triangles of each frame (to find what draws a region) */
static int s_log, s_only = -1, s_skip;
int tgr_rcp_tri;
uint32_t tgr_vi_ctrl(void);                         /* platform/os/io.c */
uint64_t host_ticks_ns(void);
uint32_t tgr_rcp_frames;                            /* frames finished (TGR_STATS) */
uint64_t tgr_rcp_end_ns, tgr_rcp_end_max_ns;        /* time in rdr_frame_end: the present */

/* TGR_HUDSTATE=FILE: what the race HUD (racing/racehud.c) reads, once a finished
 * frame, for tools: 'R' retrace, the mode and layout words, the laps, the view and
 * panel, then the player car's fields the HUD prints (raw), its two messages
 * (24 bytes each), and whether the view is the car's third camera; 'D' once: the
 * car's model record (its dial) */
extern void *D_8028AAF0[1], *D_8028AAF4[1];
static void hud_state(void)
{
    static FILE *f;
    static int init, dialed;
    const uint8_t *car;
    uint32_t w[24];
    int i;
    if (!init) {
        init = 1;
        if (getenv("TGR_HUDSTATE"))
            f = fopen(getenv("TGR_HUDSTATE"), "wb");
    }
    car = (const uint8_t *)D_8028AAF0[0];
    if (!f || !car)
        return;
    if (!dialed) {
        int kind = *(const int *)(car + 0x205C);
        dialed = 1;
        fputc('D', f);
        fwrite(TGR_PTR(uint8_t *, TGR_VA(8028AE0C) + kind * 0x60), 1, 0x60, f);
    }
    w[0] = tgr_frame();
    w[1] = *TGR_PTR(uint32_t *, TGR_VA(8026FF18));     /* race mode */
    w[2] = *TGR_PTR(uint32_t *, TGR_VA(8026FF10));
    w[3] = *TGR_PTR(uint32_t *, TGR_VA(802723D8));     /* mph */
    w[4] = *TGR_PTR(uint32_t *, TGR_VA(8028AB0C));     /* players' layout */
    w[5] = *TGR_PTR(uint32_t *, TGR_VA(8028AA80));     /* night */
    w[6] = *TGR_PTR(uint32_t *, TGR_VA(8028B304));     /* laps in the race */
    for (i = 0; i < 4; i++)
        w[7 + i] = TGR_PTR(uint32_t *, TGR_VA(8031B2C8))[i];          /* view 0: x y w h */
    w[11] = *TGR_PTR(uint16_t *, TGR_VA(8028C7A8) + 0xC + 2);                /* its panel's height */
    w[12] = *(const uint32_t *)(car + 0xF78);     /* laps */
    w[13] = *(const uint32_t *)(car + 0xF80);     /* raceTime (the lap time shown) */
    w[14] = *(const uint32_t *)(car + 0xF98);     /* best lap */
    w[15] = *(const uint32_t *)(car + 0xFA0);     /* lapTime (the total shown) */
    w[16] = *(const uint32_t *)(car + 0xFA4);     /* time left */
    w[17] = *(const uint32_t *)(car + 0xFAC);     /* position */
    w[18] = *(const uint32_t *)(car + 0xFE4);     /* speed */
    w[19] = *(const uint32_t *)(car + 0xDF4);     /* revs */
    w[20] = *(const uint32_t *)(car + 0xE38);
    w[21] = *(const uint32_t *)(car + 0xE40);     /* rev lamp frame */
    w[22] = *(const uint32_t *)(car + 0x205C);    /* kind */
    w[23] = D_8028AAF4[0] == (const void *)(car + 0x1DF0 + 2 * 0x44);
    fputc('R', f);
    fwrite(w, 4, 24, f);
    for (i = 0; i < 2; i++) {
        uint32_t a = *(const uint32_t *)(car + (i ? 0xFB8 : 0xFB0));
        char m[24];
        memset(m, 0, sizeof m);
        if (a)
            strncpy(m, TGR_PTR(const char *, a), sizeof m - 1);
        fwrite(m, 1, sizeof m, f);
    }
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
static uint32_t s_cimg, s_zimg;
static int s_cimg_w;
static uint32_t s_cc0, s_cc1;
static float s_prim[4], s_env[4], s_fogc[4], s_blendc[4], s_prim_lod;
static int s_scissor[4];
static struct {
    int fmt, siz, line, tmem, pal, cmt, maskt, shiftt, cms, masks, shifts;
    int uls, ult, lrs, lrt;           /* 10.2 */
} s_tile[8];
static int s_fb_w, s_fb_h, s_frame_open;

static void rgba32f(uint32_t c, float out[4])
{
    out[0] = (c >> 24) / 255.0f;
    out[1] = ((c >> 16) & 0xFF) / 255.0f;
    out[2] = ((c >> 8) & 0xFF) / 255.0f;
    out[3] = (c & 0xFF) / 255.0f;
}

/* ---- textures: the game's images, where the loads say -------------------------------- *
 * The game describes a texture in two steps, as the cartridge does: a load
 * names an image and the span of a 4 KB texel store it goes to (in 8-byte
 * units), and a tile names a span of that store and how to read it (format,
 * texel size, row length).  A tile's texel is found from the two: its place
 * in the store, then the load that put it there and so the image byte it
 * came from.  A block load lays its rows as given by its step (dxt): every
 * odd row's two 4-byte halves exchanged, as a tile reading odd rows
 * exchanges them back, so a matching tile reads the image as it is. */
enum { LD_BLOCK, LD_TILE, LD_TLUT };
typedef struct {
    const uint8_t *img;       /* the image */
    int kind, tmem, words;    /* where it went, in 8-byte units */
    int siz, img_w;           /* the image's texel size and width */
    int uls, ult, dxt;        /* block: the first texel and the step */
    int line, x0, y0, rowbytes;   /* tile */
    int hashed;
    uint64_t hash;            /* the bytes it covers (texture_key) */
} Load;
#define LOADS 16
static Load s_load[LOADS];            /* newest last */
static int s_nload;
static struct { const uint8_t *img; int fmt, siz, w; } s_timg;

static uint64_t fnv(const uint8_t *p, size_t n, uint64_t h)
{
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

/* the image bytes of a load: where they start and how many */
static const uint8_t *load_span(const Load *l, size_t *n)
{
    switch (l->kind) {
    case LD_BLOCK: {
        int bpp = l->siz == 0 ? 4 : 4 << l->siz;
        *n = (size_t)l->words * 8;
        return l->img + (size_t)(l->ult * l->img_w + l->uls) * bpp / 8;
    }
    case LD_TILE: {
        int rows = l->line ? l->words / l->line : 0, bpp = l->siz == 0 ? 4 : 4 << l->siz;
        size_t row = (size_t)l->img_w * bpp / 8;
        *n = rows ? (size_t)(rows - 1) * row + (size_t)((l->rowbytes + 7) & ~7) : 0;
        return l->img + ((size_t)l->y0 * l->img_w + l->x0) * bpp / 8;
    }
    default:
        *n = (size_t)l->words * 2;
        return l->img;
    }
}

static void add_load(const Load *nl)
{
    int i, j;
    /* a load wholly under the new one is gone */
    for (i = j = 0; i < s_nload; i++) {
        const Load *o = &s_load[i];
        if (o->tmem >= nl->tmem && o->tmem + o->words <= nl->tmem + nl->words)
            continue;
        s_load[j++] = *o;
    }
    s_nload = j;
    if (s_nload == LOADS) {
        memmove(s_load, s_load + 1, sizeof s_load[0] * (LOADS - 1));
        s_nload--;
    }
    s_load[s_nload++] = *nl;
}

static void load_block(int tile, int uls, int ult, int lrs, int dxt)
{
    Load l;
    int texels = lrs - uls + 1;
    int bytes = s_timg.siz == 0 ? (texels + 1) / 2 : texels * ((4 << s_timg.siz) / 8);
    memset(&l, 0, sizeof l);
    l.img = s_timg.img;
    l.kind = LD_BLOCK;
    l.tmem = s_tile[tile].tmem;
    l.words = (bytes + 7) / 8;
    l.siz = s_timg.siz;
    l.img_w = s_timg.w;
    l.uls = uls;
    l.ult = ult;
    l.dxt = dxt;
    if (l.img)
        add_load(&l);
}

static void load_tile(int tile, int uls, int ult, int lrs, int lrt)
{
    Load l;
    int bps = s_timg.siz == 0 ? 0 : (1 << s_timg.siz) / 2;   /* bytes per texel: 4-bit apart */
    int x0 = uls >> 2, y0 = ult >> 2, x1 = lrs >> 2, y1 = lrt >> 2;
    memset(&l, 0, sizeof l);
    l.img = s_timg.img;
    l.kind = LD_TILE;
    l.tmem = s_tile[tile].tmem;
    l.line = s_tile[tile].line;
    l.rowbytes = s_timg.siz == 0 ? (x1 - x0 + 2) / 2 : (x1 - x0 + 1) * bps;
    l.words = (y1 - y0 + 1) * l.line;
    l.siz = s_timg.siz;
    l.img_w = s_timg.w;
    l.x0 = x0;
    l.y0 = y0;
    if (l.img && l.line > 0)
        add_load(&l);
}

static void load_tlut(int tile, int lrs)
{
    Load l;
    memset(&l, 0, sizeof l);
    l.img = s_timg.img;
    l.kind = LD_TLUT;
    l.tmem = s_tile[tile].tmem;
    l.words = (lrs >> 2) + 1;                 /* an entry in each 8-byte unit */
    if (l.img)
        add_load(&l);
}

/* the byte the store holds at a (0..4095): from the newest load there */
static uint8_t load_byte(int a)
{
    int i, w;
    a &= 0xFFF;
    w = a >> 3;
    for (i = s_nload - 1; i >= 0; i--) {
        const Load *l = &s_load[i];
        int u = (w - l->tmem) & 0x1FF;               /* the store wraps at 512 units */
        if (u >= l->words)
            continue;
        switch (l->kind) {
        case LD_BLOCK: {
            int odd = ((l->dxt * u) >> 11) & 1, bpp = l->siz == 0 ? 4 : 4 << l->siz;
            size_t at = (size_t)(l->ult * l->img_w + l->uls) * bpp / 8;
            return l->img[at + (size_t)u * 8 + ((a & 7) ^ (odd ? 4 : 0))];
        }
        case LD_TILE: {
            int row = u / l->line, unit = u % l->line, bpp = l->siz == 0 ? 4 : 4 << l->siz;
            size_t at;
            if (unit * 8 >= ((l->rowbytes + 7) & ~7))
                continue;                            /* past the row: what was there before */
            at = (((size_t)(l->y0 + row) * l->img_w + l->x0) * bpp / 8) + (size_t)unit * 8 +
                 ((a & 7) ^ ((row & 1) ? 4 : 0));
            return l->img[at];
        }
        default:                                     /* a palette entry, four times over */
            return l->img[(size_t)u * 2 + (a & 1)];
        }
    }
    return 0;
}

/* a texel of tile t at (x, y) inside its row layout, as RGBA8 */
static void texel(int t, int x, int y, uint8_t out[4])
{
    int fmt = s_tile[t].fmt, siz = s_tile[t].siz, line = s_tile[t].line * 8, base = s_tile[t].tmem * 8;
    int swap = (y & 1) ? 4 : 0, a, v;
    if (siz == 3)
        swap = (y & 1) ? 8 : 0;
    switch (siz) {
    case 0: a = base + y * line + x / 2; v = load_byte(a ^ swap); v = (x & 1) ? v & 0xF : v >> 4; break;
    case 1: a = base + y * line + x; v = load_byte(a ^ swap); break;
    case 2: a = base + y * line + x * 2; v = load_byte(a ^ swap) << 8 | load_byte((a ^ swap) + 1); break;
    default: a = base + y * line + x * 2;   /* 32-bit: split across the halves */
        out[0] = load_byte(a ^ swap); out[1] = load_byte((a ^ swap) + 1);
        out[2] = load_byte((a ^ swap) + 0x800); out[3] = load_byte((a ^ swap) + 0x801);
        return;
    }
    if (fmt == 2 || (fmt == 0 && siz < 2) ) {      /* colour-indexed (and RGBA4/8, unused, read as CI) */
        int idx = siz == 0 ? (s_tile[t].pal << 4) | v : v;
        uint16_t c = (uint16_t)(load_byte(0x800 + idx * 8) << 8 | load_byte(0x800 + idx * 8 + 1));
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
    switch (fmt << 4 | siz) {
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

static void tile_dims(int t, int *w, int *h)
{
    /* tile coordinates are 12-bit 10.2: the size is the wrapped difference */
    int ww = (((s_tile[t].lrs - s_tile[t].uls) & 0xFFF) >> 2) + 1, hh = (((s_tile[t].lrt - s_tile[t].ult) & 0xFFF) >> 2) + 1;
    if (s_tile[t].masks && (1 << s_tile[t].masks) < ww)
        ww = 1 << s_tile[t].masks;
    if (s_tile[t].maskt && (1 << s_tile[t].maskt) < hh)
        hh = 1 << s_tile[t].maskt;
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

/* what tile t's texture is decoded from: the tile, the palette mode, and each
 * load under the store's bytes it reads (and the palette's) with the image
 * bytes it covers */
static uint64_t texture_key(int t, int w, int h)
{
    uint64_t key = 14695981039346656037ull;
    int lo = s_tile[t].tmem, hi = lo + (h * s_tile[t].line > 0 ? h * s_tile[t].line : (w + 7) / 8) + 1, i;
    int ci = s_tile[t].fmt == 2 || (s_tile[t].fmt == 0 && s_tile[t].siz < 2);
    if (s_tile[t].siz == 3)
        hi += 0x100;                                  /* 32-bit: the upper half too */
    key = fnv((const uint8_t *)&s_tile[t], sizeof s_tile[t], key);
    key = fnv((const uint8_t *)&s_omh, 4, key);
    for (i = 0; i < s_nload; i++) {
        Load *l = &s_load[i];
        int a = l->tmem, b = l->tmem + l->words;
        if (!(a < hi && b > lo) && !(ci && b > 0x100))
            continue;
        if (!l->hashed) {
            size_t n;
            const uint8_t *p = load_span(l, &n);
            l->hash = fnv(p, n, 14695981039346656037ull);
            l->hashed = 1;
        }
        key = fnv((const uint8_t *)&l->img, sizeof l->img, key);
        key = fnv((const uint8_t *)&l->kind, offsetof(Load, hashed) - offsetof(Load, kind), key);
        key = fnv((const uint8_t *)&l->hash, sizeof l->hash, key);
    }
    return key;
}

static int tile_texture(int t, int *pw, int *ph)
{
    int w, h, x, y, i, slot, oldest_i = 0;
    uint32_t oldest = 0xFFFFFFFFu;
    uint64_t key;
    uint8_t *rgba;
    tile_dims(t, &w, &h);
    key = texture_key(t, w, h);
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
    rgba = (uint8_t *)malloc((size_t)w * h * 4);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            texel(t, x, y, rgba + (y * w + x) * 4);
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
        snprintf(path, sizeof path, "%s/tex%04d_h%d_f%d_s%d_%dx%d_a0-%d_pal%d.png", s_texdump, n++, s_cache[slot].tex, s_tile[t].fmt,
                 s_tile[t].siz, w, h, za, s_tile[t].pal);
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
    int w, h;
    memset(rt, 0, sizeof *rt);
    rt->tex = tile_texture(t, &w, &h);
    rt->w = w;
    rt->h = h;
    /* an upper left past the lower right is negative (it wrapped round 1024 texels) */
    rt->s0 = (s_tile[t].uls > s_tile[t].lrs ? s_tile[t].uls - 4096 : s_tile[t].uls) / 4.0f;
    rt->t0 = (s_tile[t].ult > s_tile[t].lrt ? s_tile[t].ult - 4096 : s_tile[t].ult) / 4.0f;
    rt->sscale = s_tile[t].shifts <= 10 ? 1.0f / (1 << s_tile[t].shifts) : (float)(1 << (16 - s_tile[t].shifts));
    rt->tscale = s_tile[t].shiftt <= 10 ? 1.0f / (1 << s_tile[t].shiftt) : (float)(1 << (16 - s_tile[t].shiftt));
    rt->clamp_s = (s_tile[t].cms & 2) != 0 || s_tile[t].masks == 0;
    rt->clamp_t = (s_tile[t].cmt & 2) != 0 || s_tile[t].maskt == 0;
    rt->mirror_s = (s_tile[t].cms & 1) != 0;
    rt->mirror_t = (s_tile[t].cmt & 1) != 0;
    rt->mask_s = (int16_t)(s_tile[t].masks ? 1 << s_tile[t].masks : 0);
    rt->clamp_w = (int16_t)((((s_tile[t].lrs - s_tile[t].uls) & 0xFFF) >> 2) + 1);
    rt->clamp_h = (int16_t)((((s_tile[t].lrt - s_tile[t].ult) & 0xFFF) >> 2) + 1);
    rt->mask_t = (int16_t)(s_tile[t].maskt ? 1 << s_tile[t].maskt : 0);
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
        fprintf(stderr, "texrect cyc %d omh %08X oml %08X cc %06X %08X tile%d fmt %d siz %d line %d tmem %d mask %d/%d blend %d ac %d tex %d %dx%d\n",
                cyc, s_omh, s_oml, s_cc0, s_cc1, tile, s_tile[tile].fmt, s_tile[tile].siz, s_tile[tile].line,
                s_tile[tile].tmem, s_tile[tile].masks, s_tile[tile].maskt, st.blend_mode, st.alpha_compare,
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
        fprintf(stderr, "fillrect cyc %d %.0f,%.0f-%.0f,%.0f fill %08X cimg %X zimg %X cc %06X %08X prim %.2f %.2f %.2f oml %08X\n",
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

static void read_cmd(Gfx *g, uint32_t w0, uint32_t w1);
static const void *word_ptr(uint32_t a);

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

/* a command given as the cartridge's two words (the game's tables of them) */
void gx_cmd_read(Gfx *g, unsigned int w0, unsigned int w1)
{
    read_cmd(g, w0, w1);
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
    tgr_gfx_lock();
    s_lo = (const uint8_t *)lo;
    s_hi = (const uint8_t *)hi;
    s_batch++;
    s_npend = s_nwant = 0;
    if (s_lo >= s_hi)
        return;
    for (i = 0; i < s_capdl; i++)
        if (s_dl[i].src && s_dl[i].cmd && in_region(s_dl[i].src)) {
            free(s_dl[i].cmd);
            s_dl[i].cmd = NULL;
            s_dl[i].n = 0;
        }
    for (i = j = 0; i < s_nrun; i++) {
        if (s_run[i].src < s_hi && s_lo < s_run[i].src + (size_t)s_run[i].n * 16)
            free(s_run[i].vtx);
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
                    free(s_run[k].vtx);
                    s_run[k] = s_run[--s_nrun];
                } else {
                    k++;
                }
            }
            r.vtx = (Vtx *)malloc((size_t)r.n * sizeof(Vtx));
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
        Gfx *cmd = (Gfx *)malloc((size_t)n * sizeof(Gfx));
        for (k = 0; k < n; k++) {
            uint32_t w0 = be32(p + k * 8), w1 = be32(p + k * 8 + 4);
            read_cmd(&cmd[k], w0, w1);
            if (cmd[k].op == GX_VTX && !live) {
                cmd[k].p = gx_vtx_native(cmd[k].p);
                if (!cmd[k].p)
                    cmd[k].x = 0;
            }
        }
        free(e->cmd);
        e->cmd = cmd;
        e->n = n;
    }
    s_npend = s_nwant = 0;
    tgr_gfx_unlock();
}

/* an address a command word holds, as the native pointer it names (segment 0
 * is RAM from 0: the game sets no other) */
static const void *word_ptr(uint32_t a)
{
    return a ? tgr_ptr32(a < TGR_RDRAM_SIZE ? a | 0x80000000u : a) : NULL;
}

/* one of a data list's F3DEX commands, as the native command it says */
/* a matrix a model's list names, in the cartridge's s15.16 layout (16 integer
 * halves, then 16 fraction halves), as the float matrix the drawer takes: read
 * once, with the list */
static const Mtx *data_mtx(const uint8_t *p)
{
    Mtx *m = (Mtx *)malloc(sizeof *m);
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

static void read_cmd(Gfx *g, uint32_t w0, uint32_t w1)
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
        if (idx == 0x80)
            g->op = GX_VIEWPORT;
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
    case 0xF0:
        g->op = GX_LOADTLUT;
        g->x = (uint8_t)((w1 >> 24) & 7);
        g->a = (w1 >> 12) & 0xFFF;
        break;
    case 0xF2: case 0xF4:
        g->op = op == 0xF2 ? GX_TILESIZE : GX_LOADTILE;
        g->x = (uint8_t)((w1 >> 24) & 7);
        g->a = ((w0 >> 12) & 0xFFF) | (w0 & 0xFFF) << 16;
        g->b = ((w1 >> 12) & 0xFFF) | (w1 & 0xFFF) << 16;
        break;
    case 0xF3:
        g->op = GX_LOADBLOCK;
        g->x = (uint8_t)((w1 >> 24) & 7);
        g->a = ((w0 >> 12) & 0xFFF) | (w0 & 0xFFF) << 16;
        g->b = ((w1 >> 12) & 0xFFF) | (w1 & 0xFFF) << 16;
        break;
    case 0xF5:
        g->op = GX_SETTILE;
        g->x = (uint8_t)((w1 >> 24) & 7);
        g->y = (uint8_t)((w0 >> 21) & 7);
        g->z = (uint8_t)((w0 >> 19) & 3);
        g->a = ((w0 >> 9) & 0x1FF) | (w0 & 0x1FF) << 16;
        g->b = ((w1 >> 20) & 15) | ((w1 >> 18) & 3) << 4 | ((w1 >> 14) & 15) << 8 | ((w1 >> 10) & 15) << 12 |
               ((w1 >> 8) & 3) << 16 | ((w1 >> 4) & 15) << 20 | (w1 & 15) << 24;
        break;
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
    case 0xFD:
        g->op = GX_TIMG;
        g->x = (uint8_t)((w0 >> 21) & 7);
        g->y = (uint8_t)((w0 >> 19) & 3);
        g->a = (w0 & 0xFFF) + 1;
        g->p = word_ptr(w1);
        break;
    case 0xFE: g->op = GX_ZIMG; g->b = w1; break;
    case 0xFF:
        g->op = GX_CIMG;
        g->x = (uint8_t)((w0 >> 21) & 7);
        g->y = (uint8_t)((w0 >> 19) & 3);
        g->a = (w0 & 0xFFF) + 1;
        g->b = w1;
        break;
    default:
        g->op = GX_NOP;                               /* the syncs: nothing to wait for */
        break;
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
            const uint8_t *a = (const uint8_t *)c->p;
            s_vp.sx = (int16_t)be16(a) / 4.0f;
            s_vp.sy = (int16_t)be16(a + 2) / 4.0f;
            s_vp.sz = (int16_t)be16(a + 4) / 4.0f;
            s_vp.tx = (int16_t)be16(a + 8) / 4.0f;
            s_vp.ty = (int16_t)be16(a + 10) / 4.0f;
            s_vp.tz = (int16_t)be16(a + 12) / 4.0f;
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
        case GX_LOADTLUT: load_tlut(c->x, c->a & 0xFFF); break;
        case GX_TILESIZE: {
            int t = c->x & 7;
            s_tile[t].uls = c->a & 0xFFF;
            s_tile[t].ult = (c->a >> 16) & 0xFFF;
            s_tile[t].lrs = c->b & 0xFFF;
            s_tile[t].lrt = (c->b >> 16) & 0xFFF;
            break;
        }
        case GX_LOADBLOCK:
            load_block(c->x & 7, c->a & 0xFFF, (c->a >> 16) & 0xFFF, c->b & 0xFFF, (c->b >> 16) & 0xFFF);
            break;
        case GX_LOADTILE:
            load_tile(c->x & 7, c->a & 0xFFF, (c->a >> 16) & 0xFFF, c->b & 0xFFF, (c->b >> 16) & 0xFFF);
            break;
        case GX_SETTILE: {
            int t = c->x & 7;
            s_tile[t].fmt = c->y;
            s_tile[t].siz = c->z;
            s_tile[t].line = c->a & 0x1FF;
            s_tile[t].tmem = (c->a >> 16) & 0x1FF;
            s_tile[t].pal = c->b & 15;
            s_tile[t].cmt = (c->b >> 4) & 3;
            s_tile[t].maskt = (c->b >> 8) & 15;
            s_tile[t].shiftt = (c->b >> 12) & 15;
            s_tile[t].cms = (c->b >> 16) & 3;
            s_tile[t].masks = (c->b >> 20) & 15;
            s_tile[t].shifts = (c->b >> 24) & 15;
            break;
        }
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
        case GX_TIMG:
            s_timg.img = (const uint8_t *)c->p;
            s_timg.fmt = c->x;
            s_timg.siz = c->y;
            s_timg.w = (int)c->a;
            break;
        case GX_ZIMG: s_zimg = c->b & 0x7FFFFF; break;
        case GX_CIMG:
            s_cimg = c->b & 0x7FFFFF;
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
    run((const Gfx *)dl);
    if (getenv("TGR_RAMDUMP")) {                      /* FILE@FRAME: game memory, once */
        static int done;
        const char *e = getenv("TGR_RAMDUMP"), *at = strchr(e, '@');
        if (!done && at && tgr_frame() >= (uint32_t)atoi(at + 1)) {
            char path[512];
            FILE *f;
            uint32_t seg[16] = { 0 };
            snprintf(path, sizeof path, "%.*s", (int)(at - e), e);
            if ((f = fopen(path, "wb"))) {
                fwrite(seg, 4, 16, f);
                fwrite(tgr_rdram, 1, 0x800000, f);
                fclose(f);
            }
            done = 1;
        }
    }
    if (s_frame_open) {
        frame_end();
        s_frame_open = 0;
    }
}
