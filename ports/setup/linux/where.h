/* where.h: a Linux release's folder, for its two programs (launch.c, setup.c):
 * NAME (launch.c), bin/ (setup.c as setup, the games, the icon) and, once made, data/ and saves/. */
#ifndef RB_WHERE_H
#define RB_WHERE_H
#include <stddef.h>

#ifndef RB_GAME
#define RB_GAME RB_REMASTERED
#endif
#ifndef RB_STAMP
#define RB_STAMP "development"
#endif

extern char g_here[2048];               /* the release's folder */
extern char g_note[2048];               /* where the last data was: ~/.local/share/NAME/data.txt */
extern char g_saves[2048];              /* where the last saves were: ~/.local/share/NAME/saves.txt */
extern char g_user[2048];               /* ~/.local/share */
extern char g_data[2048];               /* data/ in it, or, where that cannot be written, ~/.local/share/NAME/data */
void where_init(void);
#endif
