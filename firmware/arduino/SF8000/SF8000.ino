/*
 * SF-8000 - cartridge firmware (WeAct RP2350B on the SF-8000 PCB v0.4 / v0.5)
 *
 * Arduino IDE: board "WeAct Studio RP2350B Core Board", CPU Speed 250 MHz,
 * Optimize -O2. Libraries: Adafruit SSD1306 (with Adafruit GFX and BusIO).
 *
 * microSD (FAT32), in the root folder:
 *   ipl.rom          SF-7000 IPL (8192 bytes, Sega)     -> needed for the SF-7000 mode (disks);
 *                    without it only cartridges (ROMs) can be started
 *   *.sf7 *.sf *.dsk disk images (40 tracks x 16 sectors x 256 bytes; .dsk read only),
 *                    also in subfolders: <-/-> scroll through "..", the folders and the images,
 *                    CR on a folder enters it, on ".." goes up
 *   config.ini       optional: default0 = name   default1 = name
 *                    baud = 9600 (serial speed)   flusso = 1 (also use CTS/RTS)
 *                    formato = 8N1 (fixed; without this line the program's choice applies)
 *                    led_motor = power (default) / sd (microSD accesses) / motor
 *                    buzzer = 1 (default, head steps) / 2 (+ a tick per sector) / 0, buzzer_ms = 5
 *   last.txt         written by the cartridge: last inserted images
 *
 * Hotkeys on the SC-3000 keyboard (hold CTRL + SHIFT; in config.ini
 *   tasti = ctrl+func  or  ctrl+graph  to change them):
 *   R reset   <-/-> previous/next image   CR insert   W protection   1/2 drive   M menu
 * The same commands can be given with buttons between GPIO 12-15 and GND
 * (PREV, ACT = insert, NEXT, RESET) on PCB v0.4.
 *
 * 8251 serial (ports E8h/E9h) on the UART, connector J3 (see board.h for the pins),
 *   TTL 3.3 V levels. Format (bits, parity, stop) from the 8251 mode word
 *   (or config.ini formato), speed from config.ini.
 *
 * On-screen menu (built-in CVBasic ROM, menu/menu.bas): at power-on, with a double RESET
 *   from a game, with CTRL+SHIFT+M or with the module's BOOT button (after power-on).
 *   Joystick 1 or the keyboard arrows/CR/HOME. config.ini: menu = 0 to start as before.
 *   Without a readable microSD the menu shows an error page and starts by itself when the card works.
 *   If the last choice was a cartridge, the first entry "Last: name" starts it again.
 *   (the module's KEY button is on the address bus: do not press it with the SC-3000 on)
 * Cartridge mode: a .rom/.bin/.sc/.sg file chosen with CR restarts as a cartridge from 0000h;
 *   pressing the SC-3000 RESET key twice (within 2.5 s) = back to the menu; joystick 1
 *   down + both buttons held for 3 s = menu too.
 *   Cartridge RAM, as on the SD-1000: ROMs up to 32 KB get 32 KB of linear RAM at 8000-FFFF
 *   (BASIC Level III A/B, The Castle, Safari Hunting...), ROMs up to 48 KB 16 KB at C000-FFFF;
 *   ROMs with the Sega mapper 2 KB at C000-FFFF, mirrored like the internal RAM.
 *   config.ini: cart_ram8000 = 0 (never) / 1 (always) / auto;  cart_ram = KB in C000-FFFF (1-16, mirrored).
 *
 * Core 1: Z80 bus (bus.cpp).  Core 0: microSD, OLED, buttons, LEDs, serial, disk saving.
 */
#include <Arduino.h>
#include <SPI.h>
#include <SDFS.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "bus.h"
#include "src/sf7k_disk.h"
#include "src/sf7k_boot.h"
#include "menu_rom.h"
#include "src/sf7k_menu.h"
#include "hardware/structs/ioqspi.h"
#include "hardware/sync.h"

#if F_CPU < 240000000
#warning "Set CPU Speed to 250 MHz: at lower clocks the bus may not answer in time"
#endif


#define MAX_IMAGES 128
#define FLUSH_IDLE_MS 1000         /* write to SD after 1 s with the motor off */

static Adafruit_SSD1306 oled(128, 32, &Wire1, -1, 400000, 100000);
static bool oled_ok, sd_ok;
/* MOTOR LED (D2): config.ini  led_motor = power (default: on while powered) / sd (microSD accesses) / motor */
enum { LED_POWER = 0, LED_SD, LED_MOTOR };
static int led_motor_mode = LED_POWER;
static uint32_t sd_ms;                                 /* last microSD access */
static inline void sd_busy(void)
{
    sd_ms = millis();
    if (led_motor_mode == LED_SD) digitalWrite(PIN_LED_MOTOR, HIGH);   /* on during the (blocking) access */
}
static char sd_state[64] = "not started yet";
#define FW_VERSION "41"
/* text after "SF-8000" in the title of the on-screen menu (up to 13 characters, ROM $7FE1) */
static void menu_title(uint8_t *rom)
{
    static const char t[] = " AO v." FW_VERSION " ";   /* right-aligned by the menu */
    memset(rom + 0x7FE1, 0, 13);
    memcpy(rom + 0x7FE1, t, sizeof t - 1 < 13 ? sizeof t - 1 : 13);
}

/* Floppy sound, like FlashFloppy: an active buzzer on PIN_BUZZER gets a short pulse for every
   head step. SEEK/RECALIBRATE are instant in the emulation, so the steps are counted
   (fdc.step_count) and played here at the drive's step rate (SPECIFY SRT), from a 250 us
   timer interrupt on core 0. config.ini: buzzer = 0 to switch it off, buzzer_ms = pulse length. */
static uint8_t buzzer_mode = 1;                       /* 0 off, 1 head steps, 2 steps + a tick per sector */
static uint8_t buzzer_ticks = 20;                      /* step pulse length in 250 us ticks (5 ms) */
static repeating_timer_t buzzer_timer __attribute__((unused));
static bool buzzer_tick(repeating_timer_t *) __attribute__((unused));

static uint8_t disk_buf[2][SF7K_RAWSIZE];
static sf7k_disk_t disk[2];
#define PATH_LEN 192
typedef struct { char *name; bool dir; } entry_t;   /* entry of the current folder */
static entry_t ents[MAX_IMAGES];
static int n_ents;
static char cur_dir[PATH_LEN] = "/";                  /* folder shown with <-/-> */
static char mounted_path[2][PATH_LEN];                /* "" = empty drive */
static bool user_wp[2], is_dsk[2];                    /* chosen protection / .dsk (read only) */
static int sel_drive, sel_idx = -1;                   /* entry selected with <-/-> (-1 = none) */
static char msg[22];                                  /* OLED status line */
static uint32_t msg_until;
/* cartridge mode */
static char cart_path[PATH_LEN];                      /* "" = SF-7000 mode */
static char cart_boot[PATH_LEN];                      /* cartridge to start at power-on */
static sf7k_dblnmi_t dbl;
static uint32_t cart_ram_kb = 0;                     /* 0 = automatic: 16 (linear) without mapper, 2 with mapper */
static int cart_ram8000 = -1;                         /* -1 = automatic (ROMs up to 32 KB) */
static char cart_ram32k[256];                         /* config.ini: ROMs with 32 KB of linear RAM */
/* on-screen menu */
static bool menu_active;                              /* the running cartridge is the menu */
static bool ipl_ok;                                   /* ipl.rom read from the microSD */
static bool menu_error;                               /* the menu shows the microSD error page */
static bool menu_at_boot = true;                      /* config.ini: menu = 0 to boot as before */
static bool menu_has_sf;                              /* entry "SF-7000: disk" (a disk is in drive 0) */
static char last_rom[PATH_LEN];                       /* last cartridge used, "" if the last choice was a disk */
static bool menu_has_rom;                             /* first entry "Last: rom" */
static int  menu_page;

static uint32_t __not_in_flash_func(now_us_cb)(void *) { return time_us_32(); }

