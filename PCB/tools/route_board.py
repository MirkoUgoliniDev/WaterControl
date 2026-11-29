"""Prepare and import local Freerouting runs; preserve pad identities and netlist."""
from pathlib import Path
import json, re, sys
import pcbnew as p

ROOT=Path(__file__).resolve().parent.parent
OUT=ROOT/'routing-2026-09-10'
PCB=ROOT/'WaterControl-PCB.kicad_pcb'
PRO=PCB.with_suffix('.kicad_pro')
def save_board(path,board):
    # KiCad SaveBoard can also rewrite project settings belonging to a board
    # loaded from an intermediate filename. Preserve the active project.
    project_bytes=PRO.read_bytes()
    p.SaveBoard(str(path),board)
    PRO.write_bytes(project_bytes)
CLASSES={
 'Logic':(.30,.25,'logic'), 'LogicPower':(1.0,.25,'logic'),
 'Logic3V3':(.50,.25,'logic'), 'Primary12V':(1.0,.35,'primary'),
 'ValvePower':(1.0,.35,'valve'), 'ValveFeedback':(.40,.35,'valve'),
 'RS485':(.35,.25,'bus'), 'Mechanical':(.30,.25,'mechanical'),
}
def classify(n):
    if n.startswith('unconnected-(H'): return 'Mechanical'
    if n in ['+12V','GNDPWR','Net-(J1-Pin_1)','unconnected-(PS1-Remote-Pad4)']: return 'Primary12V'
    if n in ['/Control/APRI','/Control/CHIUDI','/Control/L_FUS','/Control/MOTORE','/Control/N','Net-(J3-Pin_1)']: return 'ValvePower'
    if n.startswith('/Control/') or n in ['Net-(D1-K)','Net-(D2-K)']: return 'ValveFeedback'
    if n.startswith('/RS485/'): return 'RS485'
    if n in ['+5V','GND']: return 'LogicPower'
    if n=='+3V3': return 'Logic3V3'
    return 'Logic'
def isolation(a,b):
    a,b=CLASSES[a][2],CLASSES[b][2]
    if a==b or 'mechanical' in (a,b): return None
    return 1.5 if {a,b}=={'primary','bus'} else 2.0
def snapshot(b):
    return sorted((f.GetReference(),a.GetNumber(),a.GetNetname(),a.m_Uuid.AsString())
                  for f in b.GetFootprints() for a in f.Pads())
