/*
 * SF8000_test – prova del firmware SF-8000 sulla sola WeAct RP2350B
 * (senza PCB e senza SC-3000).
 *
 * ATTENZIONE: da usare solo con la WeAct scollegata dall'SC-3000.
 * Lo sketch accende il LED del modulo (GP25), che sul PCB SF-8000 è la linea A4 del bus.
 *
 * Cosa fa, con il Monitor seriale a 115200 baud:
 *   1. legge tutti i 640 settori del disco attraverso il uPD765 emulato e li
 *      confronta con l'immagine;
 *   2. esegue sull'RP2350 lo Z80 emulato con l'IPL e il disco (stessi moduli del
 *      firmware vero: fdc765, sf7k_io, sf7k_disk, sf7k_kbd) per 15 s di tempo Z80
 *      e stampa lo schermo dell'SC-3000;
 *   3. ripete il punto 2 simulando CTRL+FUNC+R (reset) a metà.
 * Comandi: b = ripeti l'avvio, r = avvio con reset da tastiera,
 *          d <traccia> <settore> = stampa un settore, t = test dei settori.
 *
 * Le immagini sono in images.h, generato da make_images.py a partire dai tuoi file:
 * contengono software Sega, quindi non vanno pubblicate.
 */
#include <Arduino.h>
#include "src/fdc765.h"
#include "src/sf7k_io.h"
#include "src/sf7k_disk.h"
#include "src/sf7k_kbd.h"
#include "src/z80.h"
#include "images.h"          /* ipl_rom[8192], disk_image[163840], disk_name */

#define LED_PIN   25
#define CPU_HZ    3579545UL
#define FRAME_CYC (CPU_HZ / 60)

static z80 cpu;
static sf7k_io_t io;
static sf7k_disk_t d0;
static sf7k_kbd_t snoop;
static uint8_t ram[65536];
static uint8_t disk0[SF7K_RAWSIZE];      /* copia scrivibile in RAM, come sulla cartuccia */
static uint8_t vram[16384];
static uint8_t vreg[8], vlatch, vbuf, vstat; static bool vflag; static uint16_t vaddr;
static bool stub_mode;
static double reset_at = -1;             /* secondi Z80 a cui simulare CTRL+FUNC+R */
static uint8_t kbd_row;
static uint32_t fdc_reads, fdc_errors;
static uint32_t io_rd_max, io_wr_max;     /* cicli CPU massimi per una chiamata (come sulla cartuccia) */
static uint32_t rd_max_port[16], wr_max_port[16], rd_over, wr_over, rd_calls, wr_calls;
static volatile int romsel_event = -1;    /* stampato fuori dalla misura */
/* Budget reale dello Z80 a 3,58 MHz: per una IN la risposta va data entro ~600 ns dallo strobe;
   una OUT può essere elaborata fino a ~950 ns (fino alla lettura di memoria successiva). */
#define RD_LIMIT_NS 600
#define WR_LIMIT_NS 950
/* contatore di cicli DWT del Cortex-M33: 32 bit, una sola istruzione, nessuna interruzione */
#define DEMCR      (*(volatile uint32_t *)0xE000EDFCu)
#define DWT_CTRL   (*(volatile uint32_t *)0xE0001000u)
#define DWT_CYCCNT (*(volatile uint32_t *)0xE0001004u)
static uint32_t dwt_overhead;
static void dwt_init() { DEMCR |= 1u << 24; DWT_CYCCNT = 0; DWT_CTRL |= 1u;
    uint32_t a = DWT_CYCCNT, b = DWT_CYCCNT; dwt_overhead = b - a; }
/* la misura avviene interamente in RAM, come sul core 1 della cartuccia:
   chiamare le funzioni in RAM da codice in flash passa da un trampolino in flash,
   e i suoi mancati accessi in cache falserebbero i tempi */
