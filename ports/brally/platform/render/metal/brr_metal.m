/* brr_metal.m: the renderer backend on Metal (macOS).
 *
 * The game's frame is drawn into an offscreen colour and depth target at the
 * window's size, then into the window's CAMetalLayer at present, aspect
 * kept. A frame is recorded as the game hands it over (brr_rec.c: one vertex
 * array, consecutive triangles under one state merged into one draw, equal
 * states' uniforms shared) and drawn at the present, from one of three
 * frames' buffers, so the CPU never waits for the GPU unless it is three
 * frames ahead. Glide's model maps onto the GPU directly:
 *
 *   combiners   the fragment shader evaluates grColorCombine, grAlphaCombine
 *               and TMU0's grTexCombine from their own parameters, the same
 *               equations as the software backend (brr_soft.c), plus the
 *               alpha test and table fog
 *   blending    the pipeline's blend factors; the board keeps no destination
 *               alpha, so DST_ALPHA reads as one
 *   depth       a depth-stencil state per (mode, function, mask)
 *   scissor     grClipWindow
 *   texturing   perspective-correct (w = 1/oow), colour screen-linear as on
 *               the Voodoo
 *
 * The shader source is compiled at start-up, so the build needs no Metal
 * toolchain step. */
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <ImageIO/ImageIO.h>
#include <TargetConditionals.h>
#include <simd/simd.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brr.h"
#include "brr_rec.h"

CAMetalLayer *host_macos_metal_layer(void);
void host_macos_layer_fit(int *w, int *h);   /* host_macos.m: drawable = the view in pixels */      /* host_macos.m */
/* without a window host (HOST=null: headless runs that take shots) there is
 * no layer: frames are drawn offscreen and never presented */
__attribute__((weak)) CAMetalLayer *host_macos_metal_layer(void) { return nil; }
__attribute__((weak)) void host_macos_layer_fit(int *w, int *h) { *w = *h = 0; }
#include "host.h"
uint32_t plat_time_ms(void);   /* common/plat.h (its Win32 types clash with Objective-C's): the game's clock, ms */

/* ---- the shader -------------------------------------------------------------------- */
static NSString *const k_src = @
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct V { packed_float2 pos; float z; float oow; packed_float4 col; packed_float2 st; };\n"
"struct U {\n"
"  int cc_fn, cc_factor, cc_local, cc_other, cc_invert;\n"
"  int ac_fn, ac_factor, ac_local, ac_other, ac_invert;\n"
"  int tc_rgb_fn, tc_rgb_factor, tc_alpha_fn, tc_alpha_factor, tc_rgb_invert, tc_alpha_invert;\n"
"  int has_tex, atest_fn, fog_mode, depth_mode;\n"
"  float atest_ref, vw, vh, xf;\n"
"  float4 konst, fog_color;\n"
"  float fog[64];\n"
"};\n"
"struct O { float4 pos [[position]]; float4 col [[center_no_perspective]]; float2 st; float oow [[center_no_perspective]]; float z [[center_no_perspective]]; };\n"
/* the screen map (glide.c): the game's pixels to the target through entry
   u.xf of this frame's table */
"static O vsbody(uint i, const device V *v, constant U &u, const device float4 *xt) {\n"
"  O o; V a = v[i]; float4 T = xt[int(u.xf)];\n"
"  float w = a.oow > 0 ? 1.0 / a.oow : 1.0;\n"
"  float2 ndc = float2(a.pos.x * T.x + T.y, a.pos.y * T.z + T.w);\n"
"  o.pos = float4(ndc * w, clamp(a.z, 0.0, 1.0) * w, w);\n"
"  o.col = clamp(a.col / 255.0, 0.0, 1.0); o.st = a.st; o.oow = a.oow; o.z = a.z;\n"
"  return o;\n"
"}\n"
"vertex O vs(uint i [[vertex_id]], const device V *v [[buffer(0)]], constant U &u [[buffer(1)]],\n"
"            const device float4 *xt [[buffer(2)]]) { return vsbody(i, v, u, xt); }\n"
"static float comb(int fn, float f, float l, float la, float ot, int inv) {\n"
"  float r;\n"
"  switch (fn) {\n"
"  case 0x0: r = 0; break; case 0x1: r = l; break; case 0x2: r = la; break;\n"
"  case 0x3: r = f * ot; break; case 0x4: r = f * ot + l; break; case 0x5: r = f * ot + la; break;\n"
"  case 0x6: r = f * (ot - l); break; case 0x7: r = f * (ot - l) + l; break;\n"
"  case 0x8: r = f * (ot - l) + la; break; case 0x9: r = -f * l + l; break;\n"
"  case 0x10: r = -f * l + la; break; default: r = l; break;\n"
"  }\n"
"  r = clamp(r, 0.0, 1.0);\n"
"  return inv ? 1.0 - r : r;\n"
"}\n"
"static float fac(int k, float l, float la, float oa, float ta) {\n"
"  switch (k) {\n"
"  case 0: return 0; case 1: return l; case 2: return oa; case 3: return la; case 4: return ta;\n"
"  case 5: return 0; case 8: return 1; case 9: return 1 - l; case 10: return 1 - oa;\n"
"  case 11: return 1 - la; case 12: return 1 - ta; case 13: return 1; default: return 0;\n"
"  }\n"
"}\n"
"static bool cmpf(int fn, float a, float b) {\n"
"  switch (fn) { case 0: return false; case 1: return a < b; case 2: return a == b; case 3: return a <= b;\n"
"  case 4: return a > b; case 5: return a != b; case 6: return a >= b; default: return true; }\n"
"}\n"
"static float fogw(int i) { return pow(2.0, 3.0 + float(i >> 2)) / float(8 - (i & 3)); }\n"
/* table entries 4e..4e+3 lie in [2^e, 2^(e+1)), so w's exponent names the
   group and three comparisons the entry (brr_hlsl.h) */
