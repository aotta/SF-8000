/*
 * sf7k_menu - exchange between the firmware and the on-screen menu (CVBasic ROM in cartridge mode).
 * The ROM and the protocol are described in menu/menu.bas; this is the firmware side:
 * fill one page of the listing in the cartridge RAM and read the commands.
 */
#ifndef SF7K_MENU_H
#define SF7K_MENU_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MENU_ROWS   18
#define MENU_CMD    0xE000      /* 0 = idle/ready, 1 = page, 2 = open entry, 5 = parent folder */
#define MENU_ARG_PG 0xE001
#define MENU_ARG_IT 0xE002
#define MENU_N      0xE010
#define MENU_PAGE   0xE011
#define MENU_PAGES  0xE012
#define MENU_PATH   0xE020
#define MENU_STATUS 0xE040
#define MENU_LIST   0xE100
#define MENU_SPLASH 0x7FE0      /* in the menu ROM: 1 = show the splash screen */

enum { MENU_T_DIR = 1, MENU_T_DISK, MENU_T_ROM, MENU_T_SF7000, MENU_T_UP };
enum { MENU_C_NONE = 0, MENU_C_PAGE = 1, MENU_C_OPEN = 2, MENU_C_UP = 5 };

/* get(ctx, i, &name, &type) for entry i (0..n-1) */
typedef void (*sf7k_menu_get_t)(void *ctx, int i, const char **name, uint8_t *type);

void sf7k_menu_publish(uint8_t *ram, const char *path, const char *status, int n, int page,
                       sf7k_menu_get_t get, void *ctx);
int  sf7k_menu_poll(const uint8_t *ram, int *arg);     /* pending command (MENU_C_...) */
void sf7k_menu_done(uint8_t *ram);

#ifdef __cplusplus
}
#endif
#endif
