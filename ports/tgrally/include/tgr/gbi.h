/* gbi.h -- how the game draws: a list of native drawing commands it builds
 * each frame, run by the platform's drawer (platform/gfx/rcp.c).
 *
 * A command (Gfx) is a typed record in the host's byte order holding native
 * pointers: an operation and its operands, nothing packed into words.  The
 * macros keep libultra's names and arguments, so the game's drawing code
 * reads as it always did; what they build is a native record.
 *
 * Display lists that are the game's data (the cartridge's models and the
 * lists in its initialised data) are F3DEX words in the file, named GfxData;
 * the addresses in them are the file's, not native pointers.
 * When the game loads a model it hands its lists and vertices to gx_mesh_*,
 * which read them once into native commands and native vertices (the texture
 * loads in one becoming texture bindings); the game finds a list's commands by
 * the list's address (gx_data_list).
 *
 * A texture is bound to a slot by name (gxBindTexture): the image, its format,
 * size, rows, palette, wrap and window.  The game never loads one. */
#ifndef TGR_GBI_H
#define TGR_GBI_H
#include <stdint.h>

/* ---- the commands ---------------------------------------------------------- */
enum {
    GX_NOP,             /* nothing (a sync: the drawer has no pipeline to wait on) */
    GX_MTX,             /* x: G_MTX_* flags; p: Mtx */
    GX_VIEWPORT,        /* p: Vp */
    GX_LOOKAT,          /* x: 0 x, 1 y; p: 16 bytes, the direction at +8 */
    GX_LIGHT,           /* x: light 1..8; p: Light (colour, then direction at +8) */
    GX_FORCEMTX,        /* p: Mtx, the combined (model, view, projection) matrix given outright */
    GX_VTX,             /* x: count; y: first slot; p: Vtx[count] */
    GX_TRI1,            /* x, y, z: vertex slots */
    GX_TRI2,            /* x, y, z, then a: (u << 16 | v << 8 | w), two triangles */
    GX_CALL,            /* p: a native list (Gfx) */
    GX_CALL_DATA,       /* a or p: a data list (GfxData) */
    GX_JUMP_DATA,       /* a or p: a data list, not returned from */
    GX_END,
    GX_GEOM_SET,        /* a: bits */
    GX_GEOM_CLEAR,      /* a: bits */
    GX_OTHERMODE_H,     /* x: shift; y: length; a: the field's value (in place) */
    GX_OTHERMODE_L,
    GX_SETOTHERMODE,    /* a: the high word (24 bits); b: the low */
    GX_TEXTURE,         /* x: on; y: tile; z: level; a: s scale << 16 | t scale */
    GX_NUMLIGHTS,       /* x: lights */
    GX_FOGFACTOR,       /* a: multiplier (16 bits) << 16 | offset (16 bits) */
    GX_LIGHTCOL,        /* x: light 1..8; y: 0 or 4 (which copy); a: colour */
    GX_POPMTX,
    GX_TEXRECT,         /* x: tile; a: x0 | y0 << 16; b: x1 | y1 << 16 (10.2); then two GX_HALF */
    GX_HALF1,           /* a: a rectangle's s << 16 | t (texrect) */
    GX_HALF2,           /* a: its dsdx << 16 | dtdy */
    GX_SCISSOR,         /* x: mode; a: x0 | y0 << 16; b: x1 | y1 << 16 (10.2) */
    GX_FILLRECT,        /* a: x0 | y0 << 16; b: x1 | y1 << 16 (10.2, the lower right inclusive) */
    GX_FILLCOLOR,       /* a: colour (two RGBA5551 pixels) */
    GX_FOGCOLOR,        /* a: RGBA */
    GX_BLENDCOLOR,      /* a: RGBA */
    GX_PRIMCOLOR,       /* x: min level; y: LOD fraction; a: RGBA */
    GX_ENVCOLOR,        /* a: RGBA */
    GX_COMBINE,         /* a: the mux's high 24 bits; b: its low word */
    GX_PRIMDEPTH,       /* a: z << 16 | dz */
    GX_CIMG,            /* x: format; y: texel size; a: width; p: the image (the depth image: a depth clear) */
    GX_ZIMG,            /* p: the image */
    GX_BIND,            /* a texture bound to a slot, first record (gxBindTexture): x: slot 0..7; y: format;
                           z: texel size (0 4-bit .. 3 32-bit); a: the image's bytes a row; b: bit 0 the
                           odd rows' 4-byte halves are exchanged (how the cartridge's block-loaded
                           textures are stored), bit 1 the image of another slot (p NULL), bits 8-10
                           that slot; p: the image's first texel (NULL, without bit 1: the slot's image stays) */
    GX_BIND_WRAP,       /* its second: x: slot; y: s wrap; z: t wrap (GX_TX_*); a: s mask | t mask << 8 |
                           s shift << 16 | t shift << 24 (a mask is log2 of the period, 0 none; a shift
                           is the G_TEXTURE-style 4-bit scale); b: a 4-bit image's palette number (when
                           the palette is the banks'); p: the image's own palette, RGBA16 entries (NULL: the banks') */
    GX_WINDOW,          /* its third (or alone, to move the window): x: slot; a: s0 | t0 << 16 (the window's
                           origin, signed quarter texels); b: width | height << 16 (texels) */
    GX_PALETTE,         /* x: the first entry; y: entries - 1; p: RGBA16 entries (big-endian): palette
                           banks for the textures that name none of their own (a 4-bit image's palette
                           number picks a bank of 16 entries, an 8-bit image's index an entry) */
    GX_JUMP,            /* p: a native list, not returned from (a GX_JUMP_DATA the builder resolved) */
    GX_NOPS
};

