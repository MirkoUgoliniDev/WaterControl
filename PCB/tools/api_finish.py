"""Finish the saved manual placement without moving any footprint or pad."""
import sys, json
import pcbnew as p
import route_board as r
r.OUT=r.ROOT/'api-finish-2026-09-10'
r.CLASSES['Logic']=(.4,.25,'logic')
r.CLASSES['RS485']=(.4,.25,'bus')

def prepare():
    b=p.LoadBoard(str(r.OUT/'before'/r.PCB.name))
    old=r.snapshot(b); removed=[]
    for t in list(b.GetTracks()):
        n=t.GetNetname()
        pts=[t.GetStart(),t.GetEnd()]
        xs=[p.ToMM(a.x) for a in pts];ys=[p.ToMM(a.y) for a in pts]
        drop=n in ['/UART_TX','/UART_RX','/RS485/A+','/RS485/B-','/RS485/PE']
        drop |= n in ['+12V','GNDPWR'] and min(xs)<60.1 and max(ys)>56
        drop |= n in ['+5V','GND'] and min(xs)>83 and max(xs)<90 and max(ys)<28
        if drop: removed.append(n);b.RemoveNative(t)
    assert old==r.snapshot(b)
    r.save_board(r.OUT/'prepared.kicad_pcb',b)
    r.export_dsn(b,[str(n) for n in b.GetNetsByName() if str(n)])
    print('Removed affected segments/vias:',len(removed),sorted(set(removed)))

def import_result():
    r.import_route('finished.ses')
    doc=json.loads(r.PRO.read_text())
    exclusions=doc['board']['design_settings']['drc_exclusions']
    doc['board']['design_settings']['drc_exclusions']=[e for e in exclusions if 'npth_inside_courtyard' not in str(e)]
    r.PRO.write_text(json.dumps(doc,indent=2)+'\n')

def uart_escape():
    b=p.LoadBoard(str(r.PCB))
    for net,y in [('/UART_RX',17.23),('/UART_TX',19.77)]:
        t=p.PCB_TRACK(b);t.SetStart(p.VECTOR2I_MM(88,y));t.SetEnd(p.VECTOR2I_MM(85,y))
        t.SetWidth(p.FromMM(.4));t.SetLayer(p.F_Cu);t.SetNet(b.FindNet(net));b.Add(t)
        v=p.PCB_VIA(b);v.SetPosition(p.VECTOR2I_MM(85,y));v.SetWidth(p.FromMM(.8));v.SetDrill(p.FromMM(.4))
        v.SetViaType(p.VIATYPE_THROUGH);v.SetLayerPair(p.F_Cu,p.B_Cu);v.SetNet(b.FindNet(net));b.Add(v)
    r.save_board(r.OUT/'prepared.kicad_pcb',b)
    r.export_dsn(b,[str(n) for n in b.GetNetsByName() if str(n)])

def finish_local():
    import compact_finish as f
    r.OUT=r.ROOT/'api-finish-2026-09-10'
    f.grid.NX,f.grid.NY=561,341;f.grid.SIZE=561*341
    b=p.LoadBoard(str(r.PCB));old=r.snapshot(b)
    for t in list(b.GetTracks()):
        if isinstance(t,p.PCB_VIA):continue
        if t.GetNetname()=='+5V' and t.GetLayer()==p.F_Cu and max(t.GetStart().y,t.GetEnd().y)<p.FromMM(19) and min(t.GetStart().x,t.GetEnd().x)>p.FromMM(81):
            b.RemoveNative(t)
    points=[(88,14.69),(85.9,14.69),(81.9483,18.6417),(81.9483,18.9669)]
    for a,z in zip(points,points[1:]):
        t=p.PCB_TRACK(b);t.SetStart(p.VECTOR2I_MM(*a));t.SetEnd(p.VECTOR2I_MM(*z));t.SetWidth(p.FromMM(1));t.SetLayer(p.F_Cu);t.SetNet(b.FindNet('+5V'));b.Add(t)
    f.route(b,'/UART_TX',(46.14,26),(85,19.77),.4)
    assert old==r.snapshot(b)
    r.save_board(r.PCB,b)
    f.chamfer()

if __name__=='__main__':
    {'prepare':prepare,'import':import_result,'uart':uart_escape,'finish':finish_local}[sys.argv[1]]()
