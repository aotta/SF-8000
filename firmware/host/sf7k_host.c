/*
 * SF-8000 – banco di prova su PC
 *
 * Esegue il vero IPL dell'SF-7000 su un core Z80 con:
 *   - le periferiche SF-7000 emulate del firmware (src/sf7k_io.c, src/fdc765.c)
 *   - 64 KB di RAM + IPL commutato da PC6 dell'8255 (stessa logica del firmware)
 *   - uno stub minimale dell'SC-3000: VDP TMS9918 (VRAM, registri, interrupt di
 *     quadro), tastiera senza tasti premuti, PSG ignorato
 * Alla fine stampa lo schermo (tabella dei nomi del VDP come testo) e il log del FDC.
 *
 * Uso: sf7k_host <ipl.rom> <disco.sf7|.dsk|cartella> [secondi] [-v] [-k sec] [-c sec R|LEFT|RIGHT|CR|W|1|2]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "z80.h"
#include "sf7k_io.h"
#include "sf7k_disk.h"
#include "sf7k_kbd.h"
#include "sf7k_boot.h"
#include "sf7k_cart.h"
#include "sf7k_menu.h"
#include <dirent.h>
#include <sys/stat.h>

#define CPU_HZ 3579545u
#define FRAME_CYC (CPU_HZ / 60u)

static uint8_t ram[65536];
static uint8_t ipl[8192];
static uint8_t disk0[SF7K_RAWSIZE];
static sf7k_disk_t d0;
static sf7k_io_t io;
static z80 cpu;
static int verbose;

/* ---------- VDP TMS9918 minimale ---------- */
static uint8_t vram[16384], vreg[8], vstat, vlatch, vbuf;
static int vflag; static uint16_t vaddr;
static void vdp_ctrl(uint8_t v)
{
    if (!vflag) { vlatch = v; vflag = 1; return; }
    vflag = 0;
    if (v & 0x80) { vreg[v & 7] = vlatch; return; }
    vaddr = (uint16_t)(((v & 0x3F) << 8) | vlatch);
    if (!(v & 0x40)) { vbuf = vram[vaddr]; vaddr = (vaddr + 1) & 0x3FFF; }
}
static uint8_t vdp_status(void) { uint8_t s = vstat; vstat &= 0x1F; vflag = 0; return s; }
static uint8_t vdp_data_r(void) { uint8_t v = vbuf; vbuf = vram[vaddr]; vaddr = (vaddr + 1) & 0x3FFF; vflag = 0; return v; }
static void vdp_data_w(uint8_t v) { vram[vaddr] = v; vbuf = v; vaddr = (vaddr + 1) & 0x3FFF; vflag = 0; }

