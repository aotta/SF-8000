#include <string.h>
#include "sf7k_menu.h"

static void put_text(uint8_t *dst, int len, const char *s)
{
    int i = 0;
    for (; s && s[i] && i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        dst[i] = (c >= 32 && c < 127) ? c : '?';
    }
    for (; i < len; i++) dst[i] = ' ';
}

void sf7k_menu_publish(uint8_t *ram, const char *path, const char *status, int n, int page,
                       sf7k_menu_get_t get, void *ctx)
{
    int pages = n ? (n + MENU_ROWS - 1) / MENU_ROWS : 1;
    if (page >= pages) page = pages - 1;
    if (page < 0) page = 0;
    /* path: if too long, keep the last part */
    size_t pl = path ? strlen(path) : 0;
    put_text(ram + MENU_PATH, 30, pl > 30 ? path + pl - 30 : path);
    put_text(ram + MENU_STATUS, 30, status);
    int cnt = 0;
    for (int r = 0; r < MENU_ROWS; r++) {
        uint8_t *row = ram + MENU_LIST + r * 32;
        memset(row, ' ', 32);
        int i = page * MENU_ROWS + r;
        if (i >= n) continue;
        const char *name = ""; uint8_t type = 0;
        get(ctx, i, &name, &type);
        row[1] = type;
        put_text(row + 3, 28, name);
        cnt++;
    }
    ram[MENU_N] = (uint8_t)cnt;
    ram[MENU_PAGE] = (uint8_t)page;
    ram[MENU_PAGES] = (uint8_t)pages;
}

int sf7k_menu_poll(const uint8_t *ram, int *arg)
{
    int c = ram[MENU_CMD];
    if (c == MENU_C_PAGE) *arg = ram[MENU_ARG_PG];
    else if (c == MENU_C_OPEN) *arg = ram[MENU_ARG_IT] + ram[MENU_PAGE] * MENU_ROWS;
    else *arg = 0;
    return c;
}

void sf7k_menu_done(uint8_t *ram) { ram[MENU_CMD] = 0; }
