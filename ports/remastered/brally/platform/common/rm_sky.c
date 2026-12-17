/* rm_sky.c: Top Gear Rally Remastered: the race sky as one picture.
 *
 * Boss Rally's sky is the track's sky display list (header +0x50), drawn
 * first in every view by BrSceneSetupFrame with no depth and no lighting: a
 * ring of small panels around the camera, rows of 32x32 pictures, the same
 * panel used again at several places around the ring, with a flat cap above
 * and below.  Neighbouring panels do not meet: their edge colours differ by a
 * step or more, more where a panel is repeated beside itself.  At the
 * original's 640x480 in 16-bit colour the dither hid the steps; at a modern
 * resolution every panel edge is a line.
 *
 * At a track's load this joins them into one picture:
 *   - every textured triangle of the ring is laid out in it by its corners'
 *     angle around the ring (across) and height (up), and filled from its own
 *     panel's texture as the PC game draws it (the card's texels, filtered,
 *     at its s and t), at the finest panel's density;
 *   - the picture is then solved again from its own gradients (the standard
 *     seamless-stitching solve, Poisson): inside a panel they are the panel's,
 *     across a panel edge the mean of the two sides', into a cap none (the
 *     ring meets the cap's colour), so each panel keeps its picture and its
 *     edges are gone.  Around is periodic and up is a line, so the solve is
 *     exact and separable: an FFT a row, a tridiagonal a frequency.
 * The ring's vertices then carry their place in the picture to the renderer
 * as their s and t (the game scales them by its texture's factor, which
 * br_gfx.c takes off again), their own s and t kept in the colour the game
 * gives them and never shows (their normals: the sky is unlit, drawn flat
 * with the texture's colour alone), the third set to RM_SKY_TAG; br_gfx.c
 * draws a triangle whose colour is tagged from the picture instead of its
 * panel.  The game's geometry, clipping and caps
 * are untouched; the picture is affine across each triangle as the panel was.
 *
 * RM_SKY_LOG in the environment: one line a track of what was built. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "br_coretypes.h"
#include "br_globals.h"
#include "br_dl.h"
#include "br_trkhdr.h"
#include "br_addr32.h"
#include "rm_sky.h"

typedef struct { uint32_t w0, w1; } skywords;   /* a command, host order */
#undef fopen                /* (RM_SKY_LOG's dump: a host path, not the game's) */

/* a vertex as the game's vertex cache unpacks it (br_vtxcache.c, BrVtxExpand):
 * position, s and t in 1/32 texels, the last three bytes over 128 */
typedef struct { float x, y, z, s, t, n0, n1, n2; } skyvtx;

/* a panel's texture as the PC game draws it: the texture table's entry the
 * list's 0xDC binds (br_glidestate.c, BrTex3dMakeCurrent), its card slot's
 * texels decoded (br_gfx.c), the texels a unit of the vertices' s and t
 * (the entry's factor over the card's 256 for its longer side), and the
 * slot's clamp (Glide: 0 wraps) */
typedef struct {
    int idx;
    uint8_t *rgba;
    int w, h, cs, ct;
    float ks, kt;
} skytex;

#define MAXTEX 256
static skytex s_tex[MAXTEX];
static int s_ntex;

uint8_t *br_gfx_texture_rgba(BrGfxTexture t, int *w, int *h);   /* (br_gfx.c, Remastered) */

static const skytex *tex_get(int idx)
{
    int i, big;
    const BrTexSlot *sl;
    skytex *t;
    for (i = 0; i < s_ntex; i++)
        if (s_tex[i].idx == idx)
            return s_tex[i].rgba ? &s_tex[i] : NULL;
    if (s_ntex == MAXTEX)
        return NULL;
    t = &s_tex[s_ntex++];
    memset(t, 0, sizeof *t);
    t->idx = idx;
    if (!DAT_106b7aa0 || DAT_106b7aa0[idx].hTex < 0 || DAT_106b7aa0[idx].hTex >= 1024)
        return NULL;
    sl = &g_aBrTexSlot[DAT_106b7aa0[idx].hTex];
    if (!sl->bLive)
        return NULL;
    t->rgba = br_gfx_texture_rgba(sl->tex, &t->w, &t->h);   /* (the texels its texture was made from:
                                                               the slot's own pointer is the load's
                                                               buffer, another picture's by now) */
    if (!t->rgba)
        return NULL;
    big = t->w > t->h ? t->w : t->h;
    t->ks = DAT_106b7aa0[idx].scaleS * (float)big / 256.0f;
    t->kt = DAT_106b7aa0[idx].scaleT * (float)big / 256.0f;
    t->cs = sl->clampS;
    t->ct = sl->clampT;
    return t;
}

