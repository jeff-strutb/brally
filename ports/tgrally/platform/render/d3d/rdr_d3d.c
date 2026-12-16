/* rdr_d3d.c: rdr.h on Windows: Direct3D 12 where the machine has it, else
 * Direct3D 11 (rdr_d3d_api.h). D3D_API=11 or 12 in the environment asks for
 * one (d3d_common.h). The choice is made once, at rdr_init. Also what the two
 * renderers share: a draw's state for the shaders, the target's size, a
 * rectangle as two triangles, the letterbox. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdr_d3d_api.h"
#include "rdr_hlsl.h"
#include "d3d/d3d_common.h"
#include "host.h"

static const rdr_d3d_api *s_api;
static void *s_window;                                /* the host's window (rdr_window) */
static int s_gamma;

int rdr_covers(void) { return 0; }
int rdr_presents(void) { return 1; }
void rdr_vi(uint32_t ctrl) { s_gamma = (ctrl & 0x08) != 0; }

/* the host's window, on the main thread when it opens; the swap chain is made
 * for it when the renderer starts */
void rdr_window(void)
{
    s_window = host_window_handle();
}

int rdr_init(void)
{
    char gpu[128];
    int want = d3dc_api_wanted();
    if (s_api)
        return 1;
    gpu[0] = 0;
    if (want != 11 && rdr_d3d12_api.init(s_window, gpu, sizeof gpu)) {
        s_api = &rdr_d3d12_api;
    } else if (want != 12 && rdr_d3d11_api.init(s_window, gpu, sizeof gpu)) {
        s_api = &rdr_d3d11_api;
    } else {
        fprintf(stderr, "rdr: no Direct3D 12 or 11 device\n");
        return 0;
    }
    fprintf(stderr, "rdr: %s on %s\n", s_api->name, gpu[0] ? gpu : "?");
    return 1;
}

void rdr_frame_begin(float fb_w, float fb_h) { if (s_api) s_api->frame_begin(fb_w, fb_h); }
int rdr_texture(const uint8_t *rgba, int w, int h) { return s_api && w > 0 && h > 0 ? s_api->texture(rgba, w, h) : 0; }
void rdr_texture_free(int tex) { if (s_api && tex > 0) s_api->texture_free(tex); }
void rdr_triangles(const RdrState *st, const RdrVtx *v, int n) { if (s_api) s_api->draw(st, v, n, 1); }
void rdr_clear_depth(void) { if (s_api) s_api->clear_depth(); }
void rdr_frame_end(void) { if (s_api) s_api->frame_end(s_gamma); }

const uint32_t *rdr_frame_pixels(int *w, int *h)
{
    if (!s_api) {
        *w = *h = 0;
        return NULL;
    }
    return s_api->frame_pixels(w, h);
}