"static float fogt(constant U &u, float w) {\n"
"  if (w <= fogw(0)) return u.fog[0];\n"
"  int e = ((as_type<int>(w) >> 23) & 0xFF) - 127;\n"
"  if (e > 15) return u.fog[63];\n"
"  int i = 4 * e;\n"
"  i += (w >= fogw(i + 1) ? 1 : 0) + (w >= fogw(i + 2) ? 1 : 0) + (w >= fogw(i + 3) ? 1 : 0);\n"
"  if (i >= 63) return u.fog[63];\n"
"  float w0 = fogw(i), w1 = fogw(i + 1);\n"
"  float k = (w - w0) / (w1 - w0);\n"
"  return u.fog[i] * (1 - k) + u.fog[i + 1] * k;\n"
"}\n"
"/* The Voodoo's 16-bit W-buffer word: 4-bit exponent, 12-bit mantissa of\n"
"   1/w as a .32 fraction.  Depth is stored and compared at this precision,\n"
"   which is what lets a second pass over the same polygon (the car shadow\n"
"   is drawn with grDepthBufferFunction(EQUAL)) hit every pixel the first\n"
"   one wrote; the Z-buffer keeps ooz's 16 integer bits. */\n"
"static uint wfloat(float oow) {\n"
"  if (oow >= 1.0) return 0;\n"
"  if (oow <= 0.0) return 0xFFFF;\n"
"  uint t = uint(min(oow * 4294967296.0, 4294967040.0));\n"
"  if (t == 0) return 0xFFFF;\n"
"  int e = int(clz(t));\n"
"  uint m = e <= 19 ? (~t >> uint(19 - e)) : (~t << uint(e - 19));\n"
"  uint w = (uint(e) << 12) | (m & 0xFFF);\n"
"  return w < 0xFFFF ? w + 1 : w;\n"
"}\n"
"struct FO { float4 c [[color(0)]]; float d [[depth(any)]]; };\n"
"fragment FO fs(O in [[stage_in]], constant U &u [[buffer(0)]], texture2d<float> t [[texture(0)]], sampler sm [[sampler(0)]]) {\n"
"  float4 tex = float4(0);\n"
"  if (u.has_tex) {\n"
"    float4 tx = t.sample(sm, in.st);\n"
"    tex.r = comb(u.tc_rgb_fn, fac(u.tc_rgb_factor, tx.r, tx.a, 0, tx.a), tx.r, tx.a, 0, u.tc_rgb_invert);\n"
"    tex.g = comb(u.tc_rgb_fn, fac(u.tc_rgb_factor, tx.g, tx.a, 0, tx.a), tx.g, tx.a, 0, u.tc_rgb_invert);\n"
"    tex.b = comb(u.tc_rgb_fn, fac(u.tc_rgb_factor, tx.b, tx.a, 0, tx.a), tx.b, tx.a, 0, u.tc_rgb_invert);\n"
"    tex.a = comb(u.tc_alpha_fn, fac(u.tc_alpha_factor, tx.a, tx.a, 0, tx.a), tx.a, tx.a, 0, u.tc_alpha_invert);\n"
"  }\n"
"  float4 it = in.col, k = u.konst;\n"
"  float4 cl = u.cc_local == 1 ? k : it;\n"
"  float4 co = u.cc_other == 1 ? tex : (u.cc_other == 2 ? k : it);\n"
"  float al = u.ac_local == 1 ? k.a : it.a;\n"
"  float ao = u.ac_other == 1 ? tex.a : (u.ac_other == 2 ? k.a : it.a);\n"
"  float4 o;\n"
"  o.a = comb(u.ac_fn, fac(u.ac_factor, al, al, ao, tex.a), al, al, ao, u.ac_invert);\n"
"  o.r = comb(u.cc_fn, fac(u.cc_factor, cl.r, al, co.a, tex.a), cl.r, al, co.r, u.cc_invert);\n"
"  o.g = comb(u.cc_fn, fac(u.cc_factor, cl.g, al, co.a, tex.a), cl.g, al, co.g, u.cc_invert);\n"
"  o.b = comb(u.cc_fn, fac(u.cc_factor, cl.b, al, co.a, tex.a), cl.b, al, co.b, u.cc_invert);\n"
"  if (u.atest_fn != 7 && !cmpf(u.atest_fn, floor(o.a * 255.0 + 0.5), u.atest_ref)) discard_fragment();\n"
"  float f = 0;\n"
"  if (u.fog_mode == 1) f = it.a;\n"
"  else if (u.fog_mode == 2) f = fogt(u, in.oow > 0 ? 1.0 / in.oow : 65536.0);\n"
"  else if (u.fog_mode == 3) f = clamp(in.z, 0.0, 1.0);\n"
"  if (f > 0) o.rgb += (u.fog_color.rgb - o.rgb) * f;\n"
"  FO r; r.c = o;\n"
"  r.d = (u.depth_mode == 2 || u.depth_mode == 4) ? float(wfloat(in.oow)) / 65536.0 : floor(clamp(in.z * 65535.0, 0.0, 65535.0)) / 65536.0;\n"
"  return r;\n"
"}\n"
/* the clear: a colour and a depth over a rectangle */
"struct CO { float4 pos [[position]]; };\n"
"vertex CO cvs(uint i [[vertex_id]], const device float4 *v [[buffer(0)]]) { CO o; o.pos = v[i]; return o; }\n"
"struct CF { float4 c [[color(0)]]; float d [[depth(any)]]; };\n"
"fragment CF cfs(CO in [[stage_in]], constant float4 &c [[buffer(0)]], constant float &d [[buffer(1)]]) { CF o; o.c = c; o.d = d; return o; }\n"
/* textured rectangles: the LFB writes into the frame, the frame into the window */
"struct BO { float4 pos [[position]]; float2 uv; };\n"
"vertex BO bvs(uint i [[vertex_id]], const device float4 *v [[buffer(0)]]) { BO o; o.pos = float4(v[i].xy, 0, 1); o.uv = v[i].zw; return o; }\n"
"fragment float4 bfs(BO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler sm [[sampler(0)]]) { return float4(t.sample(sm, in.uv).rgb, 1); }\n"
/* the frame into the window, sharp bilinear: whole texels at any scale,
   blended only across the one window pixel a texel edge falls in */
