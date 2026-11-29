"""Install only PS1's 3D reference; preserve electrical and mechanical PCB geometry."""
from pathlib import Path
import json,shutil,hashlib
import pcbnew as p
import route_board as r
ROOT=r.ROOT;OUT=ROOT/'traco-3d-2026-09-11';BACK=OUT/'before'
FP=ROOT/'libraries/WaterControl.pretty/Converter_DCDC_TRACO_TEL_8WI_THT.kicad_mod'
assert not BACK.exists(),'Already installed: do not reset source state'
BACK.mkdir()
for src in [r.PCB,r.PRO,FP,ROOT/'CLAUDE.md',ROOT/'README.md']:
    shutil.copy2(src,BACK/src.name)
for ext in ['step','wrl']:shutil.copy2(OUT/'TRACO -TEL 8-2411WI'/('TEL_8-2411WI.'+ext),ROOT/'libraries/WaterControl.3dshapes'/('TEL_8-2411WI.'+ext))
b=p.LoadBoard(str(r.PCB));old=r.snapshot(b)
def geom(board):
    return {'tracks':sorted((x.m_Uuid.AsString(),x.GetStart().x,x.GetStart().y,x.GetEnd().x,x.GetEnd().y,x.GetNetname()) for x in board.GetTracks()),'placement':sorted((f.GetReference(),f.GetPosition().x,f.GetPosition().y,f.GetOrientationDegrees()) for f in board.GetFootprints())}
before=geom(b)
def update(fp):
    fp.Models().clear()
    m=p.FP_3DMODEL();m.m_Filename='${KIPRJMOD}/WaterControl.3dshapes/TEL_8-2411WI.wrl';fp.Add3DModel(m)
fp=next(f for f in b.GetFootprints() if f.GetReference()=='PS1');update(fp)
io=p.PCB_IO_KICAD_SEXPR();libfp=io.FootprintLoad(str(FP.parent),FP.stem);update(libfp)
io.FootprintSave(str(FP.parent),libfp)
assert geom(b)==before and r.snapshot(b)==old
r.save_board(r.PCB,b)
reloaded=p.LoadBoard(str(r.PCB));assert geom(reloaded)==before and r.snapshot(reloaded)==old
# A small preview board provides an uncluttered view of the converter.
preview=p.BOARD();preview_io=p.PCB_IO_KICAD_SEXPR();clone=preview_io.FootprintLoad(str(ROOT/'libraries/WaterControl.pretty'),'Converter_DCDC_TRACO_TEL_8WI_THT');clone.SetOrientationDegrees(90);clone.SetPosition(p.VECTOR2I_MM(13.11,22.08));clone.Reference().SetVisible(False);preview.Add(clone)
for a,z in zip([(5,5),(42,5),(42,32),(5,32)],[(42,5),(42,32),(5,32),(5,5)]):
    s=p.PCB_SHAPE(preview);s.SetShape(p.SHAPE_T_SEGMENT);s.SetStart(p.VECTOR2I_MM(*a));s.SetEnd(p.VECTOR2I_MM(*z));s.SetLayer(p.Edge_Cuts);s.SetWidth(p.FromMM(.05));preview.Add(s)
# Absolute local model path in the preview only; project keeps relative portable path.
for m in clone.Models():m.m_Filename=str(ROOT/'libraries/WaterControl.3dshapes/TEL_8-2411WI.wrl')
r.save_board(OUT/'model-preview.kicad_pcb',preview)
(OUT/'installation.json').write_text(json.dumps({'pcb_geometry_unchanged':True,'pad_nets_and_UUIDs_unchanged':True,'body_mm':[23.8,13.7,8.0],'model_reference':next(iter(fp.Models())).m_Filename,'pcb_sha256':hashlib.sha256(r.PCB.read_bytes()).hexdigest()},indent=2))
print('PS1 3D updated; all PCB geometry and pad identities/nets unchanged')