/* ------------------------------------------------------------------ OLED */
static uint8_t oled_com_of(int n) { static const uint8_t c[4] = {0x02, 0x12, 0x22, 0x32}; return c[(n - 1) & 3]; }
/* mode 1-4: 32-row multiplex; 5-8: 64-row multiplex; COM pins 0x02/0x12/0x22/0x32 */
static void oled_mode(int n)
{
    if (n < 1 || n > 8) n = 1;
    oled.ssd1306_command(SSD1306_SETMULTIPLEX); oled.ssd1306_command(n <= 4 ? 0x1F : 0x3F);
    oled.ssd1306_command(SSD1306_SETCOMPINS);   oled.ssd1306_command(oled_com_of(n));
}
static const char *base_name(const char *path) { const char *p = strrchr(path, '/'); return p ? p + 1 : path; }
static String join_path(const char *dir, const char *name)
{
    String r(dir);
    if (!r.endsWith("/")) r += "/";
    return r + name;
}
static void show(void)
{
    if (!oled_ok) return;
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(0, 0);
    if (menu_active && sel_idx < 0) {
        oled.print("SF-8000  MENU");
        oled.setCursor(0, 8);  oled.print("choose on the TV");
        oled.setCursor(0, 16); oled.print(cur_dir);
        oled.setCursor(0, 24);
        if (millis() < msg_until) oled.print(msg);
        oled.display();
        return;
    }
    if (cart_path[0] && sel_idx < 0) {
        oled.print("SF-8000  CARTRIDGE");
        oled.setCursor(0, 8);  oled.print(base_name(cart_path));
        oled.setCursor(0, 16); oled.print("2x RESET: menu");
        oled.setCursor(0, 24);
        if (millis() < msg_until) oled.print(msg);
        oled.display();
        return;
    }
    bool mot = sf7k_motor_on(&g_io);
    oled.printf("SF-8000  D%d%s%s", sel_drive, disk[sel_drive].write_protect ? " WP" : "", mot ? " MOT" : "");
    char line[22];
    const char *mp = mounted_path[sel_drive];
    if (sel_idx >= 0 && sel_idx < n_ents) {
        const entry_t &e = ents[sel_idx];
        if (e.dir) snprintf(line, sizeof line, "%s%s", e.name, strcmp(e.name, "..") ? "/" : " (up)");
        else snprintf(line, sizeof line, "%s", e.name);
    } else snprintf(line, sizeof line, "%s", mp[0] ? base_name(mp) : "(empty)");
    oled.setCursor(0, 8);  oled.print(line);
    oled.setCursor(0, 16);
    if (sel_idx >= 0 && sel_idx < n_ents) {
        const entry_t &e = ents[sel_idx];
        if (e.dir) oled.print("CR: open folder");
        else if (is_rom(e.name)) oled.print(join_path(cur_dir, e.name) == cart_path ? "running" : "CR: run ROM");
        else if (join_path(cur_dir, e.name) != mp) oled.print("CR: insert");
        else oled.print("inserted");
    } else oled.print(mp[0] ? "inserted" : "");
    oled.setCursor(0, 24);
    if (millis() < msg_until) oled.print(msg);
    else if (sel_idx >= 0) {                          /* while browsing: the current folder */
        size_t l = strlen(cur_dir);
        oled.print(l > 21 ? cur_dir + l - 21 : cur_dir);
    } else {
        int o = 1 - sel_drive;
        snprintf(line, sizeof line, "D%d %s", o, mounted_path[o][0] ? base_name(mounted_path[o]) : "(empty)");
        oled.print(line);
    }
    oled.display();
}
static void status(const char *s, uint32_t ms = 3000)
{
    snprintf(msg, sizeof msg, "%.21s", s);   /* the OLED shows 21 characters */
    msg_until = millis() + ms;
    Serial.println(s);
    show();
}

/* ------------------------------------------------------------- microSD */
static bool is_image(const String &n)
{
    String l = n; l.toLowerCase();
    return l.endsWith(".sf7") || l.endsWith(".sf") || l.endsWith(".dsk") ||
           l.endsWith(".rom") || l.endsWith(".bin") || l.endsWith(".sc") || l.endsWith(".sg");
}
static bool is_rom(const char *n)
{
    String l(n); l.toLowerCase();
    return l.endsWith(".rom") || l.endsWith(".bin") || l.endsWith(".sc") || l.endsWith(".sg");
}
/* reads folder dir: ".." (if not the root), subfolders, then images */
static void scan_dir(const char *dir)
{
    for (int i = 0; i < n_ents; i++) free(ents[i].name);
    n_ents = 0;
    if (strcmp(dir, "/")) { ents[n_ents].name = strdup(".."); ents[n_ents++].dir = true; }
    int first = n_ents;
    sd_busy(); Dir d = SDFS.openDir(dir);
    while (d.next() && n_ents < MAX_IMAGES) {
        String n = d.fileName();
        if (n.startsWith(".") || n == "System Volume Information") continue;
        bool isdir = d.isDirectory();
        if (!isdir && !is_image(n)) continue;
        ents[n_ents].name = strdup(n.c_str());
        ents[n_ents++].dir = isdir;
    }
    qsort(ents + first, n_ents - first, sizeof ents[0], [](const void *a, const void *b) {
        const entry_t *x = (const entry_t *)a, *y = (const entry_t *)b;
        if (x->dir != y->dir) return x->dir ? -1 : 1;  /* folders first */
        return strcasecmp(x->name, y->name);
    });
}
static void go_up(void)
{
    char *p = strrchr(cur_dir, '/');
    if (p == cur_dir) cur_dir[1] = 0; else if (p) *p = 0;
}

/* .dsk (CPC Standard/Extended) read track by track, without loading it all into RAM */
static bool load_dsk(File &f, uint8_t *out)
{
    uint8_t h[256];
    f.seek(0);
    if (f.read(h, 256) != 256) return false;
    bool ext = !memcmp(h, "EXTENDED CPC DSK", 16);
    if (!ext && memcmp(h, "MV - CPC", 8)) return false;
    memset(out, 0xE5, SF7K_RAWSIZE);
    unsigned ntr = h[0x30], nsd = h[0x31] ? h[0x31] : 1;
    uint32_t off = 256;
    for (unsigned t = 0; t < ntr * nsd; t++) {
        uint32_t tsize = ext ? h[0x34 + t] * 256u : (uint32_t)(h[0x32] | (h[0x33] << 8));
        if (!tsize) continue;
        uint8_t ti[256];
        f.seek(off);
        if (f.read(ti, 256) != 256 || memcmp(ti, "Track-Info", 10)) return false;
        uint32_t data = off + 256;
        for (unsigned s = 0; s < ti[0x15]; s++) {
            const uint8_t *si = ti + 0x18 + s * 8;
            uint32_t slen = ext ? (uint32_t)(si[6] | (si[7] << 8)) : (128u << ti[0x14]);
            uint8_t tr = ti[0x10], sd = ti[0x11], r = si[2], n = si[3];
            if (tr < SF7K_TRACKS && sd == 0 && r >= 1 && r <= SF7K_SPT && n == 1) {
                f.seek(data);
                f.read(out + ((tr * SF7K_SPT) + r - 1) * SF7K_SECSIZE, slen < SF7K_SECSIZE ? slen : SF7K_SECSIZE);
            }
            data += slen;
        }
        off += tsize;
    }
    return true;
}

static void flush_drive(int d);

/* mounts image "path" (full path) in the drive; "" = eject */
static bool mount_path(int drv, const char *path)
{
    flush_drive(drv);
    g_io.fdc.disk[drv] = NULL;                    /* while loading: no disk */
    if (!path || !path[0]) { mounted_path[drv][0] = 0; return true; }
    sd_busy(); File f = SDFS.open(path, "r");
    if (!f) { status("cannot open file"); return false; }
    bool ok, dsk = false;
    if (f.size() == SF7K_RAWSIZE) ok = f.read(disk_buf[drv], SF7K_RAWSIZE) == SF7K_RAWSIZE;
    else { ok = load_dsk(f, disk_buf[drv]); dsk = true; }
    f.close();
    if (!ok) { mounted_path[drv][0] = 0; status("invalid image"); return false; }
    is_dsk[drv] = dsk;
    sf7k_disk_attach_raw(&disk[drv], disk_buf[drv], user_wp[drv] || dsk);
    snprintf(mounted_path[drv], PATH_LEN, "%s", path);
    g_io.fdc.disk[drv] = &disk[drv];
    Serial.printf("drive %d: %s%s\n", drv, path, dsk ? " (dsk, read only)" : "");
    return true;
}

