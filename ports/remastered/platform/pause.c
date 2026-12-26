/* pause.c: the app's pause screen (pause.h).
 *
 * Escape, or a controller's Menu button, opens it over whichever game is in
 * front, in Top Gear Rally's menus or in a race, and shuts it again.  The game
 * is held while it is open: it asks each frame (rm_pause_poll) and, while the
 * screen is open, does nothing but this screen's frames and its renderer's
 * overlay (overlay.h: its last picture blurred behind the panel).  The games'
 * own pause is gone: Boss Rally's race never sees Start or Escape.
 *
 * The screen is a panel in Top Gear Rally's look (ui.c), 640 x 480 of its own
 * pixels, laid over the window at a whole number of window pixels to one of
 * its own where the window allows (two at 1920 x 1080):
 *
 *   PAUSED
 *     Resume
 *     Controls        the controls page (below)
 *     Graphics        the graphics page (below)
 *     Music Volume    0 .. 10
 *     Sound Volume    0 .. 10
 *     Soundtrack      USA / Japan / PC: Top Gear Rally's music with either
 *                     cartridge's front-end tune, or Boss Rally's CD
 *     Units           mph / km/h
 *     Restart Race    in a race: asks once more, then the race starts again
 *                     from the grid, as it was set up
 *     Quit Race       in a race: asks once more, then the race is left
 *                     (in a race with other machines, which is not held under
 *                     the screen and does not start again: the host's sends
 *                     everybody back to the lobby, a guest's is Leave Game)
 *     Quit Game       asks once more, then the app closes (not on the iPhone)
 *
 *   GRAPHICS
 *     Full Screen     On / Off (not on the iPhone: an app has the screen)
 *     Show FPS        On / Off
 *     FPS Cap         Off, or the most frames a second shown (pace.c)
 *     HUD Size        a race's, 80% .. 150%
 *     Anti-Aliasing   On / Off, a race's
 *     Back
 *
 *   CONTROLS  either player's (left and right on the Player row): each thing
 *     the car does a row (controls.c, rm_action_settable), its key and its
 *     controller button side by side (the button alone
 *     on the iPhone, which has no keyboard); a cell chosen asks for the next
 *     key, or the next button on that player's controller, and a key or
 *     button another action had goes to none (controls.c); Escape or the
 *     controller's Menu button cancels.  Defaults puts the player's back.
 *
 * The menus' own input, never the bindings (controls.c, rm_player_menu): the
 * arrows, a d-pad or a stick move (up and down the rows, left and right
 * through a row's choices or a controls row's two cells), Return or the
 * bottom face button chooses, Backspace or the right face button goes back
 * (from the main page it resumes), Escape or Menu shuts the screen.  By touch
 * a row is tapped (rm_pause_touch; a volume where on its bar, a value with < and
 * > on their side), and the two buttons the phones draw beside the panel are
 * Escape and Backspace (mux.c, rm_touch_pause and rm_touch_back).  The hint
 * at the foot names the device last used.  What chose or shut is held back from
 * the game until let go (rm_pause_pad_mask, the keys never reach it). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "host_phone.h"
#include "controls.h"
#include "options.h"
#include "overlay.h"
#include "pause.h"
#include "ui.h"
#include "net/rm_net.h"

#define PHONE HOST_PHONE

#define PW 640
#define PH 480

void mux_pause_quiet(int on);           /* mux.c: Boss Rally's effects silent while a race is held */
int  host_pad_name_n(int i, char *buf, int n);   /* each host's (controls.c) */

/* ---- input --------------------------------------------------------------------------- */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_OK, A_BACK, A_CLOSE, A_PREV, A_NEXT };
#define DIK_ESCAPE 0x01
#define DIK_BACK 0x0E
#define DIK_RETURN 0x1C
#define DIK_KPENTER 0x9C
#define DIK_UP 0xC8
#define DIK_DOWN 0xD0
#define DIK_LEFT 0xCB
#define DIK_RIGHT 0xCD
#define DIK_PGUP 0xC9
#define DIK_PGDN 0xD1
#define PAD_A 0
#define PAD_B 1
#define PAD_LB 4
#define PAD_RB 5
#define PAD_MENU 7
#define PAD_UP 12
#define PAD_RIGHT 13
#define PAD_DOWN 14
#define PAD_LEFT 15

static host_mutex *s_m;
static int s_keyq[32], s_kh, s_kt;      /* keys pressed (DIK), from the window's thread */
static volatile int s_req;              /* Escape or Menu pressed: open */
static volatile int s_unfocused;        /* the window lost focus: a race's next ask opens */
static volatile int s_open;
static int s_where;                     /* RM_PAUSE_* */
static int s_pad_last;                  /* the device last used: 1 a controller */
static unsigned s_pad_prev[2];          /* the controllers' buttons last frame */
static unsigned s_mask[2];              /* buttons held back from the game until let go */
static int s_stick_dir;                 /* the direction held, 1 up; 0 none */
static uint64_t s_stick_next;           /* and when it repeats (host_ticks_ns): by the clock, not by
                                           frames, which an uncapped race shows hundreds of a second */
#define REPEAT_FIRST 400000000ull
#define REPEAT_NEXT  100000000ull

