/* main.c: the release builder's Windows front end (Win32, common controls 6).
 * It builds Boss Rally, Top Gear Rally or Top Gear Rally Remastered for
 * Windows, and Remastered for Android too.
 *
 *   1 which game, and for Remastered what to build for: Windows, or Android on
 *     ARM or x86-64 (a signed .apk)
 *   2 the player's own dumps the game needs (the Top Gear Rally ROM, the Boss
 *     Rally BIN and cue), checked by MD5, and the folder to build into; a dump
 *     that does not match builds only after a warning the player accepts
 *   3 the build (core/build.c), with progress
 *   4 the result: the game's folder or the .apk, or the error that stopped it
 *
 * The game executables, the Android packages and the icon are plain files in the games folder
 * beside it.
 *
 * Arguments fill in the choices for a scripted run, and --build starts it:
 *   --game br|tgr|remastered  --target windows|android|android-x86_64  --dest DIR  --bin FILE  --cue FILE  --rom FILE  --build */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <string.h>
#include "rb.h"


#define WM_RB_PROGRESS (WM_APP + 1)
#define WM_RB_CHECKED  (WM_APP + 2)
#define WM_RB_DONE     (WM_APP + 3)

enum { ID_DEST = 100, ID_NEXT, ID_BACK, ID_BUILD, ID_CANCEL, ID_SHOW, ID_PLAY, ID_DONE,
       ID_PICK_BIN, ID_PICK_CUE, ID_PICK_ROM, ID_PICK_ROMJPN, ID_GAME,
       ID_TARGET = ID_GAME + 8 };                      /* ID_GAME + each game, ID_TARGET + each target */
enum { K_BIN, K_CUE, K_ROM, K_ROMJPN, K_N };   /* K_ROMJPN: Remastered's Japan ROM */
#define BOTTOM 572                       /* the buttons' row (Remastered: four dumps above it) */

static HWND s_wnd, s_bar, s_status, s_build, s_errtext;
static HWND s_rowtext[K_N];
static HFONT s_font, s_bold, s_title, s_mono;
static HWND s_ctl[64];
static int s_nctl, s_page, s_game = RB_REMASTERED;
static int s_target = RB_WINDOWS;       /* Remastered's; the other two are built for Windows (target()) */
static wchar_t s_dest[MAX_PATH];
static int s_dest_chosen;               /* else the target's own: Documents\\Games, or the desktop for an .apk */
static wchar_t s_file[K_N][MAX_PATH];
static int s_ok[K_N], s_checking;
/* each file's check, made once when it is chosen and kept: 0 none (or named on the command line), 1 running, 2 done */
static int s_state[K_N];
static rb_check s_res[K_N];
static int s_region = -1;              /* the Top Gear Rally ROM's cartridge (rb_check) */
static volatile int s_cancel;
static wchar_t s_status_text[256];
static double s_fraction;
static char s_err[1024], s_out[2048];
static int s_result;
static int s_unchecked;                 /* building from dumps that do not match, the player's choice */

/* ---- UTF-8 <-> UTF-16 -------------------------------------------------------------------- */
static void to8(const wchar_t *w, char *out, int n) { WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL); }
static void to16(const char *s, wchar_t *out, int n) { MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n); }

static int target(void) { return s_game == RB_REMASTERED ? s_target : RB_WINDOWS; }

/* the folder to build into, unless the player chose one */
static void own_dest(void)
{
    int apk = rb_is_android(target());
    PWSTR p;
    if (!s_dest_chosen && SUCCEEDED(SHGetKnownFolderPath(apk ? &FOLDERID_Desktop : &FOLDERID_Documents, 0, NULL, &p))) {
        swprintf(s_dest, MAX_PATH, apk ? L"%ls" : L"%ls\\Games", p);
        CoTaskMemFree(p);
    }
}

/* the pieces in the games folder: each game (drawn with Direct3D 12, or 11
 * on a PC without it: the game picks when it starts) and Remastered's icon */