static void save_last(void)
{
    sd_busy(); File f = SDFS.open("/last.txt", "w");
    if (!f) return;
    for (int d = 0; d < 2; d++) { f.print(mounted_path[d][0] ? mounted_path[d] : "-"); f.print("\r\n"); }
    if (cart_path[0]) { f.print("cart="); f.print(cart_path); f.print("\r\n"); }
    f.close();
}

/* writes the modified tracks back to SD (raw images only) */
static void flush_drive(int d)
{
    if (!mounted_path[d][0] || !disk[d].dirty_tracks) return;
    uint64_t dirty = disk[d].dirty_tracks;
    disk[d].dirty_tracks = 0;
    sd_busy(); File f = SDFS.open(mounted_path[d], "r+");
    if (!f || f.size() != SF7K_RAWSIZE) { if (f) f.close(); return; }
    for (int t = 0; t < SF7K_TRACKS; t++)
        if (dirty & (1ull << t)) {
            f.seek((uint32_t)t * SF7K_SPT * SF7K_SECSIZE);
            f.write(disk_buf[d] + (uint32_t)t * SF7K_SPT * SF7K_SECSIZE, SF7K_SPT * SF7K_SECSIZE);
        }
    f.close();
    Serial.printf("drive %d: tracks saved to SD\n", d);
}

static char *read_small(const char *path, char *buf, size_t size)
{
    sd_busy(); File f = SDFS.open(path, "r");
    if (!f) return NULL;
    size_t n = f.read((uint8_t *)buf, size - 1);
    f.close();
    buf[n] = 0;
    return buf;
}
static bool is_system_path(const char *path)
{
    sd_busy(); File f = SDFS.open(path, "r");
    if (!f) return false;
    uint8_t b[4] = {0};
    if (f.size() == SF7K_RAWSIZE) f.read(b, 4);
    else { f.seek(0x200); f.read(b, 4); }      /* .dsk: first sector of track 0 */
    f.close();
    return !memcmp(b, "SYS:", 4);
}
/* for boot_select on the root: the image entries of ents[] */
static int img_idx[MAX_IMAGES];
static bool is_system_cb(int i, void *)
{
    return is_system_path(join_path("/", ents[img_idx[i]].name).c_str());
}
/* line n of a text (without trailing spaces and \r), or an empty string */
static void text_line(const char *txt, int n, char *out, size_t size)
{
    out[0] = 0;
    if (!txt) return;
    while (n > 0 && *txt) if (*txt++ == '\n') n--;
    while (*txt == ' ' || *txt == '\t') txt++;
    size_t l = 0;
    while (txt[l] && txt[l] != '\n' && txt[l] != '\r' && l < size - 1) l++;
    while (l && (txt[l - 1] == ' ' || txt[l - 1] == '\t')) l--;
    memcpy(out, txt, l); out[l] = 0;
}
/* value of "key = value" in config.ini */
static void ini_value(const char *ini, const char *key, char *out, size_t size)
{
    out[0] = 0;
    for (int n = 0; ini && n < 500; n++) {
        char line[PATH_LEN + 32];
        text_line(ini, n, line, sizeof line);
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#' || line[0] == ';') continue;
        char *k = line; *eq = 0;
        size_t kl = strlen(k); while (kl && (k[kl - 1] == ' ' || k[kl - 1] == '\t')) k[--kl] = 0;
        if (strcasecmp(k, key)) continue;
        char *v = eq + 1; while (*v == ' ' || *v == '\t') v++;
        snprintf(out, size, "%s", v);
        return;
    }
}
/* name or path -> existing absolute path, otherwise "" */
static void resolve(const char *cand, char *out)
{
    out[0] = 0;
    if (!cand[0] || !strcmp(cand, "-")) return;
    String p = cand[0] == '/' ? String(cand) : join_path("/", cand);
    if (sd_busy(), SDFS.exists(p.c_str())) snprintf(out, PATH_LEN, "%s", p.c_str());
}

/* config.ini:  oled_com = 0x02 / 0x12 / 0x22 / 0x32   oled_flip = 1 (rotate by 180 degrees) */
static void apply_oled_config(const char *ini)
{
    /* every option is read with ini_value(), so commented-out lines are ignored */
    if (!oled_ok || !ini) return;
    char v[16];
    ini_value(ini, "oled", v, sizeof v);
    if (v[0]) { int n = atoi(v); oled_mode(n); Serial.printf("OLED: mode %d from config.ini\n", n); }
    ini_value(ini, "oled_com", v, sizeof v);
    if (v[0]) {
        unsigned c = (unsigned)strtoul(v, NULL, 0);
        oled.ssd1306_command(SSD1306_SETCOMPINS); oled.ssd1306_command((uint8_t)c);
        Serial.printf("OLED: COM 0x%02X from config.ini\n", c);
    }
    ini_value(ini, "oled_flip", v, sizeof v);
    if (atoi(v) == 1) oled.setRotation(2);
}

/* config.ini:  tasti = ctrl+shift (default) / ctrl+func / ctrl+graph */
static void apply_keys_config(const char *ini)
{
    char v[32];
    ini_value(ini, "tasti", v, sizeof v);
    if (!v[0]) return;
    for (char *c = v; *c; c++) *c = (char)tolower((unsigned char)*c);
    kbd_mods_t m = strstr(v, "func") ? KBD_MOD_CTRL_FUNC : strstr(v, "graph") ? KBD_MOD_CTRL_GRAPH : KBD_MOD_CTRL_SHIFT;
    kbd_set_mods(&g_kbd, m);
    Serial.printf("hotkeys: CTRL+%s\n", m == KBD_MOD_CTRL_FUNC ? "FUNC" : m == KBD_MOD_CTRL_GRAPH ? "GRAPH" : "SHIFT");
}

/* ------------------------------------------------------------- 8251 serial <-> UART */
static uint32_t ser_baud = 9600;
static bool     ser_flow = false;
static uint8_t  ser_mode_seq;
static uint32_t ser_tx_bytes, ser_rx_bytes, ser_rx_lost;
static char     ser_desc[24] = "8N1";
static char     ser_force[8];          /* config.ini "formato = 8N1": ignores the mode word */
static uint32_t ser_overflow;

/* format from the 8251 asynchronous mode word: D3D2 bits (5-8), D4 parity, D5 even, D7D6 stop */
static uint16_t ser_format(uint8_t m)
{
    if (ser_force[0]) {                                    /* fixed format from config.ini, e.g. 8N1 7E1 8E2 */
        int bits = ser_force[0] - '0'; char p = (char)toupper((unsigned char)ser_force[1]); int stop = ser_force[2] == '2' ? 2 : 1;
        if (bits < 5 || bits > 8) bits = 8;
        if (p != 'E' && p != 'O') p = 'N';
        snprintf(ser_desc, sizeof ser_desc, "%d%c%d fixed", bits, p, stop);
        return (bits == 5 ? SERIAL_DATA_5 : bits == 6 ? SERIAL_DATA_6 : bits == 7 ? SERIAL_DATA_7 : SERIAL_DATA_8)
             | (p == 'N' ? SERIAL_PARITY_NONE : p == 'E' ? SERIAL_PARITY_EVEN : SERIAL_PARITY_ODD)
             | (stop == 1 ? SERIAL_STOP_BIT_1 : SERIAL_STOP_BIT_2);
    }
    if ((m & 0x03) == 0 || (m & 0xC0) == 0) { strcpy(ser_desc, "8N1"); return SERIAL_8N1; }  /* synchronous mode or never set */
    int bits = 5 + ((m >> 2) & 3);
    bool par = m & 0x10, even = m & 0x20;
    int stop = ((m >> 6) & 3) == 1 ? 1 : 2;                 /* 1,5 stop -> 2 */
    uint16_t f = (bits == 5 ? SERIAL_DATA_5 : bits == 6 ? SERIAL_DATA_6 : bits == 7 ? SERIAL_DATA_7 : SERIAL_DATA_8)
               | (!par ? SERIAL_PARITY_NONE : even ? SERIAL_PARITY_EVEN : SERIAL_PARITY_ODD)
               | (stop == 1 ? SERIAL_STOP_BIT_1 : SERIAL_STOP_BIT_2);
    snprintf(ser_desc, sizeof ser_desc, "%d%c%d", bits, !par ? 'N' : even ? 'E' : 'O', stop);
    return f;
}

