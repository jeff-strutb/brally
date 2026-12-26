/* host_phone.h: HOST_PHONE: 1 on an iPhone, an iPad and on Android, 0 on a
 * desktop.  There the game is played by touch in one pair of hands, has the whole
 * screen, and does not close itself. */
#ifndef HOST_PHONE_H
#define HOST_PHONE_H

#ifdef __APPLE__
#include <TargetConditionals.h>
#define HOST_PHONE TARGET_OS_IPHONE
#elif defined(__ANDROID__)
#define HOST_PHONE 1
#else
#define HOST_PHONE 0
#endif

#endif
