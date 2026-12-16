/* brr_d3d.c: brr.h on Windows: Direct3D 12 where the machine has it, else
 * Direct3D 11 (brr_d3d_api.h). The choice is made once, at the first brr_open,
 * and kept for the process (a later open is the same device's: a new
 * resolution, the game back in front). */
#include <stdio.h>
#include <stdlib.h>
#include "brr_d3d_api.h"
#include "d3d/d3d_common.h"
#include "brr_rec.h"
#include "host.h"

static const brr_api *s_api;

int brr_open(int width, int height)
{
    int want;
    if (s_api)
        return s_api->open(width, height);
    want = d3dc_api_wanted();
    if (want != 11 && brr_d3d12_api.open(width, height)) {
        s_api = &brr_d3d12_api;
    } else if (want != 12 && brr_d3d11_api.open(width, height)) {
        s_api = &brr_d3d11_api;
    } else {
        fprintf(stderr, "brr: no Direct3D 12 or 11 device\n");
        return 0;
    }
    fprintf(stderr, "brr: %s\n", s_api->name);
    return 1;
}

void brr_close(void) { if (s_api) s_api->close(); }
uint32_t brr_texture(uint32_t id, const uint8_t *rgba, int w, int h) { return s_api ? s_api->texture(id, rgba, w, h) : 0; }
void brr_texture_free(uint32_t id) { if (s_api) s_api->texture_free(id); }
void brr_clear(uint32_t argb, float depth, int colour, int depthbuf, const brr_state *clip)
{
    if (s_api)
        s_api->clear(argb, depth, colour, depthbuf, clip);
}
void brr_draw(const brr_state *st, const brr_vertex *v, int n) { if (s_api) s_api->draw(st, v, n); }
void brr_lfb_write(int x, int y, int w, int h, const uint16_t *p, int stride, const int d[4])
{
    if (s_api)
        s_api->lfb_write(x, y, w, h, p, stride, d);
}
void brr_target(int *w, int *h)
{
    if (s_api) {
        s_api->target(w, h);
    } else {
        *w = 640;
        *h = 480;
    }
}
void brr_xf(const float (*t)[4], int n) { if (s_api) s_api->xf(t, n); }
/* BR_STATS: a line a second of frames drawn, the time between them, the time
 * the present takes (the frame's replay and hand-over), and the draws and
 * vertices a frame */
static void stats(uint64_t t0, uint64_t t1, int ops, uint32_t vtx)
{
    static int on = -1;
    static uint64_t since, busy, last, wait, swap;
    static unsigned long frames, nops, nvtx;
    if (on < 0)
        on = getenv("BR_STATS") != NULL;
    if (!on)
        return;
    if (!since)
        since = t0;
    frames++;
    busy += t1 - t0;
    wait += brrec.ns_wait;
    swap += brrec.ns_swap;
    nops += (unsigned long)ops;
    nvtx += vtx;
    last = t1;
    if (t1 - since >= 1000000000ull) {
        double s = (double)(t1 - since) / 1e9;
        int w = 0, h = 0;
        s_api->target(&w, &h);
        fprintf(stderr, "brr stats: %dx%d, %lu frames in %.3f s (%.1f fps, %.2f ms each), present %.2f ms (GPU wait %.2f, Present %.2f), %lu draws %lu vertices a frame\n",
                w, h, frames, s, frames / s, s * 1000.0 / frames, (double)busy / 1e6 / frames,
                (double)wait / 1e6 / frames, (double)swap / 1e6 / frames, nops / frames, nvtx / frames);
        since = t1;
        frames = nops = nvtx = 0;
        busy = wait = swap = 0;
    }
    (void)last;
}

void brr_present(void)
{
    uint64_t t0;
    int ops;
    uint32_t vtx;
    if (!s_api)
        return;
    ops = brrec.nops;
    brrec.ns_wait = brrec.ns_swap = 0;
    vtx = brrec.nvtx;
    t0 = host_ticks_ns();
    s_api->present();
    stats(t0, host_ticks_ns(), ops, vtx);
}
int brr_shot(const char *path) { return s_api ? s_api->shot(path) : 0; }
