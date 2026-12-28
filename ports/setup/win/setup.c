/* setup.c: what a Windows release of a game starts with (Win32, common controls 6).
 *
 * The folder is NAME.exe (this), bin\\ (the game itself, or for Top Gear Rally
 * each cartridge's, and the window's icon) and, once made, data\\. When the
 * data is there this starts the game and ends, no window shown. Else:
 *
 *   1 the player's own dumps the game needs, checked by MD5; one that does not
 *     match is used only after a warning the player accepts
 *   2 the data made from them (core/setup.c), with progress
 *   3 ready: the dumps can be put away; Play
 *
 * After an update that reads the converted data differently, it is converted
 * again from the data folder itself, with nothing asked (rb_update). A new
 * version unzipped to another folder brings the old one's data (rb_take_data).
 * The Shift key held at launch, or --setup, asks for the dumps again (another
 * cartridge, say). Where the game's folder cannot be written (Program Files),
 * the data goes to the user's own: %LOCALAPPDATA%\\NAME\\data.
 *
 * For a scripted run: --bin FILE --cue FILE --rom FILE --rom-jpn FILE, and --go
 * starts. Built for one game each: RB_GAME, RB_STAMP (release/build.sh). */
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

#ifndef RB_GAME
#define RB_GAME RB_REMASTERED
#endif
#ifndef RB_STAMP
#define RB_STAMP "development"
#endif

#define WM_RB_PROGRESS (WM_APP + 1)
#define WM_RB_CHECKED  (WM_APP + 2)
#define WM_RB_DONE     (WM_APP + 3)

enum { ID_BACK = 100, ID_GO, ID_CANCEL, ID_PLAY, ID_DONE, ID_PICK };     /* ID_PICK + each file */
enum { K_BIN, K_CUE, K_ROM, K_ROMJPN, K_N };   /* K_ROMJPN: Remastered's Japan ROM */
enum { PAGE_DUMPS = 1, PAGE_WORK, PAGE_RESULT };
#define BOTTOM (rb_needs_rom_jpn(RB_GAME) ? 540 : 360)      /* the buttons' row */

static HWND s_wnd, s_bar, s_status, s_gobtn, s_errtext;
static HWND s_rowtext[K_N];
static HFONT s_font, s_bold, s_title, s_mono;
static HWND s_ctl[64];
static int s_nctl, s_page;
static wchar_t s_file[K_N][MAX_PATH];
static int s_checking;
/* each file's check, made once when it is chosen and kept: 0 none, 1 running, 2 done */
static int s_state[K_N];
static rb_check s_res[K_N];
static volatile int s_cancel;
static wchar_t s_status_text[256];
static double s_fraction;
static char s_err[1024], s_data[2048], s_here[2048];
static char s_user[2048];               /* the user's application data: where saves were up to 1.08 */
static char s_saves[2048];              /* the note of where the last saves were */
static char s_note[2048], s_from[2048];  /* where the last data was; an older copy's, to be brought here */
static int s_result, s_updating, s_go, s_quit;
static int s_unchecked;                 /* dumps that do not match, the player's choice */
static wchar_t s_name[64];              /* the game's */

/* ---- UTF-8 <-> UTF-16 -------------------------------------------------------------------- */
static void to8(const wchar_t *w, char *out, int n) { WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL); }
static void to16(const char *s, wchar_t *out, int n) { MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n); }

/* ---- the game and its data ------------------------------------------------------------------ */
static void find_folders(void)
{
    wchar_t w[2048], *b;
    char own[2048];
    PWSTR p;
    int l;
    GetModuleFileNameW(NULL, w, 2048);
    if ((b = wcsrchr(w, L'\\')) != NULL)
        *b = 0;
    to8(w, s_here, sizeof s_here);
    l = snprintf(s_data, sizeof s_data, "%s\\data", s_here);
    if (SHGetKnownFolderPath(&FOLDERID_RoamingAppData, 0, NULL, &p) == S_OK) {
        to8(p, s_user, sizeof s_user);
        CoTaskMemFree(p);
    }
    if (l < 0 || SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &p) != S_OK)
        return;
    to8(p, own, sizeof own);
    CoTaskMemFree(p);
    strncat(own, "\\", sizeof own - strlen(own) - 1);
    strncat(own, rb_game_name(RB_GAME), sizeof own - strlen(own) - 1);
    snprintf(s_note, sizeof s_note, "%s\\data.txt", own);
    snprintf(s_saves, sizeof s_saves, "%s\\saves.txt", own);
    /* beside the game when it is there, or can be; else the user's own folder */
    if (rb_data_state(RB_GAME, s_data, RB_STAMP, NULL) == RB_DATA_NONE && !rb_can_write(s_here))
        snprintf(s_data, sizeof s_data, "%s\\data", own);
}