int rb_host_payload(const char *name, char *path, size_t n, char *err, size_t errlen)
{
    wchar_t src[MAX_PATH], *s;
    GetModuleFileNameW(NULL, src, MAX_PATH);
    if ((s = wcsrchr(src, L'\\')) != NULL)
        *s = 0;
    if (!strcmp(name, "remastered") || !strcmp(name, "brally64") || !strcmp(name, "tgrally") ||
        !strcmp(name, "tgrally-eur") || !strcmp(name, "tgrally-jpn"))
        swprintf(src + wcslen(src), MAX_PATH - wcslen(src), L"\\games\\%hs.exe", name);
    else if (!strncmp(name, "android-", 8))
        swprintf(src + wcslen(src), MAX_PATH - wcslen(src), L"\\games\\%hs.apk", name);
    else if (!strcmp(name, "icon"))
        swprintf(src + wcslen(src), MAX_PATH - wcslen(src), L"\\games\\icon.ico");
    else
        src[0] = 0;
    if (!src[0] || GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) {
        snprintf(err, errlen, "the builder's games folder is missing a file (%s); unzip the whole download and run the "
                 "builder from that folder", name);
        return 0;
    }
    to8(src, path, (int)n);
    return 1;
}

/* ---- layout ----------------------------------------------------------------------------------- */
static int dpi(int v) { return MulDiv(v, (int)GetDpiForWindow(s_wnd), 96); }

static void clear_page(void)
{
    int i;
    for (i = 0; i < s_nctl; i++)
        DestroyWindow(s_ctl[i]);
    s_nctl = 0;
    s_bar = s_status = s_build = s_errtext = NULL;
    memset(s_rowtext, 0, sizeof s_rowtext);
}

static HWND add(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id, HFONT font)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, dpi(x), dpi(y), dpi(w), dpi(h), s_wnd,
                             (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    if (s_nctl < 64)
        s_ctl[s_nctl++] = c;
    return c;
}

static HWND text(const wchar_t *s, int x, int y, int w, int h, HFONT f) { return add(L"STATIC", s, SS_LEFT | SS_NOPREFIX, x, y, w, h, 0, f); }
static HWND button(const wchar_t *s, int x, int y, int w, int id, int def)
{
    return add(L"BUTTON", s, WS_TABSTOP | (def ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON), x, y, w, 28, id, s_font);
}

/* ---- pages --------------------------------------------------------------------------------- */
static void page_game(void)
{
    static const wchar_t *const what[] = {
        L"The 1999 PC game, from your retail CD (BIN/CUE), with its CD soundtrack.",
        L"The 1997 Nintendo 64 game, from your cartridge ROM: USA, Europe or Japan.",
        L"Top Gear Rally's menus (the USA's and Japan's) with Boss Rally's engine running the races. "
        L"For Windows or Android.",
    };
    int g;
    s_page = 1;
    clear_page();
    text(L"Rally Builder", 24, 20, 540, 32, s_title);
    text(L"Rally Builder makes a native build of a game from your own copy of it. Choose the game.",
         24, 60, 540, 40, s_font);
    for (g = RB_BOSS_RALLY; g <= RB_REMASTERED; g++) {
        wchar_t name[64];
        HWND r;
        to16(rb_game_name(g), name, 64);
        r = add(L"BUTTON", name, WS_TABSTOP | BS_AUTORADIOBUTTON | (g == RB_BOSS_RALLY ? WS_GROUP : 0),
                24, 112 + g * 72, 540, 24, ID_GAME + g, s_bold);
        SendMessageW(r, BM_SETCHECK, g == s_game ? BST_CHECKED : BST_UNCHECKED, 0);
        text(what[g], 44, 138 + g * 72, 520, 36, s_font);
    }
    button(L"Continue", 464, BOTTOM, 100, ID_NEXT, 1);
}

