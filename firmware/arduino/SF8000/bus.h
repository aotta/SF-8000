/*
 * SF-8000 - Z80 bus engine (core 1).
 *
 * Core 1 reads the SIO registers directly in a loop without interrupts:
 *   /MEMR  -> supplies the byte (IPL or 64 KB RAM, or the reset stub; in cartridge mode the ROM)
 *   /MEMW  -> always writes to the 64 KB RAM
 *   /IOR   -> ports E0-EF: answers with the emulated peripherals (sf7k_io);
 *             other ports: does not drive the bus, but samples the SC-3000 keyboard
 *   /IOW   -> ports E0-EF: emulated peripherals; all: follows the keyboard; EFh: stub
 */
#pragma once
#include <stdint.h>
#include "src/sf7k_io.h"
#include "src/sf7k_kbd.h"
#include "src/sf7k_cart.h"

#include "board.h"

/* ---- bus state ---- */
enum { BUS_HOLD = 0, BUS_STUB, BUS_STUB_OUT, BUS_RUN, BUS_CART };   /* CART: like RUN but serves the cartridge */
enum { CMD_NONE = 0, CMD_RESET, CMD_HOLD };   /* HOLD: the Z80 reads FFh until a RESET arrives */

extern uint8_t  g_ram[65536];
extern uint8_t  g_ipl[8192];
extern sf7k_io_t g_io;
extern sf7k_kbd_t g_kbd;

extern volatile uint32_t g_cmd;        /* core 0 -> core 1 */
extern sf7k_cart_t g_cart;             /* cartridge mode (prepared by core 0) */
extern volatile uint32_t g_cart_next;  /* 1 = at the next RESET the cartridge starts instead of the IPL */
extern volatile uint32_t g_cart_active;/* 1 = the bus serves the cartridge */
extern volatile uint32_t g_action;     /* core 1 -> core 0: keyboard action (kbd_action_t) */
extern volatile uint32_t g_bus_mode;   /* current state (read only for core 0) */

/* statistics, read by core 0 */
extern volatile uint32_t g_st_timeouts;     /* strobes left active for too long */
extern volatile uint32_t g_st_ior_max;      /* max CPU cycles for an E0-EF read */
extern volatile uint32_t g_st_iow_max;      /* max CPU cycles for an E0-EF write */
extern volatile uint32_t g_st_resets;
/* diagnostics: cycles seen by type and last address read */
extern volatile uint32_t g_n_memr, g_n_memw, g_n_ior, g_n_iow, g_last_memr, g_last_ior;
/* trace of the last cycles: (type << 28) | (sampled gpio_in >> 16) ... see bus.cpp */
#define TRACE_N 64
extern volatile uint32_t g_trace_lo[TRACE_N], g_trace_hi[TRACE_N], g_trace_idx;
extern volatile uint32_t g_trace_freeze;
/* AND/OR of the address samples in memory reads: a bit that never changes is a stuck line */
extern volatile uint32_t g_addr_and, g_addr_or;
/* copy of the VDP video memory, rebuilt by snooping the Z80 writes (ports 80h-BFh) */
extern uint8_t g_vram[16384];
extern uint8_t g_vreg[8];
extern volatile uint32_t g_vdp_writes;
/* trace of the last accesses to ports E0-EF: (write << 16) | (port << 8) | data */
#define IOTRACE_N 64
extern volatile uint32_t g_iotrace[IOTRACE_N], g_iotrace_idx;   /* core 0 sets it to 1 to read the trace */

/* SC-3000 keyboard reads queued by core 1: (row << 16) | (port << 8) | data.
   Core 0 analyses them (kbd_store / kbd_poll): only an operation of a few cycles stays on the bus */
#define KQ_N 256
extern volatile uint32_t g_kq[KQ_N], g_kq_head;

void bus_init_pins(void);   /* on core 1, before bus_run */
void bus_run(void);         /* never returns */
