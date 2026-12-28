/* host_android.c: the Android host: what the platform layer asks of the
 * operating system (ports/brally/platform/host/host.h) that host/posix does
 * not already give, for an activity (java/, over SDL 3's): the window, the
 * keys, the touch controls' pad, sound out, the packaged data and the saves.
 * SDL is linked statically into the game's one library; host/sdl gives the
 * game controllers and the FLAC decoder.
 *
 * It is one host, as host/macos is on the Mac: the games share it through the
 * multiplexer (platform/mux.c).
 *
 * Three kinds of thread meet here:
 *   the activity's   calls the Java_... routines below: the window comes,
 *                    changes its size or goes, the program is used or not,
 *                    fingers move (TouchView.java)
 *   SDL's            the program's own main thread (rm_main): it takes the
 *                    events, those of SDL (keys) and those the activity's
 *                    thread left in the queue
 *   the renderers'   each draws on the window while its game is in front
 *                    (render/vulkan: window_follow)
 *
 * The system takes the window away as soon as the activity's thread has
 * answered, so that thread waits a moment for the renderers to let go of it.
 * While the program is not on the screen SDL's thread sleeps in SDL's queue
 * and the sound is closed (SDL_HINT_ANDROID_BLOCK_ON_PAUSE, its default).
 *
 *   the data  the cartridges' (tgrdata.bin, tgrdata-jpn.bin) and the music
 *             (music/cd/trackNN.flac) are read where they lie in the package,
 *             which keeps them uncompressed; Boss Rally's disc, which it reads
 *             as files, is put in the app's folder once (GameActivity.java).
 *             A release has none of it in the package: all of it is in the
 *             app's folder, data, made on the phone (setup_android.c)
 *   stderr    goes to the system's log, tag tgrally */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <fcntl.h>
#include <jni.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>

#include "host.h"
#include "flac_stream.h"
#include "mux.h"
#include "sdl_pads.h"

#define LOG_TAG  "tgrally"
#define JAVA(ret, name) JNIEXPORT ret JNICALL Java_com_strutb_tgrally_GameActivity_##name

int  rm_main(int argc, char **argv);            /* platform/main.c */
void tgr_pack_embed(const void *p, size_t n);
void tgrp_pack_embed(const void *p, size_t n);

/* the games by touch: Top Gear Rally's (platform/mux.c sends each on to the one in use) */
void  rm_tgr_audio_lowpass(int hz);
float rm_tgr_race_speed(void);
void  rm_tgr_pointer(float u, float v, int buttons);

static jclass s_class;                          /* GameActivity, */
static jmethodID s_over, s_multicast;           /* and what is called there */
static AAssetManager *s_assets;
static char s_package[1024];                    /* the .apk */
static char s_files[1024], s_save[1100], s_disc[1100];
static char s_data[1100];                       /* the data made on this phone; "": it is in the package */

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;     /* the queue and the window */

/* ---- the event queue: host_poll_event drains it ---------------------------------- */
#define QMAX 256
static host_event s_q[QMAX];
static int s_qh, s_qt;
static atomic_int s_taken = 1;                  /* all of it is, and what was taken has been dealt with */

static void qpush(const host_event *e)
{
    int n;
    pthread_mutex_lock(&s_lock);
    s_taken = 0;
    n = (s_qt + 1) % QMAX;
    if (n != s_qh) {
        s_q[s_qt] = *e;
        s_qt = n;
    }
    pthread_mutex_unlock(&s_lock);
}

static int qpop(host_event *ev)
{
    int there;
    pthread_mutex_lock(&s_lock);
    there = s_qh != s_qt;
    if (there) {
        *ev = s_q[s_qh];
        s_qh = (s_qh + 1) % QMAX;
    } else {
        s_taken = 1;
    }
    pthread_mutex_unlock(&s_lock);
    return there;
}

/* The activity's thread, before the program is put to rest: SDL's thread knows
 * of all that was queued, first of all that the program is not used any more,
 * for it sleeps after this.  (Not waited for long: at the start it does not
 * look yet) */
static void queue_taken(void)
{
    int i;
    for (i = 0; !s_taken && i < 100; i++)
        host_sleep_ms(2);
}

/* SDL's thread, which may wait for an event of SDL's, looks at the queue */
static void wake(void)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_USER;
    SDL_PushEvent(&e);
}