static void game_path(int region, char *out, size_t n) { snprintf(out, n, "%s\\bin\\%s.exe", s_here, rb_game_exe(RB_GAME, region)); }

int rb_host_icon(char *path, size_t n) { snprintf(path, n, "%s\\bin\\icon.ico", s_here); return RB_GAME == RB_REMASTERED; }

int rb_host_convert(int game, int region, const char *data, const char *work, char *err, size_t errlen)
{
    char exe[2200];
    (void)game;
    game_path(region, exe, sizeof exe);
    return rb_convert_with(exe, data, work, err, errlen);
}

/* the game started, with what this was given; 1 when it runs */
static int start_game(void)
{
    char exe[2200], saves[2200];
    wchar_t w[2200], cmd[2300], here[2048];
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    int region = 0;
    rb_data_state(RB_GAME, s_data, RB_STAMP, &region);
    snprintf(saves, sizeof saves, "%s\\saves", s_here);
    rb_game_saves(RB_GAME, saves, s_saves, s_user);
    rb_note_data(s_note, s_data);
    game_path(region, exe, sizeof exe);
    rb_game_env(RB_GAME, s_data);
    to16(exe, w, 2200);
    to16(s_here, here, 2048);
    swprintf(cmd, 2300, L"\"%ls\"", w);
    if (!CreateProcessW(w, cmd, NULL, NULL, FALSE, 0, NULL, here, &si, &pi)) {
        wchar_t m[2400];
        swprintf(m, 2400, L"The game could not be started:\r\n%ls\r\n\r\nUnzip the whole download, and start it from that folder.", w);
        MessageBoxW(s_wnd, m, s_name, MB_ICONERROR | MB_OK);
        return 0;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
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
    s_bar = s_status = s_gobtn = s_errtext = NULL;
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

/* ---- 1: the player's dumps --------------------------------------------------------------- */
/* the dumps this game needs */
static int needed(int k)
{
    return k == K_ROM ? rb_needs_rom(RB_GAME) : k == K_ROMJPN ? rb_needs_rom_jpn(RB_GAME) : rb_needs_disc(RB_GAME);
}

static const wchar_t *file_name(int k) { return wcsrchr(s_file[k], L'\\') ? wcsrchr(s_file[k], L'\\') + 1 : s_file[k]; }

/* the chosen dumps that do not match, by name, one a line (n: how many) */
static int mismatched(wchar_t *out, int len, const wchar_t *sep)
{
    int k, n = 0;
    out[0] = 0;
    for (k = 0; k < K_N; k++)
        if (needed(k) && !s_res[k].ok) {
            if (n++)
                wcsncat(out, sep, len - wcslen(out) - 1);
            wcsncat(out, file_name(k), len - wcslen(out) - 1);
        }
    return n;
}

static void set_up(void);

static void update_go(void)
{
    int ok = !s_checking, k;
    for (k = 0; k < K_N; k++)
        if (needed(k) && !s_file[k][0])
            ok = 0;                     /* (matching or not: a mismatch asks first) */
    if (s_gobtn)
        EnableWindow(s_gobtn, ok);
    if (ok && s_go) {
        s_go = 0;
        set_up();
    }
}

static void row(int k, const wchar_t *title, const char *md5, int y, int id)
{
    wchar_t e[512];
    int lines = RB_GAME == RB_TOP_GEAR_RALLY ? 3 : 1;
    swprintf(e, 512, L"Expected MD5  %hs", md5);
    text(title, 24, y, 300, 22, s_bold);
    button(L"Choose...", 464, y - 3, 100, id, 0);
    text(e, 24, y + 22, 540, 18 * lines, s_mono);
    s_rowtext[k] = text(L"No file chosen", 24, y + 22 + 18 * lines, 540, 50, s_mono);
}

/* a row's line from its kept check: never hashes anything */
static void show_row(int k)
{
    wchar_t t[1024];
    rb_check c = s_res[k];
    if (!s_rowtext[k] || !s_file[k][0])
        return;
    if (s_state[k] == 1)
        swprintf(t, 1024, L"%ls: checking...", file_name(k));
    else
        swprintf(t, 1024, L"%ls\r\nYour file's MD5  %hs  %ls%ls%hs", file_name(k), c.md5,
                 c.ok ? L"\x2713 matches" : L"\x2717 does not match", c.note[0] ? L"\r\n" : L"", c.note);
    SetWindowTextW(s_rowtext[k], t);
    InvalidateRect(s_rowtext[k], NULL, TRUE);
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
    if (RB_GAME == RB_REMASTERED && j->k >= K_ROM)
        rb_check_want(&j->c, j->k == K_ROM ? RB_USA : RB_JAPAN);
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
    s_state[k] = 1;
    show_row(k);
    s_checking++;
    update_go();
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
        show_row(j->k);
    }
    free(j);
    update_go();
}

static void page_dumps(void)
{
    int y = 126, k, step = 96;
    s_page = PAGE_DUMPS;
    clear_page();
    text(RB_GAME == RB_REMASTERED ? L"Your copies of the games" : L"Your copy of the game", 24, 20, 540, 32, s_title);
    text(RB_GAME == RB_REMASTERED
         ? L"The games' data is copyrighted, so it is not included. The first time you play, it is made from your own copies: ROMs of "
           L"the Top Gear Rally (USA) and Top Gear Rally (Japan) cartridges (.z64, .v64 or .n64), and a BIN/CUE image of the retail "
           L"Boss Rally CD (choose the .bin and the .cue each)."
         : RB_GAME == RB_BOSS_RALLY
         ? L"The game's data is copyrighted, so it is not included. The first time you play, it is made from your own copy: a BIN/CUE "
           L"image of the retail Boss Rally CD (choose the .bin and the .cue each)."
         : L"The game's data is copyrighted, so it is not included. The first time you play, it is made from your own copy: a ROM of a "
           L"Top Gear Rally cartridge (.z64, .v64 or .n64), the USA's, Europe's or Japan's. You play that cartridge's game.",
         24, 58, 540, 64, s_font);
    if (RB_GAME == RB_TOP_GEAR_RALLY)
        row(K_ROM, L"Top Gear Rally: cartridge ROM", RB_TGR_ROM_MD5 " USA\r\n              " RB_TGR_EUR_MD5
            " Europe\r\n              " RB_TGR_JPN_MD5 " Japan", y, ID_PICK + K_ROM);
    else if (needed(K_ROM))
        row(K_ROM, L"Top Gear Rally (USA): cartridge ROM", RB_TGR_ROM_MD5, y, ID_PICK + K_ROM), y += step;
    if (needed(K_ROMJPN))
        row(K_ROMJPN, L"Top Gear Rally (Japan): cartridge ROM", RB_TGR_JPN_MD5, y, ID_PICK + K_ROMJPN), y += step;
    if (needed(K_BIN)) {
        row(K_BIN, L"Boss Rally: disc image (.bin)", RB_BR_BIN_MD5, y, ID_PICK + K_BIN);
        row(K_CUE, L"Boss Rally: cue sheet (.cue)", RB_BR_CUE_MD5, y + step, ID_PICK + K_CUE);
    }
    button(L"Quit", 352, BOTTOM, 100, ID_DONE, 0);
    s_gobtn = button(L"Set Up", 464, BOTTOM, 100, ID_GO, 1);
    for (k = 0; k < K_N; k++) {
        if (needed(k) && s_file[k][0] && !s_state[k]) {      /* (named on the command line) */
            wchar_t p[MAX_PATH];
            wcscpy(p, s_file[k]);
            start_check(k, p);
        }
        show_row(k);
    }
    update_go();
}

/* a chooser for a file of the kind named */
static int pick(wchar_t *out, const wchar_t *filter_name, const wchar_t *filter)
{
    IFileOpenDialog *d;
    IShellItem *it;
    PWSTR p;
    int ok = 0;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d)))
        return 0;
    {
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

/* ---- 2: the data ----------------------------------------------------------------------------- */
static void page_work(void)
{
    wchar_t t[160];
    s_page = PAGE_WORK;
    clear_page();
    swprintf(t, 160, s_updating ? L"Updating %ls" : L"Setting up %ls", s_name);
    text(t, 24, 20, 540, 32, s_title);
    s_bar = add(PROGRESS_CLASSW, L"", 0, 24, 80, 540, 22, 0, s_font);
    SendMessageW(s_bar, PBM_SETRANGE32, 0, 1000);
    s_status = text(L"Starting", 24, 112, 540, 44, s_font);
    if (!s_updating)
        button(L"Cancel", 464, BOTTOM, 100, ID_CANCEL, 0);
}

static void progress(void *ctx, double f, const char *s)
{
    (void)ctx;
    s_fraction = f;
    if (s)
        to16(s, s_status_text, 256);
    PostMessageW(s_wnd, WM_RB_PROGRESS, 0, 0);
}

static DWORD WINAPI work_thread(LPVOID p)
{
    static char f[K_N][MAX_PATH * 3];
    rb_job job = { 0 };
    int k;
    (void)p;
    s_err[0] = 0;
    if (s_updating) {
        s_result = s_from[0] ? rb_take_data(RB_GAME, s_from, s_data, RB_STAMP, progress, NULL, &s_cancel, s_err, sizeof s_err)
                             : rb_update(RB_GAME, s_data, RB_STAMP, progress, NULL, &s_cancel, s_err, sizeof s_err);
    } else {
        for (k = 0; k < K_N; k++)
            to8(s_file[k], f[k], sizeof f[k]);
        job.game = RB_GAME;
        job.bin = f[K_BIN];
        job.cue = f[K_CUE];
        job.rom = f[K_ROM];
        job.rom_jpn = f[K_ROMJPN];
        job.data_dir = s_data;
        job.stamp = RB_STAMP;
        job.unchecked = s_unchecked;
        s_result = rb_setup(&job, progress, NULL, &s_cancel, s_err, sizeof s_err);
    }
    PostMessageW(s_wnd, WM_RB_DONE, 0, 0);
    return 0;
}

static void work(void)
{
    HANDLE h;
    s_cancel = 0;
    page_work();
    h = CreateThread(NULL, 0, work_thread, NULL, 0, NULL);
    if (h)
        CloseHandle(h);
}

static void set_up(void)
{
    wchar_t bad[1024], msg[2048];
    int n = mismatched(bad, 1024, L"\r\n");
    s_unchecked = n > 0;
    if (n) {
        swprintf(msg, 2048, L"%ls\r\n\r\n%ls is made for the dumps whose MD5s it lists. A file that does not match may be another "
                            L"version of the game, a modified copy or a bad dump: the setup may fail, or the game may not work "
                            L"properly.\r\n\r\nUse %ls anyway?", bad, s_name, n == 1 ? L"it" : L"them");
        if (MessageBoxW(s_wnd, msg, n == 1 ? L"This file does not match" : L"These files do not match",
                        MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES)
            return;
    }
    work();
}

/* ---- 3: the result ------------------------------------------------------------------------------ */
static void page_result(void)
{
    wchar_t t[2048], title[160];
    s_page = PAGE_RESULT;
    clear_page();
    if (s_result) {
        swprintf(title, 160, L"%ls is ready", s_name);
        text(title, 24, 20, 540, 32, s_title);
        text(RB_GAME == RB_TOP_GEAR_RALLY
             ? L"The file you chose is no longer needed to play. You can archive it or remove it from this computer."
             : L"The files you chose are no longer needed to play. You can archive them or remove them from this computer.",
             24, 60, 540, 40, s_bold);
        text(L"Keep a copy somewhere: you would need it again to set the game up on another computer or device. Updates to the game do "
             L"not need it.", 24, 104, 540, 40, s_font);
        /* what the game has beyond the original's own screens (ports/: PORT.md, README.md) */
        text(RB_GAME == RB_BOSS_RALLY ? L"Alt+Enter switches to full screen and back."
             : RB_GAME == RB_REMASTERED ? L"Alt+Enter switches to full screen and back. Escape opens the pause screen, with the controls, "
                                          L"graphics and sound; Quit Game is there too."
                                        : L"Alt+Enter switches to full screen and back. Options, Keys and Pad sets the keys and pad "
                                          L"buttons; Escape on the main menu, or the pause menu's Exit Game, quits. To play another "
                                          L"cartridge's game, hold Shift as you start it.",
             24, 152, 540, 60, s_font);
        text(L"The game's data is in:", 24, 220, 540, 20, s_font);
        to16(s_data, t, 2048);
        add(L"STATIC", t, SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS, 24, 242, 540, 22, 0, s_mono);
        button(L"Quit", 352, BOTTOM, 100, ID_DONE, 0);
        button(L"Play", 464, BOTTOM, 100, ID_PLAY, 1);
        return;
    }
    if (s_cancel) {
        text(L"The setup was cancelled", 24, 20, 540, 32, s_title);
        text(L"Nothing was left behind.", 24, 64, 540, 40, s_font);
    } else {
        wchar_t err[1100], bad[1024], why[1400];
        swprintf(title, 160, L"%ls could not be set up", s_name);
        text(title, 24, 20, 540, 32, s_title);
        to16(s_err[0] ? s_err : "the setup failed.", t, 2048);
        swprintf(err, 1100, L"Error: %ls", t);
        s_errtext = text(err, 24, 70, 540, 100, s_font);
        if (s_unchecked) {
            mismatched(bad, 1024, L", ");
            swprintf(why, 1400, L"Files that do not match were used (%ls), which is the likely cause. Choose the matching dumps and "
                                L"try again.", bad);
            text(why, 24, 180, 540, 80, s_font);
        }
    }
    button(L"Quit", 352, BOTTOM, 100, ID_DONE, 0);
    button(L"Back", 464, BOTTOM, 100, ID_BACK, 1);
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
            if (c == s_rowtext[k] && s_state[k] == 2)
                SetTextColor(dc, s_res[k].ok ? RGB(0, 128, 0) : RGB(192, 0, 0));
        if (c == s_errtext && c)
            SetTextColor(dc, RGB(192, 0, 0));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_PICK + K_BIN: case ID_PICK + K_CUE: case ID_PICK + K_ROM: case ID_PICK + K_ROMJPN: {
            static const wchar_t *const what[] = { L"Disc image (*.bin)", L"Cue sheet (*.cue)", L"N64 ROM (*.z64;*.v64;*.n64)" };
            static const wchar_t *const pat[] = { L"*.bin", L"*.cue", L"*.z64;*.v64;*.n64" };
            wchar_t p[MAX_PATH] = L"";
            int k = LOWORD(wp) - ID_PICK, i = k > K_ROM ? K_ROM : k;
            if (pick(p, what[i], pat[i]))
                start_check(k, p);
            break;
        }
        case ID_BACK: s_updating = 0; page_dumps(); break;
        case ID_GO: set_up(); break;
        case ID_CANCEL:
            s_cancel = 1;
            EnableWindow((HWND)lp, FALSE);
            if (s_status)
                SetWindowTextW(s_status, L"Stopping...");
            break;
        case ID_PLAY:
            if (start_game())
                DestroyWindow(w);
            break;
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
        if (s_quit || (s_updating && s_result && start_game()))
            DestroyWindow(w);
        else
            page_result();
        return 0;
    case WM_CLOSE:
        if (s_page == PAGE_WORK) {                      /* it stops first, and cleans up after itself */
            s_cancel = s_quit = 1;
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
    int argc = 0, i, k, state, given = 0, again = GetAsyncKeyState(VK_SHIFT) < 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    (void)prev, (void)cmd;
    to16(rb_game_name(RB_GAME), s_name, 64);
    for (i = 1; argv && i < argc; i++) {
        static const wchar_t *const o[K_N] = { L"--bin", L"--cue", L"--rom", L"--rom-jpn" };
        if (!wcscmp(argv[i], L"--setup"))
            again = 1;
        else if (!wcscmp(argv[i], L"--go"))
            s_go = 1;
        for (k = 0; k < K_N; k++)
            if (!wcscmp(argv[i], o[k]) && i + 1 < argc) {
                wcsncpy(s_file[k], argv[++i], MAX_PATH - 1);
                given = 1;
                break;
            }
    }
    LocalFree(argv);
    find_folders();
    state = rb_data_state(RB_GAME, s_data, RB_STAMP, NULL);
    if (state == RB_DATA_READY && !again && !given)
        return !start_game();
    if (state == RB_DATA_NONE && !again && !given && !rb_noted_data(RB_GAME, s_note, s_from, sizeof s_from))
        s_from[0] = 0;
    s_updating = (state == RB_DATA_OLD || s_from[0]) && !again && !given;
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIconW(inst, L"APPICON");
    wc.lpszClassName = L"RallySetup";
    RegisterClassW(&wc);
    s_wnd = CreateWindowExW(0, L"RallySetup", s_name, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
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
    ShowWindow(s_wnd, show);
    if (s_updating)
        work();
    else
        page_dumps();
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(s_wnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}