static void ser_begin(void)
{
    uint16_t f = ser_format(g_io.usart_mode);
    SER.end();
    SER.setTX(PIN_UART_TX); SER.setRX(PIN_UART_RX);
    if (ser_flow) { SER.setCTS(PIN_UART_CTS); SER.setRTS(PIN_UART_RTS); }
    SER.setFIFOSize(256);
    SER.begin(ser_baud, f);
    Serial.printf("serial: %u baud %s%s, mode word 8251 %02X (" SER_PINS ")\n", (unsigned)ser_baud, ser_desc,
                  ser_flow ? ", CTS/RTS" : "", (unsigned)g_io.usart_mode);
}

/* config.ini:  baud = 9600   flusso = 1 */
static void apply_serial_config(const char *ini)
{
    char v[16];
    ini_value(ini, "baud", v, sizeof v);
    long b = atol(v);
    if (b >= 50 && b <= 921600) ser_baud = (uint32_t)b;
    ini_value(ini, "flusso", v, sizeof v);
    ser_flow = v[0] == '1' || v[0] == 's' || v[0] == 'S';
    ini_value(ini, "formato", v, sizeof v);
    snprintf(ser_force, sizeof ser_force, "%.3s", v);
    ser_begin();
}

/* to be called often in the core 0 loop */
static void serial_service(void)
{
    if (g_io.usart_mode_seq != ser_mode_seq) {          /* new mode word: different format? */
        ser_mode_seq = g_io.usart_mode_seq;
        static char prev[sizeof ser_desc] = "8N1";
        ser_format(g_io.usart_mode);
        if (strcmp(prev, ser_desc)) { strcpy(prev, ser_desc); ser_begin(); }
    }
    int c;
    while (SER.availableForWrite() > 0 && (c = sf7k_usart_tx_get(&g_io)) >= 0) { SER.write((uint8_t)c); ser_tx_bytes++; }
    if (SER.overflow()) ser_overflow++;
    while (SER.available() > 0) {
        if (!sf7k_usart_rx_enabled(&g_io)) { SER.read(); ser_rx_lost++; continue; }  /* RxE off: like the 8251 */
        if (!sf7k_usart_rx(&g_io, (uint8_t)SER.peek())) break;   /* queue full: stays in the FIFO */
        SER.read(); ser_rx_bytes++;
    }
}

static void hold_bus(void);
static bool start_sd(void)
{
    SD_SPI.setRX(PIN_SD_MISO); SD_SPI.setSCK(PIN_SD_SCK); SD_SPI.setTX(PIN_SD_MOSI);
    SDFS.setConfig(SDFSConfig(PIN_SD_CS, SD_SCK_MHZ(10), SD_SPI));
    if (!SDFS.begin()) { strcpy(sd_state, "microSD not readable (FAT32? inserted?)"); return false; }
    /* the error screen (menu ROM) runs from disk_buf[0], which the disk mounting below
       overwrites: the Z80 must stop first, or it crashes (DI + HALT) and never takes the reset */
    if (menu_error) hold_bus();
    /* the SF-7000 IPL is Sega software and is not built in: it is read from ipl.rom */
    const char *ipl_src = "missing";
    ipl_ok = false;
    sd_busy(); File f = SDFS.open("/ipl.rom", "r");
    if (f) {
        if (f.size() == sizeof g_ipl && f.read(g_ipl, sizeof g_ipl) == sizeof g_ipl) { ipl_ok = true; ipl_src = "ipl.rom"; }
        else ipl_src = "ipl.rom: wrong size";
        f.close();
    }
    if (!ipl_ok) memset(g_ipl, 0, sizeof g_ipl);
    static char last[3 * PATH_LEN + 16], ini[8192];
    char *pl = read_small("/last.txt", last, sizeof last), *pi = read_small("/config.ini", ini, sizeof ini);
    apply_oled_config(pi);
    apply_keys_config(pi);
    apply_serial_config(pi);
    char v[16];
    ini_value(pi, "cart_ram", v, sizeof v);                     /* KB of RAM in C000-FFFF (default 2) */
    if (atoi(v) > 0) cart_ram_kb = (uint32_t)atoi(v);
    ini_value(pi, "cart_ram8000", v, sizeof v);                 /* 1 = RAM also in 8000-BFFF */
    cart_ram8000 = v[0] == '1' ? 1 : v[0] == '0' ? 0 : -1;
    ini_value(pi, "cart_ram32k", cart_ram32k, sizeof cart_ram32k);
    ini_value(pi, "buzzer", v, sizeof v);                       /* floppy sound: 0 / 1 steps (default) / 2 + sectors */
    buzzer_mode = v[0] == '0' ? 0 : v[0] == '2' ? 2 : 1;
    ini_value(pi, "buzzer_ms", v, sizeof v);                    /* step pulse length, 1..10 ms (default 5) */
    if (atoi(v) > 0) buzzer_ticks = (uint8_t)(4 * (atoi(v) > 10 ? 10 : atoi(v)));
    ini_value(pi, "led_motor", v, sizeof v);                    /* MOTOR LED: power / sd / motor */
    led_motor_mode = !strcasecmp(v, "sd") ? LED_SD : !strcasecmp(v, "motor") ? LED_MOTOR : LED_POWER;
    ini_value(pi, "menu", v, sizeof v);                         /* menu = 0: the last choice at power-on */
    menu_at_boot = v[0] != '0';
    {
        char c[PATH_LEN + 8];
        text_line(pl, 2, c, sizeof c);
        if (!strncmp(c, "cart=", 5)) resolve(c + 5, cart_boot);
    }
    /* for each drive: last image (last.txt, full path), then default0/1 from
       config.ini (name or path); finally, for drive 0, the automatic choice in the root */
    for (int d = 0; d < 2; d++) {
        char cand[PATH_LEN], path[PATH_LEN], key[12];
        text_line(pl, d, cand, sizeof cand); resolve(cand, path);
        if (d == 0 && !strcmp(cand, "-")) continue;          /* "-": boot without disks (BOOT button) */
        if (!path[0]) { snprintf(key, sizeof key, "default%d", d); ini_value(pi, key, cand, sizeof cand); resolve(cand, path); }
        if (!path[0] && d == 0) {
            scan_dir("/");
            const char *nm[MAX_IMAGES]; int n = 0;
            for (int i = 0; i < n_ents; i++) if (!ents[i].dir && !is_rom(ents[i].name)) { img_idx[n] = i; nm[n++] = ents[i].name; }
            int i = boot_select(0, nm, n, NULL, NULL, is_system_cb, NULL);
            if (i >= 0) snprintf(path, sizeof path, "%s", join_path("/", nm[i]).c_str());
        }
        if (path[0]) mount_path(d, path);
    }
    /* browsing starts from the folder of the last cartridge, or of the drive 0 image */
    snprintf(last_rom, sizeof last_rom, "%s", cart_boot);
    if (last_rom[0] || mounted_path[0][0]) {
        snprintf(cur_dir, sizeof cur_dir, "%s", last_rom[0] ? last_rom : mounted_path[0]);
        go_up();
    }
    scan_dir(cur_dir);
    snprintf(sd_state, sizeof sd_state, "ok, IPL %.20s, D0 = %.24s", ipl_src, mounted_path[0][0] ? mounted_path[0] : "(empty)");
    return true;
}

