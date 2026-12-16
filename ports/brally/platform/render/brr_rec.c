/* brr_rec.c: see brr_rec.h. */
#include <stdlib.h>
#include <string.h>

#include "brr_rec.h"

brr_record brrec;

int brrec_vsync(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("BR_VSYNC");
        v = !(e && e[0] == '0');
    }
    return v;
}

static void *grow(void *p, size_t *cap, size_t need, size_t size, size_t first)
{
    void *q;
    size_t c = *cap;
    if (need <= c)
        return p;
    while (c < need)
        c = c ? c * 2 : first;
    q = realloc(p, c * size);
    if (!q)
        return NULL;
    *cap = c;
    return q;
}

#define GROW(arr, n, cap, need, first) \
    do { size_t c_ = (size_t)(cap); void *q_ = grow((arr), &c_, (size_t)(need), sizeof *(arr), (first)); \
         if (q_) { (arr) = q_; (cap) = c_; } } while (0)

void brrec_reset(void)
{
    brrec.nops = 0;
    brrec.nvtx = 0;
    brrec.nus = 0;
    brrec.npx = 0;
    brrec.batch_on = 0;
}

void brrec_batch_end(void)
{
    brrec.batch_on = 0;
}

static rec_op *op_new(int kind)
{
    rec_op *o;
    GROW(brrec.ops, brrec.nops, brrec.capops, brrec.nops + 1, 256);
    if (brrec.nops >= brrec.capops)
        return NULL;
    o = &brrec.ops[brrec.nops++];
    memset(o, 0, sizeof *o);
    o->kind = kind;
    return o;
}

static int uniforms(const brr_state *st, int vw, int vh)
{
    BrrU *u;
    int i;
    GROW(brrec.us, brrec.nus, brrec.capus, brrec.nus + 1, 256);
    if (brrec.nus >= brrec.capus)
        return -1;
    u = &brrec.us[brrec.nus];
    memset(u, 0, sizeof *u);
    u->cc_fn = st->cc_fn; u->cc_factor = st->cc_factor; u->cc_local = st->cc_local;
    u->cc_other = st->cc_other; u->cc_invert = st->cc_invert;
    u->ac_fn = st->ac_fn; u->ac_factor = st->ac_factor; u->ac_local = st->ac_local;
    u->ac_other = st->ac_other; u->ac_invert = st->ac_invert;
    u->tc_rgb_fn = st->tc_rgb_fn; u->tc_rgb_factor = st->tc_rgb_factor;
    u->tc_alpha_fn = st->tc_alpha_fn; u->tc_alpha_factor = st->tc_alpha_factor;
    u->tc_rgb_invert = st->tc_rgb_invert; u->tc_alpha_invert = st->tc_alpha_invert;
    u->has_tex = st->texture != 0;
    u->atest_fn = st->atest_fn;
    u->atest_ref = st->atest_ref;
    u->fog_mode = st->fog_mode & 0xFF;
    u->depth_mode = st->depth_mode;
    u->vw = (float)vw;
    u->vh = (float)vh;
    u->xf = (float)(st->xf >= 0 && st->xf < BRR_XF_MAX ? st->xf : 0);
    u->konst[0] = ((st->constant >> 16) & 0xFF) / 255.0f;
    u->konst[1] = ((st->constant >> 8) & 0xFF) / 255.0f;
    u->konst[2] = (st->constant & 0xFF) / 255.0f;
    u->konst[3] = (st->constant >> 24) / 255.0f;
    u->fog_color[0] = ((st->fog_color >> 16) & 0xFF) / 255.0f;
    u->fog_color[1] = ((st->fog_color >> 8) & 0xFF) / 255.0f;
    u->fog_color[2] = (st->fog_color & 0xFF) / 255.0f;
    if (u->fog_mode == 2)                           /* (the table is read only for table fog) */
        for (i = 0; i < 64; i++)
            u->fog[i] = st->fog_table[i] / 255.0f;
    if (brrec.nus && !memcmp(u, &brrec.us[brrec.nus - 1], sizeof *u))
        return brrec.nus - 1;
    return brrec.nus++;
}

static int clip_rect(int x0, int y0, int x1, int y1, int rw, int rh, int sc[4])
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > rw) x1 = rw;
    if (y1 > rh) y1 = rh;
    if (x1 <= x0 || y1 <= y0)
        return 0;
    sc[0] = x0;
    sc[1] = y0;
    sc[2] = x1;
    sc[3] = y1;
    return 1;
}

