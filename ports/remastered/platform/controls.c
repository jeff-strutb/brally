/* controls.c: the two players' controls (controls.h).  Kept as text in the
 * app's save folder, "controls.cfg": "p<player> <action> key <code>" and
 * "... pad <code>" a line; a missing file or line is the default:
 *
 *   player 1  keys: Z accelerates, X brakes, C reverses, the arrows steer,
 *             W and Q change gear (R and L), I changes the view (C-up),
 *             Backspace puts the car back on the road (Reset Car), Left Shift
 *             sounds the horn (the PC game's own horn key); one key an action
 *   menus     not the bindings (rm_player_menu): Return chooses (A),
 *             Backspace goes back (B), the arrows move; on a pad the bottom
 *             face button (Xbox A, PlayStation cross) chooses, the right one
 *             (B, circle) goes back, the d-pad and stick move.  Escape and the
 *             pad's Menu button open the pause screen anywhere (pause.c)
 *   player 2  keys: A accelerates, S brakes, D reverses, F and H steer, R and E
 *             change gear, V the view, Y resets the car, G the horn
 *   both      pad: A accelerates, B brakes, X reverses, the d-pad steers, RB
 *             and LB change gear, Y the view, View resets the car, the left
 *             stick pressed in sounds the horn (the
 *             iPhone's touch controls send A, B and X: accelerator, brake,
 *             reverse); the triggers are pedals, the right one the
 *             accelerator's and the left one the brake's, by how far they are
 *             pressed (rm_player_pedals)
 *
 * The file starts "version 3"; one without it holds older defaults (X
 * accelerating and choosing, Z braking and going back) and is set aside for
 * these. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "controls.h"

static const char *const k_act[RM_ACT_COUNT] = {
    "Accelerate", "Brake", "Reverse", "Steer Left", "Steer Right", "Gear Up", "Gear Down",
    "Change View", "Up", "Down", "Start", "Z", "C Down", "C Left", "C Right", "Reset Car", "Horn",
};
static const char *const k_tag[RM_ACT_COUNT] = {
    "accel", "brake", "reverse", "left", "right", "gearup", "geardown", "view",
    "up", "down", "start", "z", "cdown", "cleft", "cright", "reset", "horn",
};
static const unsigned char k_key_def[2][RM_ACT_COUNT] = {
    /*  Z     X     C     <     >     W     Q     I   (up, down, start, Z, C: none)   Bksp  LShift */
    { 0x2C, 0x2D, 0x2E, 0xCB, 0xCD, 0x11, 0x10, 0x17, 0, 0, 0, 0, 0, 0, 0, 0x0E, 0x2A },
    /*  A     S     D     F     H     R     E     V                                  Y     G */
    { 0x1E, 0x1F, 0x20, 0x21, 0x23, 0x13, 0x12, 0x2F, 0, 0, 0, 0, 0, 0, 0, 0x15, 0x22 },
};
static const signed char k_pad_def[RM_ACT_COUNT] = { 0, 1, 2, 15, 13, 5, 4, 3, -1, -1, -1, -1, -1, -1, -1, 6, 8 };

/* the actions a player sets (the pause screen lists these): what the car does.
   Up, Down, Start, Z and the C buttons are bound to nothing and take nothing:
   the menus move and choose by their own keys (rm_player_menu), the pause
   screen opens by its own, and in Top Gear Rally's menus Z only repeats A and
   the C buttons, the paint shop's d-pad and the car select's colour, are the
   first player's right stick (platform/os/si.c) */
int rm_action_settable(int act)
{
    return act == RM_ACT_ACCEL || act == RM_ACT_BRAKE || act == RM_ACT_REVERSE || act == RM_ACT_LEFT ||
           act == RM_ACT_RIGHT || act == RM_ACT_GEAR_UP || act == RM_ACT_GEAR_DOWN || act == RM_ACT_VIEW ||
           act == RM_ACT_RESET || act == RM_ACT_HORN;
}

static int s_key[2][RM_ACT_COUNT], s_pad[2][RM_ACT_COUNT];
static int s_loaded;

const char *rm_action_name(int act) { return act >= 0 && act < RM_ACT_COUNT ? k_act[act] : ""; }

void rm_bind_defaults(int player)
{
    int a;
    if (player < 0 || player > 1)
        return;
    for (a = 0; a < RM_ACT_COUNT; a++) {
        s_key[player][a] = k_key_def[player][a];
        s_pad[player][a] = k_pad_def[a];
    }
}

