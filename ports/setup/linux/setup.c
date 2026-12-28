/* setup.c: a Linux release's window for its first launch (GTK 3): on a desktop,
 * or a Steam Deck in its desktop mode. launch.c starts it, and it launch.c again
 * to play.
 *
 *   1 the player's own dumps the game needs, checked by MD5; one that does not
 *     match is used only after a warning the player accepts
 *   2 the data made from them (core/setup.c), with progress
 *   3 ready: the dumps can be put away; Play, or add the game to the desktop's
 *     applications, where Steam's Add a Non-Steam Game finds it
 *
 * For a scripted run: --bin FILE --cue FILE --rom FILE --rom-jpn FILE, and --go
 * starts. Built for one game each: RB_GAME, RB_STAMP (release/build.sh). */
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "rb.h"
#include "where.h"

enum { K_BIN, K_CUE, K_ROM, K_ROMJPN, K_N };   /* K_ROMJPN: Remastered's Japan ROM */

static GtkWidget *s_win, *s_page_box, *s_bar, *s_status, *s_gobtn, *s_cancel_btn;
static GtkWidget *s_rowtext[K_N];
static int s_working, s_go;
static char s_file[K_N][2048];
static int s_checking;
/* each file's check, made once when it is chosen and kept: 0 none, 1 running, 2 done */
static int s_state[K_N];
static rb_check s_res[K_N];
static volatile int s_cancel;
static char s_err[1024];
static int s_result;
static int s_unchecked;                 /* dumps that do not match, the player's choice */

/* ---- layout ------------------------------------------------------------------------------- */
static void clear_page(void)
{
    if (s_page_box)
        gtk_widget_destroy(s_page_box);
    s_page_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(s_page_box), 24);
    gtk_container_add(GTK_CONTAINER(s_win), s_page_box);
    s_bar = s_status = s_gobtn = s_cancel_btn = NULL;
    memset(s_rowtext, 0, sizeof s_rowtext);
}

static GtkWidget *label(const char *markup, int wrap)
{
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), markup);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_line_wrap(GTK_LABEL(l), wrap);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 70);
    gtk_label_set_selectable(GTK_LABEL(l), FALSE);
    return l;
}

static GtkWidget *text(GtkWidget *box, const char *s)
{
    char *m = g_markup_escape_text(s, -1);
    GtkWidget *l = label(m, 1);
    g_free(m);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
    return l;
}

static void title(GtkWidget *box, const char *s)
{
    char *m = g_markup_printf_escaped("<span size='x-large' weight='bold'>%s</span>", s);
    gtk_box_pack_start(GTK_BOX(box), label(m, 0), FALSE, FALSE, 0);
    g_free(m);
}

/* the buttons' row, at the bottom right */
static GtkWidget *buttons(void)
{
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(s_page_box), spacer, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(s_page_box), row, FALSE, FALSE, 0);
    return row;
}

static GtkWidget *button(GtkWidget *row, const char *s, GCallback cb, int def)
{
    GtkWidget *b = gtk_button_new_with_mnemonic(s);
    g_signal_connect(b, "clicked", cb, NULL);
    gtk_box_pack_end(GTK_BOX(row), b, FALSE, FALSE, 0);
    if (def) {
        gtk_widget_set_can_default(b, TRUE);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "suggested-action");
    }
    return b;
}

static void show_page(void) { gtk_widget_show_all(s_win); }

/* ---- 1: the player's dumps --------------------------------------------------------------- */
/* the dumps this game needs */
static int needed(int k)
{
    return k == K_ROM ? rb_needs_rom(RB_GAME) : k == K_ROMJPN ? rb_needs_rom_jpn(RB_GAME) : rb_needs_disc(RB_GAME);
}

static const char *base(const char *p) { return strrchr(p, '/') ? strrchr(p, '/') + 1 : p; }

