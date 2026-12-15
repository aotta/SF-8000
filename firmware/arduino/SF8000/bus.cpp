#include <Arduino.h>
#include "hardware/structs/sio.h"
#include "hardware/gpio.h"
#include "hardware/timer.h"
#include "bus.h"

uint8_t   g_ram[65536];
uint8_t   g_ipl[8192];
sf7k_io_t g_io;
sf7k_kbd_t g_kbd;
sf7k_cart_t g_cart;
volatile uint32_t g_cart_next, g_cart_active;

volatile uint32_t g_cmd, g_action, g_bus_mode;
volatile uint32_t g_st_timeouts, g_st_ior_max, g_st_iow_max, g_st_resets;
volatile uint32_t g_n_memr, g_n_memw, g_n_ior, g_n_iow, g_last_memr, g_last_ior;
volatile uint32_t g_trace_lo[TRACE_N], g_trace_hi[TRACE_N], g_trace_idx, g_trace_freeze;
volatile uint32_t g_addr_and = 0xFFFF, g_addr_or;
uint8_t g_vram[16384];
uint8_t g_vreg[8];
volatile uint32_t g_vdp_writes;
volatile uint32_t g_iotrace[IOTRACE_N], g_iotrace_idx;
volatile uint32_t g_kq[KQ_N], g_kq_head;

/* TMS9918 VDP as seen from the bus: two-write latch on the control port, address
   auto-incremented by reads and writes of the data port */
static uint16_t vdp_addr; static uint8_t vdp_latch; static bool vdp_second;
static inline void vdp_ctrl_w(uint8_t v)
{
    if (!vdp_second) { vdp_latch = v; vdp_second = true; return; }
    vdp_second = false;
    if (v & 0x80) g_vreg[v & 7] = vdp_latch;
    else { vdp_addr = (uint16_t)(((v & 0x3F) << 8) | vdp_latch); if (!(v & 0x40)) vdp_addr = (vdp_addr + 1) & 0x3FFF; }
}
static inline void vdp_data_w(uint8_t v) { g_vram[vdp_addr] = v; vdp_addr = (vdp_addr + 1) & 0x3FFF; vdp_second = false; g_vdp_writes++; }
static inline void iotrace(uint32_t w, uint8_t port, uint8_t v)
{
    uint32_t i = g_iotrace_idx;
    g_iotrace[i] = (w << 16) | ((uint32_t)port << 8) | v;
    g_iotrace_idx = (i + 1) & (IOTRACE_N - 1);
}
/* records the raw gpio_in / gpio_hi_in samples at the start of the cycle and the data */
static inline void trace(uint32_t lo, uint32_t hi)
{
    if (g_trace_freeze) return;
    uint32_t i = g_trace_idx;
    g_trace_lo[i] = lo; g_trace_hi[i] = hi;
    g_trace_idx = (i + 1) & (TRACE_N - 1);
}

#define M_MEMR (1u << PIN_MEMR)
#define M_MEMW (1u << PIN_MEMW)
#define M_IOR  (1u << PIN_IOR)
#define M_IOW  (1u << PIN_IOW)
#define M_STROBES (M_MEMR | M_MEMW | M_IOR | M_IOW)
#define D_SHIFT (PIN_D0 - 32)               /* D0-D7 in gpio_hi (v0.4: bits 5-12, v0.5: bits 0-7) */
#define D_MASK  (0xFFu << D_SHIFT)
#define WAIT_MAX 4000                        /* ~16 us at 250 MHz: beyond that the strobe is "stuck" */

/* stub served after a reset: all FFh (= RST 38h) and at 0038h  DI / OUT (EFh),A / JP 0000h */
static uint8_t stub_code[6] __attribute__((section(".data.sf7k_ram"))) =   /* in RAM */ {0xF3, 0xD3, 0xEF, 0xC3, 0x00, 0x00};

static inline uint32_t addr_of(uint32_t lo, uint32_t hi) { (void)hi; return ADDR_OF(lo, hi); }
static inline uint8_t  data_of(uint32_t hi) { return (uint8_t)(hi >> D_SHIFT); }

