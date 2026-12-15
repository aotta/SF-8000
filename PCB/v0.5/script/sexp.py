"""Minimal s-expression parser/serializer preserving atom quoting."""
import re

class Atom(str):
    quoted = False

def q(s):
    a = Atom(s); a.quoted = True; return a

def parse(text):
    tok = re.compile(r'\s*(\(|\)|"(?:[^"\\]|\\.)*"|[^\s()"]+)', re.S)
    pos = 0; stack = [[]]
    while True:
        m = tok.match(text, pos)
        if not m:
            break
        t = m.group(1); pos = m.end()
        if t == '(':
            stack.append([])
        elif t == ')':
            l = stack.pop(); stack[-1].append(l)
        elif t.startswith('"'):
            a = Atom(t[1:-1].replace('\\"', '"')); a.quoted = True; stack[-1].append(a)
        else:
            stack[-1].append(Atom(t))
    return stack[0][0]

def fmt_atom(a):
    if isinstance(a, (int, float)):
        return num(a)
    if getattr(a, 'quoted', False):
        return '"' + str(a).replace('"', '\\"') + '"'
    return str(a)

def num(v):
    if isinstance(v, int):
        return str(v)
    s = ('%.4f' % v).rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s

def dump(node, ind=0):
    if not isinstance(node, list):
        return fmt_atom(node)
    parts = [dump(x, ind + 1) for x in node]
    one = '(' + ' '.join(parts) + ')'
    if len(one) < 100 and '\n' not in one:
        return one
    out = '(' + parts[0]
    for p in parts[1:]:
        out += '\n' + '  ' * (ind + 1) + p
    return out + ')'

def find(node, key):
    return [x for x in node if isinstance(x, list) and x and x[0] == key]
