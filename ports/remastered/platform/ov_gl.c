/* ov_gl.c: the pause screen's overlay in OpenGL 3.3 (overlay.h), for both
 * games' GL renderers (Top Gear Rally's rdr_gl.c, Boss Rally's brr_gl.c): each,
 * while the screen is open, hands its own finished picture (a texture), the
 * window's size and the picture's place in it here in place of drawing the
 * picture, on its thread with its context current, then swaps.  The passes
 * are ov_metal.m's: once an opening the picture shrunk (each small pixel the
 * mean of the k x k under it, Top Gear Rally's with the VI's square-root
 * gamma), blurred across and down at half float; every picture the blur grown
 * over the picture's place, darkened, black round it, and the panel over it.
 *
 * The GL functions are this file's own, looked up through the renderer's
 * context (each game's are its own, inside its object: link.sh). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "overlay.h"

#if defined(_WIN32)
#define APIENTRY_ __stdcall
#else
#define APIENTRY_
#endif

typedef unsigned int GLenum, GLuint;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef char GLchar;
typedef unsigned char GLboolean;

#define GL_TRIANGLE_STRIP 0x0005
#define GL_BLEND 0x0BE2
#define GL_DEPTH_TEST 0x0B71
#define GL_SCISSOR_TEST 0x0C11
#define GL_CULL_FACE 0x0B44
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FLOAT 0x1406
#define GL_RGBA 0x1908
#define GL_RGBA16F 0x881A
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_ONE 1
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_TEXTURE0 0x84C0
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_UNPACK_ALIGNMENT 0x0CF5

#define FNS(X) \
    X(void, Enable, (GLenum)) X(void, Disable, (GLenum)) X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) X(void, Clear, (GLenum)) \
    X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) X(void, GenTextures, (GLsizei, GLuint *)) \
    X(void, BindTexture, (GLenum, GLuint)) X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *)) \
    X(void, PixelStorei, (GLenum, GLint)) X(void, ActiveTexture, (GLenum)) \
    X(void, GenFramebuffers, (GLsizei, GLuint *)) X(void, BindFramebuffer, (GLenum, GLuint)) \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(GLuint, CreateShader, (GLenum)) X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) \
    X(void, CompileShader, (GLuint)) X(void, GetShaderiv, (GLuint, GLenum, GLint *)) \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) X(GLuint, CreateProgram, (void)) \
    X(void, AttachShader, (GLuint, GLuint)) X(void, LinkProgram, (GLuint)) \
    X(void, GetProgramiv, (GLuint, GLenum, GLint *)) X(void, UseProgram, (GLuint)) \
    X(GLint, GetUniformLocation, (GLuint, const GLchar *)) X(void, Uniform1i, (GLint, GLint)) \
    X(void, Uniform1f, (GLint, GLfloat)) X(void, Uniform2f, (GLint, GLfloat, GLfloat)) \
    X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, Uniform1fv, (GLint, GLsizei, const GLfloat *)) X(void, GenVertexArrays, (GLsizei, GLuint *)) \
    X(void, BindVertexArray, (GLuint)) X(void, DrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, BindSampler, (GLuint, GLuint)) X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))

#define DECL(ret, name, args) typedef ret (APIENTRY_ *PFN_ov_##name) args; static PFN_ov_##name ov_##name;
FNS(DECL)

/* the GL objects are each context's: each game's GL renderer has its own
   context (its own lookup, proc), and the screen is shown by whichever game it
   holds; C is the one drawing now.  The functions are the same in both */
typedef struct OvCtx {
    void *(*proc)(const char *);
    int ok;                             /* -1 not tried, 0 failed, 1 ready */
    GLuint vao, pshrink, pblur, pgrow, ppanel;
    GLuint ta, tb, fa, fb, pt;
    int sw, sh, pw, ph, have;
    unsigned cap_gen, panel_gen, shot_gen;
} OvCtx;

static OvCtx s_ctx[2], *C;
static int s_loaded;                    /* the functions looked up */

static const char *k_vs =
    "#version 330 core\n"
    "uniform vec4 r; uniform vec4 uvr; out vec2 v_uv;\n"
    "void main() { vec2 q = vec2(gl_VertexID & 1, (gl_VertexID >> 1) & 1);\n"
    "  gl_Position = vec4(mix(r.x, r.z, q.x), mix(r.y, r.w, q.y), 0.0, 1.0);\n"
    "  v_uv = vec2(mix(uvr.x, uvr.z, q.x), mix(uvr.y, uvr.w, q.y)); }\n";