/* the chosen dumps that do not match, by name (n: how many) */
static int mismatched(char *out, size_t len, const char *sep)
{
    int k, n = 0;
    out[0] = 0;
    for (k = 0; k < K_N; k++)
        if (needed(k) && !s_res[k].ok) {
            if (n++)
                g_strlcat(out, sep, len);
            g_strlcat(out, base(s_file[k]), len);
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
        gtk_widget_set_sensitive(s_gobtn, ok);
    if (ok && s_go) {
        s_go = 0;
        set_up();
    }
}

/* a row's line from its kept check: never hashes anything */
static void show_row(int k)
{
    char *m;
    rb_check c = s_res[k];
    if (!s_rowtext[k] || !s_file[k][0])
        return;
    if (s_state[k] == 1)
        m = g_markup_printf_escaped("<tt>%s: checking...</tt>", base(s_file[k]));
    else
        m = g_markup_printf_escaped("<tt>%s\nYour file's MD5  %s  </tt><span foreground='%s'>%s</span>%s%s",
                                    base(s_file[k]), c.md5, c.ok ? "#008000" : "#c00000",
                                    c.ok ? "✓ matches" : "✗ does not match", c.note[0] ? "\n" : "", c.note);
    gtk_label_set_markup(GTK_LABEL(s_rowtext[k]), m);
    g_free(m);
}

/* ---- checks ------------------------------------------------------------------------------ */
typedef struct check_job { int k; char path[2048]; rb_check c; } check_job;

static gboolean checked(gpointer p)
{
    check_job *j = (check_job *)p;
    s_checking--;
    if (!strcmp(j->path, s_file[j->k])) {      /* (a file chosen since replaces this one's result) */
        s_res[j->k] = j->c;
        s_state[j->k] = 2;
        show_row(j->k);
    }
    free(j);
    update_go();
    return G_SOURCE_REMOVE;
}

static gpointer check_thread(gpointer p)
{
    check_job *j = (check_job *)p;
    if (j->k == K_BIN)
        rb_check_bin(j->path, &j->c, NULL, NULL, NULL);
    else if (j->k == K_CUE)
        rb_check_cue(j->path, &j->c);
    else
        rb_check_rom(j->path, &j->c, NULL, NULL, NULL);
    if (RB_GAME == RB_REMASTERED && j->k >= K_ROM)
        rb_check_want(&j->c, j->k == K_ROM ? RB_USA : RB_JAPAN);
    g_idle_add(checked, j);
    return NULL;
}

static void start_check(int k, const char *path)
{
    check_job *j = calloc(1, sizeof *j);
    j->k = k;
    snprintf(j->path, sizeof j->path, "%s", path);
    if (s_file[k] != path)
        snprintf(s_file[k], sizeof s_file[k], "%s", path);
    s_state[k] = 1;
    show_row(k);
    s_checking++;
    update_go();
    g_thread_unref(g_thread_new("check", check_thread, j));
}

/* a chooser for a file of the kind named */
static int pick(char *out, size_t n, const char *kind, const char *const *pats)
{
    GtkFileChooserNative *d = gtk_file_chooser_native_new("Choose a file", GTK_WINDOW(s_win),
                                                          GTK_FILE_CHOOSER_ACTION_OPEN, "_Choose", "_Cancel");
    int ok = 0;
    if (pats) {
        GtkFileFilter *f = gtk_file_filter_new(), *all = gtk_file_filter_new();
        gtk_file_filter_set_name(f, kind);
        for (; *pats; pats++)
            gtk_file_filter_add_pattern(f, *pats);
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
        gtk_file_filter_set_name(all, "All files");
        gtk_file_filter_add_pattern(all, "*");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), all);
    }
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *p = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        if (p) {
            snprintf(out, n, "%s", p);
            g_free(p);
            ok = 1;
        }
    }
    g_object_unref(d);
    return ok;
}

