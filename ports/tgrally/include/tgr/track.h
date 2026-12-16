/* track.h -- the loaded track: native structures, built once when the track
 * is loaded (BrTrackLoad, startup/boot.c).
 *
 * The cartridge's track file is unpacked into tgr_trackblob and read from
 * there, in the cartridge's byte order and with addresses built for its load
 * address, into the structures below: host-order numbers, real pointers,
 * tables of the right element type.  Nothing here is read through the
 * big-endian accessors afterwards.  What stays in the blob are the models'
 * own data (the display lists and vertices gx_mesh_* reads into native
 * commands and vertices), the textures' bytes (the slots point at them) and
 * the strings; the blob is also where the music modules are staged before a
 * track is loaded.
 *
 * One definition for what the decomp's files each declared a part of
 * (BrTrackHdr, BrTrackFog, BrTrackGeom, BrTrackGates, BrTrackPaths,
 * BrRaceTrack, BrLoadHdr were views of this header).
 */
#ifndef TGR_TRACK_H
#define TGR_TRACK_H
#include "tgr/vec.h"
#include "tgr/gbi.h"

typedef struct { bef_t x, y, z; } BrVec3be;    /* a BrVec3 in cartridge data left as loaded (a car model's) */

/* a track object */
typedef struct BrTrackObj {
    float m[4][4];              /* its matrix; m[0][0] is its scale, m[3] its position */
    float scale;                /* 1 / the length of its x axis (BrTrackLoad) */
    Gfx *dl;                    /* its commands (NULL for none) */
    unsigned short hide;        /* hidden when it meets D_8028C770 */
    unsigned short x4a;
    unsigned short flags;       /* 0x2000 unscaled; 0x10 a tunnel (no rain, no skids on snow);
                                 * 4 keeps the colour override; 8 set when patched */
    unsigned short tris;
    unsigned short vtxs;
    unsigned short x52;
} BrTrackObj;

/* one frame of an animated track texture */
typedef struct BrTexKey {
    int tex;                    /* texture's ROM offset, -1 for none */
    int pal;                    /* palette's ROM offset, -1 for none */
    unsigned int time;          /* when the next frame starts */
} BrTexKey;
typedef struct BrTexAnim {
    unsigned short x0;
    unsigned short n;           /* frames + 1 */
    unsigned int x4;
    unsigned int t0;            /* -1: a day/night pair */
    BrTexKey key[1];            /* n of them */
} BrTexAnim;

/* a track texture in RAM */
typedef struct BrTexSlot {
    unsigned char *dst;         /* the texture's bytes, in the blob */
    unsigned char *palDst;      /* its palette's */
    BrTexAnim *anim;            /* animated: its frames */
    unsigned int pal;           /* not animated: its palette's index (the file's word) */
    unsigned short w, h;
    unsigned short ult, uls, lrt, lrs;
    unsigned int x18, x1c;
    unsigned int bits;          /* x20:4 fmt:4 x20b:3 animated:1 x20c:2 size:18, from the top */
} BrTexSlot;
#define BR_TEXSLOT_FMT(t)       (((t)->bits >> 24) & 0xF)       /* 1: 16-colour palette; 0xB: a night bank */
#define BR_TEXSLOT_ANIMATED(t)  (((t)->bits >> 20) & 1)
#define BR_TEXSLOT_SIZE(t)      ((t)->bits & 0x3FFFF)           /* texture bytes */

/* a collision triangle's record */
typedef struct BrTrackTri {
    unsigned short v[3];        /* its vertices */
    unsigned short surface;     /* its surface id */
} BrTrackTri;

/* a timing gate across the track */
typedef struct BrGate {
    float a[2];                 /* its two posts, x and y */
    float b[2];
    float award;                /* seconds it would grant (printed only) */
} BrGate;

/* one of the track's special objects */
typedef struct BrSpecial {
    union {
        unsigned int obj;       /* its track object (a spinner, the airplane, its trigger, a waterfall) */
        BrVec3 *path;           /* kinds 4 and 5: the airplane's path, arg.n points */
    };
    union {
        unsigned int n;         /* a count */
        float f;                /* an angle */
    } arg;
    unsigned char kind;         /* 0-2 spinner (z, x, y axis), 3 airplane, 4/5 its
                                 * left/right path, 6 its trigger, 7 waterfall */
} BrSpecial;