static inline void drive(uint8_t d)
{
    sio_hw->gpio_hi_set = (uint32_t)d << D_SHIFT;
    sio_hw->gpio_hi_clr = (uint32_t)(uint8_t)~d << D_SHIFT;
    sio_hw->gpio_hi_oe_set = D_MASK;
}
static inline void release(void) { sio_hw->gpio_hi_oe_clr = D_MASK; }

/* waits for the end of the strobe; returns the last gpio_hi read while it was still active */
static inline uint32_t __not_in_flash_func(wait_end)(uint32_t mask, uint32_t hi)
{
    for (int n = 0; n < WAIT_MAX; n++) {
        uint32_t h = sio_hw->gpio_hi_in;
        if (sio_hw->gpio_in & mask) return hi;     /* finished: the previous sample is valid */
        hi = h;
    }
    g_st_timeouts++;
    return hi;
}

/* Cortex-M33 DWT cycle counter (32 bit, counting up) */
#define DEMCR      (*(volatile uint32_t *)0xE000EDFCu)
#define DWT_CTRL   (*(volatile uint32_t *)0xE0001000u)
#define DWT_CYCCNT (*(volatile uint32_t *)0xE0001004u)
static inline uint32_t cyc(void) { return DWT_CYCCNT; }

void bus_init_pins(void)
{
    static const struct { int first, n; } groups[] = { {PIN_MEMR, 5}, {PIN_A0, 16}, {PIN_D0, 8} };
    for (auto &g : groups)
        for (int p = g.first; p < g.first + g.n; p++) {
            gpio_init(p);
            gpio_set_dir(p, false);
            gpio_disable_pulls(p);
        }
    for (int p = PIN_D0; p <= PIN_D0 + 7; p++) {
        gpio_set_drive_strength(p, GPIO_DRIVE_STRENGTH_12MA);
        gpio_set_slew_rate(p, GPIO_SLEW_RATE_FAST);
    }
    sio_hw->gpio_hi_oe_clr = D_MASK;
    DEMCR |= 1u << 24;                   /* cycle counter to measure timings */
    DWT_CYCCNT = 0;
    DWT_CTRL |= 1u;
}

static void __not_in_flash_func(do_reset)(void)
{
    /* during reinitialisation the Z80 reads FFh (pull-ups or stub): harmless */
    sf7k_io_init(&g_io);
    kbd_init(&g_kbd);
    memset(g_ram, 0, sizeof g_ram);     /* reset = power-on: the IPL redoes the full boot
                                           (with intact RAM it would do a "warm" boot
                                           without reinitialising the 8255) */
    g_st_resets++;
}