"fragment float4 sfs(BO in [[stage_in]], texture2d<float> t [[texture(0)]]) {\n"
"  constexpr sampler s(filter::linear, address::clamp_to_edge);\n"
"  float2 ts = float2(t.get_width(), t.get_height()), px = in.uv * ts - 0.5;\n"
"  float2 i = floor(px), f = px - i, d = max(fwidth(px), float2(1e-5));\n"
"  f = clamp((f - 0.5) / d + 0.5, 0.0, 1.0);\n"
"  return float4(t.sample(s, (i + 0.5 + f) / ts).rgb, 1); }\n";

/* ---- state --------------------------------------------------------------------------- */
static id<MTLDevice> s_dev;
static id<MTLCommandQueue> s_q;
static id<MTLLibrary> s_lib;
static id<MTLTexture> s_col, s_dep;
static int s_fresh;                 /* the targets are new: the next pass clears them */
static id<MTLRenderPipelineState> s_pipes[16][16];     /* by blend src, dst */
static id<MTLRenderPipelineState> s_clear[2], s_blit, s_sharp, s_lfbpipe, s_lfbsharp;
static id<MTLDepthStencilState> s_ds[2][8][2];         /* depth on, function, write */
static id<MTLDepthStencilState> s_clear_ds[2];
static id<MTLSamplerState> s_samp[2][2][2];            /* filter, clamp s, clamp t */
static id<MTLSamplerState> s_near;
static id<MTLTexture> s_white;                       /* a texture the game named but never made */
/* a frame's buffers, one of NF in flight: its vertices, its uniform table
 * (UNI apart) and the screen map */
#define NF 3
#define UNI ((sizeof(BrrU) + 255) & ~(size_t)255)
static struct { id<MTLBuffer> vb, ub, xt; } s_slot[NF];
static int s_slot_i;
static float s_xt[BRR_XF_MAX][4];    /* this frame's map table (brr_xf) */
static int s_xt_n;                   /* the entries ever set: what a frame's copy holds */
/* textures replaced or freed while the frame's record may name them: held until
 * it is encoded */
static NSMutableArray *s_retired;
static int s_w, s_h;                /* the game's frame: Glide's coordinates */
static int s_rw, s_rh;              /* the targets drawn into: the window's pixels, letterboxed */
#define TEX_MAX 4096
static id<MTLTexture> s_tex[TEX_MAX];
static uint32_t s_next_id = 1;
static unsigned long s_frame;
static uint8_t *s_shot_rgba;
static long s_shot_frame = -1;
static char s_shot_path[1024];
static dispatch_semaphore_t s_inflight;
static int s_offscreen;            /* BR_VCLOCK: frames never wait for the display */

static MTLBlendFactor bf(int k, int src)
{
    switch (k) {
    case 0:   return MTLBlendFactorZero;
    case 1:   return MTLBlendFactorSourceAlpha;
    case 2:   return src ? MTLBlendFactorDestinationColor : MTLBlendFactorSourceColor;
    case 3:   return MTLBlendFactorOne;                 /* no destination alpha: it reads as one */
    case 4:   return MTLBlendFactorOne;
    case 5:   return MTLBlendFactorOneMinusSourceAlpha;
    case 6:   return src ? MTLBlendFactorOneMinusDestinationColor : MTLBlendFactorOneMinusSourceColor;
    case 7:   return MTLBlendFactorZero;
    case 0xF: return MTLBlendFactorZero;         /* min(src alpha, 1 - dst alpha), dst alpha one */
    default:  return MTLBlendFactorOne;
    }
}

