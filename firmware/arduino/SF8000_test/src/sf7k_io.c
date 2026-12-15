#include "sf7k_port.h"
#include <string.h>
#include "sf7k_io.h"

#define PC_INUSE  0x01
#define PC_MOTOR  0x02   /* attivo basso */
#define PC_TC     0x04
#define PC_RESET  0x08
#define PC_ROMSEL 0x40   /* 0 = IPL */
#define PC_STROBE 0x80   /* attivo basso */

#define INDEX_PERIOD_US 200000u   /* 300 giri/min */
#define INDEX_PULSE_US  4000u

void SF7K_RAMFUNC(sf7k_io_init)(sf7k_io_t *io)
{
    /* conserva callback, dischi e contesto */
    sf7k_io_t keep = *io;
    memset(io, 0, sizeof *io);
    io->now_us = keep.now_us; io->usart_tx = keep.usart_tx; io->printer_out = keep.printer_out;
    io->mbox_write = keep.mbox_write; io->mbox_read = keep.mbox_read;
    io->romsel_changed = keep.romsel_changed; io->ctx = keep.ctx;
    io->fdc.log = keep.fdc.log;
    io->fdc.defer_cmd = keep.fdc.defer_cmd;
    memcpy(io->fdc.disk, keep.fdc.disk, sizeof io->fdc.disk);
    fdc_init(&io->fdc);
    io->ppi_ctrl = 0x9B;          /* dopo il reset l'8255 ha tutte le porte in ingresso */
    io->ppi_c = 0x00;
    io->usart_expect_mode = true;
}

bool SF7K_RAMFUNC(sf7k_ipl_mapped)(const sf7k_io_t *io) { return (io->ppi_c & PC_ROMSEL) == 0; }
/* finché la porta C bassa dell'8255 è in ingresso (dopo il reset, prima del mode word)
   la linea /MOTOR non è pilotata: il motore è spento */
bool SF7K_RAMFUNC(sf7k_motor_on)(const sf7k_io_t *io)   { return !(io->ppi_ctrl & 0x01) && (io->ppi_c & PC_MOTOR) == 0; }

static void SF7K_RAMFUNC(portc_update)(sf7k_io_t *io, uint8_t newc)
{
    uint8_t old = io->ppi_c;
    io->ppi_c = newc;
    uint8_t ch = old ^ newc;
    if ((ch & PC_TC) && (newc & PC_TC)) fdc_tc(&io->fdc);                 /* fronte di salita TC */
    if (ch & PC_RESET) fdc_set_reset(&io->fdc, (newc & PC_RESET) != 0);
    if ((ch & PC_ROMSEL) && io->romsel_changed) io->romsel_changed(io->ctx, (newc & PC_ROMSEL) == 0);
    if ((ch & PC_STROBE) && !(newc & PC_STROBE) && io->printer_out) io->printer_out(io->ctx, io->ppi_b);
}

static uint8_t SF7K_RAMFUNC(ppi_port_a)(sf7k_io_t *io)
{
    uint8_t a = 0;
    if (fdc_int(&io->fdc)) a |= 0x01;
    if (io->printer_busy)  a |= 0x02;
    if (sf7k_motor_on(io) && io->fdc.disk[0] && io->now_us) {
        uint32_t t = io->now_us(io->ctx) % INDEX_PERIOD_US;
        if (t < INDEX_PULSE_US) a |= 0x04;
    }
    return a;
}

#define USART_N 64u   /* dimensione di rx_buf e tx_buf */
#define CBAR() __asm__ volatile("" ::: "memory")   /* dato scritto prima dell'indice */

/* stato 8251: D0 TxRDY, D1 RxRDY, D2 TxEMPTY, D7 DSR */
static uint8_t SF7K_RAMFUNC(usart_status)(sf7k_io_t *io)
{
    uint8_t s = 0x80;                                              /* DSR sempre attivo */
    uint8_t h = io->tx_head, t = io->tx_tail;
    if (io->usart_tx || (uint8_t)((h + 1) % USART_N) != t) s |= 0x01;   /* TxRDY: c'è posto */
    if (io->usart_tx || h == t) s |= 0x04;                         /* TxEMPTY */
    if (io->rx_head != io->rx_tail) s |= 0x02;                     /* RxRDY */
    return s;
}