typedef struct Gfx {
    uint8_t  op;        /* GX_* */
    uint8_t  x, y, z;
    uint32_t a, b;
    const void *p;      /* a native pointer, when the operand is one */
} Gfx;

/* a display list as data: the cartridge's F3DEX words (big-endian) */
typedef struct {
    be32_t w0;
    be32_t w1;
} Gwords;
typedef union {
    Gwords words;
    long long force_structure_alignment;
} GfxData;

/* a matrix: 16 floats, row-major, as the game computes them */
typedef struct { float m[4][4]; } Mtx;
extern const Mtx tgr_identity_mtx;

/* a vertex: position in model units; texture coordinates in texels, 32 to
 * one; the colour, or the normal when the geometry is lit, and the alpha */
typedef struct Vtx {
    int16_t  ob[3];
    uint16_t flag;
    int16_t  tc[2];
    uint8_t  cn[4];
} Vtx;

/* loading a model (platform/gfx/rcp.c): begin (what [lo, hi) held before is gone, an
 * empty range for none), name its lists and the vertices its animations
 * move, end; its lists and the lists they call are then read, once.  A live
 * list is one whose vertex arrays the game fills itself, native. */
void gx_mesh_begin(const void *lo, const void *hi);
void gx_mesh_list(const GfxData *d);
void gx_mesh_live(const GfxData *d);
void gx_mesh_vertices(const void *v, int n);
void gx_mesh_end(void);
Gfx *gx_data_list(const GfxData *d);     /* a loaded list's commands */
int gx_data_list_len(const GfxData *d);  /* how many, 0 if it was not loaded */
void gx_data_list_set(const GfxData *d, Gfx *cmd, int n);   /* a list read by the builder, kept in the pack */
void gx_cmd_read(Gfx *g, unsigned int w0, unsigned int w1);   /* a command the cartridge's data holds, as the native one */
Vtx *gx_vtx_native(const void *v);       /* the native vertex a loaded model's file vertex became */
/* The addresses a loaded model's file holds (in its lists: vertices, images,
 * called lists) name memory by where the file was built to be loaded: a
 * model loaded to `mem' for `size' bytes at `addr'.  Given before the lists
 * are read (gx_mesh_end); a second call with the same addr replaces. */
void gx_mesh_base(uint32_t addr, const void *mem, uint32_t size);

typedef struct {                /* the viewport: scale and translation, in quarter pixels */
    int16_t vscale[4];
    int16_t vtrans[4];
} Vp_t;

typedef union {
    Vp_t vp;
    long long force_structure_alignment;
} Vp;

/* a command's pointer operand: a pointer */
#define GX_PTR(x) ((const void *)(x))