static __attribute__((noinline)) uint8_t __not_in_flash_func(timed_read)(uint8_t port, bool *drv, uint32_t *dc)
{
    uint32_t c0 = DWT_CYCCNT;
    uint8_t v = sf7k_io_read(&io, port, drv);
    uint32_t d = DWT_CYCCNT - c0;
    *dc = d > dwt_overhead ? d - dwt_overhead : 0;
    return v;
}
static __attribute__((noinline)) void __not_in_flash_func(timed_write)(uint8_t port, uint8_t v, uint32_t *dc)
{
    uint32_t c0 = DWT_CYCCNT;
    sf7k_io_write(&io, port, v);
    uint32_t d = DWT_CYCCNT - c0;
    *dc = d > dwt_overhead ? d - dwt_overhead : 0;
}
static uint32_t rd_hist[8], wr_hist[8];   /* <100, <200, <300, <400, <600, <800, <1200, oltre (ns) */
static int hbin(uint32_t ns) { static const uint32_t lim[7] = {100, 200, 300, 400, 600, 800, 1200};
    for (int i = 0; i < 7; i++) if (ns < lim[i]) return i; return 7; }

static double emu_t() { return (double)cpu.cyc / CPU_HZ; }

/* ---------- VDP minimo: solo quanto serve per leggere lo schermo testo ---------- */
static void vdp_ctrl(uint8_t v)
{
    if (!vflag) { vlatch = v; vflag = true; return; }
    vflag = false;
    if (v & 0x80) { vreg[v & 7] = vlatch; return; }
    vaddr = (uint16_t)(((v & 0x3F) << 8) | vlatch);
    if (!(v & 0x40)) { vbuf = vram[vaddr]; vaddr = (vaddr + 1) & 0x3FFF; }
}

/* ---------- memoria ---------- */
static uint8_t rd(void *, uint16_t a)
{
    if (stub_mode) {                       /* tutto FFh = RST 38h; a 0038h: DI / OUT (EFh),A / JP 0000h */
        static const uint8_t stub[] = {0xF3, 0xD3, 0xEF, 0xC3, 0x00, 0x00};
        return (a >= 0x38 && a < 0x38 + sizeof stub) ? stub[a - 0x38] : 0xFF;
    }
    if (a < 0x4000 && sf7k_ipl_mapped(&io)) return ipl_rom[a & 0x1FFF];
    return ram[a];
}
static void wr(void *, uint16_t a, uint8_t v) { ram[a] = v; }

/* ---------- tastiera: solo CTRL+FUNC+R simulato ---------- */
static uint8_t key_mask(int row, int port)
{
    double t = emu_t();
    if (reset_at < 0 || t < reset_at || t > reset_at + 0.6) return 0;
    uint8_t m = 0;
    if (row == 6 && port == 1) m |= 0x04;                          /* CTRL */
    if (row == 5 && port == 1) m |= 0x08;                          /* FUNC */
    if (row == 3 && port == 0 && t > reset_at + 0.1 && t < reset_at + 0.4) m |= 0x02;  /* R */
    return m;
}