/* ------------------------------------------------------------- cartridge mode */
/* the Z80 reads FFh (looping RST 38h) while core 0 changes ROM or disks */
static void hold_bus(void)
{
    g_cmd = CMD_HOLD;
    uint32_t t = millis();
    while (g_cmd != CMD_NONE && millis() - t < 100) ;
    delayMicroseconds(20);
}
static void remount_disks(void)
{
    for (int d = 0; d < 2; d++) {
        char p[PATH_LEN];
        memcpy(p, mounted_path[d], PATH_LEN);
        disk[d].dirty_tracks = 0; mounted_path[d][0] = 0;
        if (p[0]) mount_path(d, p);
    }
}
/* ROM that wants 32 KB of linear RAM at 8000-FFFF (BASIC Level III B): from the name or config.ini */
static bool wants_32k(const char *path)
{
    String n(base_name(path)); n.toLowerCase();
    String l(cart_ram32k); l.toLowerCase();
    /* config.ini: comma-separated names, with or without extension; a part of the name is enough */
    for (int a = 0; a < (int)l.length(); ) {
        int b = l.indexOf(',', a); if (b < 0) b = l.length();
        String item = l.substring(a, b); item.trim();
        if (item.length() && n.indexOf(item) >= 0) return true;
        a = b + 1;
    }
    if (n.indexOf("basic") < 0) return false;
    return n.indexOf("iiib") >= 0 || n.indexOf("iii b") >= 0 || n.indexOf("iii-b") >= 0 ||
           n.indexOf("level 3 b") >= 0 || n.indexOf("level3b") >= 0 || n.indexOf("level 3b") >= 0;
}
/* loads the ROM into the disk buffer (320 KB) and restarts from 0000h as a cartridge */
static bool start_cart(const char *path)
{
    sd_busy(); File f = SDFS.open(path, "r");
    if (!f) { status("cannot open file"); return false; }
    uint32_t len = f.size(), off = 0;
    if ((len & 0x3FF) == 0x200) { off = 512; len -= 512; }       /* 512-byte header */
    if (!len || len > sizeof disk_buf) { f.close(); status("ROM too large"); return false; }
    flush_drive(0); flush_drive(1);
    hold_bus();
    g_io.fdc.disk[0] = g_io.fdc.disk[1] = NULL;
    uint8_t *buf = &disk_buf[0][0];
    f.seek(off);
    bool ok = (uint32_t)f.read(buf, len) == len;
    f.close();
    bool r8 = cart_ram8000 < 0 ? len <= 0x8000 : cart_ram8000 == 1;
    /* like the SD-1000: without mapper all the space above the ROM is linear RAM
       (ROM up to 32 KB: 32 KB at 8000-FFFF, as BASIC Level III B wants) */
    uint32_t kb = cart_ram_kb ? cart_ram_kb : len > 0xC000 ? 2 : 16;
    if (wants_32k(path)) { r8 = true; kb = 16; }
    if (!ok || !sf7k_cart_setup(&g_cart, buf, len, sizeof disk_buf, g_ram, kb, r8)) {
        remount_disks(); cart_path[0] = 0; menu_active = false; g_cart_next = 0; g_cmd = CMD_RESET;
        status("invalid ROM"); return false;
    }
    menu_active = false;
    memset(&dbl, 0, sizeof dbl);
    snprintf(cart_path, sizeof cart_path, "%s", path);
    snprintf(last_rom, sizeof last_rom, "%s", path);
    g_cart_next = 1; g_cmd = CMD_RESET;
    save_last();
    Serial.printf("cartridge %s: %u KB%s, RAM%s C000-FFFF %u KB\n", path, (unsigned)(len / 1024),
                  g_cart.mapper ? ", Sega mapper" : "", g_cart.ram8000 ? " 8000-BFFF 16 KB," : "",
                  (unsigned)(g_cart.ram_mask + 1) / 1024);
    status("cartridge started");
    return true;
}
/* double RESET (or disk inserted): back to the SF-7000 with the previous disks */
static void start_menu(bool splash);
static void menu_publish(void);
static void leave_cart(void)
{
    if (!ipl_ok) {                                   /* no ipl.rom: the SF-7000 cannot start */
        Serial.println("no ipl.rom on the microSD: SF-7000 mode not available");
        status("no ipl.rom on microSD", 3000);
        if (menu_active) { menu_publish(); sf7k_menu_done(g_ram); } else start_menu(false);
        return;
    }
    hold_bus();
    cart_path[0] = 0; menu_active = false; g_cart_next = 0;
    last_rom[0] = 0;                                 /* the last choice is now a disk */
    remount_disks();
    g_cmd = CMD_RESET;
    save_last();
    status("SF-7000 mode");
}

/* BOOT button of the WeAct module (on the flash CS). The Arduino library read stops
   the other core with an interrupt, but core 1 runs with interrupts off: here it is
   left running (everything runs from RAM). Do not read it while core 1 is about to reset. */
