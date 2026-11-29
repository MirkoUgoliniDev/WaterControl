"""Separated two-sided ground pours, with cross-layer isolation exclusions."""
import sys
import pcbnew as p
from route_board import PCB, OUT, CLASSES, classify, isolation, polygon_zone, snapshot, save_board

def rectangle(x0,y0,x1,y1):
    poly=p.SHAPE_POLY_SET();poly.NewOutline()
    for x,y in [(x0,y0),(x1,y0),(x1,y1),(x0,y1)]:poly.Append(p.FromMM(x),p.FromMM(y))
    return poly
def objects(b):
    return list(b.GetTracks())+[pad for f in b.GetFootprints() for pad in f.Pads()]
def copper_shape(o,clearance):
    poly=p.SHAPE_POLY_SET()
    for layer in [p.F_Cu,p.B_Cu]:
        if o.IsOnLayer(layer):
            o.TransformShapeToPolygon(poly,layer,p.FromMM(clearance),p.FromMM(.02),p.ERROR_OUTSIDE)
            break  # Project the full copper outline onto both PCB faces.
    return poly
def exclude_foreign(poly,b,target):
    for o in objects(b):
        distance=isolation(target,classify(o.GetNetname()))
        if distance:poly.BooleanSubtract(copper_shape(o,distance+.12))
def make_planes():
    b=p.LoadBoard(str(OUT/'routed-complete.kicad_pcb')); old=snapshot(b)
    primary=rectangle(11,59,80,98)
    primary.BooleanAdd(rectangle(78,63,90,70))
    # Carry the primary return pour alongside its long feed to the meter.
    for t in b.GetTracks():
        if classify(t.GetNetname())=='Primary12V': primary.BooleanAdd(copper_shape(t,2.5))
    primary.BooleanIntersection(rectangle(11,11,229,99))
    exclude_foreign(primary,b,'Primary12V')
    logic=rectangle(11,11,167,99)
    logic.BooleanAdd(rectangle(167,11,210,23))
    exclude_foreign(logic,b,'LogicPower')
    guard=p.SHAPE_POLY_SET(primary)
    guard.Inflate(p.FromMM(2.12),p.CORNER_STRATEGY_ROUND_ALL_CORNERS,p.FromMM(.02))
    logic.BooleanSubtract(guard)
    for net,poly in [('GND',logic),('GNDPWR',primary)]:
        for layer in [p.F_Cu,p.B_Cu]:
            z=polygon_zone(b,net+'_'+p.LayerName(layer),[(11,11),(12,11),(12,12),(11,12)],net=net,layer=layer)
            # Copy into the zone-owned polygon; SetOutline takes a raw pointer
            # and a temporary Python polygon would be destroyed too early.
            z.Outline().RemoveOutline(0)
            z.Outline().Append(poly)
            print(net,p.LayerName(layer),'polygon count',z.Outline().OutlineCount())
    assert snapshot(b)==old
    save_board(PCB,b)
    print('Four ground zones added; foreign-domain copper projected out on both faces')
def stitch():
    b=p.LoadBoard(str(PCB)); old=snapshot(b); count={}
    for net in ['GND','GNDPWR']:
        safe=[]
        for layer in [p.F_Cu,p.B_Cu]:
            poly=p.SHAPE_POLY_SET()
            for z in b.Zones():
                if not z.GetIsRuleArea() and z.GetNetname()==net and z.IsOnLayer(layer):
                    poly.BooleanAdd(z.GetFilledPolysList(layer))
            poly.Deflate(p.FromMM(.7),p.CORNER_STRATEGY_ROUND_ALL_CORNERS,p.FromMM(.02))
            safe.append(poly)
        added=0
        for y in range(18,98,12):
            for x in range(22,224,16):
                pos=p.VECTOR2I_MM(x,y)
                if all(poly.Contains(pos) for poly in safe):
                    via=p.PCB_VIA(b);via.SetPosition(pos);via.SetWidth(p.FromMM(.8));via.SetDrill(p.FromMM(.4))
                    via.SetViaType(p.VIATYPE_THROUGH);via.SetLayerPair(p.F_Cu,p.B_Cu)
                    via.SetNet(b.FindNet(net));b.Add(via);added+=1
        count[net]=added
    assert snapshot(b)==old
    save_board(PCB,b)
    print('Plane stitching vias:',count)
if __name__=='__main__':
    if sys.argv[1]=='create':make_planes()
    elif sys.argv[1]=='stitch':stitch()
