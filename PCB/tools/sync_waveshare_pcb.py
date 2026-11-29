from pathlib import Path
import sys,pcbnew
from add_weee_logo import ensure_weee_logo
sys.path.insert(0,'tools');from netparse import load
root=Path.cwd();comps,nets=load('verification-2026-09-10/after.net'); board=pcbnew.LoadBoard(str(root/'WaterControl-PCB.kicad_pcb'))
old=next(f for f in board.GetFootprints() if f.GetReference()=='U1');pos=old.GetPosition();rot=old.GetOrientationDegrees();path=old.GetPath();uid=old.m_Uuid
lib='Waveshare_ESP32-S3-DEV-KIT-N16R8-U';src=Path('C:/Lavori/PCB/KiCad-CustomComponents/WAWESHARE/ESP32-S3-DEV-KIT-N16R8-U')
FP_IO=pcbnew.PCB_IO_KICAD_SEXPR();fp=FP_IO.FootprintLoad(str(src/(lib+'.pretty')),lib);fp.SetFPID(pcbnew.LIB_ID(lib,lib));fp.SetReference('U1');fp.SetValue(comps['U1']['value']);fp.SetPosition(pos);fp.SetOrientationDegrees(rot);fp.SetPath(path)
fp.SetSheetname('MCU');fp.SetSheetfile('MCU.kicad_sch')
for m in fp.Models():m.m_Filename=m.m_Filename.replace('${WAVESHARE_ESP32_S3_LIB}',src.as_posix())
for f in list(board.GetFootprints()):
 if f.GetReference() in ['U1','D3','R5']:board.Remove(f)
board.Add(fp)
board.Save(str(root/'verification-2026-09-10/intermediate.kicad_pcb'))
board=pcbnew.LoadBoard(str(root/'verification-2026-09-10/intermediate.kicad_pcb'))
fp=next(f for f in board.GetFootprints() if f.GetReference()=='U1')
for k,v in comps['U1']['fields'].items():
 if k not in ['Reference','Value','Footprint','Description']:fp.SetField(k,v)
for f in fp.GetFields():
 if f.GetName() not in ['Reference','Value']:f.SetVisible(False)
padnet={tuple(node):name for name,nodes in nets.items() for node in nodes}
for f in board.GetFootprints():
 for p in f.Pads():
  name=padnet.get((f.GetReference(),p.GetNumber()),'')
  ni=board.FindNet(name)
  if name and (ni is None or ni.GetNetCode()<=0):ni=pcbnew.NETINFO_ITEM(board,name);board.Add(ni)
  if name:p.SetNet(ni)
  else:p.SetNetCode(0)
ensure_weee_logo(board)
board.Save(str(root/'WaterControl-PCB.kicad_pcb'))
print('PCB aggiornato, componenti',len(comps),'pos U1',pcbnew.ToMM(pos.x),pcbnew.ToMM(pos.y))
for f in board.GetFootprints():
 for p in f.Pads():assert p.GetNetname()==padnet.get((f.GetReference(),p.GetNumber()),'')
print('Parita pad/netlist verificata')


