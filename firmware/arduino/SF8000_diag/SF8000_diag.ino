/*
 * SF8000_diag - slot test for the SC-3000 with the SF-8000 cartridge.
 *
 * The cartridge serves a small Z80 test program (make_diag_rom.py) instead of the IPL:
 * the SC-3000 starts it at power-on. Core 1 records the bus cycles, core 0 analyses
 * them every 3 s and prints a report on the USB Serial Monitor (115200 baud)
 * and a summary on the OLED:
 *   - strobes /MEMR /MEMW /IOR /IOW /WREQ: active or never active, two at once (short);
 *   - A0-A15: always 0 / always 1 (contact missing or shorted), pairs always equal (short),
 *     wrong bits in the walking address reads and writes;
 *   - D0-D7: wrong bits on I/O writes, memory writes and reads (copy of a 00-FF table).
 * Address lines have the internal pull-downs, strobes the pull-ups: a finger that does
 * not touch shows up as "always 0" / "never active"; data lines have the 10k pull-ups
 * on the PCB, so an open data line reads "always 1".
 *
 * Board: WeAct RP2350B, CPU 250 MHz, -O2. Same PCB selection as the firmware (board.h).
 * Do not press the KEY button of the module (it is on A2).
 * Serial commands: t = trace of the first cycles, p = pin levels now.
 */
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "hardware/structs/sio.h"
#include "hardware/gpio.h"
#include "board.h"
#include "diag_rom.h"

#if F_CPU < 200000000
#warning "Set CPU Speed to 250 MHz"
#endif

#define M_MEMR (1u << PIN_MEMR)
#define M_MEMW (1u << PIN_MEMW)
#define M_IOR  (1u << PIN_IOR)
#define M_IOW  (1u << PIN_IOW)
#define M_WREQ (1u << PIN_WREQ)
#define M_STROBES (M_MEMR | M_MEMW | M_IOR | M_IOW)
#define D_SHIFT (PIN_D0 - 32)
#define D_MASK  (0xFFu << D_SHIFT)
#define WAIT_MAX 4000

enum { T_MEMR = 0, T_MEMW, T_IOR, T_IOW };
#define F_MULTI (1u << 26)      /* more than one strobe active */
#define F_WREQ  (1u << 27)      /* /WREQ low at the start of the cycle */
#define CAP_N 16384

static uint8_t rom[0x2000], ram[0x8000];          /* 0000-7FFF program (8K mirrored), 8000-FFFF RAM */
static uint32_t cap[CAP_N];                         /* addr | data << 16 | type << 24 | flags */
static volatile uint32_t cap_idx, cap_on, cap_every8;   /* cap_every8: only one MEMW in 7 */
static volatile uint32_t serve_ff;                          /* 1 = FFh everywhere: the Z80 loops on RST 38h */
static volatile uint32_t n_cyc[4], n_multi, n_timeout;

static Adafruit_SSD1306 oled(128, 32, &Wire1, -1, 400000, 100000);
static bool oled_ok;

/* ------------------------------------------------------------------ core 1 */
static inline uint8_t data_of(uint32_t hi) { return (uint8_t)(hi >> D_SHIFT); }
static inline uint32_t __not_in_flash_func(wait_end)(uint32_t mask, uint32_t hi)
{
    for (int n = 0; n < WAIT_MAX; n++) {
        uint32_t h = sio_hw->gpio_hi_in;
        if ((sio_hw->gpio_in & mask) == mask) return hi;
        hi = h;
    }
    n_timeout++;
    return hi;
}

static void __no_inline_not_in_flash_func(bus_loop)(void)
{
    for (;;) {
        uint32_t lo = sio_hw->gpio_in;
        uint32_t act = ~lo & M_STROBES;
        if (!act) continue;
        uint32_t hi = sio_hw->gpio_hi_in;
        uint32_t a = ADDR_OF(lo, hi);
        uint32_t t, d;
        if (act & M_MEMR) {
            d = serve_ff ? 0xFF : a < 0x8000 ? rom[a & 0x1FFF] : ram[a & 0x7FFF];
            sio_hw->gpio_hi_set = d << D_SHIFT;
            sio_hw->gpio_hi_clr = (~d & 0xFFu) << D_SHIFT;
            sio_hw->gpio_hi_oe_set = D_MASK;
            hi = wait_end(act, hi);
            sio_hw->gpio_hi_oe_clr = D_MASK;
            t = T_MEMR;                                     /* data recorded = the one served */
        } else {
            hi = wait_end(act, hi);
            d = data_of(hi);
            if (act & M_MEMW) { t = T_MEMW; if (a >= 0x8000) ram[a & 0x7FFF] = (uint8_t)d; }
            else t = (act & M_IOR) ? T_IOR : T_IOW;
        }
        n_cyc[t]++;
        uint32_t f = 0;
        if (act & (act - 1)) { f |= F_MULTI; n_multi++; }
        if (!(lo & M_WREQ)) f |= F_WREQ;
        static uint32_t dec;                                /* 1 in 7: coprime with the 2 writes of each RST */
        if (cap_on && (!cap_every8 || (t == T_MEMW && (++dec == 7 ? (dec = 0, true) : false)))) {
            uint32_t i = cap_idx;
            cap[i] = a | (d << 16) | (t << 24) | f;
            if (++i == CAP_N) cap_on = 0;
            cap_idx = i;
        }
    }
}

