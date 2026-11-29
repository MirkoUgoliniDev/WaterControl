"""Stage the TEL 8-2411WI upgrade using pcbnew; never reset unrelated placement."""
from pathlib import Path
import sys, shutil, json, re, hashlib, math
import pcbnew as p
import route_board as r
from netparse import parse,kid,kids,load
ROOT=Path(__file__).resolve().parent.parent
OUT=ROOT/'ps1-upgrade-2026-09-10';STAGE=OUT/'project';BACK=OUT/'before'
FP='WaterControl:Converter_DCDC_TRACO_TEL_8WI_THT'
DATASHEET='https://www.tracopower.com/sites/default/files/products/datasheets/tel8wi_datasheet.pdf'
PINMAP={'1':'16','2':'1','4':'7','5':'8','6':'10','7':'9'}

def blocks(s):
    depth=0;quote=False;escape=False;start=0
    for i,c in enumerate(s):
        if quote:
            if escape:escape=False
            elif c=='\\':escape=True
            elif c=='"':quote=False
        elif c=='"':quote=True
        elif c=='(': 
            depth+=1
            if depth==2:start=i
        elif c==')':
            if depth==2:yield start,i+1,s[start:i+1]
            depth-=1

def config():
    r.PCB=STAGE/'WaterControl-PCB.kicad_pcb';r.PRO=r.PCB.with_suffix('.kicad_pro');r.OUT=OUT
    r.CLASSES['Logic']=(.4,.25,'logic');r.CLASSES['RS485']=(.4,.25,'bus')

def setup():
    assert not BACK.exists(),'Upgrade already staged; do not overwrite backup'
    BACK.mkdir(parents=True);STAGE.mkdir(exist_ok=True)
    files=list(ROOT.glob('*.kicad_sch'))+[ROOT/n for n in ['WaterControl-PCB.kicad_pcb','WaterControl-PCB.kicad_pro','WaterControl-PCB.kicad_dru','libraries/WaterControl_local.kicad_sym','fp-lib-table','sym-lib-table','README.md','CLAUDE.md']]
    for src in files:
        shutil.copy2(src,BACK/src.name);shutil.copy2(src,STAGE/src.name)
    shutil.copytree(ROOT/'libraries/WaterControl.pretty',BACK/'libraries/WaterControl.pretty')
    shutil.copytree(ROOT/'libraries/WaterControl.pretty',STAGE/'libraries/WaterControl.pretty')
    (OUT/'original-hashes.json').write_text(json.dumps({x.name:hashlib.sha256(x.read_bytes()).hexdigest() for x in files},indent=2))
    original=(STAGE/'libraries/WaterControl_local.kicad_sym').read_text()
    symbol=next(t for a,z,t in blocks(original) if parse(t)[0]=='symbol' and parse(t)[1]=='TDN_5-2411WI')
    symbol=symbol.replace('TDN_5-2411WI','TEL_8-2411WI').replace('Converter_DCDC:Converter_DCDC_TRACO_TDN_5-xxxxWI_THT',FP).replace('tdn5wi_datasheet','tel8wi_datasheet')
    symbol=symbol.replace('DC/DC isolato 5 W, 9-36 Vin, 5 V / 1 A, 1600 VDC, DIP 13.2x9.1 mm, Traco TDN 5WI','DC/DC isolato 8 W, 9-36 Vin, 5 V / 1.6 A, 1500 VDC, Traco TEL 8WI')
    symbol=symbol.replace('Converter_DCDC_TRACO_TDN_5*','Converter_DCDC_TRACO_TEL_8WI*')
    symbol=re.sub(r'\(number "([124567])"',lambda m:'(number "'+PINMAP[m[1]]+'"',symbol)
    symbol=symbol.replace('(pin input line','(pin no_connect line').replace('(name "Remote"','(name "NC"')
    (STAGE/'libraries/WaterControl_local.kicad_sym').write_text(original.rstrip()[:-1]+'\n'+symbol+'\n)\n')
    path=STAGE/'Power.kicad_sch';s=path.read_text()
    for a,z,t in reversed(list(blocks(s))):
        n=parse(t)
        if n[0]=='lib_symbols':
            for aa,zz,tt in reversed(list(blocks(t))):
                if parse(tt)[1]=='WaterControl_local:TDN_5-2411WI':
                    t=t[:aa]+symbol.replace('"TEL_8-2411WI"','"WaterControl_local:TEL_8-2411WI"',1)+t[zz:]
        elif n[0]=='symbol':
            props={x[1]:x[2] for x in kids(n,'property')}
            if props.get('Reference')=='PS1':
                t=t.replace('WaterControl_local:TDN_5-2411WI','WaterControl_local:TEL_8-2411WI').replace('TDN 5-2411WI','TEL 8-2411WI').replace('Converter_DCDC:Converter_DCDC_TRACO_TDN_5-xxxxWI_THT',FP).replace('tdn5wi_datasheet','tel8wi_datasheet')
                t=t.replace('9-36 Vin -> 5 V / 1 A isolati 1600 VDC. Remote aperto = acceso','9-36 Vin -> 5 V / 1.6 A, 8 W, isolamento 1500 VDC. Pin 7 e 8 NC. Nessun Remote.')
                t=re.sub(r'\(pin "([124567])"',lambda m:'(pin "'+PINMAP[m[1]]+'"',t)
            elif props.get('Reference')=='F2':
                t=t.replace('Valore da datasheet TDN 5WI (1250 mA slow blow per ingresso 24 V nominale); protegge anche il ramo 12 V del contatore','T 1.25 A mantenuto: ingresso 12 V, PS1 circa 0.81 A a pieno carico (82% tipico); verificare margine con contatore e spunto. Non e il limite di corrente del 5 V.')
        elif n[0]=='text':
            t=t.replace('PS1 DC/DC isolato 1600 VDC','PS1 TEL 8-2411WI isolato 1500 VDC')
            if 'Bilancio 5 V:' in t:
                t=re.sub(r'\(text "[^"]*"','(text "Bilancio 5 V stimato 0,75-0,80 A; PS1 TEL 8-2411WI: 5 V / 1,6 A (8 W). Verificare picchi sul prototipo."',t)
            if 'Con carico > 50 C' in t:
                t=re.sub(r'\(text "[^"]*"','(text "TEL 8WI: derating sopra 70 C (5%/C). Capacita carico max 680 uF. Il circuito valvola 24 VAC resta separato."',t)
        s=s[:a]+t+s[z:]
    path.write_text(s)
    print('Backup and schematic staged; PS1 pin map',PINMAP)

