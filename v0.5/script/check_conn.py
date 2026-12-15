import sys, math
sys.path.insert(0,'/home/claude/gen')
from sexp import parse, find
def F(n,k):
    r=find(n,k); return r[0] if r else None
def check(path):
    r=parse(open(path,encoding='utf8').read())
    pads=[]  # (net, x, y, r, layers)
    for fp in find(r,'footprint'):
        a=F(fp,'at'); fx,fy=float(a[1]),float(a[2]); th=math.radians(float(a[3]) if len(a)>3 else 0)
        ref=[p for p in find(fp,'property') if p[1]=='Reference'][0][2]
        for pad in find(fp,'pad'):
            n=F(pad,'net')
            if n is None: continue
            pa=F(pad,'at'); px,py=float(pa[1]),float(pa[2])
            bx=fx+px*math.cos(th)+py*math.sin(th); by=fy-px*math.sin(th)+py*math.cos(th)
            sz=F(pad,'size'); rr=min(float(sz[1]),float(sz[2]))/2
            lays=' '.join(str(v) for v in F(pad,'layers')[1:])
            L={'F.Cu','B.Cu'} if '*.Cu' in lays else ({'F.Cu'} if 'F.Cu' in lays else {'B.Cu'})
            pads.append((str(n[1]),bx,by,max(float(sz[1]),float(sz[2]))/2,L,'%s-%s'%(ref,pad[1])))
    items=[]
    for s in find(r,'segment'):
        a=F(s,'start');b=F(s,'end')
        items.append(('seg',str(F(s,'net')[1]),(float(a[1]),float(a[2])),(float(b[1]),float(b[2])),{str(F(s,'layer')[1])},float(F(s,'width')[1])/2))
    for v in find(r,'via'):
        a=F(v,'at'); items.append(('via',str(F(v,'net')[1]),(float(a[1]),float(a[2])),None,{'F.Cu','B.Cu'},float(F(v,'size')[1])/2))
    nets={}
    for p in pads: nets.setdefault(p[0],[]).append(p)
    bad=[]
    for net,pl in nets.items():
        if len(pl)<2 or net in('GND',): continue
        nodes=[('p',p) for p in pl]+[('i',i) for i in items if i[1]==net]
        par=list(range(len(nodes)))
        def fd(x):
            while par[x]!=x: par[x]=par[par[x]]; x=par[x]
            return x
        def pts(n):
            k,o=n
            if k=='p': return [(o[1],o[2])],o[4],o[3]
            if o[0]=='via': return [o[2]],o[4],o[5]
            return [o[2],o[3]],o[4],o[5]
        for i in range(len(nodes)):
            pi,li,ri=pts(nodes[i])
            for j in range(i+1,len(nodes)):
                pj,lj,rj=pts(nodes[j])
                if not (li&lj): continue
                if any(math.hypot(a[0]-b[0],a[1]-b[1])<=max(ri,rj)+0.05 for a in pi for b in pj):
                    par[fd(i)]=fd(j)
        groups={}
        for i,n in enumerate(nodes):
            if n[0]=='p': groups.setdefault(fd(i),[]).append(n[1][5])
        if len(groups)>1: bad.append((net,list(groups.values())))
    return bad
if __name__=='__main__':
    b=check(sys.argv[1]); print(len(b),'reti non completate (GND esclusa: la fa il piano di massa)')
    for x in b: print(' ',x)