void setup1()
{
    for (int p = PIN_MEMR; p < PIN_MEMR + 5; p++) { gpio_init(p); gpio_set_dir(p, false); gpio_pull_up(p); }
    for (int p = PIN_A0; p < PIN_A0 + 16; p++)    { gpio_init(p); gpio_set_dir(p, false); gpio_pull_down(p); }
    for (int p = PIN_D0; p < PIN_D0 + 8; p++) {
        gpio_init(p); gpio_set_dir(p, false); gpio_disable_pulls(p);
        gpio_set_drive_strength(p, GPIO_DRIVE_STRENGTH_12MA); gpio_set_slew_rate(p, GPIO_SLEW_RATE_FAST);
    }
    sio_hw->gpio_hi_oe_clr = D_MASK;
}
void loop1() { noInterrupts(); bus_loop(); }

/* ------------------------------------------------------------------ core 0 */
static const char *tname[4] = {"MEMR", "MEMW", "IOR ", "IOW "};
static int T(uint32_t e) { return (e >> 24) & 3; }
static uint16_t A(uint32_t e) { return (uint16_t)e; }
static uint8_t  D(uint32_t e) { return (uint8_t)(e >> 16); }

static void bits(char *s, uint32_t m, int n, char c)   /* "A3 A7" list of bits in mask m */
{
    s[0] = 0;
    for (int i = 0; i < n; i++) if (m & (1u << i)) { char b[8]; snprintf(b, sizeof b, "%s%c%d", s[0] ? " " : "", c, i); strcat(s, b); }
    if (!s[0]) strcpy(s, "-");
}

static void pin_levels(void)
{
    uint32_t lo = sio_hw->gpio_in, hi = sio_hw->gpio_hi_in;
    Serial.printf("pins now: MEMR %u MEMW %u IOR %u IOW %u WREQ %u  A=%04X  D=%02X (1 = high)\n",
                  !!(lo & M_MEMR), !!(lo & M_MEMW), !!(lo & M_IOR), !!(lo & M_IOW), !!(lo & M_WREQ),
                  (unsigned)ADDR_OF(lo, hi), data_of(hi));
}

static void print_trace(int n)
{
    Serial.println("first captured cycles (MEMR data = byte served by the cartridge):");
    for (int i = 0; i < n && i < (int)cap_idx; i++)
        Serial.printf("  %s %04X %02X%s%s\n", tname[T(cap[i])], A(cap[i]), D(cap[i]),
                      cap[i] & F_WREQ ? "" : "  WREQ high", cap[i] & F_MULTI ? "  TWO STROBES" : "");
}

static int capture(bool every8)
{
    cap_every8 = every8; cap_idx = 0; cap_on = 1;
    uint32_t t0 = millis();
    while (cap_on && millis() - t0 < 600) delay(1);
    cap_on = 0;
    return (int)cap_idx;
}

static char oled_l[3][22];
static void oled_show(void)
{
    if (!oled_ok) return;
    oled.clearDisplay(); oled.setTextSize(1); oled.setTextColor(SSD1306_WHITE);
    for (int i = 0; i < 3; i++) { oled.setCursor(0, i * 11); oled.print(oled_l[i]); }
    oled.display();
}