/* what to build for (Remastered) */
static void page_target(void)
{
    static const int k[] = { RB_WINDOWS, RB_ANDROID, RB_ANDROID_X86 };
    static const wchar_t *const name[] = { L"Windows", L"Android, ARM (an .apk)", L"Android, x86-64 (an .apk)" };
    wchar_t t[256];
    int i;
    s_page = 5;
    clear_page();
    to16("Build " RB_PRODUCT, t, 256);
    text(t, 24, 20, 540, 32, s_title);
    text(L"Top Gear Rally Remastered is Top Gear Rally's menus, with Boss Rally's engine running the races. Choose what to "
         L"build it for.", 24, 60, 540, 40, s_font);
    for (i = 0; i < 3; i++) {
        HWND r = add(L"BUTTON", name[i], WS_TABSTOP | BS_AUTORADIOBUTTON | (i == 0 ? WS_GROUP : 0),
                     24, 112 + i * 72, 540, 24, ID_TARGET + k[i], s_bold);
        SendMessageW(r, BM_SETCHECK, k[i] == s_target ? BST_CHECKED : BST_UNCHECKED, 0);
        to16(rb_is_android(k[i]) ? rb_android_what(k[i]) : "A folder with the game in it, for 64-bit Windows 10 or later.", t, 256);
        text(t, 44, 138 + i * 72, 520, 36, s_font);
    }
    button(L"Back", 352, BOTTOM, 100, ID_BACK, 0);
    button(L"Continue", 464, BOTTOM, 100, ID_NEXT, 1);
}

/* the dumps this game needs */
static int needed(int k)
{
    return k == K_ROM ? rb_needs_rom(s_game) : k == K_ROMJPN ? rb_needs_rom_jpn(s_game) : rb_needs_disc(s_game);
}

/* the chosen dumps that do not match, by name, one a line (n: how many) */
static int mismatched(wchar_t *out, int len, const wchar_t *sep)
{
    int k, n = 0;
    out[0] = 0;
    for (k = 0; k < K_N; k++)
        if (needed(k) && !s_ok[k]) {
            const wchar_t *name = wcsrchr(s_file[k], L'\\') ? wcsrchr(s_file[k], L'\\') + 1 : s_file[k];
            if (n++)
                wcsncat(out, sep, len - wcslen(out) - 1);
            wcsncat(out, name, len - wcslen(out) - 1);
        }
    return n;
}

static void update_build(void)
{
    int ok = 1, k;
    for (k = 0; k < K_N; k++)
        if (needed(k) && !s_file[k][0])
            ok = 0;                     /* (matching or not: a mismatch asks before it builds) */
    if (s_build)
        EnableWindow(s_build, ok && !s_checking);
}

static void row(int k, const wchar_t *title, const char *md5, int y, int id)
{
    wchar_t e[128];
    swprintf(e, 128, L"Expected MD5  %hs", md5);   /* (Top Gear Rally: any of its three, by name) */
    text(title, 24, y, 300, 22, s_bold);
    button(L"Choose...", 464, y - 3, 100, id, 0);
    text(e, 24, y + 22, 540, 18, s_mono);
    s_rowtext[k] = text(L"No file chosen", 24, y + 40, 540, 50, s_mono);
}

/* a row's line from its kept check: never hashes anything */
static void show_row(int k)
{
    wchar_t t[1024];
    const wchar_t *name = wcsrchr(s_file[k], L'\\') ? wcsrchr(s_file[k], L'\\') + 1 : s_file[k];
    rb_check c = s_res[k];
    if (s_state[k] == 2) {
        /* Remastered's rows want one cartridge each: the USA's, Japan's (the game may have changed since) */
        int want = k == K_ROMJPN ? RB_JAPAN : k == K_ROM && s_game == RB_REMASTERED ? RB_USA : -1;
        if (c.ok && want >= 0 && c.region != want) {
            snprintf(c.note, sizeof c.note, "This is Top Gear Rally (%s); this one is Top Gear Rally (%s).",
                     rb_region_name(c.region), rb_region_name(want));
            c.ok = 0;
        }
        s_ok[k] = c.ok;
    }
    if (!s_rowtext[k] || !s_file[k][0])
        return;
    if (s_state[k] == 1) {
        swprintf(t, 1024, L"%ls: checking...", name);
    } else if (s_state[k] == 2) {
        swprintf(t, 1024, L"%ls\r\nYour file's MD5  %hs  %ls%ls%hs", name, c.md5,
                 c.ok ? L"\x2713 matches" : L"\x2717 does not match", c.note[0] ? L"\r\n" : L"", c.note);
    } else {
        swprintf(t, 1024, L"%ls", name);
    }
    SetWindowTextW(s_rowtext[k], t);
    InvalidateRect(s_rowtext[k], NULL, TRUE);
}

static void start_check(int k, const wchar_t *path);

