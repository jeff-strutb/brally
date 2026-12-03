/* rm_signgeom.c: Top Gear Rally Remastered: a sign's shape as it stands in a
 * track (signlogos.c chooses the logo that fits it).
 *
 * A track picture is drawn on its faces stretched as the faces' corners map
 * it: a picture 128 by 32 may stand on a sign twice as wide as high.  For the
 * track's texture `idx`, every face of the track's pieces drawn with it (their
 * lists as the track's load left them: rm_sky.c says how) gives, in the world,
 * the length one step of the picture's s covers and one step of its t; the
 * answer is the median over the faces of the first over the second. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "br_coretypes.h"
#include "br_globals.h"
#include "br_trkhdr.h"
#include "br_addr32.h"

typedef struct { uint32_t w0, w1; } sw;                          /* a command, host order */
typedef struct { float x, y, z, s, t, n0, n1, n2; } svtx;        /* as the game's lists hold them */

static float *s_ratio;
static int s_n, s_cap;

static void face(const float *m, const svtx *a, const svtx *b, const svtx *c)
{
    float p[3][3], e1[3], e2[3], ds1, dt1, ds2, dt2, det, us[3], ut[3], ls, lt;
    const svtx *v[3] = { a, b, c };
    int j, k;
    for (j = 0; j < 3; j++)
        for (k = 0; k < 3; k++)
            p[j][k] = v[j]->x * m[0 + k] + v[j]->y * m[4 + k] + v[j]->z * m[8 + k] + m[12 + k];
    for (k = 0; k < 3; k++) {
        e1[k] = p[1][k] - p[0][k];
        e2[k] = p[2][k] - p[0][k];
    }
    ds1 = b->s - a->s; dt1 = b->t - a->t;
    ds2 = c->s - a->s; dt2 = c->t - a->t;
    det = ds1 * dt2 - ds2 * dt1;
    if (fabsf(det) < 1e-6f)
        return;
    /* the world's step for one of s and one of t: [e1 e2] = [us ut] [ds1 ds2; dt1 dt2] */
    for (k = 0; k < 3; k++) {
        us[k] = (e1[k] * dt2 - e2[k] * dt1) / det;
        ut[k] = (e2[k] * ds1 - e1[k] * ds2) / det;
    }
    ls = sqrtf(us[0] * us[0] + us[1] * us[1] + us[2] * us[2]);
    lt = sqrtf(ut[0] * ut[0] + ut[1] * ut[1] + ut[2] * ut[2]);
    if (ls <= 0 || lt <= 0)
        return;
    if (s_n == s_cap) {
        s_cap = s_cap ? s_cap * 2 : 64;
        s_ratio = (float *)realloc(s_ratio, sizeof(float) * (size_t)s_cap * 2);
    }
    {
        float cx = e1[1] * e2[2] - e1[2] * e2[1], cy = e1[2] * e2[0] - e1[0] * e2[2], cz = e1[0] * e2[1] - e1[1] * e2[0];
        s_ratio[2 * s_n] = ls / lt;
        s_ratio[2 * s_n + 1] = 0.5f * sqrtf(cx * cx + cy * cy + cz * cz);   /* (its area: the weight) */
        s_n++;
    }
}

static void walk(const sw *p, const float *m, int idx, int depth)
{
    const svtx *vb[256];
    int tex = -1, n;
    memset(vb, 0, sizeof vb);
    for (n = 0; n < 0x40000; p++, n++) {
        uint32_t w0 = p->w0, w1 = p->w1;
        int op = (int)(w0 >> 24), tri[6], nt = 0, k;
        if (op == 0xB8)
            return;
        switch (op) {
        case 0x04: {
            int cnt = (int)((w0 >> 10) & 0x3F), v0 = (int)((w0 >> 16) & 0xFF);
            const svtx *s = BR_PTR32(const svtx *, w1);
            for (k = 0; k < cnt && v0 + k < 256; k++)
                vb[v0 + k] = s + k;
            break;
        }
        case 0x06:
            if (depth < 8)
                walk(BR_PTR32(const sw *, w1), m, idx, depth + 1);
            if (w0 & 0x00010000)
                return;
            break;
        case 0xDC:
            tex = (int)(w0 & 0xFFFFFF);
            if (w1 > 1) {
                p += w1 - 1;
                n += (int)w1 - 1;
            }
            break;
        case 0xBF:
            tri[0] = (w1 >> 16) & 0xFF; tri[1] = (w1 >> 8) & 0xFF; tri[2] = w1 & 0xFF; nt = 1;
            break;
        case 0xB1:
            tri[0] = (w0 >> 16) & 0xFF; tri[1] = (w0 >> 8) & 0xFF; tri[2] = w0 & 0xFF;
            tri[3] = (w1 >> 16) & 0xFF; tri[4] = (w1 >> 8) & 0xFF; tri[5] = w1 & 0xFF; nt = 2;
            break;
        }
        if (tex == idx)
            for (k = 0; k < nt; k++)
                if (vb[tri[3 * k]] && vb[tri[3 * k + 1]] && vb[tri[3 * k + 2]])
                    face(m, vb[tri[3 * k]], vb[tri[3 * k + 1]], vb[tri[3 * k + 2]]);
    }
}

static int fl_cmp(const void *x, const void *y)
{
    float a = *(const float *)x, b = *(const float *)y;
    return a < b ? -1 : a > b;
}

/* the world's length of one step of s over one of t on texture idx's faces;
   0 when no face of the track's is drawn with it */
float rm_sign_texel_aspect(int idx)
{
    int i;
    float r;
    s_n = 0;
    if (idx < 0 || !g_brTrkHdr.aInstances)
        return 0;
    for (i = 0; i < g_brTrkHdr.cInstances; i++) {
        const float *rec = (const float *)(BR_PTR32(uint8_t *, g_brTrkHdr.aInstances) + i * 0x54);
        uint32_t dl = *(const uint32_t *)((const uint8_t *)rec + 0x44);
        if (dl)
            walk(BR_PTR32(const sw *, dl), rec, idx, 0);
    }
    if (!s_n)
        return 0;
    /* the median by area: where the sign shows largest decides */
    qsort(s_ratio, (size_t)s_n, sizeof(float) * 2, fl_cmp);
    {
        double total = 0, acc = 0;
        for (i = 0; i < s_n; i++)
            total += s_ratio[2 * i + 1];
        r = s_ratio[0];
        for (i = 0; i < s_n; i++) {
            acc += s_ratio[2 * i + 1];
            r = s_ratio[2 * i];
            if (acc >= total * 0.5)
                break;
        }
    }
    if (getenv("RM_SIGN_LOG")) {        /* (a check: every face's, its area) */
        fprintf(stderr, "rm_sign: texture %d on %d faces, a step of s over one of t (area):", idx, s_n);
        for (i = 0; i < s_n && i < 24; i++)
            fprintf(stderr, " %.2f (%.0f)", s_ratio[2 * i], s_ratio[2 * i + 1]);
        fprintf(stderr, "; by area %.2f\n", r);
    }
    return r;
}