static void save(void);

void rm_bind_reset(int player)
{
    if (!s_loaded)
        rm_controls_load();
    rm_bind_defaults(player);
    save();
}

static void path(char *out, size_t n) { snprintf(out, n, "%s/controls.cfg", host_save_dir()); }

static void save(void)
{
    char p[1100];
    FILE *f;
    int pl, a;
    path(p, sizeof p);
    if (!(f = fopen(p, "w")))
        return;
    fprintf(f, "version 3\n");
    for (pl = 0; pl < 2; pl++)
        for (a = 0; a < RM_ACT_COUNT; a++) {
            fprintf(f, "p%d %s key %d\n", pl + 1, k_tag[a], s_key[pl][a]);
            fprintf(f, "p%d %s pad %d\n", pl + 1, k_tag[a], s_pad[pl][a]);
        }
    fclose(f);
}

void rm_controls_load(void)
{
    char p[1100], line[128], tag[32], kind[8];
    FILE *f;
    int pl, a, v, ours = 0, b;
    unsigned char seen[2][RM_ACT_COUNT][2];   /* the file's lines: player, action, key or pad */
    memset(seen, 0, sizeof seen);
    rm_bind_defaults(0);
    rm_bind_defaults(1);
    s_loaded = 1;
    path(p, sizeof p);
    if (!(f = fopen(p, "r")))
        return;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "version 3", 9))
            ours = 1;
        if (!ours || sscanf(line, "p%d %31s %7s %d", &pl, tag, kind, &v) != 4 || pl < 1 || pl > 2)
            continue;
        for (a = 0; a < RM_ACT_COUNT; a++)
            if (!strcmp(tag, k_tag[a]) && rm_action_settable(a)) {
                if (!strcmp(kind, "key") && v >= 0 && v < 256)
                    s_key[pl - 1][a] = v, seen[pl - 1][a][0] = 1;
                else if (!strcmp(kind, "pad") && v >= -1 && v < 16)
                    s_pad[pl - 1][a] = v, seen[pl - 1][a][1] = 1;
            }
    }
    fclose(f);
    /* an action newer than the file (Reset Car, Horn) keeps its default only where the
       file has not given that key or button to another */
    for (pl = 0; ours && pl < 2; pl++)
        for (a = 0; a < RM_ACT_COUNT; a++)
            for (b = 0; b < RM_ACT_COUNT; b++) {
                if (b == a)
                    continue;
                if (!seen[pl][a][0] && seen[pl][b][0] && s_key[pl][a] && s_key[pl][b] == s_key[pl][a])
                    s_key[pl][a] = 0;
                if (!seen[pl][a][1] && seen[pl][b][1] && s_pad[pl][a] >= 0 && s_pad[pl][b] == s_pad[pl][a])
                    s_pad[pl][a] = -1;
            }
    if (!ours)
        save();                         /* the first controls: these from now on */
}

int rm_bind(int player, int act, int kind)
{
    if (!s_loaded)
        rm_controls_load();
    if (player < 0 || player > 1 || act < 0 || act >= RM_ACT_COUNT)
        return kind == RM_BIND_KEY ? 0 : -1;
    return kind == RM_BIND_KEY ? s_key[player][act] : s_pad[player][act];
}

void rm_bind_set(int player, int act, int kind, int code)
{
    int (*t)[RM_ACT_COUNT] = kind == RM_BIND_KEY ? s_key : s_pad;
    int a;
    if (!s_loaded)
        rm_controls_load();
    if (player < 0 || player > 1 || act < 0 || act >= RM_ACT_COUNT || !rm_action_settable(act))
        return;
    for (a = 0; a < RM_ACT_COUNT; a++)       /* one action a key or button */
        if (a != act && t[player][a] == code)
            t[player][a] = kind == RM_BIND_KEY ? 0 : -1;
    t[player][act] = code;
    save();
    if (getenv("RM_LOG"))
        fprintf(stderr, "remastered: player %d %s %s %d\n", player + 1, k_tag[act],
                kind == RM_BIND_KEY ? "key" : "pad", code);
}

