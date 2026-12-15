#!/usr/bin/env python3
"""
floader_tool.py - analyses SF-7000 disks made with floader (github.com/fabiodl/floader)
and recovers the BASIC programs they contain.

floader turns a MAME savestate of an SC-3000 (64 KB of RAM, VRAM, CPU registers) into a
bootable SF-7000 disk: BOOT puts the machine back exactly as it was when the state was saved.

Usage:
  python3 floader_tool.py DISK.sf7 [DISK2.sf7 ...]          analyse only
  python3 floader_tool.py --fix DISK.sf7 ...                 also writes DISK_fix.sf7 when the
                                                             BASIC program is in RAM but unlinked
  python3 floader_tool.py --extract DiskBASIC.sf -o OUT.sf7 DISK.sf7 ...
                                                             copies every BASIC program found into
                                                             a copy of your Disk BASIC disk, as
                                                             NAME.BAS files (LOAD "NAME.BAS" / RUN)
  python3 floader_tool.py --list DISK.sf7                    prints the BASIC listing

A folder can be given instead of files: all .sf7/.sf files in it and in its subfolders
are processed.
Needs only Python 3, no extra modules.
"""
import argparse, os, re, sys, zlib

SECT, SPT, TRACKS = 256, 16, 40
DISK_SIZE = SECT * SPT * TRACKS
CLUSTER = 4 * SECT                        # Disk BASIC: 4 sectors per cluster, 160 clusters
DIR_TRACK = 20                            # directory: track 20 sectors 1-12, FAT: sector 13


def off(track, sector):                   # sector numbered from 1
    return (track * SPT + sector - 1) * SECT


def w16(m, a):
    return m[a] | m[a + 1] << 8


# ------------------------------------------------------------------ floader layout
class FloaderDisk:
    def __init__(self, path):
        self.path = path
        self.disk = bytearray(open(path, 'rb').read())
        if len(self.disk) != DISK_SIZE:
            raise ValueError('not a raw SF-7000 image (163840 bytes)')
        boot = self.disk[0:SECT]
        if boot[0:4] != b'SYS:' or boot[0x20:0x26] != bytes.fromhex('CD0800DA0000'):
            raise ValueError('not a floader disk (no "SYS:" loader in track 0)')
        self.name = boot[4:0x20].split(b'\0')[0].decode('latin1').strip()
        # RAM load parameters of the loader: LD DE,0000 / LD BC,sector-track / LD HL,end
        m = re.search(rb'\x11\x00\x00\x01(..)\x21(..)\xCD', bytes(boot[0x40:0xA0]), re.S)
        if not m:
            raise ValueError('not a floader disk')
        sec, trk = m.group(1)[1], m.group(1)[0]
        esec, etrk = m.group(2)[1], m.group(2)[0]
        self.ram_off = off(trk, sec)
        self.ram_len = (off(etrk, esec) + SECT) - self.ram_off      # 0000-FBFF
        # where the patcher is: jp nn at FF8C, or the "clear FC head" variant
        jp = w16(boot, 0x8D)
        self.fc_head = None
        if jp == 0xFFCF:
            self.fc_head = (boot[0xD0], w16(boot, 0xD9))            # value, size
            jp = w16(boot, 0xDE)
        self.patcher = jp
        self.ram = self._state_ram()

    def ramaddr_to_disk(self, a):
        return self.ram_off + a if a < self.ram_len else None

    def _state_ram(self):
        """RAM as it was in the savestate (undoes the loader's tricks)."""
        r = bytearray(0x10000)
        r[0:self.ram_len] = self.disk[self.ram_off:self.ram_off + self.ram_len]
        p = self.patcher
        src, dst, size = w16(r, p + 1), w16(r, p + 4), w16(r, p + 7)
        self.fc_src, self.fc_size = src, size
        if self.fc_head:
            val, n = self.fc_head
            r[0xFC00:0xFC00 + n] = bytes([val]) * n
        r[dst:dst + size] = r[src:src + size]
        r[src:src + size] = bytes(size)
        self.pc, self.sp = w16(r, p + 0x24), w16(r, p + 0x20)
        self.ei = r[p + 0x22] == 0xFB
        r[p:p + 0x2E] = b'\xff' * 0x2E                # the patcher was written over FF bytes
        self.crc_ok = None
        info = self.info_text()
        mm = re.search(r'RAM\s+CRC:\s*([0-9A-F]{8})', info)
        if mm:                                        # byte 7FFF was changed (BASIC checksum)
            want = int(mm.group(1), 16)
            for v in [r[0x7FFF]] + list(range(256)):
                r[0x7FFF] = v
                if zlib.crc32(bytes(r)) == want:
                    self.crc_ok = True
                    break
            else:
                self.crc_ok = False
        return r

    def info_text(self):
        """INFO.TXT written by floader (first file of the directory, if present)."""
        f = read_file(self.disk, 'INFO', '.TXT')
        return f.decode('latin1', 'replace') if f else ''


