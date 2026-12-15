/*
 * SF-8000 – emulazione del controller floppy NEC uPD765 (come nell'SF-7000)
 *
 * Modulo portabile: nessuna dipendenza da hardware, nessuna allocazione dinamica.
 * Usato sia dal firmware RP2350 sia dal banco di prova su PC.
 *
 * Modalita' non-DMA (quella usata dall'SF-7000): il trasferimento dei dati avviene
 * byte per byte tramite il registro dati (porta E1h), con RQM/DIO nel registro di
 * stato principale (porta E0h). L'uscita INT e' esposta tramite fdc_int() e va
 * collegata al bit PA0 dell'8255.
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

/* Bit del registro di stato principale (MSR) */
#define MSR_D0B 0x01
#define MSR_D1B 0x02
#define MSR_D2B 0x04
#define MSR_D3B 0x08
#define MSR_CB  0x10   /* controller busy */
#define MSR_EXM 0x20   /* execution mode (non-DMA) */
#define MSR_DIO 0x40   /* 1 = FDC -> CPU */
#define MSR_RQM 0x80   /* request for master */

/* FDC_BUSY: comando ricevuto e non ancora avviato (solo con defer_cmd): MSR = CB, senza RQM */
typedef enum { FDC_IDLE, FDC_CMD, FDC_EXEC_READ, FDC_EXEC_WRITE, FDC_EXEC_FORMAT, FDC_RESULT, FDC_BUSY } fdc_phase_t;

typedef struct {
    sf7k_disk_t *disk[FDC_MAX_DRIVES];  /* NULL = nessun disco inserito */
    uint8_t  pcn[FDC_MAX_DRIVES];       /* cilindro attuale della testina */
    uint8_t  int_st0[FDC_MAX_DRIVES];   /* ST0 in attesa per SENSE INTERRUPT STATUS */
    bool     int_pending[FDC_MAX_DRIVES];
    uint8_t  reset_ints;                /* interruzioni "ready change" dopo un reset */

    fdc_phase_t phase;
    uint8_t  cmd[9];
    uint8_t  cmd_len, cmd_pos;
    uint8_t  res[7];
    uint8_t  res_len, res_pos;

    /* stato dell'esecuzione in corso */
    uint8_t  drive, head, c, h, r, n, eot, dtl;
    bool     mt, deleted_cmd;
    uint32_t sec_len;      /* byte per settore trasferiti */
    uint32_t pos;          /* posizione nel settore corrente */
    uint8_t *sec;          /* puntatore al settore corrente nell'immagine */
    bool     tc;           /* Terminal Count ricevuto */
    bool     sec_end;      /* ultimo byte trasferito, il controller "legge il CRC" */
    uint8_t  sec_end_polls;/* letture di stato/INT durante questa finestra */
    uint8_t  fmt_cnt, fmt_sc, fmt_fill, fmt_buf[4], fmt_bpos;
    uint8_t  readid_next;  /* settore "sotto la testina" per READ ID */

    bool     in_reset;     /* pin RESET attivo (PC3 dell'8255) */
    bool     int_line;     /* stato del pin INT */

    /* statistiche / debug */
    uint32_t cmd_count;
    /* Con defer_cmd = true l'avvio del comando (dopo l'ultimo byte) non avviene dentro
       fdc_write_data ma in fdc_service(), chiamata dal core 0: sul bus resta solo un lavoro
       brevissimo. Intanto il controller risulta occupato, come quello vero. */
    bool     defer_cmd;
    volatile bool cmd_pending;
    void   (*log)(const char *msg);   /* opzionale */
} fdc765_t;

void    fdc_init(fdc765_t *f);
void    fdc_set_reset(fdc765_t *f, bool active);  /* pin RESET (livello) */
void    fdc_tc(fdc765_t *f);                       /* impulso Terminal Count */
uint8_t fdc_read_msr(fdc765_t *f);
uint8_t fdc_read_data(fdc765_t *f);
void    fdc_write_data(fdc765_t *f, uint8_t v);
bool    fdc_int(fdc765_t *f);
bool    fdc_motor_needed(const fdc765_t *f);
void    fdc_service(fdc765_t *f);                  /* esegue un comando in attesa (defer_cmd) */

#ifdef __cplusplus
}
#endif

#endif
