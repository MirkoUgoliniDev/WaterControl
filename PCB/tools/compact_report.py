"""Record the final compact PCB checks and update project documentation."""
import json, math
from pathlib import Path
import compact_finish as f
p=f.p;r=f.r
b=p.LoadBoard(str(r.PCB));old=p.LoadBoard(str(r.OUT/'before'/r.PCB.name))
assert [x for x in r.snapshot(b) if x[0]!='H5']==r.snapshot(old)
tracks=[t for t in b.GetTracks() if not isinstance(t,p.PCB_VIA)]
before_length=sum(p.ToMM(t.GetLength()) for t in old.GetTracks() if not isinstance(t,p.PCB_VIA))
length=sum(p.ToMM(t.GetLength()) for t in tracks)
free_corners=[]
for net,layer,pos,ts,ends,lengths in f.corners(b):
    inside=any(a.GetNetname()==net and a.IsOnLayer(layer) and a.HitTest(pos) for fp in b.GetFootprints() for a in fp.Pads())
    if not inside:free_corners.append((net,p.ToMM(pos.x),p.ToMM(pos.y)))
assert not free_corners
zones=[b.GetArea(i) for i in range(b.GetAreaCount())]
assert all(z.GetIsRuleArea() for z in zones)
assert all(z.GetIsRuleArea() for fp in b.GetFootprints() for z in fp.Zones())
assert all(t.GetWidth()>=p.FromMM(r.CLASSES[r.classify(t.GetNetname())][0]) for t in tracks)
hole=next(fp for fp in b.GetFootprints() if fp.GetReference()=='H5')
assert next(iter(hole.Pads())).GetDrillSize()==p.VECTOR2I_MM(8.5,8.5)
report=json.loads((r.OUT/'final-drc.json').read_text())
assert not report['violations'] and not report['unconnected_items'] and not report['schematic_parity']
summary={'board_mm':[150,85],'previous_board_mm':[220,90],
 'area_reduction_percent':round(100*(1-150*85/(220*90)),2),
 'trace_length_mm':round(length,2),'previous_trace_length_mm':round(before_length,2),
 'trace_length_reduction_percent':round(100*(1-length/before_length),2),
 'segments':len(tracks),'vias':len(list(b.GetTracks()))-len(tracks),
 'copper_pours':0,'free_90_degree_bends':0,'90_degree_connections_inside_pads':len(f.corners(b)),
 'antenna_npth_mm':8.5,'antenna_clear_area_mm':14,'antenna_hole_provisional':True,
 'existing_pad_identities_and_nets_preserved':len(r.snapshot(old)),
 'drc_violations':0,'unconnected':0,'schematic_parity':0,
 'placement':{fp.GetReference():[p.ToMM(fp.GetPosition().x),p.ToMM(fp.GetPosition().y),fp.GetOrientationDegrees()] for fp in b.GetFootprints()}}
