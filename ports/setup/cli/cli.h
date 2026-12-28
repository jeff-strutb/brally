/* cli.h: the setup without a window, for the release build and development: in no download. */
#ifndef RB_CLI_H
#define RB_CLI_H
/* files: the BIN, the cue, the ROM and Japan's ROM (NULL or "": not given); anyway: with dumps that do not
 * match too; the program's exit status */
int rb_cli(int game, const char *const files[4], const char *data_dir, const char *stamp, int anyway);
#endif