/* ---- the program's start --------------------------------------------------------- */
/* what the program writes to stderr, a line at a time, into the system's log */
static void *log_main(void *v)
{
    FILE *f = fdopen((int)(intptr_t)v, "r");
    char line[1024];
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        __android_log_write(ANDROID_LOG_INFO, LOG_TAG, line);
    }
    return NULL;
}

static void take_string(JNIEnv *env, jstring j, char *out, size_t n)
{
    const char *s = (*env)->GetStringUTFChars(env, j, NULL);
    snprintf(out, n, "%s", s ? s : "");
    if (s)
        (*env)->ReleaseStringUTFChars(env, j, s);
}

JAVA(void, begin)(JNIEnv *env, jclass cls, jstring files, jstring package, jobject assets)
{
    int p[2];
    if (s_class)
        return;
    s_class = (jclass)(*env)->NewGlobalRef(env, cls);
    s_over = (*env)->GetStaticMethodID(env, cls, "over", "()V");
    s_multicast = (*env)->GetStaticMethodID(env, cls, "multicast", "(Z)V");
    s_assets = AAssetManager_fromJava(env, (*env)->NewGlobalRef(env, assets));
    take_string(env, files, s_files, sizeof s_files);
    take_string(env, package, s_package, sizeof s_package);
    snprintf(s_save, sizeof s_save, "%s/save", s_files);
    snprintf(s_disc, sizeof s_disc, "%s/data/setup.txt", s_files);
    if (access(s_disc, R_OK) == 0)
        snprintf(s_data, sizeof s_data, "%s/data", s_files);
    snprintf(s_disc, sizeof s_disc, "%s/disc", s_data[0] ? s_data : s_files);
    if (pipe(p) == 0) {
        setvbuf(stderr, NULL, _IOLBF, 0);
        dup2(p[1], STDERR_FILENO);
        close(p[1]);
        host_thread_start(log_main, (void *)(intptr_t)p[0]);
    }
}

JAVA(void, setting)(JNIEnv *env, jclass cls, jstring name, jstring value)
{
    char n[256], v[2048];
    (void)cls;
    take_string(env, name, n, sizeof n);
    take_string(env, value, v, sizeof v);
    setenv(n, v, 1);
}

/* a cartridge's converted data, where it lies in the package or the app's folder (it stays there) */
static void pack(const char *name, void (*embed)(const void *, size_t))
{
    AAsset *a;
    const void *p;
    if (s_data[0]) {
        char path[1200];
        struct stat st;
        int fd;
        snprintf(path, sizeof path, "%s/%s", s_data, name);
        fd = open(path, O_RDONLY | O_CLOEXEC);
        p = fd >= 0 && fstat(fd, &st) == 0 ? mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
        if (fd >= 0)
            close(fd);
        if (p != MAP_FAILED)
            embed(p, (size_t)st.st_size);
        else
            fprintf(stderr, "host: cannot read %s\n", path);
        return;
    }
    a = AAssetManager_open(s_assets, name, AASSET_MODE_BUFFER);
    p = a ? AAsset_getBuffer(a) : NULL;
    if (p)
        embed(p, (size_t)AAsset_getLength64(a));
    else
        fprintf(stderr, "host: no %s in the package\n", name);
}

/* SDL's thread: the program.  Its arguments last as long as it does */
JAVA(void, play)(JNIEnv *env, jclass cls, jobjectArray given)
{
    int n = (*env)->GetArrayLength(env, given), i;
    char **argv = (char **)calloc((size_t)n + 2, sizeof *argv);
    (void)cls;
    argv[0] = strdup(LOG_TAG);
    for (i = 0; i < n; i++) {
        jstring j = (jstring)(*env)->GetObjectArrayElement(env, given, i);
        char s[1024];
        take_string(env, j, s, sizeof s);
        argv[i + 1] = strdup(s);
        (*env)->DeleteLocalRef(env, j);
    }
    SDL_SetMainReady();
    pack("tgrdata.bin", tgr_pack_embed);
    pack("tgrdata-jpn.bin", tgrp_pack_embed);
    _Exit(rm_main(n + 1, argv));
}

void host_set_app_name(const char *dir, const char *title) { (void)dir; (void)title; }

