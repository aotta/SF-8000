/*
 * SF-8000 - choice of the image to mount at power-on.
 *
 * Priority order for each drive:
 *   1. the last inserted image (file "last.txt" on the microSD: line 1 = drive 0,
 *      line 2 = drive 1), if it still exists;
 *   2. the image given in "config.ini" with  default0 = name  /  default1 = name;
 *   3. drive 0 only: the first image with "BASIC" in its name that is a system
 *      disk (boot sector starting with "SYS:");
 *   4. drive 0 only: the first system image, then the first one in the list.
 * Drive 1 stays empty if rules 1 and 2 give nothing.
 *
 * "last.txt" is rewritten only when a disk is inserted (CTRL+SHIFT+CR or the menu),
 * not at every power-on, so as not to wear the microSD.
 * The module does not access the SD: it receives the file texts and the list of names.
 */
#ifndef SF7K_BOOT_H
#define SF7K_BOOT_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BOOT_NAME_MAX 64

/* called to know whether an image is a system disk ("SYS:" in T0 S1) */
typedef bool (*boot_is_system_fn)(int index, void *ctx);

/* returns the index in names[] to mount in the drive, or -1 (empty drive) */
int boot_select(int drive, const char *const *names, int count,
                const char *last_txt, const char *config_ini,
                boot_is_system_fn is_system, void *ctx);

/* prepares the text of last.txt (out must be at least 2*BOOT_NAME_MAX+4 bytes) */
void boot_make_last(char *out, size_t size, const char *drive0, const char *drive1);

#ifdef __cplusplus
}
#endif

#endif
