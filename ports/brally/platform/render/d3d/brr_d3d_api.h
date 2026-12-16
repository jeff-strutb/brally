/* brr_d3d_api.h: the two Direct3D backends behind brr.h (brr_d3d12.c,
 * brr_d3d11.c), chosen at brr_open by brr_d3d.c: Direct3D 12 where the
 * machine has it, else 11 (d3d_common.h). Each backend's functions are brr.h's
 * under its own prefix, gathered in a table. */
#ifndef BR_BRR_D3D_H
#define BR_BRR_D3D_H
#include "brr.h"

typedef struct brr_api {
    const char *name;
    int      (*open)(int width, int height);
    void     (*close)(void);
    uint32_t (*texture)(uint32_t id, const uint8_t *rgba, int w, int h);
    void     (*texture_free)(uint32_t id);
    void     (*clear)(uint32_t argb, float depth, int colour, int depthbuf, const brr_state *clip);
    void     (*draw)(const brr_state *st, const brr_vertex *v, int n);
    void     (*lfb_write)(int x, int y, int w, int h, const uint16_t *rgb565, int stride, const int d[4]);
    void     (*target)(int *w, int *h);
    void     (*xf)(const float (*t)[4], int n);
    void     (*present)(void);
    int      (*shot)(const char *path);
} brr_api;

extern const brr_api brr_d3d12_api, brr_d3d11_api;

#endif
