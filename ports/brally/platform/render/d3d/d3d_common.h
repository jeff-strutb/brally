/* d3d_common.h: what the Direct3D renderers share (Boss Rally's brr_d3d11.c
 * and brr_d3d12.c, Top Gear Rally's rdr_d3d11.c and rdr_d3d12.c, Remastered's
 * pause overlay).
 *
 * Windows draws with Direct3D 12 where the machine has it (a D3D12 device at
 * feature level 11_0), else Direct3D 11; D3D_API=11 or 12 in the environment
 * asks for one. Shaders are HLSL kept as text in each renderer and compiled
 * at start-up by the system's d3dcompiler_47.dll (in every Windows from 8.1
 * on), shader model 5.0, which both APIs take.
 *
 * Built like the OS layer: against the real Windows headers. */
#ifndef BR_D3D_COMMON_H
#define BR_D3D_COMMON_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the API asked for: 11, 12, or 0 (the best the machine has) */
int d3dc_api_wanted(void);

/* HLSL to bytecode: a malloc'd copy of the compiled shader (free() it), its
 * size in *n; NULL with the compiler's message on stderr if it fails.
 * target: "vs_5_0", "ps_5_0" */
void *d3dc_compile(const char *src, const char *entry, const char *target, size_t *n);

/* a window's client area in pixels */
void d3dc_client_size(void *hwnd, int *w, int *h);

/* 1 when the window can be drawn in (not minimised, its client area not empty) */
int d3dc_window_drawable(void *hwnd);

#ifdef __cplusplus
}
#endif
#endif
