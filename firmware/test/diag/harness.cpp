#include "Arduino.h"
#include <stdlib.h>
extern "C" {
#include "z80.h"
}
#include "Wire.h"
#include "hardware/structs/sio.h"
SerialMock Serial; WireMock Wire1; static sio_mock sm; sio_mock *sio_hw = &sm;
#include "SF8000_diag.ino"
static uint32_t ms; static z80 cpu;
static uint16_t a_or, a_and = 0xFFFF; static uint8_t dr_or, dr_and = 0xFF, dw_or, dw_and = 0xFF;  /* faults */
static uint16_t short_a, short_b = 0;  /* address short: A bit b copies bit a */
static uint16_t seen(uint16_t a) { if (short_b) { if (a & short_a) a |= short_b; else a &= ~short_b; } return (a | a_or) & a_and; }
static void rec(uint32_t a, uint32_t d, uint32_t t) { static uint32_t dec; n_cyc[t]++; if (cap_on && (!cap_every8 || (t == T_MEMW && (++dec == 7 ? (dec = 0, true) : false)))) { cap[cap_idx] = a | (d << 16) | (t << 24) | F_WREQ*(t <= 1); if (++cap_idx == CAP_N) cap_on = 0; } }
static uint8_t rb(void *, uint16_t a) { uint16_t s = seen(a); uint8_t d = serve_ff ? 0xFF : s < 0x8000 ? rom[s & 0x1FFF] : ram[s & 0x7FFF]; rec(s, d, T_MEMR); return (d | dr_or) & dr_and; }
static void wb(void *, uint16_t a, uint8_t v) { uint16_t s = seen(a); uint8_t d = (v | dw_or) & dw_and; if (s >= 0x8000) ram[s & 0x7FFF] = d; rec(s, d, T_MEMW); }
static uint8_t pi(z80 *z, uint8_t p) { rec(seen((uint16_t)(z->a << 8 | p)), 0xFF, T_IOR); return 0xFF; }
static void po(z80 *z, uint8_t p, uint8_t v) { rec(seen((uint16_t)(z->a << 8 | p)), (v | dw_or) & dw_and, T_IOW); }
uint32_t millis(void) { return ms; }
void delay(uint32_t d) { ms += d; for (int i = 0; i < 3000; i++) z80_step(&cpu); }
int main(int argc, char **argv)
{
    for (int i = 1; i + 1 < argc; i += 2) {
        int v = (int)strtol(argv[i + 1], 0, 0);
        if (!strcmp(argv[i], "a0")) a_and &= ~(1 << v); if (!strcmp(argv[i], "a1")) a_or |= 1 << v;
        if (!strcmp(argv[i], "dr1")) dr_or |= 1 << v; if (!strcmp(argv[i], "dr0")) dr_and &= ~(1 << v);  if (!strcmp(argv[i], "dw1")) dw_or |= 1 << v;
        if (!strcmp(argv[i], "d1")) { dr_or |= 1 << v; dw_or |= 1 << v; }
        if (!strcmp(argv[i], "sh")) { short_a = 1 << (v / 100); short_b = 1 << (v % 100); }
    }
    setup();
    z80_init(&cpu); cpu.read_byte = rb; cpu.write_byte = wb; cpu.port_in = pi; cpu.port_out = po;
    cpu.pc = 0x38;     /* power-on: the FFh loop lands on RST 38h */
    for (int i = 0; i < 20000; i++) z80_step(&cpu);
    analyse();
}
