"""Placement and manually planned supply corridor for the refined revision."""
import sys,math,shutil,json
import pcbnew as p
import compact_layout as old
r=old.r;r.OUT=r.ROOT/'refined-2026-09-10'
PLACEMENT=old.PLACEMENT.copy()
for ref in ['U2','U3','K1','K2','J2','J5','J4','J3','R2','R4','C3','C4','C1','C2','U4','U5','R1','R3','D1','D2','RV1','RV2','F1','H2','H4']:
    x,y,a=PLACEMENT[ref];PLACEMENT[ref]=(x-10,y,a)
for ref in ['U3','C1','C2','R2','R4','C3','C4','U4','U5','R1','R3','D1','D2']:
    x,y,a=PLACEMENT[ref];PLACEMENT[ref]=(x,y+4,a)
PLACEMENT.update(H5=(76,78.5,0),LOGO1=(76,90.5,0),PS1=(60,65,90),
                 J1=(16,60,-90),F2=(30,59,0),D4=(42,67,0),C6=(44,75,0),
                 C7=(47,66,0),C8=(73,61,0),C9=(72,68,0))

def wire(b,net,points,width,layer=p.B_Cu,locked=False):
    for a,z in zip(points,points[1:]):
        if a==z:continue
        t=p.PCB_TRACK(b);t.SetStart(p.VECTOR2I_MM(*a));t.SetEnd(p.VECTOR2I_MM(*z))
        t.SetNet(b.FindNet(net));t.SetWidth(p.FromMM(width));t.SetLayer(layer);t.SetLocked(locked);b.Add(t)