static id<MTLRenderPipelineState> pipe_for(int src, int dst)
{
    src &= 15;
    dst &= 15;
    if (!s_pipes[src][dst]) {
        MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
        NSError *err = nil;
        d.vertexFunction = [s_lib newFunctionWithName:@"vs"];
        d.fragmentFunction = [s_lib newFunctionWithName:@"fs"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        d.colorAttachments[0].writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
        if (!(src == 4 && dst == 0)) {
            d.colorAttachments[0].blendingEnabled = YES;
            d.colorAttachments[0].sourceRGBBlendFactor = bf(src, 1);
            d.colorAttachments[0].destinationRGBBlendFactor = bf(dst, 0);
            d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
            d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        }
        s_pipes[src][dst] = [s_dev newRenderPipelineStateWithDescriptor:d error:&err];
        if (!s_pipes[src][dst])
            fprintf(stderr, "brr: metal pipeline: %s\n", [[err description] UTF8String]);
    }
    return s_pipes[src][dst];
}

static MTLCompareFunction cmpfn(int fn)
{
    static const MTLCompareFunction k[8] = {
        MTLCompareFunctionNever, MTLCompareFunctionLess, MTLCompareFunctionEqual, MTLCompareFunctionLessEqual,
        MTLCompareFunctionGreater, MTLCompareFunctionNotEqual, MTLCompareFunctionGreaterEqual, MTLCompareFunctionAlways,
    };
    return k[fn & 7];
}

static id<MTLDepthStencilState> ds_for(int on, int fn, int write)
{
    on = on != 0;
    write = write != 0;
    fn &= 7;
    if (!s_ds[on][fn][write]) {
        MTLDepthStencilDescriptor *d = [MTLDepthStencilDescriptor new];
        d.depthCompareFunction = on ? cmpfn(fn) : MTLCompareFunctionAlways;
        d.depthWriteEnabled = on && write;
        s_ds[on][fn][write] = [s_dev newDepthStencilStateWithDescriptor:d];
    }
    return s_ds[on][fn][write];
}

static id<MTLSamplerState> samp_for(int filter, int cs, int ct)
{
    filter = filter != 0;
    cs = cs != 0;
    ct = ct != 0;
    if (!s_samp[filter][cs][ct]) {
        MTLSamplerDescriptor *d = [MTLSamplerDescriptor new];
        d.minFilter = d.magFilter = filter ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        d.sAddressMode = cs ? MTLSamplerAddressModeClampToEdge : MTLSamplerAddressModeRepeat;
        d.tAddressMode = ct ? MTLSamplerAddressModeClampToEdge : MTLSamplerAddressModeRepeat;
        s_samp[filter][cs][ct] = [s_dev newSamplerStateWithDescriptor:d];
    }
    return s_samp[filter][cs][ct];
}

static id<MTLRenderPipelineState> simple_pipe(NSString *vs, NSString *fs, int colour, int depth)
{
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    NSError *err = nil;
    id<MTLRenderPipelineState> p;
    d.vertexFunction = [s_lib newFunctionWithName:vs];
    d.fragmentFunction = [s_lib newFunctionWithName:fs];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    if (!colour)
        d.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
    if (depth)
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    p = [s_dev newRenderPipelineStateWithDescriptor:d error:&err];
    if (!p)
        fprintf(stderr, "brr: metal pipeline %s: %s\n", [fs UTF8String], [[err description] UTF8String]);
    return p;
}

/* the colour and depth targets at w x h pixels.  The game draws in the
 * resolution it opened (its Glide coordinates); the targets take the
 * window's size, so geometry, text and textures are rasterised and filtered
 * at the window's resolution rather than drawn at that size and enlarged
 * (as the wasm lane draws) */
static void targets(int w, int h)
{
    MTLTextureDescriptor *td;
    td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                            width:(NSUInteger)w height:(NSUInteger)h mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;
    s_col = [s_dev newTextureWithDescriptor:td];
    td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                            width:(NSUInteger)w height:(NSUInteger)h mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget;
    td.storageMode = MTLStorageModePrivate;
    s_dep = [s_dev newTextureWithDescriptor:td];
    s_rw = w;
    s_rh = h;
    s_fresh = 1;
    free(s_shot_rgba);
    s_shot_rgba = NULL;
}

/* the target size for a drawable of dw x dh: the drawable's, one target
 * pixel per window pixel, as the original drew at the resolution the player
 * chose; glide.c's screen map places the game's picture on it */
static void target_size(double dw, double dh, int *w, int *h)
{
    *w = (int)lround(dw);
    *h = (int)lround(dh);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}


int brr_open(int width, int height)
{
    @autoreleasepool {
        NSError *err = nil;
        MTLTextureDescriptor *td;
        CAMetalLayer *ml;
        int i;
        s_w = width;
        s_h = height;
        s_dev = MTLCreateSystemDefaultDevice();
        if (!s_dev)
            return 0;
        s_q = [s_dev newCommandQueue];
        s_lib = [s_dev newLibraryWithSource:k_src options:nil error:&err];
        if (!s_lib) {
            fprintf(stderr, "brr: metal shader: %s\n", [[err description] UTF8String]);
            return 0;
        }
        {
            /* headless, BR_SIZE=WxH sets the targets' size (a window's drawable
             * sets it otherwise): shots and GPU timings at a display's size */
            const char *e = getenv("BR_SIZE");
            int tw = 0, th = 0;
            if (!host_macos_metal_layer() && e && sscanf(e, "%dx%d", &tw, &th) == 2 && tw > 0 && th > 0)
                targets(tw, th);
            else
                targets(width, height);
        }
        {                                       /* until a frame sets it: the identity */
            int k;
            for (k = 0; k < BRR_XF_MAX; k++) {
                s_xt[k][0] = 2.0f / width;  s_xt[k][1] = -1;
                s_xt[k][2] = -2.0f / height; s_xt[k][3] = 1;
            }
            s_xt_n = 0;
        }
        for (i = 0; i < NF; i++)
            s_slot[i].xt = [s_dev newBufferWithBytes:s_xt length:sizeof s_xt options:MTLResourceStorageModeShared];
        brrec_reset();
        s_retired = [NSMutableArray array];
        s_clear[0] = simple_pipe(@"cvs", @"cfs", 0, 1);
        s_clear[1] = simple_pipe(@"cvs", @"cfs", 1, 1);
        s_lfbpipe = simple_pipe(@"bvs", @"bfs", 1, 1);
        s_lfbsharp = simple_pipe(@"bvs", @"sfs", 1, 1);
        s_blit = simple_pipe(@"bvs", @"bfs", 1, 0);
        s_sharp = simple_pipe(@"bvs", @"sfs", 1, 0);
        for (i = 0; i < 2; i++) {
            MTLDepthStencilDescriptor *d = [MTLDepthStencilDescriptor new];
            d.depthCompareFunction = MTLCompareFunctionAlways;
            d.depthWriteEnabled = i;
            s_clear_ds[i] = [s_dev newDepthStencilStateWithDescriptor:d];
        }
        {
            MTLSamplerDescriptor *d = [MTLSamplerDescriptor new];
            d.minFilter = d.magFilter = MTLSamplerMinMagFilterNearest;
            s_near = [s_dev newSamplerStateWithDescriptor:d];
        }
        {
            static const uint32_t one = 0xFFFFFFFFu;
            td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                    width:1 height:1 mipmapped:NO];
            s_white = [s_dev newTextureWithDescriptor:td];
            [s_white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&one bytesPerRow:4];
        }
        if (!s_inflight)
            s_inflight = dispatch_semaphore_create(NF);
        s_offscreen = getenv("BR_VCLOCK") != NULL;
        ml = host_macos_metal_layer();
        if (ml) {
            /* presents keep to the display's refresh, as the board's
             * buffer swap kept to the monitor's */
            [ml setDevice:s_dev];
            [ml setMaximumDrawableCount:3];
        }
        {
            const char *e = getenv("BR_SHOT");
            if (e && sscanf(e, "%ld:%1023s", &s_shot_frame, s_shot_path) != 2)
                s_shot_frame = -1;
        }
        fprintf(stderr, "brr: metal renderer %dx%d on %s\n", width, height, [[s_dev name] UTF8String]);
    }
    return 1;
}

