#include "sf7k_port.h"
#include <string.h>
#include "sf7k_kbd.h"

/* a row not read for longer than this is considered "keys released" */
#define KBD_STALE_MS 150
/* a combination counts only if it stays the same for this long (several scans):
   a wrong bus sample cannot trigger an action */
#define KBD_STABLE_MS 60

/* key position in the matrix: row, port (0 = A, 1 = B), bit */
typedef struct { uint8_t row, port, bit; } kpos_t;
static const kpos_t K_CTRL  = {6, 1, 2};
static const kpos_t K_FUNC  = {5, 1, 3};
static const kpos_t K_SHIFT = {6, 1, 3};
static const kpos_t K_GRAPH = {6, 1, 1};
static const kpos_t K_R     = {3, 0, 1};
static const kpos_t K_LEFT  = {5, 0, 5};
static const kpos_t K_RIGHT = {6, 0, 5};
static const kpos_t K_CR    = {5, 0, 6};
static const kpos_t K_W     = {1, 0, 1};
static const kpos_t K_1     = {0, 0, 0};
static const kpos_t K_2     = {1, 0, 0};
static const kpos_t K_M     = {6, 0, 3};

/* SC-3000 PPI: A5 = 0; with A6 = 0 the VDP answers too, so the valid keyboard
 * reads are those with A6 = 1 (ports C0h-DFh, usually DCh-DFh) */
static bool SF7K_RAMFUNC(is_ppi_read)(uint8_t port)  { return (port & 0x60) == 0x40; }
static bool SF7K_RAMFUNC(is_ppi_write)(uint8_t port) { return (port & 0x20) == 0; }

void SF7K_RAMFUNC(kbd_init)(sf7k_kbd_t *k)
{
    uint8_t mods = k->mods;
    memset(k, 0, sizeof *k);
    k->mods = mods;
    memset(k->pa, 0xFF, sizeof k->pa);
    memset(k->pb, 0xFF, sizeof k->pb);
    k->portc = 0x07;
}

void SF7K_RAMFUNC(kbd_io_write)(sf7k_kbd_t *k, uint8_t port, uint8_t v)
{
    if (!is_ppi_write(port)) return;
    switch (port & 3) {
    case 2: k->portc = v; break;                 /* port C: row select */
    case 3:
        if (v & 0x80) k->portc = 0;              /* mode word: outputs cleared */
        else {                                   /* bit set/reset on port C */
            uint8_t b = (v >> 1) & 7;
            if (v & 1) k->portc |= (uint8_t)(1u << b); else k->portc &= (uint8_t)~(1u << b);
        }
        break;
    }
}

void SF7K_RAMFUNC(kbd_io_read)(sf7k_kbd_t *k, uint8_t port, uint8_t v, uint32_t now_ms)
{
    if (!is_ppi_read(port)) return;
    uint8_t row = k->portc & 7;
    if ((port & 3) == 0)      k->pa[row] = v;
    else if ((port & 3) == 1) k->pb[row] = v | 0xF0;
    else return;
    k->seen_ms[row] = now_ms;
}

void kbd_store(sf7k_kbd_t *k, uint8_t row, uint8_t port, uint8_t v, uint32_t now_ms)
{
    row &= 7;
    if ((port & 3) == 0)      k->pa[row] = v;
    else if ((port & 3) == 1) k->pb[row] = v | 0xF0;
    else return;
    k->seen_ms[row] = now_ms;
}

static bool SF7K_RAMFUNC(down)(const sf7k_kbd_t *k, kpos_t key, uint32_t now)
{
    if (now - k->seen_ms[key.row] > KBD_STALE_MS) return false;
    uint8_t v = key.port ? k->pb[key.row] : k->pa[key.row];
    return !(v & (1u << key.bit));
}

void kbd_set_mods(sf7k_kbd_t *k, kbd_mods_t m) { k->mods = (uint8_t)m; }

kbd_action_t SF7K_RAMFUNC(kbd_poll)(sf7k_kbd_t *k, uint32_t now)
{
    kbd_action_t a = KBD_NONE;
    /* joystick 1 on row 7, port A (active low): bit 1 down, bit 4 button 1, bit 5 button 2 */
    bool j = now - k->seen_ms[7] <= KBD_STALE_MS && (k->pa[7] & 0x32) == 0;
    if (!j) { k->joy_on = false; k->joy_done = false; }
    else if (!k->joy_on) { k->joy_on = true; k->joy_since = now; }
    else if (!k->joy_done && now - k->joy_since >= KBD_JOY_HOLD_MS) { k->joy_done = true; return KBD_JOYMENU; }
    kpos_t m2 = k->mods == KBD_MOD_CTRL_FUNC ? K_FUNC : k->mods == KBD_MOD_CTRL_GRAPH ? K_GRAPH : K_SHIFT;
    if (down(k, K_CTRL, now) && down(k, m2, now)) {
        if      (down(k, K_R, now))     a = KBD_RESET;
        else if (down(k, K_LEFT, now))  a = KBD_PREV;
        else if (down(k, K_RIGHT, now)) a = KBD_NEXT;
        else if (down(k, K_CR, now))    a = KBD_INSERT;
        else if (down(k, K_W, now))     a = KBD_WPROT;
        else if (down(k, K_1, now))     a = KBD_DRIVE0;
        else if (down(k, K_2, now))     a = KBD_DRIVE1;
        else if (down(k, K_M, now))     a = KBD_MENU;
    }
    if (a != k->cand) { k->cand = a; k->cand_since = now; return KBD_NONE; }
    if (now - k->cand_since < KBD_STABLE_MS) return KBD_NONE;
    if (a == k->held) return KBD_NONE;           /* only on the press edge */
    k->held = a;
    return a;
}