void rdr_rect(const RdrState *st, float x0, float y0, float x1, float y1, float s, float t, float dsdx,
              float dtdy, int fill, const float rgba[4])
{
    RdrVtx q[6];
    RdrState f;
    const RdrState *use = st;
    float xs[2] = { x0, x1 }, ys[2] = { y0, y1 };
    static const int order[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    int i;
    if (!s_api)
        return;
    if (fill == 1) {                                  /* a fill colour: the combiner passes it */
        f = *st;
        memset(&f.cc, 0, sizeof f.cc);
        for (i = 0; i < 3; i++)
            f.cc.rgb[0][i] = f.cc.a[0][i] = RDR_CC_ZERO;
        f.cc.rgb[0][3] = f.cc.a[0][3] = RDR_CC_PRIM;
        memcpy(f.prim, rgba, sizeof f.prim);
        f.cycle = 1;
        f.tile[0].tex = f.tile[1].tex = 0;
        f.lod_levels = 0;
        f.blend_mode = RDR_BLEND_OPAQUE;
        f.alpha_compare = 0;
        f.fog_blend = 0;
        use = &f;
    }
    for (i = 0; i < 6; i++) {
        RdrVtx *p = &q[i];
        memset(p, 0, sizeof *p);
        p->x = xs[order[i][0]];
        p->y = ys[order[i][1]];
        p->z = -1;
        p->w = 1;
        p->s = s + (p->x - x0) * dsdx;
        p->t = t + (p->y - y0) * dtdy;
    }
    s_api->draw(use, q, 6, 0);
}

/* ---- shared by the two renderers ---------------------------------------------------- */
void rdrd_target_size(void *hwnd, float fb_w, float fb_h, int *tw, int *th)
{
    int dw = 0, dh = 0;
    float k;
    if (hwnd && d3dc_window_drawable(hwnd))
        d3dc_client_size(hwnd, &dw, &dh);
    if (dw > 0 && dh > 0) {
        k = fminf(dw / fb_w, dh / fb_h);
        k = k < 0.25f ? 0.25f : k;
    } else {
        const char *e = getenv("TGR_SCALE");
        k = e ? (float)atof(e) : 1.0f;
        k = k < 0.25f ? 0.25f : k > 16 ? 16 : k;
    }
    *tw = (int)(fb_w * k + 0.5f);
    *th = (int)(fb_h * k + 0.5f);
    if (dw > 0 && abs(*tw - dw) <= 2)
        *tw = dw;
    if (dh > 0 && abs(*th - dh) <= 2)
        *th = dh;
}

void rdrd_uniforms(const RdrState *st, RdrdU *u, float scale, float fb_w, float fb_h, uint32_t seed)
{
    int c, k;
    memset(u, 0, sizeof *u);
    for (c = 0; c < 2; c++)
        for (k = 0; k < 4; k++) {
            u->cc[c * 2][k] = st->cc.rgb[c][k];
            u->cc[c * 2 + 1][k] = st->cc.a[c][k];
        }
    memcpy(u->prim, st->prim, sizeof u->prim);
    memcpy(u->env, st->env, sizeof u->env);
    memcpy(u->fog, st->fog, sizeof u->fog);
    memcpy(u->blendc, st->blend, sizeof u->blendc);
    u->plod = st->prim_lod_frac;
    u->scale = scale;
    u->cycle = st->cycle;
    u->filter = st->filter;
    u->fog_blend = st->fog_blend;
    u->alpha_cmp = st->alpha_compare;
    u->balpha = st->blend_alpha;
    u->fb[0] = fb_w;
    u->fb[1] = fb_h;
    u->seed = (int32_t)seed;
    u->lodn = st->lod_levels;
    for (k = 0; k < RDRD_NTEX; k++) {
        const RdrTile *t = k < 2 ? &st->tile[k] : &st->lod[k - 2];
        if (k >= 2 && k - 2 >= st->lod_levels)
            break;
        if (!t->tex)
            continue;
        if (k < 2)
            u->ntex |= 1 << k;
        u->tile[k].org[0] = t->s0;
        u->tile[k].org[1] = t->t0;
        u->tile[k].org[2] = t->sscale;
        u->tile[k].org[3] = t->tscale;
        u->tile[k].size[0] = t->w;
        u->tile[k].size[1] = t->h;
        u->tile[k].size[2] = t->mask_s;
        u->tile[k].size[3] = t->mask_t;
        u->tile[k].wrap[0] = t->clamp_s;
        u->tile[k].wrap[1] = t->clamp_t;
        u->tile[k].wrap[2] = t->mirror_s;
        u->tile[k].wrap[3] = t->mirror_t;
        u->tile[k].cl[0] = t->clamp_w;
        u->tile[k].cl[1] = t->clamp_h;
    }
}

void rdrd_handles(const RdrState *st, int h[RDRD_NTEX])
{
    int k;
    for (k = 0; k < RDRD_NTEX; k++)
        h[k] = k < 2 ? st->tile[k].tex : (k - 2 < st->lod_levels ? st->lod[k - 2].tex : 0);
}

int rdrd_mode(const RdrState *st, int depth)
{
    int b = st->aa && st->cvg_x_alpha && !st->force_bl ? 4 : st->blend_mode & 3;
    if (!depth)
        return b * 8;
    return b * 8 + (st->z_test != 0) * 4 + (st->z_write != 0) * 2 + (st->z_decal != 0);
}

int rdrd_scissor(const RdrState *st, float sx, float sy, int tw, int th, int sc[4])
{
    int x0 = (int)(st->scissor[0] * sx + 0.5f), y0 = (int)(st->scissor[1] * sy + 0.5f);
    int x1 = (int)(st->scissor[2] * sx + 0.5f), y1 = (int)(st->scissor[3] * sy + 0.5f);
    sc[0] = x0 < 0 ? 0 : x0;
    sc[1] = y0 < 0 ? 0 : y0;
    sc[2] = x1 > tw ? tw : x1;
    sc[3] = y1 > th ? th : y1;
    return sc[2] > sc[0] && sc[3] > sc[1];
}

void rdrd_letterbox(int ww, int wh, int tw, int th, int gamma, RdrdBlit *b)
{
    float sx = 1, sy = 1;
    if ((long)ww * th > (long)wh * tw)                /* letterbox to the frame's shape */
        sx = (float)((double)wh * tw / ((double)ww * th));
    else
        sy = (float)((double)ww * th / ((double)wh * tw));
    b->r[0] = -sx;
    b->r[1] = -sy;
    b->r[2] = 2 * sx;
    b->r[3] = 2 * sy;
    b->gamma = gamma;
}