static volatile int s_tap;              /* a tap not yet taken, at s_tap_u, s_tap_v (under s_m) */
static float s_tap_u, s_tap_v;

static void init_once(void)
{
    if (!s_m)
        s_m = host_mutex_new();
}

int rm_pause_event(const host_event *e)
{
    init_once();
    if (e->type == HOST_EV_FOCUS) {     /* a race left in the background is paused here,
                                           not by Boss Rally's own menu (mux.c) */
        s_unfocused = !e->down && !s_open;   /* (back in front unasked: not later) */
        return 0;
    }
    if (e->type != HOST_EV_KEY)
        return s_open && (e->type == HOST_EV_MOUSE);   /* (the pointer: not the game's while open) */
    if (e->down && e->scan == DIK_ESCAPE && !s_open) {
        s_req = 1;
        return 1;
    }
    if (!s_open)
        return 0;
    if (e->down) {
        host_mutex_lock(s_m);
        if ((s_kt + 1) % 32 != s_kh) {
            s_keyq[s_kt] = e->scan;
            s_kt = (s_kt + 1) % 32;
        }
        host_mutex_unlock(s_m);
    }
    return 1;
}

void rm_pause_touch(float u, float v)
{
    init_once();
    host_mutex_lock(s_m);
    s_tap = 1;
    s_tap_u = u;
    s_tap_v = v;
    host_mutex_unlock(s_m);
}

/* the tap waiting, on the panel's own pixels: 0 none */
static int tap_pop(int *x, int *y)
{
    int w = 0, h = 0, there;
    float px, py, pw, ph, u, v;
    host_mutex_lock(s_m);
    there = s_tap;
    s_tap = 0;
    u = s_tap_u;
    v = s_tap_v;
    host_mutex_unlock(s_m);
    if (!there)
        return 0;
    host_window_pixels(&w, &h);
    rm_overlay_place(w, h, PW, PH, &px, &py, &pw, &ph);
    if (pw <= 0 || ph <= 0)
        return 0;
    *x = (int)((u * (float)w - px) * PW / pw);
    *y = (int)((v * (float)h - py) * PH / ph);
    return 1;
}

static int key_pop(void)
{
    int k = -1;
    host_mutex_lock(s_m);
    if (s_kh != s_kt) {
        k = s_keyq[s_kh];
        s_kh = (s_kh + 1) % 32;
    }
    host_mutex_unlock(s_m);
    return k;
}

static int key_act(int k)
{
    switch (k) {
    case DIK_UP: return A_UP;
    case DIK_DOWN: return A_DOWN;
    case DIK_LEFT: return A_LEFT;
    case DIK_RIGHT: return A_RIGHT;
    case DIK_RETURN: case DIK_KPENTER: return A_OK;
    case DIK_BACK: return A_BACK;
    case DIK_ESCAPE: return A_CLOSE;
    case DIK_PGUP: return A_PREV;
    case DIK_PGDN: return A_NEXT;
    }
    return A_NONE;
}

/* this frame's controller buttons for pad i, its stick folded in as the d-pad */
static unsigned pad_now(int i, int *ok)
{
    host_pad p;
    unsigned b;
    memset(&p, 0, sizeof p);
    *ok = i == 0 ? host_pad_read(&p) : host_pad_read_n(i, &p);   /* (as mux.c reads them) */
    if (!*ok)
        return 0;
    b = p.buttons & 0xFFFF;
    if (p.y < -0.5f) b |= 1u << PAD_UP;
    if (p.y > 0.5f) b |= 1u << PAD_DOWN;
    if (p.x < -0.5f) b |= 1u << PAD_LEFT;
    if (p.x > 0.5f) b |= 1u << PAD_RIGHT;
    return b;
}

/* the buttons a game is not to see: held since the screen took them */
unsigned rm_pause_pad_mask(int i)
{
    return i >= 0 && i < 2 ? s_mask[i] : 0;
}

/* ---- the remapping of a cell ---------------------------------------------------------- */
static int s_ask;                       /* a cell asks: 1 its key, 2 its button */
static int s_ask_wait;                  /* what chose it not yet let go */

/* ---- the pages ------------------------------------------------------------------------ */
enum { P_MAIN, P_CONTROLS, P_GRAPHICS };
enum { G_FULLSCREEN, G_FPS, G_FPSCAP, G_HUDSIZE, G_AA, G_BACK, G_COUNT };
enum { R_RESUME, R_CONTROLS, R_GRAPHICS, R_MUSICVOL, R_SFXVOL, R_SOUNDTRACK, R_UNITS, R_RESTART,
       R_QUITRACE, R_QUITGAME, R_COUNT };
static int s_page, s_row, s_confirm = -1, s_dirty = 1;
static int s_grow;                      /* the graphics page's row */
static int s_player, s_crow, s_ccol;    /* the controls page: whose, the row, the cell */

/* the actions listed on the controls page: what the car does (rm_action_settable) */
static const int k_listed[] = { RM_ACT_ACCEL, RM_ACT_BRAKE, RM_ACT_REVERSE, RM_ACT_LEFT, RM_ACT_RIGHT,
                                RM_ACT_GEAR_UP, RM_ACT_GEAR_DOWN, RM_ACT_VIEW, RM_ACT_RESET, RM_ACT_HORN };
