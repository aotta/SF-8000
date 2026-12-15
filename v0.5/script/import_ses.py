"""Importa le piste di una sessione Freerouting (.ses) nel kicad_pcb."""
import sys, re, uuid
sys.path.insert(0, '/home/claude/gen')
from sexp import parse, dump, find, Atom, q

def tok(text):
    return re.findall(r'\(|\)|"[^"]*"|[^\s()]+', text)

def parse_ses(path):
    t = tok(open(path, encoding='utf8').read())
    i = t.index('network_out')
    res = 10.0
    m = re.search(r'\(routes\s*\(resolution um (\d+)\)', open(path).read())
    if m: res = float(m.group(1))
    k = 1000.0 * res          # unità -> mm
    wires, vias = [], []
    net = None; depth = 0; j = i + 1
    stack = []
    while j < len(t):
        x = t[j]
        if x == '(':
            stack.append(t[j + 1]); j += 1
            kw = t[j]
            if kw == 'net':
                net = t[j + 1].strip('"')
            elif kw == 'path':
                layer = t[j + 1]; w = float(t[j + 2]) / k
                pts = []; j += 3
                while t[j] != ')':
                    pts.append(float(t[j]) / k); j += 1
                stack.pop()
                xy = [(pts[n], -pts[n + 1]) for n in range(0, len(pts), 2)]
                wires.append((net, layer, w, xy))
            elif kw == 'via':
                name = t[j + 1].strip('"'); vx = float(t[j + 2]) / k; vy = -float(t[j + 3]) / k
                vias.append((net, name, vx, vy))
        elif x == ')':
            if not stack: break
            stack.pop()
        j += 1
    return wires, vias

def apply(pcb_in, ses, pcb_out):
    root = parse(open(pcb_in, encoding='utf8').read())
    wires, vias = parse_ses(ses)
    U = lambda: [Atom('uuid'), q(str(uuid.uuid4()))]
    n = 0
    for net, layer, w, xy in wires:
        for a, b in zip(xy, xy[1:]):
            if a == b: continue
            root.append([Atom('segment'), [Atom('start'), round(a[0], 4), round(a[1], 4)],
                         [Atom('end'), round(b[0], 4), round(b[1], 4)], [Atom('width'), round(w, 4)],
                         [Atom('layer'), q(layer)], [Atom('net'), q(net)], U()]); n += 1
    for net, name, x, y in vias:
        m = re.search(r'_(\d+):(\d+)_um', name)
        size, drill = (int(m.group(1)) / 1000, int(m.group(2)) / 1000) if m else (0.6, 0.3)
        root.append([Atom('via'), [Atom('at'), round(x, 4), round(y, 4)], [Atom('size'), size], [Atom('drill'), drill],
                     [Atom('layers'), q('F.Cu'), q('B.Cu')], [Atom('net'), q(net)], U()])
    open(pcb_out, 'w', encoding='utf8').write(dump(root) + '\n')
    return n, len(vias)

if __name__ == '__main__':
    print(apply(sys.argv[1], sys.argv[2], sys.argv[3]))
