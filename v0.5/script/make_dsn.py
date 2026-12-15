import sys, re, math
sys.path.insert(0,'/home/claude/gen'); sys.path.insert(0,'/home/claude/v05')
from sexp import parse, find
import build_v05 as B
SRC=B.SRC
def F(n,k):
    r=find(n,k); return r[0] if r else None
def block(txt, key):
    i=txt.index('\n  ('+key); d=0
    for j in range(i+1,len(txt)):
        if txt[j]=='(': d+=1
        elif txt[j]==')':
            d-=1
            if d==0: return i+1, j+1
def fmt(v): 
    s=('%.1f'%v).rstrip('0').rstrip('.'); return s
def outline():
    pts=[]; r=B.RAD; k=0.12   # contorno per il router ristretto di 0,12 mm: rame a >= 0,3 mm dal bordo
    XL,XR,YT,YB=B.XL+k,B.XR-k,B.YT+k,B.YB-k
    def arc(cx,cy,a0,a1):
        for k in range(9):
            a=math.radians(a0+(a1-a0)*k/8); pts.append((cx+r*math.cos(a), cy+r*math.sin(a)))
    # y verso il basso in KiCad; angoli in coordinate KiCad
    arc(XL+r,YT+r,180,270); arc(XR-r,YT+r,270,360); arc(XR-r,YB-r,0,90); arc(XL+r,YB-r,90,180)
    pts.append(pts[0])
    return '(path pcb 0  '+'  '.join('%s %s'%(fmt(x*1000),fmt(-y*1000)) for x,y in pts)+')'
