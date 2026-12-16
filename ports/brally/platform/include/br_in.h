/* br_in.h: the game's input devices (platform/common/br_in.c).
 *
 * The keyboard, the mouse and one game controller, read straight from the
 * host into the blocks the game keeps its input in (the game's own layouts:
 * 256 key bytes, 16 mouse bytes, the pad's 0x110).  A device is a number, and
 * the game asks whether it is there; nothing is opened, held or let go of.
 *
 * Force-included into the core. */
#ifndef BR_IN_H
#define BR_IN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { BR_IN_KEYBOARD = 1, BR_IN_MOUSE, BR_IN_PAD };

/* whether the device is there to read: the keyboard and the mouse always, the
 * pad too (it reads centred while none is connected) */
int  br_in_have(int dev);

/* the keys held now, by scan code, 0x80 in the byte of one that is down */
void br_in_keys(uint8_t keys[256]);

/* the mouse since the last read: movement x, y, z (3 x int32) and four button
 * bytes, 0x80 for one that was down (a press that came and went counts) */
void br_in_mouse(uint8_t block[16]);

/* the pad now, n bytes of the block the game reads: three axes (int32, x y z
 * within the ranges set), the POVs at 0x20, the buttons at 0x30 (0x80 down) */
void br_in_pad(uint8_t *block, uint32_t n);
void br_in_pad_range(int axis, int32_t lo, int32_t hi);    /* axis 0 x, 1 y, 2 z */

/* the pad's rumble (force feedback): whether it can, and a shake for so many
 * microseconds (0 stops it) */
int  br_in_can_rumble(void);
void br_in_rumble(uint32_t us);

#ifdef __cplusplus
}
#endif
#endif
