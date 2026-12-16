/* track.h -- the loaded track: cartridge data, unpacked to 0x80025C00.  The
 * header, the objects, the path segments and their points, the camera
 * checkpoints, the gates and the specials are turned to host order as the
 * track loads (BrTrackHostOrder); what the display lists and the collision
 * and lookup tables hold (vertices, triangles, grid cells, trigger lists,
 * texture slots) stays big-endian as loaded (tgr_core.h), read through
 * BE16/BE32/BEF/BEPTR.  Addresses inside are original ones (the track is
 * built for its load address and is never rebased), a TgrAddr in host order.
 *
 * One definition for what the decomp's files each declared a part of
 * (BrTrackHdr, BrTrackFog, BrTrackGeom, BrTrackGates, BrTrackPaths,
 * BrRaceTrack, BrLoadHdr were views of this header).
 */
#ifndef TGR_TRACK_H
#define TGR_TRACK_H
#include "tgr/vec.h"

typedef struct { bef_t x, y, z; } BrVec3be;    /* a BrVec3 in cartridge data left as loaded */

/* a track object (0x54 bytes) */
typedef struct BrTrackObj {
    float m[4][4];              /* 0x00  its matrix; m[0][0] is its scale, m[3] its position */
    float scale;                /* 0x40  1 / the length of its x axis (BrTrackLoad) */
    TgrAddr dl;                 /* 0x44  its display list (segment 6) */
    unsigned short hide;        /* 0x48  hidden when it meets D_8028C770 */
    unsigned short x4a;
    unsigned short flags;       /* 0x4C  0x2000 unscaled; 0x10 a tunnel (no rain, no skids on snow);
                                 *       4 keeps the colour override; 8 set when patched */
    unsigned short tris;        /* 0x4E */
    unsigned short vtxs;        /* 0x50 */
    unsigned short x52;
} BrTrackObj;

/* a track texture in RAM (0x24 bytes) */
typedef struct BrTexSlot {
    be32_t dst;                 /* 0x00  the texture */
    be32_t palDst;              /* 0x04  its palette */
    be32_t anim;                /* 0x08  animated: its frames (BrTexAnim); else a palette index */
    char pad0c[0x20 - 0x0C];
    be32_t bits;                /* 0x20  x20:4 fmt:4 x20b:3 animated:1 x20c:2 size:18, from the top */
} BrTexSlot;
#define BR_TEXSLOT_FMT(t)       ((BE32((t)->bits) >> 24) & 0xF)     /* 1: 16-colour palette; 0xB: a night bank */
#define BR_TEXSLOT_ANIMATED(t)  ((BE32((t)->bits) >> 20) & 1)
#define BR_TEXSLOT_SIZE(t)      (BE32((t)->bits) & 0x3FFFF)         /* texture bytes */

/* one frame of an animated track texture (0xC bytes) */
typedef struct BrTexKey {
    be32_t tex;                 /* texture's ROM offset, -1 for none */
    be32_t pal;                 /* palette's ROM offset, -1 for none */
    be32_t time;                /* when the next frame starts */
} BrTexKey;
typedef struct BrTexAnim {
    be16_t x0;
    be16_t n;                   /* 0x02  frames + 1 */
    be32_t x4;
    be32_t t0;                  /* 0x08  -1: a day/night pair */
    BrTexKey key[1];            /* 0x0C */
} BrTexAnim;

/* a collision triangle's record (8 bytes) */
typedef struct BrTrackTri {
    be16_t v[3];                /* its vertices */
    be16_t surface;             /* 0x06  its surface id */
} BrTrackTri;

/* a timing gate across the track (0x14 bytes) */
typedef struct BrGate {
    float a[2];                 /* 0x00  its two posts, x and y */
    float b[2];                 /* 0x08 */
    float award;                /* 0x10  seconds it would grant (printed only) */
} BrGate;

/* one of the track's special objects (12 bytes) */
typedef struct BrSpecial {
    unsigned int obj;           /* 0x00  its track object */
    union {
        unsigned int n;
        float f;
    } arg;                      /* 0x04  a count, a path, or an angle */
    unsigned char kind;         /* 0x08  0-2 spinner (z, x, y axis), 3 airplane, 4/5 its
                                 *       left/right path, 6 its trigger, 7 waterfall */
    char pad09[3];
} BrSpecial;