/* ---- names ------------------------------------------------------------------------ */
static const struct { unsigned char dik; const char *name; } k_keys[] = {
    { 0x01, "ESCAPE" }, { 0x0E, "BACKSPACE" }, { 0x0F, "TAB" }, { 0x1C, "RETURN" }, { 0x1D, "LEFT CTRL" },
    { 0x2A, "LEFT SHIFT" }, { 0x36, "RIGHT SHIFT" }, { 0x38, "LEFT ALT" }, { 0x39, "SPACE" },
    { 0x9C, "PAD ENTER" }, { 0x9D, "RIGHT CTRL" }, { 0xB8, "RIGHT ALT" }, { 0xC7, "HOME" },
    { 0xC8, "UP ARROW" }, { 0xC9, "PAGE UP" }, { 0xCB, "LEFT ARROW" }, { 0xCD, "RIGHT ARROW" },
    { 0xCF, "END" }, { 0xD0, "DOWN ARROW" }, { 0xD1, "PAGE DOWN" }, { 0xD2, "INSERT" }, { 0xD3, "DELETE" },
    { 0x0C, "-" }, { 0x0D, "=" }, { 0x1A, "[" }, { 0x1B, "]" }, { 0x27, ";" }, { 0x28, "'" }, { 0x29, "`" },
    { 0x2B, "\\" }, { 0x33, "," }, { 0x34, "." }, { 0x35, "/" },
};
static const char k_row1[] = "1234567890", k_rowq[] = "QWERTYUIOP", k_rowa[] = "ASDFGHJKL", k_rowz[] = "ZXCVBNM";
static const char *const k_pads[16] = {
    "PAD A", "PAD B", "PAD X", "PAD Y", "PAD LB", "PAD RB", "PAD VIEW", "PAD MENU", "PAD L3", "PAD R3",
    "PAD LT", "PAD RT", "PAD UP", "PAD RIGHT", "PAD DOWN", "PAD LEFT",
};

