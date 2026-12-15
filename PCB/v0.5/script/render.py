import sys, math
sys.path.insert(0,'/home/claude/gen')
from sexp import parse, find
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Circle, Arc
def F(n,k):
    r=find(n,k); return r[0] if r else None
def render(pcbfile, png, title, show_tracks=True, nets_hl=()):
    r=parse(open(pcbfile,encoding='utf8').read())
    fig,ax=plt.subplots(figsize=(9,12.5))
    for x in r:
        if not isinstance(x,list) or not x: continue
        if x[0]=='gr_line' and F(x,'layer')[1]=='Edge.Cuts':
            s=F(x,'start'); e=F(x,'end'); ax.plot([float(s[1]),float(e[1])],[float(s[2]),float(e[2])],'k-',lw=1.2)
        if x[0]=='gr_arc' and F(x,'layer')[1]=='Edge.Cuts':
            pts=[F(x,k) for k in ('start','mid','end')]; ax.plot([float(p[1]) for p in pts],[float(p[2]) for p in pts],'k-',lw=1.2)
        if x[0]=='gr_circle' and F(x,'layer')[1]=='Edge.Cuts':
            c=F(x,'center'); e=F(x,'end'); rr=math.hypot(float(e[1])-float(c[1]),float(e[2])-float(c[2]))
            ax.add_patch(Circle((float(c[1]),float(c[2])),rr,fill=False,ec='k'))
        if x[0]=='gr_text':
            a=F(x,'at'); lay=F(x,'layer')[1]
            ax.text(float(a[1]),float(a[2]),str(x[1]),fontsize=4.5,rotation=float(a[3]) if len(a)>3 else 0,
                    color='teal' if lay=='F.SilkS' else 'purple',ha='center',va='center')
        if x[0]=='segment' and show_tracks:
            s=F(x,'start'); e=F(x,'end'); w=float(F(x,'width')[1]); lay=F(x,'layer')[1]
            ax.plot([float(s[1]),float(e[1])],[float(s[2]),float(e[2])],'-',color=('#d33' if lay=='F.Cu' else '#36c'),lw=w*2.6,alpha=.75,solid_capstyle='round')
        if x[0]=='via' and show_tracks:
            a=F(x,'at'); ax.add_patch(Circle((float(a[1]),float(a[2])),float(F(x,'size')[1])/2,color='#aa0'))
        if x[0]=='zone':
            pts=find(F(F(x,'polygon'),'pts'),'xy'); xs=[float(p[1]) for p in pts]+[float(pts[0][1])]; ys=[float(p[2]) for p in pts]+[float(pts[0][2])]
            ax.plot(xs,ys,':',color='gray',lw=.6)
        if x[0]=='footprint':
            a=F(x,'at'); fx,fy=float(a[1]),float(a[2]); th=math.radians(float(a[3]) if len(a)>3 else 0)
            ref=[p for p in find(x,'property') if p[1]=='Reference'][0][2]
            xs=[];ys=[]
            for pad in find(x,'pad'):
                pa=F(pad,'at'); px,py=float(pa[1]),float(pa[2])
                bx=fx+px*math.cos(th)+py*math.sin(th); by=fy-px*math.sin(th)+py*math.cos(th)
                sz=F(pad,'size'); w,h=float(sz[1]),float(sz[2])
                prot=(float(pa[3]) if len(pa)>3 else 0)
                if abs((prot%180)-90)<1: w,h=h,w
                lays=' '.join(str(v) for v in F(pad,'layers')[1:])
                col='#c55' if ('F.Cu' in lays or '*.Cu' in lays) else '#55c'
                n=F(pad,'net'); 
                if n is not None and str(n[1]) in nets_hl: col='lime'
                ax.add_patch(Rectangle((bx-w/2,by-h/2),w,h,color=col,alpha=.8))
                xs.append(bx);ys.append(by)
            # courtyard approx
            for g in find(x,'fp_line')+find(x,'fp_rect'):
                if F(g,'layer')[1]!='F.CrtYd': continue
                s=F(g,'start');e=F(g,'end')
                def T(p): 
                    px,py=float(p[1]),float(p[2]); return fx+px*math.cos(th)+py*math.sin(th), fy-px*math.sin(th)+py*math.cos(th)
                (x1,y1),(x2,y2)=T(s),T(e)
                if g[0]=='fp_rect':
                    ax.plot([x1,x2,x2,x1,x1],[y1,y1,y2,y2,y1],'-',color='orange',lw=.5)
                else: ax.plot([x1,x2],[y1,y2],'-',color='orange',lw=.5)
            if xs: ax.text(sum(xs)/len(xs),sum(ys)/len(ys),str(ref),fontsize=5,ha='center',va='center')
    ax.axhline(79,color='m',ls='--',lw=.8); ax.text(145,79,'45 mm',fontsize=6,color='m')
    ax.set_aspect('equal'); ax.invert_yaxis(); ax.set_title(title,fontsize=9)
    ax.set_xlim(68,148); ax.set_ylim(127,17)
    fig.savefig(png,dpi=130,bbox_inches='tight'); plt.close(fig)
if __name__=='__main__':
    render(sys.argv[1],sys.argv[2],sys.argv[3] if len(sys.argv)>3 else '', nets_hl=tuple(sys.argv[4:]))
