/* ov_metal.m: the pause screen's overlay in Metal (overlay.h), for both games'
 * Metal renderers (Top Gear Rally's rdr_metal.m, Boss Rally's brr_metal.m):
 * each, while the screen is open, hands its command buffer, the drawable's
 * texture and its own finished picture here in place of drawing that picture
 * to the drawable.
 *
 * Once an opening (capture_gen), in the command buffer it is given:
 *   shrink   the picture to sw x sh (overlay.c's plan), each small pixel the
 *            mean of the k x k picture pixels under it (the picture's own
 *            colours, Top Gear Rally's with the VI's gamma: the square root,
 *            as its own blit does), half floats
 *   blur     across, then down, OV_TAPS taps of the plan's Gaussian
 * Every picture after: the small blurred picture grown over the picture's
 * place on the drawable (the sampler's four nearest), times OV_DIM, black
 * round it, and the panel over it, blended by its alpha. */
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "overlay.h"

static const char *k_src =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct VOut { float4 pos [[position]]; float2 uv; };\n"
"struct Quad { float4 r; float4 uv; };\n"   /* r: x0, y0, x1, y1 in NDC; uv: u0, v0, u1, v1 */
"vertex VOut ovs(uint vid [[vertex_id]], constant Quad &q [[buffer(0)]]) {\n"
"  float2 c = float2(vid & 1, vid >> 1); VOut o;\n"
"  o.pos = float4(mix(q.r.x, q.r.z, c.x), mix(q.r.y, q.r.w, c.y), 0, 1);\n"
"  o.uv = float2(mix(q.uv.x, q.uv.z, c.x), mix(q.uv.y, q.uv.w, c.y)); return o; }\n"
"struct Shrink { int k; int gamma; int w; int h; };\n"
"fragment float4 shrink(VOut i [[stage_in]], texture2d<float> t [[texture(0)]], constant Shrink &s [[buffer(0)]]) {\n"
"  int2 o = int2(i.pos.xy) * s.k; float4 sum = 0; int n = 0;\n"
"  for (int y = 0; y < s.k; y++) for (int x = 0; x < s.k; x++) {\n"
"    int2 p = o + int2(x, y); if (p.x >= s.w || p.y >= s.h) continue;\n"
"    float4 c = t.read(uint2(p)); if (s.gamma != 0) c.rgb = sqrt(c.rgb); sum += c; n++; }\n"
"  return n ? sum / n : float4(0, 0, 0, 1); }\n"
"struct Blur { float2 step; float w[8]; };\n"
"fragment float4 blur(VOut i [[stage_in]], texture2d<float> t [[texture(0)]], constant Blur &b [[buffer(0)]]) {\n"
"  constexpr sampler s(filter::nearest, address::clamp_to_edge);\n"
"  float2 uv = i.pos.xy / float2(t.get_width(), t.get_height());\n"
"  float4 c = t.sample(s, uv) * b.w[0];\n"
"  for (int k = 1; k < 7; k++) c += (t.sample(s, uv + b.step * k) + t.sample(s, uv - b.step * k)) * b.w[k];\n"
"  return c; }\n"
"fragment float4 grow(VOut i [[stage_in]], texture2d<float> t [[texture(0)]], constant float &dim [[buffer(0)]]) {\n"
"  constexpr sampler s(filter::linear, address::clamp_to_edge);\n"
"  float4 c = t.sample(s, i.uv); return float4(c.rgb * dim, 1); }\n"
"fragment float4 panel(VOut i [[stage_in]], texture2d<float> t [[texture(0)]], constant int &sharp [[buffer(0)]]) {\n"
"  constexpr sampler n(filter::nearest, address::clamp_to_edge); constexpr sampler l(filter::linear, address::clamp_to_edge);\n"
"  return sharp ? t.sample(n, i.uv) : t.sample(l, i.uv); }\n";

typedef struct { float r[4]; float uv[4]; } Quad;
typedef struct { int k, gamma, w, h; } Shrink;
typedef struct { float step[2]; float w[8]; } Blur;

static id<MTLDevice> s_dev;
static id<MTLLibrary> s_lib;
static id<MTLRenderPipelineState> s_shrink, s_blur, s_grow[2], s_panel[2];   /* [0]: BGRA8 targets, [1]: RGBA8 */
static id<MTLTexture> s_a, s_b, s_pt;   /* the small picture and its blur's other half; the panel */
static unsigned s_cap_gen = ~0u, s_panel_gen = ~0u;
static int s_ready;                     /* a backdrop made for this opening */