def footprint():
    f=p.FOOTPRINT(None);f.SetFPID(p.LIB_ID('WaterControl',FP.split(':')[1]));f.SetReference('REF**');f.SetValue('TEL 8-2411WI');f.SetAttributes(p.FP_THROUGH_HOLE)
    f.SetLibDescription('Traco TEL 8WI single output, DIP-16 six pins. Top view; conservative 24.1 x 14.0 mm legacy body envelope. Datasheet pin table verified.')
    # Standard DIP numbering in top view: left 1->8, right 16->9.
    for num,xy in {'1':(0,0),'7':(0,15.24),'8':(0,17.78),'9':(10.16,17.78),'10':(10.16,15.24),'16':(10.16,0)}.items():
        a=p.PAD(f);a.SetNumber(num);a.SetAttribute(p.PAD_ATTRIB_PTH);a.SetShape(p.PAD_SHAPE_RECT if num=='1' else p.PAD_SHAPE_CIRCLE)
        a.SetPosition(p.VECTOR2I_MM(*xy));a.SetSize(p.VECTOR2I_MM(1.8,1.8));a.SetDrillSize(p.VECTOR2I_MM(.9,.9));a.SetLayerSet(p.PAD.PTHMask());f.Add(a)
    for layer,width,pts in [(p.F_Fab,.1,[(-1.92,-3.16),(12.08,-3.16),(12.08,20.94),(-1.92,20.94)]),(p.F_SilkS,.12,[(-2.05,-3.29),(12.21,-3.29),(12.21,21.07),(-2.05,21.07)]),(p.F_CrtYd,.05,[(-2.7,-3.95),(12.85,-3.95),(12.85,21.75),(-2.7,21.75)])]:
        for a,z in zip(pts,pts[1:]+pts[:1]):
            line=p.PCB_SHAPE(f);line.SetShape(p.SHAPE_T_SEGMENT);line.SetStart(p.VECTOR2I_MM(*a));line.SetEnd(p.VECTOR2I_MM(*z));line.SetLayer(layer);line.SetWidth(p.FromMM(width));f.Add(line)
    f.Reference().SetPosition(p.VECTOR2I_MM(5.08,-4.8));f.Reference().SetTextSize(p.VECTOR2I_MM(1,1));f.Reference().SetTextThickness(p.FromMM(.15))
    f.Value().SetVisible(False)
    from make_box_step import box_step
    modeldir=STAGE/'libraries/WaterControl.3dshapes';modeldir.mkdir(exist_ok=True)
    modeldir.joinpath('TEL_8WI_envelope.step').write_text(box_step('TEL_8WI_DIMENSIONAL_ENVELOPE',-1.92,-20.94,0,12.08,3.16,8.5))
    model=p.FP_3DMODEL();model.m_Filename='${KIPRJMOD}/WaterControl.3dshapes/TEL_8WI_envelope.step';f.Add3DModel(model)
    p.PCB_IO_KICAD_SEXPR().FootprintSave(str(STAGE/'libraries/WaterControl.pretty'),f)
    return f