static void page_dumps(void)
{
    int y = 120, k;
    s_page = 2;
    own_dest();
    clear_page();
    if (s_game == RB_REMASTERED) {
        text(L"Your copies of the games", 24, 20, 540, 32, s_title);
        text(L"The games' data is copyrighted, so the builder cannot include it. Provide ROMs of the Top Gear Rally (USA) "
             L"and Top Gear Rally (Japan) cartridges (.z64, .v64 or .n64), and a BIN/CUE image of the retail Boss Rally CD "
             L"(choose the .bin and the .cue each).", 24, 58, 540, 56, s_font);
    } else if (s_game == RB_BOSS_RALLY) {
        text(L"Your copy of the game", 24, 20, 540, 32, s_title);
        text(L"The game's data is copyrighted, so the builder cannot include it. Provide a BIN/CUE image of the retail "
             L"Boss Rally CD (choose the .bin and the .cue each).", 24, 58, 540, 56, s_font);
    } else {
        text(L"Your copy of the game", 24, 20, 540, 32, s_title);
        text(L"The game's data is copyrighted, so the builder cannot include it. Provide a ROM of a Top Gear Rally "
             L"cartridge (.z64, .v64 or .n64): the USA's, Europe's or Japan's. The build is that cartridge's game.",
             24, 58, 540, 56, s_font);
    }
    {
        int step = 96;
        if (s_game == RB_TOP_GEAR_RALLY) {
            row(K_ROM, L"Top Gear Rally: cartridge ROM (USA, Europe or Japan)", RB_TGR_ROM_MD5 " (USA)", y, ID_PICK_ROM);
            y += step;
        } else if (rb_needs_rom(s_game)) {
            row(K_ROM, L"Top Gear Rally (USA): cartridge ROM", RB_TGR_ROM_MD5, y, ID_PICK_ROM);
            y += step;
        }
        if (rb_needs_rom_jpn(s_game)) {
            row(K_ROMJPN, L"Top Gear Rally (Japan): cartridge ROM", RB_TGR_JPN_MD5, y, ID_PICK_ROMJPN);
            y += step;
        }
        if (rb_needs_disc(s_game)) {
            row(K_BIN, L"Boss Rally: disc image (.bin)", RB_BR_BIN_MD5, y, ID_PICK_BIN);
            row(K_CUE, L"Boss Rally: cue sheet (.cue)", RB_BR_CUE_MD5, y + step, ID_PICK_CUE);
            y += 2 * step;
        }
    }
    text(L"Build into:", 24, y + 4, 100, 22, s_bold);
    add(L"STATIC", s_dest, SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS | SS_SUNKEN, 124, y, 330, 26, 0, s_mono);
    button(L"Choose...", 464, y - 1, 100, ID_DEST, 0);
    button(L"Back", 352, BOTTOM, 100, ID_BACK, 0);
    s_build = button(L"Build", 464, BOTTOM, 100, ID_BUILD, 1);
    for (k = 0; k < K_N; k++)
        show_row(k);
    update_build();
}

static void page_build(void)
{
    s_page = 3;
    clear_page();
    {
        wchar_t t[160], name[64], on[64];
        to16(rb_game_name(s_game), name, 64);
        to16(rb_target_name(target()), on, 64);
        swprintf(t, 160, L"Building %ls for %ls", name, on);
        text(t, 24, 20, 540, 32, s_title);
    }
    s_bar = add(PROGRESS_CLASSW, L"", 0, 24, 80, 540, 22, 0, s_font);
    SendMessageW(s_bar, PBM_SETRANGE32, 0, 1000);
    s_status = text(L"Starting", 24, 112, 540, 44, s_font);
    button(L"Cancel", 464, BOTTOM, 100, ID_CANCEL, 0);
}

