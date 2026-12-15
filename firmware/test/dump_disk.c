/*
 * dump_disk – legge un'immagine disco SF-7000 attraverso il uPD765 emulato
 * (SEEK, SENSE INT, READ DATA con TC, come fa l'IPL) e stampa i dati in hex/ASCII.
 *
 * Uso:
 *   dump_disk <disco.sf7|.sf|.dsk>                mappa del disco + traccia 0
 *   dump_disk <disco> <traccia>                   tutta la traccia (16 settori)
 *   dump_disk <disco> <traccia> <settore>         un solo settore (settori 1-16)
 *   dump_disk <disco> -a                          tutto il disco
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/fdc765.h"

static uint8_t img[SF7K_RAWSIZE];
static uint8_t file[400000];
static fdc765_t f;
static sf7k_disk_t d;
static int errors;

static int wait_rqm(void) { for (int g = 0; g < 10000; g++) { uint8_t m = fdc_read_msr(&f); if (m & MSR_RQM) return m; } return -1; }
static void out(uint8_t v) { wait_rqm(); fdc_write_data(&f, v); }
static uint8_t in(void) { wait_rqm(); return fdc_read_data(&f); }

static void seek(uint8_t c)
{
    out(0x0F); out(0x00); out(c);
    while (!fdc_int(&f)) ;
    out(0x08); uint8_t st0 = in(), pcn = in();
    if ((st0 & 0xC0) || pcn != c) { printf("!! SEEK %u fallito: ST0=%02X PCN=%u\n", c, st0, pcn); errors++; }
}

/* READ DATA di un settore tramite il FDC; ritorna 0 se ok */
static int read_sector(uint8_t c, uint8_t r, uint8_t *buf)
{
    uint8_t cmd[9] = {0x46, 0x00, c, 0, r, 1, r, 0x0E, 0xFF};
    for (int i = 0; i < 9; i++) out(cmd[i]);
    for (int i = 0; i < SF7K_SECSIZE; i++) {
        int m = wait_rqm();
        if (m < 0 || !(m & MSR_EXM)) { printf("!! T%u S%u: fine esecuzione dopo %d byte\n", c, r, i); break; }
        buf[i] = fdc_read_data(&f);
    }
    fdc_tc(&f);
    uint8_t res[7]; for (int i = 0; i < 7; i++) res[i] = in();
    if (res[0] & 0xC0) {
        printf("!! T%u S%u: ST0=%02X ST1=%02X ST2=%02X\n", c, r, res[0], res[1], res[2]);
        errors++; return -1;
    }
    if (memcmp(buf, sf7k_disk_sector(&d, c, 0, r), SF7K_SECSIZE)) {
        printf("!! T%u S%u: dati letti diversi dall'immagine\n", c, r); errors++; return -1;
    }
    return 0;
}

static int is_empty(const uint8_t *b)
{
    for (int i = 0; i < SF7K_SECSIZE; i++) if (b[i] != 0xE5 && b[i] != 0x00) return 0;
    return 1;
}

static void hexdump(uint8_t c, uint8_t r, const uint8_t *b)
{
    printf("\n=== Traccia %u  Settore %u  (offset immagine %05Xh)%s ===\n", c, r,
           (unsigned)(((c * SF7K_SPT) + r - 1) * SF7K_SECSIZE), is_empty(b) ? "  [vuoto]" : "");
    for (int i = 0; i < SF7K_SECSIZE; i += 16) {
        printf("%02X: ", i);
        for (int j = 0; j < 16; j++) printf("%02X%s", b[i + j], j == 7 ? "  " : " ");
        printf(" |");
        for (int j = 0; j < 16; j++) putchar(b[i + j] >= 0x20 && b[i + j] < 0x7F ? b[i + j] : '.');
        printf("|\n");
    }
}

static void map(void)
{
    uint8_t buf[SF7K_SECSIZE];
    printf("\nMappa (# = dati, . = vuoto E5/00), letta tramite FDC:\n      settore 1234567890123456\n");
    for (uint8_t c = 0; c < SF7K_TRACKS; c++) {
        seek(c);
        printf("T%02u           ", c);
        for (uint8_t r = 1; r <= SF7K_SPT; r++)
            putchar(read_sector(c, r, buf) ? '!' : is_empty(buf) ? '.' : '#');
        putchar('\n');
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "uso: %s disco [traccia [settore] | -a]\n", argv[0]); return 1; }
    FILE *fp = fopen(argv[1], "rb");
    if (!fp) { perror(argv[1]); return 1; }
    size_t n = fread(file, 1, sizeof file, fp); fclose(fp);

    if (n >= 16 && (!memcmp(file, "EXTENDED CPC DSK", 16) || !memcmp(file, "MV - CPC", 8))) {
        int e = sf7k_dsk_to_raw(file, n, img);
        if (e) { fprintf(stderr, "DSK non valido (%d)\n", e); return 1; }
        printf("Immagine CPC DSK convertita in formato grezzo\n");
    } else if (n == SF7K_RAWSIZE) {
        memcpy(img, file, n);
        printf("Immagine grezza da %zu byte\n", n);
    } else { fprintf(stderr, "dimensione %zu non riconosciuta (attesi %d byte o un .dsk)\n", n, SF7K_RAWSIZE); return 1; }

    sf7k_disk_attach_raw(&d, img, true);
    fdc_init(&f); f.disk[0] = &d;

    uint8_t buf[SF7K_SECSIZE];
    int all = argc > 2 && !strcmp(argv[2], "-a");
    int t0 = 0, t1 = 0, s0 = 1, s1 = SF7K_SPT;
    if (all) t1 = SF7K_TRACKS - 1;
    else if (argc > 2) { t0 = t1 = atoi(argv[2]); if (argc > 3) s0 = s1 = atoi(argv[3]); }
    else {
        map();
        seek(0); read_sector(0, 1, buf);
        printf("\nSettore di boot: %s\n", memcmp(buf, "SYS:", 4) ? "nessuna firma SYS: (disco dati?)" : "firma SYS: presente (disco di sistema)");
    }
    if (t0 < 0 || t1 >= SF7K_TRACKS || s0 < 1 || s1 > SF7K_SPT) { fprintf(stderr, "traccia 0-39, settore 1-16\n"); return 1; }

    for (int c = t0; c <= t1; c++) {
        seek((uint8_t)c);
        for (int r = s0; r <= s1; r++)
            if (!read_sector((uint8_t)c, (uint8_t)r, buf)) hexdump((uint8_t)c, (uint8_t)r, buf);
    }
    printf("\n%d comandi FDC, %d errori\n", (int)f.cmd_count, errors);
    return errors != 0;
}