#define GX_CMD(pkt, o, xx, yy, zz, aa, bb, pp)                          \
{                                                                       \
    Gfx *gx_cmd_ = (Gfx *)(pkt);                                        \
    gx_cmd_->op = (o);                                                  \
    gx_cmd_->x = (uint8_t)(xx);                                         \
    gx_cmd_->y = (uint8_t)(yy);                                         \
    gx_cmd_->z = (uint8_t)(zz);                                         \
    gx_cmd_->a = (uint32_t)(aa);                                        \
    gx_cmd_->b = (uint32_t)(bb);                                        \
    gx_cmd_->p = (pp);                                                  \
}

/* ---- libultra's constants the game uses ------------------------------------- */
#define G_MTX               0x01
#define G_MOVEMEM           0x03
#define G_SETOTHERMODE_L    0xb9
#define G_SETOTHERMODE_H    0xba
#define G_RDPPIPESYNC       0xe7
#define G_FILLRECT          0xf6
#define G_SETPRIMCOLOR      0xfa
#define G_SETPRIMDEPTH      0xee
#define G_SETFILLCOLOR      0xf7
#define G_SETCIMG           0xff
#define G_TEXTURE           0xbb
#define G_RDPLOADSYNC       0xe6
#define G_RDPTILESYNC       0xe8
#ifndef MIN
#define MIN(a, b)           ((a) < (b) ? (a) : (b))
#endif
#define G_TEXRECT           0xe4
#define G_RDPHALF_1         0xb4
#define G_RDPHALF_2         0xb3
#define G_IM_FMT_RGBA       0
#define G_IM_FMT_CI         2
#define G_IM_FMT_I          4
#define G_IM_SIZ_4b         0
#define G_IM_SIZ_16b        2
#define G_MAXFBZ            0x3fff
#define GPACK_ZDZ(z, dz)    ((z) << 2 | (dz))
#define G_SETCOMBINE        0xfc
#define G_SETSCISSOR        0xed
#define G_SC_NON_INTERLACE  0
#define G_DL                0x06
#define G_MOVEWORD          0xbc

#define G_MTX_NOPUSH        0x00
#define G_MTX_PUSH          0x04
#define G_MTX_MUL           0x00
#define G_MTX_LOAD          0x02
#define G_MTX_MODELVIEW     0x00
#define G_MTX_PROJECTION    0x01

#define G_DL_PUSH           0x00
#define G_DL_NOPUSH         0x01

#define G_MW_PERSPNORM      0x0e
#define G_MV_VIEWPORT       0x80

#define G_MDSFT_RENDERMODE  3
#define G_MDSFT_RGBDITHER   6
#define G_MDSFT_CYCLETYPE   20

#define G_CYC_1CYCLE        (0 << G_MDSFT_CYCLETYPE)
#define G_CYC_FILL          (3 << G_MDSFT_CYCLETYPE)
#define G_CD_DISABLE        (3 << G_MDSFT_RGBDITHER)

/* render modes used so far, as libultra composes them */
#define G_RM_CLD_SURF       0x00404340
#define G_RM_CLD_SURF2      0x00104340
#define G_RM_OPA_SURF       0x0c084000
#define G_RM_OPA_SURF2      0x03024000

#define GPACK_RGBA5551(r, g, b, a) ((((r) << 8) & 0xf800) | (((g) << 3) & 0x7c0) | \
                                    (((b) >> 2) & 0x3e) | ((a) & 0x1))

#define _SHIFTL(v, s, w) \
    ((unsigned int)(((unsigned int)(v) & ((0x01 << (w)) - 1)) << (s)))

#define G_SETGEOMETRYMODE   0xb7
#define G_CLEARGEOMETRYMODE 0xb6
#define G_POPMTX            0xbd
#define G_SETBLENDCOLOR     0xf9
#define G_MW_LIGHTCOL       0x0a
#define G_MV_LOOKATY        0x82
#define G_MV_LOOKATX        0x84
#define G_MDSFT_ALPHACOMPARE 0
#define G_MDSFT_ALPHADITHER 4
#define G_MDSFT_TEXTFILT    12
#define G_MDSFT_TEXTLUT     14
#define G_MDSFT_TEXTLOD     16
#define G_MDSFT_TEXTDETAIL  17
#define G_MW_NUMLIGHT       0x02
#define G_MV_L0             0x86
#define G_MW_FOG            0x08
#define G_SETFOGCOLOR       0xf8
#define G_MW_CLIP           0x04
#define G_SETENVCOLOR       0xfb
#define G_IM_FMT_IA         3
#define G_IM_SIZ_8b         1
#define G_MDSFT_TEXTPERSP   19
#define G_TP_NONE           (0 << G_MDSFT_TEXTPERSP)
#define G_TP_PERSP          (1 << G_MDSFT_TEXTPERSP)
#define G_CYC_2CYCLE        (1 << G_MDSFT_CYCLETYPE)
#define G_RM_PASS           0x0c080000
#define G_RM_XLU_SURF2      0x00104240
#ifndef MAX
#define MAX(a, b)           ((a) > (b) ? (a) : (b))
#endif

