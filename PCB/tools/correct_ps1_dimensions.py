"""Correct TEL8 nominal body to Traco 2024 drawing; preserve every pad and track."""
from pathlib import Path
import shutil,json,hashlib
import pcbnew as p
import route_board as r
from make_box_step import box_step
ROOT=r.ROOT;OUT=ROOT/'ps1-dimensions-2026-09-10';BACK=OUT/'before'
assert not (OUT/'summary.json').exists(),'Correction already performed'
BACK.mkdir(parents=True,exist_ok=True)
FP=ROOT/'libraries/WaterControl.pretty/Converter_DCDC_TRACO_TEL_8WI_THT.kicad_mod'
MODEL=ROOT/'libraries/WaterControl.3dshapes/TEL_8WI_envelope.step'
for path in [r.PCB,r.PRO,FP,MODEL,ROOT/'README.md',ROOT/'CLAUDE.md']:
    if (BACK/path.name).exists():assert path.read_bytes()==(BACK/path.name).read_bytes(),'Source changed after backup'
    else:shutil.copy2(path,BACK/path.name)
b=p.LoadBoard(str(r.PCB));f=next(x for x in b.GetFootprints() if x.GetReference()=='PS1')
def padstate(board):
    return sorted((fp.GetReference(),a.GetNumber(),a.m_Uuid.AsString(),a.GetNetname(),a.GetPosition().x,a.GetPosition().y,a.GetDrillSize().x,a.GetDrillSize().y) for fp in board.GetFootprints() for a in fp.Pads())
def trackstate(board):
    return sorted((t.m_Uuid.AsString(),t.GetNetname(),t.GetStart().x,t.GetStart().y,t.GetEnd().x,t.GetEnd().y,t.GetWidth(p.F_Cu) if isinstance(t,p.PCB_VIA) else t.GetWidth(),t.GetLayer()) for t in board.GetTracks())
pads=padstate(b);tracks=trackstate(b)
def update(fp):
    pos=p.VECTOR2I(fp.GetPosition());angle=fp.GetOrientationDegrees()
    fp.SetOrientationDegrees(0);fp.SetPosition(p.VECTOR2I_MM(0,0))
    maps={p.F_Fab:({-1.92:-1.77,12.08:11.93},{-3.16:-3,20.94:20.8}),p.F_SilkS:({-2.05:-1.9,12.21:12.06},{-3.29:-3.13,21.07:20.93})}
    for obj in fp.GraphicalItems():
        if not isinstance(obj,p.PCB_SHAPE) or obj.GetLayer() not in maps:continue
        mx,my=maps[obj.GetLayer()]
        def convert(point):
            x,y=p.ToMM(point.x),p.ToMM(point.y)
            ox=min(mx,key=lambda n:abs(n-x));oy=min(my,key=lambda n:abs(n-y))
            assert abs(ox-x)<.0001 and abs(oy-y)<.0001,(x,y)
            return p.VECTOR2I_MM(mx[ox],my[oy])
        obj.SetStart(convert(obj.GetStart()));obj.SetEnd(convert(obj.GetEnd()))
    fp.SetLibDescription('Traco TEL 8WI, nominal body 23.8 x 13.7 x 8.0 mm; datasheet 2024-08-07 p4. DIP16 top-view: 1/7/8 left, 16/10/9 right. Conservative courtyard retained.')
    fp.SetPosition(pos);fp.SetOrientationDegrees(angle)
update(f)
fp_io=p.PCB_IO_KICAD_SEXPR()
lib=fp_io.FootprintLoad(str(FP.parent),FP.stem)
update(lib);fp_io.FootprintSave(str(FP.parent),lib)
MODEL.write_text(box_step('TEL_8WI_NOMINAL_BODY_DATASHEET_2024',-1.77,-20.8,0,11.93,3,8))
assert padstate(b)==pads and trackstate(b)==tracks
r.save_board(r.PCB,b)
summary={'component':'TEL 8-2411WI','nominal_body_mm':[23.8,13.7,8],
 'previous_legacy_envelope_mm':[24.1,14,8.5],'row_spacing_mm':10.16,'pitch_mm':2.54,
 'longitudinal_pin_span_mm':17.78,'terminal_diameter_mm':.5,'pcb_drill_mm':.9,
 'pads_positions_nets_and_UUIDs_unchanged':True,'tracks_unchanged':True,'courtyard_unchanged':True,
 'model':'Nominal dimensional body, not manufacturer CAD; leads not modeled.',
 'source':'https://www.tracopower.com/sites/default/files/products/datasheets/tel8wi_datasheet.pdf',
 'source_revision':'2024-08-07, page 4',
 'pcb_sha256':hashlib.sha256(r.PCB.read_bytes()).hexdigest()}
(OUT/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
path=ROOT/'README.md';s=path.read_text(encoding='utf-8')
s=s.replace('Inviluppo meccanico conservativo 24,1 x 14,0 x 8,5 mm','Corpo nominale 23,8 x 13,7 x 8,0 mm (datasheet Traco 2024-08-07, pag. 4); courtyard conservativo')
s=s.replace('**segnaposto dimensionale, non CAD del costruttore**','**modello dimensionale del corpo nominale, non CAD del costruttore; terminali non modellati**')
s=s.replace('Rapporto di aggiornamento e verifiche: `ps1-upgrade-2026-09-10/summary.json`.','Rapporto di aggiornamento: `ps1-upgrade-2026-09-10/summary.json`.\nCorrezione successiva delle quote del corpo: `ps1-dimensions-2026-09-10/summary.json`;\npad, fori, piste e courtyard invariati. La vecchia misura 24,1 x 14,0 x 8,5 mm apparteneva al datasheet precedente.')
path.write_text(s,encoding='utf-8')
path=ROOT/'CLAUDE.md';s=path.read_text(encoding='utf-8')
s+='\n## Quote PS1 verificate\n\nTEL 8-2411WI: corpo nominale 23,8 x 13,7 x 8,0 mm, datasheet Traco 2024-08-07 p4.\nRapporto corrente delle quote: `ps1-dimensions-2026-09-10/summary.json`.\nConservare passo 2,54 mm, file 10,16 mm, fori 0,9 mm e courtyard maggiorato.\nIl 3D e dimensionale del corpo, senza terminali; non ripristinare le vecchie quote 24,1 x 14,0 x 8,5.\n'
path.write_text(s,encoding='utf-8')
print(json.dumps(summary,indent=2))