void __not_in_flash_func(bus_run)(void)
{
    uint32_t mode = BUS_HOLD;
    uint32_t cart = 0;                                    /* 1 = the cartridge starts after the stub */
    g_bus_mode = mode;
    for (;;) {
        uint32_t lo = sio_hw->gpio_in;
        if ((lo & M_STROBES) == M_STROBES) {             /* no cycle in progress */
            uint32_t c = g_cmd;
            if (c) {
                g_cmd = CMD_NONE;
                if (c == CMD_RESET) {                     /* the stub first */
                    mode = BUS_STUB; g_bus_mode = mode;
                    do_reset();
                    cart = g_cart_next;
                    if (cart) sf7k_cart_reset(&g_cart);
                    g_cart_active = cart;
                } else if (c == CMD_HOLD) {
                    mode = BUS_HOLD; g_bus_mode = mode;
                    cart = 0; g_cart_active = 0;
                }
            }
            continue;
        }
        uint32_t hi = sio_hw->gpio_hi_in;
        uint32_t a = addr_of(lo, hi);
        if (__builtin_expect(mode < BUS_RUN, 0)) trace(lo, hi);

        if (!(lo & M_MEMR)) {                             /* ---- memory read ---- */
            uint8_t d;
            if (__builtin_expect(mode == BUS_RUN, 1)) {
                d = (a < 0x4000 && !(g_io.ppi_c & SF7K_PC_ROMSEL)) ? g_ipl[a & 0x1FFF] : g_ram[a];
            } else if (__builtin_expect(mode == BUS_CART, 0)) {
                d = sf7k_cart_rd(&g_cart, a);
            } else if (mode == BUS_HOLD) {
                d = 0xFF;
            } else if (a == 0x0000 && mode == BUS_STUB_OUT) {
                mode = cart ? BUS_CART : BUS_RUN; g_bus_mode = mode;   /* JP 0000h: the IPL or the cartridge starts */
                d = cart ? sf7k_cart_rd(&g_cart, 0) : g_ipl[0];
            } else {
                d = (a >= 0x38 && a < 0x3E) ? stub_code[a - 0x38] : 0xFF;
            }
            drive(d);
            g_n_memr++; g_last_memr = a;
            if (mode < BUS_RUN) { g_addr_and &= a; g_addr_or |= a; }
            wait_end(M_MEMR, hi);
            release();
        } else if (!(lo & M_MEMW)) {                      /* ---- memory write ---- */
            hi = wait_end(M_MEMW, hi);
            g_ram[a] = data_of(hi);
            if (__builtin_expect(mode == BUS_CART, 0)) sf7k_cart_wr(&g_cart, a, data_of(hi));
            g_n_memw++;
        } else if (!(lo & M_IOR)) {                       /* ---- I/O read ---- */
            uint8_t port = (uint8_t)a;
            g_n_ior++; g_last_ior = port;
            if (mode == BUS_RUN && (port & 0xF0) == 0xE0) {
                uint32_t t0 = cyc();
                bool drv;
                uint8_t v = sf7k_io_read(&g_io, port, &drv);
                if (drv) drive(v);
                uint32_t dt = cyc() - t0;
                if (dt > g_st_ior_max) g_st_ior_max = dt;
                if (port != 0xE0 && port != 0xE4) iotrace(0, port, v);   /* MSR and port A: too frequent */
                wait_end(M_IOR, hi);
                release();
            } else if ((port & 0x60) == 0x40 && mode >= BUS_RUN) {
                /* SC-3000 keyboard: driven by its 8255, we only sample */
                hi = wait_end(M_IOR, hi);
                /* queue only: the next Z80 cycle arrives after a few hundred ns */
                uint32_t h = g_kq_head;
                g_kq[h & (KQ_N - 1)] = ((uint32_t)(g_kbd.portc & 7) << 16) | ((uint32_t)port << 8) | data_of(hi);
                g_kq_head = h + 1;
            } else {
                if ((port & 0xC0) == 0x80) {                  /* VDP read: advance address / latch */
                    if (!(port & 1)) vdp_addr = (vdp_addr + 1) & 0x3FFF;
                    vdp_second = false;
                }
                wait_end(M_IOR, hi);
            }
        } else {                                          /* ---- I/O write ---- */
            uint8_t port = (uint8_t)a;
            /* the data is valid from the start of the cycle: it is read again after ~40 ns */
            for (volatile int i = 0; i < 4; i++) ;
            g_n_iow++;
            hi = sio_hw->gpio_hi_in;
            uint8_t v = data_of(hi);
            if (mode == BUS_STUB && port == 0xEF) {
                mode = BUS_STUB_OUT; g_bus_mode = mode;
            } else if ((port & 0xC0) == 0x80) {           /* VDP write: screen copy */
                if (port & 1) vdp_ctrl_w(v); else vdp_data_w(v);
            } else if (mode >= BUS_RUN) {
                kbd_io_write(&g_kbd, port, v);
                if ((port & 0xF0) == 0xE0 && mode == BUS_RUN) {
                    uint32_t t0 = cyc();
                    sf7k_io_write(&g_io, port, v);
                    uint32_t dt = cyc() - t0;
                    if (dt > g_st_iow_max) g_st_iow_max = dt;
                    iotrace(1, port, v);
                }
            }
            wait_end(M_IOW, hi);
        }
    }
}