#define NLISTED ((int)(sizeof k_listed / sizeof k_listed[0]))
#define C_PLAYER 0
#define C_DEFAULTS (NLISTED + 1)
#define C_BACK (NLISTED + 2)

/* the race is one with other machines */
static int net_race(void)
{
    return s_where == RM_PAUSE_RACE && g_rm_net.state == RM_NET_IN_GAME;
}

static int row_shown(int r)
{
    if (r == R_RESTART && net_race())
        return 0;
    if (r == R_QUITGAME)
        return !PHONE;
    if (r == R_RESTART || r == R_QUITRACE)
        return s_where == RM_PAUSE_RACE;
    return 1;
}

/* the rows drawn, for a tap: each one's middle, and what a tap on it does */
enum { HIT_CHOOSE, HIT_VOLUME, HIT_STEP };
#define VOL_X (PW - 96 - 128)           /* a volume's bar: ten blocks, 9 apart */
#define STEP_X (PW - 96 - 48)           /* the middle of a value with < and > */
static struct { int row, y, half, what; } s_hit[16];
static int s_nhit;

static void hit(int row, int y, int half, int what)
{
    if (s_nhit < (int)(sizeof s_hit / sizeof s_hit[0])) {
        s_hit[s_nhit].row = row;
        s_hit[s_nhit].y = y;
        s_hit[s_nhit].half = half;
        s_hit[s_nhit++].what = what;
    }
}

static void step_row(int d)
{
    int r = s_row;
    do
        r = (r + d + R_COUNT) % R_COUNT;
    while (!row_shown(r));
    s_row = r;
    s_confirm = -1;
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: pause: row %d\n", r);
}

static void opt_step(int opt, int d, int n)
{
    rm_option_set(opt, (rm_option(opt) + d + n) % n);
}

/* the soundtrack's order on screen: USA, Japan, PC */
static const int k_track[3] = { RM_MUSIC_N64, RM_MUSIC_N64_PAL, RM_MUSIC_PC };

static void main_change(int d)
{
    switch (s_row) {
    case R_MUSICVOL:
    case R_SFXVOL: {
        int o = s_row == R_MUSICVOL ? RM_OPT_MUSICVOL : RM_OPT_SFXVOL, v = rm_option(o) + d;
        rm_option_set(o, v < 0 ? 0 : v > 10 ? 10 : v);
        break;
    }
    case R_SOUNDTRACK: {
        int i, cur = 0;
        for (i = 0; i < 3; i++)
            if (k_track[i] == rm_option(RM_OPT_MUSIC))
                cur = i;
        rm_option_set(RM_OPT_MUSIC, k_track[(cur + d + 3) % 3]);
        break;
    }
    case R_UNITS:
        opt_step(RM_OPT_UNITS, d, 2);
        break;
    }
}

static void shut(void);

static void main_input(int act)
{
    switch (act) {
    case A_UP: step_row(-1); break;
    case A_DOWN: step_row(1); break;
    case A_LEFT: case A_RIGHT:
        if (s_row >= R_MUSICVOL && s_row <= R_UNITS)
            main_change(act == A_LEFT ? -1 : 1);
        break;
    case A_BACK:
        if (s_confirm >= 0)
            s_confirm = -1;
        else
            shut();
        break;
    case A_OK:
        switch (s_row) {
        case R_RESUME:
            shut();
            break;
        case R_CONTROLS:
            s_page = P_CONTROLS;
            s_player = 0;
            s_crow = 1;
            s_ccol = PHONE || s_pad_last ? 1 : 0;
            break;
        case R_GRAPHICS:
            s_page = P_GRAPHICS;
            s_grow = PHONE ? G_FPS : G_FULLSCREEN;
            break;
        case R_RESTART:
        case R_QUITRACE:
        case R_QUITGAME:
            if (s_confirm != s_row) {
                s_confirm = s_row;      /* asked once more */
                break;
            }
            if (s_row == R_QUITGAME) {
                rm_option_set(RM_OPT_FULLSCREEN, host_window_fullscreen_now());   /* kept as it is */
                rm_net_leave();         /* (the others need not wait to find out) */
                rm_quit();
            } else {
                if (net_race()) {
                    if (g_rm_net.host)
                        rm_net_call_off();      /* everybody's race ends */
                    else
                        rm_net_leave();
                }
                if (s_row == R_RESTART)
                    br_race_restart();
                else
                    br_race_quit();
                shut();
            }
            break;
        default:
            main_change(1);
            break;
        }
        break;
    }
}

static const int k_cap[RM_FPS_NCAPS] = RM_FPS_CAPS;

