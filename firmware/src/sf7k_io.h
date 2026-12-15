/*
 * SF-8000 - emulated SF-7000 I/O peripherals
 *
 *   E0h  uPD765  MSR (read)
 *   E1h  uPD765  data
 *   E4h  8255 port A (inputs: PA0 FDC INT, PA1 printer BUSY, PA2 INDEX)
 *   E5h  8255 port B (Centronics data)
 *   E6h  8255 port C (PC0 /INUSE, PC1 /MOTOR, PC2 TC, PC3 FDC RESET,
 *                      PC5 READY, PC6 /ROMSEL (0 = IPL), PC7 /STROBE)
 *   E7h  8255 control (mode word / bit set-reset)
 *   E8h  8251 data
 *   E9h  8251 command / status
 *   ECh-EFh  SF-8000 mailbox (menu, disk change, ...)
 *
 * Decoding as on the SF-7017 (74LS139): A3:A2 select the device in the
 * E0h-EFh window, A1:A0 the register (mirrors included). Ports outside E0h-EFh
 * must not be driven: sf7k_io_read() reports it with *drive = false.
 */
#ifndef SF7K_IO_H
#define SF7K_IO_H

#include <stdint.h>
#include <stdbool.h>
#include "fdc765.h"

#ifdef __cplusplus
extern "C" {
#endif

/* bits of the SF-7000 8255 port C also used outside the module */
#define SF7K_PC_ROMSEL 0x40   /* 0 = IPL in 0000-3FFF */
#define SF7K_PC_MOTOR  0x02   /* 0 = motor on */

typedef struct {
    /* 8255 */
    uint8_t ppi_ctrl, ppi_b, ppi_c;
    bool    printer_busy;
    /* 8251 */
    bool    usart_expect_mode;
    uint8_t usart_mode, usart_cmd;
    volatile uint8_t usart_mode_seq;               /* +1 at every mode word (the platform reconfigures the UART) */
    /* queues between the two cores: rx written by sf7k_usart_rx, tx read by sf7k_usart_tx_get
       (one producer and one consumer per queue) */
    uint8_t rx_buf[64]; volatile uint8_t rx_head, rx_tail;
    uint8_t tx_buf[64]; volatile uint8_t tx_head, tx_tail;
    /* mailbox */
    uint8_t mbox[4];
    /* uPD765 */
    fdc765_t fdc;
    /* services provided by the platform */
    uint32_t (*now_us)(void *ctx);                 /* time for the INDEX pulse */
    void     (*usart_tx)(void *ctx, uint8_t b);    /* byte sent by the 8251; NULL = queue in tx_buf */
    void     (*printer_out)(void *ctx, uint8_t b); /* byte sent to the Centronics port */
    void     (*mbox_write)(void *ctx, uint8_t reg, uint8_t v);
    uint8_t  (*mbox_read)(void *ctx, uint8_t reg);
    void     (*romsel_changed)(void *ctx, bool ipl_mapped);
    void     *ctx;
} sf7k_io_t;

void    sf7k_io_init(sf7k_io_t *io);
uint8_t sf7k_io_read(sf7k_io_t *io, uint8_t port, bool *drive);
void    sf7k_io_write(sf7k_io_t *io, uint8_t port, uint8_t v);
bool    sf7k_ipl_mapped(const sf7k_io_t *io);   /* PC6 = 0 -> IPL in 0000-3FFF */
bool    sf7k_motor_on(const sf7k_io_t *io);     /* PC1 = 0 -> motor on */
bool    sf7k_usart_rx(sf7k_io_t *io, uint8_t b);/* byte received from the serial port (false = queue full) */
int     sf7k_usart_tx_get(sf7k_io_t *io);       /* next byte to send, -1 if none */
bool    sf7k_usart_rx_enabled(const sf7k_io_t *io); /* 8251 command: RxE */
bool    sf7k_usart_rts(const sf7k_io_t *io);    /* 8251 command: RTS */

#ifdef __cplusplus
}
#endif

#endif
