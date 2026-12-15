/*
 * SF-8000 - hotkeys read by "snooping" on the SC-3000 keyboard over the bus.
 *
 * The keyboard is wired to the SC-3000 internal 8255 (selected with A5 = 0,
 * usually ports DCh-DFh): the program writes the row (0-7) to PC0-PC2 and reads
 * the columns on PA0-PA7 (port A) and PB0-PB3 (port B), active low.
 * The cartridge never drives these cycles: it only samples D0-D7 during
 * reads and the data of writes to port C/control.
 *
 * Combinations (hold the two modifiers, CTRL + SHIFT by default, then the key;
 * with FUNC the SC-3000 BASIC inserts keywords, so it is not the default):
 *   R      reset (back to the IPL through the RST 38h stub)
 *   <- / ->  previous / next image (shown on the OLED)
 *   CR     inserts the chosen image in the drive
 *   W      toggles write protection
 *   1 / 2  selects drive 0 / 1, the one <- -> CR W act on
 *   M      opens the on-screen menu
 * Joystick 1 (row 7, port A): down + both buttons held for 3 s opens the menu too,
 * for games that read only the joystick.
 *
 * Works only while the running program reads the keyboard (BASIC,
 * Disk BASIC, IPL, most programs). A program that reads only
 * the joysticks (row 7) does not update rows 3-6.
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
    KBD_MENU,
    KBD_JOYMENU,               /* joystick 1: down + both buttons held for KBD_JOY_HOLD_MS */
} kbd_action_t;

#define KBD_JOY_HOLD_MS 3000

/* pair of modifier keys */
typedef enum { KBD_MOD_CTRL_SHIFT = 0, KBD_MOD_CTRL_FUNC, KBD_MOD_CTRL_GRAPH } kbd_mods_t;

typedef struct {
    uint8_t  mods;             /* kbd_mods_t: kept by kbd_init */
    uint8_t  portc;            /* copy of port C of the SC-3000 8255 */
    uint8_t  pa[8], pb[8];     /* last value read for each row (1 = released) */
    uint32_t seen_ms[8];       /* when the row was last read */
    kbd_action_t held;         /* combination currently pressed (for the edge) */
    kbd_action_t cand;         /* combination being watched */
    uint32_t cand_since;       /* since when it has been stable */
    uint32_t joy_since;        /* joystick combination: when it started */
    bool     joy_on;           /* joystick combination currently pressed */
    bool     joy_done;         /* joystick combination already reported */
} sf7k_kbd_t;

void         kbd_init(sf7k_kbd_t *k);
void         kbd_set_mods(sf7k_kbd_t *k, kbd_mods_t m);
/* to be called for EVERY Z80 I/O cycle (also for ports that are not ours) */
void         kbd_io_write(sf7k_kbd_t *k, uint8_t port, uint8_t v);
void         kbd_io_read (sf7k_kbd_t *k, uint8_t port, uint8_t v, uint32_t now_ms);
/* like kbd_io_read, but with the row already known (reads queued by core 1 and analysed later) */
void         kbd_store(sf7k_kbd_t *k, uint8_t row, uint8_t port, uint8_t v, uint32_t now_ms);
/* returns an action only at the moment the combination is pressed */
kbd_action_t kbd_poll(sf7k_kbd_t *k, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