static void on_pick(GtkButton *b, gpointer kp)
{
    static const char *const disc[] = { "*.bin", "*.BIN", NULL }, *const cue[] = { "*.cue", "*.CUE", NULL },
                             *const rom[] = { "*.z64", "*.v64", "*.n64", "*.Z64", "*.V64", "*.N64", NULL };
    int k = GPOINTER_TO_INT(kp);
    char p[2048] = "";
    (void)b;
    if (pick(p, sizeof p, k == K_BIN ? "Disc image (.bin)" : k == K_CUE ? "Cue sheet (.cue)" : "N64 ROM (.z64, .v64, .n64)",
             k == K_BIN ? disc : k == K_CUE ? cue : rom))
        start_check(k, p);
}

static void on_quit(void) { gtk_widget_destroy(s_win); }

static void row(int k, const char *t, const char *md5)
{
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *b = gtk_button_new_with_label("Choose..."), *e;
    char *m = g_markup_printf_escaped("<b>%s</b>", t), *x;
    gtk_box_pack_start(GTK_BOX(h), label(m, 0), TRUE, TRUE, 0);
    g_free(m);
    g_signal_connect(b, "clicked", G_CALLBACK(on_pick), GINT_TO_POINTER(k));
    gtk_box_pack_end(GTK_BOX(h), b, FALSE, FALSE, 0);
    gtk_widget_set_margin_top(h, 10);
    gtk_box_pack_start(GTK_BOX(s_page_box), h, FALSE, FALSE, 0);
    x = g_markup_printf_escaped("<tt>Expected MD5  %s</tt>", md5);
    e = label(x, 0);
    g_free(x);
    gtk_box_pack_start(GTK_BOX(s_page_box), e, FALSE, FALSE, 0);
    s_rowtext[k] = label("<tt>No file chosen</tt>", 1);
    gtk_box_pack_start(GTK_BOX(s_page_box), s_rowtext[k], FALSE, FALSE, 0);
}

static void page_dumps(void)
{
    GtkWidget *r;
    int k;
    clear_page();
    title(s_page_box, RB_GAME == RB_REMASTERED ? "Your copies of the games" : "Your copy of the game");
    text(s_page_box, RB_GAME == RB_REMASTERED
         ? "The games' data is copyrighted, so it is not included. The first time you play, it is made from your own copies: ROMs of the "
           "Top Gear Rally (USA) and Top Gear Rally (Japan) cartridges (.z64, .v64 or .n64), and a BIN/CUE image of the retail Boss "
           "Rally CD (choose the .bin and the .cue each)."
         : RB_GAME == RB_BOSS_RALLY
         ? "The game's data is copyrighted, so it is not included. The first time you play, it is made from your own copy: a BIN/CUE "
           "image of the retail Boss Rally CD (choose the .bin and the .cue each)."
         : "The game's data is copyrighted, so it is not included. The first time you play, it is made from your own copy: a ROM of a "
           "Top Gear Rally cartridge (.z64, .v64 or .n64), the USA's, Europe's or Japan's. You play that cartridge's game.");
    if (RB_GAME == RB_TOP_GEAR_RALLY)
        row(K_ROM, "Top Gear Rally: cartridge ROM", RB_TGR_ROM_MD5 " USA\n              " RB_TGR_EUR_MD5
            " Europe\n              " RB_TGR_JPN_MD5 " Japan");
    else if (needed(K_ROM))
        row(K_ROM, "Top Gear Rally (USA): cartridge ROM", RB_TGR_ROM_MD5);
    if (needed(K_ROMJPN))
        row(K_ROMJPN, "Top Gear Rally (Japan): cartridge ROM", RB_TGR_JPN_MD5);
    if (needed(K_BIN)) {
        row(K_BIN, "Boss Rally: disc image (.bin)", RB_BR_BIN_MD5);
        row(K_CUE, "Boss Rally: cue sheet (.cue)", RB_BR_CUE_MD5);
    }
    r = buttons();
    s_gobtn = button(r, "_Set Up", G_CALLBACK(set_up), 1);
    button(r, "_Quit", G_CALLBACK(on_quit), 0);
    show_page();
    for (k = 0; k < K_N; k++) {
        if (needed(k) && s_file[k][0] && !s_state[k])        /* (named on the command line) */
            start_check(k, s_file[k]);
        show_row(k);
    }
    update_go();
}