/* ---------- tastiera SC-3000: matrice simulata con pressioni temporizzate ---------- */
typedef struct { double t; int row, port, bit; double len; const char *name; } press_t;
#define MAX_PRESSES 100000
static press_t presses[MAX_PRESSES]; static int npresses;
static uint8_t kbd_row_sel;
static sf7k_kbd_t snoop;          /* il modulo del firmware che "spia" la tastiera sul bus */
static int stub_mode;             /* 1 = la cartuccia serve lo stub RST 38h (reset) */
static int cart_mode;             /* 1 = modo cartuccia (ROM da 0000h) */
static sf7k_cart_t cart;
static uint8_t cart_buf[2 * 163840];
static sf7k_dblnmi_t dbl;
static double nmi_at[16]; static int n_nmi;
/* menu a video (-M menu.rom cartella): risponde ai comandi come il firmware */
static int menu_mode; static char menu_dir[512], menu_root[256];
typedef struct { char name[128]; uint8_t type; } ment_t;
static ment_t ments[256]; static int n_ments;
static int ment_cmp(const void *a, const void *b)
{
    const ment_t *x = a, *y = b;
    if (x->type != y->type && (x->type == MENU_T_UP || y->type == MENU_T_UP)) return x->type == MENU_T_UP ? -1 : 1;
    if ((x->type == MENU_T_DIR) != (y->type == MENU_T_DIR)) return x->type == MENU_T_DIR ? -1 : 1;
    return strcasecmp(x->name, y->name);
}
static int ends(const char *n, const char *e) { size_t a = strlen(n), b = strlen(e); return a >= b && !strcasecmp(n + a - b, e); }
static void menu_scan(void)
{
    char full[800]; snprintf(full, sizeof full, "%s%s", menu_root, menu_dir);
    n_ments = 0;
    if (strcmp(menu_dir, "/")) { strcpy(ments[0].name, ".."); ments[0].type = MENU_T_UP; n_ments = 1; }
    DIR *d = opendir(full); struct dirent *e;
    while (d && (e = readdir(d)) && n_ments < 256) {
        if (e->d_name[0] == '.') continue;
        char p[1400]; snprintf(p, sizeof p, "%s/%s", full, e->d_name);
        struct stat st; if (stat(p, &st)) continue;
        uint8_t t = S_ISDIR(st.st_mode) ? MENU_T_DIR :
                    (ends(e->d_name, ".sf7") || ends(e->d_name, ".sf") || ends(e->d_name, ".dsk")) ? MENU_T_DISK :
                    (ends(e->d_name, ".sc") || ends(e->d_name, ".sg") || ends(e->d_name, ".rom") || ends(e->d_name, ".bin")) ? MENU_T_ROM : 0;
        if (!t) continue;
        snprintf(ments[n_ments].name, sizeof ments[0].name, "%s", e->d_name); ments[n_ments++].type = t;
    }
    if (d) closedir(d);
    qsort(ments, (size_t)n_ments, sizeof ments[0], ment_cmp);
}
static void menu_get(void *ctx, int i, const char **name, uint8_t *type) { (void)ctx; *name = ments[i].name; *type = ments[i].type; }
static double emu_t(void) { return (double)cpu.cyc / CPU_HZ; }
static void add_press(double t, int row, int port, int bit, double len, const char *name)
{ if (npresses < MAX_PRESSES) presses[npresses++] = (press_t){t, row, port, bit, len, name}; }
/* tasto premuto adesso nella riga r? ritorna la maschera (bit = 1 premuto) */
static uint8_t pressed(int r, int port)
{
    uint8_t m = 0; double t = emu_t();
    static int first;                       /* le pressioni sono ordinate per tempo (qsort in main) */
    while (first < npresses && presses[first].t + 1.0 < t) first++;
    for (int i = first; i < npresses && presses[i].t <= t; i++)
        if (presses[i].row == r && presses[i].port == port && t >= presses[i].t && t < presses[i].t + presses[i].len)
            m |= (uint8_t)(1u << presses[i].bit);
    return m;
}
/* CTRL + SHIFT tenuti 0,6 s, il tasto premuto dopo 0,1 s per 0,3 s */
static int add_combo(double t, const char *k)
{
    static const struct { const char *n; int row, port, bit; } tab[] = {
        {"R",3,0,1},{"LEFT",5,0,5},{"RIGHT",6,0,5},{"CR",5,0,6},{"W",1,0,1},{"1",0,0,0},{"2",1,0,0} };
    for (unsigned i = 0; i < sizeof tab / sizeof tab[0]; i++)
        if (!strcmp(k, tab[i].n)) {
            add_press(t, 6, 1, 2, 0.6, "CTRL"); add_press(t, 6, 1, 3, 0.6, "SHIFT");
            add_press(t + 0.1, tab[i].row, tab[i].port, tab[i].bit, 0.3, tab[i].n);
            return 0;
        }
    return -1;
}
static void add_text(double t, const char *txt);
/* digita un file di testo: ogni riga seguita da RETURN e da una pausa; ritorna il tempo finale */
static double add_text_file(double t, const char *path)
{
    FILE *f = fopen(path, "r"); if (!f) { perror(path); exit(1); }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        size_t n = strcspn(line, "\r\n"); line[n] = 0;
        if (!n) continue;
        if (!strncmp(line, "#WAIT", 5)) { t += atof(line + 5); continue; }   /* pausa in secondi */
        strcat(line, "|");
        add_text(t, line);
        t += 0.12 * (double)strlen(line) + 0.6;
    }
    fclose(f);
    return t;
}
static int press_cmp(const void *a, const void *b)
{ double d = ((const press_t *)a)->t - ((const press_t *)b)->t; return d < 0 ? -1 : d > 0; }
/* ---------- "microSD" simulata: una cartella con le immagini ---------- */
static char sd_dir[512];                 /* vuoto = disco singolo da riga di comando */
static char *sd_names[256]; static int sd_count;
static int sd_sel = -1, sd_mounted = -1, sd_drive;
static bool sd_wp;
static int load_image(const char *path, uint8_t *out)
{
    static uint8_t img[400000];
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    long n = (long)fread(img, 1, sizeof img, f); fclose(f);
    if (n == SF7K_RAWSIZE) { memcpy(out, img, SF7K_RAWSIZE); return 0; }
    return sf7k_dsk_to_raw(img, (size_t)n, out) == 0 ? 0 : -2;
}
static char *read_text(const char *name)
{
    char path[800]; snprintf(path, sizeof path, "%s/%s", sd_dir, name);
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    static char buf[2][4096]; static int k; char *b = buf[k ^= 1];
    size_t n = fread(b, 1, sizeof buf[0] - 1, f); fclose(f); b[n] = 0; return b;
}
static bool sd_is_system(int i, void *c)
{
    (void)c; static uint8_t tmp[SF7K_RAWSIZE]; char path[800];
    snprintf(path, sizeof path, "%s/%s", sd_dir, sd_names[i]);
    return load_image(path, tmp) == 0 && !memcmp(tmp, "SYS:", 4);
}
static int cmp_names(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void sd_scan(void)
{
    DIR *d = opendir(sd_dir); struct dirent *e;
    while (d && (e = readdir(d)) && sd_count < 256) {
        const char *x = strrchr(e->d_name, '.');
        if (x && (!strcmp(x, ".sf7") || !strcmp(x, ".sf") || !strcmp(x, ".dsk") || !strcmp(x, ".SF7") || !strcmp(x, ".DSK")))
            { size_t l = strlen(e->d_name) + 1; sd_names[sd_count] = malloc(l); memcpy(sd_names[sd_count++], e->d_name, l); }
    }
    if (d) closedir(d);
    qsort(sd_names, (size_t)sd_count, sizeof sd_names[0], cmp_names);
}
static void oled(void)
{
    printf("[%8.3f s] OLED: drive %d  %s%s%s\n", emu_t(), sd_drive, sd_sel >= 0 ? sd_names[sd_sel] : "(vuoto)",
           sd_sel == sd_mounted ? "  [inserito]" : "  [scelto, CR per inserire]", sd_wp ? "  WP" : "");
}
static void sd_mount(int i)
{
    char path[800]; snprintf(path, sizeof path, "%s/%s", sd_dir, sd_names[i]);
    if (load_image(path, disk0)) { printf("immagine %s non leggibile\n", sd_names[i]); return; }
    sf7k_disk_attach_raw(&d0, disk0, sd_wp);
    sd_mounted = sd_sel = i;
}

/* digitazione di testo: carattere -> riga, porta, bit (+ SHIFT) secondo la matrice SC-3000 */
static int key_of(char ch, int *row, int *port, int *bit, int *shift)
{
    static const char *rowsA[7] = {"1QAZ\x01,KI", "2WSX .LO", "3EDC\x01/;P", "4RFV\x01\x01:@", "5TGB\x01\x01][", "6YHN\x01\x01\r", "7UJM"};
    static const char rowsB[7] = {'8', '9', '0', '-', '^', 0, 0};
    *shift = 0;
    static const char shifted[] = "!1\"2#3$4%5&6'7(8)9=-+;*:<,>.?/";
    const char *q = strchr(shifted, ch);
    if (ch && q && ((q - shifted) & 1) == 0) { ch = q[1]; *shift = 1; }
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    for (int r = 0; r < 7; r++) {
        const char *p = strchr(rowsA[r], ch);
        if (p && ch != 1) { *row = r; *port = 0; *bit = (int)(p - rowsA[r]); return 0; }
        if (rowsB[r] == ch) { *row = r; *port = 1; *bit = 0; return 0; }
    }
    if (ch == '\r') { *row = 5; *port = 0; *bit = 6; return 0; }
    return -1;
}
static void add_text(double t, const char *txt)
{
    for (const char *c = txt; *c; c++, t += 0.12) {
        char ch = *c == '|' ? '\r' : *c;
        int r, po, b, sh;
        if (key_of(ch, &r, &po, &b, &sh)) { fprintf(stderr, "carattere non gestito: %c\n", *c); continue; }
        if (sh) add_press(t, 6, 1, 3, 0.07, "SHIFT");
        add_press(t, r, po, b, 0.06, "k");
    }
}

static const char *act_name(kbd_action_t a)
{
    static const char *n[] = {"-", "RESET", "DISCO PRECEDENTE", "DISCO SUCCESSIVO", "INSERISCI", "PROTEZIONE", "DRIVE 0", "DRIVE 1", "MENU", "JOYSTICK MENU"};
    return n[a];
}
static void kbd_action(kbd_action_t a)
{
    printf("[%8.3f s] tasti rapidi: CTRL+SHIFT -> %s (PC=%04X)\n", emu_t(), act_name(a), cpu.pc);
    if (a == KBD_RESET) stub_mode = 1;     /* come il firmware: si serve lo stub RST 38h */
    if (!sd_dir[0] || !sd_count) return;
    switch (a) {
    case KBD_NEXT: sd_sel = (sd_sel + 1) % sd_count; oled(); break;
    case KBD_PREV: sd_sel = (sd_sel + sd_count - 1) % sd_count; oled(); break;
    case KBD_WPROT: sd_wp = !sd_wp; d0.write_protect = sd_wp; oled(); break;
    case KBD_INSERT: {
        sd_mount(sd_sel); oled();
        char txt[300], path[800]; boot_make_last(txt, sizeof txt, sd_names[sd_mounted], NULL);
        snprintf(path, sizeof path, "%s/last.txt", sd_dir);
        FILE *f = fopen(path, "wb"); if (f) { fputs(txt, f); fclose(f); printf("[%8.3f s] scritto last.txt: %s\n", emu_t(), sd_names[sd_mounted]); }
        break; }
    default: break;
    }
}

/* ---------- memoria: stessa logica del firmware ---------- */
static uint8_t rd(void *u, uint16_t a)
{
    (void)u;
    if (stub_mode) {                       /* tutto FFh = RST 38h; a 0038h: DI / OUT (EFh),A / JP 0000h */
        static const uint8_t stub[] = {0xF3, 0xD3, 0xEF, 0xC3, 0x00, 0x00};
        return (a >= 0x38 && a < 0x38 + sizeof stub) ? stub[a - 0x38] : 0xFF;
    }
    if (cart_mode) return sf7k_cart_rd(&cart, a);
    if (a < 0x4000 && sf7k_ipl_mapped(&io)) return ipl[a & 0x1FFF];
    return ram[a];
}
static void wr(void *u, uint16_t a, uint8_t v)
{
    (void)u;
    if (cart_mode) { sf7k_cart_wr(&cart, a, v); return; }
    ram[a] = v;                            /* scrive sempre in RAM */
}

/* ---------- porte ---------- */
static uint8_t pin(z80 *z, uint8_t p)
{
    (void)z;
    bool drv = false;
    uint8_t v = 0xFF;
    if (!cart_mode) v = sf7k_io_read(&io, p, &drv);    /* in modo cartuccia E0-EF non rispondono */
    if (drv) return v;
    if ((p & 0xC0) == 0x80) return (p & 1) ? vdp_status() : vdp_data_r();
    if ((p & 0x60) == 0x40) {                       /* PPI tastiera SC-3000 (DC-DF + mirror) */
        uint8_t r = kbd_row_sel & 7, v = 0xFF;
        if ((p & 3) == 0) v = (uint8_t)~pressed(r, 0);
        else if ((p & 3) == 1) v = (uint8_t)(~pressed(r, 1) | 0xF0);
        kbd_io_read(&snoop, p, v, (uint32_t)(emu_t() * 1000));     /* la cartuccia campiona il bus */
        kbd_action_t a = kbd_poll(&snoop, (uint32_t)(emu_t() * 1000));
        if (a) kbd_action(a);
        return v;
    }
    return 0xFF;
}
static void pout(z80 *z, uint8_t p, uint8_t v)
{
    (void)z;
    kbd_io_write(&snoop, p, v);                     /* ogni scrittura I/O passa dallo snooper */
    if (stub_mode && p == 0xEF) {                   /* lo stub segnala: si riparte dall'IPL */
        stub_mode = 0; sf7k_io_init(&io);
        memset(ram, 0, sizeof ram);      /* reset = riaccensione: l'IPL rifà l'avvio completo */
        printf("[%8.3f s] reset: stub eseguito, IPL rimappato\n", emu_t());
        return;
    }
    if (cart_mode && (p & 0xF0) == 0xE0) return;
    if ((p & 0xF0) == 0xE0) { if ((p & 0xFD) == 0xE9) printf("[%8.3f s] 8251 controllo <- %02X\n", emu_t(), v); sf7k_io_write(&io, p, v); return; }
    if ((p & 0xC0) == 0x80) { if (p & 1) vdp_ctrl(v); else vdp_data_w(v); return; }
    if ((p & 0x20) == 0 && (p & 3) == 2) kbd_row_sel = v;
}

static uint32_t now_us(void *c) { (void)c; return (uint32_t)((double)cpu.cyc * 1e6 / CPU_HZ); }
static void romsel(void *c, bool m) { (void)c; printf("[%8.3f s] PC6 /ROMSEL -> %s  (PC=%04X)\n", (double)cpu.cyc / CPU_HZ, m ? "IPL" : "RAM", cpu.pc); }
static void fdclog(const char *m) { printf("[%8.3f s] %s\n", (double)cpu.cyc / CPU_HZ, m); }
static void tx(void *c, uint8_t b) { (void)c; printf("[8251 TX] %02X\n", b); }

static void dump_screen(void)
{
    int text = (vreg[1] & 0x10) != 0;
    uint16_t nt = (uint16_t)((vreg[2] & 0x0F) * 0x400);
    int cols = text ? 40 : 32;
    printf("--- schermo VDP (%s, R0=%02X R1=%02X R2=%02X R4=%02X) ---\n", text ? "testo 40x24" : "grafico 32x24",
           vreg[0], vreg[1], vreg[2], vreg[4]);
    for (int y = 0; y < 24; y++) {
        char line[41]; int any = 0, inv = 0;
        for (int x = 0; x < cols; x++) {
            uint8_t c = vram[(nt + y * cols + x) & 0x3FFF];
            if (c >= 0xA1 && c < 0xFF) { c &= 0x7F; inv = 1; }   /* carattere invertito (menu) */
            line[x] = (c >= 0x20 && c < 0x7F) ? (char)c : (c == 0 ? ' ' : '.');
            if (line[x] != ' ' && line[x] != '.') any = 1;
        }
        line[cols] = 0;
        if (any) printf(inv ? ">%s<\n" : "|%s|\n", line);
    }
    printf("---------------------------------------------\n");
}

static long fsize_read(const char *fn, uint8_t *buf, long max)
{
    FILE *f = fopen(fn, "rb"); if (!f) { perror(fn); exit(1); }
    long n = (long)fread(buf, 1, (size_t)max, f); fclose(f); return n;
}

static int defer_mode;
int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "uso: %s ipl.rom disco.sf7|.dsk [secondi] [-v] [-k sec] [-c sec tasto]\n", argv[0]); return 1; }
    double secs = argc > 3 ? atof(argv[3]) : 8.0;
    const char *out_path = NULL, *rom_path = NULL;
    int dump_mem = 0;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "-v")) verbose = 1;
        if (!strcmp(argv[i], "-d")) defer_mode = 1;
        if (!strcmp(argv[i], "-p") && i + 5 < argc) {     /* -p sec riga porta bit durata: tasto singolo */
            double t = atof(argv[i + 1]); int r = atoi(argv[i + 2]), po = atoi(argv[i + 3]), b = atoi(argv[i + 4]);
            double d = atof(argv[i + 5]); i += 5; add_press(t, r, po, b, d, "p");
        }
        if (!strcmp(argv[i], "-t") && i + 2 < argc) { double t = atof(argv[++i]); add_text(t, argv[++i]); }  /* | = RETURN */   /* comandi FDC avviati "dal core 0" con ritardo */
        if (!strcmp(argv[i], "-f") && i + 2 < argc) { double t = atof(argv[++i]); double e = add_text_file(t, argv[++i]); printf("file %s digitato fino a %.1f s\n", argv[i], e); }
        if (!strcmp(argv[i], "-o") && i + 1 < argc) out_path = argv[++i];
        if (!strcmp(argv[i], "-r") && i + 1 < argc) rom_path = argv[++i];              /* parte in modo cartuccia */
        if (!strcmp(argv[i], "-n") && i + 1 < argc && n_nmi < 16) nmi_at[n_nmi++] = atof(argv[++i]);  /* tasto RESET */
        if (!strcmp(argv[i], "-m")) dump_mem = 1;
        if (!strcmp(argv[i], "-M") && i + 2 < argc) { rom_path = argv[++i]; snprintf(menu_root, sizeof menu_root, "%s", argv[++i]); menu_mode = 1; strcpy(menu_dir, "/"); }
        if (!strcmp(argv[i], "-k") && i + 1 < argc) add_press(atof(argv[++i]), 1, 0, 4, 0.3, "SPACE");
        if (!strcmp(argv[i], "-c") && i + 2 < argc) {
            double t = atof(argv[++i]);
            if (add_combo(t, argv[++i])) { fprintf(stderr, "tasto %s sconosciuto (R LEFT RIGHT CR W 1 2)\n", argv[i]); return 1; }
        }
    }
    qsort(presses, (size_t)npresses, sizeof presses[0], press_cmp);
    if (fsize_read(argv[1], ipl, sizeof ipl) != 8192) { fprintf(stderr, "IPL non da 8 KB\n"); return 1; }
    struct stat st;
    if (stat(argv[2], &st) == 0 && S_ISDIR(st.st_mode)) {          /* cartella = microSD */
        snprintf(sd_dir, sizeof sd_dir, "%s", argv[2]);
        sd_scan();
        int i = boot_select(0, (const char *const *)sd_names, sd_count, read_text("last.txt"), read_text("config.ini"), sd_is_system, NULL);
        printf("microSD: %d immagini, all'accensione drive 0 = %s\n", sd_count, i >= 0 ? sd_names[i] : "(vuoto)");
        if (i >= 0) sd_mount(i); else memset(disk0, 0xE5, sizeof disk0);
    } else if (load_image(argv[2], disk0)) { fprintf(stderr, "formato disco non riconosciuto\n"); return 1; }
    uint8_t orig[SF7K_RAWSIZE]; memcpy(orig, disk0, sizeof orig);
    if (!sd_dir[0] || sd_mounted < 0) sf7k_disk_attach_raw(&d0, disk0, false);

    memset(&io, 0, sizeof io);
    io.now_us = now_us; io.romsel_changed = romsel; io.usart_tx = tx; io.fdc.log = fdclog;
    io.fdc.disk[0] = &d0;
    io.fdc.defer_cmd = defer_mode;
    sf7k_io_init(&io);
    kbd_init(&snoop);
    memset(ram, 0x00, sizeof ram);

    if (rom_path) {
        FILE *f = fopen(rom_path, "rb"); if (!f) { perror(rom_path); return 1; }
        size_t len = fread(cart_buf, 1, sizeof cart_buf, f); fclose(f);
        if ((len & 0x3FF) == 0x200) { memmove(cart_buf, cart_buf + 512, len - 512); len -= 512; }
        if (menu_mode && len > MENU_SPLASH && !getenv("NOSPLASH")) cart_buf[MENU_SPLASH] = 1;     /* come all'accensione */
        if (!sf7k_cart_setup(&cart, cart_buf, (uint32_t)len, sizeof cart_buf, ram, menu_mode ? 16 : 2, false)) { fprintf(stderr, "ROM troppo grande\n"); return 1; }
        cart_mode = 1;
        printf("cartuccia %s: %u byte, %s\n", rom_path, (unsigned)len, cart.mapper ? "paginazione Sega" : "senza paginazione");
    }
    z80_init(&cpu);
    cpu.read_byte = rd; cpu.write_byte = wr; cpu.port_in = pin; cpu.port_out = pout;
    unsigned long next_frame = FRAME_CYC, end = (unsigned long)(secs * CPU_HZ);
    uint16_t last_pc_ipl = 0; int left_ipl = 0;
    while (cpu.cyc < end) {
        z80_step(&cpu);
        /* con -d il comando parte solo ogni ~50 us di tempo Z80, come se lo eseguisse il core 0 */
        if (defer_mode && (cpu.cyc % 180) < 8) fdc_service(&io.fdc);
        if (cpu.cyc >= next_frame) {
            next_frame += FRAME_CYC;
            double t = (double)cpu.cyc / CPU_HZ;
            for (int k = 0; k < n_nmi; k++)
                if (nmi_at[k] >= 0 && t >= nmi_at[k]) { nmi_at[k] = -1; z80_gen_nmi(&cpu); printf("[%8.3f s] tasto RESET (NMI)\n", t); }
            if (menu_mode && cart_mode) {
                int arg, c = sf7k_menu_poll(ram, &arg);
                if (c) {
                    if (c == MENU_C_OPEN && arg < n_ments && ments[arg].type != MENU_T_DIR && ments[arg].type != MENU_T_UP) {
                        printf("[%8.3f s] menu: apre %s%s/%s (tipo %d)\n", t, menu_root, menu_dir, ments[arg].name, ments[arg].type);
                        menu_mode = 0;
                    } else {
                        int page = 0;
                        if (c == MENU_C_PAGE) page = arg;
                        if ((c == MENU_C_OPEN && arg < n_ments && ments[arg].type == MENU_T_UP) || c == MENU_C_UP) {
                            char *sl = strrchr(menu_dir, '/'); if (sl && sl != menu_dir) *sl = 0; else strcpy(menu_dir, "/");
                        } else if (c == MENU_C_OPEN && arg < n_ments) {
                            size_t l = strlen(menu_dir);
                            snprintf(menu_dir + l, sizeof menu_dir - l, "%s%s", l > 1 ? "/" : "", ments[arg].name);
                        }
                        menu_scan();
                        sf7k_menu_publish(ram, menu_dir, "Drive 0: (nessuno)", n_ments, page, menu_get, NULL);
                        printf("[%8.3f s] menu: comando %d, %s, %d voci\n", t, c, menu_dir, n_ments);
                        sf7k_menu_done(ram);
                    }
                }
            }
            if (cart_mode && sf7k_dblnmi_poll(&dbl, cart.nmi, (uint32_t)(t * 1000))) {
                printf("[%8.3f s] doppio RESET: si torna al modo SF-7000 (RAM C000=%02X C001=%02X C002=%02X NMI=%u)\n",
                       t, ram[0xC000], ram[0xC001], ram[0xC002], (unsigned)cart.nmi);
                cart_mode = 0; stub_mode = 1;
            }
            vstat |= 0x80;
            if ((vreg[1] & 0x20)) z80_gen_int(&cpu, 0xFF);
        }
        if (!left_ipl && !sf7k_ipl_mapped(&io) && cpu.pc >= 0x4000) { left_ipl = 1; last_pc_ipl = cpu.pc; }
    }
    printf("\nfine dopo %.2f s emulati, PC=%04X SP=%04X, comandi FDC=%u, uscita IPL a %04X\n",
           (double)cpu.cyc / CPU_HZ, cpu.pc, cpu.sp, io.fdc.cmd_count, last_pc_ipl);
    dump_screen();
    if (dump_mem) { printf("RAM C000-C01F:"); for (int k = 0; k < 32; k++) printf(" %02X", ram[0xC000 + k]); printf("   NMI visti %u\n", (unsigned)cart.nmi); }
    int changed = memcmp(orig, disk0, sizeof orig) != 0;
    printf("disco modificato: %s (tracce sporche %016llx)\n", changed ? "si'" : "no", (unsigned long long)d0.dirty_tracks);
    if (out_path) { FILE *o = fopen(out_path, "wb"); if (o) { fwrite(disk0, 1, sizeof disk0, o); fclose(o); printf("disco scritto in %s\n", out_path); } }
    return 0;
}
