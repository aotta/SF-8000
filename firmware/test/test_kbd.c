/* Test del riconoscimento dei tasti rapidi: simula la scansione della tastiera
 * come la fa il BASIC (OUT (DEh),riga / IN A,(DCh) / IN A,(DDh)) */
#include <stdio.h>
#include "../src/sf7k_kbd.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FALLITO: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

/* tasti premuti: per ogni riga i bit (attivi alti qui, invertiti nella lettura) */
static uint8_t presA[8], presB[8];
static void press(int row, int port, int bit, int on)
{
    uint8_t *p = port ? &presB[row] : &presA[row];
    if (on) *p |= (uint8_t)(1u << bit); else *p &= (uint8_t)~(1u << bit);
}
/* una scansione completa delle 8 righe; ritorna l'azione rilevata */
static kbd_action_t scan1(sf7k_kbd_t *k, uint32_t t);
/* tasti tenuti per ~100 ms (6 scansioni ogni 16 ms), come una pressione reale */
static uint32_t T;
static kbd_action_t scan(sf7k_kbd_t *k, uint32_t t)
{
    (void)t; kbd_action_t a = KBD_NONE;
    for (int i = 0; i < 6; i++) { kbd_action_t x = scan1(k, T += 16); if (x) a = x; }
    return a;
}
static kbd_action_t scan1(sf7k_kbd_t *k, uint32_t t)
{
    kbd_action_t a = KBD_NONE;
    for (int r = 0; r < 8; r++) {
        kbd_io_write(k, 0xDE, (uint8_t)r);
        kbd_io_read(k, 0xDC, (uint8_t)~presA[r], t);
        kbd_io_read(k, 0xDD, (uint8_t)(~presB[r] & 0x0F) | 0xE0, t);
        kbd_io_read(k, 0xBE, 0x00, t);          /* lettura VDP: deve essere ignorata */
        kbd_action_t x = kbd_poll(k, t);
        if (x) a = x;
    }
    return a;
}