/* a point on a path segment (0x28 bytes) */
typedef struct BrPathPt {
    BrVec3 left;                /* 0x00  the track's left edge */
    BrVec3 pos;                 /* 0x0C  its centre */
    BrVec3 right;               /* 0x18  its right edge */
    float dist;                 /* 0x24  distance along the track */
} BrPathPt;

/* a path segment */
typedef struct BrPathSeg {
    TgrAddr next;               /* 0x00  BrPathSeg */
    TgrAddr alt;                /* 0x04  taken when this one is closed */
    char pad08[0x10 - 0x08];
    unsigned char x0, y0, x1, y1; /* 0x10  the grid cells it covers */
    unsigned short count;       /* 0x14  points */
    unsigned short flags;       /* 0x16  bit 0: closed */
    char pad18[0x40 - 0x18];
    BrPathPt pt[1];             /* 0x40 */
} BrPathSeg;

/* the loaded track's header (0x230 bytes) at 0x80025C00 */
typedef struct BrTrackHdr {
    unsigned int x00;                 /* 0x00  BrTrackLoad keeps the packed size here until the unpack */
    unsigned int hdrSize;             /* 0x04  0x230 */
    char pad08[0x0C - 0x08];
    TgrAddr tris;                /* 0x0C  BrTrackTri[]: 4 vertex indices per triangle */
    TgrAddr x10;
    TgrAddr verts;               /* 0x14  BrVec3be[] */
    unsigned int nTex;                /* 0x18 */
    TgrAddr tex;                 /* 0x1C  BrTexSlot[nTex] */
    TgrAddr gridEntries;         /* 0x20  be16_t[]: the cells' entries, read through queues (D_80025C20) */
    TgrAddr gridCells;           /* 0x24  be16_t[64 * 64 + 1]: each cell's first entry (D_80025C24) */
    float x28;                  /* 0x28 */
    float x2c;
    char pad30[0x38 - 0x30];
    float fogLo;                /* 0x38  the altitude the fog starts at (also x38) */
    float fogHi;                /* 0x3C  and where it is full (also x3c) */
    BrVec3 start;             /* 0x40  the start line */
    float heading;              /* 0x4C  facing along the start line */
    TgrAddr x50;                 /* 0x50  (D_80025C50) */
    char pad54[0x5C - 0x54];
    TgrAddr names;               /* 0x5C  the objects' names (char *[]), 0 when the build has none */
    TgrAddr objs;                /* 0x60  BrTrackObj[nObjs] */
    unsigned int nObjs;               /* 0x64 */
    TgrAddr queue2;              /* 0x68  be16_t[]: the second queue table (D_80025C68) */
    TgrAddr x6c;                 /* 0x6C  be16_t[] (D_80025C6C) */
    TgrAddr path;                /* 0x70  the path's first segment (D_80025C70) */
    char pad74[0x78 - 0x74];
    TgrAddr segs;                /* 0x78  every segment (TgrAddr[nSegs]) */
    unsigned int nSegs;               /* 0x7C */
    unsigned char fogColour[3]; /* 0x80  the track's fog colour */
    char pad83;
    TgrAddr cams;                /* 0x84  the camera checkpoints: BrVec3be[] (D_80025C84) */
    unsigned int nCams;               /* 0x88  and their count (D_80025C88) */
    TgrAddr triggers;            /* 0x8C  zero-terminated trigger id lists (be16_t) */
    TgrAddr triTrigger;          /* 0x90  each triangle's list in triggers (be16_t) */
    TgrAddr surf;                /* 0x94  per triangle: surface bits */
    BrGate gate[10];            /* 0x98 */
    unsigned int nGates;              /* 0x160 */
    BrSpecial specials[16];     /* 0x164 */
    unsigned int nSpecials;           /* 0x224 */
    char pad228[0x230 - 0x228];
} BrTrackHdr;

extern BrTrackHdr D_80025C00;

