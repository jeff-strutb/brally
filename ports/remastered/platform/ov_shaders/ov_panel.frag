#version 450
/* the panel, laid on by its alpha (the pipeline's blend) */
layout(set = 0, binding = 0) uniform sampler2D t;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o;
void main()
{
    o = texture(t, v_uv);
}