static const char *k_shrink =
    "#version 330 core\n"
    "uniform sampler2D t; uniform int k; uniform int gamma; uniform ivec2 size; out vec4 o;\n"
    "void main() { ivec2 b = ivec2(gl_FragCoord.xy) * k; vec4 s = vec4(0.0); int n = 0;\n"
    "  for (int y = 0; y < k; y++) for (int x = 0; x < k; x++) { ivec2 p = b + ivec2(x, y);\n"
    "    if (p.x >= size.x || p.y >= size.y) continue; vec4 c = texelFetch(t, p, 0);\n"
    "    if (gamma != 0) c.rgb = sqrt(c.rgb); s += c; n++; }\n"
    "  o = n > 0 ? s / float(n) : vec4(0.0, 0.0, 0.0, 1.0); }\n";
static const char *k_blur =
    "#version 330 core\n"
    "uniform sampler2D t; uniform vec2 dir; uniform float w[7]; out vec4 o;\n"
    "void main() { ivec2 p = ivec2(gl_FragCoord.xy), m = textureSize(t, 0) - 1; ivec2 d = ivec2(dir);\n"
    "  vec4 c = texelFetch(t, p, 0) * w[0];\n"
    "  for (int i = 1; i < 7; i++) c += (texelFetch(t, clamp(p + d * i, ivec2(0), m), 0) +\n"
    "                                     texelFetch(t, clamp(p - d * i, ivec2(0), m), 0)) * w[i];\n"
    "  o = c; }\n";
static const char *k_grow =
    "#version 330 core\n"
    "uniform sampler2D t; uniform float dim; in vec2 v_uv; out vec4 o;\n"
    "void main() { o = vec4(texture(t, v_uv).rgb * dim, 1.0); }\n";
static const char *k_panel =
    "#version 330 core\n"
    "uniform sampler2D t; in vec2 v_uv; out vec4 o;\n"
    "void main() { o = texture(t, v_uv); }\n";

static GLuint shader(GLenum kind, const char *src)
{
    GLuint s = ov_CreateShader(kind);
    GLint ok = 0;
    ov_ShaderSource(s, 1, &src, NULL);
    ov_CompileShader(s);
    ov_GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        ov_GetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "ov_gl: shader: %s\n", log);
        return 0;
    }
    return s;
}

static GLuint program(const char *fs)
{
    GLuint p = ov_CreateProgram(), v = shader(GL_VERTEX_SHADER, k_vs), f = shader(GL_FRAGMENT_SHADER, fs);
    GLint ok = 0;
    if (!v || !f)
        return 0;
    ov_AttachShader(p, v);
    ov_AttachShader(p, f);
    ov_LinkProgram(p);
    ov_GetProgramiv(p, GL_LINK_STATUS, &ok);
    return ok ? p : 0;
}

static int init(void *(*proc)(const char *))
{
    int i;
    C = NULL;
    for (i = 0; i < 2 && !C; i++)
        if (s_ctx[i].proc == proc)
            C = &s_ctx[i];
    for (i = 0; i < 2 && !C; i++)
        if (!s_ctx[i].proc) {
            C = &s_ctx[i];
            memset(C, 0, sizeof *C);
            C->proc = proc;
            C->ok = -1;
            C->cap_gen = C->panel_gen = C->shot_gen = ~0u;
        }
    if (!C)
        return 0;
    if (C->ok >= 0)
        return C->ok;
    C->ok = 0;
    if (!s_loaded) {
#define LOAD(ret, name, args) if (!(ov_##name = (PFN_ov_##name)proc("gl" #name))) { fprintf(stderr, "ov_gl: no gl%s\n", #name); return 0; }
        FNS(LOAD)
        s_loaded = 1;
    }
    ov_GenVertexArrays(1, &C->vao);
    C->pshrink = program(k_shrink);
    C->pblur = program(k_blur);
    C->pgrow = program(k_grow);
    C->ppanel = program(k_panel);
    C->ok = C->pshrink && C->pblur && C->pgrow && C->ppanel;
    return C->ok;
}