#define BR_TRACK            (&D_80025C00)
#define BR_TRACKOBJS()      TGR_PTR(BrTrackObj *, D_80025C00.objs)
void BrTrackHostOrder(void);        /* startup/boot.c: the loaded track's host-order parts */

/* Vectors and matrices of the track as native floats: the ones turned to host
 * order at load (the objects', the path's) are floats already; the ones left
 * as loaded (BrVec3be, bef_t) are read out.  Each helper takes either. */
static inline void br_vec3_from_be(float *out, const BrVec3be *v)
{
    out[0] = BEF(v->x);
    out[1] = BEF(v->y);
    out[2] = BEF(v->z);
}
static inline void br_vec3_from_f(float *out, const BrVec3 *v)
{
    out[0] = v->x;
    out[1] = v->y;
    out[2] = v->z;
}
#define br_vec3_from(out, v) _Generic((v), BrVec3be *: br_vec3_from_be, const BrVec3be *: br_vec3_from_be, \
                                      default: br_vec3_from_f)(out, v)
/* a vector read natively, for code that hands it to the vector routines: a
 * short-lived copy of one left as loaded (one of 32 in turn), never written
 * through; one already native is itself */
static inline BrVec3 *brv_be(const BrVec3be *p)
{
    static BrVec3 ring[32];
    static int k;
    BrVec3 *v = &ring[k++ & 31];
    v->x = BEF(p->x);
    v->y = BEF(p->y);
    v->z = BEF(p->z);
    return v;
}
static inline BrVec3 *brv_f(BrVec3 *p) { return p; }
#define BRV(p) _Generic((p), BrVec3be *: brv_be, const BrVec3be *: brv_be, default: brv_f)(p)
/* the same for a few floats (posts, rows: up to 4) and matrices */
static inline float *brf_be(const bef_t *p)
{
    static float ring[32][4];
    static int k;
    float *v = ring[k++ & 31];
    v[0] = BEF(p[0]);
    v[1] = BEF(p[1]);
    v[2] = BEF(p[2]);
    v[3] = BEF(p[3]);
    return v;
}
static inline float *brf_f(float *p) { return p; }
#define BRF(p) _Generic((p), bef_t *: brf_be, const bef_t *: brf_be, default: brf_f)(p)
static inline float (*brm_be(const bef_t (*m)[4]))[4]
{
    static float ring[8][4][4];
    static int k;
    float (*v)[4] = ring[k++ & 7];
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            v[i][j] = BEF(m[i][j]);
    return v;
}
static inline float (*brm_f(float (*m)[4]))[4] { return m; }
#define BRM(m) _Generic((m), bef_t (*)[4]: brm_be, const bef_t (*)[4]: brm_be, default: brm_f)(m)
static inline void br_vec3_to_be(BrVec3be *v, const float *in)
{
    SETF(v->x, in[0]);
    SETF(v->y, in[1]);
    SETF(v->z, in[2]);
}
static inline void br_vec3_to_f(BrVec3 *v, const float *in)
{
    v->x = in[0];
    v->y = in[1];
    v->z = in[2];
}
#define br_vec3_to(v, in) _Generic((v), BrVec3be *: br_vec3_to_be, default: br_vec3_to_f)(v, in)
static inline void br_mat4_to_be(bef_t (*m)[4], float (*in)[4])
{
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            SETF(m[i][j], in[i][j]);
}
static inline void br_mat4_to_f(float (*m)[4], float (*in)[4])
{
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            m[i][j] = in[i][j];
}
#define br_mat4_to(m, in) _Generic((m), bef_t (*)[4]: br_mat4_to_be, default: br_mat4_to_f)(m, in)
static inline void br_mat4_from_be(float (*out)[4], const bef_t (*m)[4])
{
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            out[i][j] = BEF(m[i][j]);
}
static inline void br_mat4_from_f(float (*out)[4], const float (*m)[4])
{
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            out[i][j] = m[i][j];
}
#define br_mat4_from(out, m) _Generic((m), bef_t (*)[4]: br_mat4_from_be, const bef_t (*)[4]: br_mat4_from_be, \
                                      default: br_mat4_from_f)(out, m)
#endif
