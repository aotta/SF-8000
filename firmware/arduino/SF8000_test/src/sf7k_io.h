/*
 * SF-8000 – periferiche I/O dell'SF-7000 emulate
 *
 *   E0h  uPD765  MSR (lettura)
 *   E1h  uPD765  dati
 *   E4h  8255 porta A (ingressi: PA0 INT FDC, PA1 BUSY stampante, PA2 INDEX)
 *   E5h  8255 porta B (dati Centronics)
 *   E6h  8255 porta C (PC0 /INUSE, PC1 /MOTOR, PC2 TC, PC3 RESET FDC,
 *                      PC5 READY, PC6 /ROMSEL (0 = IPL), PC7 /STROBE)
 *   E7h  8255 controllo (mode word / bit set-reset)
 *   E8h  8251 dati
 *   E9h  8251 comando / stato
 *   ECh-EFh  mailbox SF-8000 (menu, cambio disco, ...)
 *
 * Decodifica come sull'SF-7017 (74LS139): A3:A2 selezionano il dispositivo nella
 * finestra E0h-EFh, A1:A0 il registro (mirror inclusi). Le porte fuori da E0h-EFh
 * non vanno pilotate: sf7k_io_read() lo segnala con *drive = false.
 */
#ifndef SF7K_IO_H
#define SF7K_IO_H

#include <stdint.h>
#include <stdbool.h>
#include "fdc765.h"

#ifdef __cplusplus
extern "C" {
#endif

/* bit della porta C dell'8255 dell'SF-7000 usati anche fuori dal modulo */
#define SF7K_PC_ROMSEL 0x40   /* 0 = IPL in 0000-3FFF */
#define SF7K_PC_MOTOR  0x02   /* 0 = motore acceso */

typedef struct {
    /* 8255 */
    uint8_t ppi_ctrl, ppi_b, ppi_c;
    bool    printer_busy;
    /* 8251 */
    bool    usart_expect_mode;
    uint8_t usart_mode, usart_cmd;
    volatile uint8_t usart_mode_seq;               /* +1 a ogni mode word (la piattaforma riconfigura la UART) */
    /* code fra i due core: rx scritta da sf7k_usart_rx, tx letta da sf7k_usart_tx_get
       (un produttore e un consumatore per coda) */
    uint8_t rx_buf[64]; volatile uint8_t rx_head, rx_tail;
    uint8_t tx_buf[64]; volatile uint8_t tx_head, tx_tail;
    /* mailbox */
    uint8_t mbox[4];
    /* uPD765 */
    fdc765_t fdc;
    /* servizi forniti dalla piattaforma */
    uint32_t (*now_us)(void *ctx);                 /* tempo per l'impulso INDEX */
    void     (*usart_tx)(void *ctx, uint8_t b);    /* byte trasmesso dall'8251; NULL = accoda in tx_buf */
    void     (*printer_out)(void *ctx, uint8_t b); /* byte inviato alla Centronics */
    void     (*mbox_write)(void *ctx, uint8_t reg, uint8_t v);
    uint8_t  (*mbox_read)(void *ctx, uint8_t reg);
    void     (*romsel_changed)(void *ctx, bool ipl_mapped);
    void     *ctx;
} sf7k_io_t;

void    sf7k_io_init(sf7k_io_t *io);
uint8_t sf7k_io_read(sf7k_io_t *io, uint8_t port, bool *drive);
void    sf7k_io_write(sf7k_io_t *io, uint8_t port, uint8_t v);
bool    sf7k_ipl_mapped(const sf7k_io_t *io);   /* PC6 = 0 -> IPL in 0000-3FFF */
bool    sf7k_motor_on(const sf7k_io_t *io);     /* PC1 = 0 -> motore acceso */
bool    sf7k_usart_rx(sf7k_io_t *io, uint8_t b);/* byte ricevuto dalla seriale (false = coda piena) */
int     sf7k_usart_tx_get(sf7k_io_t *io);       /* prossimo byte da trasmettere, -1 se nessuno */
bool    sf7k_usart_rx_enabled(const sf7k_io_t *io); /* comando 8251: RxE */
bool    sf7k_usart_rts(const sf7k_io_t *io);    /* comando 8251: RTS */

#ifdef __cplusplus
}
#endif

#endif