void brr_close(void) {}

uint32_t brr_texture(uint32_t tid, const uint8_t *rgba, int w, int h)
{
    @autoreleasepool {
        MTLTextureDescriptor *td;
        id<MTLTexture> t;
        if (tid == 0) {
            for (tid = s_next_id; tid < TEX_MAX && s_tex[tid]; tid++)
                ;
            if (tid >= TEX_MAX)
                for (tid = 1; tid < TEX_MAX && s_tex[tid]; tid++)
                    ;
            if (tid >= TEX_MAX)
                return 0;
            s_next_id = tid + 1;
        }
        if (tid >= TEX_MAX || w <= 0 || h <= 0)
            return 0;
        td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                width:w height:h mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        t = [s_dev newTextureWithDescriptor:td];
        [t replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:rgba bytesPerRow:(NSUInteger)w * 4];
        if (s_tex[tid]) {
            [s_retired addObject:s_tex[tid]];
            brrec_batch_end();
        }
        s_tex[tid] = t;
        return tid;
    }
}

void brr_texture_free(uint32_t id)
{
    if (id && id < TEX_MAX) {
        if (s_tex[id]) {
            [s_retired addObject:s_tex[id]];
            brrec_batch_end();
        }
        s_tex[id] = nil;
        if (id < s_next_id)
            s_next_id = id;
    }
}

void brr_clear(uint32_t argb, float depth, int colour, int depthbuf, const brr_state *clip)
{
    brrec_clear(argb, depth, colour, depthbuf, clip, s_rw, s_rh);
}

void brr_draw(const brr_state *st, const brr_vertex *v, int n)
{
    void *t = NULL;
    if (st->texture)
        t = (__bridge void *)(st->texture < TEX_MAX && s_tex[st->texture] ? s_tex[st->texture] : s_white);
    brrec_draw(st, v, n, s_w, s_h, s_rw, s_rh, (uintptr_t)t);
}