/* ---------- porte ---------- */
static uint8_t pin(z80 *, uint8_t p)
{
    bool drv;
    uint32_t irq = save_and_disable_interrupts();     /* come il core 1 della cartuccia */
    uint32_t dc;
    uint8_t v = timed_read(p, &drv, &dc);
    restore_interrupts(irq);
    if (drv) {
        rd_calls++;
        if (dc > io_rd_max) io_rd_max = dc;
        if (dc > rd_max_port[p & 15]) rd_max_port[p & 15] = dc;
        uint32_t ns = (uint32_t)(dc * 1000ull / (rp2040.f_cpu() / 1000000));
        if (ns > RD_LIMIT_NS) rd_over++;
        rd_hist[hbin(ns)]++;
    }
    if (drv) return v;
    if ((p & 0xC0) == 0x80) {
        if (p & 1) { uint8_t s = vstat; vstat &= 0x1F; vflag = false; return s; }
        v = vbuf; vbuf = vram[vaddr]; vaddr = (vaddr + 1) & 0x3FFF; vflag = false; return v;
    }
    if ((p & 0x60) == 0x40) {
        int r = kbd_row & 7;
        v = 0xFF;
        if ((p & 3) == 0) v = (uint8_t)~key_mask(r, 0);
        else if ((p & 3) == 1) v = (uint8_t)(~key_mask(r, 1) | 0xF0);
        uint32_t ms = (uint32_t)(emu_t() * 1000);
        kbd_io_read(&snoop, p, v, ms);
        kbd_action_t a = kbd_poll(&snoop, ms);
        if (a == KBD_RESET) { Serial.printf("[%7.3f s] CTRL+FUNC+R riconosciuto: reset\n", emu_t()); stub_mode = true; }
        else if (a) Serial.printf("[%7.3f s] tasti rapidi: azione %d\n", emu_t(), (int)a);
        return v;
    }
    return 0xFF;
}
static void pout(z80 *, uint8_t p, uint8_t v)
{
    kbd_io_write(&snoop, p, v);
    if (stub_mode && p == 0xEF) { stub_mode = false; sf7k_io_init(&io); Serial.printf("[%7.3f s] stub eseguito, IPL rimappato\n", emu_t()); return; }
    if ((p & 0xF0) == 0xE0) {
        uint32_t irq = save_and_disable_interrupts();
        uint32_t dc;
        timed_write(p, v, &dc);
        restore_interrupts(irq);
        wr_calls++;
        if (dc > io_wr_max) io_wr_max = dc;
        if (dc > wr_max_port[p & 15]) wr_max_port[p & 15] = dc;
        uint32_t ns = (uint32_t)(dc * 1000ull / (rp2040.f_cpu() / 1000000));
        if (ns > WR_LIMIT_NS) wr_over++;
        wr_hist[hbin(ns)]++;
        return;
    }
    if ((p & 0xC0) == 0x80) {
        if (p & 1) vdp_ctrl(v);
        else { vram[vaddr] = v; vbuf = v; vaddr = (vaddr + 1) & 0x3FFF; vflag = false; }
        return;
    }
    if ((p & 0x20) == 0 && (p & 3) == 2) kbd_row = v;
}

/* tempo Z80 in us, aggiornato fuori dalla misura: la funzione chiamata dalle periferiche
   deve essere veloce e in RAM come sulla cartuccia (lì è time_us_32) */
static volatile uint32_t emu_us;
static uint32_t __not_in_flash_func(now_us)(void *) { return emu_us; }
static void __not_in_flash_func(romsel)(void *, bool ipl) { romsel_event = ipl; }   /* niente stampa dentro la misura */
static void fdclog(const char *m)
{
    if (!strncmp(m, "READ DATA", 9)) fdc_reads++;
    if (strstr(m, "ST0=4")) { fdc_errors++; Serial.printf("[%7.3f s] %s\n", emu_t(), m); }
}

static void dump_screen()
{
    bool text = (vreg[1] & 0x10) != 0;
    uint16_t nt = (uint16_t)((vreg[2] & 0x0F) * 0x400);
    int cols = text ? 40 : 32;
    Serial.println("+----------------------------------------+");
    for (int y = 0; y < 24; y++) {
        char line[42]; bool any = false;
        for (int x = 0; x < cols; x++) {
            uint8_t c = vram[(nt + y * cols + x) & 0x3FFF];
            line[x] = (c >= 0x20 && c < 0x7F) ? (char)c : ' ';
            if (line[x] != ' ') any = true;
        }
        line[cols] = 0;
        if (any) Serial.printf("|%-40s|\n", line);
    }
    Serial.println("+----------------------------------------+");
}

