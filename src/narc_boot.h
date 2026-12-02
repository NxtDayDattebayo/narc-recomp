#ifndef NARC_BOOT_H
#define NARC_BOOT_H
#include <stddef.h>

/* Read a whole file into a malloc'd buffer; 1 on success. */
int narc_load_file(const char *path, void **out_data, size_t *out_size);

/* Lay out guest memory, bring up the kernel and run the game; returns the
 * process exit code (the game does not normally return). save_dir may be NULL
 * (the runtime's default beside the game files). */
int narc_boot(const void *xbe_data, size_t xbe_size, const char *game_dir, const char *save_dir);

/* Settings from an INI file (KEY=value lines; # and ; comments), applied to
 * the environment unless the variable is already set. Returns the count. */
int narc_apply_ini(const char *path);

#endif
