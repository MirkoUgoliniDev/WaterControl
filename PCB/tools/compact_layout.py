"""Compact revision requested 2026-09-10; all dimensions in millimetres."""
import math, sys, shutil
import pcbnew as p
import route_board as r

r.OUT=r.ROOT/'compact-2026-09-10'
r.CLASSES['Logic']=(.40,.25,'logic')
r.CLASSES['RS485']=(.40,.25,'bus')
PLACEMENT={
 'H1':(16,16,0),'H2':(154,16,0),'H3':(16,89,0),'H4':(154,89,0),
 'U1':(69,26,-90),'U2':(119,21,180),'U3':(94,40,90),
 'K1':(119,44,90),'K2':(119,61,90),
 'J2':(151,38,90),'J5':(151,53,90),'J4':(151,68,90),'J3':(151,80.5,90),
 'J1':(16,65,-90),'F2':(30,64,0),'C6':(44,80,0),'D4':(42,72,0),
 'C7':(56,72,90),'PS1':(60,74,0),'C8':(73,77,0),'C9':(72,86,0),
 'SW1':(25,16,0),'R6':(40,16,0),'C5':(56,16,0),
 'C1':(95,44.5,0),'C2':(108.5,44.5,0),
 'R2':(90,50,0),'C3':(95,55,0),'R4':(103,50,0),'C4':(108,55,0),
 'U4':(98,67,90),'U5':(111,67,90),
 'R1':(96,85,90),'D1':(101,82,90),'R3':(109,85,90),'D2':(114,82,90),
 'RV1':(127,70,0),'RV2':(127,77,0),'F1':(120,87,0),'LOGO1':(84,86,0),
}

def text(b,s,x,y,size=1,angle=0,layer=p.F_SilkS):
    t=p.PCB_TEXT(b);t.SetText(s);t.SetPosition(p.VECTOR2I_MM(x,y))
    t.SetTextSize(p.VECTOR2I_MM(size,size));t.SetTextThickness(p.FromMM(.15))
    t.SetTextAngle(p.EDA_ANGLE(angle,p.DEGREES_T));t.SetLayer(layer);b.Add(t)