typedef struct {
    skyvtx *v[3];
    const skytex *tx;                   /* its panel */
    int comp;                           /* the panel placed: triangles sharing vertices;
                                           -1 not the ring; -2 a cap at an end of it */
    float u[3], vv[3];                  /* place in the picture */
} skytri;

#define MAXTRI 2048
#define MAXVTX 4096

static skytri s_tri[MAXTRI];
static int s_ntri;
static skyvtx *s_vtx[MAXVTX];
static int s_vcomp[MAXVTX];

static int vindex(skyvtx *p)
{
    int i;
    for (i = 0; i < MAXVTX && s_vtx[i]; i++)
        if (s_vtx[i] == p)
            return i;
    if (i == MAXVTX)
        return -1;
    s_vtx[i] = p;
    return i;
}

static int find(int *par, int i)
{
    while (par[i] != i)
        i = par[i] = par[par[i]];
    return i;
}

/* texel i along an axis of n: clamped, or wrapped */
static int axis(int i, int n, int clamp)
{
    if (clamp)
        return i < 0 ? 0 : i > n - 1 ? n - 1 : i;
    return ((i % n) + n) % n;
}

static void texel(const skytri *t, int i, int j, float *c)
{
    const uint8_t *p;
    i = axis(i, t->tx->w, t->tx->cs);
    j = axis(j, t->tx->h, t->tx->ct);
    p = t->tx->rgba + ((size_t)j * (size_t)t->tx->w + (size_t)i) * 4;
    c[0] = p[0];
    c[1] = p[1];
    c[2] = p[2];
}

/* the panel bilinear at the vertices' s, t (texel centres on the halves),
 * as the renderer filters it */