/* ---- the commands, by libultra's names -------------------------------------- */
#define gDPPipeSync(pkt)            GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL)
#define gDPFullSync(pkt)            GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL)

#define gSPMatrix(pkt, m, p)        GX_CMD(pkt, GX_MTX, p, 0, 0, 0, 0, (const Mtx *)(m))
#define gSPViewport(pkt, v)         GX_CMD(pkt, GX_VIEWPORT, 0, 0, 0, 0, 0, GX_PTR(v))
#define gSPDisplayList(pkt, dl)     GX_CMD(pkt, GX_CALL_DATA, 0, 0, 0, 0, 0, GX_PTR(dl))
#define gSPCallList(pkt, list)      GX_CMD(pkt, GX_CALL, 0, 0, 0, 0, 0, (const Gfx *)(list))
#define gSPEndDisplayList(pkt)      GX_CMD(pkt, GX_END, 0, 0, 0, 0, 0, NULL)
#define gSPPerspNormalize(pkt, s)   GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL)
#define gSPSetOtherMode(pkt, cmd, sft, len, data) \
    GX_CMD(pkt, (cmd) == G_SETOTHERMODE_H ? GX_OTHERMODE_H : GX_OTHERMODE_L, sft, len, 0, data, 0, NULL)
#define gDPSetCombine(pkt, muxs0, muxs1) \
    GX_CMD(pkt, GX_COMBINE, 0, 0, 0, (muxs0) & 0xFFFFFF, muxs1, NULL)
#define gDPSetPrimDepth(pkt, z, dz) \
    GX_CMD(pkt, GX_PRIMDEPTH, 0, 0, 0, _SHIFTL(z, 16, 16) | _SHIFTL(dz, 0, 16), 0, NULL)
#define gDPSetPrimColor(pkt, m, l, r, g, b, a)                          \
    GX_CMD(pkt, GX_PRIMCOLOR, m, l, 0, _SHIFTL(r, 24, 8) | _SHIFTL(g, 16, 8) | \
           _SHIFTL(b, 8, 8) | _SHIFTL(a, 0, 8), 0, NULL)
#define gDPFillRectangle(pkt, ulx, uly, lrx, lry) \
    GX_CMD(pkt, GX_FILLRECT, 0, 0, 0, _SHIFTL(ulx, 2, 10) | _SHIFTL(uly, 18, 10), \
           _SHIFTL(lrx, 2, 10) | _SHIFTL(lry, 18, 10), NULL)
#define gDPSetScissor(pkt, mode, ulx, uly, lrx, lry)                    \
    GX_CMD(pkt, GX_SCISSOR, mode, 0, 0,                                 \
           _SHIFTL((int)((float)(ulx) * 4.0f), 0, 12) | _SHIFTL((int)((float)(uly) * 4.0f), 16, 12), \
           _SHIFTL((int)((float)(lrx) * 4.0f), 0, 12) | _SHIFTL((int)((float)(lry) * 4.0f), 16, 12), NULL)
#define gDPSetFillColor(pkt, d)     GX_CMD(pkt, GX_FILLCOLOR, 0, 0, 0, d, 0, NULL)
#define gDPSetColorImage(pkt, f, s, w, i) \
    GX_CMD(pkt, GX_CIMG, f, s, 0, (((w) - 1) & 0xFFF) + 1, 0, (const void *)(i))
#define gDPSetDepthImage(pkt, i)    GX_CMD(pkt, GX_ZIMG, 0, 0, 0, 0, 0, (const void *)(i))
/* a texture bound to a slot: the image (its first texel, and the bytes a row), its format
 * and texel size, the palette of its own (NULL: the banks' by palette number), how
 * each axis wraps (GX_TX_*) and its mask and shift, and the window of texels it is
 * read through: origin (s0, t0) in quarter texels, size (w, h) in texels.  The three
 * records run in order. */
