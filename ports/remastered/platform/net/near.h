/* near.h: between near.c, which has the packets, and the system's half, which has the radio: near_ios.m for Bluetooth and
 * direct_ios.m for Wi-Fi without a network. A link by Bluetooth is a stream of bytes to another phone, both ways; one by
 * Wi-Fi carries packets as they are. */
#ifndef RM_NEAR_H
#define RM_NEAR_H

#include "host.h"
#include "net_sock.h"

/* What the phones know each other by: a service, and in it a value to be read, the number (PSM, two bytes, low one
   first) of the L2CAP channel that the host listens on. */
#define NEAR_SERVICE    "9C4E0001-3A7B-4D21-8F60-5447524D4E54"
#define NEAR_PSM        "9C4E0002-3A7B-4D21-8F60-5447524D4E54"

enum {
    NEAR_FRAME = RM_NEAR_MAX + 2,     /* a packet on its way: its length before it, low byte first */
    NEAR_LINGER_MS = 300                /* links stay this long after RM_NEAR_OFF, for the last words */
};

/* ---- near.c, for the system's half; from any thread ---- */
enum { NEAR_BLUETOOTH, NEAR_WIFI };
int  near_link_up(int kind);            /* a new link's number, or 0: there are enough */
void near_link_down(int link);
/* bytes that have come; 0: they make no sense, or the link is down, and it is to be closed */
int  near_link_in(int link, const uint8_t *p, int n);
void near_packet_in(int link, const uint8_t *p, int n);         /* the same for a packet by itself, without a frame */
/* the next packet to write, as a frame of at most NEAR_FRAME bytes: its size, 0 when none comes within wait_ms, or
   -1 when the link is down */
int  near_link_out(int link, uint8_t *p, uint32_t wait_ms);

/* ---- the system's half, for near.c; from the game's thread, and none of them waits ---- */
/* mode: RM_NEAR_... ; alone: there is no network either, so it is worth asking for Bluetooth to be turned on */
void near_sys_set(int mode, int alone);
void near_sys_wake(int link);           /* near_link_out has something */
void near_sys_drop(int link);           /* it is to be closed */

#endif