/* LFB writes: the pixels kept with the frame, drawn over target rectangle d
 * (glide.c's screen map), sharp bilinear when scaled */
void brr_lfb_write(int x, int y, int w, int h, const uint16_t *p, int stride, const int d[4])
{
    (void)x; (void)y;
    if (w <= 0 || h <= 0 || d[2] <= d[0] || d[3] <= d[1])
        return;
    brrec_lfb_placed(d, w, h, p, stride);
}

/* a quad over target rectangle r, each corner's position and texture coordinate */
static void quad(float q[6][4], const int r[4])
{
    static const int ix[6] = { 0, 1, 2, 2, 1, 3 };
    float c[4][4] = { { (float)r[0], (float)r[1], 0, 0 }, { (float)r[2], (float)r[1], 1, 0 },
                      { (float)r[0], (float)r[3], 0, 1 }, { (float)r[2], (float)r[3], 1, 1 } };
    int i;
    for (i = 0; i < 6; i++) {
        q[i][0] = c[ix[i]][0] / s_rw * 2 - 1;
        q[i][1] = 1 - c[ix[i]][1] / s_rh * 2;
        q[i][2] = c[ix[i]][2];
        q[i][3] = c[ix[i]][3];
    }
}

static void lfb_replay(id<MTLRenderCommandEncoder> e, const rec_op *o)
{
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                            width:(NSUInteger)o->w height:(NSUInteger)o->h mipmapped:NO];
    id<MTLTexture> t;
    float q[6][4];
    td.usage = MTLTextureUsageShaderRead;
    t = [s_dev newTextureWithDescriptor:td];
    [t replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)o->w, (NSUInteger)o->h) mipmapLevel:0
           withBytes:brrec.px + o->px bytesPerRow:(NSUInteger)o->w * 4];
    quad(q, o->sc);
    [e setRenderPipelineState:o->sc[2] - o->sc[0] == o->w && o->sc[3] - o->sc[1] == o->h ? s_lfbpipe : s_lfbsharp];
    [e setDepthStencilState:s_clear_ds[0]];
    [e setScissorRect:(MTLScissorRect){ 0, 0, (NSUInteger)s_rw, (NSUInteger)s_rh }];
    [e setVertexBytes:q length:sizeof q atIndex:0];
    [e setFragmentTexture:t atIndex:0];
    [e setFragmentSamplerState:s_near atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
}

static void clear_replay(id<MTLRenderCommandEncoder> e, const rec_op *o)
{
    float q[6][4];
    int i;
    quad(q, o->sc);
    for (i = 0; i < 6; i++) {
        q[i][2] = 0;
        q[i][3] = 1;
    }
    [e setRenderPipelineState:s_clear[o->colour ? 1 : 0]];
    [e setDepthStencilState:s_clear_ds[o->depthbuf ? 1 : 0]];
    [e setScissorRect:(MTLScissorRect){ 0, 0, (NSUInteger)s_rw, (NSUInteger)s_rh }];
    [e setVertexBytes:q length:sizeof q atIndex:0];
    [e setFragmentBytes:o->rgba length:sizeof o->rgba atIndex:0];
    [e setFragmentBytes:&o->depth length:sizeof o->depth atIndex:1];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
}

