#version 450
#extension GL_GOOGLE_include_directive : require
/* each small pixel the mean of the k x k picture pixels under it (the VI's
   square-root gamma first, when gamma) */
#include "ov_p.glsl"
layout(set = 0, binding = 0) uniform sampler2D t;
layout(location = 0) out vec4 o;
void main()
{
    ivec2 b = ivec2(gl_FragCoord.xy) * p.a.x;
    vec4 s = vec4(0.0);
    int n = 0;
    for (int y = 0; y < p.a.x; y++)
        for (int x = 0; x < p.a.x; x++) {
            ivec2 q = b + ivec2(x, y);
            if (q.x >= p.a.z || q.y >= p.a.w)
                continue;
            vec4 c = texelFetch(t, q, 0);
            if (p.a.y != 0)
                c.rgb = sqrt(c.rgb);
            s += c;
            n++;
        }
    o = n > 0 ? s / float(n) : vec4(0.0, 0.0, 0.0, 1.0);
}
