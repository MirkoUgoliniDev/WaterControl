"""Re-layout only the primary supply cluster, using the current saved board."""
from pathlib import Path
import shutil, json, hashlib
import pcbnew as p
import route_board as r
ROOT=r.ROOT
OUT=ROOT/'power-tidy-2026-09-10'
BACK=OUT/'before'
def mm(v): return [round(p.ToMM(v.x),6),round(p.ToMM(v.y),6)]
def run():
    if not BACK.exists():
        BACK.mkdir(parents=True)
        for name in ['WaterControl-PCB.kicad_pcb','WaterControl-PCB.kicad_pro','WaterControl-PCB.kicad_dru','README.md','CLAUDE.md']:
            shutil.copy2(ROOT/name,BACK/name)
    b=p.LoadBoard(str(BACK/r.PCB.name)); old=r.snapshot(b)
    fps={f.GetReference():f for f in b.GetFootprints()}
    for ref,xy in {'D4':(22,73.5),'C6':(32,71),'C7':(40,71)}.items():
        fp=fps[ref];fp.SetOrientationDegrees(-90);fp.SetPosition(p.VECTOR2I_MM(*xy))
        fp.Reference().SetTextAngle(p.EDA_ANGLE(0,p.DEGREES_T))
        fp.Reference().SetPosition(p.VECTOR2I_MM(xy[0],66.5))
    fps['C9'].SetPosition(p.VECTOR2I_MM(71.75,68))
    fps['C9'].Reference().SetPosition(p.VECTOR2I_MM(74.25,65.7))
    fps['C8'].Reference().SetPosition(p.VECTOR2I_MM(74.25,56.5))
    fps['J1'].SetPosition(p.VECTOR2I_MM(16,56.5))
    for item in b.GetDrawings():
        if isinstance(item,p.PCB_TEXT) and item.GetText()=='12V IN':item.Move(p.VECTOR2I_MM(0,-3.5))
    # Remove only primary-side routes below the ESP32, leaving the meter spine intact.
    removed=[]
    for t in list(b.GetTracks()):
        n=t.GetNetname();xs=[p.ToMM(t.GetStart().x),p.ToMM(t.GetEnd().x)];ys=[p.ToMM(t.GetStart().y),p.ToMM(t.GetEnd().y)]
        drop=(n=='+12V' and max(xs)<=52.500001 and max(ys)>60)
        drop|=(n=='GNDPWR' and max(xs)<=55.250001 and max(ys)>=56)
        drop|=n=='Net-(J1-Pin_1)'
        drop|=t.m_Uuid.AsString() in ['474cec46-5aeb-4597-88c2-44260e24414d','4e183547-063b-4c4c-9ce6-bf55ad898723','8b868b98-d740-4fed-b8b8-3a554831db4a','e4636bcd-6890-41ae-bd69-8e425b6d9daf','8665884c-5969-4943-9a22-ef0c2aeeef48','f4eed4b7-ac50-466c-9f13-1000d480b1de']
        if drop:removed.append(t.m_Uuid.AsString());b.RemoveNative(t)
    def line(net,layer,pts):
        for a,z in zip(pts,pts[1:]):
            t=p.PCB_TRACK(b);t.SetStart(p.VECTOR2I_MM(*a));t.SetEnd(p.VECTOR2I_MM(*z));t.SetLayer(layer);t.SetWidth(p.FromMM(1));t.SetNet(b.FindNet(net));b.Add(t)
    line('+12V',p.F_Cu,[(52.5,59),(52.5,62.03),(46.11,68.42)])
    line('Net-(J1-Pin_1)',p.F_Cu,[(16,56.5),(26.5,56.5),(29,59),(30,59)])
    line('+12V',p.F_Cu,[(22,71.35),(22.35,71),(32,71),(40,71),(43.53,71),(46.11,68.42)])
    line('GNDPWR',p.F_Cu,[(22,75.65),(22.35,76),(32,76),(40,76),(43.53,76),(46.11,78.58)])
    line('GNDPWR',p.B_Cu,[(16,61.5),(16,72),(20,76),(32,76)])
    line('GNDPWR',p.B_Cu,[(55.25,56),(52,56),(32,76)])
    line('+5V',p.F_Cu,[(73,61),(73,66.75),(71.75,68)])
    line('+5V',p.B_Cu,[(63.89,68.42),(64.31,68),(71.75,68)])
    line('GND',p.F_Cu,[(75.5,61),(75.5,66.75),(76.75,68)])
    assert r.snapshot(b)==old
    stage=OUT/r.PCB.name
    for name in ['WaterControl-PCB.kicad_pro','WaterControl-PCB.kicad_dru']:
        shutil.copy2(ROOT/name,OUT/name)
    # Schematic parity uses the same project hierarchy next to the staged board.
    for f in ROOT.glob('*.kicad_sch'):shutil.copy2(f,OUT/f.name)
    for name in ['libraries/WaterControl_local.kicad_sym','sym-lib-table','fp-lib-table']:shutil.copy2(ROOT/name,OUT/name)
    for name in ['libraries/WaterControl.pretty','libraries/WaterControl.3dshapes']:shutil.copytree(ROOT/name,OUT/name,dirs_exist_ok=True)
    r.save_board(stage,b)
    (OUT/'change.json').write_text(json.dumps({'removed_track_UUIDs':removed,'moved':{ref:[*mm(fps[ref].GetPosition()),fps[ref].GetOrientationDegrees()] for ref in ['J1','D4','C6','C7','C9']},'source_sha256':hashlib.sha256((BACK/r.PCB.name).read_bytes()).hexdigest()},indent=2))
    print('Staged tidy primary supply; removed',len(removed),'segments')
if __name__=='__main__':run()
