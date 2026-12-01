#version 450
#extension GL_GOOGLE_include_directive : require
/* the blurred small picture, bilinear (its four nearest), darkened */
#include "ov_p.glsl"
layout(set = 0, binding = 0) uniform sampler2D t;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o;
void main()
{
    o = vec4(texture(t, v_uv).rgb * p.w0.x, 1.0);
}