def prepare():
    b=p.LoadBoard(str(r.OUT/'before'/r.PCB.name)); old=r.snapshot(b)
    for t in list(b.GetTracks()):b.RemoveNative(t)
    for i in range(b.GetAreaCount()-1,-1,-1):b.RemoveNative(b.GetArea(i))
    for d in list(b.GetDrawings()):b.RemoveNative(d)
    for f in b.GetFootprints():
        x,y,a=PLACEMENT[f.GetReference()]
        f.SetOrientationDegrees(a);f.SetPosition(p.VECTOR2I_MM(x,y))
        f.Value().SetVisible(False)
        ref=f.Reference();ref.SetTextAngle(p.EDA_ANGLE(0,p.DEGREES_T))
        ref.SetTextSize(p.VECTOR2I_MM(.9,.9));ref.SetTextThickness(p.FromMM(.15))
        if f.GetReference()=='LOGO1':ref.SetVisible(False);continue
        box=f.GetBoundingBox(False,False)
        ref.SetPosition(p.VECTOR2I(box.GetCenter().x,box.GetTop()-p.FromMM(1)))
        overrides={'R4':(108.08,52.25),'F1':(131.25,93.3),'D4':(36.5,72),'C2':(114.7,44.5),'C7':(56,64.6)}
        if f.GetReference() in overrides:ref.SetPosition(p.VECTOR2I_MM(*overrides[f.GetReference()]))
    points=[(10,10),(160,10),(160,95),(10,95)]
    for a,c in zip(points,points[1:]+points[:1]):
        edge=p.PCB_SHAPE(b);edge.SetShape(p.SHAPE_T_SEGMENT);edge.SetLayer(p.Edge_Cuts)
        edge.SetStart(p.VECTOR2I_MM(*a));edge.SetEnd(p.VECTOR2I_MM(*c));edge.SetWidth(p.FromMM(.05));b.Add(edge)
    # Board-only NPTH; diameter explicitly requested as 8-9 mm by the user.
    hole=p.FOOTPRINT(b);hole.SetReference('H5');hole.SetValue('Antenna_passante_D8.5')
    hole.SetFPID(p.LIB_ID('WaterControl','Antenna_Bulkhead_D8.5'))
    hole.SetAttributes(p.FP_BOARD_ONLY|p.FP_EXCLUDE_FROM_BOM|p.FP_EXCLUDE_FROM_POS_FILES)
    hole.SetPosition(p.VECTOR2I_MM(82,38));hole.Reference().SetVisible(False);hole.Value().SetVisible(False)
    pad=p.PAD(hole);pad.SetAttribute(p.PAD_ATTRIB_NPTH);pad.SetShape(p.PAD_SHAPE_CIRCLE)
    pad.SetSize(p.VECTOR2I_MM(8.5,8.5));pad.SetDrillSize(p.VECTOR2I_MM(8.5,8.5))
    pad.SetLayerSet(p.LSET.AllCuMask(2));pad.SetPosition(hole.GetPosition());hole.Add(pad)
    for layer,radius in [(p.F_CrtYd,7),(p.F_SilkS,6.8)]:
        c=p.PCB_SHAPE(hole);c.SetShape(p.SHAPE_T_CIRCLE);c.SetLayer(layer)
        c.SetCenter(hole.GetPosition());c.SetEnd(p.VECTOR2I_MM(82+radius,38));c.SetWidth(p.FromMM(.05 if layer==p.F_CrtYd else .15));hole.Add(c)
    b.Add(hole)
    lib=r.ROOT/'libraries/WaterControl.pretty';lib.mkdir(exist_ok=True)
    p.PCB_IO_KICAD_SEXPR().FootprintSave(str(lib),hole)
    r.polygon_zone(b,'ESP32_no_copper_between_headers',[(11,27.3),(74,27.3),(74,47.5),(11,47.5)],keepout=True)
    r.polygon_zone(b,'Antenna_nut_washer_clearance_D14',[(82+7*math.cos(i*math.pi/32),38+7*math.sin(i*math.pi/32)) for i in range(64)],keepout=True)
    text(b,'ANT 8.5',82,29,1)
    text(b,'WaterControl v0.1',47,91,1.4)
    text(b,'12V IN',19,76,1)
    for s,y in [('CONTATORE',31),('FEEDBACK',49.5),('VALVOLA',64.5),('24VAC IN',78.75)]:text(b,s,158,y,.85,90)
    assert [a for a in r.snapshot(b) if a[0]!='H5']==old
    names=r.rules_project(b)
    r.save_board(r.PCB,b);r.save_board(r.OUT/'prepared.kicad_pcb',b)
    for ext in ['.kicad_pro','.kicad_dru']:shutil.copy2(r.PCB.with_suffix(ext),(r.OUT/'prepared').with_suffix(ext))
    print('150 x 85 mm; 8.5 mm NPTH antenna hole; no pours; netlist unchanged')

def export():
    b=p.LoadBoard(str(r.PCB))
    # SMD escapes cross only the small footprint keepout/pad overlap.
    fp=next(f for f in b.GetFootprints() if f.GetReference()=='U2')
    for pad in fp.Pads():
        if pad.GetNumber() not in ['1','2','3']:continue
        end=p.VECTOR2I(p.FromMM(144),pad.GetPosition().y)
        t=p.PCB_TRACK(b);t.SetStart(pad.GetPosition());t.SetEnd(end);t.SetWidth(p.FromMM(.4));t.SetLayer(p.F_Cu);t.SetNet(pad.GetNet());b.Add(t)
        v=p.PCB_VIA(b);v.SetPosition(end);v.SetWidth(p.FromMM(.8));v.SetDrill(p.FromMM(.4));v.SetViaType(p.VIATYPE_THROUGH);v.SetLayerPair(p.F_Cu,p.B_Cu);v.SetNet(pad.GetNet());b.Add(v)
    r.save_board(r.OUT/'prepared.kicad_pcb',b)
    r.export_dsn(b,[str(n) for n in b.GetNetsByName() if str(n)])
    print('Exported DSN with 0.4 mm signal tracks')

if __name__=='__main__':
    if sys.argv[1]=='prepare':prepare()
    elif sys.argv[1]=='export':export()
    elif sys.argv[1]=='import':r.import_route(sys.argv[2])


