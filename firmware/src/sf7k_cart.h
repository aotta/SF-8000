/*
 * sf7k_cart - cartridge mode: .sc/.sg/.rom/.bin ROM served from 0000h like a normal cartridge.
 *
 * Map:    0000-BFFF  ROM (up to 48 KB direct; above that, Sega paging with 16 KB pages
 *                    through registers FFFD/FFFE/FFFF, the first KB always fixed)
 *         8000-BFFF  optionally RAM (ram8000) for cartridges with their own RAM
 *         C000-FFFF  cartridge RAM, repeated every ram_mask+1 bytes (the SC-3000 internal
 *                    RAM is disabled by pin B3 tied to +5 V)
 *
 * Double RESET: the SC-3000 RESET key raises an NMI. The Z80 reads the opcode (discarded),
 * saves PC with two writes and reads from 0066h: the sequence "two writes then a read of
 * 0066h" counts one NMI. The _rd/_wr functions must be called by the bus engine for every
 * memory cycle; core 0 reads the count (sf7k_cart_t.nmi).
 */
#ifndef SF7K_CART_H
#define SF7K_CART_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "sf7k_port.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const uint8_t *rom;        /* ROM repeated up to a power of 2 >= 16 KB */
    uint32_t size;             /* size after the repetition */
    uint32_t bank_mask;        /* number of 16 KB pages - 1 */
    bool mapper;               /* ROM > 48 KB: Sega registers at FFFD-FFFF */
    bool ram8000;              /* 8000-BFFF is RAM */
    const uint8_t *page[3];    /* pages 0000/4000/8000 */
    uint8_t *ram;              /* 64 KB: C000-FFFF is used (and 8000-BFFF with ram8000) */
    uint16_t ram_mask;         /* e.g. 0x07FF = 2 KB repeated */
    uint8_t nw;                /* consecutive writes (NMI detection) */
    volatile uint32_t nmi;     /* NMIs seen */
} sf7k_cart_t;

/* buf holds the len bytes of the file (any 512-byte header already removed);
   cap = space available in buf. Returns false if the ROM does not fit. */
bool sf7k_cart_setup(sf7k_cart_t *c, uint8_t *buf, uint32_t len, uint32_t cap,
                     uint8_t *ram64k, uint32_t ram_kb, bool ram8000);
void sf7k_cart_reset(sf7k_cart_t *c);       /* initial pages 0,1,2 and RAM cleared */

/* double RESET: two distinct NMIs (more than 200 ms apart, within 2.5 s); key bounces
   (NMIs close together) count once. Call often with the counter c->nmi. */
typedef struct { uint32_t seen, t_first, t_last; uint8_t n; } sf7k_dblnmi_t;
bool sf7k_dblnmi_poll(sf7k_dblnmi_t *s, uint32_t nmi_count, uint32_t ms);
#define SF7K_DBLNMI_GAP_MS    200
#define SF7K_DBLNMI_WINDOW_MS 2500

static inline uint8_t SF7K_RAMFUNC(sf7k_cart_rd)(sf7k_cart_t *c, uint32_t a)
{
    uint8_t d;
    if (a >= 0xC000)      d = c->ram[0xC000u | (a & c->ram_mask)];
    else if (a < 0x0400)  d = c->rom[a];
    else if (a >= 0x8000 && c->ram8000) d = c->ram[a];
    else                  d = c->page[a >> 14][a & 0x3FFF];
    if (a == 0x0066 && c->nw >= 2) c->nmi++;
    c->nw = 0;
    return d;
}

static inline void SF7K_RAMFUNC(sf7k_cart_wr)(sf7k_cart_t *c, uint32_t a, uint8_t v)
{
    c->nw++;
    if (a >= 0xC000) {
        c->ram[0xC000u | (a & c->ram_mask)] = v;
        if (c->mapper && a >= 0xFFFD)
            c->page[a - 0xFFFD] = c->rom + ((uint32_t)(v & c->bank_mask) << 14);
    } else if (a >= 0x8000 && c->ram8000) {
        c->ram[a] = v;
    }
}

#ifdef __cplusplus
}
#endif
#endif
