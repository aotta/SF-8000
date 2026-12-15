"""SF-8000 PCB v0.5 dal progetto v0.4.
- pinout nuovo (bus su GPIO 4-8 / 16-31 / 32-39, tutto ciò che è a 5 V su pin che li reggono)
- contorno largo 72,0 mm come la SD-1000
- niente pulsanti; OLED in alto a sinistra, microSD a destra (si inserisce dal bordo destro)
- seriale J3: 1x6 a 90 gradi sul bordo destro, piedinatura FTDI; J5: 2x6 di espansione
- LED con 220 ohm
Scrive kicad_pcb (senza piste) e kicad_sch."""
import sys, re, uuid, math, copy
sys.path.insert(0, '/home/claude/gen')
from sexp import parse, dump, find, Atom, q

SRC = '/mnt/user-data/uploads/FEN/SF-8000/'
OUT = '/home/claude/v05/out/'
KFP = '/home/claude/kfp/'

NEWMAP = {
    'GP0': 'UART_TX', 'GP1': 'UART_RX', 'GP2': 'UART_CTS', 'GP3': 'UART_RTS',
    'GP4': '~{MEMR}', 'GP5': '~{MEMW}', 'GP6': '~{IOR}', 'GP7': '~{IOW}', 'GP8': '~{WREQ}',
    'GP9': 'EXP_GP9', 'GP10': 'EXP_GP10',
    'GP11': 'SD_CD', 'GP12': 'SD_MISO', 'GP13': 'SD_CS', 'GP14': 'SD_SCK', 'GP15': 'SD_MOSI',
    'GP40': 'EXP_GP40', 'GP41': 'EXP_GP41', 'GP42': 'EXP_GP42', 'GP43': 'EXP_GP43',
    'GP44': 'LED_MOTOR', 'GP45': 'LED_DISK', 'GP46': 'I2C_SDA', 'GP47': 'I2C_SCL',
}
for i in range(16): NEWMAP['GP%d' % (16 + i)] = 'A%d' % i
for i in range(8):  NEWMAP['GP%d' % (32 + i)] = 'D%d_M' % i
assert len(NEWMAP) == 48
# J3 della v0.4 diventa J5 (espansione): i suoi pin 5-10 cambiano segnale
RENAME = {'EXP_GP5': 'EXP_GP9', 'EXP_GP45': 'EXP_GP10',
          'UART1_TX': 'EXP_GP40', 'UART1_RX': 'EXP_GP41', 'UART1_CTS': 'EXP_GP42', 'UART1_RTS': 'EXP_GP43'}
# J3 seriale, ordine FTDI visto dall'adattatore: GND CTS VCC TXD RXD RTS
J3_NETS = ['GND', 'UART_RTS', None, 'UART_RX', 'UART_TX', 'UART_CTS']
J3_SILK = ['GND', 'CTS', 'NC', 'TXD', 'RXD', 'RTS']
J5_SILK = ['5V', 'GND', '3V3', 'GND', 'GP9', 'GP10', 'GP40', 'GP41', 'GP42', 'GP43', 'SDA', 'SCL']
REMOVE = ('SW1', 'SW2', 'SW3', 'SW4')

FINGER_CX = 106.2255 + 1.707
XL, XR = FINGER_CX - 35.89, FINGER_CX + 36.11
YT, YB = 20.0, 123.9944
RAD = 2.0
U1X = 105.2
J3X = XR - 4.1            # corpo della strip a filo del bordo, i pin escono di 6 mm
MOVES = {
    'U1': (U1X, 40.95, 0),
    'J2': (XL + (XR - 138.3) - 3.81, 58.2, 90),      # OLED: specchio della v0.4
    'C6': (XL + XR - 137.0, 61.5, 0), 'C7': (XL + XR - 137.0, 64.5, 0),
    'R21': (XL + XR - 141.2, 61.5, 0), 'R22': (XL + XR - 141.2, 64.5, 0),
    'J4': (135.0, 45.6, 90),                          # microSD, apertura sul bordo destro
    'R17': (127.6, 56.4, 0), 'R18': (131.2, 56.4, 0), 'R19': (134.8, 56.4, 0), 'R20': (138.4, 56.4, 0),
    'R25': (127.6, 59.2, 0), 'R26': (131.2, 59.2, 0), 'C4': (134.8, 59.2, 0), 'C5': (138.4, 59.2, 0),
    'J3': (J3X, 23.0, 0),
    'D2': (127.8, 24.2, 0), 'R23': (134.2, 24.2, 180),
    'D3': (127.8, 31.0, 0), 'R24': (134.2, 31.0, 180),
    'J5': (101.0, 70.6, 90),
}

