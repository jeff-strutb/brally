/* br_os.h: what the game asks of the system (platform/common/br_os.c).
 *
 * The game runs a few threads (the network's, the sound tick's) and guards
 * its shared records with mutexes and events, waiting on one or two at a
 * time. An object is a small number, as the game keeps it in a 32-bit field
 * of its records; a wait answers which object it got (BR_OS_WAIT_OBJECT_0
 * plus its index), BR_OS_WAIT_TIMEOUT or BR_OS_WAIT_FAILED.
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

#define BR_OS_FOREVER        0xFFFFFFFFu
#define BR_OS_WAIT_OBJECT_0  0u
#define BR_OS_WAIT_TIMEOUT   0x102u
#define BR_OS_WAIT_FAILED    0xFFFFFFFFu

/* objects */
void    *br_os_mutex(int owned);
void    *br_os_event(int manual, int initial);
void    *br_os_thread(uint32_t (*fn)(void *), void *arg, uint32_t *id);
int      br_os_set(void *event);
int      br_os_release(void *mutex);
uint32_t br_os_wait(void *h, uint32_t ms);
uint32_t br_os_wait_many(uint32_t n, void *const *h, int all, uint32_t ms);
int      br_os_close(void *h);
void     br_os_thread_exit(uint32_t code);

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

/* the game's text: the string table of the resource DLL on its CD */
void *br_os_strings_open(const char *path);
int   br_os_string(void *strings, unsigned id, char *out, int n);
void  br_os_strings_close(void *strings);

/* the machine */
void     br_os_debug(const char *s);
int      br_os_strlen(const char *s);
int      br_os_user_name(char *out, uint32_t *n);
/* whether drive (1 = A:) is the CD drive with the game disc's kind of medium in it, and its label */
int      br_os_disc_in_drive(int drive, char *label, uint32_t n);

#ifdef __cplusplus
}
#endif
#endif
