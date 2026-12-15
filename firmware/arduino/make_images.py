#!/usr/bin/env python3
"""
Genera SF8000_test/images.h con l'IPL e un'immagine disco, da includere nello sketch.

Uso:  python make_images.py <ipl.bin> <disco.sf7|.sf|.dsk>
Le immagini contengono software Sega: il file generato è solo per uso personale.
"""
import os, sys, struct

def dsk_to_raw(d):
    out = bytearray(b'\xe5' * 163840)
    ext = d.startswith(b'EXTENDED CPC DSK')
    ntr, nsd = d[0x30], max(1, d[0x31])
    off = 256
    for t in range(ntr * nsd):
        tsize = d[0x34 + t] * 256 if ext else struct.unpack_from('<H', d, 0x32)[0]
        if not tsize:
            continue
        ti = d[off:off + 256]
        tr, sd, nsec = ti[0x10], ti[0x11], ti[0x15]
        data = off + 256
        for s in range(nsec):
            si = ti[0x18 + s * 8: 0x20 + s * 8]
            r, n = si[2], si[3]
            slen = struct.unpack_from('<H', si, 6)[0] if ext else 128 << ti[0x14]
            if tr < 40 and sd == 0 and 1 <= r <= 16 and n == 1:
                dst = (tr * 16 + r - 1) * 256
                out[dst:dst + 256] = d[data:data + min(slen, 256)]
            data += slen
        off += tsize
    return bytes(out)

def carray(name, data):
    lines = [f'static const uint8_t {name}[{len(data)}] = {{']
    for i in range(0, len(data), 16):
        lines.append('  ' + ','.join(f'0x{b:02X}' for b in data[i:i + 16]) + ',')
    lines.append('};')
    return '\n'.join(lines)

def main():
    if len(sys.argv) != 3:
        print(__doc__); sys.exit(1)
    ipl = open(sys.argv[1], 'rb').read()
    if len(ipl) != 8192:
        sys.exit('l\'IPL deve essere di 8192 byte')
    d = open(sys.argv[2], 'rb').read()
    if d.startswith(b'EXTENDED CPC DSK') or d.startswith(b'MV - CPC'):
        d = dsk_to_raw(d)
    if len(d) != 163840:
        sys.exit('immagine disco non riconosciuta (attesi 163840 byte o un .dsk)')
    name = os.path.basename(sys.argv[2]).replace('"', "'")
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, 'SF8000_test', 'images.h')
    with open(out, 'w') as f:
        f.write('/* Generato da make_images.py: contiene software Sega, solo per uso personale. */\n')
        f.write('#pragma once\n#include <stdint.h>\n')
        f.write(f'static const char disk_name[] = "{name}";\n')
        f.write(carray('ipl_rom', ipl) + '\n')
        f.write(carray('disk_image', d) + '\n')
    print('scritto', out)

if __name__ == '__main__':
    main()
