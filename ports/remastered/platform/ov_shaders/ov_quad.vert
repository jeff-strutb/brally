#version 450
#extension GL_GOOGLE_include_directive : require
#include "ov_p.glsl"
layout(location = 0) out vec2 v_uv;
void main()
{
    vec2 q = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1);
    gl_Position = vec4(mix(p.r.x, p.r.z, q.x), mix(p.r.y, p.r.w, q.y), 0.0, 1.0);
    v_uv = vec2(mix(p.uv.x, p.uv.z, q.x), mix(p.uv.y, p.uv.w, q.y));
}
