/* conv_stubs.c: TEMPORARY, so this branch links before the loaders' conv
 * functions are merged in; each subsystem's own (tgr_conv_startup in its
 * file...) replaces these, and this file goes at the merge. */
#include "pack.h"

void tgr_conv_startup(void) {}
void tgr_conv_tracks(void) {}
void tgr_conv_cars(void) {}
void tgr_conv_models(void) {}
void tgr_conv_front(void) {}