def F(n, k):
    r = find(n, k); return r[0] if r else None
def U(): return q(str(uuid.uuid4()))
def num(v): return float('%.4f' % v)
def prop(fp, name):
    for p in find(fp, 'property'):
        if p[1] == name: return p
def ref_of(fp): return str(prop(fp, 'Reference')[2])

def set_pos(fp, x, y, r):
    at = F(fp, 'at')
    old_r = float(at[3]) if len(at) > 3 else 0.0
    fp[fp.index(at)] = [Atom('at'), num(x), num(y), r] if r else [Atom('at'), num(x), num(y)]
    d = r - old_r
    if d:
        for ch in fp:
            if isinstance(ch, list) and ch and ch[0] in ('pad', 'property', 'fp_text'):
                a = F(ch, 'at')
                if a is None: continue
                ang = (float(a[3]) if len(a) > 3 else 0.0) + d
                ang = ((ang + 180) % 360) - 180
                a[:] = a[:3] + ([num(ang)] if abs(ang) > 1e-6 else [])

def kfp_footprint(lib, name, ref, value, nets):
    """footprint della libreria KiCad 5 convertito nel formato della scheda"""
    m = parse(open(KFP + lib + '.pretty/' + name + '.kicad_mod').read())
    fp = [Atom('footprint'), q(lib + ':' + name), [Atom('layer'), q('F.Cu')], [Atom('uuid'), U()], [Atom('at'), 0, 0]]
    def P(k, v, at, layer, hide=False):
        p = [Atom('property'), q(k), q(v), [Atom('at')] + at, [Atom('layer'), q(layer)]]
        if hide: p.append([Atom('hide'), Atom('yes')])
        p += [[Atom('uuid'), U()], [Atom('effects'), [Atom('font'), [Atom('size'), 1, 1], [Atom('thickness'), 0.15]]]]
        return p
    for t in find(m, 'fp_text'):
        a = [num(float(v)) for v in F(t, 'at')[1:]]
        if t[1] == 'reference': fp.append(P('Reference', ref, a, 'F.Fab'))
        if t[1] == 'value': fp.append(P('Value', value, a, 'F.Fab'))
    fp.append(P('Footprint', lib + ':' + name, [0, 0, 0], 'F.Fab', True))
    for g in find(m, 'fp_line'):
        fp.append([Atom('fp_line'), F(g, 'start'), F(g, 'end'),
                   [Atom('stroke'), [Atom('width'), F(g, 'width')[1]], [Atom('type'), Atom('solid')]],
                   [Atom('layer'), q(str(F(g, 'layer')[1]))], [Atom('uuid'), U()]])
    for p in find(m, 'pad'):
        pad = [Atom('pad'), q(str(p[1])), p[2], p[3], F(p, 'at'), F(p, 'size'), F(p, 'drill'),
               [Atom('layers'), q('*.Cu'), q('*.Mask')], [Atom('remove_unused_layers'), Atom('no')]]
        n = nets.get(str(p[1]))
        if n: pad.append([Atom('net'), q(n)])
        pad.append([Atom('uuid'), U()])
        fp.append(pad)
    return fp