/* the recorded frame into the offscreen target, binding only what changes */
static void replay(id<MTLCommandBuffer> cb, int slot)
{
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    id<MTLRenderCommandEncoder> e;
    id<MTLRenderPipelineState> pipe = nil;
    id<MTLDepthStencilState> ds = nil;
    const rec_op *o;
    uintptr_t tex = 0;
    int i = 0, u = -1, smp = -1, sc[4] = { -1, -1, -1, -1 }, bound = 0;
    rp.colorAttachments[0].texture = s_col;
    rp.colorAttachments[0].loadAction = s_fresh ? MTLLoadActionClear : MTLLoadActionLoad;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.depthAttachment.texture = s_dep;
    rp.depthAttachment.loadAction = s_fresh ? MTLLoadActionClear : MTLLoadActionLoad;
    rp.depthAttachment.clearDepth = 1.0;
    rp.depthAttachment.storeAction = MTLStoreActionStore;
    s_fresh = 0;
    /* a frame that begins by clearing the whole target: the pass clears it,
     * and nothing of the last frame is loaded */
    o = brrec.ops;
    if (brrec.nops && o->kind == REC_CLEAR && o->colour && o->depthbuf &&
        o->sc[0] == 0 && o->sc[1] == 0 && o->sc[2] == s_rw && o->sc[3] == s_rh) {
        rp.colorAttachments[0].loadAction = rp.depthAttachment.loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(o->rgba[0], o->rgba[1], o->rgba[2], o->rgba[3]);
        rp.depthAttachment.clearDepth = o->depth;
        i = 1;
    }
    e = [cb renderCommandEncoderWithDescriptor:rp];
    for (; i < brrec.nops; i++) {
        o = &brrec.ops[i];
        if (o->kind == REC_DRAW) {
            id<MTLRenderPipelineState> p = pipe_for(o->blend_src, o->blend_dst);
            id<MTLDepthStencilState> d = ds_for(o->depth_on, o->depth_fn, o->depth_write);
            if (!o->count)
                continue;
            if (!bound) {
                [e setVertexBuffer:s_slot[slot].vb offset:0 atIndex:0];
                [e setVertexBuffer:s_slot[slot].ub offset:0 atIndex:1];
                [e setFragmentBuffer:s_slot[slot].ub offset:0 atIndex:0];
                [e setVertexBuffer:s_slot[slot].xt offset:0 atIndex:2];
                pipe = nil; ds = nil; tex = 0; u = smp = -1; sc[0] = -1;
                bound = 1;
            }
            if (p != pipe)
                [e setRenderPipelineState:pipe = p];
            if (d != ds)
                [e setDepthStencilState:ds = d];
            if (memcmp(sc, o->sc, sizeof sc)) {
                memcpy(sc, o->sc, sizeof sc);
                [e setScissorRect:(MTLScissorRect){ (NSUInteger)sc[0], (NSUInteger)sc[1],
                                                    (NSUInteger)(sc[2] - sc[0]), (NSUInteger)(sc[3] - sc[1]) }];
            }
            if (o->u != u) {
                u = o->u;
                [e setVertexBufferOffset:(NSUInteger)u * UNI atIndex:1];
                [e setFragmentBufferOffset:(NSUInteger)u * UNI atIndex:0];
            }
            if (o->tex && o->tex != tex) {
                tex = o->tex;
                [e setFragmentTexture:(__bridge id<MTLTexture>)(void *)tex atIndex:0];
            }
            if (o->tex && o->smp != smp) {
                smp = o->smp;
                [e setFragmentSamplerState:samp_for(smp & 4, smp & 2, smp & 1) atIndex:0];
            }
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:o->first vertexCount:o->count];
        } else {
            if (o->kind == REC_CLEAR)
                clear_replay(e, o);
            else if (o->kind == REC_LFB)
                lfb_replay(e, o);
            bound = 0;
        }
    }
    [e endEncoding];
}

/* n bytes of p in buffer *b, which grows to hold them */
static void buffer_fill(id<MTLBuffer> __strong *b, const void *p, size_t n)
{
    if (!*b || (*b).length < n)
        *b = [s_dev newBufferWithLength:n + n / 2 + 4096 options:MTLResourceStorageModeShared];
    if (n)
        memcpy([*b contents], p, n);
}

/* the frame's command buffer: its record into a free slot's buffers, then drawn
 * into the target */
static id<MTLCommandBuffer> frame(void)
{
    id<MTLCommandBuffer> cb;
    int slot, i;
    size_t n;
    dispatch_semaphore_wait(s_inflight, DISPATCH_TIME_FOREVER);
    slot = s_slot_i;
    s_slot_i = (slot + 1) % NF;
    cb = [s_q commandBuffer];
    {
        dispatch_semaphore_t sem = s_inflight;
        [cb addCompletedHandler:^(id<MTLCommandBuffer> b) { (void)b; dispatch_semaphore_signal(sem); }];
    }
    buffer_fill(&s_slot[slot].vb, brrec.vtx, (size_t)brrec.nvtx * sizeof(BrrV));
    n = (size_t)brrec.nus * UNI;
    if (!s_slot[slot].ub || s_slot[slot].ub.length < n)
        s_slot[slot].ub = [s_dev newBufferWithLength:n + n / 2 + 4096 options:MTLResourceStorageModeShared];
    for (i = 0; i < brrec.nus; i++)
        memcpy((char *)[s_slot[slot].ub contents] + (size_t)i * UNI, &brrec.us[i], sizeof brrec.us[i]);
    if (s_xt_n)
        memcpy([s_slot[slot].xt contents], s_xt, (size_t)s_xt_n * 16);
    replay(cb, slot);
    return cb;
}

void brr_target(int *w, int *h)
{
    *w = s_rw;
    *h = s_rh;
}

/* this frame's map table: its draws read it, at the present */
void brr_xf(const float (*t)[4], int n)
{
    if (n > BRR_XF_MAX)
        n = BRR_XF_MAX;
    if (n <= 0)
        return;
    memcpy(s_xt, t, (size_t)n * 16);
    if (n > s_xt_n)
        s_xt_n = n;
}

/* the frame read back (BGRA) to a PNG */
static int write_shot(const char *path)
{
    CGColorSpaceRef cs;
    CGContextRef cg;
    CGImageRef img;
    CGImageDestinationRef dst;
    CFURLRef url;
    int ok = 0;
    if (!s_shot_rgba)
        return 0;
    cs = CGColorSpaceCreateDeviceRGB();
    cg = CGBitmapContextCreate(s_shot_rgba, (size_t)s_rw, (size_t)s_rh, 8, (size_t)s_rw * 4, cs,
                               kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
    img = CGBitmapContextCreateImage(cg);
    url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    dst = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL);
    if (dst && img) {
        CGImageDestinationAddImage(dst, img, NULL);
        ok = CGImageDestinationFinalize(dst);
    }
    if (dst) CFRelease(dst);
    CFRelease(url);
    if (img) CGImageRelease(img);
    CGContextRelease(cg);
    CGColorSpaceRelease(cs);
    return ok;
}