#define GX_TX_WRAP      0
#define GX_TX_MIRROR    1
#define GX_TX_CLAMP     2
#define gxBindTexture(pkt, slot, image, fmt, siz, pitch, swapped, palette, palno, cms, cmt, \
                      masks, maskt, shifts, shiftt, s0, t0, w, h)       \
{                                                                       \
    GX_CMD(pkt, GX_BIND, slot, fmt, siz, pitch, (swapped) ? 1 : 0, GX_PTR(image)); \
    GX_CMD(pkt, GX_BIND_WRAP, slot, cms, cmt,                           \
           _SHIFTL(masks, 0, 8) | _SHIFTL(maskt, 8, 8) | _SHIFTL(shifts, 16, 8) | _SHIFTL(shiftt, 24, 8), \
           palno, GX_PTR(palette));                                     \
    GX_CMD(pkt, GX_WINDOW, slot, 0, 0, _SHIFTL(s0, 0, 16) | _SHIFTL(t0, 16, 16),    \
           _SHIFTL(w, 0, 16) | _SHIFTL(h, 16, 16), NULL);               \
}
/* the window alone (a slot's texture read through another part of itself) */
#define gxTextureWindow(pkt, slot, s0, t0, w, h) \
    GX_CMD(pkt, GX_WINDOW, slot, 0, 0, _SHIFTL(s0, 0, 16) | _SHIFTL(t0, 16, 16), \
           _SHIFTL(w, 0, 16) | _SHIFTL(h, 16, 16), NULL)
/* `count' palette entries (RGBA16), from `first' */
#define gxPalette(pkt, first, count, entries) \
    GX_CMD(pkt, GX_PALETTE, first, (count) - 1, 0, 0, 0, GX_PTR(entries))
#define gSPTexture(pkt, s, t, level, tile, on)                          \
    GX_CMD(pkt, GX_TEXTURE, on, (tile) & 7, (level) & 7, _SHIFTL(s, 16, 16) | _SHIFTL(t, 0, 16), 0, NULL)
#define gDPSetCycleType(pkt, type)  \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_CYCLETYPE, 2, type)
#define gDPSetColorDither(pkt, mode) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_RGBDITHER, 2, mode)
#define gDPSetRenderMode(pkt, c0, c1) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_L, G_MDSFT_RENDERMODE, 29, (c0) | (c1))
#define gSPSetGeometryMode(pkt, word)   GX_CMD(pkt, GX_GEOM_SET, 0, 0, 0, word, 0, NULL)
#define gSPClearGeometryMode(pkt, word) GX_CMD(pkt, GX_GEOM_CLEAR, 0, 0, 0, word, 0, NULL)
#define gSPPopMatrix(pkt, n)            GX_CMD(pkt, GX_POPMTX, 0, 0, 0, n, 0, NULL)
#define gDPSetBlendColor(pkt, r, g, b, a) \
    GX_CMD(pkt, GX_BLENDCOLOR, 0, 0, 0, _SHIFTL(r, 24, 8) | _SHIFTL(g, 16, 8) | _SHIFTL(b, 8, 8) | _SHIFTL(a, 0, 8), 0, NULL)
/* a light's colour goes to both of its copies */
#define gSPLightColor(pkt, n, col)                                      \
{                                                                       \
    GX_CMD(pkt, GX_LIGHTCOL, n, 0, 0, col, 0, NULL);                    \
    GX_CMD(pkt, GX_LIGHTCOL, n, 4, 0, col, 0, NULL);                    \
}
/* the combined matrix given outright (the model, view and projection in one) */
#define gSPForceMatrix(pkt, m)  GX_CMD(pkt, GX_FORCEMTX, 0, 0, 0, 0, 0, (const Mtx *)(m))
#define gSPLookAtX(pkt, l)  GX_CMD(pkt, GX_LOOKAT, 0, 0, 0, 0, 0, GX_PTR(l))
#define gSPLookAtY(pkt, l)  GX_CMD(pkt, GX_LOOKAT, 1, 0, 0, 0, 0, GX_PTR(l))
#define gDPSetAlphaCompare(pkt, type) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_L, G_MDSFT_ALPHACOMPARE, 2, type)
#define gDPSetAlphaDither(pkt, mode) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_ALPHADITHER, 2, mode)
#define gDPSetTextureFilter(pkt, type) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_TEXTFILT, 2, type)
#define gDPSetTextureLUT(pkt, type) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_TEXTLUT, 2, type)
#define gDPSetTextureLOD(pkt, type) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_TEXTLOD, 1, type)
#define gDPSetTextureDetail(pkt, type) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_TEXTDETAIL, 2, type)
#define gDPSetTexturePersp(pkt, type) \
    gSPSetOtherMode(pkt, G_SETOTHERMODE_H, G_MDSFT_TEXTPERSP, 1, type)