/* a point on a path segment */
typedef struct BrPathPt {
    BrVec3 left;                /* the track's left edge */
    BrVec3 pos;                 /* its centre */
    BrVec3 right;               /* its right edge */
    float dist;                 /* distance along the track (to its end) */
} BrPathPt;

/* a path segment: count spans, so count + 1 points */
typedef struct BrPathSeg {
    struct BrPathSeg *next;     /* the segment after it */
    struct BrPathSeg *alt;      /* taken when this one is closed */
    struct BrPathSeg *prev;     /* the one before it */
    struct BrPathSeg *altPrev;  /* (0 on most) */
    unsigned char x0, y0, x1, y1; /* the grid cells it covers */
    unsigned short count;       /* spans */
    unsigned short flags;       /* bit 0: closed; bit 15: visited this pass */
    BrPathPt head;              /* the previous segment's last point */
    BrPathPt pt[1];             /* count + 1 of them */
} BrPathSeg;

/* the loaded track */
typedef struct BrTrackHdr {
    unsigned int nTris;
    unsigned int nVerts;
    BrTrackTri *tris;           /* nTris */
    BrVec3 *verts;              /* nVerts */
    unsigned int nTex;
    BrTexSlot *tex;             /* nTex */
    unsigned short *gridEntries;  /* the cells' entries, read through queues */
    unsigned short *gridCells;  /* [64 * 64 + 1]: each cell's first entry; the last is the entry count */
    float x28, x2c, x30, x34;   /* the grid's extent in x, then y */
    float fogLo;                /* the altitude the fog starts at (also the sky's height) */
    float fogHi;                /* and where it is full */
    BrVec3 start;               /* the start line */
    float heading;              /* facing along the start line */
    Gfx *sky;                   /* the sky's commands (NULL for none) */
    unsigned int x54, x58;
    char **names;               /* the objects' names (nObjs of them), NULL when the build has none */
    BrTrackObj *objs;           /* nObjs */
    unsigned int nObjs;
    unsigned short *queue2;     /* the second queue table: x6c[4096] entries */
    unsigned short *x6c;        /* [64 * 64 + 1]: its cells' first entries */
    BrPathSeg *path;            /* the path's first segment */
    BrPathSeg *pathEnd;         /* its last */
    BrPathSeg **segs;           /* every segment, nSegs */
    unsigned int nSegs;
    unsigned char fogColour[3]; /* the track's fog colour */
    unsigned char x83;
    BrVec3 *cams;               /* the camera checkpoints, nCams */
    unsigned int nCams;
    unsigned short *triggers;   /* zero-terminated trigger id lists */
    unsigned short *triTrigger; /* each triangle's list in triggers */
    unsigned char *surf;        /* per triangle: surface bits */
    BrGate gate[10];
    unsigned int nGates;
    BrSpecial specials[16];
    unsigned int nSpecials;
} BrTrackHdr;

extern BrTrackHdr tgr_track;

/* a collision triangle's plane, in the cache D_80379F80 (four 32x32 cells' worth, 150 each;
 * BrCollGridCellAcquire builds them from the track's triangles) */
typedef struct BrCollPlane {
    BrVec3 n;                   /* its normal */
    float d;                    /* its constant: n . p + d = 0 on the plane */
    BrVec3 *v[3];               /* its corners, in tgr_track.verts */
    short tri;                  /* its triangle's index */
    unsigned char kind;         /* its surface (the low three bits of tgr_track.surf) */
    char pad1f;
} BrCollPlane;

/* where the cartridge's track file is unpacked (and the music modules are
 * staged before it): the size the game gives it */
#define BR_TRACK_BLOB 0x171400
extern unsigned char tgr_trackblob[BR_TRACK_BLOB];

#define D_80025C00          tgr_track           /* the decomp's name for it, for the files not yet converted */

/* Vectors and matrices of cartridge data left as loaded (a car model's),
 * as native floats.  Each helper takes either those or native ones. */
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
