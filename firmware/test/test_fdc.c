/* Test unitari del uPD765 emulato: scrittura, rilettura, formattazione, protezione */
#include <stdio.h>
#include <string.h>
#include "../src/fdc765.h"

static uint8_t img[SF7K_RAWSIZE];
static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FALLITO: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

static void out(fdc765_t *f, uint8_t v) { int g = 1000; while (!(fdc_read_msr(f) & MSR_RQM) && g--) ; fdc_write_data(f, v); }
static uint8_t in(fdc765_t *f) { int g = 1000; while (!(fdc_read_msr(f) & MSR_RQM) && g--) ; return fdc_read_data(f); }
static void cmd(fdc765_t *f, const uint8_t *c, int n) { for (int i = 0; i < n; i++) out(f, c[i]); }
static void result(fdc765_t *f, uint8_t *r) { for (int i = 0; i < 7; i++) r[i] = in(f); }
/* attende RQM durante l'esecuzione; ritorna false se si passa alla fase risultati */
static bool wait_exec(fdc765_t *f) { for (int g = 0; g < 1000; g++) { uint8_t m = fdc_read_msr(f); if (m & MSR_RQM) return (m & MSR_EXM) != 0; } return false; }

int main(void) {
    static fdc765_t f; static sf7k_disk_t d; uint8_t r[7];
    memset(img, 0xE5, sizeof img);
    sf7k_disk_attach_raw(&d, img, false);
    fdc_init(&f); f.disk[0] = &d;

    /* SEEK traccia 5 + SENSE INT */
    uint8_t seek[] = {0x0F, 0x00, 5}; cmd(&f, seek, 3);
    out(&f, 0x08); uint8_t st0 = in(&f), pcn = in(&f);
    CHECK((st0 & 0xF8) == 0x20 && pcn == 5, "SEEK traccia 5");
    CHECK(f.step_count == 5 && f.step_ms == 6, "SEEK 0->5: 5 passi per il buzzer");
    { uint8_t sp[] = {0x03, 0xA0, 0x02}; cmd(&f, sp, 3); }
    CHECK(f.step_ms == 6, "SPECIFY SRT=A -> 6 ms per passo");
    { uint8_t rc[] = {0x07, 0x00}; cmd(&f, rc, 2); out(&f, 0x08); in(&f); in(&f); }
    CHECK(f.step_count == 10, "RECALIBRATE 5->0: altri 5 passi");
    fdc_init(&f); f.disk[0] = &d;
    CHECK(f.step_count == 10, "il reset non azzera il contatore dei passi");
    { uint8_t sk[] = {0x0F, 0x00, 5}; cmd(&f, sk, 3); out(&f, 0x08); in(&f); in(&f); }

    /* WRITE DATA C=5 R=3..4 con TC dopo l'ultimo byte */
    uint8_t wr[] = {0x45, 0x00, 5, 0, 3, 1, 16, 0x0E, 0xFF}; cmd(&f, wr, 9);
    for (int i = 0; i < 512; i++) { wait_exec(&f); fdc_write_data(&f, (uint8_t)(i ^ 0x5A)); }
    fdc_tc(&f); result(&f, r);
    CHECK((r[0] & 0xC0) == 0 && r[1] == 0 && r[5] == 5, "WRITE DATA 2 settori, terminazione normale");
    uint8_t *s3 = sf7k_disk_sector(&d, 5, 0, 3), *s4 = sf7k_disk_sector(&d, 5, 0, 4);
    CHECK(s3 && s3[0] == 0x5A && s3[255] == (255 ^ 0x5A) && s4[0] == (256 ^ 0x5A) % 256, "dati scritti nell'immagine");
    CHECK(d.dirty_tracks & (1ull << 5), "traccia 5 marcata sporca");

    /* READ DATA rilettura */
    uint8_t rd[] = {0x46, 0x00, 5, 0, 3, 1, 16, 0x0E, 0xFF}; cmd(&f, rd, 9);
    int bad = 0; for (int i = 0; i < 512; i++) { wait_exec(&f); if (fdc_read_data(&f) != (uint8_t)(i ^ 0x5A)) bad++; }
    fdc_tc(&f); result(&f, r);
    CHECK(bad == 0 && (r[0] & 0xC0) == 0, "READ DATA rilegge gli stessi byte");

    /* FORMAT TRACK traccia 7, 16 settori N=1, riempimento 0xAA */
    uint8_t sk7[] = {0x0F, 0x00, 7}; cmd(&f, sk7, 3); out(&f, 0x08); in(&f); in(&f);
    uint8_t fm[] = {0x4D, 0x00, 1, 16, 0x2A, 0xAA}; cmd(&f, fm, 6);
    for (int s = 1; s <= 16; s++) { uint8_t id[4] = {7, 0, (uint8_t)s, 1}; for (int k = 0; k < 4; k++) { wait_exec(&f); fdc_write_data(&f, id[k]); } }
    result(&f, r);
    uint8_t *t7 = sf7k_disk_sector(&d, 7, 0, 1), *t7e = sf7k_disk_sector(&d, 7, 0, 16);
    CHECK((r[0] & 0xC0) == 0 && t7[0] == 0xAA && t7e[255] == 0xAA, "FORMAT TRACK riempie con 0xAA");

    /* Protezione da scrittura */
    d.write_protect = true;
    cmd(&f, wr, 9); result(&f, r);
    CHECK((r[0] & 0xC0) == 0x40 && (r[1] & 0x02), "WRITE con disco protetto -> NW");
    out(&f, 0x04); out(&f, 0x00); uint8_t st3 = in(&f);
    CHECK(st3 & 0x40, "SENSE DRIVE STATUS riporta WP");

    /* settore inesistente */
    d.write_protect = false;
    uint8_t rdx[] = {0x46, 0x00, 7, 0, 20, 1, 20, 0x0E, 0xFF}; cmd(&f, rdx, 9); result(&f, r);
    CHECK((r[0] & 0xC0) == 0x40 && (r[1] & 0x04), "READ settore 20 -> ND");

    printf("%s (%d falliti)\n", fails ? "TEST FALLITI" : "TUTTI I TEST OK", fails);
    return fails != 0;
}
