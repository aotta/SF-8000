import sys
sys.path.insert(0,'/home/claude/gen')
from sexp import parse, dump, find, Atom, q
def F(n,k): r=find(n,k); return r[0] if r else None
def at(n): a=F(n,'at'); return float(a[1]),float(a[2]),(float(a[3]) if len(a)>3 else 0)
def load(p): return parse(open(p,encoding='utf8').read())
def u1_pins(root):
    libs=F(root,'lib_symbols')
    sym=[x for x in find(libs,'symbol') if x[1]=='SF8000:WeAct_RP2350B_Core'][0]
    pins={}
    def walk(n):
        for x in n:
            if isinstance(x,list):
                if x and x[0]=='pin':
                    px,py,_=at(x); nm=F(x,'name')[1]; num=F(x,'number')[1]
                    pins[str(num)]=(px,py,str(nm))
                else: walk(x)
    walk(sym)
    inst=[x for x in find(root,'symbol') if F(x,'lib_id') and F(x,'lib_id')[1]=='SF8000:WeAct_RP2350B_Core'][0]
    sx,sy,rot=at(inst)
    assert rot==0
    return {num:(round(sx+px,2),round(sy-py,2),nm) for num,(px,py,nm) in pins.items()}
def wires(root):
    out=[]
    for w in find(root,'wire'):
        pts=F(w,'pts'); xy=find(pts,'xy')
        out.append(((round(float(xy[0][1]),2),round(float(xy[0][2]),2)),(round(float(xy[1][1]),2),round(float(xy[1][2]),2)),w))
    return out
def labels(root):
    L=[]
    for k in ('global_label','label'):
        for l in find(root,k):
            x,y,r=at(l); L.append(((round(x,2),round(y,2)),l))
    return L