static void page_result(void)
{
    wchar_t t[2048];
    s_page = 4;
    clear_page();
    if (s_result) {
        wchar_t name[64], title[128];
        to16(rb_game_name(s_game), name, 64);
        swprintf(title, 128, L"%ls is ready", name);
        text(title, 24, 20, 540, 32, s_title);
        text(L"The build is complete. It carries everything it needs, so your copies of the games are no longer "
             L"required to play.", 24, 60, 540, 40, s_font);
        to16(s_out, t, 2048);
        add(L"STATIC", t, SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS, 24, 110, 540, 22, 0, s_mono);
        if (rb_is_android(target())) {
            char u[3072];
            wchar_t how[3072];
            rb_android_ready(u, sizeof u);
            to16(u, how, 3072);
            text(how, 24, 150, 540, 260, s_font);
            button(L"Done", 352, BOTTOM, 100, ID_DONE, 0);
            button(L"Open Folder", 464, BOTTOM, 100, ID_SHOW, 1);
            return;
        }
        /* what the game has beyond the original's own screens (ports/: PORT.md, README.md) */
        text(s_game == RB_BOSS_RALLY ? L"Alt+Enter switches to full screen and back."
             : s_game == RB_REMASTERED ? L"Alt+Enter switches to full screen and back. The options screen's controller row "
                                         L"sets each player's keys and pad buttons; Quit is on the main menu."
                                       : L"Alt+Enter switches to full screen and back. Options, Keys and Pad sets the keys and "
                                         L"pad buttons; Escape on the main menu, or the pause menu's Exit Game, quits.",
             24, 150, 540, 60, s_font);
        button(L"Done", 240, BOTTOM, 100, ID_DONE, 0);
        button(L"Open Folder", 352, BOTTOM, 100, ID_SHOW, 0);
        button(L"Play", 464, BOTTOM, 100, ID_PLAY, 1);
    } else if (s_cancel) {
        text(L"The build was cancelled", 24, 20, 540, 32, s_title);
        text(L"Nothing was left behind in the folder.", 24, 64, 540, 40, s_font);
        button(L"Quit", 352, BOTTOM, 100, ID_DONE, 0);
        button(L"Back", 464, BOTTOM, 100, ID_BACK, 1);
    } else {
        wchar_t name[64], title[128], err[1100], bad[1024], why[1400];
        HWND icon = add(L"STATIC", L"", SS_ICON, 24, 20, 32, 32, 0, s_font);
        SendMessageW(icon, STM_SETICON, (WPARAM)LoadIconW(NULL, (LPCWSTR)IDI_ERROR), 0);
        to16(rb_game_name(s_game), name, 64);
        swprintf(title, 128, L"%ls could not be built", name);
        text(title, 68, 22, 496, 32, s_title);
        to16(s_err[0] ? s_err : "the build failed.", t, 2048);
        swprintf(err, 1100, L"Error: %ls", t);
        s_errtext = text(err, 24, 70, 540, 100, s_font);
        if (s_unchecked) {
            mismatched(bad, 1024, L", ");
            swprintf(why, 1400, L"The build used files that do not match the dumps Rally Builder is made for (%ls), which "
                                L"is the likely cause. Choose the matching dumps and build again.", bad);
            text(why, 24, 180, 540, 80, s_font);
        }
        text(L"Nothing was left behind in the folder.", 24, s_unchecked ? 270 : 180, 540, 24, s_font);
        button(L"Quit", 352, BOTTOM, 100, ID_DONE, 0);
        button(L"Back", 464, BOTTOM, 100, ID_BACK, 1);
    }
}

/* ---- checks ------------------------------------------------------------------------------ */
typedef struct check_job { int k; wchar_t path[MAX_PATH]; rb_check c; } check_job;

static DWORD WINAPI check_thread(LPVOID p)
{
    check_job *j = (check_job *)p;
    char path[MAX_PATH * 3];
    to8(j->path, path, sizeof path);
    if (j->k == K_BIN)
        rb_check_bin(path, &j->c, NULL, NULL, NULL);
    else if (j->k == K_CUE)
        rb_check_cue(path, &j->c);
    else
        rb_check_rom(path, &j->c, NULL, NULL, NULL);
    PostMessageW(s_wnd, WM_RB_CHECKED, 0, (LPARAM)j);
    return 0;
}

static void start_check(int k, const wchar_t *path)
{
    check_job *j = calloc(1, sizeof *j);
    HANDLE h;
    j->k = k;
    wcsncpy(j->path, path, MAX_PATH - 1);
    wcsncpy(s_file[k], path, MAX_PATH - 1);
    s_ok[k] = 0;
    s_state[k] = 1;
    show_row(k);
    s_checking++;
    update_build();
    h = CreateThread(NULL, 0, check_thread, j, 0, NULL);
    if (h)
        CloseHandle(h);
}