const char *host_save_dir(void)     { return s_save; }
const char *host_resource_dir(void) { return s_data[0] ? s_data : s_files; }
const char *host_cd_dir(void)       { return s_disc; }
const char *host_game_dir(void)     { return s_disc; }

void host_init(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    host_mkdir(s_save);
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");   /* (text is typed on a real one, or picked on the game's screen) */
    if (!SDL_Init(SDL_INIT_VIDEO))
        fprintf(stderr, "host: SDL: %s\n", SDL_GetError());
    sdl_pads_init(0);
}

/* ---- the window ------------------------------------------------------------------ */
static SDL_Window *s_win;               /* SDL's, for its events (SDL's thread alone) */
static ANativeWindow *s_native;         /* the system's, while there is one: under s_lock */
static int s_native_w, s_native_h;      /* its size; the last one's while there is none */
static atomic_int s_there, s_on;        /* there is a window; the activity is on the screen */
static atomic_int s_surfaces;           /* the renderers' surfaces alive on it (one, but for a moment) */

/* the renderers let go of the window: each at its next present, which a game
 * that is paused may not come to.  (A surface left on a window that has gone
 * draws nowhere, and is let go when its game goes on) */
static void window_let_go(void)
{
    int i;
    for (i = 0; s_surfaces > 0 && i < 100; i++)
        host_sleep_ms(3);
}

/* The activity's thread: a window, or an old one in another size; NULL: it goes, once this returns */
JAVA(void, window)(JNIEnv *env, jclass cls, jobject surface, jint w, jint h)
{
    ANativeWindow *now = surface ? ANativeWindow_fromSurface(env, surface) : NULL, *was;
    int same;
    (void)cls;
    pthread_mutex_lock(&s_lock);
    was = s_native;
    same = now == was;
    s_there = now != NULL;
    s_native = now;
    if (now) {
        s_native_w = w;
        s_native_h = h;
    }
    pthread_mutex_unlock(&s_lock);
    if (!same && was) {
        queue_taken();
        window_let_go();
    }
    if (was)                            /* (the old one, or the same one's second hold) */
        ANativeWindow_release(was);
}

/* The activity's thread: on the screen, or not */
JAVA(void, seen)(JNIEnv *env, jclass cls, jboolean on)
{
    (void)env;
    (void)cls;
    s_on = on != 0;
    if (!on)
        queue_taken();
}

JAVA(void, focus)(JNIEnv *env, jclass cls, jboolean on)
{
    static int was = -1;
    host_event e;
    (void)env;
    (void)cls;
    if (was == (on != 0))
        return;
    was = on != 0;
    memset(&e, 0, sizeof e);
    e.type = HOST_EV_FOCUS;
    e.down = was;
    qpush(&e);
    wake();
}

int host_window_open(int width, int height, const char *title)
{
    if (s_win)
        return 1;
    /* (the size is the screen's, whatever is asked for) */
    s_win = SDL_CreateWindow(title ? title : "Top Gear Rally Remastered", width, height,
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!s_win) {
        fprintf(stderr, "host: window: %s\n", SDL_GetError());
        return 0;
    }
    SDL_StartTextInput(s_win);
    return 1;
}

void host_window_close(void)
{
    if (s_win) {
        SDL_DestroyWindow(s_win);
        s_win = NULL;
    }
}

/* (any thread) */
int host_window_visible(void) { return s_on && s_there; }

void host_window_lock_aspect(int lock) { (void)lock; }   /* the screen's shape is fixed, */
void host_window_fullscreen(int on) { (void)on; }        /* and an app has the whole of it */
int  host_window_fullscreen_now(void) { return 1; }

/* the ANativeWindow there is now, or NULL */
void *host_window_handle(void)
{
    ANativeWindow *w;
    pthread_mutex_lock(&s_lock);
    w = s_native;
    pthread_mutex_unlock(&s_lock);
    return w;
}

void host_window_pixels(int *w, int *h)
{
    pthread_mutex_lock(&s_lock);
    *w = s_native_w;
    *h = s_native_h;
    pthread_mutex_unlock(&s_lock);
}

void host_present(const uint32_t *argb, int w, int h) { (void)argb; (void)w; (void)h; }   /* Vulkan presents itself */