/* BR_STATS: once a second, the frames drawn and those the screen showed
 * (the drawable's presented time; in the iOS Simulator, which has none,
 * those handed to it) */
static volatile int s_shown;

static void stats(int draws, uint32_t vtx)
{
    static int on = -1;
    static double t0;
    static unsigned long f0, nd, nv;
    static int s0;
    double now;
    if (on < 0)
        on = getenv("BR_STATS") != NULL;
    if (!on)
        return;
    nd += (unsigned long)draws;
    nv += vtx;
    now = CACurrentMediaTime();
    if (t0 == 0) {
        t0 = now;
        f0 = s_frame;
        s0 = s_shown;
    } else if (now - t0 >= 1.0) {
        int shown = s_shown;
        unsigned long f = s_frame - f0;
        fprintf(stderr, "brr stats: %dx%d, %lu frames drawn, %d shown in %.3f s, %lu draws %lu vertices a frame\n",
                s_rw, s_rh, f, shown - s0, now - t0, nd / f, nv / f);
        nd = nv = 0;
        t0 = now;
        f0 = s_frame;
        s0 = shown;
    }
}

void brr_present(void)
{
    @autoreleasepool {
        /* a window that cannot be seen gets no refresh, and its next
         * drawable would hold the game up to a second: the frame is drawn
         * offscreen as always but not shown */
        CAMetalLayer *ml = s_offscreen || !host_window_visible() ? nil : host_macos_metal_layer();
        id<CAMetalDrawable> dr;
        id<MTLCommandBuffer> cb;
        int want_shot = (long)(s_frame + 1) == s_shot_frame, draws = 0, i;
        uint32_t vtx = brrec.nvtx;
        if (!s_dev)
            return;
        for (i = 0; i < brrec.nops; i++)
            draws += brrec.ops[i].kind == REC_DRAW;
        cb = frame();
        brrec_reset();
        [s_retired removeAllObjects];
        if (ml) {
            int fw, fh;
            host_macos_layer_fit(&fw, &fh);
            dr = [ml nextDrawable];
            if (dr) {
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                id<MTLRenderCommandEncoder> e;
                double dw = (double)[dr texture].width, dh = (double)[dr texture].height;
                /* the target, at its own shape (the screen map already placed
                 * the game's picture on it), fitted to the drawable */
                double k = fmin(dw / s_rw, dh / s_rh), qw = s_rw * k / dw, qh = s_rh * k / dh;
                float q[6][4];
                static const int ix[6] = { 0, 1, 2, 2, 1, 3 };
                float c4[4][4] = { { (float)-qw, (float)qh, 0, 0 }, { (float)qw, (float)qh, 1, 0 },
                                   { (float)-qw, (float)-qh, 0, 1 }, { (float)qw, (float)-qh, 1, 1 } };
                int i;
                for (i = 0; i < 6; i++)
                    memcpy(q[i], c4[ix[i]], sizeof q[i]);
                rp.colorAttachments[0].texture = [dr texture];
                rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:s_sharp];
                [e setVertexBytes:q length:sizeof q atIndex:0];
                [e setFragmentTexture:s_col atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                [e endEncoding];
                if (getenv("BR_STATS")) {
#if TARGET_OS_SIMULATOR                 /* (no presented time there: each frame handed over) */
                    __atomic_add_fetch(&s_shown, 1, __ATOMIC_RELAXED);
#else
                    [dr addPresentedHandler:^(id<MTLDrawable> d) {
                        if (d.presentedTime > 0)
                            __atomic_add_fetch(&s_shown, 1, __ATOMIC_RELAXED);
                    }];
#endif
                }
                [cb presentDrawable:dr];
            }
        }
        [cb commit];
        if (want_shot) {
            [cb waitUntilCompleted];
            if (!s_shot_rgba)
                s_shot_rgba = (uint8_t *)malloc((size_t)s_rw * (size_t)s_rh * 4);
            [s_col getBytes:s_shot_rgba bytesPerRow:(NSUInteger)s_rw * 4
                 fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)s_rw, (NSUInteger)s_rh) mipmapLevel:0];
            if (write_shot(s_shot_path))
                fprintf(stderr, "brr: frame %ld -> %s\n", s_shot_frame, s_shot_path);
        }
        s_frame++;
        stats(draws, vtx);
        if (ml) {                              /* the next frame at the window's size */
            int w, h;
            CGSize ds = [ml drawableSize];
            target_size(ds.width, ds.height, &w, &h);
            if (w != s_rw || h != s_rh)
                targets(w, h);
        }
    }
}

int brr_shot(const char *path)
{
    @autoreleasepool {
        id<MTLCommandBuffer> c = [s_q commandBuffer];
        [c commit];
        [c waitUntilCompleted];                /* everything queued before it is done */
        if (!s_shot_rgba)
            s_shot_rgba = (uint8_t *)malloc((size_t)s_rw * (size_t)s_rh * 4);
        [s_col getBytes:s_shot_rgba bytesPerRow:(NSUInteger)s_rw * 4
             fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)s_rw, (NSUInteger)s_rh) mipmapLevel:0];
        return write_shot(path);
    }
}