const char *rm_bind_label(int kind, int code, char *buf, int n)
{
    unsigned i;
    if (kind == RM_BIND_PAD)
        snprintf(buf, (size_t)n, "%s", code >= 0 && code < 16 ? k_pads[code] : "-");
    else if (code >= 0x02 && code <= 0x0B)
        snprintf(buf, (size_t)n, "%c", k_row1[code - 0x02]);
    else if (code >= 0x10 && code <= 0x19)
        snprintf(buf, (size_t)n, "%c", k_rowq[code - 0x10]);
    else if (code >= 0x1E && code <= 0x26)
        snprintf(buf, (size_t)n, "%c", k_rowa[code - 0x1E]);
    else if (code >= 0x2C && code <= 0x32)
        snprintf(buf, (size_t)n, "%c", k_rowz[code - 0x2C]);
    else if (code >= 0x3B && code <= 0x44)
        snprintf(buf, (size_t)n, "F%d", code - 0x3A);
    else {
        snprintf(buf, (size_t)n, code ? "KEY %d" : "-", code);
        for (i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
            if (k_keys[i].dik == code)
                snprintf(buf, (size_t)n, "%s", k_keys[i].name);
    }
    return buf;
}

/* ---- reading ------------------------------------------------------------------------ */
static int held(int player, int act, const unsigned char *dik, const host_pad *pad)
{
    int k = rm_bind(player, act, RM_BIND_KEY), b = rm_bind(player, act, RM_BIND_PAD);
    return (dik && k > 0 && dik[k]) || (pad && b >= 0 && (pad->buttons >> b) & 1);
}

static int stick(float v)                    /* -1..1 to the pad's -80..80, past a dead zone */
{
    const float dz = 0.08f;
    if (v > -dz && v < dz)
        return 0;
    v = v > 0 ? (v - dz) / (1 - dz) : (v + dz) / (1 - dz);
    if (v > 1)
        v = 1;
    if (v < -1)
        v = -1;
    return (int)(v * 80.0f);
}

/* ---- the pedals (controls.h) ---- */
#define PAD_LT 10
#define PAD_RT 11

int rm_pedal_trigger(int player, int act)
{
    int t = act == RM_ACT_ACCEL ? PAD_RT : act == RM_ACT_BRAKE ? PAD_LT : -1, a;
    for (a = 0; a < RM_ACT_COUNT && t >= 0; a++)
        if (rm_bind(player, a, RM_BIND_PAD) == t)
            return -1;                       /* (given to an action: that action's alone) */
    return t;
}

/* a trigger, past what a resting finger does and full a little before its end */
static float trigger(const host_pad *pad, int which)
{
    const float lo = 0.06f, hi = 0.94f;
    float v = !pad ? 0.0f : which == PAD_LT ? pad->lt : which == PAD_RT ? pad->rt : 0.0f;
    v = (v - lo) / (hi - lo);
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static float pedal(int player, int act, const unsigned char *dik, const host_pad *pad)
{
    int k = rm_bind(player, act, RM_BIND_KEY), b = rm_bind(player, act, RM_BIND_PAD), t;
    if (dik && k > 0 && dik[k])
        return 1.0f;
    if (b == PAD_LT || b == PAD_RT)
        return trigger(pad, b);
    if (pad && b >= 0 && (pad->buttons >> b) & 1)
        return 1.0f;
    t = rm_pedal_trigger(player, act);
    return t >= 0 ? trigger(pad, t) : 0.0f;
}

void rm_player_pedals(int player, const unsigned char *dik, const host_pad *pad, float *gas, float *brake)
{
    *gas = pedal(player, RM_ACT_ACCEL, dik, pad);
    *brake = pedal(player, RM_ACT_BRAKE, dik, pad);
}

void rm_player_drive(int player, const unsigned char *dik, const host_pad *pad, unsigned short *buttons,
                     int *sx, int *sy)
{
    unsigned short b = 0;
    int x = pad ? stick(pad->x) : 0, y = 0;
    float gas, brake;
    rm_player_pedals(player, dik, pad, &gas, &brake);
    if (gas > 0.0f)
        b |= RM_N64_A | RM_N64_DU;
    if (held(player, RM_ACT_REVERSE, dik, pad)) {
        b |= RM_N64_A | RM_N64_DD;
        y = -80;
    }
    if (brake > 0.0f)
        b |= RM_N64_B;
    if (held(player, RM_ACT_LEFT, dik, pad)) {
        b |= RM_N64_DL;
        x = -80;
    }
    if (held(player, RM_ACT_RIGHT, dik, pad)) {
        b |= RM_N64_DR;
        x = (b & RM_N64_DL) ? 0 : 80;
    }
    if (held(player, RM_ACT_GEAR_UP, dik, pad))
        b |= RM_N64_R;
    if (held(player, RM_ACT_GEAR_DOWN, dik, pad))
        b |= RM_N64_L;
    if (held(player, RM_ACT_VIEW, dik, pad))
        b |= RM_N64_CU;
    *buttons = b;
    *sx = x;
    *sy = y;
}

unsigned rm_player_actions(int player, const unsigned char *dik, const host_pad *pad)
{
    unsigned m = 0;
    int a, x = pad ? stick(pad->x) : 0;
    for (a = 0; a < RM_ACT_COUNT; a++)
        if (held(player, a, dik, pad) ||
            ((a == RM_ACT_ACCEL || a == RM_ACT_BRAKE) && pedal(player, a, dik, pad) > 0.5f))
            m |= 1u << a;
    if (x >= 60)
        m |= 1u << RM_ACT_RIGHT;
    if (x <= -60)
        m |= 1u << RM_ACT_LEFT;
    return m;
}

/* the menus' own keys and pad buttons, never the bindings: the first player's
 * Return chooses (A), Backspace goes back (B), the arrows move; any player's
 * controller: the bottom face button chooses, the right one goes back, the
 * d-pad and the stick move.  A second player without a controller moves with
 * their steering keys and Gear Up and Down, chooses with Accelerate and goes
 * back with Brake (the arrows, Return and Backspace are the first's) */
#define MENU_KEY_A 0x1C                 /* Return */
#define MENU_KEY_A2 0x9C                /* the keypad's Enter */
#define MENU_KEY_B 0x0E                 /* Backspace */
#define MENU_PAD_A 0                    /* the bottom face button */
#define MENU_PAD_B 1                    /* the right one */
#define PAD_UP 12
#define PAD_RIGHT 13
#define PAD_DOWN 14
#define PAD_LEFT 15

void rm_player_menu(int player, const unsigned char *dik, const host_pad *pad, unsigned short *buttons,
                    int *sx, int *sy)
{
    unsigned short b = 0;
    int x = pad ? stick(pad->x) : 0, y = pad ? -stick(pad->y) : 0;
    unsigned pb = pad ? pad->buttons : 0;
    int l, r, u, d, ok, back;
    if (player == 0) {
        l = dik && dik[0xCB];
        r = dik && dik[0xCD];
        u = dik && dik[0xC8];
        d = dik && dik[0xD0];
        ok = dik && (dik[MENU_KEY_A] || dik[MENU_KEY_A2]);
        back = dik && dik[MENU_KEY_B];
    } else {
        int pk = (int)!!pad;            /* (with a controller, the keys are not this player's way) */
        l = !pk && held(player, RM_ACT_LEFT, dik, NULL);
        r = !pk && held(player, RM_ACT_RIGHT, dik, NULL);
        u = !pk && held(player, RM_ACT_GEAR_UP, dik, NULL);
        d = !pk && held(player, RM_ACT_GEAR_DOWN, dik, NULL);
        ok = !pk && held(player, RM_ACT_ACCEL, dik, NULL);
        back = !pk && held(player, RM_ACT_BRAKE, dik, NULL);
    }
    if (l || pb >> PAD_LEFT & 1)
        x = -80;
    if (r || pb >> PAD_RIGHT & 1)
        x = 80;
    if (u || pb >> PAD_UP & 1)
        y = 80;
    if (d || pb >> PAD_DOWN & 1)
        y = -80;
    if (ok || pb >> MENU_PAD_A & 1)
        b |= RM_N64_A;
    if (back || pb >> MENU_PAD_B & 1)
        b |= RM_N64_B;
    *buttons = b;
    *sx = x;
    *sy = y;
}

/* ---- the players' controllers on screen (controls.h) ------------------------------ */
/* the host's name for pad i as host_pad_read_n counts them (host/macos, host/windows,
 * host/linux, host/null, the iPhone app's): 1 and its name, 0 when there is none */
int host_pad_name_n(int i, char *buf, int n);

/* the host's name for pad i, upper case and cut to fit after "PLAYER n: " */
static int pad_name(int i, char *out, int n)
{
    char raw[64];
    int k;
    if (!host_pad_name_n(i, raw, sizeof raw) || !raw[0])
        return 0;
    for (k = 0; raw[k] && k < n - 1; k++)
        out[k] = (raw[k] >= 'a' && raw[k] <= 'z') ? (char)(raw[k] - 32)
                 : (raw[k] >= 0x20 && raw[k] < 0x7F) ? raw[k] : ' ';
    out[k] = 0;
    return 1;
}

int rm_pad_banner(char line[2][48])
{
    static host_mutex *m;
    static char shown[2][48];
    static int nshown = -1;            /* (none yet) */
    static uint64_t first, looked, until;
    uint64_t now = host_ticks_ns() / 1000000u;
    int n;
    if (!m)
        m = host_mutex_new();         /* (the first caller is the window's thread, alone) */
    host_mutex_lock(m);
    if (nshown < 0 || now - looked >= 250) {   /* the pads looked at four times a second */
        char p1[30], p2[30], l[2][48];
        int k = 0;
        if (nshown < 0)
            first = now;
        looked = now;
        snprintf(l[0], sizeof l[0], "PLAYER 1: %s", pad_name(0, p1, sizeof p1) ? p1 : "KEYBOARD");
        k = 1;
        if (pad_name(1, p2, sizeof p2)) {
            snprintf(l[1], sizeof l[1], "PLAYER 2: %s", p2);
            k = 2;
        }
        if (k != nshown || strcmp(l[0], shown[0]) || (k == 2 && strcmp(l[1], shown[1]))) {
            memcpy(shown, l, sizeof shown);
            nshown = k;
            /* the pads there at start-up are not news: the systems name
               them over the first moments (the Mac's as it finishes
               launching), so only a change after RM_PAD_SETTLE_MS shows */
            if (now - first >= RM_PAD_SETTLE_MS)
                until = now + RM_PAD_BANNER_MS;
            if (getenv("RM_LOG"))      /* (a check: each change, and when its lines go) */
                fprintf(stderr, "remastered: controllers at %llu ms: %s%s%s\n", (unsigned long long)now, l[0],
                        k == 2 ? "; " : "", k == 2 ? l[1] : "");
        }
    }
    n = now < until ? nshown : 0;
    {
        static int was;
        if (was && !n && getenv("RM_LOG"))
            fprintf(stderr, "remastered: controllers hidden at %llu ms\n", (unsigned long long)now);
        was = n;
    }
    if (n)
        memcpy(line, shown, sizeof shown);
    host_mutex_unlock(m);
    return n;
}