/* the instance extensions a surface on the window needs (render/vulkan asks as on Linux) */
int host_linux_vk_extensions(const char *const **names, uint32_t *n)
{
    static const char *const k[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME };
    *names = k;
    *n = 2;
    return 1;
}

/* a VkSurfaceKHR on window, which must be the one there is; 0 while there is
 * none, or while another game's renderer still has it.  (Made under the lock:
 * the window cannot go meanwhile; the surface has a hold on it of its own) */
int host_linux_vk_surface(void *window, void *instance, void *surface)
{
    VkAndroidSurfaceCreateInfoKHR si = { VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR };
    PFN_vkCreateAndroidSurfaceKHR make =
        instance ? (PFN_vkCreateAndroidSurfaceKHR)vkGetInstanceProcAddr((VkInstance)instance, "vkCreateAndroidSurfaceKHR") : NULL;
    int ok = 0;
    if (!make || !window)
        return 0;
    pthread_mutex_lock(&s_lock);
    if (window == s_native && s_surfaces == 0) {
        si.window = s_native;
        ok = make((VkInstance)instance, &si, NULL, (VkSurfaceKHR *)surface) == VK_SUCCESS;
        if (ok)
            s_surfaces++;
    }
    pthread_mutex_unlock(&s_lock);
    return ok;
}

void host_android_surface_gone(void) { s_surfaces--; }

/* (for the ports' other renderers, which are not built here) */
void *host_linux_gl_open(void *window) { (void)window; return NULL; }
void *host_linux_gl_proc(const char *name) { (void)name; return NULL; }
void  host_linux_gl_swap(void *window) { (void)window; }

/* ---- the events ------------------------------------------------------------------- */
#include "sdl_keys.h"                   /* k_keys */

static void key_event(SDL_Scancode sc, int down)
{
    size_t i;
    for (i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
        if (k_keys[i].sc == sc) {
            host_event e;
            memset(&e, 0, sizeof e);
            e.type = HOST_EV_KEY;
            e.vk = k_keys[i].vk;
            e.scan = k_keys[i].dik;
            e.down = down;
            qpush(&e);
            return;
        }
}

static void char_event(int ch)
{
    host_event e;
    memset(&e, 0, sizeof e);
    e.type = HOST_EV_CHAR;
    e.ch = ch;
    qpush(&e);
}

/* the system's Back, a gesture or a button: Escape's key */
JAVA(void, back)(JNIEnv *env, jclass cls, jboolean down)
{
    static int button;                  /* what the press was goes for its letting go */
    (void)env;
    (void)cls;
    if (down)
        button = s_win && rm_touch_state() & RM_TOUCH_BACK;
    if (button) {                       /* the back button on the screen, where there is one */
        if (down)
            rm_touch_back();
        return;
    }
    key_event(SDL_SCANCODE_ESCAPE, down != 0);
    if (down)
        char_event(0x1B);
    wake();
}

static void translate(const SDL_Event *ev)
{
    host_event e;
    size_t i;
    SDL_Scancode sc;
    switch (ev->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (ev->key.repeat)
            break;
        if (ev->key.scancode == SDL_SCANCODE_AC_BACK && rm_touch_state() & RM_TOUCH_BACK) {
            if (ev->type == SDL_EVENT_KEY_DOWN)
                rm_touch_back();
            break;
        }
        sc = ev->key.scancode == SDL_SCANCODE_AC_BACK ? SDL_SCANCODE_ESCAPE : ev->key.scancode;
        key_event(sc, ev->type == SDL_EVENT_KEY_DOWN);
        /* Enter, Backspace and Escape are characters too (text input gives none) */
        if (ev->type == SDL_EVENT_KEY_DOWN) {
            if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER)
                char_event(0x0D);
            else if (sc == SDL_SCANCODE_BACKSPACE)
                char_event(0x08);
            else if (sc == SDL_SCANCODE_ESCAPE)
                char_event(0x1B);
        }
        break;
    case SDL_EVENT_TEXT_INPUT:
        for (i = 0; ev->text.text[i]; i++) {
            unsigned char c = (unsigned char)ev->text.text[i];
            if (c >= 0x20 && c < 0x7F)
                char_event(c);
        }
        break;
    case SDL_EVENT_QUIT:
        memset(&e, 0, sizeof e);
        e.type = HOST_EV_CLOSE;
        qpush(&e);
        break;
    default:
        break;
    }
}

