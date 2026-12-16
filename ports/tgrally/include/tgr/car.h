/* car.h -- the car record, four of them (D_8031B760), and what hangs off it:
 * its rigid bodies, the force lists, the camera, the model.
 *
 * One definition for what each file of the decomp declared a part of: the
 * physics (a rigid body with four wheels), the collision response, the AI,
 * the sound and the drawing all read this record.  The fields keep the order
 * the game lays them out in; an address the game keeps is a pointer.  A
 * field named xNNN is known only by its place in the original's record.
 */
#ifndef TGR_CAR_H
#define TGR_CAR_H

#include "tgr/gbi.h"
#include "tgr/season.h"
#include "tgr/vec.h"
#include "tgr/coll.h"
#include "tgr/pad.h"
#include "tgr/entity.h"

struct BrCar;
struct BrPathSeg;

/* A rigid-body state (0x44 bytes): a body keeps three (current, and two
 * copies the integrator steps between). */
typedef struct BrRbState {
    BrVec3 pos;                 /* 0x00 */
    BrVec3 vel;                 /* 0x0C */
    float q[4];                 /* 0x18  orientation */
    BrVec3 angVel;              /* 0x28 */
    float qdot[4];              /* 0x34  orientation rate */
} BrRbState;

/* A force applied to a body (0x20 bytes on the N64), kept on a list.  The
 * spring and tyre passes use a node's force as three load slots. */
typedef struct BrRbForce {
    struct BrRbForce *next;
    int frame;                  /* 0x04  0: world axes, 1: body axes */
    float f[3];                 /* 0x08 */
    float at[3];                /* 0x14  where, in body axes */
} BrRbForce;

/* A rigid body (0x208 bytes on the N64): the car is one, with its four
 * wheels attached (wheel[]); each wheel is another, whose position in the
 * body's frame is st.pos.  The tail after the depth is the car body's own:
 * its collision box, the last hard hit, the one-shot sounds. */
typedef struct BrBody {
    int x0;                     /* 0x00 */
    struct BrBody *wheel[4];    /* 0x04  the car body's wheels */
    int x14;                    /* 0x14 */
    BrRbForce *forces;          /* 0x18  its force list */
    int shape;                  /* 0x1C  0, 1: a box; 2: fixed (does not rotate; a wheel) */
    float w, h, d;              /* 0x20  box size */
    float mass;                 /* 0x2C */
    float I[3][3];              /* 0x30  inertia tensor */
    float Iinv[3][3];           /* 0x54  its inverse (diagonal) */
    BrRbState st;               /* 0x78  the state (a wheel's pos: where it hangs off the body, z the depth
                                 *       held to [-0.4, 0]) */
    float m[4][4];              /* 0xBC  its orientation as a matrix (a wheel's row 3: where it is) */
    float force[3];             /* 0xFC  accumulated this step */
    float torque[3];            /* 0x108 */
    BrRbState stA;              /* 0x114  saved state */
    BrRbState stB;              /* 0x158  the state being stepped */
    BrCollPlane *hit;             /* 0x19C  on a wheel: the ground plane under it */
    unsigned char surface;      /* 0x1A0  on a wheel: what it is on */
    float plane[4];             /* 0x1A4  that plane's normal and constant */
    int ground;                 /* 0x1B4  on a wheel: frames on the ground (to 100); 0 when off it */
    float spring;               /* 0x1B8  spring load per unit of compression squared */
    float damper;               /* 0x1BC  load per unit of upward speed */
    float steer;                /* 0x1C0  on a wheel: steering angle, radians */
    float spin;                 /* 0x1C4  on a wheel: spin rate */
    float inertia;              /* 0x1C8  on a wheel */
    float drive;                /* 0x1CC  on a wheel: drive torque */
    float brake;                /* 0x1D0  on a wheel: brake torque */
    float angle;                /* 0x1D4  on a wheel: display angle, degrees; on the car: the visual roll */
    float depth;                /* 0x1D8  on a wheel: minus the ground probe's answer */
    float box[4];               /* 0x1DC  the car's collision box: length, width, height, z offset */
    BrVec3 hitN;                /* 0x1EC  the last hard contact's plane normal (where the HUD arrow points) */
    int stuck;                  /* 0x1F8  frames left before it counts as stuck; negative: off the track */
    unsigned char hitSize;      /* 0x1FC  how hard it hit (0 when under 10); a HUD arrow is pending while set */
    unsigned char tyres;        /* 0x1FD  the tyre compound, 1-3 */
    unsigned char sndHitA;      /* 0x1FE  pending one-shot sounds: loudness, 0 none */
    unsigned char hitPeak;      /* 0x1FF  the hardest hit since it was cleared, 128-255 (the second sound) */
    unsigned char idle;         /* 0x200  frames with no contact (to 40) */
    unsigned char hitAge;       /* 0x201  frames since the last car-to-car hit */
    unsigned char x202;         /* 0x202 */
    unsigned char landed;       /* 0x203  0x80: a wheel has just landed (the third sound) */
    unsigned char slide;        /* 0x204  0x80 while sliding */
} BrBody;

