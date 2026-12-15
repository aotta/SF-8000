#include <string.h>
#include "sf7k_cart.h"

bool sf7k_cart_setup(sf7k_cart_t *c, uint8_t *buf, uint32_t len, uint32_t cap,
                     uint8_t *ram64k, uint32_t ram_kb, bool ram8000)
{
    if (!len) return false;
    uint32_t size = 0x4000;
    while (size < len) size <<= 1;
    if (size > cap) return false;
    /* small ROM: repeated (an 8 KB one appears at 0000, 2000, 4000, ...);
       ROM not a power of 2 (e.g. 40 or 48 KB): the rest is FFh */
    if (len < 0x4000 || (len & (len - 1)) == 0) {
        for (uint32_t o = len; o < size; o += len)
            memcpy(buf + o, buf, (size - o) < len ? (size - o) : len);
    } else {
        memset(buf + len, 0xFF, size - len);
    }
    memset(c, 0, sizeof *c);
    c->rom = buf;
    c->size = size;
    c->bank_mask = size / 0x4000 - 1;
    c->mapper = len > 0xC000;
    c->ram8000 = ram8000 && !c->mapper && len <= 0x8000;
    c->ram = ram64k;
    if (ram_kb < 1) ram_kb = 1;
    if (ram_kb > 16) ram_kb = 16;
    uint32_t r = 1; while (r < ram_kb) r <<= 1;
    c->ram_mask = (uint16_t)(r * 1024 - 1);
    sf7k_cart_reset(c);
    return true;
}

void sf7k_cart_reset(sf7k_cart_t *c)
{
    for (int i = 0; i < 3; i++)
        c->page[i] = c->rom + (((uint32_t)i & c->bank_mask) << 14);
    memset(c->ram + 0x8000, 0, 0x8000);
    c->nw = 0;
}

bool sf7k_dblnmi_poll(sf7k_dblnmi_t *s, uint32_t nmi_count, uint32_t ms)
{
    bool hit = false;
    while (s->seen != nmi_count) {
        s->seen++;
        if (s->n && ms - s->t_last < SF7K_DBLNMI_GAP_MS) continue;      /* bounce */
        if (s->n == 1 && ms - s->t_first <= SF7K_DBLNMI_WINDOW_MS) { s->n = 0; hit = true; }
        else { s->n = 1; s->t_first = ms; }
        s->t_last = ms;
    }
    if (s->n && ms - s->t_first > SF7K_DBLNMI_WINDOW_MS) s->n = 0;
    return hit;
}
