/* direct_ios.h: direct_ios.m, for near_ios.m, which has near.c's calls. */
#ifndef RM_DIRECT_IOS_H
#define RM_DIRECT_IOS_H

void direct_set(int mode);              /* RM_NEAR_... */
int  direct_wake(int link);             /* 0: the link is not one by Wi-Fi */
int  direct_drop(int link);

#endif