static id<MTLRenderPipelineState> ov_pipe(NSString *fs, MTLPixelFormat f, int blend)
{
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    NSError *err = nil;
    id<MTLRenderPipelineState> p;
    d.vertexFunction = [s_lib newFunctionWithName:@"ovs"];
    d.fragmentFunction = [s_lib newFunctionWithName:fs];
    d.colorAttachments[0].pixelFormat = f;
    if (blend) {
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }
    p = [s_dev newRenderPipelineStateWithDescriptor:d error:&err];
    if (!p)
        NSLog(@"ov_metal: %@: %@", fs, err);
    return p;
}

static int init(id<MTLDevice> dev)
{
    NSError *err = nil;
    if (s_dev == dev && s_lib)
        return 1;
    s_dev = dev;
    s_lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_src] options:nil error:&err];
    if (!s_lib) {
        NSLog(@"ov_metal: %@", err);
        return 0;
    }
    s_shrink = ov_pipe(@"shrink", MTLPixelFormatRGBA16Float, 0);
    s_blur = ov_pipe(@"blur", MTLPixelFormatRGBA16Float, 0);
    s_grow[0] = ov_pipe(@"grow", MTLPixelFormatBGRA8Unorm, 0);
    s_grow[1] = ov_pipe(@"grow", MTLPixelFormatRGBA8Unorm, 0);
    s_panel[0] = ov_pipe(@"panel", MTLPixelFormatBGRA8Unorm, 1);
    s_panel[1] = ov_pipe(@"panel", MTLPixelFormatRGBA8Unorm, 1);
    s_a = s_b = s_pt = nil;
    s_cap_gen = s_panel_gen = ~0u;
    return s_shrink && s_blur && s_grow[0] && s_panel[0];
}

static id<MTLTexture> small_tex(id<MTLTexture> t, int w, int h)
{
    MTLTextureDescriptor *td;
    if (t && (int)t.width == w && (int)t.height == h)
        return t;
    td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:w height:h
                                                        mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModePrivate;
    return [s_dev newTextureWithDescriptor:td];
}