static void checked(check_job *j)
{
    s_checking--;
    if (!wcscmp(j->path, s_file[j->k])) {      /* (a file chosen since replaces this one's result) */
        s_res[j->k] = j->c;
        s_state[j->k] = 2;
        if (j->k == K_ROM)
            s_region = j->c.region;
        show_row(j->k);
    }
    free(j);
    update_build();
}

/* ---- pickers ---------------------------------------------------------------------------------- */
static int pick(int folder, wchar_t *out, const wchar_t *filter_name, const wchar_t *filter)
{
    IFileOpenDialog *d;
    IShellItem *it;
    PWSTR p;
    int ok = 0;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d)))
        return 0;
    if (folder) {
        DWORD o;
        IFileOpenDialog_GetOptions(d, &o);
        IFileOpenDialog_SetOptions(d, o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    } else {
        COMDLG_FILTERSPEC f[2] = { { filter_name, filter }, { L"All files", L"*.*" } };
        IFileOpenDialog_SetFileTypes(d, 2, f);
    }
    if (SUCCEEDED(IFileOpenDialog_Show(d, s_wnd)) && SUCCEEDED(IFileOpenDialog_GetResult(d, &it))) {
        if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) {
            wcsncpy(out, p, MAX_PATH - 1);
            out[MAX_PATH - 1] = 0;
            CoTaskMemFree(p);
            ok = 1;
        }
        IShellItem_Release(it);
    }
    IFileOpenDialog_Release(d);
    return ok;
}

/* ---- the build ------------------------------------------------------------------------------- */
static void progress(void *ctx, double f, const char *s)
{
    (void)ctx;
    s_fraction = f;
    if (s)
        to16(s, s_status_text, 256);
    PostMessageW(s_wnd, WM_RB_PROGRESS, 0, 0);
}

static DWORD WINAPI build_thread(LPVOID p)
{
    rb_job job = { 0 };
    char dest[MAX_PATH * 3], bin[MAX_PATH * 3], cue[MAX_PATH * 3], rom[MAX_PATH * 3], romjpn[MAX_PATH * 3];
    (void)p;
    to8(s_dest, dest, sizeof dest);
    to8(s_file[K_BIN], bin, sizeof bin);
    to8(s_file[K_CUE], cue, sizeof cue);
    to8(s_file[K_ROM], rom, sizeof rom);
    to8(s_file[K_ROMJPN], romjpn, sizeof romjpn);
    job.game = s_game;
    job.target = target();
    job.dest_dir = dest;
    job.bin = bin;
    job.cue = cue;
    job.rom = rom;
    job.rom_jpn = romjpn;
    job.region = s_region;
    job.unchecked = s_unchecked;
    s_err[0] = 0;
    s_result = rb_build(&job, progress, NULL, &s_cancel, s_err, sizeof s_err);
    rb_output_path(&job, s_out, sizeof s_out);
    PostMessageW(s_wnd, WM_RB_DONE, 0, 0);
    return 0;
}