/* A car's camera: its matrix and field of view (0x44 bytes). */
typedef struct BrCarCam {
    float mtx[4][4];
    float fov;                  /* 0x40  radians */
} BrCarCam;

/* A car kind's handling numbers (0x4C bytes each), a table at 0x8028B330
 * (cartridge data, lifted as it stands). */
typedef struct BrCarKindParams {
    float x00[7];               /* gear ratios, copied whole to the car at 0xDF8 */
    float x1c[5];               /* to 0xE14.. */
    int x30[2];                 /* to 0xE28.. */
    float x38[4];               /* to the body's box */
    int x48;                    /* to 0xE34 */
} BrCarKindParams;
extern BrCarKindParams D_8028B330[];

/* A skid-mark vertex (a Vtx, 16 bytes) and point (0x18 bytes): a point's
 * half-width is drawn while non-zero. */
typedef struct BrSkidPt {
    short pos[3];
    short half[3];              /* 0x06 */
    char pad0c[0x18 - 0x0C];
} BrSkidPt;

/* A car's model: the native structure the builder converted from its file
 * (tgr --convert, BrCarModelConvert in boot.c) and the pack holds: its parts,
 * its display lists as native commands, and the file's own bytes for the
 * textures, palettes and masks the drawer and the paint shop read.  The game
 * installs it into a slot (BrCarModelInstall) without converting anything. */
typedef struct BrCarModelPart {     /* a texture's load record (0x24 bytes in the file) */
    TgrImage *img;              /* 0x00, 0x04  the texture, converted (BrCarPartImage): its pixels and, for a
                                 *       4-bit one, its 16-colour palette (img->pal); the paint shop edits them */
    unsigned short w;           /* 0x0C */
    unsigned short h;           /* 0x0E */
    short ult;                  /* 0x10 */
    short uls;                  /* 0x12 */
    short lrt;                  /* 0x14 */
    short lrs;                  /* 0x16 */
    unsigned int bits;          /* 0x20  mirrorS:1 mirrorT:1 clampS:1 clampT:1 type:4 rest:24, from the top;
                                 *       type 1: a palette texture, 4: 8-bit intensity, else 16-bit RGBA */
} BrCarModelPart;
#define BR_PART_TYPE(p)         (((p)->bits >> 24) & 0xF)
/* a part's own palette (a 4-bit texture's), NULL for none */
#define BR_PART_PAL(p)          ((p)->img && (p)->img->indexed ? (TgrPalette *)(p)->img->pal : (TgrPalette *)0)
/* convert mode: the part's image, from its texels and palette in the model's file (the palette
 * only for a 4-bit texture); extra: 1 for the model's decal 0 and decal 1, whose texels hold
 * a row more than the part's height (the Controller Pak's decal is w * (h + 1) / 2 bytes) */
TgrImage *BrCarPartImage(const BrCarModelPart *p, const void *texels, const void *pal, int extra);