/* ---------- avvio emulato: IPL + disco ---------- */
static void run_boot(double secs, double reset_time)
{
    memcpy(disk0, disk_image, SF7K_RAWSIZE);
    sf7k_disk_attach_raw(&d0, disk0, false);
    memset(&io, 0, sizeof io);
    io.now_us = now_us; io.romsel_changed = romsel; io.fdc.log = fdclog;
    io.fdc.disk[0] = &d0;
    sf7k_io_init(&io);
    kbd_init(&snoop);
    memset(ram, 0, sizeof ram); memset(vram, 0, sizeof vram); memset(vreg, 0, sizeof vreg);
    vflag = false; stub_mode = false; reset_at = reset_time; fdc_reads = fdc_errors = 0; io_rd_max = io_wr_max = 0; rd_over = wr_over = rd_calls = wr_calls = 0;
    memset(rd_max_port, 0, sizeof rd_max_port); memset(wr_max_port, 0, sizeof wr_max_port);
    memset(rd_hist, 0, sizeof rd_hist); memset(wr_hist, 0, sizeof wr_hist);

    z80_init(&cpu);
    cpu.read_byte = rd; cpu.write_byte = wr; cpu.port_in = pin; cpu.port_out = pout;
    Serial.printf("\nAvvio emulato (test v5): IPL + \"%s\", %.0f s di tempo Z80%s\n", disk_name, secs,
                  reset_time >= 0 ? ", CTRL+FUNC+R simulato" : "");
    unsigned long next_frame = FRAME_CYC, end = (unsigned long)(secs * CPU_HZ);
    uint32_t t0 = millis();
    while (cpu.cyc < end) {
        z80_step(&cpu);
        emu_us = (uint32_t)(((uint64_t)cpu.cyc * 1144u) >> 12);     /* cicli / 3,58 MHz */
        if (romsel_event >= 0) { Serial.printf("[%7.3f s] /ROMSEL -> %s\n", emu_t(), romsel_event ? "IPL" : "RAM"); romsel_event = -1; }
        if (cpu.cyc >= next_frame) {
            next_frame += FRAME_CYC;
            vstat |= 0x80;
            if (vreg[1] & 0x20) z80_gen_int(&cpu, 0xFF);
            if ((next_frame / FRAME_CYC) % 30 == 0) digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        }
    }
    uint32_t ms = millis() - t0;
    Serial.printf("Fatto in %.2f s reali (Z80 emulato a %.1f MHz equivalenti), %u comandi FDC\n",
                  ms / 1000.0, (double)cpu.cyc / (ms * 1000.0), (unsigned)io.fdc.cmd_count);
    uint32_t mhz = rp2040.f_cpu() / 1000000;
    Serial.printf("Periferiche E0-EF (interruzioni disattivate, come sulla cartuccia):\n");
    Serial.printf("  letture:   %u, max %u cicli = %.0f ns, oltre %d ns: %u\n", (unsigned)rd_calls,
                  (unsigned)io_rd_max, io_rd_max * 1000.0 / mhz, RD_LIMIT_NS, (unsigned)rd_over);
    Serial.printf("  scritture: %u, max %u cicli = %.0f ns, oltre %d ns: %u\n", (unsigned)wr_calls,
                  (unsigned)io_wr_max, io_wr_max * 1000.0 / mhz, WR_LIMIT_NS, (unsigned)wr_over);
    Serial.print("  max per porta (ns) lettura/scrittura:");
    for (int i = 0; i < 16; i++)
        if (rd_max_port[i] || wr_max_port[i])
            Serial.printf("  E%X=%.0f/%.0f", i, rd_max_port[i] * 1000.0 / mhz, wr_max_port[i] * 1000.0 / mhz);
    Serial.println();
    Serial.println("  distribuzione (ns)   <100   <200   <300   <400   <600   <800  <1200  oltre");
    Serial.print("  letture         "); for (int i = 0; i < 8; i++) Serial.printf(" %6u", (unsigned)rd_hist[i]); Serial.println();
    Serial.print("  scritture       "); for (int i = 0; i < 8; i++) Serial.printf(" %6u", (unsigned)wr_hist[i]); Serial.println();
    Serial.println(!rd_over && !wr_over ? "  -> tempi compatibili con il bus dello Z80" : "  -> ATTENZIONE: alcune chiamate troppo lunghe per il bus");
    dump_screen();
}