static void graphics_change(int d)
{
    switch (s_grow) {
    case G_FULLSCREEN:
        rm_option_set(RM_OPT_FULLSCREEN, !host_window_fullscreen_now());
        break;
    case G_FPS:
        opt_step(RM_OPT_FPS, d, 2);
        break;
    case G_FPSCAP: {
        int i, cur = 0;
        for (i = 0; i < RM_FPS_NCAPS; i++)
            if (k_cap[i] == rm_option(RM_OPT_FPSCAP))
                cur = i;
        rm_option_set(RM_OPT_FPSCAP, k_cap[(cur + d + RM_FPS_NCAPS) % RM_FPS_NCAPS]);
        break;
    }
    case G_HUDSIZE: {
        int v = rm_option(RM_OPT_HUDSIZE) + d * RM_HUD_STEP;
        rm_option_set(RM_OPT_HUDSIZE, v < RM_HUD_MIN ? RM_HUD_MIN : v > RM_HUD_MAX ? RM_HUD_MAX : v);
        break;
    }
    case G_AA:
        opt_step(RM_OPT_AA, d, 2);
        break;
    }
}

static void graphics_input(int act)
{
    int first = PHONE ? G_FPS : G_FULLSCREEN;       /* (an app has the whole screen there) */
    switch (act) {
    case A_UP: s_grow = s_grow <= first ? G_BACK : s_grow - 1; break;
    case A_DOWN: s_grow = s_grow >= G_BACK ? first : s_grow + 1; break;
    case A_LEFT: graphics_change(-1); break;
    case A_RIGHT: graphics_change(1); break;
    case A_BACK: s_page = P_MAIN; break;
    case A_OK:
        if (s_grow == G_BACK)
            s_page = P_MAIN;
        else
            graphics_change(1);
        break;
    }
}

static void controls_input(int act)
{
    int ncell = PHONE ? 1 : 2;
    switch (act) {
    case A_UP: s_crow = (s_crow + C_BACK) % (C_BACK + 1); break;
    case A_DOWN: s_crow = (s_crow + 1) % (C_BACK + 1); break;
    case A_LEFT: case A_RIGHT:
        if (s_crow == C_PLAYER)
            s_player ^= 1;
        else if (s_crow <= NLISTED && ncell == 2)
            s_ccol ^= 1;
        break;
    case A_BACK:
        s_page = P_MAIN;
        break;
    case A_OK:
        if (s_crow == C_PLAYER)
            s_player ^= 1;
        else if (s_crow == C_DEFAULTS)
            rm_bind_reset(s_player);
        else if (s_crow == C_BACK)
            s_page = P_MAIN;
        else {
            s_ask = PHONE ? 2 : s_ccol + 1;
            s_ask_wait = 1;
        }
        break;
    }
}

/* a tap on the panel: the row there becomes the cursor's and does what choosing it does */
static void tap_input(int x, int y)
{
    int i, act = A_OK;
    if (x < 0 || x >= PW)
        return;
    for (i = 0; i < s_nhit; i++)
        if (y >= s_hit[i].y - s_hit[i].half && y < s_hit[i].y + s_hit[i].half)
            break;
    if (i == s_nhit)
        return;
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: pause: tap %d,%d: page %d row %d\n", x, y, s_page, s_hit[i].row);
    if (s_hit[i].what == HIT_STEP)
        act = x < STEP_X ? A_LEFT : A_RIGHT;
    if (s_page == P_GRAPHICS) {
        s_grow = s_hit[i].row;
        graphics_input(act);
    } else if (s_page == P_CONTROLS) {
        s_crow = s_hit[i].row;
        if (s_crow >= 1 && s_crow <= NLISTED)
            s_ccol = PHONE || x >= 470 ? 1 : 0;
        controls_input(act);
    } else {
        if (s_row != s_hit[i].row)
            s_confirm = -1;
        s_row = s_hit[i].row;
        if (s_hit[i].what == HIT_VOLUME) {
            int v = (x - VOL_X + 9) / 9;            /* (left of the bar, on the name: only the cursor) */
            if (x >= VOL_X - 14)
                rm_option_set(s_row == R_MUSICVOL ? RM_OPT_MUSICVOL : RM_OPT_SFXVOL, v < 0 || x < VOL_X ? 0 : v > 10 ? 10 : v);
        } else
            main_input(act);
    }
}

/* the cell asking takes the next key (s_ask 1) or the next button on the
   player's controller (2); Escape or Menu leaves it as it was */
static void ask_frame(const unsigned pad[2], const unsigned edge[2])
{
    int k;
    if (s_ask_wait) {                   /* what chose it let go first (it is never the new one) */
        if (!pad[0] && !pad[1]) {
            while (key_pop() >= 0)
                ;
            s_ask_wait = 0;
        }
        return;
    }
    while ((k = key_pop()) >= 0) {
        if (k == DIK_ESCAPE) {
            s_ask = 0;
            s_dirty = 1;
            return;
        }
        if (s_ask == 1) {
            rm_bind_set(s_player, k_listed[s_crow - 1], RM_BIND_KEY, k);
            s_ask = 0;
            s_dirty = 1;
            return;
        }
    }
    if (edge[s_player] & 1u << PAD_MENU) {
        s_ask = 0;
        s_dirty = 1;
        return;
    }
    if (s_ask == 2) {
        int b;
        for (b = 0; b < 16; b++)
            if (b != PAD_MENU && edge[s_player] & 1u << b) {
                rm_bind_set(s_player, k_listed[s_crow - 1], RM_BIND_PAD, b);
                s_ask = 0;
                s_dirty = 1;
                return;
            }
    }
}

