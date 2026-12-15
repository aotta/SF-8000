#include "sf7k_port.h"
#include <string.h>
#include "sf7k_disk.h"

void SF7K_RAMFUNC(sf7k_disk_attach_raw)(sf7k_disk_t *d, uint8_t *buf, bool wp)
{
    d->data = buf;
    d->tracks = SF7K_TRACKS;
    d->sides = SF7K_SIDES;
    d->spt = SF7K_SPT;
    d->secsize = SF7K_SECSIZE;
    d->write_protect = wp;
    d->dirty_tracks = 0;
}

uint8_t *SF7K_RAMFUNC(sf7k_disk_sector)(sf7k_disk_t *d, uint8_t c, uint8_t h, uint8_t r)
{
    if (!d || !d->data) return NULL;
    if (c >= d->tracks || h >= d->sides || r < 1 || r > d->spt) return NULL;
    uint32_t idx = ((uint32_t)c * d->sides + h) * d->spt + (r - 1);
    return d->data + idx * d->secsize;
}

static uint16_t SF7K_RAMFUNC(rd16)(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

int SF7K_RAMFUNC(sf7k_dsk_to_raw)(const uint8_t *dsk, size_t len, uint8_t *out)
{
    if (len < 256) return -1;
    bool ext;
    if (memcmp(dsk, "EXTENDED CPC DSK", 16) == 0) ext = true;
    else if (memcmp(dsk, "MV - CPC", 8) == 0) ext = false;
    else return -2;

    memset(out, 0xE5, SF7K_RAWSIZE);
    uint8_t ntr = dsk[0x30], nsd = dsk[0x31];
    if (nsd < 1) nsd = 1;
    size_t off = 256;
    for (unsigned t = 0; t < (unsigned)ntr * nsd; t++) {
        size_t tsize = ext ? (size_t)dsk[0x34 + t] * 256 : rd16(dsk + 0x32);
        if (tsize == 0) continue;                     /* traccia non formattata */
        if (off + tsize > len) return -3;
        const uint8_t *ti = dsk + off;
        if (memcmp(ti, "Track-Info", 10) != 0) return -4;
        uint8_t tr = ti[0x10], sd = ti[0x11], nsec = ti[0x15];
        size_t data = off + 256;
        for (unsigned s = 0; s < nsec; s++) {
            const uint8_t *sinfo = ti + 0x18 + s * 8;
            uint8_t R = sinfo[2], N = sinfo[3];
            size_t slen = ext ? rd16(sinfo + 6) : (size_t)(128u << ti[0x14]);
            if (data + slen > len) return -5;
            if (tr < SF7K_TRACKS && sd < SF7K_SIDES && R >= 1 && R <= SF7K_SPT && N == 1) {
                size_t dst = (((size_t)tr * SF7K_SIDES + sd) * SF7K_SPT + (R - 1)) * SF7K_SECSIZE;
                memcpy(out + dst, dsk + data, slen < SF7K_SECSIZE ? slen : SF7K_SECSIZE);
            }
            data += slen;
        }
        off += tsize;
    }
    return 0;
}
