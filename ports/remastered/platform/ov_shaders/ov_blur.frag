#version 450
#extension GL_GOOGLE_include_directive : require
/* the Gaussian along (a.x, a.y): 13 taps, the weights w0.xyzw, w1.xyz */
#include "ov_p.glsl"
layout(set = 0, binding = 0) uniform sampler2D t;
layout(location = 0) out vec4 o;
void main()
{
    float w[7] = float[7](p.w0.x, p.w0.y, p.w0.z, p.w0.w, p.w1.x, p.w1.y, p.w1.z);
    ivec2 q = ivec2(gl_FragCoord.xy), m = textureSize(t, 0) - 1, d = p.a.xy;
    vec4 c = texelFetch(t, q, 0) * w[0];
    for (int i = 1; i < 7; i++)
        c += (texelFetch(t, clamp(q + d * i, ivec2(0), m), 0) + texelFetch(t, clamp(q - d * i, ivec2(0), m), 0)) * w[i];
    o = c;
}