def polygon_zone(b,name,points,net=None,layer=None,keepout=False):
    z=p.ZONE(b); z.SetZoneName(name)
    if layer is None: z.SetLayerSet(p.LSET.AllCuMask(2))
    else: z.SetLayer(layer)
    z.SetIsRuleArea(keepout)
    if keepout:
        z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True)
        z.SetDoNotAllowZoneFills(True); z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
    else:
        z.SetNet(b.FindNet(net)); z.SetLocalClearance(p.FromMM(.35))
        z.SetMinThickness(p.FromMM(.25))
        z.SetPadConnection(p.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(p.FromMM(.35))
        z.SetThermalReliefSpokeWidth(p.FromMM(.50))
        z.SetIslandRemovalMode(p.ISLAND_REMOVAL_MODE_ALWAYS)
    poly=z.Outline(); poly.NewOutline()
    for x,y in points: poly.Append(p.FromMM(x),p.FromMM(y))
    b.Add(z)
    return z
def rules_project(b):
    doc=json.loads((OUT/'before'/PRO.name).read_text())
    default=doc['net_settings']['classes'][0].copy()
    default.update(track_width=.3,clearance=.25)
    classes=[default]
    for i,(name,(width,clearance,domain)) in enumerate(CLASSES.items()):
        c=default.copy(); c.update(name=name,priority=i,track_width=width,clearance=clearance,
                                 via_diameter=.8,via_drill=.4)
        classes.append(c)
    names=[str(n) for n in b.GetNetsByName() if str(n)]
    doc['net_settings']['classes']=classes
    doc['net_settings']['netclass_patterns']=[{'netclass':classify(n),'pattern':n} for n in names]
    rules=doc['board']['design_settings']['rules']; rules['min_clearance']=.20
    doc['board']['design_settings']['track_widths']=[0,.3,.35,.4,.5,.8,1,1.5]
    PRO.write_text(json.dumps(doc,indent=2)+'\n')
    dru=['(version 1)','# Layout for 12 V input and 24 VAC valve; not a mains-rated layout.']
    for name,(width,clearance,domain) in CLASSES.items():
        dru.append(f'(rule "{name} track width" (condition "A.NetClass == \'{name}\'") (constraint track_width (min {width}mm) (opt {width}mm)))')
    for i,a in enumerate(CLASSES):
        for bname in list(CLASSES)[i+1:]:
            distance=isolation(a,bname)
            if distance:
                cond=f"(A.NetClass == '{a}' && B.NetClass == '{bname}') || (A.NetClass == '{bname}' && B.NetClass == '{a}')"
                dru.append(f'(rule "Isolation {a} / {bname}" (condition "{cond}") (constraint clearance (min {distance}mm)))')
    PCB.with_suffix('.kicad_dru').write_text('\n'.join(dru)+'\n')
    return names
def prepare():
    current=p.LoadBoard(str(PCB)); assert not list(current.GetTracks()),'Refuse to reset a routed PCB'
    b=p.LoadBoard(str(OUT/'before'/PCB.name)); assert snapshot(b)==snapshot(current)
    names=rules_project(b)
    polygon_zone(b,'ESP32_no_copper_between_headers',[(11,27.3),(74,27.3),(74,47.5),(11,47.5)],keepout=True)
    save_board(PCB,b)
    save_board(OUT/'prepared.kicad_pcb',b)
    export_dsn(b,names)
    print('Prepared isolation rules, widths, keepouts, local DSN')
def export_dsn(b,names):
    assert p.ExportSpecctraDSN(b,str(OUT/'route.dsn'))
    dsn=(OUT/'route.dsn').read_text()
    start=dsn.index('    (class ')
    end=dsn.index('  (wiring',start)
    classes=[]
    for name,(width,clearance,domain) in CLASSES.items():
        members=' '.join(json.dumps(n) for n in names if classify(n)==name)
        classes.append(f'    (class {name} {members}\n      (circuit (use_via "Via[0-1]_600:300_um"))\n      (rule (width {width*1000:g}) (clearance {clearance*1000:g})))')
    for i,a in enumerate(CLASSES):
        for bname in list(CLASSES)[i+1:]:
            distance=isolation(a,bname)
            if distance: classes.append(f'    (class_class (classes {a} {bname}) (rule (clearance {distance*1000:g})))')
    dsn=dsn[:start]+'\n'.join(classes)+'\n  )\n'+dsn[end:]
    # Slightly larger via for fabrication and reliable power interconnects.
    dsn=dsn.replace('Via[0-1]_600:300_um','Via[0-1]_800:400_um')
    dsn=dsn.replace('(circle F.Cu 600)', '(circle F.Cu 800)').replace('(circle B.Cu 600)', '(circle B.Cu 800)')
    (OUT/'route.dsn').write_text(dsn)
def fanout():
    b=p.LoadBoard(str(OUT/'prepared.kicad_pcb'))
    fp=next(f for f in b.GetFootprints() if f.GetReference()=='U2')
    for pad in fp.Pads():
        if pad.GetNumber() not in ['1','2','3']: continue
        end=p.VECTOR2I(p.FromMM(151),pad.GetPosition().y)
        t=p.PCB_TRACK(b); t.SetStart(pad.GetPosition()); t.SetEnd(end)
        t.SetWidth(p.FromMM(.35)); t.SetLayer(p.F_Cu); t.SetNet(pad.GetNet()); b.Add(t)
        v=p.PCB_VIA(b); v.SetPosition(end); v.SetWidth(p.FromMM(.8)); v.SetDrill(p.FromMM(.4))
        v.SetViaType(p.VIATYPE_THROUGH); v.SetLayerPair(p.F_Cu,p.B_Cu); v.SetNet(pad.GetNet()); b.Add(v)
    save_board(OUT/'prepared.kicad_pcb',b)
    export_dsn(b,[str(n) for n in b.GetNetsByName() if str(n)])
    print('Added explicit RS485 pad escapes outside module isolation keepout')
def import_route(ses):
    b=p.LoadBoard(str(OUT/'prepared.kicad_pcb')); old=snapshot(b)
    assert p.ImportSpecctraSES(b,str(OUT/ses))
    assert snapshot(b)==old
    save_board(PCB,b)
    print('Imported',len(list(b.GetTracks())),'tracks/vias; pad nets unchanged')
if __name__=='__main__':
    if sys.argv[1]=='prepare': prepare()
    elif sys.argv[1]=='import': import_route(sys.argv[2])
    elif sys.argv[1]=='fanout': fanout()
    elif sys.argv[1]=='rules': rules_project(p.LoadBoard(str(PCB)))