def prepare():
    b=p.LoadBoard(str(r.OUT/'before'/r.PCB.name));before=r.snapshot(b)
    for t in list(b.GetTracks()):b.RemoveNative(t)
    for i in range(b.GetAreaCount()-1,-1,-1):b.RemoveNative(b.GetArea(i))
    for t in list(b.GetDrawings()):b.RemoveNative(t)
    for fp in b.GetFootprints():
        ref=fp.GetReference();x,y,a=PLACEMENT[ref];fp.SetOrientationDegrees(a);fp.SetPosition(p.VECTOR2I_MM(x,y))
        fp.Value().SetVisible(False)
        if ref in ['LOGO1','H5']:continue
        field=fp.Reference();field.SetTextAngle(p.EDA_ANGLE(0,p.DEGREES_T));box=fp.GetBoundingBox(False,False)
        field.SetPosition(p.VECTOR2I(box.GetCenter().x,box.GetTop()-p.FromMM(1)))
        overrides={'R4':(98.08,56.25),'F1':(121.25,93.3),'D4':(36.5,67),'C2':(104.7,48.5),'C7':(50,68.8)}
        if ref in overrides:field.SetPosition(p.VECTOR2I_MM(*overrides[ref]))
    outline=[(10,10),(150,10),(150,95),(10,95)]
    for a,z in zip(outline,outline[1:]+outline[:1]):
        e=p.PCB_SHAPE(b);e.SetShape(p.SHAPE_T_SEGMENT);e.SetLayer(p.Edge_Cuts);e.SetStart(p.VECTOR2I_MM(*a));e.SetEnd(p.VECTOR2I_MM(*z));e.SetWidth(p.FromMM(.05));b.Add(e)
    r.polygon_zone(b,'ESP32_no_copper_between_headers',[(11,27.3),(74,27.3),(74,47.5),(11,47.5)],keepout=True)
    r.polygon_zone(b,'Antenna_nut_washer_clearance_D14',[(76+7*math.cos(i*math.pi/32),78.5+7*math.sin(i*math.pi/32)) for i in range(64)],keepout=True)
    # Cable passage under the RF connector of the removable ESP32 daughterboard.
    h=p.FOOTPRINT(b);h.SetReference('H6');h.SetValue('RF_cable_D4')
    h.SetFPID(p.LIB_ID('WaterControl','RF_Cable_Passage_D4'))
    h.SetAttributes(p.FP_BOARD_ONLY|p.FP_EXCLUDE_FROM_BOM|p.FP_EXCLUDE_FROM_POS_FILES)
    h.SetPosition(p.VECTOR2I_MM(65.13,43.44));h.Reference().SetVisible(False);h.Value().SetVisible(False)
    a=p.PAD(h);a.SetAttribute(p.PAD_ATTRIB_NPTH);a.SetShape(p.PAD_SHAPE_CIRCLE)
    a.SetSize(p.VECTOR2I_MM(4,4));a.SetDrillSize(p.VECTOR2I_MM(4,4));a.SetLayerSet(p.LSET.AllCuMask(2));a.SetPosition(h.GetPosition());h.Add(a)
    b.Add(h);p.PCB_IO_KICAD_SEXPR().FootprintSave(str(r.ROOT/'libraries/WaterControl.pretty'),h)
    old.text(b,'ANT 8.5',76,70.65,.85)
    old.text(b,'WaterControl v0.1',35,92,1.1)
    old.text(b,'12V IN',17,71,1)
    for s,y in [('CONTATORE',31),('FEEDBACK',49.5),('VALVOLA',64.5),('24VAC IN',78.75)]:old.text(b,s,137,y,.85,90)
    # Planned parallel supply pair, no perimeter detour, 45-degree bends.
    wire(b,'GNDPWR',[(52,66),(55.25,62.75),(55.25,56),(57.75,53.5),(70.5,53.5),(76,48),(76,34),(80,30),(133,30),(139,24),(141,24)],1,locked=True)
    wire(b,'+12V',[(47,66),(47,68.5),(51,72.5),(54,72.5),(56.75,69.75),(56.75,57.5),(58.75,55.5),(72,55.5),(78.5,49),(78.5,36),(82.5,32),(133,32),(137.5,27.5),(141,27.5)],1,locked=True)
    assert [x for x in r.snapshot(b) if x[0]!='H6']==before
    rules=r.PCB.with_suffix('.kicad_dru')
    text=rules.read_text()
    if 'Intentional RF cable passage' not in text:
        text+='\n# User-requested cable hole under the removable ESP32, not a component collision.\n'
        text+='(rule "Intentional RF cable passage under U1" (condition "(A.memberOfFootprint(\'H6\') && B.memberOfFootprint(\'U1\')) || (A.memberOfFootprint(\'U1\') && B.memberOfFootprint(\'H6\'))") (constraint courtyard_clearance (min -1mm)))\n'
        rules.write_text(text)
    r.save_board(r.PCB,b)
    print('Refined 140 x 85 mm, paired direct supply corridor, moved antenna hole')

def export():
    b=p.LoadBoard(str(r.PCB))
    u=next(fp for fp in b.GetFootprints() if fp.GetReference()=='U2')
    for a in u.Pads():
        if a.GetNumber() not in ['1','2','3']:continue
        y=p.ToMM(a.GetPosition().y)
        wire(b,a.GetNetname(),[(130,y),(133,y)],.4,p.F_Cu)
        v=p.PCB_VIA(b);v.SetPosition(p.VECTOR2I_MM(133,y));v.SetWidth(p.FromMM(.8));v.SetDrill(p.FromMM(.4));v.SetViaType(p.VIATYPE_THROUGH);v.SetLayerPair(p.F_Cu,p.B_Cu);v.SetNet(a.GetNet());b.Add(v)
    r.save_board(r.OUT/'prepared.kicad_pcb',b)
    for ext in ['.kicad_pro','.kicad_dru']:shutil.copy2(r.PCB.with_suffix(ext),(r.OUT/'prepared').with_suffix(ext))
    r.export_dsn(b,[str(n) for n in b.GetNetsByName() if str(n)])
    print('DSN exported; supply rails fixed for signal routing')

if __name__=='__main__':
    if sys.argv[1]=='prepare':prepare()
    elif sys.argv[1]=='export':export()
    elif sys.argv[1]=='import':r.import_route(sys.argv[2])