int host_poll_event(host_event *ev, uint32_t wait_ms)
{
    SDL_Event e;
    while (SDL_PollEvent(&e))
        translate(&e);
    if (qpop(ev))
        return 1;
    if (wait_ms && SDL_WaitEventTimeout(&e, wait_ms == 0xFFFFFFFFu ? -1 : (Sint32)wait_ms))
        translate(&e);
    return qpop(ev);
}

void host_message_box(const char *text, const char *caption)
{
    fprintf(stderr, "%s: %s\n", caption ? caption : "Top Gear Rally Remastered", text ? text : "");
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, caption ? caption : "Top Gear Rally Remastered",
                             text ? text : "", s_win);
}

/* ---- the pad: touch (TouchView.java) ----------------------------------------------- */
#define REVERSE_BELOW_KPH 3.0f
static struct { float steer; int gas, brake, reversing; } s_touch;     /* under s_lock */

static int boss_rally(void) { return mux_front_game() == MUX_BR; }

JAVA(void, wheel)(JNIEnv *env, jclass cls, jboolean gas, jfloat steer, jboolean brake)
{
    (void)env;
    (void)cls;
    pthread_mutex_lock(&s_lock);
    s_touch.gas = gas != 0;
    s_touch.steer = gas ? steer : 0;
    s_touch.brake = brake != 0;
    pthread_mutex_unlock(&s_lock);
}

int host_pad_read(host_pad *p)
{
    float kph = 0;
    int braking;
    memset(p, 0, sizeof *p);
    p->pov = -1;
    pthread_mutex_lock(&s_lock);
    braking = s_touch.brake;
    pthread_mutex_unlock(&s_lock);
    if (braking && !boss_rally())
        kph = rm_tgr_race_speed();
    pthread_mutex_lock(&s_lock);
    p->x = s_touch.gas ? s_touch.steer : 0;
    if (!s_touch.brake) {
        s_touch.reversing = 0;
        p->buttons = s_touch.gas ? 1u << 0 : 0;
    } else if (boss_rally()) {
        p->buttons = 1u << 2;                   /* its reverse: brakes, then backs up */
    } else {
        /* Top Gear Rally reverses only from a standstill: A, the stick pulled
           back; until then the pedal is the brake, B */
        if (kph < REVERSE_BELOW_KPH)
            s_touch.reversing = 1;
        p->y = s_touch.reversing ? 1.0f : 0.0f;
        p->buttons = s_touch.reversing ? 1u << 0 : 1u << 1;
    }
    pthread_mutex_unlock(&s_lock);
    return 1;
}

/* the i-th pad: 0 the touch controls, then each game controller in the order
 * they were connected, as on the iPhone (controls.h) */
int host_pad_read_n(int i, host_pad *p) { return i == 0 ? host_pad_read(p) : sdl_pads_read(i - 1, p); }
int host_pad_can_rumble(int i) { return i > 0 && sdl_pads_can_rumble(i - 1); }
int host_pad_rumble(int i, int on) { return i > 0 && sdl_pads_rumble(i - 1, on); }
int host_pad_name_n(int i, char *buf, int n)
{
    if (i > 0)
        return sdl_pads_name(i - 1, buf, n);
    snprintf(buf, n > 0 ? (size_t)n : 0, "Touch");
    return n > 0;
}

/* ---- the rest of the touch controls ------------------------------------------------- */
/* what a finger is, now: mux.h's RM_TOUCH_* */
JAVA(jint, touching)(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return s_win ? rm_touch_state() : 0;        /* (not begun yet) */
}

JAVA(void, tap)(JNIEnv *env, jclass cls, jfloat u, jfloat v)
{
    (void)env;
    (void)cls;
    rm_touch_tap(u, v);
}

JAVA(void, swipe)(JNIEnv *env, jclass cls, jfloat dx, jfloat dy)
{
    (void)env;
    (void)cls;
    rm_touch_swipe(dx, dy);
}

JAVA(void, pause)(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    rm_touch_pause();
}

JAVA(void, backButton)(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    rm_touch_back();
}

JAVA(void, pointer)(JNIEnv *env, jclass cls, jfloat u, jfloat v, jint buttons)
{
    (void)env;
    (void)cls;
    rm_tgr_pointer(u, v, buttons);
}