#define NUMLIGHTS(n)        (n)
#define gSPNumLights(pkt, n) GX_CMD(pkt, GX_NUMLIGHTS, NUMLIGHTS(n), 0, 0, 0, 0, NULL)
#define gSPLight(pkt, l, n) GX_CMD(pkt, GX_LIGHT, n, 0, 0, 0, 0, GX_PTR(l))

#define gSPFogFactor(pkt, fm, fo) \
    GX_CMD(pkt, GX_FOGFACTOR, 0, 0, 0, _SHIFTL(fm, 16, 16) | _SHIFTL(fo, 0, 16), 0, NULL)
#define gSPFogPosition(pkt, min, max) \
    gSPFogFactor(pkt, (500 * 0x100) / ((max) - (min)), (500 - (min)) * 0x100 / ((max) - (min)))
#define gDPSetFogColor(pkt, r, g, b, a) \
    GX_CMD(pkt, GX_FOGCOLOR, 0, 0, 0, _SHIFTL(r, 24, 8) | _SHIFTL(g, 16, 8) | _SHIFTL(b, 8, 8) | _SHIFTL(a, 0, 8), 0, NULL)
#define gDPSetEnvColor(pkt, r, g, b, a) \
    GX_CMD(pkt, GX_ENVCOLOR, 0, 0, 0, _SHIFTL(r, 24, 8) | _SHIFTL(g, 16, 8) | _SHIFTL(b, 8, 8) | _SHIFTL(a, 0, 8), 0, NULL)

/* the clip ratio: the drawer clips at the screen's edges, whatever the ratio
   (four commands still, as the game counts its list) */
#define gSPClipRatio1(pkt)                                              \
{                                                                       \
    GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL);                           \
    GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL);                           \
    GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL);                           \
    GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL);                           \
}
#define gSPClipRatio(pkt, r) gSPClipRatio1(pkt)

/* a rectangle: the command, then its texture coordinates and their steps */
#define gSPTextureRectangle(pkt, xl, yl, xh, yh, tile, s, t, dsdx, dtdy) \
{                                                                       \
    GX_CMD(pkt, GX_TEXRECT, (tile) & 7, 0, 0, _SHIFTL(xl, 0, 12) | _SHIFTL(yl, 16, 12), \
           _SHIFTL(xh, 0, 12) | _SHIFTL(yh, 16, 12), NULL);             \
    GX_CMD(pkt, GX_HALF1, 0, 0, 0, _SHIFTL(s, 16, 16) | _SHIFTL(t, 0, 16), 0, NULL); \
    GX_CMD(pkt, GX_HALF2, 0, 0, 0, _SHIFTL(dsdx, 16, 16) | _SHIFTL(dtdy, 0, 16), 0, NULL); \
}
/* the rectangle clamped at the top-left edges, its texture coordinates
 * advanced by what the clamp cut off */
#define gSPScisTextureRectangle(pkt, xl, yl, xh, yh, tile, s, t, dsdx, dtdy) \
{                                                                       \
    GX_CMD(pkt, GX_TEXRECT, (tile) & 7, 0, 0,                           \
           _SHIFTL(MAX((s16)(xl), 0), 0, 12) | _SHIFTL(MAX((s16)(yl), 0), 16, 12), \
           _SHIFTL(MAX((s16)(xh), 0), 0, 12) | _SHIFTL(MAX((s16)(yh), 0), 16, 12), NULL); \
    GX_CMD(pkt, GX_HALF1, 0, 0, 0,                                      \
           (_SHIFTL(((s) - (((s16)(xl) < 0) ?                           \
                            (((s16)(dsdx) < 0) ?                        \
                             (MAX((((s16)(xl) * (s16)(dsdx)) >> 7), 0)) : \
                             (MIN((((s16)(xl) * (s16)(dsdx)) >> 7), 0))) : 0)), \
                    16, 16) |                                           \
            _SHIFTL(((t) - (((yl) < 0) ?                                \
                            (((s16)(dtdy) < 0) ?                        \
                             (MAX((((s16)(yl) * (s16)(dtdy)) >> 7), 0)) : \
                             (MIN((((s16)(yl) * (s16)(dtdy)) >> 7), 0))) : 0)), \
                    0, 16)), 0, NULL);                                  \
    GX_CMD(pkt, GX_HALF2, 0, 0, 0, _SHIFTL((dsdx), 16, 16) | _SHIFTL((dtdy), 0, 16), 0, NULL); \
}

