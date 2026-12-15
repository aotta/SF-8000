/*
 * SF-8000 - emulation of the NEC uPD765 floppy controller (as in the SF-7000)
 *
 * Portable module: no hardware dependencies, no dynamic allocation.
 * Used both by the RP2350 firmware and by the PC test bench.
 *
 * Non-DMA mode (the one used by the SF-7000): data is transferred
 * byte by byte through the data register (port E1h), with RQM/DIO in the main
 * status register (port E0h). The INT output is exposed through fdc_int() and must
 * be connected to bit PA0 of the 8255.
 */
#ifndef FDC765_H
#define FDC765_H

#include <stdint.h>
#include <stdbool.h>
#include "sf7k_disk.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FDC_MAX_DRIVES 2

/* Main status register (MSR) bits */
#define MSR_D0B 0x01
#define MSR_D1B 0x02
#define MSR_D2B 0x04
#define MSR_D3B 0x08
#define MSR_CB  0x10   /* controller busy */
#define MSR_EXM 0x20   /* execution mode (non-DMA) */
#define MSR_DIO 0x40   /* 1 = FDC -> CPU */
#define MSR_RQM 0x80   /* request for master */

/* FDC_BUSY: command received but not started yet (only with defer_cmd): MSR = CB, without RQM */
typedef enum { FDC_IDLE, FDC_CMD, FDC_EXEC_READ, FDC_EXEC_WRITE, FDC_EXEC_FORMAT, FDC_RESULT, FDC_BUSY } fdc_phase_t;

typedef struct {
    sf7k_disk_t *disk[FDC_MAX_DRIVES];  /* NULL = no disk inserted */
    uint8_t  pcn[FDC_MAX_DRIVES];       /* current head cylinder */
    uint8_t  int_st0[FDC_MAX_DRIVES];   /* ST0 pending for SENSE INTERRUPT STATUS */
    bool     int_pending[FDC_MAX_DRIVES];
    uint8_t  reset_ints;                /* "ready change" interrupts after a reset */

    fdc_phase_t phase;
    uint8_t  cmd[9];
    uint8_t  cmd_len, cmd_pos;
    uint8_t  res[7];
    uint8_t  res_len, res_pos;

    /* state of the running execution */
    uint8_t  drive, head, c, h, r, n, eot, dtl;
    bool     mt, deleted_cmd;
    uint32_t sec_len;      /* bytes per sector transferred */
    uint32_t pos;          /* position in the current sector */
    uint8_t *sec;          /* pointer to the current sector in the image */
    bool     tc;           /* Terminal Count received */
    bool     sec_end;      /* last byte transferred, the controller is "reading the CRC" */
    uint8_t  sec_end_polls;/* status/INT reads during this window */
    uint8_t  fmt_cnt, fmt_sc, fmt_fill, fmt_buf[4], fmt_bpos;
    uint8_t  readid_next;  /* sector "under the head" for READ ID */

    bool     in_reset;     /* RESET pin active (8255 PC3) */
    bool     int_line;     /* INT pin state */

    /* statistics / debug */
    uint32_t cmd_count;
    /* With defer_cmd = true the command start (after the last byte) does not happen inside
       fdc_write_data but in fdc_service(), called by core 0: only a very short job stays
       on the bus. Meanwhile the controller reports busy, like the real one. */
    bool     defer_cmd;
    volatile bool cmd_pending;
    /* floppy sound: head steps done so far (never reset, read by the buzzer timer)
       and the step rate from SPECIFY (SRT, ms per step) */
    volatile uint32_t step_count;
    volatile uint32_t rw_count;        /* READ/WRITE DATA commands accepted (buzzer = 2) */
    uint8_t  step_ms;
    void   (*log)(const char *msg);   /* optional */
} fdc765_t;

void    fdc_init(fdc765_t *f);
void    fdc_set_reset(fdc765_t *f, bool active);  /* RESET pin (level) */
void    fdc_tc(fdc765_t *f);                       /* Terminal Count pulse */
uint8_t fdc_read_msr(fdc765_t *f);
uint8_t fdc_read_data(fdc765_t *f);
void    fdc_write_data(fdc765_t *f, uint8_t v);
bool    fdc_int(fdc765_t *f);
bool    fdc_motor_needed(const fdc765_t *f);
void    fdc_service(fdc765_t *f);                  /* runs a pending command (defer_cmd) */

#ifdef __cplusplus
}
#endif

#endif
