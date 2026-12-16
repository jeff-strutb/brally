/* ov_d3d_hlsl.h: the pause overlay's shaders in HLSL, for ov_d3d12.c and
 * ov_d3d11.c (compiled at start-up, shader model 5.0: d3d_common.h).  The
 * same passes and maths as ov_shaders/ (Vulkan) and ov_gl.c: one quad, the
 * picture shrunk, blurred across and down, grown back and darkened, the
 * panel over it.
 *
 * The constants are OvPush, the same as Vulkan's: the quad in Direct3D's
 * normalised coordinates (x0, y0, x1, y1; y up), its texture coordinates
 * (u0, v0, u1, v1), four integers (shrink: k, gamma, width, height; blur: the
 * direction's x and y; panel: 1 for the nearest texel, 0 for bilinear) and
 * eight floats (blur: the weights w0.xyzw, w1.xyz; grow: the darkening, w0.x).
 * Direct3D 12 hands them over as root constants, Direct3D 11 as a constant
 * buffer: both are b0.  The samplers: s0 the nearest texel, s1 bilinear, both
 * clamped to the edge. */
#ifndef RM_OV_D3D_HLSL_H
#define RM_OV_D3D_HLSL_H
#include <stdint.h>

typedef struct { float r[4], uv[4]; int32_t a[4]; float w0[4], w1[4]; } OvPush;

static const char k_ov_hlsl[] =
    "cbuffer P : register(b0) { float4 r; float4 uvr; int4 a; float4 w0; float4 w1; };\n"
    "Texture2D t : register(t0);\n"
    "SamplerState s_near : register(s0);\n"
    "SamplerState s_lin : register(s1);\n"
    "struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    /* the quad: vertices 0..3 a strip, (0,0) (1,0) (0,1) (1,1) */
    "V vs(uint id : SV_VertexID)\n"
    "{\n"
    "    V o;\n"
    "    float2 q = float2(id & 1, (id >> 1) & 1);\n"
    "    o.pos = float4(lerp(r.x, r.z, q.x), lerp(r.y, r.w, q.y), 0.0, 1.0);\n"
    "    o.uv = float2(lerp(uvr.x, uvr.z, q.x), lerp(uvr.y, uvr.w, q.y));\n"
    "    return o;\n"
    "}\n"
    /* each small pixel the mean of the k x k picture pixels under it (the VI's
       square-root gamma first, when gamma) */
    "float4 shrink(V v) : SV_Target\n"
    "{\n"
    "    int2 b = int2(v.pos.xy) * a.x;\n"
    "    float4 s = 0;\n"
    "    int n = 0;\n"
    "    [loop] for (int y = 0; y < a.x; y++)\n"
    "        [loop] for (int x = 0; x < a.x; x++) {\n"
    "            int2 q = b + int2(x, y);\n"
    "            if (q.x >= a.z || q.y >= a.w)\n"
    "                continue;\n"
    "            float4 c = t.Load(int3(q, 0));\n"
    "            if (a.y != 0)\n"
    "                c.rgb = sqrt(c.rgb);\n"
    "            s += c;\n"
    "            n++;\n"
    "        }\n"
    "    if (n > 0)\n"
    "        return s / (float)n;\n"
    "    return float4(0.0, 0.0, 0.0, 1.0);\n"
    "}\n"
    /* the Gaussian along (a.x, a.y): 13 taps, the weights w0.xyzw, w1.xyz */
    "float4 blur(V v) : SV_Target\n"
    "{\n"
    "    float w[7] = { w0.x, w0.y, w0.z, w0.w, w1.x, w1.y, w1.z };\n"
    "    uint sw, sh;\n"
    "    t.GetDimensions(sw, sh);\n"
    "    int2 q = int2(v.pos.xy), m = int2(sw, sh) - 1, d = a.xy;\n"
    "    float4 c = t.Load(int3(q, 0)) * w[0];\n"
    "    [unroll] for (int i = 1; i < 7; i++)\n"
    "        c += (t.Load(int3(clamp(q + d * i, int2(0, 0), m), 0)) +\n"
    "              t.Load(int3(clamp(q - d * i, int2(0, 0), m), 0))) * w[i];\n"
    "    return c;\n"
    "}\n"
    /* the blurred small picture, bilinear (its four nearest), darkened */
    "float4 grow(V v) : SV_Target\n"
    "{\n"
    "    return float4(t.SampleLevel(s_lin, v.uv, 0).rgb * w0.x, 1.0);\n"
    "}\n"
    /* the panel, laid on by its alpha (the pipeline's blend) */
    "float4 panel(V v) : SV_Target\n"
    "{\n"
    "    if (a.x != 0)\n"
    "        return t.SampleLevel(s_near, v.uv, 0);\n"
    "    return t.SampleLevel(s_lin, v.uv, 0);\n"
    "}\n";

#endif
