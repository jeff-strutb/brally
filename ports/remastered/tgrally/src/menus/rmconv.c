/* rmconv.c (port): what Top Gear Rally Remastered adds to the pack, converted
 * when the game is built (tgr --convert, platform/os/pack.c, after the game's own).
 * The game in play installs all of it from the pack and reads no cartridge:
 *
 *   rm_conv_region   the other cartridge's front-end tune and cars (rmregion.c)
 *   rm_conv_options  the Remaster Options' icons, built into models (rmoptions.c)
 *   rm_conv_title    Japan's title picture for the start screen's logos (rmtitle.c)
 *
 * (Boss Rally's logo is the disc's, and the button caps are drawn when the
 * screen needs them, from the controls' names: they are the app's and made in play.) */
void rm_conv_region(void);
void rm_conv_options(void);
void rm_conv_title(void);

void rm_conv(void)
{
  rm_conv_region();
  rm_conv_options();
  rm_conv_title();
}