/* ---- 2: the data ----------------------------------------------------------------------------- */
static void on_cancel(void)
{
    s_cancel = 1;
    if (s_cancel_btn)
        gtk_widget_set_sensitive(s_cancel_btn, FALSE);
    if (s_status)
        gtk_label_set_text(GTK_LABEL(s_status), "Stopping...");
}

static double s_fraction;
static char s_status_text[256];
static GMutex s_pm;
static int s_progress_queued;

static gboolean progressed(gpointer p)
{
    (void)p;
    g_mutex_lock(&s_pm);
    s_progress_queued = 0;
    if (s_bar)
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(s_bar), s_fraction);
    if (s_status && !s_cancel)
        gtk_label_set_text(GTK_LABEL(s_status), s_status_text);
    g_mutex_unlock(&s_pm);
    return G_SOURCE_REMOVE;
}

static void progress(void *ctx, double f, const char *s)
{
    (void)ctx;
    g_mutex_lock(&s_pm);
    s_fraction = f;
    if (s)
        snprintf(s_status_text, sizeof s_status_text, "%s", s);
    if (!s_progress_queued) {          /* (one update queued at a time: the encoder reports often) */
        s_progress_queued = 1;
        g_idle_add(progressed, NULL);
    }
    g_mutex_unlock(&s_pm);
}

static void page_result(void);

static gboolean made(gpointer p)
{
    (void)p;
    s_working = 0;
    page_result();
    return G_SOURCE_REMOVE;
}

static gpointer work_thread(gpointer p)
{
    rb_job job = { 0 };
    (void)p;
    job.game = RB_GAME;
    job.bin = s_file[K_BIN];
    job.cue = s_file[K_CUE];
    job.rom = s_file[K_ROM];
    job.rom_jpn = s_file[K_ROMJPN];
    job.data_dir = g_data;
    job.stamp = RB_STAMP;
    job.unchecked = s_unchecked;
    s_result = rb_setup(&job, progress, NULL, &s_cancel, s_err, sizeof s_err);
    g_idle_add(made, NULL);
    return NULL;
}

static int ask(GtkMessageType type, const char *head, const char *body)
{
    GtkWidget *m = gtk_message_dialog_new(GTK_WINDOW(s_win), GTK_DIALOG_MODAL, type, GTK_BUTTONS_YES_NO, "%s", head);
    int r;
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(m), "%s", body);
    gtk_dialog_set_default_response(GTK_DIALOG(m), GTK_RESPONSE_NO);
    r = gtk_dialog_run(GTK_DIALOG(m));
    gtk_widget_destroy(m);
    return r == GTK_RESPONSE_YES;
}

static void set_up(void)
{
    char bad[1024], t[2048];
    int n = mismatched(bad, sizeof bad, "\n");
    GtkWidget *r;
    s_unchecked = n > 0;
    if (n) {
        snprintf(t, sizeof t, "%s\n\n%s is made for the dumps whose MD5s it lists. A file that does not match may be another "
                              "version of the game, a modified copy or a bad dump: the setup may fail, or the game may not work "
                              "properly.\n\nUse %s anyway?", bad, rb_game_name(RB_GAME), n == 1 ? "it" : "them");
        if (!ask(GTK_MESSAGE_WARNING, n == 1 ? "This file does not match" : "These files do not match", t))
            return;
    }
    s_cancel = 0;
    s_working = 1;
    clear_page();
    snprintf(t, sizeof t, "Setting up %s", rb_game_name(RB_GAME));
    title(s_page_box, t);
    s_bar = gtk_progress_bar_new();
    gtk_widget_set_margin_top(s_bar, 20);
    gtk_box_pack_start(GTK_BOX(s_page_box), s_bar, FALSE, FALSE, 0);
    s_status = text(s_page_box, "Starting");
    r = buttons();
    s_cancel_btn = button(r, "_Cancel", G_CALLBACK(on_cancel), 0);
    show_page();
    g_thread_unref(g_thread_new("setup", work_thread, NULL));
}