/* the other commands the game builds */
#define gDPNoOp(pkt)                GX_CMD(pkt, GX_NOP, 0, 0, 0, 0, 0, NULL)
#define gSPVertex(pkt, v, n, v0)    GX_CMD(pkt, GX_VTX, n, v0, 0, 0, 0, GX_PTR(v))
#define gSPBranchList(pkt, dl)      GX_CMD(pkt, GX_JUMP_DATA, 0, 0, 0, 0, 0, GX_PTR(dl))
#define gSP1Triangle(pkt, v0, v1, v2, flag) \
    GX_CMD(pkt, GX_TRI1, v0, v1, v2, 0, 0, NULL)
#define gSP2Triangles(pkt, v00, v01, v02, f0, v10, v11, v12, f1)        \
    GX_CMD(pkt, GX_TRI2, v00, v01, v02, _SHIFTL(v10, 16, 8) | _SHIFTL(v11, 8, 8) | _SHIFTL(v12, 0, 8), 0, NULL)
/* the colours as one RGBA word */
#define gDPSetPrimColorRGBA(pkt, m, l, rgba) GX_CMD(pkt, GX_PRIMCOLOR, m, l, 0, rgba, 0, NULL)
#define gDPSetEnvColorRGBA(pkt, rgba)   GX_CMD(pkt, GX_ENVCOLOR, 0, 0, 0, rgba, 0, NULL)
#define gDPSetFogColorRGBA(pkt, rgba)   GX_CMD(pkt, GX_FOGCOLOR, 0, 0, 0, rgba, 0, NULL)
#define gDPSetBlendColorRGBA(pkt, rgba) GX_CMD(pkt, GX_BLENDCOLOR, 0, 0, 0, rgba, 0, NULL)
#define gDPSetPrimDepthRaw(pkt, zdz)    GX_CMD(pkt, GX_PRIMDEPTH, 0, 0, 0, zdz, 0, NULL)
#define gSPFogFactorRaw(pkt, mo)        GX_CMD(pkt, GX_FOGFACTOR, 0, 0, 0, mo, 0, NULL)
/* one of a light colour's two copies (0 or 4: only the first lights) */
#define gSPLightColorCopy(pkt, n, copy, col) GX_CMD(pkt, GX_LIGHTCOL, n, copy, 0, col, 0, NULL)
/* the scissor in 10.2 */
#define gDPSetScissorFrac(pkt, mode, ulx, uly, lrx, lry)                \
    GX_CMD(pkt, GX_SCISSOR, mode, 0, 0, _SHIFTL(ulx, 0, 12) | _SHIFTL(uly, 16, 12), \
           _SHIFTL(lrx, 0, 12) | _SHIFTL(lry, 16, 12), NULL)
/* a textured rectangle in its three parts: corners (10.2), its first texel
   (10.5), its steps (5.10) */
#define gDPTextureRectangle(pkt, xl, yl, xh, yh, tile)                 \
    GX_CMD(pkt, GX_TEXRECT, (tile) & 7, 0, 0, _SHIFTL(xl, 0, 12) | _SHIFTL(yl, 16, 12), \
           _SHIFTL(xh, 0, 12) | _SHIFTL(yh, 16, 12), NULL)
#define gDPTextureRectangleST(pkt, s, t) \
    GX_CMD(pkt, GX_HALF1, 0, 0, 0, _SHIFTL(s, 16, 16) | _SHIFTL(t, 0, 16), 0, NULL)
#define gDPTextureRectangleStep(pkt, dsdx, dtdy) \
    GX_CMD(pkt, GX_HALF2, 0, 0, 0, _SHIFTL(dsdx, 16, 16) | _SHIFTL(dtdy, 0, 16), 0, NULL)

#endif