JAVA(void, lowpass)(JNIEnv *env, jclass cls, jint hz)
{
    (void)env;
    (void)cls;
    rm_tgr_audio_lowpass(hz);
}

/* ---- sound out: an SDL audio stream pulling the platform's mixer ------------------- */
static SDL_AudioStream *s_out;
static host_audio_fn s_afn;
static void *s_auser;
static atomic_int s_quiet;

JAVA(void, quiet)(JNIEnv *env, jclass cls, jboolean on)
{
    (void)env;
    (void)cls;
    s_quiet = on != 0;
}

static void SDLCALL pull(void *user, SDL_AudioStream *st, int want, int total)
{
    float buf[2 * 1024];
    (void)user;
    (void)total;
    while (want > 0) {
        int frames = want / 8;
        if (frames > 1024)
            frames = 1024;
        if (frames <= 0)
            frames = 1;
        s_afn(buf, frames, s_auser);
        if (s_quiet)                    /* (the game's sound goes on, unheard) */
            memset(buf, 0, (size_t)frames * 8);
        SDL_PutAudioStreamData(st, buf, frames * 8);
        want -= frames * 8;
    }
}

int host_audio_open(int rate, host_audio_fn fn, void *user)
{
    SDL_AudioSpec spec;
    if (s_out)
        return 1;
    if (!fn || !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        fprintf(stderr, "host: audio: %s\n", SDL_GetError());
        return 0;
    }
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    spec.freq = rate;
    s_afn = fn;
    s_auser = user;
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    s_out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull, NULL);
    if (!s_out) {
        fprintf(stderr, "host: audio: %s\n", SDL_GetError());
        return 0;
    }
    SDL_ResumeAudioStreamDevice(s_out);
    fprintf(stderr, "host: sound: %s\n", SDL_GetCurrentAudioDriver());
    return 1;
}

void host_audio_close(void)
{
    if (s_out) {
        SDL_DestroyAudioStream(s_out);
        s_out = NULL;
    }
}

/* ---- the music: the CD's tracks, in the package --------------------------------------- */
/* where path's bytes are in the package; 0 when it is not there, or is there compressed */
static int packed_at(const char *path, long *from, long *size)
{
    AAsset *a = s_assets && *path != '/' ? AAssetManager_open(s_assets, path, AASSET_MODE_UNKNOWN) : NULL;
    off64_t at = 0, n = 0;
    struct stat st;
    int fd;
    if (*path == '/') {                 /* (made on this phone) */
        *from = 0;
        *size = stat(path, &st) == 0 ? (long)st.st_size : 0;
        return *size > 0;
    }
    fd = a ? AAsset_openFileDescriptor64(a, &at, &n) : -1;
    if (a)
        AAsset_close(a);
    if (fd < 0)
        return 0;
    close(fd);                          /* (it may share its place with others': each stream opens the package itself) */
    *from = (long)at;
    *size = (long)n;
    return 1;
}

int host_android_track_there(const char *path)
{
    long from, size;
    return packed_at(path, &from, &size);
}

const char *host_music_dir(void)
{
    static char dir[1200];
    char first[1300];
    snprintf(dir, sizeof dir, "%s%smusic/cd", s_data, s_data[0] ? "/" : "");
    snprintf(first, sizeof first, "%s/track02.flac", dir);
    return host_android_track_there(first) ? dir : NULL;
}

FILE *host_stream_file(const char *path, long *from, long *size)
{
    return packed_at(path, from, size) ? fopen(*path == '/' ? path : s_package, "rb") : NULL;
}

/* ---- the network: what others send to everybody on it (net/udp_posix.c) ---------------- */
void host_android_multicast(int on)
{
    static atomic_int n;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    int was = atomic_fetch_add(&n, on ? 1 : -1);
    if (env && s_class && was == (on ? 0 : 1))
        (*env)->CallStaticVoidMethod(env, s_class, s_multicast, (jboolean)(on != 0));
}

/* ---- the end ------------------------------------------------------------------------ */
void host_shutdown(void)
{
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    host_audio_close();
    sdl_pads_quit();
    if (env && s_class)                 /* the activity goes with the program, and is not started again */
        (*env)->CallStaticVoidMethod(env, s_class, s_over);
}