/* ---- 3: the result ------------------------------------------------------------------------------ */
static void on_play(void)
{
    char exe[2200];
    char *argv[2] = { exe, NULL };
    GError *e = NULL;
    snprintf(exe, sizeof exe, "%s/%s", g_here, rb_game_name(RB_GAME));
    if (g_spawn_async(g_here, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, &e)) {
        gtk_widget_destroy(s_win);
        return;
    }
    fprintf(stderr, "%s\n", e->message);
    g_error_free(e);
}

/* a launcher among the player's applications (~/.local/share/applications): the desktop's menus list it, and
 * so does Steam's Add a Non-Steam Game */
static void on_add_apps(GtkButton *b)
{
    static const char *const id[] = { "boss-rally-64", "top-gear-rally", "top-gear-rally-remastered" };   /* (the window's class) */
    const char *name = rb_game_name(RB_GAME);
    char dir[2048], to[2300], exec[4400];
    char *text;
    const char *p;
    size_t n = 0;
    GtkWidget *m;
    int ok;
    snprintf(dir, sizeof dir, "%s/applications", g_get_user_data_dir());
    g_mkdir_with_parents(dir, 0755);
    snprintf(to, sizeof to, "%s/%s.desktop", dir, id[RB_GAME]);
    for (p = g_here; *p && n < sizeof exec - 8; p++) {      /* (a quoted argument, in a string value) */
        if (*p == '%')
            exec[n++] = '%';
        else if (strchr("\"`$\\", *p)) {
            exec[n++] = '\\';
            exec[n++] = '\\';
            if (*p == '\\')
                exec[n++] = '\\';
        }
        exec[n++] = *p;
    }
    exec[n] = 0;
    text = g_strdup_printf("[Desktop Entry]\nType=Application\nName=%s\nExec=\"%s/%s\"\nIcon=%s/icon.png\nTerminal=false\n"
                           "Categories=Game;SportsGame;\nStartupWMClass=%s\n", name, exec, name, g_data, id[RB_GAME]);
    ok = g_file_set_contents(to, text, -1, NULL);
    g_free(text);
    if (ok)
        chmod(to, 0755);
    m = gtk_message_dialog_new(GTK_WINDOW(s_win), GTK_DIALOG_MODAL, ok ? GTK_MESSAGE_INFO : GTK_MESSAGE_ERROR,
                               GTK_BUTTONS_OK, ok ? "%s is in your applications" : "Could not add %s to your applications", name);
    if (ok)
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(m),
            "Find it in your desktop's menu. In Steam: Games > Add a Non-Steam Game to My Library, then tick it. Leave the game's "
            "folder where it is.");
    gtk_dialog_run(GTK_DIALOG(m));
    gtk_widget_destroy(m);
    if (ok)
        gtk_widget_set_sensitive(GTK_WIDGET(b), FALSE);
}

