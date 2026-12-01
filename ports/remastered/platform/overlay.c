/* overlay.c: the overlay's state between the pause screen and the renderers
 * (overlay.h), and the arithmetic every API's module shares. */
#include <math.h>
#include <string.h>

#include "host.h"
#include "overlay.h"

static host_mutex *s_m;
static RmOverlay s_ov;
static int s_on;

static void init_once(void)
{
    if (!s_m)
        s_m = host_mutex_new();         /* (first called on the main thread, at the screen's first opening) */
}

void rm_overlay_show(const uint32_t *panel, int pw, int ph)
{
    init_once();
    host_mutex_lock(s_m);
    if (!s_on)
        s_ov.capture_gen++;
    s_on = 1;
    s_ov.panel = panel;
    s_ov.pw = pw;
    s_ov.ph = ph;
    s_ov.panel_gen++;
    host_mutex_unlock(s_m);
}

int rm_overlay_on(void) { return s_on; }

static volatile int s_owner;
void rm_overlay_owner_set(int where) { s_owner = where; }
int rm_overlay_owner(void) { return s_owner; }

void rm_overlay_hide(void)
{
    init_once();
    host_mutex_lock(s_m);
    s_on = 0;
    host_mutex_unlock(s_m);
}

const RmOverlay *rm_overlay_begin(void)
{
    if (!s_m || !s_on)                  /* (shut: no lock, nothing to draw) */
        return NULL;
    host_mutex_lock(s_m);
    if (!s_on) {
        host_mutex_unlock(s_m);
        return NULL;
    }
    return &s_ov;
}

void rm_overlay_done(void)
{
    host_mutex_unlock(s_m);
}

void rm_overlay_place(int tw, int th, int pw, int ph, float *x, float *y, float *w, float *h)
{
    float room_w = 0.92f * (float)tw, room_h = 0.92f * (float)th, s;
    int k = 1;
    if (pw <= 0 || ph <= 0) {
        *x = *y = *w = *h = 0;
        return;
    }
    while ((float)(pw * (k + 1)) <= room_w && (float)(ph * (k + 1)) <= room_h)
        k++;
    s = (float)k;
    if ((float)pw > room_w || (float)ph > room_h)   /* smaller than the panel itself */
        s = fminf(room_w / (float)pw, room_h / (float)ph);
    *w = (float)pw * s;
    *h = (float)ph * s;
    *x = floorf(((float)tw - *w) * 0.5f);
    *y = floorf(((float)th - *h) * 0.5f);
}

void rm_overlay_blur_plan(int w, int h, int *k, int *sw, int *sh, float *sigma)
{
    float total = OV_SIGMA_OF_H * (float)h, var;
    int kk = (int)floorf(total / OV_SMALL_SIGMA);
    if (kk < 1)
        kk = 1;
    /* the squares' box, (k*k - 1)/12, and the growth's tent from the four
       nearest (half-width k: k*k/6; none at k = 1) */
    var = total * total - (float)(kk * kk - 1) / 12.0f - (kk > 1 ? (float)(kk * kk) / 6.0f : 0.0f);
    if (var < 0.25f)
        var = 0.25f;
    *k = kk;
    *sw = (w + kk - 1) / kk;
    *sh = (h + kk - 1) / kk;
    *sigma = sqrtf(var) / (float)kk;
}

void rm_overlay_weights(float sigma, float w[OV_TAPS / 2 + 1])
{
    float sum = 0;
    int i;
    for (i = 0; i <= OV_TAPS / 2; i++) {
        w[i] = expf(-(float)(i * i) / (2.0f * sigma * sigma));
        sum += i ? 2 * w[i] : w[i];
    }
    for (i = 0; i <= OV_TAPS / 2; i++)
        w[i] /= sum;
}