void brrec_draw(const brr_state *st, const brr_vertex *v, int n, int vw, int vh, int rw, int rh, uintptr_t tex)
{
    BrrV *o;
    int i;
    if (n < 3)
        return;
    if (!(brrec.batch_on && !memcmp(st, &brrec.batch_st, sizeof *st))) {
        rec_op *d;
        int sc[4], u;
        brrec.batch_on = 0;
        if (!clip_rect(st->sx0, st->sy0, st->sx1, st->sy1, rw, rh, sc))
            return;                                 /* (nothing of it inside its scissor) */
        if ((u = uniforms(st, vw, vh)) < 0 || !(d = op_new(REC_DRAW)))
            return;
        d->first = brrec.nvtx;
        d->u = u;
        d->tex = tex;
        d->smp = ((st->mag_filter || st->min_filter) ? 4 : 0) | (st->clamp_s ? 2 : 0) | (st->clamp_t ? 1 : 0);
        d->blend_src = st->blend_rgb_src & 15;
        d->blend_dst = st->blend_rgb_dst & 15;
        d->depth_on = st->depth_mode != 0;
        d->depth_fn = st->depth_fn & 7;
        d->depth_write = st->depth_mask != 0;
        memcpy(d->sc, sc, sizeof sc);
        brrec.batch_on = 1;
        brrec.batch_st = *st;
        brrec.batch_op = brrec.nops - 1;
    }
    GROW(brrec.vtx, brrec.nvtx, brrec.capvtx, brrec.nvtx + (uint32_t)n, 16384);
    if (brrec.nvtx + (uint32_t)n > brrec.capvtx)
        return;
    o = brrec.vtx + brrec.nvtx;
    for (i = 0; i < n; i++) {
        o[i].pos[0] = v[i].x;
        o[i].pos[1] = v[i].y;
        o[i].z = v[i].z;
        o[i].oow = v[i].oow;
        o[i].col[0] = v[i].r;
        o[i].col[1] = v[i].g;
        o[i].col[2] = v[i].b;
        o[i].col[3] = v[i].a;
        o[i].st[0] = v[i].s;
        o[i].st[1] = v[i].t;
    }
    brrec.nvtx += (uint32_t)n;
    brrec.ops[brrec.batch_op].count += (uint32_t)n;
}

void brrec_clear(uint32_t argb, float depth, int colour, int depthbuf, const brr_state *clip, int rw, int rh)
{
    rec_op *c;
    int sc[4];
    if ((!colour && !depthbuf) || !clip_rect(clip->sx0, clip->sy0, clip->sx1, clip->sy1, rw, rh, sc))
        return;
    brrec.batch_on = 0;
    if (!(c = op_new(REC_CLEAR)))
        return;
    memcpy(c->sc, sc, sizeof sc);
    c->rgba[0] = ((argb >> 16) & 0xFF) / 255.0f;
    c->rgba[1] = ((argb >> 8) & 0xFF) / 255.0f;
    c->rgba[2] = (argb & 0xFF) / 255.0f;
    c->rgba[3] = 1.0f;
    c->depth = depth < 0 ? 0 : depth > 1 ? 1 : depth;
    c->colour = colour;
    c->depthbuf = depthbuf;
}

size_t brrec_pixels(int w, int h, const uint16_t *p, int stride)
{
    size_t at = brrec.npx, n = (size_t)w * (size_t)h * 4;
    uint32_t *o;
    int i, j;
    GROW(brrec.px, brrec.npx, brrec.cappx, brrec.npx + n, (size_t)1 << 20);
    if (brrec.npx + n > brrec.cappx)
        return (size_t)-1;
    o = (uint32_t *)(brrec.px + at);
    for (j = 0; j < h; j++) {
        const uint16_t *r = (const uint16_t *)((const uint8_t *)p + (size_t)j * (size_t)stride);
        for (i = 0; i < w; i++) {
            uint32_t c = r[i];
            uint32_t R = (c >> 11) * 255 / 31, G = ((c >> 5) & 63) * 255 / 63, B = (c & 31) * 255 / 31;
            o[(size_t)j * (size_t)w + (size_t)i] = 0xFF000000u | R << 16 | G << 8 | B;   /* B8G8R8A8 */
        }
    }
    brrec.npx += n;
    return at;
}

void brrec_lfb(int x, int y, int w, int h, const uint16_t *p, int stride)
{
    rec_op *c;
    size_t at;
    brrec.batch_on = 0;
    if ((at = brrec_pixels(w, h, p, stride)) == (size_t)-1 || !(c = op_new(REC_LFB)))
        return;
    c->px = at;
    c->x = x;
    c->y = y;
    c->w = w;
    c->h = h;
}

void brrec_lfb_placed(const int d[4], int w, int h, const uint16_t *p, int stride)
{
    int n = brrec.nops;
    brrec_lfb(d[0], d[1], w, h, p, stride);
    if (brrec.nops > n)
        memcpy(brrec.ops[n].sc, d, sizeof brrec.ops[n].sc);
}

void brrec_lfb_scaled(const int d[4], uintptr_t tex)
{
    rec_op *c;
    brrec.batch_on = 0;
    if (!(c = op_new(REC_LFB_SCALED)))
        return;
    c->tex = tex;
    c->x = d[0];
    c->y = d[1];
    c->w = d[2] - d[0];
    c->h = d[3] - d[1];
}