static void pass(id<MTLCommandBuffer> cb, id<MTLTexture> dst, id<MTLRenderPipelineState> p, id<MTLTexture> src,
                 const void *u, size_t n)
{
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    id<MTLRenderCommandEncoder> e;
    Quad q = { { -1, 1, 1, -1 }, { 0, 0, 1, 1 } };
    rp.colorAttachments[0].texture = dst;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    e = [cb renderCommandEncoderWithDescriptor:rp];
    [e setRenderPipelineState:p];
    [e setVertexBytes:&q length:sizeof q atIndex:0];
    [e setFragmentTexture:src atIndex:0];
    [e setFragmentBytes:u length:n atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [e endEncoding];
}

/* the backdrop from `scene` (w x h of it used, from its top left) */
static void capture(id<MTLCommandBuffer> cb, id<MTLTexture> scene, int w, int h, int gamma)
{
    int k, sw, sh, i;
    float sigma, wt[OV_TAPS / 2 + 1];
    Shrink s;
    Blur b;
    rm_overlay_blur_plan(w, h, &k, &sw, &sh, &sigma);
    rm_overlay_weights(sigma, wt);
    s_a = small_tex(s_a, sw, sh);
    s_b = small_tex(s_b, sw, sh);
    s.k = k;
    s.gamma = gamma;
    s.w = w;
    s.h = h;
    pass(cb, s_a, s_shrink, scene, &s, sizeof s);
    memset(&b, 0, sizeof b);
    for (i = 0; i <= OV_TAPS / 2 && i < 8; i++)
        b.w[i] = wt[i];
    b.step[0] = 1.0f / (float)sw;
    b.step[1] = 0;
    pass(cb, s_b, s_blur, s_a, &b, sizeof b);
    b.step[0] = 0;
    b.step[1] = 1.0f / (float)sh;
    pass(cb, s_a, s_blur, s_b, &b, sizeof b);
}

int rm_ov_metal_draw(void *dev_, void *cb_, void *target_, void *scene_, int scene_w, int scene_h,
                     float rx, float ry, float rw, float rh, int gamma)
{
    id<MTLDevice> dev = (__bridge id<MTLDevice>)dev_;
    id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)cb_;
    id<MTLTexture> target = (__bridge id<MTLTexture>)target_, scene = (__bridge id<MTLTexture>)scene_;
    const RmOverlay *ov = rm_overlay_begin();
    int tw, th, fi;
    MTLRenderPassDescriptor *rp;
    id<MTLRenderCommandEncoder> e;
    if (!ov)
        return 0;
    if (!init(dev)) {
        rm_overlay_done();
        return 0;
    }
    if (ov->capture_gen != s_cap_gen) {
        s_cap_gen = ov->capture_gen;
        capture(cb, scene, scene_w, scene_h, gamma);
        s_ready = 1;
    }
    if (ov->panel && ov->panel_gen != s_panel_gen) {
        if (!s_pt || (int)s_pt.width != ov->pw || (int)s_pt.height != ov->ph) {
            MTLTextureDescriptor *td = [MTLTextureDescriptor
                texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:ov->pw height:ov->ph mipmapped:NO];
            td.usage = MTLTextureUsageShaderRead;
            s_pt = [dev newTextureWithDescriptor:td];
        }
        [s_pt replaceRegion:MTLRegionMake2D(0, 0, ov->pw, ov->ph) mipmapLevel:0 withBytes:ov->panel
                bytesPerRow:(NSUInteger)ov->pw * 4];
        s_panel_gen = ov->panel_gen;
    }
    tw = (int)target.width;
    th = (int)target.height;
    fi = target.pixelFormat == MTLPixelFormatRGBA8Unorm ? 1 : 0;
    rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    e = [cb renderCommandEncoderWithDescriptor:rp];
    if (s_ready && s_a) {               /* the backdrop over the picture's place */
        int k, sw, sh;
        float sigma, dim = OV_DIM;
        Quad q;
        rm_overlay_blur_plan(scene_w, scene_h, &k, &sw, &sh, &sigma);
        q.r[0] = rx / tw * 2 - 1;
        q.r[1] = 1 - ry / th * 2;
        q.r[2] = (rx + rw) / tw * 2 - 1;
        q.r[3] = 1 - (ry + rh) / th * 2;
        q.uv[0] = 0;
        q.uv[1] = 0;
        q.uv[2] = (float)scene_w / (float)(k * sw);   /* the picture's part of the small one */
        q.uv[3] = (float)scene_h / (float)(k * sh);
        [e setRenderPipelineState:s_grow[fi]];
        [e setVertexBytes:&q length:sizeof q atIndex:0];
        [e setFragmentTexture:s_a atIndex:0];
        [e setFragmentBytes:&dim length:sizeof dim atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    }
    if (s_pt) {                         /* the panel */
        float x, y, w, h;
        int sharp;
        Quad q;
        rm_overlay_place(tw, th, ov->pw, ov->ph, &x, &y, &w, &h);
        sharp = (int)w % ov->pw == 0 && (int)h % ov->ph == 0;
        q.r[0] = x / tw * 2 - 1;
        q.r[1] = 1 - y / th * 2;
        q.r[2] = (x + w) / tw * 2 - 1;
        q.r[3] = 1 - (y + h) / th * 2;
        q.uv[0] = 0;
        q.uv[1] = 0;
        q.uv[2] = 1;
        q.uv[3] = 1;
        [e setRenderPipelineState:s_panel[fi]];
        [e setVertexBytes:&q length:sizeof q atIndex:0];
        [e setFragmentTexture:s_pt atIndex:0];
        [e setFragmentBytes:&sharp length:sizeof sharp atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    }
    [e endEncoding];
    rm_overlay_done();
    return 1;
}

/* a check without a window: the target read back and written as DIR/pause_NNN.png
   each time the panel has changed since the last (RM_PAUSE_SHOTS) */
int brr_png_write(const char *path, const uint8_t *px, int w, int h, int stride, int order);   /* brr_png.h */

int rm_ov_metal_shot(void *dev_, void *target_, const char *dir)
{
    static unsigned shot_gen = ~0u;
    static int n;
    id<MTLTexture> t = (__bridge id<MTLTexture>)target_;
    char path[1100];
    uint8_t *px;
    int w = (int)t.width, h = (int)t.height, ok;
    (void)dev_;
    if (s_panel_gen == shot_gen || t.storageMode != MTLStorageModeShared)
        return 0;
    shot_gen = s_panel_gen;
    px = malloc((size_t)w * h * 4);
    if (!px)
        return 0;
    [t getBytes:px bytesPerRow:(NSUInteger)w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    snprintf(path, sizeof path, "%s/pause_%03d.png", dir, n++);
    ok = brr_png_write(path, px, w, h, w * 4, t.pixelFormat == MTLPixelFormatRGBA8Unorm ? 0 : 1);
    free(px);
    if (ok)
        fprintf(stderr, "remastered: pause shot %s\n", path);
    return ok;
}
