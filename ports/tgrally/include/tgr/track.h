/* track.h -- the loaded track: native structures, built once by the builder
 * (tgr --convert: tgr_conv_tracks, startup/boot.c) into the pack, and
 * installed from it when the track is loaded (BrTrackLoad).
 *
 * The cartridge's track file is unpacked and read, in the cartridge's byte
 * order and with addresses built for its load address, into the structures
 * below: host-order numbers, real pointers, tables of the right element
 * type.  Nothing here is read through the big-endian accessors in play.  What
 * stays of the file, in the pack, are the textures' bytes (the slots point at
 * them), the strings and the animated textures' frames; the models become
 * native commands and vertices (gx_mesh_*).  tgr_trackblob is the buffer the
 * music modules are staged in before a track is loaded.
 *
 * One definition for what the decomp's files each declared a part of
 * (BrTrackHdr, BrTrackFog, BrTrackGeom, BrTrackGates, BrTrackPaths,
 * BrRaceTrack, BrLoadHdr were views of this header).
 */
#ifndef TGR_TRACK_H
#define TGR_TRACK_H
#include "tgr/vec.h"
#include "tgr/gbi.h"
#include "tgr_image.h"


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

/* one frame of an animated track texture: native pixels and colours, converted by the builder */
typedef struct BrTexKey {
    const void *tex;            /* the image's pixels (tgr_image_frame; NULL for none) */
    const uint32_t *pal;        /* the palette's entries (NULL for none) */
    unsigned int time;          /* when the next frame starts */
} BrTexKey;
typedef struct BrTexAnim {
    unsigned short x0;
    unsigned short n;           /* frames + 1 */
    unsigned int x4;
    unsigned int t0;            /* -1: a day/night pair */
    int cur;                    /* the frame the image holds (-1: as converted) */
    BrTexKey key[1];            /* n of them */
} BrTexAnim;

/* a track texture: the image and palette the track's lists bind (the builder found them by
 * where the texture lay in the file) */
typedef struct BrTexSlot {
    TgrImage *img;              /* the texture's image (NULL: no list binds it, or none) */
    TgrPalette *pal;            /* its palette's */
    BrTexAnim *anim;            /* animated: its frames */
    const uint32_t *palSrc;     /* not animated: its palette's entries when it is night (or day again) */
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

/* where the music modules are staged before a track is loaded: the size the
 * game gives the track's buffer */
#define BR_TRACK_BLOB 0x171400
extern unsigned char tgr_trackblob[BR_TRACK_BLOB];

#define D_80025C00          tgr_track           /* the decomp's name for it, for the files not yet converted */

/* Vectors and matrices as the vector routines take them: a BrVec3 is three
 * floats, read and written in place. */
static inline void br_vec3_from(float *out, const BrVec3 *v)
{
    out[0] = v->x;
    out[1] = v->y;
    out[2] = v->z;
}
#define BRV(p) (p)
#define BRF(p) (p)
#define BRM(m) (m)
static inline void br_vec3_to(BrVec3 *v, const float *in)
{
    v->x = in[0];
    v->y = in[1];
    v->z = in[2];
}
static inline void br_mat4_to(float (*m)[4], float (*in)[4])
{
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            m[i][j] = in[i][j];
}
static inline void br_mat4_from(float (*out)[4], const float (*m)[4])
{
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            out[i][j] = m[i][j];
}
#endif