/* ---- drawing --------------------------------------------------------------------------- */
static uint32_t s_buf[2][PW * PH];
static int s_bufi;

#define BG 0xC8100804u                  /* the panel: near black, mostly opaque (0xAABBGGRR) */
#define EDGE 0xFF00BED2u                /* its edge: the menus' yellow (%ry's foot) */
#define BAR_ON 0xFF00BED2u
#define BAR_OFF 0xFF403C38u
#define CURSOR_BG 0x60206080u           /* the chosen row's band */

static int pad_style(void)              /* 0 Xbox, 1 PlayStation, 2 Nintendo: the first controller's labels */
{
    char n[64];
    int i;
    if (!host_pad_name_n(0, n, sizeof n))
        return 0;
    for (i = 0; n[i]; i++)
        if (n[i] >= 'a' && n[i] <= 'z')
            n[i] = (char)(n[i] - 32);
    if (strstr(n, "DUALSENSE") || strstr(n, "DUALSHOCK") || strstr(n, "PS4") || strstr(n, "PS5") ||
        strstr(n, "PLAYSTATION"))
        return 1;
    if (strstr(n, "NINTENDO") || strstr(n, "PRO CONTROLLER") || strstr(n, "JOY-CON"))
        return 2;
    return 0;
}

static void hint(char *buf, int n)
{
    static const char *const ok[3] = { "A", "CROSS", "B" }, *const back[3] = { "B", "CIRCLE", "A" },
                             *const menu[3] = { "MENU", "OPTIONS", "+" };
    int st = pad_style();
    if (s_ask == 1 || (s_ask && PHONE))
        snprintf(buf, (size_t)n, "%s", s_ask == 1 ? "PRESS A KEY   ESC CANCEL" : "PRESS A CONTROLLER'S BUTTON   TAP TO CANCEL");
    else if (s_ask)
        snprintf(buf, (size_t)n, "PRESS A BUTTON   %s CANCEL", menu[st]);
    else if (PHONE && !s_pad_last)
        snprintf(buf, (size_t)n, "TAP TO CHOOSE");
    else if (s_pad_last)
        snprintf(buf, (size_t)n, "%s CHOOSE   %s BACK   %s RESUME", ok[st], back[st], menu[st]);
    else
        snprintf(buf, (size_t)n, "ENTER CHOOSE   BACKSPACE BACK   ESC RESUME");
}

static void bar(UiCanvas *c, int x, int y, int v)
{
    int i;
    for (i = 0; i < 10; i++)
        ui_fill(c, x + i * 9, y - 12, 7, 12, i < v ? BAR_ON : BAR_OFF);
}

/* an arrow either side of a value (the menus' font has none), pointing left (-1) or right,
 * its middle at x, beside a line of text at y */
static void arrow(UiCanvas *c, int x, int y, int dir, unsigned colour)
{
    int i;
    for (i = 0; i < 9; i++) {           /* (a triangle, a column at a time: narrow where it points) */
        int h = dir < 0 ? i : 8 - i;
        ui_fill(c, x - 4 + i, y - 7 - h, 1, 2 * h + 1, colour);
    }
}

static void draw_main(UiCanvas *c)
{
    static const char *const label[R_COUNT] = { "Resume", "Controls", "Graphics", "Music Volume",
                                                "Sound Volume", "Soundtrack", "Units", "Restart Race", "Quit Race",
                                                "Quit Game" };
    static const char *const track[3] = { "USA", "Japan", "PC" };
    int r, y = 112, n = 0, dy;
    for (r = 0; r < R_COUNT; r++)
        n += row_shown(r);
    dy = n > 10 ? 30 : 33;              /* (more than ten rows: closer, clear of the hint) */
    ui_text(c, PW / 2, 62, 40, UI_CENTRE, &UI_INK_TITLE, "PAUSED");
    for (r = 0; r < R_COUNT; r++) {
        const UiInk *ink;
        char v[24];
        int i;
        if (!row_shown(r))
            continue;
        hit(r, y - 6, dy / 2, r == R_MUSICVOL || r == R_SFXVOL ? HIT_VOLUME : HIT_CHOOSE);
        ink = r == s_row ? &UI_INK_CURSOR : &UI_INK_MENU;
        if (r == s_row)
            ui_fill(c, 72, y - 19, PW - 144, 26, CURSOR_BG);
        v[0] = 0;
        switch (r) {
        case R_SOUNDTRACK:
            for (i = 0; i < 3; i++)
                if (k_track[i] == rm_option(RM_OPT_MUSIC))
                    snprintf(v, sizeof v, "%s", track[i]);
            break;
        case R_UNITS: snprintf(v, sizeof v, "%s", rm_option(RM_OPT_UNITS) == RM_UNITS_MPH ? "mph" : "km/h"); break;
        }
        if (s_confirm == r)
            ui_text(c, PW / 2, y, 20, UI_CENTRE, ink,
                    r == R_RESTART ? "Really restart the race?" : r != R_QUITRACE ? "Really quit?" :
                    !net_race() ? "Really quit the race?" : g_rm_net.host ? "Really end everybody's race?" : "Really leave the game?");
        else if (r == R_RESUME || r == R_CONTROLS || r == R_GRAPHICS || r == R_RESTART || r == R_QUITRACE || r == R_QUITGAME)
            ui_text(c, PW / 2, y, 20, UI_CENTRE, ink,
                    r == R_QUITRACE && net_race() && !g_rm_net.host ? "Leave Game" : label[r]);
        else {
            ui_text(c, 96, y, 20, UI_LEFT, ink, label[r]);
            if (r == R_MUSICVOL || r == R_SFXVOL) {
                int val = rm_option(r == R_MUSICVOL ? RM_OPT_MUSICVOL : RM_OPT_SFXVOL);
                bar(c, VOL_X, y - 2, val);
                snprintf(v, sizeof v, "%d", val);
            }
            ui_text(c, PW - 96, y, 20, UI_RIGHT, ink, v);
        }
        y += dy;
    }
}