static void sample(const skytri *t, float s, float tt, float *c)
{
    float a[3], b[3], d[3], e[3], fx, fy;
    int i, j, k;
    s = s * t->tx->ks - 0.5f;
    tt = tt * t->tx->kt - 0.5f;
    i = (int)floorf(s);
    j = (int)floorf(tt);
    fx = s - (float)i;
    fy = tt - (float)j;
    texel(t, i, j, a);
    texel(t, i + 1, j, b);
    texel(t, i, j + 1, d);
    texel(t, i + 1, j + 1, e);
    for (k = 0; k < 3; k++)
        c[k] = (a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (d[k] * (1 - fx) + e[k] * fx) * fy;
}

/* in-place radix-2 FFT of n (a power of two) complex values; inverse unscaled */
static void fft(double *re, double *im, int n, int inverse)
{
    int i, j, k, len;
    for (i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            double t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (len = 2; len <= n; len <<= 1) {
        double ang = 2 * M_PI / len * (inverse ? 1 : -1);
        double wr = cos(ang), wi = sin(ang);
        for (i = 0; i < n; i += len) {
            double cr = 1, ci = 0;
            for (k = 0; k < len / 2; k++) {
                int a = i + k, b = i + k + len / 2;
                double xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
                double t;
                re[b] = re[a] - xr; im[b] = im[a] - xi;
                re[a] += xr; im[a] += xi;
                t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
}

/* the solve, one channel: x on W x H (around periodic, up a line, with the
 * caps' colours beyond its ends where there are caps) from the gradients the
 * picture f has inside each panel; id: the panel placed at a texel, -1 none */
static void solve(const float *f, const int *id, int W, int H, int haveBot, const float *bot,
                  int haveTop, const float *top, float *x)
{
    double *re = (double *)calloc((size_t)W * H, sizeof(double));
    double *im = (double *)calloc((size_t)W * H, sizeof(double));
    double *cp = (double *)malloc((size_t)H * sizeof(double));
    double *dr = (double *)malloc((size_t)H * sizeof(double));
    double *di = (double *)malloc((size_t)H * sizeof(double));
    int i, j, k;
    if (!re || !im || !cp || !dr || !di)
        goto out;
#define F(i_, j_) f[(size_t)(j_) * W + (((i_) + W) % W)]
#define ID(i_, j_) id[(size_t)(j_) * W + (((i_) + W) % W)]
    /* the right-hand side: for each edge p -> q wanting x_q - x_p = g, b_p -= g, b_q += g */
    for (j = 0; j < H; j++)
        for (i = 0; i < W; i++) {
            int p = ID(i, j), q;
            double g, n;
            /* across, to (i + 1, j) */
            q = ID(i + 1, j);
            g = 0; n = 0;
            if (p >= 0 && p == q)
                g = F(i + 1, j) - F(i, j), n = 1;
            else if (p >= 0 && q >= 0) {
                if (ID(i - 1, j) == p) g += F(i, j) - F(i - 1, j), n++;
                if (ID(i + 2, j) == q) g += F(i + 2, j) - F(i + 1, j), n++;
            }
            if (n) g /= n;
            re[(size_t)j * W + i] -= g;
            re[(size_t)j * W + (i + 1) % W] += g;
            /* up, to (i, j + 1) */
            if (j + 1 < H) {
                q = ID(i, j + 1);
                g = 0; n = 0;
                if (p >= 0 && p == q)
                    g = F(i, j + 1) - F(i, j), n = 1;
                else if (p >= 0 && q >= 0) {
                    if (j > 0 && ID(i, j - 1) == p) g += F(i, j) - F(i, j - 1), n++;
                    if (j + 2 < H && ID(i, j + 2) == q) g += F(i, j + 2) - F(i, j + 1), n++;
                }
                if (n) g /= n;
                re[(size_t)j * W + i] -= g;
                re[(size_t)(j + 1) * W + i] += g;
            }
        }
    /* the caps, fixed beyond the ends: x_p - cap wanted 0 */
    for (i = 0; i < W; i++) {
        if (haveBot) re[i] += bot[(size_t)i * 4];
        if (haveTop) re[(size_t)(H - 1) * W + i] += top[(size_t)i * 4];
    }
#undef F
#undef ID
    for (j = 0; j < H; j++)
        fft(re + (size_t)j * W, im + (size_t)j * W, W, 0);
    /* each frequency k: (Lv + 2 - 2 cos(2 pi k / W)) X = B, tridiagonal up */
    for (k = 0; k < W; k++) {
        double lk = 2.0 - 2.0 * cos(2 * M_PI * k / W), m;
        for (j = 0; j < H; j++) {
            double diag = lk + (j > 0) + (j + 1 < H) + (j == 0 && haveBot) + (j == H - 1 && haveTop);
            double br = re[(size_t)j * W + k], bi = im[(size_t)j * W + k];
            if (k == 0 && !haveBot && !haveTop)
                diag += 1e-9;           /* the constant: set after */
            if (j == 0) {
                m = diag;
                cp[j] = -1.0 / m;
                dr[j] = br / m;
                di[j] = bi / m;
            } else {
                m = diag + cp[j - 1];   /* (lower -1) * cp */
                cp[j] = -1.0 / m;
                dr[j] = (br + dr[j - 1]) / m;
                di[j] = (bi + di[j - 1]) / m;
            }
        }
        for (j = H - 2; j >= 0; j--) {
            dr[j] -= cp[j] * dr[j + 1];
            di[j] -= cp[j] * di[j + 1];
        }
        for (j = 0; j < H; j++) {
            re[(size_t)j * W + k] = dr[j];
            im[(size_t)j * W + k] = di[j];
        }
    }
    for (j = 0; j < H; j++)
        fft(re + (size_t)j * W, im + (size_t)j * W, W, 1);
    {
        double sx = 0, sf = 0, off = 0;
        size_t n = 0, t;
        if (!haveBot && !haveTop) {     /* no cap: the panels' own mean */
            for (t = 0; t < (size_t)W * H; t++)
                if (id[t] >= 0)
                    sx += re[t] / W, sf += f[t], n++;
            if (n)
                off = (sf - sx) / (double)n;
        }
        for (t = 0; t < (size_t)W * H; t++)
            x[t] = (float)(re[t] / W + off);
    }
out:
    free(re); free(im); free(cp); free(dr); free(di);
}

void rm_sky_track(void)
{
    const skywords *p;
    skyvtx *vb[256];
    const skytex *img = NULL;
    int i, j, k, n, c, ncomp = 0, *par;
    int haveBot = 0, haveTop = 0;
    float zmin = 1e30f, zmax = -1e30f, densu = 0, densv = 0;
    int W, H;
    float *f = NULL, *x = NULL, *botc = NULL, *topc = NULL;
    int *id = NULL;
    uint8_t *rgba = NULL;
    const char *log = getenv("RM_SKY_LOG");

    br_gfx_sky(NULL, 0, 0);
    if (!g_brTrkHdr.aDl50) {
        if (log) fprintf(stderr, "rm_sky: no sky list\n");
        return;
    }
    memset(vb, 0, sizeof vb);
    memset(s_vtx, 0, sizeof s_vtx);
    s_ntri = 0;
    for (i = 0; i < s_ntex; i++)        /* (a return before the end kept them) */
        free(s_tex[i].rgba);
    s_ntex = 0;

    /* the list, as the track's load left it (br_vtxcache.c, BrF3DListFixup;
     * the texture scan, g_pfn18AA0C4): words in host order, vertex loads
     * pointing at the unpacked vertices, triangle indices halved, each
     * texture's load a 0xDC binding its texture table entry and skipping the
     * console's own commands after it */
    for (p = BR_PTR32(const skywords *, g_brTrkHdr.aDl50), n = 0; n < 0x10000; p++, n++) {
        uint32_t w0 = p->w0, w1 = p->w1;
        int op = (int)(w0 >> 24), tri[6], nt = 0;
        if (op == 0xB8)
            break;
        switch (op) {
        case 0x04: {                    /* G_VTX: into the pool at v0 (BrDlVtxNoZ) */
            int cnt = (int)((w0 >> 10) & 0x3F), v0 = (int)((w0 >> 16) & 0xFF);
            skyvtx *s = BR_PTR32(skyvtx *, w1);
            for (k = 0; k < cnt && v0 + k < 256; k++)
                vb[v0 + k] = s + k;
            break;
        }
        case 0xDC:                      /* bind w0's entry, go on w1 commands later */
            img = tex_get((int)(w0 & 0xFFFFFF));
            if (w1 > 1) {
                p += w1 - 1;
                n += (int)w1 - 1;
            }
            break;
        case 0xBF:                      /* G_TRI1 */
            tri[0] = (w1 >> 16) & 0xFF; tri[1] = (w1 >> 8) & 0xFF; tri[2] = w1 & 0xFF; nt = 1;
            break;
        case 0xB1:                      /* G_TRI2 */
            tri[0] = (w0 >> 16) & 0xFF; tri[1] = (w0 >> 8) & 0xFF; tri[2] = w0 & 0xFF;
            tri[3] = (w1 >> 16) & 0xFF; tri[4] = (w1 >> 8) & 0xFF; tri[5] = w1 & 0xFF; nt = 2;
            break;
        }
        for (k = 0; k < nt && s_ntri < MAXTRI && img; k++) {
            skytri *t = &s_tri[s_ntri];
            if (!vb[tri[3 * k]] || !vb[tri[3 * k + 1]] || !vb[tri[3 * k + 2]])
                continue;
            for (j = 0; j < 3; j++)
                t->v[j] = vb[tri[3 * k + j]];
            t->tx = img;
            t->comp = -1;
            s_ntri++;
        }
    }

    /* a vertex this has placed before (the track loaded again, its unpacked
     * vertices kept by the game's vertex cache): its own s and t back */
    for (i = 0; i < s_ntri; i++)
        for (j = 0; j < 3; j++)
            if (s_tri[i].v[j]->n2 == RM_SKY_TAG) {
                s_tri[i].v[j]->s = s_tri[i].v[j]->n0;
                s_tri[i].v[j]->t = s_tri[i].v[j]->n1;
                s_tri[i].v[j]->n2 = 0;
            }

    /* the ring: a triangle standing up (taller than a twentieth of its width),
     * all its corners off the axis (a quarter of its farthest or more: else it
     * is a cone to a point overhead or underfoot, a cap) and within a quarter
     * turn of one another.  The rest (the caps, the ground's plates, a stray
     * piece across the middle) the game draws as it always has. */
    for (i = 0; i < s_ntri; i++) {
        skytri *t = &s_tri[i];
        float r[3], a[3], zlo = 1e30f, zhi = -1e30f, wide = 0, gap = 0;
        for (j = 0; j < 3; j++) {
            r[j] = hypotf(t->v[j]->x, t->v[j]->y);
            a[j] = atan2f(t->v[j]->y, t->v[j]->x);
            zlo = fminf(zlo, t->v[j]->z);
            zhi = fmaxf(zhi, t->v[j]->z);
            wide = fmaxf(wide, hypotf(t->v[j]->x - t->v[(j + 1) % 3]->x, t->v[j]->y - t->v[(j + 1) % 3]->y));
        }
        for (j = 0; j < 3; j++) {           /* the widest angle between two corners */
            float d = fabsf(a[j] - a[(j + 1) % 3]);
            gap = fmaxf(gap, d > (float)M_PI ? 2 * (float)M_PI - d : d);
        }
        if (fminf(r[0], fminf(r[1], r[2])) < 0.25f * fmaxf(r[0], fmaxf(r[1], r[2])) ||
            zhi - zlo < 0.05f * wide || gap > 0.5f * (float)M_PI)
            continue;
        for (j = 0; j < 3; j++) {
            zmin = fminf(zmin, t->v[j]->z);
            zmax = fmaxf(zmax, t->v[j]->z);
        }
        t->comp = 0;
    }
    if (!(zmax > zmin)) {
        if (log) fprintf(stderr, "rm_sky: %d triangles, no ring\n", s_ntri);
        return;
    }
    /* the caps that meet the ring's ends: flat at its end's height, or a cone
     * whose rim is (their colours there, per column, fixed at that end) */
    for (i = 0; i < s_ntri; i++) {
        skytri *t = &s_tri[i];
        float r[3], rmax;
        int rim = 0;
        if (t->comp >= 0)
            continue;
        for (j = 0; j < 3; j++)
            r[j] = hypotf(t->v[j]->x, t->v[j]->y);
        rmax = fmaxf(r[0], fmaxf(r[1], r[2]));
        for (j = 0; j < 3; j++)
            rim += r[j] >= 0.25f * rmax;
        if (t->v[0]->z == t->v[1]->z && t->v[1]->z == t->v[2]->z) {
            if (t->v[0]->z == zmax || t->v[0]->z == zmin)
                t->comp = -2;
        } else if (rim == 2) {
            float z = -1e30f;
            int ok = 1;
            for (j = 0; j < 3; j++)
                if (r[j] >= 0.25f * rmax) {
                    if (z > -1e30f && t->v[j]->z != z) ok = 0;
                    z = t->v[j]->z;
                }
            if (ok && (z == zmax || z == zmin))
                t->comp = -2;
        }
    }

    /* the panels placed: the ring's triangles joined by the vertices they share */
    par = (int *)malloc(MAXTRI * sizeof(int));
    if (!par)
        return;
    for (i = 0; i < s_ntri; i++)
        par[i] = i;
    for (i = 0; i < MAXVTX; i++)
        s_vcomp[i] = -1;
    for (i = 0; i < s_ntri; i++) {
        if (s_tri[i].comp < 0)
            continue;
        for (j = 0; j < 3; j++) {
            int vi = vindex(s_tri[i].v[j]);
            if (vi < 0)
                continue;
            if (s_vcomp[vi] < 0)
                s_vcomp[vi] = i;
            else
                par[find(par, i)] = find(par, s_vcomp[vi]);
        }
    }
    for (i = 0; i < s_ntri; i++)
        if (s_tri[i].comp >= 0 && find(par, i) == i)
            s_tri[i].comp = ncomp++;
    for (i = 0; i < s_ntri; i++)
        if (s_tri[i].comp >= 0)
            s_tri[i].comp = s_tri[find(par, i)].comp;

    /* each vertex's place: across by its angle around the ring, a placed
     * panel kept whole across the turn (its vertices lifted past 1 together),
     * up by its height */
    {
        float *uv = (float *)malloc(MAXVTX * sizeof(float));
        float *lo = (float *)malloc((size_t)(ncomp ? ncomp : 1) * sizeof(float));
        float *hi = (float *)malloc((size_t)(ncomp ? ncomp : 1) * sizeof(float));
        if (!uv || !lo || !hi) {
            free(uv); free(lo); free(hi); free(par);
            return;
        }
        /* a placed panel's angles from just past the widest gap between them
         * (lo: that start; hi: the gap found so far) */
        float *ang = (float *)malloc(MAXVTX * sizeof(float));
        int na;
        if (!ang) {
            free(uv); free(lo); free(hi); free(par);
            return;
        }
        for (i = 0; i < MAXVTX && s_vtx[i]; i++) {
            float a = atan2f(s_vtx[i]->y, s_vtx[i]->x) / (2.0f * (float)M_PI);
            uv[i] = a < 0 ? a + 1 : a;
        }
        for (c = 0; c < ncomp; c++) {
            na = 0;
            for (i = 0; i < s_ntri; i++)
                if (s_tri[i].comp == c)
                    for (j = 0; j < 3 && na < MAXVTX; j++)
                        ang[na++] = uv[vindex(s_tri[i].v[j])];
            for (i = 1; i < na; i++) {          /* sort (few) */
                float a = ang[i];
                for (j = i; j > 0 && ang[j - 1] > a; j--)
                    ang[j] = ang[j - 1];
                ang[j] = a;
            }
            lo[c] = na ? ang[0] : 0;
            hi[c] = -1;
            for (i = 0; i < na; i++) {
                float g = i + 1 < na ? ang[i + 1] - ang[i] : ang[0] + 1 - ang[i];
                if (g > hi[c]) {
                    hi[c] = g;
                    lo[c] = i + 1 < na ? ang[i + 1] : ang[0];
                }
            }
        }
        free(ang);
        for (i = 0; i < s_ntri; i++)
            if ((c = s_tri[i].comp) >= 0)
                for (j = 0; j < 3; j++) {
                    float a = uv[vindex(s_tri[i].v[j])] - lo[c];
                    s_tri[i].u[j] = lo[c] + (a < 0 ? a + 1 : a);
                    s_tri[i].vv[j] = (s_tri[i].v[j]->z - zmin) / (zmax - zmin);
                }
        free(uv); free(lo); free(hi);
    }
    free(par);

    /* the density: the finest panel's texels across and up */
    for (i = 0; i < s_ntri; i++) {
        skytri *t = &s_tri[i];
        double du1, du2, dv1, dv2, ds1, ds2, dt1, dt2, det, su, sv, tu, tv;
        if (t->comp < 0)
            continue;
        du1 = t->u[1] - t->u[0]; du2 = t->u[2] - t->u[0];
        dv1 = t->vv[1] - t->vv[0]; dv2 = t->vv[2] - t->vv[0];
        ds1 = (t->v[1]->s - t->v[0]->s) * t->tx->ks; ds2 = (t->v[2]->s - t->v[0]->s) * t->tx->ks;
        dt1 = (t->v[1]->t - t->v[0]->t) * t->tx->kt; dt2 = (t->v[2]->t - t->v[0]->t) * t->tx->kt;
        det = du1 * dv2 - du2 * dv1;
        if (fabs(det) < 1e-12)
            continue;
        su = (ds1 * dv2 - ds2 * dv1) / det; sv = (du1 * ds2 - du2 * ds1) / det;
        tu = (dt1 * dv2 - dt2 * dv1) / det; tv = (du1 * dt2 - du2 * dt1) / det;
        densu = fmaxf(densu, (float)sqrt(su * su + tu * tu));
        densv = fmaxf(densv, (float)sqrt(sv * sv + tv * tv));
    }
    for (W = 256; W < 4096 && (float)W < densu; W <<= 1)
        ;
    H = (int)ceilf(densv);
    if (H < 8) H = 8;
    if (H > 1024) H = 1024;

    f = (float *)calloc((size_t)W * H * 3, sizeof(float));
    x = (float *)malloc((size_t)W * H * sizeof(float));
    id = (int *)malloc((size_t)W * H * sizeof(int));
    rgba = (uint8_t *)malloc((size_t)W * H * 4);
    if (!f || !x || !id || !rgba)
        goto out;
    for (i = 0; i < W * H; i++)
        id[i] = -1;
    botc = (float *)calloc((size_t)W * 4, sizeof(float));
    topc = (float *)calloc((size_t)W * 4, sizeof(float));
    if (!botc || !topc)
        goto out;
    /* the caps' colours along the ring's ends, a column at a time: a flat
     * cap's at its middle, a cone's along its rim (count in [3]) */
    for (n = 0; n < s_ntri; n++) {
        skytri *t = &s_tri[n];
        float r[3], rmax, cc[3];
        int a = -1, b = -1;
        if (t->comp != -2)
            continue;
        for (j = 0; j < 3; j++)
            r[j] = hypotf(t->v[j]->x, t->v[j]->y);
        rmax = fmaxf(r[0], fmaxf(r[1], r[2]));
        for (j = 0; j < 3; j++)
            if (r[j] >= 0.25f * rmax) {
                if (a < 0) a = j;
                else b = j;
            }
        if (t->v[0]->z == t->v[1]->z && t->v[1]->z == t->v[2]->z && b >= 0 && r[3 - a - b] >= 0.25f * rmax) {
            float *e = t->v[0]->z == zmax ? topc : botc;
            sample(t, (t->v[0]->s + t->v[1]->s + t->v[2]->s) / 3.0f, (t->v[0]->t + t->v[1]->t + t->v[2]->t) / 3.0f, cc);
            for (i = 0; i < W; i++)          /* a flat cap: everywhere, weakly */
                for (k = 0; k < 3; k++)
                    e[(size_t)i * 4 + k] += cc[k] * 1e-3f;
            for (i = 0; i < W; i++)
                e[(size_t)i * 4 + 3] += 1e-3f;
        } else if (b >= 0) {                /* a cone: its rim from a to b */
            float *e = t->v[a]->z == zmax ? topc : botc;
            float ua = atan2f(t->v[a]->y, t->v[a]->x) / (2.0f * (float)M_PI);
            float ub = atan2f(t->v[b]->y, t->v[b]->x) / (2.0f * (float)M_PI);
            float du = ub - ua;
            if (du > 0.5f) du -= 1;
            if (du < -0.5f) du += 1;
            for (i = 0; i < W; i++) {
                float uc = ((float)i + 0.5f) / (float)W, l = uc - ua;
                l -= floorf(l + 0.5f);              /* -0.5..0.5 from a */
                l = du != 0 ? l / du : -1;
                if (l < 0 || l > 1)
                    continue;
                sample(t, (1 - l) * t->v[a]->s + l * t->v[b]->s,
                       (1 - l) * t->v[a]->t + l * t->v[b]->t, cc);
                for (k = 0; k < 3; k++)
                    e[(size_t)i * 4 + k] += cc[k];
                e[(size_t)i * 4 + 3] += 1;
            }
        }
    }
    for (i = 0; i < W; i++) {
        if (botc[(size_t)i * 4 + 3] > 0) {
            haveBot = 1;
            for (k = 0; k < 3; k++)
                botc[(size_t)i * 4 + k] /= botc[(size_t)i * 4 + 3];
        }
        if (topc[(size_t)i * 4 + 3] > 0) {
            haveTop = 1;
            for (k = 0; k < 3; k++)
                topc[(size_t)i * 4 + k] /= topc[(size_t)i * 4 + 3];
        }
    }
    for (i = 0; i < W; i++)                 /* (an end is fixed all round or not at all) */
        if ((haveBot && !(botc[(size_t)i * 4 + 3] > 0)) || (haveTop && !(topc[(size_t)i * 4 + 3] > 0)))
            haveBot = haveTop = 0;

    /* the picture from the panels: each texel's centre in the triangle that
     * holds it, the panel sampled at the s, t there */
    for (n = 0; n < s_ntri; n++) {
        skytri *t = &s_tri[n];
        float umin, umax, vmin, vmax, det;
        int i0, i1, j0, j1;
        if (t->comp < 0)
            continue;
        umin = fminf(t->u[0], fminf(t->u[1], t->u[2])); umax = fmaxf(t->u[0], fmaxf(t->u[1], t->u[2]));
        vmin = fminf(t->vv[0], fminf(t->vv[1], t->vv[2])); vmax = fmaxf(t->vv[0], fmaxf(t->vv[1], t->vv[2]));
        det = (t->u[1] - t->u[0]) * (t->vv[2] - t->vv[0]) - (t->u[2] - t->u[0]) * (t->vv[1] - t->vv[0]);
        if (fabsf(det) < 1e-12f)
            continue;
        i0 = (int)floorf(umin * W - 0.5f); i1 = (int)ceilf(umax * W - 0.5f);
        j0 = (int)floorf(vmin * H - 0.5f); j1 = (int)ceilf(vmax * H - 0.5f);
        if (j0 < 0) j0 = 0;
        if (j1 > H - 1) j1 = H - 1;
        for (j = j0; j <= j1; j++)
            for (i = i0; i <= i1; i++) {
                float uc = ((float)i + 0.5f) / (float)W, vc = ((float)j + 0.5f) / (float)H;
                float b1 = ((uc - t->u[0]) * (t->vv[2] - t->vv[0]) - (t->u[2] - t->u[0]) * (vc - t->vv[0])) / det;
                float b2 = ((t->u[1] - t->u[0]) * (vc - t->vv[0]) - (uc - t->u[0]) * (t->vv[1] - t->vv[0])) / det;
                float b0 = 1 - b1 - b2, cc[3];
                int ii = ((i % W) + W) % W;
                size_t at = (size_t)j * W + ii;
                if (b0 < -1e-5f || b1 < -1e-5f || b2 < -1e-5f || id[at] >= 0)
                    continue;
                sample(t, b0 * t->v[0]->s + b1 * t->v[1]->s + b2 * t->v[2]->s,
                       b0 * t->v[0]->t + b1 * t->v[1]->t + b2 * t->v[2]->t, cc);
                for (k = 0; k < 3; k++)
                    f[(size_t)k * W * H + at] = cc[k];
                id[at] = t->comp;
            }
    }

    for (k = 0; k < 3; k++) {
        solve(f + (size_t)k * W * H, id, W, H, haveBot, botc + k, haveTop, topc + k, x);
        for (i = 0; i < W * H; i++) {
            float v = x[i] + 0.5f;
            rgba[(size_t)i * 4 + k] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    }
    for (i = 0; i < W * H; i++)
        rgba[(size_t)i * 4 + 3] = 255;

    /* the ring's vertices: their place for s and t (RM_SKY_ST a unit), their
     * own kept in the first two colours, the tag in the third */
    for (i = 0; i < s_ntri; i++)
        if (s_tri[i].comp >= 0)
            for (j = 0; j < 3; j++) {
                skyvtx *v = s_tri[i].v[j];
                if (v->n2 == RM_SKY_TAG)
                    continue;           /* (shared: placed already) */
                v->n0 = v->s;
                v->n1 = v->t;
                v->s = s_tri[i].u[j] * RM_SKY_ST;
                v->t = s_tri[i].vv[j] * RM_SKY_ST;
                v->n2 = RM_SKY_TAG;
            }
    if (log) {
        int cov = 0;
        for (i = 0; i < W * H; i++)
            cov += id[i] >= 0;
        fprintf(stderr, "rm_sky: %d triangles, %d panels placed, %dx%d (%.0f x %.0f texels), "
                "covered %.1f%%, caps %d %d, z %g..%g\n", s_ntri, ncomp, W, H, densu, densv,
                100.0 * cov / (W * H), haveBot, haveTop, zmin, zmax);
        if (log[0] && strcmp(log, "1")) {   /* a path: the picture before and after, as raw RGB */
            FILE *o = fopen(log, "wb");
            if (o) {
                fwrite(&W, sizeof W, 1, o);
                fwrite(&H, sizeof H, 1, o);
                fwrite(f, sizeof(float), (size_t)W * H * 3, o);
                fwrite(id, sizeof(int), (size_t)W * H, o);
                fwrite(rgba, 1, (size_t)W * H * 4, o);
                fclose(o);
            }
        }
    }
    br_gfx_sky(rgba, W, H);
    rgba = NULL;
out:
    free(f); free(x); free(id); free(rgba); free(botc); free(topc);
    for (i = 0; i < s_ntex; i++)
        free(s_tex[i].rgba);
    s_ntex = 0;
}