int main(void)
{
    static sf7k_kbd_t k; kbd_init(&k);
    uint32_t t = 0;

    CHECK(scan(&k, t += 16) == KBD_NONE, "nessun tasto");
    /* un singolo campione "sbagliato" con CTRL+FUNC+W non deve far scattare nulla */
    press(6, 1, 2, 1); press(6, 1, 3, 1); press(1, 0, 1, 1);
    kbd_action_t g = scan1(&k, T += 16);
    press(6, 1, 2, 0); press(6, 1, 3, 0); press(1, 0, 1, 0);
    for (int i = 0; i < 6; i++) { kbd_action_t x = scan1(&k, T += 16); if (x) g = x; }
    CHECK(g == KBD_NONE, "un campione isolato di CTRL+SHIFT+W viene ignorato");
    press(3, 0, 1, 1);                                  /* R da solo */
    CHECK(scan(&k, t += 16) == KBD_NONE, "R senza CTRL+SHIFT non fa nulla");
    press(6, 1, 2, 1); press(6, 1, 3, 1);               /* CTRL + SHIFT */
    CHECK(scan(&k, t += 16) == KBD_RESET, "CTRL+SHIFT+R -> reset");
    CHECK(scan(&k, t += 16) == KBD_NONE, "tenendo premuto non si ripete");
    press(3, 0, 1, 0);
    CHECK(scan(&k, t += 16) == KBD_NONE, "rilascio di R");
    press(6, 0, 5, 1);                                  /* freccia destra */
    CHECK(scan(&k, t += 16) == KBD_NEXT, "CTRL+SHIFT+destra -> disco successivo");
    press(6, 0, 5, 0); scan(&k, t += 16);
    press(5, 0, 5, 1);                                  /* freccia sinistra */
    CHECK(scan(&k, t += 16) == KBD_PREV, "CTRL+SHIFT+sinistra -> disco precedente");
    press(5, 0, 5, 0); scan(&k, t += 16);
    press(5, 0, 6, 1);                                  /* CR */
    CHECK(scan(&k, t += 16) == KBD_INSERT, "CTRL+SHIFT+CR -> inserisce");
    press(5, 0, 6, 0); scan(&k, t += 16);
    press(1, 0, 1, 1);                                  /* W */
    CHECK(scan(&k, t += 16) == KBD_WPROT, "CTRL+SHIFT+W -> protezione");
    press(1, 0, 1, 0); scan(&k, t += 16);
    press(1, 0, 0, 1);                                  /* 2 */
    CHECK(scan(&k, t += 16) == KBD_DRIVE1, "CTRL+SHIFT+2 -> drive 1");
    press(1, 0, 0, 0); scan(&k, t += 16);

    /* selezione della riga tramite bit set/reset sulla porta di controllo */
    press(3, 0, 1, 1);
    kbd_io_write(&k, 0xDF, 0x80 | 0x12);                /* mode word: porta C = 0 */
    kbd_io_write(&k, 0xDF, 0x03);                       /* PC1 = 1 */
    kbd_io_write(&k, 0xDF, 0x01);                       /* PC0 = 1 -> riga 3 */
    kbd_io_read(&k, 0xDC, (uint8_t)~presA[3], T);
    CHECK(k.pa[3] == (uint8_t)~presA[3], "riga scelta con BSR letta correttamente");

    /* il programma smette di leggere la tastiera: i tasti risultano rilasciati */
    kbd_action_t a = kbd_poll(&k, T += 1000);
    CHECK(a == KBD_NONE && k.held == KBD_NONE, "righe non aggiornate -> nessun tasto");

    /* joystick 1 in a game: only IN A,(DCh) with row 7 selected, one read per frame */
    {
        static sf7k_kbd_t j; kbd_init(&j);
        uint32_t tt = 100000; kbd_action_t got = KBD_NONE; uint32_t at = 0;
        for (int f = 0; f < 400; f++) {                 /* ~6.6 s: down + both buttons for 4 s, then a pause */
            uint8_t v = 0xFF;
            if (f >= 20 && f < 260) v &= (uint8_t)~0x32;
            else if (f >= 300) v &= (uint8_t)~0x12;     /* down + one button only */
            kbd_io_read(&j, 0xDC, v, tt += 16);
            kbd_action_t x = kbd_poll(&j, tt);
            if (x) { CHECK(got == KBD_NONE, "joystick: a single action"); got = x; at = f; }
        }
        CHECK(got == KBD_JOYMENU, "joystick down + 2 buttons -> menu");
        CHECK(at >= 20 + 180 && at <= 20 + 190, "joystick: after about 3 s");
        static sf7k_kbd_t j2; kbd_init(&j2); got = KBD_NONE;
        for (int f = 0; f < 300; f++) {                 /* combination interrupted every second */
            kbd_io_read(&j2, 0xDC, (f % 60) < 55 ? (uint8_t)~0x32 : 0xFF, tt += 16);
            if (kbd_poll(&j2, tt)) got = KBD_JOYMENU;
        }
        CHECK(got == KBD_NONE, "joystick: released before 3 s -> nothing");
        /* several polls within the same millisecond (the firmware polls after every batch of reads) */
        static sf7k_kbd_t j3; kbd_init(&j3); got = KBD_NONE; tt = 200000;
        for (int f = 0; f < 100; f++) {
            if (f && (f & 3) == 0) tt += 1;
            kbd_io_read(&j3, 0xDC, (uint8_t)~0x32, tt);
            if (kbd_poll(&j3, tt)) got = KBD_JOYMENU;
            if (kbd_poll(&j3, tt)) got = KBD_JOYMENU;
        }
        CHECK(got == KBD_NONE, "joystick: same-millisecond polls do not trigger at once");
    }

    printf("%s (%d falliti)\n", fails ? "TEST FALLITI" : "TUTTI I TEST OK", fails);
    return fails != 0;
}