static void draw_graphics(UiCanvas *c)
{
    static const char *const label[G_COUNT] = { "Full Screen", "Show FPS", "FPS Cap", "HUD Size", "Anti-Aliasing",
                                                "Back" };
    int r, y = 128;
    ui_text(c, PW / 2, 62, 40, UI_CENTRE, &UI_INK_TITLE, "GRAPHICS");
    for (r = PHONE ? G_FPS : G_FULLSCREEN; r < G_COUNT; r++) {
        const UiInk *ink = r == s_grow ? &UI_INK_CURSOR : &UI_INK_MENU;
        char v[24];
        v[0] = 0;
        if (r == G_BACK)
            y += 12;
        hit(r, y - 6, 18, PHONE && (r == G_FPSCAP || r == G_HUDSIZE) ? HIT_STEP : HIT_CHOOSE);
        if (r == s_grow)
            ui_fill(c, 72, y - 19, PW - 144, 26, CURSOR_BG);
        switch (r) {
        case G_FULLSCREEN: snprintf(v, sizeof v, "%s", host_window_fullscreen_now() ? "On" : "Off"); break;
        case G_FPS: snprintf(v, sizeof v, "%s", rm_option(RM_OPT_FPS) ? "On" : "Off"); break;
        case G_FPSCAP:
            if (rm_option(RM_OPT_FPSCAP) > 0)
                snprintf(v, sizeof v, "%d", rm_option(RM_OPT_FPSCAP));
            else
                snprintf(v, sizeof v, "Off");
            break;
        case G_HUDSIZE: snprintf(v, sizeof v, "%d", rm_option(RM_OPT_HUDSIZE)); break;
        case G_AA: snprintf(v, sizeof v, "%s", rm_option(RM_OPT_AA) ? "On" : "Off"); break;
        }
        if (r == G_BACK)
            ui_text(c, PW / 2, y, 20, UI_CENTRE, ink, label[r]);
        else {
            ui_text(c, 96, y, 20, UI_LEFT, ink, label[r]);
            if (PHONE && (r == G_FPSCAP || r == G_HUDSIZE)) {   /* (tapped either side: down, up) */
                ui_text(c, STEP_X, y, 20, UI_CENTRE, ink, v);
                arrow(c, STEP_X - 44, y, -1, BAR_ON);
                arrow(c, STEP_X + 44, y, 1, BAR_ON);
            } else
                ui_text(c, PW - 96, y, 20, UI_RIGHT, ink, v);
        }
        y += 36;
    }
    ui_text(c, PW / 2, y + 16, 16, UI_CENTRE, &UI_INK_GREY, "HUD SIZE AND ANTI-ALIASING ARE THE RACES'");
}