#define BR_CARPART_MAX 256
typedef struct BrCarModel {
    int polys;                  /* the polygons it draws (the frame's count takes it) */
    int nParts;
    BrCarModelPart *parts;      /* its texture records */
    Gfx *dl[3][10];             /* display lists by level of detail (their commands) */
    float cam[3];               /* 0xB0  the chase camera's offsets along the car's x, x again and z axes */
    Gfx *dl2[3][3];             /* wheel display lists (0 when the model has none) */
    float mount[4][3];          /* wheel mounts in the body's frame: [1] the rear wheels' x, y; [2] the front's */
    union {
        unsigned char decalPart[12];    /* six paint slots, two parts each */
        struct {
            unsigned char decal[10];    /* the part that holds each of the ten decals */
            unsigned char paint[2];     /* the two parts that share the body paint's palette */
        };
    };
    const void *x90, *x94;
    unsigned char *mask[12];  /* each decal slot's mask: the pixels it keeps (NULL for all) */
} BrCarModel;

/* a car slot's model: the header of the car's model in the pack (which holds
 * everything it points to; BrCarModelInstall) */
#define BR_CARMODEL_FILE 0xdf88         /* the largest model file */
typedef struct BrCarModelSlot {
    BrCarModel hdr;
} BrCarModelSlot;
extern BrCarModelSlot BrCarModels[4];

void BrTexLoad(int n, const BrCarModelPart *tbl);   /* bind one of a model's textures */
int BrDecalPakTransfer(BrCarModel *m, unsigned char port, char op, char fromMenu, unsigned char *done);

