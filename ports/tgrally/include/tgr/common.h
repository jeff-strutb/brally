/* common.h -- base types for the Top Gear Rally (N64) decomp.
 *
 * The N64 tree is its own project: nothing here includes a PC header, and no
 * PC file includes anything here.  Engine types keep the PC decomp's names
 * (BrVec3, ...) so the two trees read the same, but each tree owns its copy --
 * the 1997 and 1999 sources are not the same source.
 */
#ifndef TGR_COMMON_H
#define TGR_COMMON_H

typedef signed char        s8;
typedef unsigned char      u8;
typedef signed short       s16;
typedef unsigned short     u16;
typedef signed int         s32;
typedef unsigned int       u32;
typedef float              f32;
typedef double             f64;

/* A field of a record another subsystem owns (BrCar's season, pad, model and
 * camera), read as the pointer it holds.  Those fields are TgrAddr until their
 * owner makes them pointers; these take either, so this code does not change
 * with them.  Once none is a TgrAddr, BR_AT(T, f) is f and BR_SET_AT(f, p) is
 * f = p. */
#define BR_AT(T, f) ((T)_Generic((f), unsigned int: tgr_ptr32((unsigned int)(uintptr_t)(f)), default: (f)))
static inline void br_set_at_addr(unsigned int *f, const void *p) { *f = tgr_addr32(p); }
static inline void br_set_at_ptr(void **f, const void *p) { *f = (void *)p; }
#define BR_SET_AT(f, p) _Generic((f), unsigned int: br_set_at_addr, default: br_set_at_ptr)(&(f), (p))
/* the same for a code address: BR_SET_FN(car->xed8, BrCarCamStep) */
static inline void br_set_fn_addr(void *f, void (*fn)(void)) { *(unsigned int *)f = TGR_FA(fn); }
static inline void br_set_fn_ptr(void *f, void (*fn)(void)) { memcpy(f, &fn, sizeof fn); }
#define BR_SET_FN(f, fn) _Generic((f), unsigned int: br_set_fn_addr, default: br_set_fn_ptr)(&(f), (void (*)(void))(fn))

#endif
