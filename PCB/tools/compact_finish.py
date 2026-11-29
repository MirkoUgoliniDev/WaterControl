"""Finish unrouted nets and replace square bends with clearance-checked chamfers."""
import math, heapq, json, sys
from array import array
from collections import defaultdict
import pcbnew as p
import compact_layout as c
import finish_routes as grid
r=c.r
grid.NX,grid.NY=601,341;grid.SIZE=grid.NX*grid.NY
grid.CLASSES=r.CLASSES

def route(b,net,start,end,width,via_cost=80):
    masks=grid.obstacle_masks(b,net,width);vias=grid.obstacle_masks(b,net,.8)
    size=grid.SIZE;nx=grid.NX;ny=grid.NY
    starts=[l*size+grid.index(*start) for l in [0,1] if not masks[l][grid.index(*start)]]
    target=grid.index(*end)
    assert starts,(net,'start obstructed')
    assert any(not masks[l][target] for l in [0,1]),(net,'end obstructed')
    dist=array('d',[float('inf')])*(2*size);prev=array('i',[-1])*(2*size)
    tx,ty=target%nx,target//nx
    def heuristic(i):
        dx=abs(i%nx-tx);dy=abs(i//nx-ty)
        return max(dx,dy)+.41421356*min(dx,dy)
    q=[]
    for s in starts:dist[s]=0;heapq.heappush(q,(heuristic(s%size),0,s))
    while q:
        _,g,s=heapq.heappop(q)
        if g!=dist[s]:continue
        l,i=divmod(s,size)
        if i==target:break
        x,y=i%nx,i//nx
        for dx,dy in [(1,0),(-1,0),(0,1),(0,-1),(1,1),(1,-1),(-1,1),(-1,-1)]:
            xx,yy=x+dx,y+dy
            if not(0<=xx<nx and 0<=yy<ny):continue
            j=yy*nx+xx
            if masks[l][j]:continue
            if dx and dy and (masks[l][y*nx+xx] or masks[l][yy*nx+x]):continue
            ns=l*size+j;ng=g+(1.41421356237 if dx and dy else 1)
            if prev[s]>=0 and prev[s]//size==l:
                pi=prev[s]%size
                if (x-pi%nx,y-pi//nx)!=(dx,dy):ng+=.7
            if ng<dist[ns]:dist[ns]=ng;prev[ns]=s;heapq.heappush(q,(ng+heuristic(j),ng,ns))
        if not vias[0][i] and not vias[1][i]:
            ns=(1-l)*size+i;ng=g+via_cost
            if ng<dist[ns]:dist[ns]=ng;prev[ns]=s;heapq.heappush(q,(ng+heuristic(i),ng,ns))
    else:raise RuntimeError('No route '+net)
    nodes=[]
    while s!=-1:nodes.append(s);s=prev[s]
    nodes.reverse()
    def segment(a,z,layer):
        if a==z:return
        t=p.PCB_TRACK(b);t.SetStart(p.VECTOR2I_MM(*a));t.SetEnd(p.VECTOR2I_MM(*z))
        t.SetWidth(p.FromMM(width));t.SetLayer([p.F_Cu,p.B_Cu][layer]);t.SetNet(b.FindNet(net));b.Add(t)
    def add(a,z):segment(grid.xy(a%size),grid.xy(z%size),a//size)
    anchor=last=nodes[0];direction=None
    segment(start,grid.xy(nodes[0]%size),nodes[0]//size)
    for s in nodes[1:]:
        l,i=divmod(last,size);ll,j=divmod(s,size)
        if l!=ll:
            add(anchor,last)
            v=p.PCB_VIA(b);v.SetPosition(p.VECTOR2I_MM(*grid.xy(i)));v.SetWidth(p.FromMM(.8));v.SetDrill(p.FromMM(.4));v.SetViaType(p.VIATYPE_THROUGH);v.SetLayerPair(p.F_Cu,p.B_Cu);v.SetNet(b.FindNet(net));b.Add(v)
            anchor=s;direction=None
        else:
            nd=(j%nx-i%nx,j//nx-i//nx)
            if direction is not None and nd!=direction:add(anchor,last);anchor=last
            direction=nd
        last=s
    add(anchor,last);segment(grid.xy(last%size),end,last//size)
    print('Routed',net,'cost',round(dist[nodes[-1]]*.25,2),flush=True)

def setup_hole(b):
    h=next(f for f in b.GetFootprints() if f.GetReference()=='H5')
    h.SetFPID(p.LIB_ID('WaterControl','Antenna_Bulkhead_D8.5'))
    lib=r.ROOT/'libraries/WaterControl.pretty';lib.mkdir(exist_ok=True)
    p.PCB_IO_KICAD_SEXPR().FootprintSave(str(lib),h)
    table=r.ROOT/'fp-lib-table';txt=table.read_text()
    if '(name "WaterControl")' not in txt:
        txt=txt.rstrip()[:-1]+'(lib (name "WaterControl")(type "KiCad")(uri "${KIPRJMOD}/WaterControl.pretty")(options "")(descr "Project mechanical footprints"))\n)\n'
        table.write_text(txt)

def finish():
    b=p.LoadBoard(str(r.PCB));old=r.snapshot(b)
    setup_hole(b)
    for t in list(b.GetTracks()):
        if isinstance(t,p.PCB_VIA) and t.GetNetname() in ['/RS485/A+','/RS485/B-'] and t.GetPosition().x==p.FromMM(144):b.RemoveNative(t)
    route(b,'+12V',(151,27.5),(56,72),1)
    route(b,'/RELAY_K1',(58.84,26),(94,40),.4)
    for t in b.GetDrawings():
        if isinstance(t,p.PCB_TEXT) and t.GetText() in ['CONTATORE','FEEDBACK','VALVOLA','24VAC IN']:
            t.SetPosition(p.VECTOR2I(p.FromMM(147),t.GetPosition().y))
    assert r.snapshot(b)==old
    r.save_board(r.PCB,b);r.save_board(r.OUT/'complete-square.kicad_pcb',b)

def corners(b):
    nodes=defaultdict(list)
    for t in b.GetTracks():
        if isinstance(t,p.PCB_VIA):continue
        for e in [t.GetStart(),t.GetEnd()]:nodes[(t.GetNetname(),t.GetLayer(),e.x,e.y)].append(t)
    out=[]
    for (net,layer,x,y),ts in nodes.items():
        if len(ts)!=2:continue
        pos=p.VECTOR2I(x,y);a,z=ts
        if a.GetWidth()!=z.GetWidth():continue
        ends=[t.GetEnd() if t.GetStart()==pos else t.GetStart() for t in ts]
        vectors=[(e.x-x,e.y-y) for e in ends]
        lengths=[math.hypot(*v) for v in vectors]
        if min(lengths)==0:continue
        cosine=sum(u*v for u,v in zip(*vectors))/(lengths[0]*lengths[1])
        if abs(cosine)<1e-4:out.append((net,layer,pos,ts,ends,lengths))
    return out

def chamfer():
    b=p.LoadBoard(str(r.PCB));old=r.snapshot(b);before=corners(b);changed=0;skipped=[];masks={}
    for net,layer,pos,ts,ends,lengths in before:
        # Junctions inside pads or vias are not free-standing trace bends.
        connected=any(a.GetNetname()==net and a.IsOnLayer(layer) and a.HitTest(pos) for f in b.GetFootprints() for a in f.Pads())
        connected|=any(isinstance(t,p.PCB_VIA) and t.GetNetname()==net and t.GetPosition()==pos for t in b.GetTracks())
        if connected:skipped.append((net,p.ToMM(pos.x),p.ToMM(pos.y),'pad/via junction'));continue
        width=ts[0].GetWidth();key=(net,width)
        if key not in masks:masks[key]=grid.obstacle_masks(b,net,p.ToMM(width))
        mask=masks[key][0 if layer==p.F_Cu else 1]
        cut=min(p.FromMM(1.5),min(lengths)*.40)
        for factor in [1,.75,.5,.3,.15]:
            d=cut*factor
            pts=[p.VECTOR2I(round(pos.x+(e.x-pos.x)*d/l),round(pos.y+(e.y-pos.y)*d/l)) for e,l in zip(ends,lengths)]
            mm=[(p.ToMM(e.x),p.ToMM(e.y)) for e in pts]
            n=max(2,math.ceil(math.dist(*mm)/.05))
            if any(mask[grid.index(mm[0][0]+(mm[1][0]-mm[0][0])*i/n,mm[0][1]+(mm[1][1]-mm[0][1])*i/n)] for i in range(n+1)):continue
            for t,e in zip(ts,pts):
                if t.GetStart()==pos:t.SetStart(e)
                else:t.SetEnd(e)
            t=p.PCB_TRACK(b);t.SetStart(pts[0]);t.SetEnd(pts[1]);t.SetLayer(layer);t.SetWidth(width);t.SetNet(ts[0].GetNet());b.Add(t)
            changed+=1;break
        else:skipped.append((net,p.ToMM(pos.x),p.ToMM(pos.y),'clearance'))
    assert old==r.snapshot(b)
    r.save_board(r.PCB,b)
    print(json.dumps({'before':len(before),'chamfered':changed,'remaining':len(corners(b)),'skipped':skipped},indent=2))

if __name__=='__main__':
    if len(sys.argv)>1 and sys.argv[1]=='chamfer':chamfer()
    else:finish()