# ------------------------------------------------------------------ Disk BASIC file system
def dir_entries(disk):
    for s in range(1, 13):
        base = off(DIR_TRACK, s)
        for e in range(16):
            o = base + e * 16
            yield o, disk[o:o + 16]


def fat(disk):
    return off(DIR_TRACK, 13)


def read_file(disk, name, ext):
    want = (name.upper().ljust(8)[:8] + ext.upper()).encode()
    fo = fat(disk)
    for o, e in dir_entries(disk):
        if e[0] in (0, 0xFF):
            continue
        if bytes(e[0:12]).upper() == want:
            c, out = e[12], bytearray()
            for _ in range(160):
                v = disk[fo + c]
                if v >= 0xC1:
                    out += disk[c * CLUSTER:c * CLUSTER + (v - 0xC0) * SECT]
                    return bytes(out)
                if v >= 0xA0:
                    return bytes(out)
                out += disk[c * CLUSTER:(c + 1) * CLUSTER]
                c = v
    return None


def add_file(disk, name, ext, data, ftype=0):
    fo = fat(disk)
    free = [c for c in range(160) if disk[fo + c] == 0xFF]
    need = max(1, (len(data) + CLUSTER - 1) // CLUSTER)
    if len(free) < need:
        raise RuntimeError('disk full')
    slot = next((o for o, e in dir_entries(disk) if e[0] in (0, 0xFF)), None)
    if slot is None:
        raise RuntimeError('directory full')
    cl = free[:need]
    for i, c in enumerate(cl):
        chunk = data[i * CLUSTER:(i + 1) * CLUSTER]
        disk[c * CLUSTER:c * CLUSTER + CLUSTER] = chunk + b'\xff' * (CLUSTER - len(chunk))
        if i + 1 < need:
            disk[fo + c] = cl[i + 1]
        else:
            disk[fo + c] = 0xC0 + max(1, (len(chunk) + SECT - 1) // SECT)
    ent = (name.upper().ljust(8)[:8] + ext.upper()).encode('latin1')
    disk[slot:slot + 16] = ent + bytes([cl[0], ftype, 0, 0])


def used_names(disk):
    return {bytes(e[0:8]).decode('latin1').strip().upper()
            for _, e in dir_entries(disk) if e[0] not in (0, 0xFF)}


# ------------------------------------------------------------------ BASIC program
def chain_at(m, a, limit=0x10000):
    """BASIC lines: [len][line lo][line hi][0][0] len+1 bytes ending with 0D; 00 = end.
    Returns (lines, address after the final 00) or None."""
    lines, last = 0, -1
    while a < limit:
        n = m[a]
        if n == 0:
            return lines, a + 1
        if a + n + 6 > limit:
            return None
        ln = m[a + 1] | m[a + 2] << 8
        if ln <= last or ln > 65529 or m[a + 3] or m[a + 4] or m[a + n + 5] != 0x0D:
            return None
        if 0x0D in m[a + 5:a + n + 5]:
            return None
        last, lines, a = ln, lines + 1, a + n + 6
    return None


def find_programs(m, lo=0x8000, hi=0xFC00):
    found, a = [], lo
    while a < hi:
        r = chain_at(m, a, hi) if m[a] else None
        if r and r[0] >= 2:
            found.append((a, r[1], r[0]))
            a = r[1]
        else:
            a += 1
    return found


def find_basic_pointers(m):
    """Work area words: program start, program end (after the final 00), variables, arrays."""
    best = None
    for p in range(0x8000, 0x9800, 2):
        s, e = w16(m, p), w16(m, p + 2)
        if not (0x8000 <= s < 0xFC00 and s < e <= 0xFC00):
            continue
        r = chain_at(m, s)
        if r and r[1] == e and w16(m, p + 4) >= e and w16(m, p + 6) >= w16(m, p + 4):
            if best is None or p == 0x8160:
                best = (p, s, e, r[0])
    return best


def basic_banner(m):
    i = m.find(b'BASIC', 0, 0x8000)
    if i < 0:
        return None
    a = i
    while a > 0 and 32 <= m[a - 1] < 127:
        a -= 1
    j = m.find(b'SEGA', a, i)
    if j >= 0:
        a = j
    b = i
    while b < 0x8000 and 32 <= m[b] < 127:
        b += 1
    return m[a:b].decode('latin1').strip()


def keyword_table(m):
    """Statement keywords of the BASIC in RAM: 'KEYWORD' followed by its token byte."""
    i = m.find(b'INPUT\x95READ\x96', 0, 0x8000)
    if i < 0:
        return {}
    a = i
    while a > 0 and (m[a - 1] >= 0x80 or 0x20 <= m[a - 1] < 0x7F):
        a -= 1
    toks, cur = {}, b''
    for x in m[a:a + 1500]:
        if x >= 0x80:
            if cur:
                toks.setdefault(x, cur.decode('latin1'))
            cur = b''
        elif 0x20 < x < 0x7F:
            cur += bytes([x])
        else:
            break
    return toks


def listing(m, start, end):
    toks = keyword_table(m)
    out, a = [], start
    while a < end and m[a]:
        n = m[a]
        ln = m[a + 1] | m[a + 2] << 8
        body, s, q = m[a + 5:a + n + 5], '', False
        i = 0
        while i < len(body):
            x = body[i]
            if x == 0x22:
                q = not q
            if x >= 0x80 and not q:
                if x == 0x80 and i + 1 < len(body):          # function: 80 xx
                    s += '{FN%02X}' % body[i + 1]
                    i += 1
                else:
                    s += toks.get(x, '{%02X}' % x)
            else:
                s += chr(x) if 32 <= x < 127 else '{%02X}' % x
            i += 1
        out.append('%d %s' % (ln, s))
        a += n + 6
    return '\n'.join(out)


# ------------------------------------------------------------------ main
STATS = {k: [] for k in ('ok', 'unlinked', 'uncertain', 'running', 'other', 'notfloader')}
OUTDIR = None
FIXED = []
ROOTS = {}                                            # file -> folder given on the command line


def out_path(path):
    rel = os.path.relpath(path, ROOTS.get(path, os.path.dirname(path)))
    out = os.path.join(OUTDIR, rel)
    os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
    return out


def analyse(fd, args):
    m = fd.ram
    print('=' * 70)
    print('%s   [%s]' % (os.path.basename(fd.path), fd.name))
    if fd.crc_ok is True:
        print('  savestate rebuilt, RAM CRC matches INFO.TXT')
    elif fd.crc_ok is False:
        print('  WARNING: RAM CRC does not match INFO.TXT (disk changed or damaged?)')
    ban = basic_banner(m)
    where = 'BASIC' if fd.pc < 0x8000 else 'RAM (program code)'
    print('  resumes at PC=%04X (%s), SP=%04X' % (fd.pc, where, fd.sp))
    if not ban:
        print('  no BASIC in memory: machine-code program, run it as it is (BOOT)')
        STATS['running'].append(fd.path)
        return None
    print('  BASIC in memory: %s' % ban)
    if fd.pc >= 0x8000:
        print('  the program is already running (machine code at %04X): BOOT is enough' % fd.pc)
        STATS['running'].append(fd.path)
        return None
    ptr = find_basic_pointers(m)
    progs = find_programs(m)
    result = None
    if ptr and ptr[3] > 0:
        p, s, e, n = ptr
        print('  OK: BASIC program linked (%d lines, %d bytes at %04X): RUN works' % (n, e - s, s))
        STATS['ok'].append(fd.path)
        result = (s, e)
    else:
        if ptr:
            print('  the BASIC has NO program (start %04X = end): RUN does nothing' % ptr[1])
        else:
            print('  BASIC program pointers not found')
        if progs:
            big = max(progs, key=lambda x: x[1] - x[0])
            print('  but there is an unlinked program in RAM: %d lines, %d bytes at %04X'
                  % (big[2], big[1] - big[0], big[0]))
            result = (big[0], big[1])
            # the known broken savestate: BASIC Level 3 stopped at 6C08 (just after NEW/CLEAR)
            # with an empty program at the standard start 9800h. Anything else may be a game
            # that moved the BASIC area on purpose: it is reported, not changed.
            sure = ptr is not None and ptr[1] == 0x9800 and fd.pc == 0x6C08
            if sure or args.force:
                STATS['unlinked'].append(fd.path)
                if args.fix and ptr:
                    fix_disk(fd, ptr, big)
            else:
                print('  UNCERTAIN: the BASIC area was moved (start %04X, PC=%04X): probably a game'
                      % (ptr[1] if ptr else 0, fd.pc))
                print('  that works as it is. Try BOOT first; not changed (use --force to fix anyway)')
                STATS['uncertain'].append(fd.path)
                result = None
        else:
            print('  no BASIC program anywhere in RAM: probably a machine-code program, try BOOT')
            STATS['other'].append(fd.path)
    if result and args.list:
        print(listing(m, *result))
    return result


def fix_disk(fd, ptr, prog):
    p, s, _, _ = ptr
    a, e, _ = prog
    data = fd.ram[a:e]
    end = s + len(data)
    if not (fd.fc_src >= end or fd.fc_src + fd.fc_size <= s):
        print('  cannot fix: the area is used by the loader')
        return
    d = bytearray(fd.disk)
    for i, v in enumerate(data):
        d[fd.ramaddr_to_disk(s + i)] = v
    for i, v in enumerate((s, end, end + 1, end + 2)):
        o = fd.ramaddr_to_disk(p + 2 * i)
        d[o], d[o + 1] = v & 0xFF, v >> 8
    if OUTDIR:                                        # same name and subfolder, in OUTDIR
        out = out_path(fd.path)
    else:
        out = os.path.splitext(fd.path)[0] + '_fix.sf7'
    if os.path.abspath(out) == os.path.abspath(fd.path):
        print('  cannot fix: OUTDIR is the same folder as the original')
        return
    open(out, 'wb').write(d)
    FIXED.append(out)
    print('  -> written %s: program linked, BOOT then RUN' % out)


def file_name(name, taken):
    base = re.sub(r'[^A-Z0-9]', '', name.upper())[:8] or 'PROG'
    n, i = base, 1
    while n in taken:
        suf = str(i)
        n, i = base[:8 - len(suf)] + suf, i + 1
    taken.add(n)
    return n


def main():
    ap = argparse.ArgumentParser(description='Analyse floader disks and recover their BASIC programs')
    ap.add_argument('disks', nargs='*', default=['.'], help='disk images or folders (default: current folder)')
    ap.add_argument('--fix', action='store_true', help='write DISK_fix.sf7 with the program linked')
    ap.add_argument('--extract', metavar='DISKBASIC', help='Disk BASIC disk to copy the programs to')
    ap.add_argument('-o', '--output', default='floader_programs.sf7')
    ap.add_argument('--list', action='store_true', help='print the BASIC listings')
    ap.add_argument('--force', action='store_true', help='also fix/extract the uncertain disks')
    ap.add_argument('--outdir', help='folder for the fixed disks, with the same names and subfolders '
                    '(default: NAME_fix.sf7 next to each disk)')
    ap.add_argument('--all', action='store_true', help='with --outdir: copy the disks that need no fix '
                    'too, so OUTDIR is a complete copy of the collection')
    args = ap.parse_args()
    global OUTDIR
    OUTDIR = args.outdir

    files = []
    for d in args.disks:
        if os.path.isdir(d):                          # subfolders included
            for root, dirs, names in os.walk(d):
                dirs.sort()
                for f in sorted(names):
                    if f.lower().endswith(('.sf7', '.sf')):
                        fp = os.path.join(root, f)
                        files.append(fp)
                        ROOTS[fp] = d
        elif os.path.exists(d):
            files.append(d)
        else:
            print('%s: not found' % d)
    if not files:
        sys.exit('no .sf7 / .sf disk images found')
    print('%d disk images' % len(files))

    target = None
    if args.extract:
        target = bytearray(open(args.extract, 'rb').read())
        if len(target) != DISK_SIZE:
            sys.exit('the Disk BASIC disk must be a raw 163840-byte image')
        taken = used_names(target)
    added = []
    for f in files:
        try:
            fd = FloaderDisk(f)
        except Exception as e:
            print('=' * 70)
            print('%s: %s' % (os.path.basename(f), e))
            STATS['notfloader'].append(f)
            if args.all and OUTDIR:
                open(out_path(f), 'wb').write(open(f, 'rb').read())
            continue
        n_fixed = len(FIXED)
        r = analyse(fd, args)
        if args.all and OUTDIR and len(FIXED) == n_fixed:
            open(out_path(f), 'wb').write(fd.disk)
        if target is not None and r:
            name = file_name(fd.name or os.path.basename(f), taken)
            try:
                add_file(target, name, '.BAS', bytes(fd.ram[r[0]:r[1]]) + b'\0')
                added.append((name, os.path.basename(f)))
                print('  -> copied to %s as %s.BAS' % (args.output, name))
            except RuntimeError as e:
                print('  -> not copied: %s' % e)
    print('=' * 70)
    print('SUMMARY')
    print('  BASIC program linked, RUN works:          %4d' % len(STATS['ok']))
    print('  BASIC program unlinked (needs --fix):     %4d' % len(STATS['unlinked']))
    print('  BASIC area moved, try BOOT (not changed): %4d' % len(STATS['uncertain']))
    print('  running / machine code, just BOOT:        %4d' % len(STATS['running']))
    print('  no program found, try BOOT:               %4d' % len(STATS['other']))
    print('  not floader disks:                        %4d' % len(STATS['notfloader']))
    if target is not None:
        open(args.output, 'wb').write(target)
        print('=' * 70)
        print('%s: %d programs added. Boot it, then LOAD "NAME.BAS" and RUN.' % (args.output, len(added)))
        for n, f in added:
            print('  %-8s  <- %s' % (n, f))


if __name__ == '__main__':
    main()