def main(pcbfile, out):
    dsn=open(SRC+'SF-8000.dsn',encoding='utf8').read()
    pcb=parse(open(pcbfile,encoding='utf8').read())
    # boundary
    i=dsn.index('(boundary'); j=dsn.index('(path pcb',i); d=0
    for k in range(j,len(dsn)):
        if dsn[k]=='(': d+=1
        elif dsn[k]==')':
            d-=1
            if d==0: break
    dsn=dsn[:j]+outline()+dsn[k+1:]
    # placement e rete
    comps={}; nets={}
    img={}; cur=None
    for line in open(SRC+'SF-8000.dsn',encoding='utf8').read().split('\n'):
        m=re.match(r'\s*\(component (.+)$',line)
        if m: cur=m.group(1).strip()
        m=re.match(r'\s*\(place (\S+) ',line)
        if m and cur: img[m.group(1)]=cur
    img['J5']=img['J3']; img['J3']='Connector_PinHeader_2.54mm:PinHeader_1x06_P2.54mm_Horizontal'
    for fp in find(pcb,'footprint'):
        lib=str(fp[1]); at=F(fp,'at'); ref=B.ref_of(fp)
        rot=float(at[3]) if len(at)>3 else 0
        side='front' if F(fp,'layer')[1]=='F.Cu' else 'back'
        comps.setdefault(img[ref],[]).append('      (place %s %s %s %s %s)'%(ref,fmt(float(at[1])*1000),fmt(-float(at[2])*1000),side,fmt(rot)))
        cnt={}
        for pad in find(fp,'pad'):
            nm=str(pad[1])
            if nm=='' : continue
            c=cnt.get(nm,0); cnt[nm]=c+1
            pid='%s-%s'%(ref,nm)+('@%d'%c if c else '')
            n=F(pad,'net')
            if n is not None and not str(n[1]).startswith('unconnected'):
                nets.setdefault(str(n[1]),[]).append(pid)
    place='(placement\n'+''.join('    (component %s\n%s\n    )\n'%(l,'\n'.join(v)) for l,v in comps.items())+'  )'
    a,b=block(dsn,'placement'); dsn=dsn[:a]+place+dsn[b:]
    newimg='    (image Connector_PinHeader_2.54mm:PinHeader_1x06_P2.54mm_Horizontal\n'
    newimg+='      (outline (polygon signal 0  -1800 1800  4400 1800  4400 -14500  -1800 -14500))\n'
    for k in range(6):
        newimg+='      (pin %s %d 0 %d)\n'%('Rect[A]Pad_1700.000000x1700.000000_um' if k==0 else 'Oval[A]Pad_1700.000000x1700.000000_um',k+1,-2540*k)
    newimg+='    )\n'
    i=dsn.index('  (library\n')+len('  (library\n'); dsn=dsn[:i]+newimg+dsn[i:]
    def qn(n): return '"%s"'%n if re.search(r'[\s()"{}~]',n) else n
    power={'+3V3','+5V','+5V_MOD','GND'}
    netw='(network\n'+''.join('    (net %s\n      (pins %s)\n    )\n'%(qn(n),' '.join(p)) for n,p in nets.items())
    sig=sorted(n for n in nets if n not in power)
    netw+='    (class kicad_default %s\n      (circuit\n        (use_via "Via[0-1]_600:300_um")\n      )\n      (rule\n        (width 250)\n        (clearance 200)\n      )\n    )\n'%' '.join(qn(n) for n in sig)
    netw+='    (class Power %s\n      (circuit\n        (use_via "Via[0-1]_800:400_um")\n      )\n      (rule\n        (width 600)\n        (clearance 250)\n      )\n    )\n  )'%' '.join(qn(n) for n in sorted(power))
    a,b=block(dsn,'network'); dsn=dsn[:a]+netw+dsn[b:]
    # via vietate nella zona di aggancio del pettine (da y 107,5 mm; margine per il raggio della via)
    vk='    (via_keepout "" (polygon signal 0  %s %s  %s %s  %s %s  %s %s))\n'%(fmt(B.XL*1000),fmt(-107000),fmt(B.XR*1000),fmt(-107000),fmt(B.XR*1000),fmt(-113000),fmt(B.XL*1000),fmt(-113000))
    i=dsn.index('    (keepout'); dsn=dsn[:i]+vk+dsn[i:]
    # fori del guscio: keepout rotondo allargato di 0,15 mm (rame a >= 0,3 mm dal bordo del foro)
    def circ(cx,cy,rr,n=48):
        return '  '.join('%s %s'%(fmt((cx+rr*math.cos(2*math.pi*k/n))*1000),fmt(-(cy+rr*math.sin(2*math.pi*k/n))*1000)) for k in range(n+1))
    for cx in (82.0,135.0):
        pat=re.compile(r'    \(keepout "" \(polygon signal 0  %d[\d.]* -[\d.]+.*?\)\)\n'%(int(cx*1000-500)//1000),re.S)
        m=pat.search(dsn)
        new='    (keepout "" (polygon signal 0  %s))\n'%circ(cx,71.1314,3.175+0.15)
        if m: dsn=dsn[:m.start()]+new+dsn[m.end():]
        else: print('foro non trovato',cx)
    # niente piste tra i pin di J3 e il bordo (sotto il corpo della strip)
    jx=B.MOVES['J3'][0]; jy=B.MOVES['J3'][1]
    ko='    (keepout "" (polygon signal 0  %s %s  %s %s  %s %s  %s %s))\n'%(fmt((jx+0.95)*1000),fmt(-(jy-1.6)*1000),fmt(B.XR*1000),fmt(-(jy-1.6)*1000),fmt(B.XR*1000),fmt(-(jy+12.7+1.6)*1000),fmt((jx+0.95)*1000),fmt(-(jy+12.7+1.6)*1000))
    i=dsn.index('    (keepout'); dsn=dsn[:i]+ko+dsn[i:]
    dsn=dsn.replace('SF-8000.dsn"','SF-8000_v05.dsn"',1)
    open(out,'w',encoding='utf8').write(dsn)
    return nets
if __name__=='__main__':
    n=main(sys.argv[1],sys.argv[2]); print(len(n),'reti')