static bool __no_inline_not_in_flash_func(bootsel_raw)(void)
{
    uint32_t irq = save_and_disable_interrupts();
    hw_write_masked(&ioqspi_hw->io[1].ctrl, GPIO_OVERRIDE_LOW << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
    for (volatile int i = 0; i < 1000; i++) ;
    bool b = !(sio_hw->gpio_hi_in & SIO_GPIO_HI_IN_QSPI_CSN_BITS);
    hw_write_masked(&ioqspi_hw->io[1].ctrl, GPIO_OVERRIDE_NORMAL << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
    restore_interrupts(irq);
    return b;
}
/* ------------------------------------------------------------- on-screen menu */
static char menu_sf_name[48];
static void menu_get(void *ctx, int i, const char **name, uint8_t *type)
{
    (void)ctx;
    if (menu_has_rom) {
        if (i == 0) {
            snprintf(menu_sf_name, sizeof menu_sf_name, "Last: %.40s", base_name(last_rom));
            *name = menu_sf_name; *type = MENU_T_ROM; return;
        }
        i--;
    }
    if (menu_has_sf) {
        if (i == 0) {
            snprintf(menu_sf_name, sizeof menu_sf_name, "SF-7000: %.38s", base_name(mounted_path[0]));
            *name = menu_sf_name; *type = MENU_T_SF7000; return;
        }
        i--;
    }
    const entry_t &e = ents[i];
    *name = e.name;
    *type = !strcmp(e.name, "..") ? MENU_T_UP : e.dir ? MENU_T_DIR : is_rom(e.name) ? MENU_T_ROM : MENU_T_DISK;
}
static void menu_publish(void)
{
    char st[40];
    if (!ipl_ok) snprintf(st, sizeof st, "No ipl.rom: cartridges only");
    else if (mounted_path[0][0]) snprintf(st, sizeof st, "Drive 0: %.30s", base_name(mounted_path[0]));
    else snprintf(st, sizeof st, "No disk in drive 0");
    sf7k_menu_publish(g_ram, cur_dir, st, n_ents + (menu_has_rom ? 1 : 0) + (menu_has_sf ? 1 : 0), menu_page, menu_get, NULL);
}
/* the menu (built-in CVBasic ROM) starts as a cartridge; the disks stay in last.txt */
static void start_menu(bool splash)
{
    if (!cart_path[0] && !menu_active) { flush_drive(0); flush_drive(1); }
    hold_bus();
    g_io.fdc.disk[0] = g_io.fdc.disk[1] = NULL;
    uint8_t *buf = &disk_buf[0][0];
    memcpy(buf, menu_rom, sizeof menu_rom);
    buf[MENU_SPLASH] = splash;                       /* splash screen only at power-on */
    menu_title(buf);
    sf7k_cart_setup(&g_cart, buf, sizeof menu_rom, sizeof disk_buf, g_ram, 16, false);
    memset(&dbl, 0, sizeof dbl);
    cart_path[0] = 0;
    menu_active = true;
    menu_has_sf = ipl_ok && mounted_path[0][0] != 0;
    menu_has_rom = last_rom[0] != 0;
    menu_page = 0;
    sel_idx = -1;
    scan_dir(cur_dir);
    g_cart_next = 1; g_cmd = CMD_RESET;
    Serial.println("on-screen menu");
    status("menu");
}
/* Error screen: when the microSD cannot be read at power-on, the menu ROM starts anyway (it
   needs no SD) and shows a message instead of the listing, like the "set SYSTEM-DISK" of the IPL.
   No entries, so nothing can be opened; every command from the menu gets the same page again.
   Meanwhile setup() keeps retrying the SD and starts the normal menu as soon as it works. */
static void error_publish(void)
{
    static const char *const msg[MENU_ROWS] = {
        "",
        "  microSD card not found",
        "  or not readable.",
        "",
        "  Insert a microSD formatted",
        "  FAT32 with the disk images",
        "  (.sf7 .sf .dsk) and the ROMs",
        "  (.sc .sg .rom .bin).",
        "",
        "  The cartridge keeps trying:",
        "  the menu starts by itself",
        "  as soon as the card is read.",
        "", "", "", "", "", ""
    };
    sf7k_menu_publish(g_ram, "Ultimate Control Station", "Error: no microSD", 0, 0, menu_get, NULL);
    for (int r = 0; r < MENU_ROWS; r++) {
        uint8_t *row = g_ram + MENU_LIST + r * 32;
        for (int i = 0; msg[r][i] && i < 30; i++) row[1 + i] = (uint8_t)msg[r][i];
    }
}
static void start_error_screen(void)
{
    hold_bus();
    g_io.fdc.disk[0] = g_io.fdc.disk[1] = NULL;
    uint8_t *buf = &disk_buf[0][0];
    memcpy(buf, menu_rom, sizeof menu_rom);
    buf[MENU_SPLASH] = 1;                            /* power-on: the splash screen first */
    menu_title(buf);
    sf7k_cart_setup(&g_cart, buf, sizeof menu_rom, sizeof disk_buf, g_ram, 16, false);
    memset(&dbl, 0, sizeof dbl);
    cart_path[0] = 0;
    menu_active = menu_error = true;
    menu_has_sf = menu_has_rom = false;
    g_cart_next = 1; g_cmd = CMD_RESET;
    Serial.println("on-screen menu: microSD error screen");
}
/* command received from the menu */
static void menu_command(int c, int arg)
{
    if (menu_error) { error_publish(); sf7k_menu_done(g_ram); return; }
    if (c == MENU_C_PAGE) { menu_page = arg; menu_publish(); sf7k_menu_done(g_ram); return; }
    if (c == MENU_C_UP) { go_up(); scan_dir(cur_dir); menu_page = 0; menu_publish(); sf7k_menu_done(g_ram); return; }
    if (c != MENU_C_OPEN) { sf7k_menu_done(g_ram); return; }
    int i = arg;
    if (menu_has_rom) {
        if (i == 0) {                                        /* the last cartridge again */
            String r = last_rom;
            Serial.printf("menu: cartridge %s\n", r.c_str());
            if (!start_cart(r.c_str())) { last_rom[0] = 0; start_menu(false); }
            return;
        }
        i--;
    }
    if (menu_has_sf) {
        if (i == 0) { leave_cart(); return; }               /* back to the SF-7000 with the previous disk */
        i--;
    }
    if (i < 0 || i >= n_ents) { sf7k_menu_done(g_ram); return; }
    const entry_t &e = ents[i];
    String p = join_path(cur_dir, e.name);
    if (!strcmp(e.name, "..") || e.dir) {
        if (!strcmp(e.name, "..")) go_up(); else snprintf(cur_dir, sizeof cur_dir, "%s", p.c_str());
        scan_dir(cur_dir); menu_page = 0; menu_publish(); sf7k_menu_done(g_ram);
    } else if (is_rom(e.name)) {
        Serial.printf("menu: cartridge %s\n", p.c_str());
        if (!start_cart(p.c_str())) start_menu(false);
    } else {
        Serial.printf("menu: disk %s\n", p.c_str());
        snprintf(mounted_path[0], PATH_LEN, "%s", p.c_str());
        user_wp[0] = false;
        leave_cart();                                        /* mounts the disk and restarts from the IPL */
    }
}

/* ------------------------------------------------------------- commands */
static void do_action(kbd_action_t a)
{
    switch (a) {
    case KBD_RESET:  g_cmd = CMD_RESET; status("reset"); break;
    case KBD_MENU:   start_menu(false); break;
    case KBD_JOYMENU:
        if (menu_active) break;                  /* already in the menu */
        Serial.println("joystick: menu"); start_menu(false); break;
    case KBD_DRIVE0: case KBD_DRIVE1:
        sel_drive = a == KBD_DRIVE0 ? 0 : 1; sel_idx = -1; show(); break;
    case KBD_NEXT: case KBD_PREV:
        if (!n_ents) break;
        if (sel_idx < 0) {                       /* start from the inserted image, if it is here */
            sel_idx = a == KBD_NEXT ? -1 : 0;
            for (int i = 0; i < n_ents; i++)
                if (!ents[i].dir && join_path(cur_dir, ents[i].name) == mounted_path[sel_drive]) { sel_idx = i; break; }
        }
        sel_idx = (sel_idx + (a == KBD_NEXT ? 1 : n_ents - 1)) % n_ents;
        show(); break;
    case KBD_INSERT: {
        if (sel_idx < 0 || sel_idx >= n_ents) break;
        entry_t &e = ents[sel_idx];
        if (e.dir) {                             /* enter the folder or go up */
            if (!strcmp(e.name, "..")) go_up();
            else snprintf(cur_dir, sizeof cur_dir, "%s", join_path(cur_dir, e.name).c_str());
            scan_dir(cur_dir);
            sel_idx = n_ents ? 0 : -1;
            status(cur_dir, 1500);
        } else if (is_rom(e.name)) {
            if (start_cart(join_path(cur_dir, e.name).c_str())) sel_idx = -1;
        } else if (cart_path[0] || menu_active) {   /* disk chosen during cartridge or menu: back to the SF-7000 */
            snprintf(mounted_path[sel_drive], PATH_LEN, "%s", join_path(cur_dir, e.name).c_str());
            sel_idx = -1; leave_cart();
        } else if (mount_path(sel_drive, join_path(cur_dir, e.name).c_str())) {
            save_last(); sel_idx = -1; status("disk inserted");
        }
        break; }
    case KBD_WPROT:
        user_wp[sel_drive] = !user_wp[sel_drive];
        disk[sel_drive].write_protect = user_wp[sel_drive] || is_dsk[sel_drive];
        status(disk[sel_drive].write_protect ? (is_dsk[sel_drive] ? "dsk: read only" : "write protected") : "writable"); break;
    default: break;
    }
}

static kbd_action_t read_buttons(void)
{
#if !HAS_BUTTONS
    return KBD_NONE;
#else
    static uint8_t prev = 0x0F; static uint32_t t;
    uint8_t b = (digitalRead(PIN_BTN_PREV) << 0) | (digitalRead(PIN_BTN_ACT) << 1) |
                (digitalRead(PIN_BTN_NEXT) << 2) | (digitalRead(PIN_BTN_RESET) << 3);
    if (b == prev || millis() - t < 30) return KBD_NONE;
    uint8_t pressed = prev & ~b; prev = b; t = millis();
    if (pressed & 1) return KBD_PREV;
    if (pressed & 2) return KBD_INSERT;
    if (pressed & 4) return KBD_NEXT;
    if (pressed & 8) return KBD_RESET;
    return KBD_NONE;
#endif
}

/* prints the last bus cycles recorded by core 1 (only outside IPL/program mode) */
static void dump_trace(void)
{
    g_trace_freeze = 1;
    delayMicroseconds(50);
    uint32_t idx = g_trace_idx;
    Serial.println("trace of the last cycles: type  address  (bus data at the start)  gpio_in  gpio_hi_in");
    for (int k = TRACE_N - 24; k < TRACE_N; k++) {
        uint32_t i = (idx + k) & (TRACE_N - 1), lo = g_trace_lo[i], hi = g_trace_hi[i];
        const char *t = !(lo & (1u << PIN_MEMR)) ? "MEMR" : !(lo & (1u << PIN_MEMW)) ? "MEMW" :
                        !(lo & (1u << PIN_IOR)) ? "IOR " : !(lo & (1u << PIN_IOW)) ? "IOW " : "----";
        uint32_t a = ADDR_OF(lo, hi);
        Serial.printf("  %s %04X  D=%02X   strobe=%X  %08X %08X\n", t, (unsigned)a, (unsigned)((hi >> (PIN_D0 - 32)) & 0xFF),
                      (unsigned)((lo >> PIN_MEMR) & 0x1F), (unsigned)lo, (unsigned)hi);
    }
    g_trace_freeze = 0;
}

/* SC-3000 screen rebuilt from the VRAM copy (text mode 40x24 or graphics 32x24) */
static uint32_t screen_sum(void)
{
    uint32_t s = 0; for (int i = 0; i < 16384; i += 4) s = s * 31 + *(uint32_t *)&g_vram[i];
    return s ^ g_vreg[1] ^ (g_vreg[2] << 8);
}
static void dump_screen(void)
{
    bool text = (g_vreg[1] & 0x10) != 0;
    uint16_t nt = (uint16_t)((g_vreg[2] & 0x0F) * 0x400);
    int cols = text ? 40 : 32;
    Serial.printf("--- SC-3000 screen (%s, R1=%02X R2=%02X, VDP writes %u) ---\n", text ? "text" : "graphics",
                  g_vreg[1], g_vreg[2], (unsigned)g_vdp_writes);
    for (int y = 0; y < 24; y++) {
        char line[41]; bool any = false;
        for (int x = 0; x < cols; x++) {
            uint8_t c = g_vram[(nt + y * cols + x) & 0x3FFF];
            line[x] = (c >= 0x20 && c < 0x7F) ? (char)c : ' ';
            if (line[x] != ' ') any = true;
        }
        line[cols] = 0;
        if (any) Serial.printf("|%s|\n", line);
    }
    Serial.println("---");
}
/* keyboard diagnostics: for 5 s prints the rows seen on the bus (port A, port B, age in ms) */
static void dump_kbd(void)
{
    Serial.println("keyboard as seen by the cartridge (bit 0 = key pressed), for 5 s:");
    Serial.println("  row:    0      1      2      3      4      5      6      7     (PA/PB age)");
    for (int n = 0; n < 20; n++) {
        uint32_t now = time_us_32() >> 10;
        Serial.print("  ");
        for (int r = 0; r < 8; r++) {
            uint32_t age = (uint32_t)millis() - g_kbd.seen_ms[r]; (void)now;
            Serial.printf("%02X/%X %s ", g_kbd.pa[r], g_kbd.pb[r] & 0x0F, age > 999 ? "---" : String(age).c_str());
        }
        Serial.printf(" portC=%02X cand=%d held=%d\n", g_kbd.portc, (int)g_kbd.cand, (int)g_kbd.held);
        uint32_t t = millis(); while (millis() - t < 250) fdc_service(&g_io.fdc);
    }
}

static void dump_iotrace(void)
{
    uint32_t idx = g_iotrace_idx;
    Serial.print("last E1-EF accesses (without E0/E4): ");
    for (int k = IOTRACE_N - 24; k < IOTRACE_N; k++) {
        uint32_t e = g_iotrace[(idx + k) & (IOTRACE_N - 1)];
        if (!e) continue;
        Serial.printf("%s%02X=%02X ", (e >> 16) ? "W" : "R", (unsigned)((e >> 8) & 0xFF), (unsigned)(e & 0xFF));
    }
    Serial.printf("\nFDC: commands %u, phase %u, cylinder %u; 8255 port C=%02X ctrl=%02X\n",
                  (unsigned)g_io.fdc.cmd_count, (unsigned)g_io.fdc.phase, (unsigned)g_io.fdc.pcn[0],
                  (unsigned)g_io.ppi_c, (unsigned)g_io.ppi_ctrl);
}

/* ------------------------------------------------------------- core 0 */
static bool buzzer_tick(repeating_timer_t *)
{
#if PIN_BUZZER >= 0
    static uint32_t done, rw_done;                     /* steps / sector commands already played */
    static uint8_t pulse, gap;                         /* ticks left */
    static uint8_t mot_buzz;                           /* pulses left of the motor "brrr" */
    static bool mot_was;
    uint32_t steps = g_io.fdc.step_count, rws = g_io.fdc.rw_count;
    bool mot = g_bus_mode == BUS_RUN && sf7k_motor_on(&g_io);      /* only while the SF-7000 runs */
    if (mot && !mot_was) mot_buzz = 60;                /* motor on: 60 x 4 ms = a 240 ms rattle */
    if (!mot) mot_buzz = 0;
    mot_was = mot;
    if (pulse) {
        if (!--pulse) gpio_put(PIN_BUZZER, 0);
    } else if (gap) gap--;
    else if (steps != done) {                          /* head steps first, at the drive's step rate */
        if (steps - done > 80) done = steps - 80;      /* never more than two full sweeps behind */
        done++;
        rw_done = rws;                                 /* while stepping, no sector ticks */
        if (buzzer_mode) { gpio_put(PIN_BUZZER, 1); pulse = buzzer_ticks; }
        uint8_t ms = g_io.fdc.step_ms;
        gap = (uint8_t)(4 * (ms < 3 ? 3 : ms));        /* period: at least the pulse + 1 ms */
        gap = gap > pulse + 4 ? gap - pulse : 4;
    } else if (rws != rw_done) {                       /* buzzer = 2: a short tick per sector */
        rw_done = rws;                                 /* the ones that came meanwhile are merged */
        if (buzzer_mode == 2) { gpio_put(PIN_BUZZER, 1); pulse = 4; gap = 16; }
    } else if (mot_buzz) {                             /* motor spinning up: 1 ms on, 3 ms off */
        mot_buzz--;
        if (buzzer_mode) { gpio_put(PIN_BUZZER, 1); pulse = 4; gap = 12; }
    }
#endif
    return true;
}

void setup()
{
    pinMode(PIN_LED_MOTOR, OUTPUT); pinMode(PIN_LED_DISK, OUTPUT);
    digitalWrite(PIN_LED_DISK, HIGH);
    pinMode(PIN_SD_CD, INPUT_PULLUP);
#if HAS_BUTTONS
    for (int p = PIN_BTN_PREV; p <= PIN_BTN_RESET; p++) pinMode(p, INPUT_PULLUP);
#endif
    gpio_set_drive_strength(PIN_LED_MOTOR, GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_drive_strength(PIN_LED_DISK, GPIO_DRIVE_STRENGTH_12MA);
#if PIN_BUZZER >= 0
    pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, LOW);
    gpio_set_drive_strength(PIN_BUZZER, GPIO_DRIVE_STRENGTH_12MA);
#endif
    Serial.begin(115200);
    Serial.println("SF-8000 firmware v" FW_VERSION " for PCB " PCB_NAME " (8251 serial, cartridges, menu) - commands: s = screen, i = I/O trace, k = keyboard, r = reset");

    Wire1.setSDA(PIN_SDA); Wire1.setSCL(PIN_SCL);
    Wire1.begin();
    oled_ok = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
    if (oled_ok) {
        oled.clearDisplay();
        oled.drawRect(0, 0, 128, 32, SSD1306_WHITE);
        oled.setTextColor(SSD1306_WHITE); oled.setTextSize(2);
        oled.setCursor(22, 9); oled.print("SF-8000");
        oled.display();
        delay(1000);
        status("starting...", 1000);
    }
    Serial.printf("OLED: %s\n", oled_ok ? "found at 0x3C" : "NOT found");

    memset(g_ipl, 0, sizeof g_ipl);              /* filled from ipl.rom on the microSD */
    memset(&g_io, 0, sizeof g_io);
    g_io.now_us = now_us_cb;
    g_io.fdc.defer_cmd = true;      /* FDC commands start from core 0 (fdc_service), not inside the bus cycle */
    sf7k_io_init(&g_io);
#if PIN_BUZZER >= 0
    add_repeating_timer_us(-250, buzzer_tick, NULL, &buzzer_timer);   /* after g_io is ready */
#endif
    ser_begin();                    /* 9600 8N1 until config.ini says otherwise */

    for (;;) {
        sd_ok = start_sd();
        if (sd_ok) break;
        if (!menu_error) start_error_screen();      /* message on the SC-3000 screen */
        status("microSD not readable");
        for (int t = 0; t < 50; t++) {               /* 2.5 s, answering the menu meanwhile */
            if (g_cart_active) { int arg, c = sf7k_menu_poll(g_ram, &arg); if (c) menu_command(c, arg); }
            delay(50);
        }
        Serial.printf("SD: %s\n", sd_state);
        Serial.printf("bus: mode %u, in 2 s seen MEMR %u MEMW %u IOR %u IOW %u, last address read %04X\n",
                      (unsigned)g_bus_mode, (unsigned)g_n_memr, (unsigned)g_n_memw, (unsigned)g_n_ior, (unsigned)g_n_iow, (unsigned)g_last_memr);
        g_n_memr = g_n_memw = g_n_ior = g_n_iow = 0;
    }
    char s[22]; snprintf(s, sizeof s, "SD ok");
    status(s);
    bool was_error = menu_error;
    menu_error = false;
    if (sd_ok && (menu_at_boot || was_error || !ipl_ok)) start_menu(!was_error); /* at power-on the on-screen menu */
    else if (!cart_boot[0] || !start_cart(cart_boot))
        g_cmd = CMD_RESET;              /* core 1 switches to the stub: the Z80 starts from the IPL */
    digitalWrite(PIN_LED_DISK, LOW);
}

void loop()
{
    fdc_service(&g_io.fdc);         /* to be called as often as possible */
    serial_service();
    static uint32_t last_show, last_stat, motor_off_since, last_cmds;
    if (Serial.available()) {
        int c = Serial.read();
        if (c == 's') dump_screen();
        else if (c == 'i') dump_iotrace();
        else if (c == 'k') dump_kbd();
        else if (c == 'r') { g_cmd = CMD_RESET; Serial.println("reset from the Serial Monitor"); }
    }
    /* keyboard reads queued by core 1 */
    static uint32_t kq_tail;
    uint32_t head = g_kq_head;
    if (head != kq_tail) {
        if (head - kq_tail > KQ_N) kq_tail = head - KQ_N;     /* queue overflowed: start over */
        uint32_t ms = millis();
        while (kq_tail != head) {
            uint32_t e = g_kq[kq_tail & (KQ_N - 1)]; kq_tail++;
            kbd_store(&g_kbd, (uint8_t)(e >> 16), (uint8_t)(e >> 8), (uint8_t)e, ms);
        }
        kbd_action_t ka = kbd_poll(&g_kbd, ms);
        if (ka) do_action(ka);
    }
    {   /* every NMI seen (RESET key) is logged, to check the double RESET with each game */
        static uint32_t nmi_seen;
        uint32_t n = g_cart.nmi;
        if (n != nmi_seen) { nmi_seen = n; if (g_cart_active) Serial.printf("NMI %u at %u ms\n", (unsigned)n, (unsigned)millis()); }
    }
    if (g_cart_active && sf7k_dblnmi_poll(&dbl, g_cart.nmi, millis())) {
        Serial.println("double RESET: menu");
        start_menu(false);
    }
    if (menu_active && g_cart_active) {
        int arg, c = sf7k_menu_poll(g_ram, &arg);
        if (c) menu_command(c, arg);
    }
    {   /* BOOT button, checked every 100 ms (two reads in a row = pressed) */
        static uint32_t t; static uint8_t cnt;
        if (millis() - t >= 100 && g_cmd == CMD_NONE) {
            t = millis();
            if (bootsel_raw()) { if (++cnt == 2) { Serial.println("BOOT button: menu"); start_menu(false); } }
            else cnt = 0;
        }
    }
    kbd_action_t a = (kbd_action_t)g_action;
    if (a) { g_action = KBD_NONE; do_action(a); }
    if ((a = read_buttons())) do_action(a);

    bool mot = sf7k_motor_on(&g_io);
    digitalWrite(PIN_LED_MOTOR, led_motor_mode == LED_MOTOR ? mot :
                                led_motor_mode == LED_SD ? millis() - sd_ms < 150 : true);
    uint32_t cmds = g_io.fdc.cmd_count;
    static uint32_t disk_on_ms;           /* DISK LED: on for 150 ms after every floppy command */
    if (cmds != last_cmds) { last_cmds = cmds; disk_on_ms = millis(); }
    digitalWrite(PIN_LED_DISK, millis() - disk_on_ms < 150);

    if (mot) motor_off_since = millis();
    else if (millis() - motor_off_since > FLUSH_IDLE_MS) { flush_drive(0); flush_drive(1); }

    if (millis() - last_show > 500) { last_show = millis(); fdc_service(&g_io.fdc); show(); fdc_service(&g_io.fdc); }
    if (millis() - last_stat > 5000) {
        last_stat = millis();
        static const char *mn[] = {"hold", "stub", "stub-out", "IPL/program"};
        Serial.printf("SD: %s\n", sd_state);
        Serial.printf("bus: mode %s, resets %u, timeouts %u, in 5 s seen MEMR %u MEMW %u IOR %u IOW %u, "
                      "last address read %04X, last port read %02X, ROMSEL=%s, max I/O read %u / write %u cycles\n",
                      g_cart_active ? "cartridge" : mn[g_bus_mode & 3], (unsigned)g_st_resets, (unsigned)g_st_timeouts,
                      (unsigned)g_n_memr, (unsigned)g_n_memw, (unsigned)g_n_ior, (unsigned)g_n_iow,
                      (unsigned)g_last_memr, (unsigned)g_last_ior, (g_io.ppi_c & SF7K_PC_ROMSEL) ? "RAM" : "IPL",
                      (unsigned)g_st_ior_max, (unsigned)g_st_iow_max);
        g_n_memr = g_n_memw = g_n_ior = g_n_iow = 0;
        if (ser_tx_bytes || ser_rx_bytes || ser_rx_lost)
            Serial.printf("serial: %u baud %s, mode %02X command %02X, sent %u received %u dropped %u (RxE off), buffer full %u times\n",
                          (unsigned)ser_baud, ser_desc, (unsigned)g_io.usart_mode, (unsigned)g_io.usart_cmd,
                          (unsigned)ser_tx_bytes, (unsigned)ser_rx_bytes, (unsigned)ser_rx_lost, (unsigned)ser_overflow);
        static uint32_t last_sum;
        uint32_t sum = screen_sum();
        if (sum != last_sum) { last_sum = sum; dump_screen(); }
        if (g_bus_mode == BUS_RUN) dump_iotrace();
        if (g_bus_mode < BUS_RUN) {
            fdc_service(&g_io.fdc);
            dump_trace();
            uint32_t an = g_addr_and, ao = g_addr_or;
            g_addr_and = 0xFFFF; g_addr_or = 0;
            Serial.print("address lines (memory reads, last 5 s):");
            bool any = false;
            for (int b = 0; b < 16; b++) {
                if (an & (1u << b)) { Serial.printf(" A%d always 1", b); any = true; }
                else if (!(ao & (1u << b))) { Serial.printf(" A%d always 0", b); any = true; }
            }
            Serial.println(any ? "  (in the stub A6-A15 normally stay 0: A0-A5 matter)" : " all toggle");
        }
    }
}

/* ------------------------------------------------------------- core 1 */
void setup1()
{
    bus_init_pins();
}

void loop1()
{
    noInterrupts();
    bus_run();          /* never returns */
}