static void tex_params(int filter)
{
    ov_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    ov_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    ov_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    ov_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static void small_targets(int w, int h)
{
    int i;
    if (C->ta && w == C->sw && h == C->sh)
        return;
    if (!C->ta) {
        ov_GenTextures(1, &C->ta);
        ov_GenTextures(1, &C->tb);
        ov_GenFramebuffers(1, &C->fa);
        ov_GenFramebuffers(1, &C->fb);
    }
    for (i = 0; i < 2; i++) {
        ov_BindTexture(GL_TEXTURE_2D, i ? C->tb : C->ta);
        ov_TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, NULL);
        tex_params(GL_LINEAR);
        ov_BindFramebuffer(GL_FRAMEBUFFER, i ? C->fb : C->fa);
        ov_FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, i ? C->tb : C->ta, 0);
    }
    C->sw = w;
    C->sh = h;
}

static void quad(GLuint p, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1)
{
    ov_Uniform4f(ov_GetUniformLocation(p, "r"), x0, y0, x1, y1);
    ov_Uniform4f(ov_GetUniformLocation(p, "uvr"), u0, v0, u1, v1);
    ov_DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/* a check: RM_PAUSE_SHOTS=DIR writes the window's picture as DIR/pause_NNN.png
   each time the panel has changed since the last (read back before the swap) */
int brr_png_write(const char *path, const uint8_t *px, int w, int h, int stride, int order);   /* brr_png.h */

static void shot(int w, int h)
{
    const char *dir = getenv("RM_PAUSE_SHOTS");
    static int n;
    uint8_t *px, *row;
    char path[1100];
    int y;
    if (!dir || C->panel_gen == C->shot_gen)
        return;
    C->shot_gen = C->panel_gen;
    px = malloc((size_t)w * h * 4);
    row = malloc((size_t)w * 4);
    if (px && row) {
        ov_PixelStorei(0x0D05 /* GL_PACK_ALIGNMENT */, 4);
        ov_ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
        for (y = 0; y < h / 2; y++) {   /* (GL's rows from the foot) */
            memcpy(row, px + (size_t)y * w * 4, (size_t)w * 4);
            memcpy(px + (size_t)y * w * 4, px + (size_t)(h - 1 - y) * w * 4, (size_t)w * 4);
            memcpy(px + (size_t)(h - 1 - y) * w * 4, row, (size_t)w * 4);
        }
        snprintf(path, sizeof path, "%s/pause_%03d.png", dir, n++);
        if (brr_png_write(path, px, w, h, w * 4, 0))
            fprintf(stderr, "remastered: pause shot %s\n", path);
    }
    free(px);
    free(row);
}

/* scene: the picture's texture (scene_w x scene_h of it), its row 0 at the top
   of the picture if top_v is 0, at the foot if 1 (GL's own); the window ww x wh;
   the picture's place (rx, ry, rw, rh: window pixels from the top left) */
int rm_ov_gl_draw(void *(*proc)(const char *), unsigned scene, int scene_w, int scene_h, int top_v, int ww, int wh,
                  float rx, float ry, float rw, float rh, int gamma)
{
    const RmOverlay *ov = rm_overlay_begin();
    int k, sw, sh, i;
    float sigma, wt[OV_TAPS / 2 + 1];
    if (!ov)
        return 0;
    if (!init(proc)) {
        rm_overlay_done();
        return 0;
    }
    ov_Disable(GL_DEPTH_TEST);
    ov_Disable(GL_SCISSOR_TEST);
    ov_Disable(GL_CULL_FACE);
    ov_Disable(GL_BLEND);
    ov_ColorMask(1, 1, 1, 1);
    ov_BindVertexArray(C->vao);
    ov_ActiveTexture(GL_TEXTURE0);
    ov_BindSampler(0, 0);
    rm_overlay_blur_plan(scene_w, scene_h, &k, &sw, &sh, &sigma);
    if (ov->capture_gen != C->cap_gen) {  /* the backdrop: shrunk, then blurred across and down */
        float wv[7];
        C->cap_gen = ov->capture_gen;
        rm_overlay_weights(sigma, wt);
        for (i = 0; i < 7; i++)
            wv[i] = wt[i];
        small_targets(sw, sh);
        ov_BindFramebuffer(GL_FRAMEBUFFER, C->fa);
        ov_Viewport(0, 0, sw, sh);
        ov_UseProgram(C->pshrink);
        ov_BindTexture(GL_TEXTURE_2D, scene);
        ov_Uniform1i(ov_GetUniformLocation(C->pshrink, "t"), 0);
        ov_Uniform1i(ov_GetUniformLocation(C->pshrink, "k"), k);
        ov_Uniform1i(ov_GetUniformLocation(C->pshrink, "gamma"), gamma);
        {
            GLint loc = ov_GetUniformLocation(C->pshrink, "size");
            typedef void (APIENTRY_ *PFN2i)(GLint, GLint, GLint);
            PFN2i u2i = (PFN2i)proc("glUniform2i");
            if (u2i)
                u2i(loc, scene_w, scene_h);
        }
        quad(C->pshrink, -1, -1, 1, 1, 0, 0, 1, 1);
        ov_UseProgram(C->pblur);
        ov_Uniform1i(ov_GetUniformLocation(C->pblur, "t"), 0);
        ov_Uniform1fv(ov_GetUniformLocation(C->pblur, "w"), 7, wv);
        ov_BindFramebuffer(GL_FRAMEBUFFER, C->fb);
        ov_BindTexture(GL_TEXTURE_2D, C->ta);
        ov_Uniform2f(ov_GetUniformLocation(C->pblur, "dir"), 1, 0);
        quad(C->pblur, -1, -1, 1, 1, 0, 0, 1, 1);
        ov_BindFramebuffer(GL_FRAMEBUFFER, C->fa);
        ov_BindTexture(GL_TEXTURE_2D, C->tb);
        ov_Uniform2f(ov_GetUniformLocation(C->pblur, "dir"), 0, 1);
        quad(C->pblur, -1, -1, 1, 1, 0, 0, 1, 1);
        C->have = 1;
    }
    if (ov->panel && ov->panel_gen != C->panel_gen) {
        if (!C->pt)
            ov_GenTextures(1, &C->pt);
        ov_BindTexture(GL_TEXTURE_2D, C->pt);
        ov_PixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (ov->pw != C->pw || ov->ph != C->ph) {
            ov_TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ov->pw, ov->ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, ov->panel);
            C->pw = ov->pw;
            C->ph = ov->ph;
        } else
            ov_TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ov->pw, ov->ph, GL_RGBA, GL_UNSIGNED_BYTE, ov->panel);
        C->panel_gen = ov->panel_gen;
    }
    ov_BindFramebuffer(GL_FRAMEBUFFER, 0);
    ov_Viewport(0, 0, ww, wh);
    ov_ClearColor(0, 0, 0, 1);
    ov_Clear(GL_COLOR_BUFFER_BIT);
    if (C->have) {                       /* (window pixels from the top: GL's y is up) */
        float u1 = (float)scene_w / (float)(k * sw), v1 = (float)scene_h / (float)(k * sh);
        ov_UseProgram(C->pgrow);
        ov_BindTexture(GL_TEXTURE_2D, C->ta);
        ov_Uniform1i(ov_GetUniformLocation(C->pgrow, "t"), 0);
        ov_Uniform1f(ov_GetUniformLocation(C->pgrow, "dim"), OV_DIM);
        /* the small picture's v runs as the scene's rows: top_v 0, its row 0 at the top */
        quad(C->pgrow, rx / ww * 2 - 1, 1 - ry / wh * 2, (rx + rw) / ww * 2 - 1, 1 - (ry + rh) / wh * 2,
             0, top_v ? v1 : 0, u1, top_v ? 0 : v1);
    }
    if (C->pt) {
        float x, y, w, h;
        rm_overlay_place(ww, wh, C->pw, C->ph, &x, &y, &w, &h);
        ov_Enable(GL_BLEND);
        ov_BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        ov_UseProgram(C->ppanel);
        ov_BindTexture(GL_TEXTURE_2D, C->pt);
        tex_params((int)w % C->pw == 0 && (int)h % C->ph == 0 ? GL_NEAREST : GL_LINEAR);
        ov_Uniform1i(ov_GetUniformLocation(C->ppanel, "t"), 0);
        quad(C->ppanel, x / ww * 2 - 1, 1 - y / wh * 2, (x + w) / ww * 2 - 1, 1 - (y + h) / wh * 2, 0, 0, 1, 1);
        ov_Disable(GL_BLEND);
    }
    ov_UseProgram(0);
    ov_BindVertexArray(0);
    shot(ww, wh);
    rm_overlay_done();
    return 1;
}
