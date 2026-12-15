/*
 * SF-8000 - disk images for the SF-7000 3" drive
 *
 * Internal format: "raw" .sf7 = consecutive tracks, sectors in ID order (1..spt),
 * 40 tracks x 1 side x 16 sectors x 256 bytes = 163840 bytes.
 * CPC "DSK" images (standard and extended) are converted to raw.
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
    uint8_t *data;          /* SF7K_RAWSIZE bytes */
    uint8_t  tracks, sides, spt;
    uint16_t secsize;
    bool     write_protect;
    uint64_t dirty_tracks;  /* bit i = track i modified (to be written back to SD) */
} sf7k_disk_t;

/* Sets up a raw disk already in memory (buf of SF7K_RAWSIZE bytes). */
void     sf7k_disk_attach_raw(sf7k_disk_t *d, uint8_t *buf, bool wp);

/* Converts a CPC DSK image (standard or extended) to raw into out (SF7K_RAWSIZE).
   Returns 0 if ok, <0 on error. Missing sectors are filled with 0xE5. */
int      sf7k_dsk_to_raw(const uint8_t *dsk, size_t len, uint8_t *out);

/* Pointer to the sector (cylinder c, head h, ID r 1..spt) or NULL if outside the format. */
uint8_t *sf7k_disk_sector(sf7k_disk_t *d, uint8_t c, uint8_t h, uint8_t r);

#ifdef __cplusplus
}
#endif

#endif
