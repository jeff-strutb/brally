/* ov_p.glsl: the overlay's push constants (ov_vulkan.c's OvPush): the quad in
 * Vulkan's normalised coordinates (x0, y0, x1, y1; y down), its texture
 * coordinates (u0, v0, u1, v1), four integers (shrink: k, gamma, width, height;
 * blur: the direction's x and y) and seven floats (blur: the weights; grow:
 * the darkening, w0.x) */
layout(push_constant) uniform P { vec4 r; vec4 uv; ivec4 a; vec4 w0; vec4 w1; } p;
