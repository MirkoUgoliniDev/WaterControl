"""Conservative two-layer grid search for the remaining RS485 connection.

Obstacles come from KiCad copper polygons, inflated by the routing width and
the same domain clearances as the DRC. KiCad DRC is the final authority.
"""
import math, heapq
from array import array
import pcbnew as p
from route_board import PCB, OUT, classify, isolation, CLASSES, snapshot, save_board

STEP=.25
NX,NY=881,361
SIZE=NX*NY
def index(x,y): return round((y-10)/STEP)*NX+round((x-10)/STEP)
def xy(i): return (10+(i%NX)*STEP,10+(i//NX)*STEP)
def raster(mask,poly):
    for k in range(poly.OutlineCount()):
        outline=poly.COutline(k)
        pts=[((p.ToMM(outline.CPoint(j).x)-10)/STEP,
              (p.ToMM(outline.CPoint(j).y)-10)/STEP) for j in range(outline.PointCount())]
        if len(pts)<3: continue
        lo=max(0,math.floor(min(y for x,y in pts)))
        hi=min(NY-1,math.ceil(max(y for x,y in pts)))
        for y in range(lo,hi+1):
            cuts=[]
            for (ax,ay),(bx,by) in zip(pts,pts[1:]+pts[:1]):
                if min(ay,by)<=y<max(ay,by): cuts.append(ax+(y-ay)*(bx-ax)/(by-ay))
            cuts.sort()
            for a,b in zip(cuts[::2],cuts[1::2]):
                x0=max(0,math.ceil(a)); x1=min(NX-1,math.floor(b))
                if x1>=x0: mask[y*NX+x0:y*NX+x1+1]=b'\1'*(x1-x0+1)
def obstacle_masks(b,net,diameter):
    masks=[bytearray(SIZE),bytearray(SIZE)]
    cls=classify(net)
    objects=list(b.GetTracks())+[a for f in b.GetFootprints() for a in f.Pads()]
    for o in objects:
        if o.GetNetname()==net: continue
        other=classify(o.GetNetname())
        clearance=isolation(cls,other) or max(CLASSES[cls][1],CLASSES[other][1])
        for il,layer in enumerate([p.F_Cu,p.B_Cu]):
            if not o.IsOnLayer(layer): continue
            poly=p.SHAPE_POLY_SET()
            o.TransformShapeToPolygon(poly,layer,p.FromMM(clearance+diameter/2+.06),p.FromMM(.01),p.ERROR_OUTSIDE)
            raster(masks[il],poly)
    zones=list(b.Zones())+[z for f in b.GetFootprints() for z in f.Zones()]
    for z in zones:
        if not z.GetIsRuleArea() or not z.GetDoNotAllowTracks(): continue
        poly=p.SHAPE_POLY_SET(z.Outline())
        poly.Inflate(p.FromMM(diameter/2+.06),p.CORNER_STRATEGY_ROUND_ALL_CORNERS,p.FromMM(.01))
        for il,layer in enumerate([p.F_Cu,p.B_Cu]):
            if z.IsOnLayer(layer): raster(masks[il],poly)
    margin=math.ceil((.5+diameter/2+.06)/STEP)
    for mask in masks:
        for y in range(NY):
            if y<margin or y>=NY-margin: mask[y*NX:(y+1)*NX]=b'\1'*NX
            else:
                mask[y*NX:y*NX+margin]=b'\1'*margin
                mask[(y+1)*NX-margin:(y+1)*NX]=b'\1'*margin
    return masks
def route(b,net,start,end):
    masks=obstacle_masks(b,net,.35); vias=obstacle_masks(b,net,.8)
    si=index(*start)+SIZE; target=index(*end)
    assert not masks[1][si%SIZE], 'Start is obstructed'
    dist=array('d',[float('inf')])*(2*SIZE)
    prev=array('i',[-1])*(2*SIZE)
    dist[si]=0
    tx,ty=target%NX,target//NX
    def heuristic(i):
        dx=abs(i%NX-tx); dy=abs(i//NX-ty)
        return max(dx,dy)+.41421356*min(dx,dy)
    q=[(heuristic(si%SIZE),0,si)]
    while q:
        _,g,s=heapq.heappop(q)
        if g!=dist[s]: continue
        l,i=divmod(s,SIZE)
        if i==target: break
        x,y=i%NX,i//NX
        for dx,dy in [(1,0),(-1,0),(0,1),(0,-1),(1,1),(1,-1),(-1,1),(-1,-1)]:
            xx,yy=x+dx,y+dy
            if not(0<=xx<NX and 0<=yy<NY): continue
            j=yy*NX+xx
            if masks[l][j]: continue
            if dx and dy and (masks[l][y*NX+xx] or masks[l][yy*NX+x]): continue
            ns=l*SIZE+j; ng=g+(1.41421356237 if dx and dy else 1)
            if ng<dist[ns]:
                dist[ns]=ng; prev[ns]=s
                heapq.heappush(q,(ng+heuristic(j),ng,ns))
        if not vias[0][i] and not vias[1][i]:
            ns=(1-l)*SIZE+i; ng=g+80
            if ng<dist[ns]:
                dist[ns]=ng; prev[ns]=s
                heapq.heappush(q,(ng+heuristic(i),ng,ns))
    else: raise RuntimeError('No collision-free route found')
    nodes=[]
    while s!=-1: nodes.append(s); s=prev[s]
    nodes.reverse()
    # Collapse collinear runs into straight and 45 degree KiCad segments.
    def add_segment(a,c):
        if a==c:return
        layer,i=divmod(a,SIZE); _,j=divmod(c,SIZE)
        t=p.PCB_TRACK(b); t.SetStart(p.VECTOR2I_MM(*xy(i))); t.SetEnd(p.VECTOR2I_MM(*xy(j)))
        t.SetWidth(p.FromMM(.35)); t.SetLayer([p.F_Cu,p.B_Cu][layer]);t.SetNet(b.FindNet(net));b.Add(t)
    anchor=nodes[0]; last=nodes[0]; direction=None
    for s in nodes[1:]:
        l,i=divmod(last,SIZE); ll,j=divmod(s,SIZE)
        if l!=ll:
            add_segment(anchor,last)
            v=p.PCB_VIA(b);v.SetPosition(p.VECTOR2I_MM(*xy(i)))
            v.SetWidth(p.FromMM(.8));v.SetDrill(p.FromMM(.4));v.SetViaType(p.VIATYPE_THROUGH)
            v.SetLayerPair(p.F_Cu,p.B_Cu);v.SetNet(b.FindNet(net));b.Add(v)
            anchor=s;direction=None
        else:
            nd=(j%NX-i%NX,j//NX-i//NX)
            if direction is not None and nd!=direction: add_segment(anchor,last);anchor=last
            direction=nd
        last=s
    add_segment(anchor,last)
    print('Routed',net,'grid points',len(nodes),'cost',dist[nodes[-1]]*STEP)

if __name__=='__main__':
    b=p.LoadBoard(str(PCB)); old=snapshot(b)
    route(b,'/RS485/B-',(151,40),(221,39.5))
    remove=[]
    for t in b.GetTracks():
        if t.GetNetname().startswith('unconnected-(H'):remove.append(t)
        elif isinstance(t,p.PCB_VIA) and t.GetNetname()=='/RS485/PE' and t.GetPosition()==p.VECTOR2I_MM(151,45.08):remove.append(t)
    for t in remove:b.Remove(t)
    assert snapshot(b)==old
    save_board(PCB,b)
    save_board(OUT/'routed-complete.kicad_pcb',b)
