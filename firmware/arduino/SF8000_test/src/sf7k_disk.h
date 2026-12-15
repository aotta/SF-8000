/*
 * SF-8000 – immagini disco per il drive 3" dell'SF-7000
 *
 * Formato interno: "raw" .sf7 = tracce consecutive, settori in ordine di ID (1..spt),
 * 40 tracce x 1 faccia x 16 settori x 256 byte = 163840 byte.
 * Le immagini CPC "DSK" (standard ed extended) vengono convertite in raw.
 */
#ifndef SF7K_DISK_H
#define SF7K_DISK_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SF7K_TRACKS   40
#define SF7K_SIDES    1
#define SF7K_SPT      16
#define SF7K_SECSIZE  256
#define SF7K_RAWSIZE  (SF7K_TRACKS * SF7K_SIDES * SF7K_SPT * SF7K_SECSIZE)

typedef struct {
    uint8_t *data;          /* SF7K_RAWSIZE byte */
    uint8_t  tracks, sides, spt;
    uint16_t secsize;
    bool     write_protect;
    uint64_t dirty_tracks;  /* bit i = traccia i modificata (da riscrivere su SD) */
} sf7k_disk_t;

/* Prepara un disco raw gia' in memoria (buf di SF7K_RAWSIZE byte). */
void     sf7k_disk_attach_raw(sf7k_disk_t *d, uint8_t *buf, bool wp);

/* Converte un'immagine CPC DSK (standard o extended) in raw dentro out (SF7K_RAWSIZE).
   Ritorna 0 se ok, <0 in caso di errore. I settori mancanti vengono riempiti con 0xE5. */
int      sf7k_dsk_to_raw(const uint8_t *dsk, size_t len, uint8_t *out);

/* Puntatore al settore (cilindro c, faccia h, ID r 1..spt) o NULL se fuori formato. */
uint8_t *sf7k_disk_sector(sf7k_disk_t *d, uint8_t c, uint8_t h, uint8_t r);

#ifdef __cplusplus
}
#endif

#endif