(r.OUT/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
readme=r.ROOT/'README.md';s=readme.read_text(encoding='utf-8')
s=s.replace('**Sbroglio e piani di massa completati il 2026-09-10**: DRC, ERC, parita schema/PCB e connessioni mancanti tutti a zero.',
 '**Revisione compatta del 2026-09-10**: 150 x 85 mm, piste risbrogliate, segnali 0,40 mm e piani di massa rimossi su richiesta. DRC, ERC, parita schema/PCB e connessioni mancanti a zero.')
start=s.index('## Scheda\n');end=s.index('## Verifiche precedenti del posizionamento',start)
section='''## Scheda e sbroglio corrente: revisione compatta (2026-09-10)

Contorno **150 x 85 mm**, da (10,10) a (160,95): superficie ridotta del 35,61% rispetto
alla precedente scheda 220 x 90 mm. Piani di massa rimossi su richiesta esplicita di Mirko;
non ricrearli automaticamente. Il backup prima di questa revisione e in `compact-2026-09-10/before/`.

| Riferimento | Funzione | Posizione mm | Rotazione |
|---|---|---|---|
| J1 | Ingresso 12 V, a sinistra | (16;65) | -90 gradi |
| U1 | ESP32 con USB verso sinistra | (69;26) | -90 gradi |
| H5 | Foro passante antenna NPTH 8,5 mm | (82;38) | 0 gradi |
| U2 | RS485, bus verso destra | (119;21) | 180 gradi |
| J2 | Contatore, innesto a destra | (151;38) | 90 gradi |
| J5 | Feedback valvola, innesto a destra | (151;53) | 90 gradi |
| J4 | Uscita valvola, innesto a destra | (151;68) | 90 gradi |
| J3 | Ingresso 24 VAC, innesto a destra | (151;80,5) | 90 gradi |

USB a circa 0,31 mm dal bordo sinistro, nessun componente davanti alla presa.
SW1/R6/C5 sono sopra l'ESP32, vicino al pin GPIO15; rele K1/K2 orizzontali, bobine a sinistra
e contatti a destra. Optoisolatori fra logica e valvola. H1..H4 a 6 mm dai quattro bordi.
Tutte le altre coordinate sono in `compact-2026-09-10/summary.json`.

H5 e solo meccanico, non metallizzato, senza rete, escluso BOM/pos; footprint locale in
`libraries/WaterControl.pretty`. Diametro **provvisorio 8,5 mm**, scelto dall'utente nell'intervallo
8-9 mm: non e una quota misurata del passante SMA. Area libera di 14 mm per dado/rondella,
senza rame sulle due facce. Il collegamento RF resta il cavetto della variante ESP32-U.
Foto consultate nella libreria ESP32: `docs-waveshare/variant-U.webp` e `dimensions.webp`;
il modello 3D del modulo resta un adattamento e non certifica le quote del pezzo reale.

- 368 segmenti e 11 via, **2291,78 mm** di piste contro 3098,19 mm precedenti (-26,03%).
- Curve libere a 45 gradi: **zero svolte a 90 gradi fuori dalle piazzole**. Le cinque
  connessioni ortogonali interne ai pad sono giunzioni, non spigoli liberi delle piste.
- Segnali logici e RS485 **0,40 mm**, feedback 0,40 mm, 3V3 0,50 mm;
  5 V, 12 V, ritorni di massa e potenza valvola 1,00 mm. Via 0,8/0,4 mm.
- **Zero zone di riempimento**. Restano solo le aree di divieto rame di U1, U2 e H5.
  GND, GNDPWR, PE e comune valvola restano separati; i ritorni sono sbrogliati con piste.
- Classi e regole `.kicad_dru` conservano le distanze fra domini: 2,0 mm, oppure
  1,5 mm fra 12 V primario e RS485. Regole per questo circuito 12 V / 24 VAC.
- WEEE `LOGO1` su F.SilkS a (84,86), libero da componenti, senza pad/model, escluso BOM/pos.
- Le **198 identita di pad preesistenti e le loro reti sono invariate**; aggiunto solo il foro H5.
- Verifica: `compact-2026-09-10/final-drc.json`, **0 violazioni, 0 non connessi, 0 differenze
  schema/PCB**; `final-erc.rpt`, **0 violazioni**; modelli 3D presenti per 35/35 componenti fisici.
- Controllo visivo: `top.png` e `tracks.png`; audit `chamfer-audit.json` e `summary.json`.

Gli script `tools/compact_layout.py`, `compact_finish.py` e `compact_report.py` documentano
questa lavorazione. Lo sbroglio e stato eseguito localmente con Freerouting 2.0.1, poi completato,
smussato e controllato con KiCad. Non rilanciare le fasi di preparazione/importazione su una
scheda modificata senza nuovo backup: caricano snapshot della presente revisione.
I precedenti script `route_board.py`, `finish_routes.py`, `ground_planes.py` e `place_io_edges.py`
documentano revisioni superate e non devono ripristinarle sulla scheda attuale.

'''
s=s[:start]+section+s[end:];readme.write_text(s,encoding='utf-8')
claude=r.ROOT/'CLAUDE.md';s=claude.read_text(encoding='utf-8');start=s.index('- Coordinate in README.md');end=s.index('\n## Schemi',start)
s=s[:start]+'''- Stato corrente: revisione compatta 150 x 85 mm; coordinate e controlli in README.md e
  `compact-2026-09-10/summary.json`. Conservare piste, classi e regole `.kicad_dru`.
- Ultima richiesta esplicita di Mirko: **rimuovere i piani di massa per il momento**.
  Zero riempimenti; restano keepout U1/U2 e area libera H5. Non ripristinare i vecchi piani.
- Piste logiche/RS485 0,40 mm, curve libere smussate a 45 gradi. Preservare la disposizione
  compatta e l'accesso USB; SW1/R6/C5 sopra U1 per accorciare il collegamento al GPIO15.
- H5 a (82,38), foro antenna non metallizzato da 8,5 mm provvisorio, richiesto da Mirko
  nell'intervallo 8-9 mm. Area libera di 14 mm per dado/rondella, senza rame sulle due facce.
- GND, GNDPWR, PE RS485 e lato valvola restano separati. ERC, DRC, parita e non connessi a zero.
- Gli script di posizionamento/sbroglio precedenti sono storici: non rieseguirli per
  sovrascrivere questa revisione. Fare sempre un nuovo backup prima di rigenerare.
''' +s[end:]
s=s.replace('centro (164, 91) mm','centro (84, 86) mm');claude.write_text(s,encoding='utf-8')
print(json.dumps({k:v for k,v in summary.items() if k!='placement'},indent=2))
