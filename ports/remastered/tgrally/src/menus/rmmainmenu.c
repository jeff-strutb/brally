/* rmmainmenu.c (port): Top Gear Rally's main menu as Top Gear Rally
 * Remastered has it.
 *
 * The cartridge's rows are Championship, Arcade, Time Attack, Practice, Paint
 * Shop, Load/Save and Options.  Here Load/Save is Saves, the app's saved
 * games (rmsaves.c: the slots, each the whole of what is open and the
 * championship as it stands), and there is no Options: what the player sets
 * is on the pause screen (ports/remastered/platform/pause.c), opened from
 * anywhere with Escape or the pad's Menu button, Quit with it (none on the
 * iPhone, where an app does not close itself).  Nor a 1P/2P choice on the
 * iPhone (rm_two_players).
 *
 * After Saves comes Network Play, the races with other machines
 * (rmnetwork.c).
 *
 * mainmenu.c (port) asks for the screen's items (rm_mainmenu_items); its row
 * 5 (Load/Save) opens the saves (rm_saves_screen), and ours come back here
 * (rm_mainmenu_row). */
#include "tgr/common.h"
#include "tgr/menu.h"
#include "tgr/model.h"
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#define RM_SAVES_ROW 5                  /* the cartridge's Load/Save */
#define RM_GAME_ROWS 6                  /* its rows but Options */
#define RM_NET_ROW 6                    /* ours, after them */

BrModel *rm_options_icon_net(int which);        /* rmoptions.c */
void rm_net_enter(void);                /* rmnetwork.c */

static MenuItem s_saves, s_net;
static char s_saves_label[] = "Saves";
static MenuItem *s_items[16];

/* the screen's rows: the game's but Options, Load/Save as Saves (NULL-terminated) */
MenuItem **rm_mainmenu_items(MenuItem **game)
{
  int n = 0;

  while (game[n] != 0 && n < RM_GAME_ROWS) {
    s_items[n] = game[n];
    n++;
  }
  if (n > RM_SAVES_ROW && !s_saves.label) {   /* (once: the menu unpacks its icon into this copy) */
    s_saves = *game[RM_SAVES_ROW];      /* its icon and its flags (A chooses it) */
    s_saves.label = s_saves_label;
  }
  if (n > RM_SAVES_ROW) {
    s_items[RM_SAVES_ROW] = &s_saves;
  }
  if (!s_net.label) {
    s_net.label = "Network Play";
    s_net.icon = rm_options_icon_net(0);
  }
  s_items[n++] = &s_net;
  s_items[n] = 0;
  return s_items;
}

/* 1 while the main menu runs its carousel: the menus begin there, so B (the
 * cartridge's way back to the intro) does nothing and its prompt is not shown
 * (mainmenu.c, frontbuttons.c) */
int rm_menu_no_back;

void rm_mainmenu_row(int row)
{
  if (row == RM_NET_ROW) {
    rm_net_enter();
  }
}

/* two players: not on the iPhone (one screen in one pair of hands), where
 * Arcade and Practice go straight to the track select with one player, and
 * back from it to the main menu (mainmenu.c, seasonmenu.c) */
char *getenv(const char *name);         /* the host's (RM_PHONE=1: a check of the iPhone's menus) */
int rm_two_players(void)
{
#if defined(__APPLE__) && TARGET_OS_IPHONE
  return 0;
#else
  return getenv("RM_PHONE") == 0;
#endif
}
