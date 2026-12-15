import sys, math
sys.path.insert(0,'/home/claude/gen')
from sexp import parse, find
def F(n,k):
    r=find(n,k); return r[0] if r else None
def segdist(p,a,b):
    ax,ay=a; bx,by=b; px,py=p
    dx,dy=bx-ax,by-ay; L=dx*dx+dy*dy
    t=0 if L==0 else max(0,min(1,((px-ax)*dx+(py-ay)*dy)/L))
    return math.hypot(px-(ax+t*dx),py-(ay+t*dy))
def segseg(a,b,c,d):
    return min(segdist(a,c,d),segdist(b,c,d),segdist(c,a,b),segdist(d,a,b))
def check(path, clr=0.2):
    r=parse(open(path,encoding='utf8').read())
    pads=[]
    for fp in find(r,'footprint'):
        a=F(fp,'at'); fx,fy=float(a[1]),float(a[2]); th=math.radians(float(a[3]) if len(a)>3 else 0)
        ref=[p for p in find(fp,'property') if p[1]=='Reference'][0][2]
        for pad in find(fp,'pad'):
            n=F(pad,'net'); n=str(n[1]) if n is not None else ''
            pa=F(pad,'at'); px,py=float(pa[1]),float(pa[2])
            bx=fx+px*math.cos(th)+py*math.sin(th); by=fy-px*math.sin(th)+py*math.cos(th)
            sz=F(pad,'size'); w,h=float(sz[1]),float(sz[2])
            prot=(float(pa[3]) if len(pa)>3 else 0)
            if abs((prot%180)-90)<1: w,h=h,w
            lays=' '.join(str(v) for v in F(pad,'layers')[1:])
            L={'F.Cu','B.Cu'} if '*.Cu' in lays else ({'F.Cu'} if 'F.Cu' in lays else ({'B.Cu'} if 'B.Cu' in lays else set()))
            pads.append((n,bx,by,w/2,h/2,L,'%s-%s'%(ref,pad[1]),str(pad[3])))
    segs=[(str(F(s,'net')[1]),(float(F(s,'start')[1]),float(F(s,'start')[2])),(float(F(s,'end')[1]),float(F(s,'end')[2])),float(F(s,'width')[1])/2,str(F(s,'layer')[1])) for s in find(r,'segment')]
    vias=[(str(F(v,'net')[1]),float(F(v,'at')[1]),float(F(v,'at')[2]),float(F(v,'size')[1])/2) for v in find(r,'via')]
    out=[]
    def rectdist(px,py,cx,cy,hw,hh):
        dx=max(abs(px-cx)-hw,0); dy=max(abs(py-cy)-hh,0); return math.hypot(dx,dy)
    for n,a,b,w,l in segs:
        for pn,cx,cy,hw,hh,L,nm,shp in pads:
            if pn==n or l not in L: continue
            if min(abs(cx-a[0]),abs(cx-b[0]))>8 and not (min(a[0],b[0])-3<cx<max(a[0],b[0])+3): continue
            # campiona il segmento
            m=max(2,int(math.hypot(b[0]-a[0],b[1]-a[1])/0.05))
            if shp in ('circle','oval'):
                rr=min(hw,hh); fa=(cx-(hw-rr),cy-(hh-rr)); fb=(cx+(hw-rr),cy+(hh-rr))
                d=segseg(a,b,fa,fb)-rr-w
            else:
                d=min(rectdist(a[0]+(b[0]-a[0])*k/m,a[1]+(b[1]-a[1])*k/m,cx,cy,hw,hh) for k in range(m+1))-w
            if d<clr-0.01: out.append((round(d,3),'pista',n,'piazzola',nm))
        for vn,vx,vy,vr in vias:
            if vn==n: continue
            d=segdist((vx,vy),a,b)-w-vr
            if d<clr-0.01: out.append((round(d,3),'pista',n,'via',vn))
    for i,(n,a,b,w,l) in enumerate(segs):
        for n2,c,d2,w2,l2 in segs[i+1:]:
            if n2==n or l2!=l: continue
            if max(a[0],b[0])+1<min(c[0],d2[0]) or max(c[0],d2[0])+1<min(a[0],b[0]): continue
            if max(a[1],b[1])+1<min(c[1],d2[1]) or max(c[1],d2[1])+1<min(a[1],b[1]): continue
            d=segseg(a,b,c,d2)-w-w2
            if d<clr-0.01: out.append((round(d,3),'pista',n,'pista',n2))
    return out
if __name__=='__main__':
    o=check(sys.argv[1]); print(len(o),'violazioni di distanza'); [print(' ',x) for x in sorted(o)[:30]]