static void draw_controls(UiCanvas *c)
{
    char buf[48], k[32], both[72];
    int i, y = 88, kx = PHONE ? 0 : 400, bx = PHONE ? 470 : 540;
    ui_text(c, PW / 2, 48, 40, UI_CENTRE, &UI_INK_TITLE, "CONTROLS");
    if (s_crow == C_PLAYER)
        ui_fill(c, 40, y - 19, PW - 80, 24, CURSOR_BG);
    hit(C_PLAYER, y - 6, 14, HIT_CHOOSE);
    snprintf(buf, sizeof buf, "Player %d", s_player + 1);
    ui_text(c, PW / 2, y, 20, UI_CENTRE, s_crow == C_PLAYER ? &UI_INK_CURSOR : &UI_INK_MENU, buf);
    if (s_crow == C_PLAYER) {
        arrow(c, PW / 2 - 90, y, -1, BAR_ON);
        arrow(c, PW / 2 + 90, y, 1, BAR_ON);
    }
    y += 30;
    if (!PHONE)
        ui_text(c, kx, y, 16, UI_CENTRE, &UI_INK_GREY, "KEY");
    ui_text(c, bx, y, 16, UI_CENTRE, &UI_INK_GREY, "BUTTON");
    y += 28;
    for (i = 0; i < NLISTED; i++) {
        int a = k_listed[i], cur = s_crow == i + 1, col;
        hit(i + 1, y - 6, 13, HIT_CHOOSE);
        for (col = PHONE ? 1 : 0; col < 2; col++) {
            int cx = col ? bx : kx, chosen = cur && (PHONE || s_ccol == col);
            const UiInk *ink = chosen ? &UI_INK_CURSOR : &UI_INK_WHITE;
            if (chosen)
                ui_fill(c, cx - 66, y - 17, 132, 23, CURSOR_BG);
            if (chosen && s_ask == col + 1)
                ui_text(c, cx, y, 18, UI_CENTRE, &UI_INK_CURSOR, "PRESS");
            else {
                int b = rm_bind(s_player, a, col ? RM_BIND_PAD : RM_BIND_KEY), t = col ? rm_pedal_trigger(s_player, a) : -1;
                const char *l = rm_bind_label(col ? RM_BIND_PAD : RM_BIND_KEY, b, k, sizeof k);
                if (t >= 0) {           /* the trigger that is its pedal too (controls.h) */
                    char tk[32];
                    snprintf(both, sizeof both, "%s / %s", l, rm_bind_label(RM_BIND_PAD, t, tk, sizeof tk));
                    if (b < 0)
                        l = rm_bind_label(RM_BIND_PAD, t, k, sizeof k);
                    else if (ui_text_width(18, both) <= 150)
                        l = both;
                }
                ui_text(c, cx, y, 18, UI_CENTRE, ink, l);
            }
        }
        ui_text(c, 72, y, 18, UI_LEFT, cur ? &UI_INK_CURSOR : &UI_INK_MENU, rm_action_name(a));
        y += 27;
    }
    y += 6;
    hit(C_DEFAULTS, y - 6, 11, HIT_CHOOSE);
    hit(C_BACK, y + 16, 11, HIT_CHOOSE);
    if (s_crow == C_DEFAULTS)
        ui_fill(c, 72, y - 17, PW - 144, 22, CURSOR_BG);
    ui_text(c, PW / 2, y, 18, UI_CENTRE, s_crow == C_DEFAULTS ? &UI_INK_CURSOR : &UI_INK_MENU, "Defaults");
    y += 22;
    if (s_crow == C_BACK)
        ui_fill(c, 72, y - 17, PW - 144, 22, CURSOR_BG);
    ui_text(c, PW / 2, y, 18, UI_CENTRE, s_crow == C_BACK ? &UI_INK_CURSOR : &UI_INK_MENU, "Back");
}

static void draw(void)
{
    UiCanvas c;
    char h[96];
    c.px = s_buf[s_bufi];
    c.w = PW;
    c.h = PH;
    s_nhit = 0;
    ui_clear(&c, 0);
    ui_fill(&c, 0, 0, PW, PH, BG);
    ui_frame(&c, 0, 0, PW, PH, 3, EDGE);
    if (s_page == P_MAIN)
        draw_main(&c);
    else if (s_page == P_GRAPHICS)
        draw_graphics(&c);
    else
        draw_controls(&c);
    hint(h, sizeof h);
    ui_text(&c, PW / 2, PH - 16, 16, UI_CENTRE, &UI_INK_GREY, h);
    rm_overlay_show(c.px, PW, PH);
    s_bufi ^= 1;
    s_dirty = 0;
}

/* ---- opening and shutting ---------------------------------------------------------------- */
static void open_screen(int where)
{
    int i;
    s_open = 1;
    s_where = where;
    s_page = P_MAIN;
    s_row = R_RESUME;
    s_confirm = -1;
    s_ask = 0;
    s_dirty = 1;
    for (i = 0; i < 2; i++) {           /* what opened it held back until let go */
        int ok;
        s_pad_prev[i] = pad_now(i, &ok);
        s_mask[i] = s_pad_prev[i];
    }
    host_mutex_lock(s_m);
    s_kh = s_kt = 0;
    s_tap = 0;
    host_mutex_unlock(s_m);
    if (where == RM_PAUSE_RACE)
        mux_pause_quiet(1);
    rm_overlay_owner_set(where);
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: pause: open (%s)\n", where == RM_PAUSE_RACE ? "race" : "menus");
    draw();
}

static void shut(void)
{
    int i;
    s_open = 0;
    rm_overlay_hide();
    for (i = 0; i < 2; i++)
        s_mask[i] |= s_pad_prev[i];     /* what shut it held back until let go */
    mux_pause_quiet(0);
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: pause: shut\n");
}

int rm_pause_open(void) { return s_open; }

/* the race under it is over (race_handoff.c) */
void rm_pause_shut(void)
{
    if (s_open)
        shut();
}

/* a check without a window or keys: RM_PAUSE_SCRIPT="N:K,rN:K,..." presses key K
   (a DirectInput code, hex) at the N-th frame of the menus (or, rN, of the
   races) that asks or that the screen runs there (rm_pause_poll and
   rm_pause_frame, counted together), as the window's key events would
   (rm_pause_event: Escape opens) */
static void script_tick(int where)
{
    static const char *e;
    static int looked;
    static long n[2];
    const char *p;
    if (!looked) {
        e = getenv("RM_PAUSE_SCRIPT");
        looked = 1;
    }
    if (!e)
        return;
    n[where]++;
    for (p = e; *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : p + strlen(p)) {
        long at;
        unsigned k;
        int race = *p == 'r';
        if (race != where)
            continue;
        if (sscanf(p + race, "%ld:%x", &at, &k) == 2 && at == n[where]) {
            host_event ev;
            memset(&ev, 0, sizeof ev);
            ev.type = HOST_EV_KEY;
            ev.scan = (int)k;
            ev.down = 1;
            if (getenv("RM_LOG"))
                fprintf(stderr, "remastered: pause: script key %02x at %s%ld\n", k, where ? "r" : "", n[where]);
            rm_pause_event(&ev);
        }
    }
}