def board():
    config();b=p.LoadBoard(str(BACK/'WaterControl-PCB.kicad_pcb'));old=r.snapshot(b)
    comps,nets=load(OUT/'upgraded.net');oldps=next(x for x in b.GetFootprints() if x.GetReference()=='PS1')
    new=footprint();new.SetReference('PS1');new.SetValue('TEL 8-2411WI');new.SetPath(oldps.GetPath());new.SetSheetfile(oldps.GetSheetfile());new.SetSheetname(oldps.GetSheetname())
    new.SetPosition(p.VECTOR2I_MM(46.11,78.58));new.SetOrientationDegrees(90)
    new.Reference().SetPosition(p.VECTOR2I_MM(55,65));new.Reference().SetTextAngle(p.EDA_ANGLE(0,p.DEGREES_T))
    b.RemoveNative(oldps);b.Add(new)
    for fp in b.GetFootprints():
        ref=fp.GetReference()
        positions={'D4':(27,73),'C6':(34,84),'C7':(35,73),'C9':(74,68)}
        if ref in positions:fp.SetPosition(p.VECTOR2I_MM(*positions[ref]))
        if ref in ['PS1','F2']:
            for k,v in comps[ref]['fields'].items():
                if k not in ['Reference','Value','Footprint','Description']:fp.SetField(k,v)
            for field in fp.GetFields():
                if field.GetName() not in ['Reference','Value']:field.SetVisible(False)
    padnets={(ref,num):net for net,nodes in nets.items() for ref,num in nodes}
    for a in new.Pads():
        net=padnets[('PS1',a.GetNumber())];ni=b.FindNet(net)
        if ni is None or ni.GetNetCode()<=0:ni=p.NETINFO_ITEM(b,net);b.Add(ni)
        a.SetNet(ni)
    # Clear the affected power routing, retaining all signal/relay/RS485 routing.
    removed=0
    for t in list(b.GetTracks()):
        xs=[p.ToMM(t.GetStart().x),p.ToMM(t.GetEnd().x)];ys=[p.ToMM(t.GetStart().y),p.ToMM(t.GetEnd().y)]
        drop=t.GetNetname() in ['+12V','GNDPWR'] and min(xs)<73 and max(ys)>56
        drop|=t.GetNetname() in ['+5V','GND'] and max(xs)<81 and max(ys)>57
        if drop:b.RemoveNative(t);removed+=1
    # Keep copper away from the isolation barrier between input and output.
    r.polygon_zone(b,'PS1_TEL8_isolation_barrier',[(49.5,66.5),(58.5,66.5),(58.5,80.5),(49.5,80.5)],keepout=True)
    # User moved H5 after the previous revision: center its washer keepout on the actual hole.
    h5=next(x for x in b.GetFootprints() if x.GetReference()=='H5')
    for z in b.Zones():
        if z.GetZoneName()=='Antenna_nut_washer_clearance_D14':
            center=z.Outline().BBox().GetCenter();z.Move(h5.GetPosition()-center)
    assert [x for x in old if x[0]!='PS1']==[x for x in r.snapshot(b) if x[0]!='PS1']
    doc=json.loads(r.PRO.read_text());patterns=doc['net_settings']['netclass_patterns']
    doc['net_settings']['netclass_patterns']=[x for x in patterns if not x['pattern'].startswith('unconnected-(PS1-')]
    r.PRO.write_text(json.dumps(doc,indent=2)+'\n')
    r.save_board(r.PCB,b);r.save_board(OUT/'prepared.kicad_pcb',b)
    r.export_dsn(b,[str(n) for n in b.GetNetsByName() if str(n)])
    print('PS1 installed, removed',removed,'affected power tracks; other pad identities preserved')
    print([(a.GetNumber(),a.GetNetname(),p.ToMM(a.GetPosition())) for a in new.Pads()])

def import_route():
    config();r.import_route('finished.ses')
    import compact_finish as f
    config();f.grid.NX,f.grid.NY=561,341;f.grid.SIZE=561*341
    f.chamfer()

def cleanup():
    config();b=p.LoadBoard(str(r.PCB))
    for t in list(b.GetTracks()):
        uid=t.m_Uuid.AsString()
        if uid=='7ce64e07-03bf-42a4-ab06-9e559527f064':t.SetStart(p.VECTOR2I_MM(64.7125,55.5))
        if uid=='87e5f8c2-d5e7-475d-8cb6-7e6658ee192b':b.RemoveNative(t)
    r.save_board(r.PCB,b)

if __name__=='__main__':{'setup':setup,'board':board,'import':import_route,'cleanup':cleanup}[sys.argv[1]]()
