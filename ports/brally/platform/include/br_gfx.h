/* br_gfx.h: how the game draws, straight to the renderer (brr.h).
 *
 * The game owns its drawing state: one BrGfxState (g_brGfx) holds the
 * combiners, blending, alpha test, depth, culling, fog, clip window and
 * the texture, and the game sets a field where it means a change. A draw
 * carries the state it is made with (br_gfx_draw); br_gfx.c turns it into
 * the renderer's brr_state and vertices and hands them over. The combiner,
 * blend and compare values are the ones the game always used; every
 * backend evaluates the same equations from them.
 *
 * A texture is a handle. The game makes one from its image
 * (br_gfx_texture_set: the texels in the game's format, decoded once into a
 * renderer texture) and keeps the handle; there is no texture memory, no
 * address, no upload and bind. The same image made again takes the
 * renderer texture already made for it.
 *
 * Implemented by platform/common/br_gfx.c; force-included into the core. */
#ifndef BR_GFX_H
#define BR_GFX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* a vertex as the game builds it: screen pixels, colour 0..255, 1/z scaled
 * to 0..65535, 1/w, and texel coordinates divided by w for each of the two
 * texture units the game's vertex records have room for (it uses the first) */
typedef struct BrGfxTexCoord {
    float sow, tow, oow;
} BrGfxTexCoord;

typedef struct BrGfxVertex {
    float x, y, z;          /* +0x00 */
    float r, g, b;          /* +0x0C */
    float ooz;              /* +0x18 */
    float a;                /* +0x1C */
    float oow;              /* +0x20 */
    BrGfxTexCoord tc[2];    /* +0x24 */
} BrGfxVertex;

/* a texture's image: its mip chain from largeLod (256 >> largeLod texels on
 * the long side) down to smallLod, the long side's ratio to the short one,
 * and the texel format below; data is the largest level first */
typedef struct BrGfxTexInfo {
    int32_t smallLod;
    int32_t largeLod;
    int32_t aspectRatio;    /* 0..6: 8x1, 4x1, 2x1, 1x1, 1x2, 1x4, 1x8 */
    int32_t format;
    void   *data;
} BrGfxTexInfo;

/* texel formats */
#define BR_GFX_FMT_RGB_332              0
#define BR_GFX_FMT_ALPHA_8              2
#define BR_GFX_FMT_INTENSITY_8          3
#define BR_GFX_FMT_ALPHA_INTENSITY_44   4
#define BR_GFX_FMT_ARGB_8332            8
#define BR_GFX_FMT_RGB_565              10
#define BR_GFX_FMT_ARGB_1555            11
#define BR_GFX_FMT_ARGB_4444            12
#define BR_GFX_FMT_ALPHA_INTENSITY_88   13

#define BR_GFX_FOG_TABLE_SIZE 64

/* a texture made from an image; 0 is none */
typedef uint32_t BrGfxTexture;

/* a colour or alpha combiner: function, factor, local, other, invert */
typedef struct BrGfxCombine {
    int32_t fn, factor, local, other, invert;
} BrGfxCombine;

/* the texture combiner: colour and alpha function, factor and invert */
typedef struct BrGfxTexCombine {
    int32_t rgb_fn, rgb_factor, alpha_fn, alpha_factor, rgb_invert, alpha_invert;
} BrGfxTexCombine;

typedef struct BrGfxBlend {
    int32_t rgb_src, rgb_dst, a_src, a_dst;
} BrGfxBlend;

/* the clip window, in the game's pixels with y up from the bottom */
typedef struct BrGfxRect {
    int32_t x0, y0, x1, y1;
} BrGfxRect;

typedef struct BrGfxState {
    BrGfxCombine    color, alpha;
    BrGfxTexCombine tex;
    uint32_t        constant;       /* RGBA, red in the top byte */
    BrGfxBlend      blend;
    int32_t         alpha_test;     /* the compare */
    uint8_t         alpha_ref;
    int32_t         depth_mode;     /* 0 off, 1 z, 2 w */
    int32_t         depth_func;
    int32_t         depth_mask;
    int32_t         cull;           /* 0 none, 1 negative area, 2 positive */
    int32_t         fog_mode;
    uint32_t        fog_color;      /* RGBA, red in the top byte */
    uint8_t         fog_table[BR_GFX_FOG_TABLE_SIZE];
    BrGfxTexture    texture;
    int32_t         min_filter, mag_filter, clamp_s, clamp_t;
    BrGfxRect       clip;
} BrGfxState;

/* the game's drawing state */
extern BrGfxState g_brGfx;

/* the picture: w x h pixels, y up from the bottom; 0 when no renderer opens */
int  br_gfx_open(int w, int h);
void br_gfx_shutdown(void);
/* colour RGBA (red in the top byte), alpha, depth 0..0xFFFF: over the
 * clip window of the game's state */
void br_gfx_clear(uint32_t color, uint8_t alpha, uint16_t depth);
void br_gfx_present(void);

/* the fog table the renderer takes, for a linear fog from nearZ to farZ */
void br_gfx_fog_linear(uint8_t t[BR_GFX_FOG_TABLE_SIZE], float nearZ, float farZ);

/* textures: the bytes an image of this shape takes in the game's format */
uint32_t     br_gfx_image_bytes(int32_t smallLod, int32_t largeLod, int32_t aspect, int32_t format);
/* makes a texture from info's image (the largest level, as the game wrote it);
 * t != 0 gives that texture a new image and returns it */
BrGfxTexture br_gfx_texture_set(BrGfxTexture t, const BrGfxTexInfo *info);
void         br_gfx_texture_free(BrGfxTexture t);
/* the image as RGBA8, malloc'd: w x h, row 0 at the top; NULL when it has none */
uint8_t     *br_gfx_image_rgba(const BrGfxTexInfo *info, int *w, int *h);

/* drawing: a convex polygon of n vertices, drawn as a fan with state st */
void br_gfx_draw(const BrGfxState *st, int n, const BrGfxVertex v[]);
/* a triangle, and a polygon, with the game's state */
void br_gfx_triangle(const BrGfxVertex *a, const BrGfxVertex *b, const BrGfxVertex *c);
void br_gfx_polygon(int n, const BrGfxVertex v[]);
/* RGB565 pixels straight onto the picture; stride in bytes */
void br_gfx_pixels(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int32_t stride, const void *data);

#ifdef __cplusplus
}
#endif
#endif