/* ---------- lettura di tutti i settori tramite il FDC emulato ---------- */
static fdc765_t tf;
static int wait_rqm() { for (int g = 0; g < 10000; g++) { uint8_t m = fdc_read_msr(&tf); if (m & MSR_RQM) return m; } return -1; }
static void fout(uint8_t v) { wait_rqm(); fdc_write_data(&tf, v); }
static uint8_t fin() { wait_rqm(); return fdc_read_data(&tf); }
static bool read_sector(uint8_t c, uint8_t r, uint8_t *buf)
{
    uint8_t cmd[9] = {0x46, 0x00, c, 0, r, 1, r, 0x0E, 0xFF};
    for (int i = 0; i < 9; i++) fout(cmd[i]);
    for (int i = 0; i < SF7K_SECSIZE; i++) { int m = wait_rqm(); if (m < 0 || !(m & MSR_EXM)) return false; buf[i] = fdc_read_data(&tf); }
    fdc_tc(&tf);
    uint8_t res[7]; for (int i = 0; i < 7; i++) res[i] = fin();
    return !(res[0] & 0xC0);
}
static void seek(uint8_t c)
{
    fout(0x0F); fout(0x00); fout(c);
    while (!fdc_int(&tf)) ;
    fout(0x08); fin(); fin();
}
static void prepare_fdc()
{
    memcpy(disk0, disk_image, SF7K_RAWSIZE);
    sf7k_disk_attach_raw(&d0, disk0, true);
    fdc_init(&tf); tf.disk[0] = &d0;
}
static void test_sectors()
{
    prepare_fdc();
    uint8_t buf[SF7K_SECSIZE]; int bad = 0; uint32_t t0 = micros();
    for (uint8_t c = 0; c < SF7K_TRACKS; c++) {
        seek(c);
        for (uint8_t r = 1; r <= SF7K_SPT; r++)
            if (!read_sector(c, r, buf) || memcmp(buf, sf7k_disk_sector(&d0, c, 0, r), SF7K_SECSIZE)) bad++;
    }
    Serial.printf("Test FDC: %d settori letti in %.1f ms, %d errori -> %s\n", SF7K_TRACKS * SF7K_SPT,
                  (micros() - t0) / 1000.0, bad, bad ? "FALLITO" : "OK");
}
static void dump_sector(int c, int r)
{
    if (c < 0 || c >= SF7K_TRACKS || r < 1 || r > SF7K_SPT) { Serial.println("traccia 0-39, settore 1-16"); return; }
    prepare_fdc(); seek((uint8_t)c);
    uint8_t b[SF7K_SECSIZE];
    if (!read_sector((uint8_t)c, (uint8_t)r, b)) { Serial.println("errore di lettura"); return; }
    Serial.printf("Traccia %d settore %d:\n", c, r);
    for (int i = 0; i < SF7K_SECSIZE; i += 16) {
        Serial.printf("%02X: ", i);
        for (int j = 0; j < 16; j++) Serial.printf("%02X ", b[i + j]);
        Serial.print(" |");
        for (int j = 0; j < 16; j++) Serial.print((char)(b[i + j] >= 0x20 && b[i + j] < 0x7F ? b[i + j] : '.'));
        Serial.println("|");
    }
}

void setup()
{
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);
    dwt_init();
    Serial.begin(115200);
    uint32_t t = millis();
    while (!Serial && millis() - t < 5000) delay(10);       /* aspetta il Monitor seriale fino a 5 s */
    Serial.printf("\n=== SF-8000 test v5 su WeAct RP2350B, CPU a %lu MHz ===\n", (unsigned long)(rp2040.f_cpu() / 1000000));
    test_sectors();
    run_boot(15, -1);
    run_boot(30, 15);
    Serial.println("\nComandi: b = avvio, r = avvio con reset da tastiera, t = test settori, d <traccia> <settore>");
}

void loop()
{
    if (!Serial.available()) { digitalWrite(LED_PIN, (millis() / 500) & 1); return; }
    String l = Serial.readStringUntil('\n'); l.trim();
    if (l == "b") run_boot(15, -1);
    else if (l == "r") run_boot(30, 15);
    else if (l == "t") test_sectors();
    else if (l.startsWith("d")) { int c = -1, r = -1; sscanf(l.c_str() + 1, "%d %d", &c, &r); dump_sector(c, r); }
    else if (l.length()) Serial.println("Comandi: b, r, t, d <traccia> <settore>");
}