static void analyse(void)
{
    bool bad_strobe = false;
    /* phase 1: FFh everywhere. The Z80 executes RST 38h over and over: every RST pushes two
       bytes and SP goes down by 2, so the writes sweep all 64K addresses (A0-A15),
       whatever the test program does. One MEMW in 7 is recorded. */
    serve_ff = 1; delay(30);
    int nff = capture(true);
    uint32_t s0 = 0, s1 = 0;
    for (int i = 0; i < nff; i++) if (T(cap[i]) == T_MEMW) { s1 |= A(cap[i]); s0 |= (uint16_t)~A(cap[i]); }
    uint32_t tog = s0 & s1 & 0xFFFF, a1 = 0xFFFF & ~s0, a0 = 0xFFFF & ~s1;
    uint32_t shorts[16] = {0};
    for (int x = 0; x < 16; x++) for (int y = x + 1; y < 16; y++) {
        if (!(tog & (1u << x)) || !(tog & (1u << y))) continue;
        bool diff = false;
        for (int i = 0; i < nff && !diff; i++) if (T(cap[i]) == T_MEMW && (((A(cap[i]) >> x) ^ (A(cap[i]) >> y)) & 1)) diff = true;
        if (!diff) shorts[x] |= 1u << y;
    }
    /* phase 2: the test program */
    serve_ff = 0; delay(30);
    int n = capture(false);
    static uint32_t c0[4], m0, to0;
    uint32_t dc[4]; for (int i = 0; i < 4; i++) { uint32_t v = n_cyc[i]; dc[i] = v - c0[i]; c0[i] = v; }
    uint32_t dm = n_multi - m0, dt = n_timeout - to0; m0 = n_multi; to0 = n_timeout;

    Serial.println();
    Serial.println("================ SF-8000 slot test ================");
    Serial.printf("cycles in 3 s: MEMR %u  MEMW %u  IOR %u  IOW %u  two strobes at once %u  stuck strobes %u\n",
                  (unsigned)dc[0], (unsigned)dc[1], (unsigned)dc[2], (unsigned)dc[3], (unsigned)dm, (unsigned)dt);
    if (dm) bad_strobe = true;
    if (!dc[T_MEMR] && !dc[T_MEMW]) {
        Serial.println("NO ACTIVITY: the SC-3000 does not access the cartridge (is it on? power, /MEMR, RESET?)");
        pin_levels();
        snprintf(oled_l[0], 22, "NO BUS ACTIVITY"); snprintf(oled_l[1], 22, "MEMR %u", (unsigned)dc[0]); oled_l[2][0] = 0;
        oled_show();
        return;
    }
    bool bad = bad_strobe;
    const char *sname[4] = {"/MEMR", "/MEMW", "/IOR", "/IOW"};
    char b[128];
    Serial.printf("address test (RST 38h loop, %d writes recorded):\n", nff);
    if (nff < 1000) {
        Serial.println("  the RST 38h loop does not run: the Z80 does not read FFh correctly (data line on reads?)");
        bad = true;
    } else {
        bits(b, a0, 16, 'A'); Serial.printf("  address lines always 0: %s\n", b);
        bits(b, a1, 16, 'A'); Serial.printf("  address lines always 1: %s\n", b);
        if (a0 | a1) bad = true;
        for (int x = 0; x < 16; x++) for (int y = 0; y < 16; y++)
            if (shorts[x] & (1u << y)) { Serial.printf("  A%d and A%d are always equal: shorted?\n", x, y); bad = true; }
    }
    uint32_t nm = 0, wreq_mem = 0, wreq_io = 0, nio = 0;
    for (int i = 0; i < n; i++) {
        uint32_t e = cap[i];
        if (T(e) <= T_MEMW) { nm++; if (e & F_WREQ) wreq_mem++; }
        else { nio++; if (e & F_WREQ) wreq_io++; }
    }
    Serial.println("test program:");
    Serial.printf("  /WREQ low in %u%% of memory cycles and %u%% of I/O cycles (expected 100%% and 0%%)\n",
                  nm ? (unsigned)(wreq_mem * 100 / nm) : 0, nio ? (unsigned)(wreq_io * 100 / nio) : 0);

    /* one complete round of the test program, between two OUT (EFh),0 */
    int m1 = -1, m2 = -1;
    for (int i = 0; i < n; i++)
        if (T(cap[i]) == T_IOW && (A(cap[i]) & 0xFF) == 0xEF) { if (m1 < 0) m1 = i; else { m2 = i; break; } }
    uint32_t err_aw = 0, err_ar = 0, err_io = 0, err_mw = 0, err_rd = 0;
    bool prog = m1 >= 0 && m2 > m1;
    if (!prog) {
        Serial.println("  TEST PROGRAM NOT RUNNING: the Z80 does not execute what the cartridge serves.");
        Serial.println("  Likely a data line on reads (D0-D7) or an address line. Trace:");
        print_trace(48);
        bad = true;
    } else {
        /* walking reads: LD A,(nn) = 4 MEMR (opcode, nn low, nn high, data): the 4th is the data read */
        int kr = 0, r = 0;
        for (int j = m1 + 1; j < m2 && kr < 32; j++) {
            if (T(cap[j]) != T_MEMR) continue;
            if (++r == 4) { err_ar |= A(cap[j]) ^ diag_walk[kr++]; r = 0; }
        }
        /* walking writes: the first 32 MEMW of the round */
        int kw = 0;
        for (int j = m1; j < m2 && kw < 32; j++) if (T(cap[j]) == T_MEMW) err_aw |= A(cap[j]) ^ diag_walk[kw++];
        /* I/O writes to EEh: the patterns */
        int ko = 0;
        for (int j = m1; j < m2; j++)
            if (T(cap[j]) == T_IOW && (A(cap[j]) & 0xFF) == 0xEE && ko < (int)sizeof diag_pat) err_io |= D(cap[j]) ^ diag_pat[ko++];
        /* memory writes of the patterns to 8200h-8213h, then the copy of 00-FF to 8100h-81FFh */
        int nmw = 0, ncp = 0, kk = 0;
        for (int j = m1; j < m2; j++) {
            uint32_t e = cap[j];
            if (T(e) != T_MEMW) continue;
            if (kk++ < 32) continue;                        /* the walking writes */
            if (nmw < (int)sizeof diag_pat) { err_mw |= D(e) ^ diag_pat[nmw]; err_aw |= A(e) ^ (0x8200 + nmw); nmw++; }
            else if (ncp < 256) { err_rd |= D(e) ^ ncp; err_aw |= A(e) ^ (0x8100 + ncp); ncp++; }
        }
        Serial.printf("  test program running: walking reads %d/32, walking writes %d/32, OUT %d/%d, memory writes %d/%d, copied bytes %d/256\n",
                      kr, kw, ko, (int)sizeof diag_pat, nmw, (int)sizeof diag_pat, ncp);
        if (kr < 32 || kw < 32 || ko < (int)sizeof diag_pat || nmw < (int)sizeof diag_pat || ncp < 256) bad = true;
        bits(b, err_ar, 16, 'A'); Serial.printf("  wrong address bits on reads:  %s\n", b);
        bits(b, err_aw, 16, 'A'); Serial.printf("  wrong address bits on writes: %s\n", b);
        bits(b, err_io, 8, 'D');  Serial.printf("  wrong data bits on I/O writes (CPU -> cartridge):    %s\n", b);
        bits(b, err_mw, 8, 'D');  Serial.printf("  wrong data bits on memory writes (CPU -> cartridge): %s\n", b);
        bits(b, err_rd & ~(err_mw | err_io), 8, 'D'); Serial.printf("  wrong data bits on reads (cartridge -> CPU):         %s\n", b);
        if (err_ar | err_aw | err_io | err_mw | err_rd) bad = true;
    }
    for (int i = 0; i < 4; i++)
        if (!dc[i] && (prog || i < 2)) { Serial.printf("  %s never active: finger or track open?\n", sname[i]); bad = true; }
    Serial.println(bad ? "RESULT: PROBLEMS FOUND (see above)" : "RESULT: all lines OK");

    uint32_t abad = a0 | a1 | err_ar | err_aw;
    if (!prog && !(a0 | a1)) snprintf(oled_l[0], 22, "PROGRAM NOT RUNNING");
    else if (abad) { bits(b, abad, 16, 'A'); snprintf(oled_l[0], 22, "A bad:%s", b); }
    else snprintf(oled_l[0], 22, "A0-A15 ok");
    uint32_t dbad = err_io | err_mw | err_rd;
    if (!prog) snprintf(oled_l[1], 22, "D ?");
    else if (dbad) { bits(b, dbad, 8, 'D'); snprintf(oled_l[1], 22, "D bad:%s", b); }
    else snprintf(oled_l[1], 22, "D0-D7 ok");
    snprintf(oled_l[2], 22, "%s", bad ? "PROBLEMS: see USB" : "ALL OK");
    oled_show();
}

void setup()
{
    memcpy(rom, diag_rom_init, sizeof rom);
    Serial.begin(115200);
    Wire1.setSDA(PIN_SDA); Wire1.setSCL(PIN_SCL); Wire1.begin();
    oled_ok = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
    if (oled_ok) { oled.setRotation(0); snprintf(oled_l[0], 22, "SF-8000 slot test"); snprintf(oled_l[1], 22, "PCB " PCB_NAME); oled_show(); }
    pinMode(PIN_LED_MOTOR, OUTPUT); pinMode(PIN_LED_DISK, OUTPUT);
}

void loop()
{
    static uint32_t t;
    while (Serial.available()) {
        int c = Serial.read();
        if (c == 't') { cap_idx = 0; cap_on = 1; delay(100); cap_on = 0; print_trace(64); }
        if (c == 'p') pin_levels();
    }
    digitalWrite(PIN_LED_MOTOR, (millis() / 500) & 1);   /* alive */
    if (millis() - t >= 3000) {
        t = millis();
        Serial.printf("\nSF8000_diag for PCB " PCB_NAME "  (t = trace, p = pin levels)");
        analyse();
    }
}