static void build(void)
{
    rb_job job = { 0 };
    char dest[MAX_PATH * 3], out[2048];
    wchar_t msg[4096], o16[2048];
    int ours = 0;
    HANDLE h;
    s_unchecked = 0;
    {
        wchar_t bad[1024];
        int n = mismatched(bad, 1024, L"\r\n");
        if (n) {
            swprintf(msg, 4096, L"%ls\r\n\r\nRally Builder is made for the dumps whose MD5s it lists. A file that does not "
                                L"match may be another version of the game, a modified copy or a bad dump: the build may "
                                L"fail, or the game it makes may not work properly.\r\n\r\nBuild anyway?", bad);
            if (MessageBoxW(s_wnd, msg, n == 1 ? L"This file does not match" : L"These files do not match",
                            MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES)
                return;
            s_unchecked = 1;
        }
    }
    to8(s_dest, dest, sizeof dest);
    job.game = s_game;
    job.target = target();
    job.dest_dir = dest;
    if (s_game == RB_TOP_GEAR_RALLY && s_region < 0) {      /* (--rom: not checked by a row) */
        char rom[MAX_PATH * 3];
        rb_check c;
        to8(s_file[K_ROM], rom, sizeof rom);
        rb_check_rom(rom, &c, NULL, NULL, NULL);
        s_region = c.region;
    }
    job.region = s_region;                                  /* the earlier build looked for is this cartridge's */
    if (rb_output_exists(&job, &ours)) {
        rb_output_path(&job, out, sizeof out);
        to16(out, o16, 2048);
        if (!ours) {
            swprintf(msg, 4096, L"%ls already exists and was not made by Rally Builder, so it will not be replaced. "
                                L"Move it away or choose another folder.", o16);
            MessageBoxW(s_wnd, msg, L"Rally Builder", MB_ICONWARNING | MB_OK);
            return;
        }
        swprintf(msg, 4096, L"An earlier build is at %ls.\r\n\r\nReplace it? Your saved games are kept; they live %ls.", o16,
                 rb_is_android(target()) ? L"with the app on the device, not in this file"
                                         : L"in your AppData folder, not in the game's");
        if (MessageBoxW(s_wnd, msg, L"Rally Builder", MB_ICONQUESTION | MB_YESNO) != IDYES)
            return;
    }
    s_cancel = 0;
    page_build();
    h = CreateThread(NULL, 0, build_thread, NULL, 0, NULL);
    if (h)
        CloseHandle(h);
}

/* ---- the window ------------------------------------------------------------------------------ */
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        HWND c = (HWND)lp;
        int k;
        SetBkMode(dc, TRANSPARENT);
        for (k = 0; k < K_N; k++)
            if (c == s_rowtext[k] && s_file[k][0] && !s_checking)
                SetTextColor(dc, s_ok[k] ? RGB(0, 128, 0) : RGB(192, 0, 0));
        if (c == s_errtext && c)
            SetTextColor(dc, RGB(192, 0, 0));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_DEST:
            if (pick(1, s_dest, NULL, NULL)) {
                s_dest_chosen = 1;
                page_dumps();
            }
            break;
        case ID_GAME + RB_BOSS_RALLY: case ID_GAME + RB_TOP_GEAR_RALLY: case ID_GAME + RB_REMASTERED:
            s_game = LOWORD(wp) - ID_GAME;
            break;
        case ID_TARGET + RB_WINDOWS: case ID_TARGET + RB_ANDROID: case ID_TARGET + RB_ANDROID_X86:
            s_target = LOWORD(wp) - ID_TARGET;
            break;
        case ID_NEXT: if (s_page == 1 && s_game == RB_REMASTERED) page_target(); else page_dumps(); break;
        case ID_BACK:
            if (s_page == 4)
                page_dumps();
            else if (s_page == 2 && s_game == RB_REMASTERED)
                page_target();
            else
                page_game();
            break;
        case ID_PICK_BIN: case ID_PICK_CUE: {
            wchar_t p[MAX_PATH];
            int k = LOWORD(wp) == ID_PICK_BIN ? K_BIN : K_CUE;
            if (pick(0, p, k == K_BIN ? L"Disc image (*.bin)" : L"Cue sheet (*.cue)", k == K_BIN ? L"*.bin" : L"*.cue"))
                start_check(k, p);
            break;
        }
        case ID_PICK_ROM: case ID_PICK_ROMJPN: {
            wchar_t p[MAX_PATH];
            if (pick(0, p, L"N64 ROM (*.z64;*.v64;*.n64)", L"*.z64;*.v64;*.n64"))
                start_check(LOWORD(wp) == ID_PICK_ROM ? K_ROM : K_ROMJPN, p);
            break;
        }
        case ID_BUILD: build(); break;
        case ID_CANCEL:
            s_cancel = 1;
            EnableWindow((HWND)lp, FALSE);
            if (s_status)
                SetWindowTextW(s_status, L"Stopping...");
            break;
        case ID_SHOW: case ID_PLAY: {
            wchar_t o[2048], exe[2200];
            to16(s_out, o, 2048);
            if (LOWORD(wp) == ID_SHOW && rb_is_android(target())) {      /* its folder, with the .apk selected */
                PIDLIST_ABSOLUTE id = NULL;
                wchar_t *s;
                for (s = o; *s; s++)
                    if (*s == L'/')
                        *s = L'\\';
                if (SUCCEEDED(SHParseDisplayName(o, NULL, &id, 0, NULL))) {
                    SHOpenFolderAndSelectItems(id, 0, NULL, 0);
                    CoTaskMemFree(id);
                }
            } else if (LOWORD(wp) == ID_SHOW) {
                ShellExecuteW(w, L"open", o, NULL, NULL, SW_SHOWNORMAL);
            } else {
                wchar_t name[64];
                to16(rb_game_name(s_game), name, 64);
                swprintf(exe, 2200, L"%ls\\%ls.exe", o, name);
                ShellExecuteW(w, L"open", exe, NULL, o, SW_SHOWNORMAL);
            }
            break;
        }
        case ID_DONE: DestroyWindow(w); break;
        }
        return 0;
    case WM_RB_CHECKED:
        checked((check_job *)lp);
        return 0;
    case WM_RB_PROGRESS:
        if (s_bar) {
            SendMessageW(s_bar, PBM_SETPOS, (WPARAM)(s_fraction * 1000), 0);
            if (!s_cancel)
                SetWindowTextW(s_status, s_status_text);
        }
        return 0;
    case WM_RB_DONE:
        page_result();
        return 0;
    case WM_CLOSE:
        if (s_page == 3) {                              /* stop the build first; it cleans up after itself */
            s_cancel = 1;
            return 0;
        }
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show)
{
    WNDCLASSW wc = { 0 };
    NONCLIENTMETRICSW ncm = { sizeof ncm };
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    LOGFONTW lf;
    RECT r = { 0, 0, 588, BOTTOM + 48 };
    MSG msg;
    UINT d;
    (void)prev, (void)cmd;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIconW(inst, L"APPICON");
    wc.lpszClassName = L"RallyBuilder";
    RegisterClassW(&wc);
    s_wnd = CreateWindowExW(0, L"RallyBuilder", L"Rally Builder", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, inst, NULL);
    d = GetDpiForWindow(s_wnd);
    r.right = MulDiv(r.right, (int)d, 96);
    r.bottom = MulDiv(r.bottom, (int)d, 96);
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0, d);
    SetWindowPos(s_wnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0, d);
    s_font = CreateFontIndirectW(&ncm.lfMessageFont);
    lf = ncm.lfMessageFont;
    lf.lfWeight = FW_SEMIBOLD;
    s_bold = CreateFontIndirectW(&lf);
    lf.lfHeight = MulDiv(lf.lfHeight, 3, 2);
    s_title = CreateFontIndirectW(&lf);
    lf = ncm.lfMessageFont;
    wcscpy(lf.lfFaceName, L"Consolas");
    s_mono = CreateFontIndirectW(&lf);
    {
        int argc = 0, i, go = 0;
        LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        for (i = 1; argv && i < argc; i++) {
            const wchar_t *k = argv[i], *v = i + 1 < argc ? argv[i + 1] : L"";
            if (!wcscmp(k, L"--build")) { go = 1; continue; }
            if (!wcscmp(k, L"--game"))
                s_game = !wcscmp(v, L"br") ? RB_BOSS_RALLY : !wcscmp(v, L"tgr") ? RB_TOP_GEAR_RALLY : RB_REMASTERED;
            else if (!wcscmp(k, L"--target")) {
                char t[64];
                to8(v, t, sizeof t);
                s_target = rb_android_arg(t, RB_WINDOWS);
            }
            else if (!wcscmp(k, L"--dest")) { wcsncpy(s_dest, v, MAX_PATH - 1); s_dest_chosen = 1; }
            else if (!wcscmp(k, L"--bin")) { wcsncpy(s_file[K_BIN], v, MAX_PATH - 1); s_ok[K_BIN] = 1; }
            else if (!wcscmp(k, L"--cue")) { wcsncpy(s_file[K_CUE], v, MAX_PATH - 1); s_ok[K_CUE] = 1; }
            else if (!wcscmp(k, L"--rom")) { wcsncpy(s_file[K_ROM], v, MAX_PATH - 1); s_ok[K_ROM] = 1; }
            else if (!wcscmp(k, L"--rom-jpn")) { wcsncpy(s_file[K_ROMJPN], v, MAX_PATH - 1); s_ok[K_ROMJPN] = 1; }
            else continue;
            i++;
        }
        LocalFree(argv);
        own_dest();
        page_game();
        ShowWindow(s_wnd, show);
        if (go)
            build();                   /* a scripted run: the dumps were checked by whoever named them */
    }
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(s_wnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}