int rm_pause_poll(int where)
{
    int i, ok;
    init_once();
    if (where == RM_PAUSE_MENUS)
        rm_net_step();                  /* the network's share of the menus' frame (rm_net.h) */
    script_tick(where == RM_PAUSE_RACE);
    for (i = 0; i < 2; i++) {           /* a controller's Menu, pressed */
        unsigned b = pad_now(i, &ok);
        s_mask[i] &= b;                 /* let go: the game sees it again */
        if (!s_open && b & ~s_pad_prev[i] & 1u << PAD_MENU)
            s_req = 1;
        s_pad_prev[i] = b;
    }
    if (s_unfocused && where == RM_PAUSE_RACE) {   /* only a race opens on it; the menus
                                                      hold themselves (tgr_paused) */
        s_unfocused = 0;
        if (!s_open && !(s_where = where, net_race()))   /* (a network race goes on: no use) */
            open_screen(where);
    }
    if (!s_open && s_req) {
        s_req = 0;
        open_screen(where);
    }
    return s_open;
}

/* Escape pressed and not yet answered: taken (a demo leaves on it instead of opening the screen) */
int rm_pause_take(void)
{
    int r;
    init_once();
    r = s_req;
    s_req = 0;
    return r;
}

int rm_pause_frame(void)
{
    unsigned now[2], edge[2];
    int i, ok, k, act, repeated = 0, tx, ty, tapped;
    if (!s_open)
        return 0;
    if (s_where == RM_PAUSE_MENUS)
        rm_net_step();
    script_tick(s_where == RM_PAUSE_RACE);
    for (i = 0; i < 2; i++) {
        now[i] = pad_now(i, &ok);
        edge[i] = now[i] & ~s_pad_prev[i];
        s_mask[i] &= now[i];
        s_pad_prev[i] = now[i];
        if (edge[i])
            s_pad_last = 1;
    }
    tapped = tap_pop(&tx, &ty);
    if (tapped)
        s_pad_last = 0;
    if (s_ask) {
        if (tapped) {                   /* never mind */
            s_ask = 0;
            s_dirty = 1;
        } else
            ask_frame(now, edge);
        if (s_dirty)
            draw();
        return s_open;
    }
    if (tapped) {
        s_dirty = 1;
        tap_input(tx, ty);
        if (!s_open)
            return 0;
    }
    for (;;) {                          /* the keys, then the controllers' presses */
        act = A_NONE;
        if ((k = key_pop()) >= 0) {
            act = key_act(k);
            s_pad_last = 0;
        } else {
            static const struct { int b, act; } k_pad[] = {
                { PAD_UP, A_UP }, { PAD_DOWN, A_DOWN }, { PAD_LEFT, A_LEFT }, { PAD_RIGHT, A_RIGHT },
                { PAD_A, A_OK }, { PAD_B, A_BACK }, { PAD_MENU, A_CLOSE }, { PAD_LB, A_PREV }, { PAD_RB, A_NEXT },
            };
            unsigned e = edge[0] | edge[1];
            unsigned j;
            for (j = 0; j < sizeof k_pad / sizeof k_pad[0]; j++)
                if (e & 1u << k_pad[j].b) {
                    act = k_pad[j].act;
                    edge[0] &= ~(1u << k_pad[j].b);
                    edge[1] &= ~(1u << k_pad[j].b);
                    break;
                }
            if (act == A_NONE && !repeated) {   /* a direction held repeats (looked at once a frame) */
                repeated = 1;
                unsigned held = now[0] | now[1], d = held & (0xFu << PAD_UP);
                static const int dir_act[4] = { A_UP, A_RIGHT, A_DOWN, A_LEFT };
                for (i = 0; i < 4; i++)
                    if (d & 1u << (PAD_UP + i)) {
                        uint64_t t = host_ticks_ns();
                        if (s_stick_dir != i + 1) {
                            s_stick_dir = i + 1;
                            s_stick_next = t + REPEAT_FIRST;
                        } else if (t >= s_stick_next) {
                            s_stick_next = t + REPEAT_NEXT;
                            act = dir_act[i];
                        }
                        break;
                    }
                if (!d)
                    s_stick_dir = 0;
            }
            if (act == A_NONE)
                break;
        }
        if (act == A_NONE)
            continue;
        s_dirty = 1;
        if (act == A_CLOSE) {
            shut();
            return 0;
        }
        if (s_page == P_MAIN)
            main_input(act);
        else if (s_page == P_GRAPHICS)
            graphics_input(act);
        else
            controls_input(act);
        if (!s_open)
            return 0;
        if (s_ask)
            break;
    }
    {   /* full screen changed by the system's own keys: kept as the player left it */
        static int was = -1;
        int fs = host_window_fullscreen_now();
        if (!PHONE && fs != was) {
            was = fs;
            s_dirty = 1;
        }
    }
    if (s_dirty)
        draw();
    return s_open;
}
