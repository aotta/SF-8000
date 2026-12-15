/*
 * SF-8000 – tasti rapidi letti "spiando" la tastiera dell'SC-3000 sul bus.
 *
 * La tastiera è collegata all'8255 interno dell'SC-3000 (selezionato con A5 = 0,
 * di solito porte DCh-DFh): il programma scrive la riga (0-7) in PC0-PC2 e legge
 * le colonne su PA0-PA7 (porta A) e PB0-PB3 (porta B), attive basse.
 * La cartuccia non pilota mai questi cicli: si limita a campionare D0-D7 durante
 * le letture e i dati delle scritture su porta C/controllo.
 *
 * Combinazioni (tenere premuti i due modificatori, di default CTRL + SHIFT, e poi il tasto;
 * con FUNC il BASIC dell'SC-3000 inserisce parole chiave, quindi non è il default):
 *   R      reset (ritorno all'IPL tramite lo stub RST 38h)
 *   ← / →  immagine precedente / successiva (mostrata sull'OLED)
 *   CR     inserisce nel drive l'immagine scelta
 *   W      attiva/disattiva la protezione da scrittura
 *   1 / 2  sceglie il drive 0 / 1 su cui agiscono ← → CR W
 *
 * Funziona solo mentre il programma in esecuzione legge la tastiera (BASIC,
 * Disk BASIC, IPL, la maggior parte dei programmi). Un programma che legge solo
 * i joystick (riga 7) non aggiorna le righe 3-6.
 */
#ifndef SF7K_KBD_H
#define SF7K_KBD_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KBD_NONE = 0,
    KBD_RESET,
    KBD_PREV,
    KBD_NEXT,
    KBD_INSERT,
    KBD_WPROT,
    KBD_DRIVE0,
    KBD_DRIVE1,
} kbd_action_t;

/* coppia di tasti modificatori */
typedef enum { KBD_MOD_CTRL_SHIFT = 0, KBD_MOD_CTRL_FUNC, KBD_MOD_CTRL_GRAPH } kbd_mods_t;

typedef struct {
    uint8_t  mods;             /* kbd_mods_t: conservato da kbd_init */
    uint8_t  portc;            /* copia della porta C dell'8255 dell'SC-3000 */
    uint8_t  pa[8], pb[8];     /* ultimo valore letto per ogni riga (1 = rilasciato) */
    uint32_t seen_ms[8];       /* quando la riga è stata letta l'ultima volta */
    kbd_action_t held;         /* combinazione attualmente premuta (per il fronte) */
    kbd_action_t cand;         /* combinazione in osservazione */
    uint32_t cand_since;       /* da quando è stabile */
} sf7k_kbd_t;

void         kbd_init(sf7k_kbd_t *k);
void         kbd_set_mods(sf7k_kbd_t *k, kbd_mods_t m);
/* da chiamare per OGNI ciclo I/O dello Z80 (anche porte non nostre) */
void         kbd_io_write(sf7k_kbd_t *k, uint8_t port, uint8_t v);
void         kbd_io_read (sf7k_kbd_t *k, uint8_t port, uint8_t v, uint32_t now_ms);
/* come kbd_io_read, ma con la riga già nota (letture accodate dal core 1 e analizzate dopo) */
void         kbd_store(sf7k_kbd_t *k, uint8_t row, uint8_t port, uint8_t v, uint32_t now_ms);
/* restituisce un'azione solo nel momento in cui la combinazione viene premuta */
kbd_action_t kbd_poll(sf7k_kbd_t *k, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