typedef struct BrCar {
    float mtx0[4][4];           /* 0x000  body matrix */
    float wheelMtx[4][4][4];    /* 0x040  one per wheel: the body's rotation, the wheel's position */
    int slot;                   /* 0x140  index in the car array */
    short sndHits;              /* 0x144  impact sounds in a row (to 16) */
    BrBody body;                /* 0x148  the car's rigid body */
    BrBody wheelBody[4];        /* 0x350  the wheels' bodies (body.wheel[] points at them: 0, 2, 1, 3) */
    BrRbForce force[16];        /* 0xB70  the force nodes the body and wheels link */
    char padd70[0xDF0 - 0xD70];
    float xdf0;                 /* 0xDF0 */
    float xdf4;                 /* 0xDF4  scales the exhaust smoke (0.001 per unit) */
    float xdf8[7];              /* 0xDF8  gear ratios, from the kind table */
    float xe14;                 /* 0xE14  from the kind table: the torque curve's rpm^3 term */
    float xe18;                 /* 0xE18  rpm^2 term */
    float xe1c;                 /* 0xE1C  rpm term */
    float xe20;                 /* 0xE20  constant term */
    float xe24;                 /* 0xE24  the wheel-to-engine rpm scale */
    int xe28[2];                /* 0xE28  from the kind table */
    int xe30;                   /* 0xE30 */
    int xe34;                   /* 0xE34  from the kind table */
    float xe38;                 /* 0xE38 */
    float xe3c;                 /* 0xE3C */
    int xe40;                   /* 0xE40 */
    float gripR;                /* 0xE44  the rear axle's grip load (wheels 2 and 3) */
    unsigned char slipR;        /* 0xE48  and whether it slid */
    float gripF;                /* 0xE4C  the front axle's (wheels 0 and 1) */
    unsigned char slipF;        /* 0xE50 */
    signed char steerDir;       /* 0xE51  which way the wheel last slewed (-1, 0, 1) */
    int first;                  /* 0xE54  1 until the first physics step has run */
    int xe58;                   /* 0xE58 */
    BrSeason *season;           /* 0xE5C  the player's season, 0 for others */
    int xe60;                   /* 0xE60  from the season (or the ghost's header) */
    int xe64;                   /* 0xE64 */
    int xe68;                   /* 0xE68 */
    int xe6c;                   /* 0xE6C */
    int xe70[4];                /* 0xE70 */
    BrRaceEnt *ents[20];        /* 0xE80  the entities by distance from the car, nearest first */
    BrRaceEnt *link;            /* 0xED0  the entity it is simulating, NULL when it has none */
    int xed4;                   /* 0xED4  a countdown, one per frame */
    void (*xed8)(struct BrCar *);   /* 0xED8  the car's control function (camera step, AI) */
    BrVec3 aim;                 /* 0xEDC  the AI's smoothed aim point */
    BrVec3 linePos;             /* 0xEE8  the nearest point on the racing line */
    BrVec3 lineDir;             /* 0xEF4  the line's direction there */
    BrVec3 lineSide;            /* 0xF00  across the line */
    BrVec3 lineUp;              /* 0xF0C */
    float lineOffAbs;           /* 0xF18  |lineOff| */
    BrVec3 lineRel;             /* 0xF1C  the car relative to linePos */
    float lineOff;              /* 0xF28  the car's signed distance across the line */
    BrVec3 posStart;            /* 0xF2C  where the race started */
    int xf38;                   /* 0xF38 */
    int xf3c;                   /* 0xF3C */
    int xf40;                   /* 0xF40 */
    float xf44;                 /* 0xF44 */
    int xf48;                   /* 0xF48  camera mode */
    int xf4c;                   /* 0xF4C  the camera keeps the car's up axis */
    BrVec3 posPrev;             /* 0xF50  last frame's position */
    struct BrPathSeg *xf5c;     /* 0xF5C  the path segment the car is on */
    int xf60;                   /* 0xF60  and the point in it */
    float xf64;                 /* 0xF64  the heading's atan2 arguments at the restart point */
    float xf68;                 /* 0xF68 */
    float xf6c;                 /* 0xF6C */
    int xf70;                   /* 0xF70 */
    int xf74;                   /* 0xF74  -1 for a player's car */
    int laps;                   /* 0xF78  laps completed */
    int xf7c;                   /* 0xF7C  -1 for a player's car */
    float raceTime;             /* 0xF80  race clock, seconds */
    float lapTimes[5];          /* 0xF84  each lap's time */
    float xf98;                 /* 0xF98 */
    int xf9c;                   /* 0xF9C */
    float lapTime;              /* 0xFA0  current lap clock */
    float xfa4;                 /* 0xFA4  a countdown (mode 1 only) */
    float xfa8;                 /* 0xFA8  grid row distance back, the ranking key */
    int xfac;                   /* 0xFAC */
    char *msgA;                 /* 0xFB0  first message and its timer */
    float msgATime;             /* 0xFB4 */
    char *msgB;                 /* 0xFB8  second message and its timer */
    float msgBTime;             /* 0xFBC */
    char xfc0[0x14];            /* 0xFC0  text for msgB (a formatted time) */
    int xfd4;                   /* 0xFD4 */
    BrVec3 velfd8;              /* 0xFD8  another velocity copy */
    float xfe4[11];             /* 0xFE4 */
    float x1010;                /* 0x1010  zeroed when the particle pool is reset */
    BrVec3 smokeAt;             /* 0x1014  where the last smoke particle started */
    float sprayTime[4];         /* 0x1020  per wheel: the spray emit timer */
    BrVec3 sprayAt[4];          /* 0x1030  per wheel: where its last spray particle started */
    float skidLife[4];          /* 0x1060  per wheel: frames the mark lasts off the ground */
    int skidSurf[4];            /* 0x1070  the surface it was last on */
    float skidClock[4];         /* 0x1080  lays a mark point past 0.75 */
    int skidEmit[4];            /* 0x1090  a point was laid this frame */
    BrVec3 skidAt[4];           /* 0x10A0  where the last point went */
    Vtx skidVtx[4][36];         /* 0x10D0  each wheel's trail, newest first */
    BrSkidPt skidPt[4][9];      /* 0x19D0 */
    short skidKind[4][9];       /* 0x1D30  each point's surface */
    BrVec3 pos1d78;             /* 0x1D78  another position copy */
    char pad1d84[0x1D88 - 0x1D84];
    Mtx mtx;                    /* 0x1D88  the car's drawing matrix */
    char pad1dc8[0x1DCC - 0x1DC8];
    float heading;              /* 0x1DCC  of the camera, radians */
    char pad1dd0[0x1DD4 - 0x1DD0];
    float x1dd4;                /* 0x1DD4  rotation rates while free-flying */
    float x1dd8;                /* 0x1DD8 */
    float x1ddc;                /* 0x1DDC  speed while free-flying */
    float x1de0;                /* 0x1DE0 */
    float fog;                  /* 0x1DE4  fog amount at the car */
    BrCarCam *cam;              /* 0x1DE8  the camera in use */
    BrCarCam *cam2;             /* 0x1DEC  the camera it switches back to */
    BrCarCam cams[5];           /* 0x1DF0  (the fifth is not used) */
    BrCarCam cam4;              /* 0x1F44 */
    float camSpeed;             /* 0x1F88  the chase camera's smoothed speed */
    float camSpin;              /* 0x1F8C  and spin */
    float x1f90;                /* 0x1F90 */
    BrVec3 camTarget;           /* 0x1F94  where the camera looks */
    BrVec3 camPosA;             /* 0x1FA0  copies of the chase camera's start position */
    float x1fac;                /* 0x1FAC */
    char pad1fb0[0x1FB4 - 0x1FB0];
    BrVec3 camPosB;             /* 0x1FB4 */
    unsigned short x1fc0[32];   /* 0x1FC0  trigger ids the car has passed */
    int x2000;                  /* 0x2000  entries in x1fc0 */
    unsigned short x2004[32];   /* 0x2004  object ids near the car */
    int x2044;                  /* 0x2044 */
    float x2048;                /* 0x2048  lifts the spray particles (half of it) */
    int x204c;                  /* 0x204C */
    short rect[4];              /* 0x2050  the view's rectangle: x0, y1, x1, y0 */
    int x2058;                  /* 0x2058  the kind it was given (copied to kind) */
    int kind;                   /* 0x205C */
    unsigned char colour[4];    /* 0x2060  body colour r, g, b and a fourth byte */
    float x2064;                /* 0x2064 */
    int x2068;                  /* 0x2068 */
    int wrongWay;               /* 0x206C  frames spent facing backwards */
    unsigned char cellX;        /* 0x2070  the 32-unit track grid cell it is in (0..63) */
    unsigned char cellY;        /* 0x2071 */
    BrPadRec *pad;       /* 0x2074  the slot's pad record */
    BrCarModel *model;          /* 0x2078  the slot's model */
    short dent[8];              /* 0x207C  how far each side of the body has been pushed in */
    short dentWobble;           /* 0x208C  cycles -4..3, offsets the dent's vertex sample */
} BrCar;