bool SF7K_RAMFUNC(sf7k_usart_rx_enabled)(const sf7k_io_t *io) { return !io->usart_expect_mode && (io->usart_cmd & 0x04); }
bool SF7K_RAMFUNC(sf7k_usart_rts)(const sf7k_io_t *io)        { return !io->usart_expect_mode && (io->usart_cmd & 0x20); }

bool SF7K_RAMFUNC(sf7k_usart_rx)(sf7k_io_t *io, uint8_t b)
{
    uint8_t h = io->rx_head, n = (uint8_t)((h + 1) % USART_N);
    if (n == io->rx_tail) return false;
    io->rx_buf[h] = b; CBAR(); io->rx_head = n;
    return true;
}

int SF7K_RAMFUNC(sf7k_usart_tx_get)(sf7k_io_t *io)
{
    uint8_t t = io->tx_tail;
    if (t == io->tx_head) return -1;
    CBAR();
    uint8_t b = io->tx_buf[t];
    CBAR();
    io->tx_tail = (uint8_t)((t + 1) % USART_N);
    return b;
}

static void SF7K_RAMFUNC(usart_put)(sf7k_io_t *io, uint8_t v)
{
    if (io->usart_tx) { io->usart_tx(io->ctx, v); return; }
    uint8_t h = io->tx_head, n = (uint8_t)((h + 1) % USART_N);
    if (n == io->tx_tail) return;                  /* coda piena: il programma doveva guardare TxRDY */
    io->tx_buf[h] = v; CBAR(); io->tx_head = n;
}

uint8_t SF7K_RAMFUNC(sf7k_io_read)(sf7k_io_t *io, uint8_t port, bool *drive)
{
    *drive = (port & 0xF0) == 0xE0;
    if (!*drive) return 0xFF;
    switch ((port >> 2) & 3) {
    case 0: /* FDC */
        return (port & 1) ? fdc_read_data(&io->fdc) : fdc_read_msr(&io->fdc);
    case 1: /* 8255 */
        switch (port & 3) {
        case 0: return ppi_port_a(io);
        case 1: return io->ppi_b;
        case 2: return io->ppi_c;
        default: return io->ppi_ctrl;   /* l'8255 reale non rilegge il controllo: innocuo */
        }
    case 2: /* 8251 */
        if (port & 1) return usart_status(io);
        if (io->rx_head != io->rx_tail) {
            CBAR();
            uint8_t b = io->rx_buf[io->rx_tail];
            CBAR();
            io->rx_tail = (uint8_t)((io->rx_tail + 1) % USART_N);
            return b;
        }
        return 0x00;
    default: /* mailbox SF-8000 */
        return io->mbox_read ? io->mbox_read(io->ctx, port & 3) : io->mbox[port & 3];
    }
}

void SF7K_RAMFUNC(sf7k_io_write)(sf7k_io_t *io, uint8_t port, uint8_t v)
{
    if ((port & 0xF0) != 0xE0) return;
    switch ((port >> 2) & 3) {
    case 0: /* FDC: solo il registro dati e' scrivibile */
        if (port & 1) fdc_write_data(&io->fdc, v);
        break;
    case 1: /* 8255 */
        switch (port & 3) {
        case 0: break;                       /* porta A in ingresso */
        case 1: io->ppi_b = v; break;
        case 2: portc_update(io, v); break;
        default:
            if (v & 0x80) {                  /* mode word: le uscite tornano a 0 */
                io->ppi_ctrl = v; io->ppi_b = 0;
                portc_update(io, 0x00);
            } else {                         /* bit set/reset sulla porta C */
                uint8_t bit = (uint8_t)(1u << ((v >> 1) & 7));
                portc_update(io, (v & 1) ? (uint8_t)(io->ppi_c | bit) : (uint8_t)(io->ppi_c & ~bit));
            }
        }
        break;
    case 2: /* 8251 */
        if (port & 1) {
            if (io->usart_expect_mode) { io->usart_mode = v; io->usart_expect_mode = false; io->usart_mode_seq++; }
            else { io->usart_cmd = v; if (v & 0x40) { io->usart_expect_mode = true; io->usart_cmd = 0; } /* reset interno */ }
        } else usart_put(io, v);
        break;
    default:
        io->mbox[port & 3] = v;
        if (io->mbox_write) io->mbox_write(io->ctx, port & 3, v);
        break;
    }
}