def build_pcb():
    root = parse(open(SRC + 'SF-8000.kicad_pcb', encoding='utf8').read())
    root[:] = [x for x in root if not (isinstance(x, list) and x and x[0] in ('segment', 'via', 'arc'))]
    root[:] = [x for x in root if not (isinstance(x, list) and x and x[0] == 'footprint' and ref_of(x) in REMOVE)]
    tb = F(root, 'title_block'); F(tb, 'rev')[1] = q('0.5'); F(tb, 'date')[1] = q('2026-11-12')
    fps = {ref_of(fp): fp for fp in find(root, 'footprint')}
    prop(fps['J3'], 'Reference')[2] = q('J5'); prop(fps['J3'], 'Value')[2] = q('EXP')
    fps['J5'] = fps.pop('J3')
    j3 = kfp_footprint('Connector_PinHeader_2.54mm', 'PinHeader_1x06_P2.54mm_Horizontal', 'J3', 'SERIALE (FTDI)',
                       {str(i + 1): n for i, n in enumerate(J3_NETS) if n})
    root.insert(root.index(fps['J5']), j3); fps['J3'] = j3
    for ref, fp in fps.items():
        if ref in MOVES: set_pos(fp, *MOVES[ref])
        if ref in ('R23', 'R24'):
            prop(fp, 'Value')[2] = q('220')
            if prop(fp, 'LCSC') is not None: prop(fp, 'LCSC')[2] = q('C17557')   # 220 ohm 0805, Basic
        for pad in find(fp, 'pad'):
            n = F(pad, 'net')
            if ref == 'U1' and str(pad[1]) in NEWMAP:
                if n is None: pad.insert(-1, [Atom('net'), q(NEWMAP[str(pad[1])])])
                else: n[1] = q(NEWMAP[str(pad[1])])
            elif n is not None and str(n[1]) in RENAME:
                n[1] = q(RENAME[str(n[1])])
    # R1-R16 sotto il modulo, una riga per ogni linea dati: serie vicino al GPIO, pull-up accanto
    nets_of = {ref: {str(F(p, 'net')[1]) for p in find(fp, 'pad') if F(p, 'net') is not None} for ref, fp in fps.items()}
    for i in range(8):
        y = 38.6 + 2.15 * (7 - i)
        ser = [r for r, n in nets_of.items() if r.startswith('R') and n == {'D%d' % i, 'D%d_M' % i}][0]
        pul = [r for r, n in nets_of.items() if r.startswith('R') and 'D%d' % i in n and '+5V' in n][0]
        set_pos(fps[ser], U1X + 12.2, y, 0)
        set_pos(fps[pul], U1X + 7.8, y, 0)
    # contorno
    root[:] = [x for x in root if not (isinstance(x, list) and x and x[0] in ('gr_line', 'gr_arc')
                                        and F(x, 'layer')[1] == 'Edge.Cuts')]
    def edge(kind, *pts):
        stroke = [Atom('stroke'), [Atom('width'), 0.1], [Atom('type'), Atom('default')]]
        if kind == 'line':
            a, b = pts
            return [Atom('gr_line'), [Atom('start'), num(a[0]), num(a[1])], [Atom('end'), num(b[0]), num(b[1])],
                    stroke, [Atom('layer'), q('Edge.Cuts')], [Atom('uuid'), U()]]
        s, m, e = pts
        return [Atom('gr_arc'), [Atom('start'), num(s[0]), num(s[1])], [Atom('mid'), num(m[0]), num(m[1])],
                [Atom('end'), num(e[0]), num(e[1])], stroke, [Atom('layer'), q('Edge.Cuts')], [Atom('uuid'), U()]]
    c = RAD * (1 - 1 / math.sqrt(2))
    root.extend([
        edge('line', (XL + RAD, YT), (XR - RAD, YT)),
        edge('arc', (XR - RAD, YT), (XR - c, YT + c), (XR, YT + RAD)),
        edge('line', (XR, YT + RAD), (XR, YB - RAD)),
        edge('arc', (XR, YB - RAD), (XR - c, YB - c), (XR - RAD, YB)),
        edge('line', (XR - RAD, YB), (XL + RAD, YB)),
        edge('arc', (XL + RAD, YB), (XL + c, YB - c), (XL, YB - RAD)),
        edge('line', (XL, YB - RAD), (XL, YT + RAD)),
        edge('arc', (XL, YT + RAD), (XL + c, YT + c), (XL + RAD, YT)),
    ])
    for z in find(root, 'zone'):
        z[:] = [x for x in z if not (isinstance(x, list) and x and x[0] == 'filled_polygon')]
        pts = F(F(z, 'polygon'), 'pts')
        xs = [float(p[1]) for p in find(pts, 'xy')]; ys = [float(p[2]) for p in find(pts, 'xy')]
        nx0, nx1 = (XL, XR) if min(ys) > 100 else (XL - 0.6, XR + 0.6)
        for p in find(pts, 'xy'):
            p[1] = num(nx0 if float(p[1]) < (min(xs) + max(xs)) / 2 else nx1)
    drop = []
    for t in find(root, 'gr_text'):
        s = str(t[1]); at = F(t, 'at')
        if s in ('PREV', 'ACT', 'NEXT', 'RESET') or s.startswith('EXP ') or s.startswith('2/4=GND'):
            drop.append(t)
        if s == 'MOTOR': t[t.index(at)] = [Atom('at'), num(MOVES['D2'][0] + 1.27), num(MOVES['D2'][1] + 3.1), 0]
        if s == 'DISK':  t[t.index(at)] = [Atom('at'), num(MOVES['D3'][0] + 1.27), num(MOVES['D3'][1] + 3.1), 0]
        if s == 'microSD': t[t.index(at)] = [Atom('at'), 140.5, 61.6, 0]
        if s.startswith('OLED'): t[t.index(at)] = [Atom('at'), num(XL + XR - 138.3), 40.0, 90]
        if s.startswith('SF-8000'): t[1] = q('SF-8000  v0.5')
    root[:] = [x for x in root if not any(x is t for t in drop)]
    def silk(s, x, y, rot, just, size=0.8):
        eff = [Atom('effects'), [Atom('font'), [Atom('size'), size, size], [Atom('thickness'), 0.15]]]
        if just: eff.append([Atom('justify'), Atom(just)])
        return [Atom('gr_text'), q(s), [Atom('at'), num(x), num(y), rot], [Atom('layer'), q('F.SilkS')],
                [Atom('uuid'), U()], eff]
    jx, jy, _ = MOVES['J3']
    for i, n in enumerate(J3_SILK):
        root.append(silk(n, jx - 1.3, jy + 2.54 * i, 0, 'right'))
    root.append(silk('FTDI', jx - 1.3, jy - 2.0, 0, 'right', 0.9))
    jx, jy, _ = MOVES['J5']
    for i, n in enumerate(J5_SILK):
        x = jx + 2.54 * (i // 2)
        if (i + 1) % 2: root.append(silk(n, x, jy + 1.35, 90, 'right'))
        else:           root.append(silk(n, x, jy - 2.54 - 1.35, 90, 'left'))
    root.append(silk('J5', jx - 2.3, jy - 1.27, 90, None))
    return root

# ---------------------------------------------------------------- schema
def sym_pins(libsym):
    out = []
    def walk(n):
        for x in n:
            if isinstance(x, list) and x:
                if x[0] == 'pin':
                    a = F(x, 'at'); out.append((str(F(x, 'number')[1]), float(a[1]), float(a[2])))
                else: walk(x)
    walk(libsym); return out

def inst_pin_pos(inst, libsym):
    a = F(inst, 'at'); sx, sy, rot = float(a[1]), float(a[2]), float(a[3]) if len(a) > 3 else 0
    th = math.radians(rot); res = {}
    mir = F(inst, 'mirror')
    for numb, px, py in sym_pins(libsym):
        if mir is not None and mir[1] == 'y': px = -px
        if mir is not None and mir[1] == 'x': py = -py
        rx = px * math.cos(th) - py * math.sin(th); ry = px * math.sin(th) + py * math.cos(th)
        res[numb] = (round(sx + rx, 2), round(sy - ry, 2))
    return res

def build_sch():
    sys.path.insert(0, '/home/claude/v05')
    from schlib import load, u1_pins, wires, labels
    r = load(SRC + 'SF-8000.kicad_sch')
    libs = F(r, 'lib_symbols')
    libsym = {str(x[1]): x for x in find(libs, 'symbol')}
    P = u1_pins(r); W = wires(r); L = labels(r)
    lab = {}
    for p, l in L: lab.setdefault(p, []).append(l)
    adj = {}
    for a, b, w in W: adj.setdefault(a, []).append((b, w)); adj.setdefault(b, []).append((a, w))
    def component(start):
        seen = {start}; st = [start]; ws = []; ls = []
        while st:
            p = st.pop(); ls += lab.get(p, [])
            for q2, w in adj.get(p, []):
                if not any(w is x for x in ws): ws.append(w)
                if q2 not in seen: seen.add(q2); st.append(q2)
        return ws, ls
    near_u1 = set()
    for numb, (x, y, nm) in P.items():
        if nm not in NEWMAP: continue
        ws, ls = component((x, y))
        assert len(ls) == 1, (nm, ls)
        ls[0][1] = q(NEWMAP[nm]); near_u1.add(id(ls[0]))
    for p, l in L:
        if id(l) not in near_u1 and str(l[1]) in RENAME:
            l[1] = q(RENAME[str(l[1])])
    kill = []
    for s in find(r, 'symbol'):
        li = F(s, 'lib_id')
        if li is None: continue
        rfp = [p for p in find(s, 'property') if p[1] == 'Reference'][0]
        rf = str(rfp[2])
        if rf in REMOVE:
            kill.append(s)
            for pos in inst_pin_pos(s, libsym[str(li[1])]).values():
                ws, ls = component(pos)
                kill += ws + ls
        if rf == 'J3':
            rfp[2] = q('J5')
            [p for p in find(s, 'property') if p[1] == 'Value'][0][2] = q('EXP')
            for inst in find(F(s, 'instances'), 'project'):
                F(F(inst, 'path'), 'reference')[1] = q('J5')
        if rf in ('R23', 'R24'):
            [p for p in find(s, 'property') if p[1] == 'Value'][0][2] = q('220')
    r[:] = [x for x in r if not any(x is k for k in kill)]
    # simbolo Conn_01x06 e nuova J3
    c6 = copy.deepcopy(libsym['SF8000:Conn_02x06'])
    c6[1] = q('SF8000:Conn_01x06')
    for p in find(c6, 'property'):
        if p[1] == 'Value': p[2] = q('Conn_01x06')
    subs = find(c6, 'symbol')
    subs[0][1] = q('Conn_01x06_0_1'); subs[1][1] = q('Conn_01x06_1_1')
    rect = F(subs[0], 'rectangle'); F(rect, 'start')[1] = -1.27; F(rect, 'end')[1] = 1.27
    pins = [x for x in subs[1] if isinstance(x, list) and x and x[0] == 'pin']
    for k, pn in enumerate(pins[:6]):
        a = F(pn, 'at'); a[1] = -3.81; a[2] = num(6.35 - 2.54 * k); a[3] = 0
        F(pn, 'name')[1] = q(J3_SILK[k]); F(pn, 'number')[1] = q(str(k + 1))
    subs[1][:] = [x for x in subs[1] if not (isinstance(x, list) and x and x[0] == 'pin')] + pins[:6]
    libs.append(c6)
    j5 = [s for s in find(r, 'symbol') if F(s, 'lib_id') is not None and F(s, 'lib_id')[1] == 'SF8000:Conn_02x06'][0]
    j3 = copy.deepcopy(j5)
    X, Y = 330.2, 187.96
    F(j3, 'lib_id')[1] = q('SF8000:Conn_01x06'); F(j3, 'at')[1] = X; F(j3, 'at')[2] = Y
    F(j3, 'uuid')[1] = U()
    for p in find(j3, 'property'):
        a = F(p, 'at'); a[1] = X; a[2] = Y
        if p[1] == 'Reference': p[2] = q('J3'); a[2] = num(Y - 10.16)
        if p[1] == 'Value': p[2] = q('SERIALE (FTDI)'); a[2] = num(Y + 10.16)
        if p[1] == 'Footprint': p[2] = q('Connector_PinHeader_2.54mm:PinHeader_1x06_P2.54mm_Horizontal')
    j3[:] = [x for x in j3 if not (isinstance(x, list) and x and x[0] == 'pin')]
    ins = j3.index(F(j3, 'instances'))
    for k in range(6):
        j3.insert(ins + k, [Atom('pin'), q(str(k + 1)), [Atom('uuid'), U()]])
    for inst in find(F(j3, 'instances'), 'project'):
        F(F(inst, 'path'), 'reference')[1] = q('J3')
    r.insert(r.index(j5) + 1, j3)
    tmpl = [l for p, l in L if l[0] == 'global_label' and str(l[1]) == 'SD_CD'][0]
    for k, n in enumerate(J3_NETS):
        px, py = num(X - 3.81), num(Y - (6.35 - 2.54 * k))
        if n is None:
            r.append([Atom('no_connect'), [Atom('at'), px, py], [Atom('uuid'), U()]]); continue
        g = copy.deepcopy(tmpl); g[1] = q(n)
        a = F(g, 'at'); a[1] = px; a[2] = py
        if len(a) > 3: a[3] = 180
        else: a.append(180)
        F(g, 'uuid')[1] = U()
        for pr in find(g, 'property'):
            F(pr, 'at')[1] = px; F(pr, 'at')[2] = py
        r.append(g)
    tb = F(r, 'title_block')
    if tb is not None:
        if F(tb, 'rev') is not None: F(tb, 'rev')[1] = q('0.5')
        if F(tb, 'date') is not None: F(tb, 'date')[1] = q('2026-11-12')
    open(OUT + 'SF-8000.kicad_sch', 'w', encoding='utf8').write(dump(r) + '\n')
    return r, c6

if __name__ == '__main__':
    import os
    os.makedirs(OUT, exist_ok=True)
    pcb = build_pcb()
    open(OUT + 'SF-8000.kicad_pcb', 'w', encoding='utf8').write(dump(pcb) + '\n')
    build_sch()
    print('ok')