static void page_result(void)
{
    GtkWidget *r, *w;
    char t[2300], bad[1024], *m;
    clear_page();
    if (s_result) {
        snprintf(t, sizeof t, "%s is ready", rb_game_name(RB_GAME));
        title(s_page_box, t);
        gtk_box_pack_start(GTK_BOX(s_page_box), label(RB_GAME == RB_TOP_GEAR_RALLY
            ? "<b>The file you chose is no longer needed to play. You can archive it or remove it from this computer.</b>"
            : "<b>The files you chose are no longer needed to play. You can archive them or remove them from this computer.</b>", 1),
            FALSE, FALSE, 0);
        text(s_page_box, "Keep a copy somewhere: you would need it again to set the game up on another computer or device. Updates to "
                         "the game do not need it.");
        /* what the game has beyond the original's own screens (ports/: PORT.md, README.md) */
        text(s_page_box, RB_GAME == RB_BOSS_RALLY
             ? "Alt+Enter switches to full screen and back. A controller works as it is plugged in."
             : RB_GAME == RB_REMASTERED
             ? "Alt+Enter switches to full screen and back. A controller works as it is plugged in (on a Steam Deck, its own controls). "
               "Escape opens the pause screen, with the controls, graphics and sound; Quit Game is there too."
             : "Alt+Enter switches to full screen and back. A controller works as it is plugged in; Options, Keys and Pad sets the keys "
               "and pad buttons; Escape on the main menu, or the pause menu's Exit Game, quits. To play another cartridge's game, "
               "start it with --setup.");
        text(s_page_box, "Add to Applications puts it in your desktop's menu, where Steam's Add a Non-Steam Game finds it (on a Steam "
                         "Deck, it then plays in Game Mode).");
        m = g_markup_printf_escaped("The game's data is in:\n<tt>%s</tt>", g_data);
        w = label(m, 0);
        g_free(m);
        gtk_label_set_ellipsize(GTK_LABEL(w), PANGO_ELLIPSIZE_MIDDLE);
        gtk_box_pack_start(GTK_BOX(s_page_box), w, FALSE, FALSE, 0);
        r = buttons();
        gtk_widget_grab_default(button(r, "_Play", G_CALLBACK(on_play), 1));
        button(r, "_Add to Applications", G_CALLBACK(on_add_apps), 0);
        button(r, "_Quit", G_CALLBACK(on_quit), 0);
        show_page();
        return;
    }
    if (s_cancel) {
        title(s_page_box, "The setup was cancelled");
        text(s_page_box, "Nothing was left behind.");
    } else {
        snprintf(t, sizeof t, "%s could not be set up", rb_game_name(RB_GAME));
        title(s_page_box, t);
        m = g_markup_printf_escaped("<span foreground='#c00000'>Error: %s</span>", s_err);
        gtk_box_pack_start(GTK_BOX(s_page_box), label(m, 1), FALSE, FALSE, 0);
        g_free(m);
        if (s_unchecked) {
            mismatched(bad, sizeof bad, ", ");
            snprintf(t, sizeof t, "Files that do not match were used (%s), which is the likely cause. Choose the matching dumps and "
                                  "try again.", bad);
            text(s_page_box, t);
        }
    }
    r = buttons();
    button(r, "_Back", G_CALLBACK(page_dumps), 1);
    button(r, "_Quit", G_CALLBACK(on_quit), 0);
    show_page();
}

/* ---- the window ------------------------------------------------------------------------------ */
static gboolean on_close(void)
{
    if (s_working) {                   /* it stops first, and cleans up after itself */
        on_cancel();
        return TRUE;
    }
    return FALSE;
}

int main(int argc, char **argv)
{
    static const char *const o[K_N] = { "--bin", "--cue", "--rom", "--rom-jpn" };
    char icon[2200];
    int i, k;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--go"))
            s_go = 1;
        for (k = 0; k < K_N; k++)
            if (!strcmp(argv[i], o[k]) && i + 1 < argc) {
                snprintf(s_file[k], sizeof s_file[k], "%s", argv[++i]);
                break;
            }
    }
    where_init();
    if (!gtk_init_check(&argc, &argv)) {
        fprintf(stderr, "%s: no display to ask for its files on\n", rb_game_name(RB_GAME));
        return 1;
    }
    s_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(s_win), rb_game_name(RB_GAME));
    gtk_window_set_default_size(GTK_WINDOW(s_win), 640, RB_GAME == RB_REMASTERED ? 640 : 420);
    if (rb_host_icon(icon, sizeof icon))
        gtk_window_set_icon_from_file(GTK_WINDOW(s_win), icon, NULL);
    g_signal_connect(s_win, "delete-event", G_CALLBACK(on_close), NULL);
    g_signal_connect(s_win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    page_dumps();
    gtk_main();
    return 0;
}
