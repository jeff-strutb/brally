/* br_os.h: what the game asks of the system (platform/common/br_os.c).
 *
 * The game runs a few threads (the network's, the sound tick's) and guards
 * its shared records with mutexes.
 *
 * The clock is milliseconds and a counter since the start; under BR_VCLOCK
 * both are virtual and a read on the main thread moves them (br_os.c).
 *
 * Force-included into the core. */
#ifndef BR_OS_H
#define BR_OS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* mutexes, signals and threads.  The game guards its shared records with
 * mutexes (held by one thread at a time, taken again by that thread without
 * waiting), wakes and stops its threads with signals (set by one thread, taken
 * and cleared by the one that waits), and runs a few threads.  A handle is a
 * small number carried in a pointer-sized value (br_os.c says why). */
typedef void *BrMutex;
typedef void *BrSignal;
typedef void *BrThread;

BrMutex  br_mutex_new(void);
void     br_mutex_lock(BrMutex m);
void     br_mutex_unlock(BrMutex m);
void     br_mutex_lock2(BrMutex a, BrMutex b);                /* both, at once */
int      br_mutex_lock_unless(BrMutex m, BrSignal quit);      /* 1 locked; 0 quit was signalled, not locked */
void     br_mutex_free(BrMutex m);
BrSignal br_signal_new(void);
void     br_signal_set(BrSignal s);
int      br_signal_wait2(BrSignal first, BrSignal second);    /* waits for one, clears it: 0 first, 1 second */
void     br_signal_free(BrSignal s);
BrThread br_thread_start(uint32_t (*fn)(void *), void *arg);
void     br_thread_join(BrThread t);
void     br_thread_free(BrThread t);
void     br_thread_exit(void);                                /* the calling thread ends */

/* Remastered's patch to the network code still names these two */
static inline void br_os_wait(BrMutex m, uint32_t ms) { (void)ms; br_mutex_lock(m); }
static inline void br_os_release(BrMutex m) { br_mutex_unlock(m); }

/* a lock kept in a block of the game's own (at least a pointer's size) */
void br_os_lock_init(void *cs);
void br_os_lock(void *cs);
void br_os_unlock(void *cs);
void br_os_lock_free(void *cs);

/* the clock */
uint32_t br_os_ms(void);
int64_t  br_os_ticks(void);         /* a counter since the start ... */
int64_t  br_os_tick_hz(void);       /* ... and its ticks a second */
void     br_os_sleep(uint32_t ms);

/* The window, and what happens to it. The host's events, what the game
 * defers to itself and its timers are calls the main loop runs one at a
 * time (br_os_poll), between frames. */
typedef void (*br_os_call)(uintptr_t a, intptr_t b);

typedef struct BrOsHandlers {
    void (*focus)(int on);            /* the player switched to the game's window (1) or away from it (0) */
    void (*character)(uint32_t ch);   /* a character typed */
    void (*cd_ended)(int device);     /* the CD music reached the end of what it was playing */
    void (*ear_cd)(int event);        /* the EAR sound system finished a CD track */
} BrOsHandlers;

void *br_os_window_open(int cx, int cy, const char *title, const BrOsHandlers *h);
void  br_os_window_show(void);
/* fn(a, b) runs from the main loop, in order (any thread may defer) */
void  br_os_defer(br_os_call fn, uintptr_t a, intptr_t b);
/* fn runs every ms milliseconds; set again it starts over */
void  br_os_every(br_os_call fn, uint32_t ms);
void  br_os_every_stop(br_os_call fn);
/* the next queued call, run; 0 when there is none */
int   br_os_poll(void);
/* waits until a call is queued or the game is asked to quit */
void  br_os_idle(void);
void  br_os_quit(int code);
int   br_os_quit_asked(void);
/* events the platform's audio raises for the game's handlers above */
void  br_os_cd_ended(int device);
void  br_os_ear_cd(int event);

/* the keyboard by the game's key numbers (the Windows virtual keys) */
int   br_os_key_held(int vk);
int   br_os_key_pressed(int vk);       /* went down since last asked; asking clears it */
int   br_os_message_box(const char *text, const char *caption);

/* the game's text: the string table of the resource DLL on its CD, read in
 * once (0 when the file is not there) and then asked by number */
int   br_os_text_load(const char *path);
int   br_os_text(unsigned id, char *out, int n);     /* the text's length, 0 when there is none */
void  br_os_text_free(void);

/* the machine */
void     br_os_debug(const char *s);
int      br_os_strlen(const char *s);
int      br_os_user_name(char *out, uint32_t *n);
/* whether drive (1 = A:) is the CD drive with the game disc's kind of medium in it, and its label */
void     br_os_disc_label(char *label, uint32_t n);

#ifdef __cplusplus
}
#endif
#endif