extern BrCar D_8031B760[4];

/* a car's control function (BrCar.xed8) */
void BrCarCamStep(BrCar *car);
void BrCtlAi(BrCar *car);

/* A car's model file (0x60 bytes each), a table at 0x8028AE0C: cartridge
 * data, lifted as it stands (its name an address in the N64's layout). */
typedef struct BrCarModelRec {
    const char *name;           /* 0x00  the car's name */
    int x04[4];                 /* 0x04 */
    int rom;                    /* 0x14  ROM address of the model file */
    int present;                /* 0x18  non-zero when the car is in this build */
    unsigned int size;          /* 0x1C  bytes, set when it is loaded */
    int dialRom;                /* 0x20  ROM address of the dashboard art: the dial
                                   face, then its 0x200-byte palettes (one per
                                   weather) from +0x400... */
    int x24;                    /* 0x24  a ROM address */
    unsigned char dialW;        /* 0x28  the rev counter's size */
    unsigned char dialH;        /* 0x29 */
    signed char lampX;          /* 0x2A  the rev lamps' offset in the dial */
    signed char lampY;          /* 0x2B */
    unsigned char lampW;        /* 0x2C  and size (frames follow the dial face) */
    unsigned char lampH;        /* 0x2D */
    unsigned char dialMode;     /* 0x2E  0 a needle; 1, 2 a palette rev bar */
    unsigned char needleX;      /* 0x2F  the needle's centre in the dial; for a */
    unsigned char needleY;      /* 0x30  bar, needleX is its length in colours */
    char pad31[3];
    float needleMax;            /* 0x34  needle angle at full revs */
    float needleRest;           /* 0x38  needle angle at rest */
    int drive;                  /* 0x3C  the drive name's index (car select) */
    int x40;                    /* 0x40  the class name's index */
    float maxSpeed;             /* 0x44  shown on a 0..500 bar */
    float accel;                /* 0x48  shown on a 0..10 bar */
    int x4c[2];                 /* 0x4C */
    int gears;                  /* 0x54 */
    float len;                  /* 0x58  body length, 1/256 units */
    float wid;                  /* 0x5C  body half-width */
} BrCarModelRec;

extern BrCarModelRec D_8028AE0C[];

#endif
