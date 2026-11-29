"""Final checks and documentation for the user-directed refined placement."""
import json,math
import pcbnew as p
import compact_finish as f
import refined_layout as l
r=l.r
b=p.LoadBoard(str(r.PCB));before=p.LoadBoard(str(r.OUT/'before'/r.PCB.name))
assert [x for x in r.snapshot(b) if x[0]!='H6']==r.snapshot(before)
fps={fp.GetReference():fp for fp in b.GetFootprints()}
assert fps['PS1'].GetOrientationDegrees()==90
assert next(iter(fps['H5'].Pads())).GetDrillSize()==p.VECTOR2I_MM(8.5,8.5)
assert next(iter(fps['H6'].Pads())).GetDrillSize()==p.VECTOR2I_MM(4,4)
tracks=[t for t in b.GetTracks() if not isinstance(t,p.PCB_VIA)]
length=sum(p.ToMM(t.GetLength()) for t in tracks)
old_length=sum(p.ToMM(t.GetLength()) for t in before.GetTracks() if not isinstance(t,p.PCB_VIA))
free=[];junction=[]
for net,layer,pos,ts,ends,lengths in f.corners(b):
    atpad=any(a.GetNetname()==net and a.IsOnLayer(layer) and a.HitTest(pos) for fp in b.GetFootprints() for a in fp.Pads())
    atvia=any(isinstance(t,p.PCB_VIA) and t.GetNetname()==net and t.GetPosition()==pos for t in b.GetTracks())
    (junction if atpad or atvia else free).append([net,p.ToMM(pos.x),p.ToMM(pos.y)])
assert not free
assert all(b.GetArea(i).GetIsRuleArea() for i in range(b.GetAreaCount()))
assert all(z.GetIsRuleArea() for fp in b.GetFootprints() for z in fp.Zones())
d=json.loads((r.OUT/'final-drc.json').read_text())
assert not any(d[k] for k in ['violations','unconnected_items','schematic_parity'])
raw=json.loads((r.OUT/'drc-with-exclusions.json').read_text())
assert len(raw['violations'])==1 and raw['violations'][0]['type']=='npth_inside_courtyard'
summary={'board_mm':[140,85],'previous_board_mm':[150,85],
 'segments':len(tracks),'vias':len(list(b.GetTracks()))-len(tracks),
 'track_length_mm':round(length,2),'previous_track_length_mm':round(old_length,2),
 'track_reduction_percent':round(100*(1-length/old_length),2),
 'original_pad_identities_preserved':len(r.snapshot(before)),
 'new_pad':'H6 4 mm NPTH cable passage',
 'copper_pours':0,'free_90_degree_bends':free,'pad_or_via_junctions_90':junction,
 'drc':{'errors':0,'warnings':0,'unconnected':0,'schematic_parity':0,'documented_mechanical_exclusions':1},
 'placement':{ref:[p.ToMM(fp.GetPosition().x),p.ToMM(fp.GetPosition().y),fp.GetOrientationDegrees()] for ref,fp in fps.items()},
 'ps1_pins':{a.GetNumber():{'net':a.GetNetname(),'xy':[p.ToMM(a.GetPosition().x),p.ToMM(a.GetPosition().y)]} for a in fps['PS1'].Pads()}}
(r.OUT/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
readme=r.ROOT/'README.md';s=readme.read_text(encoding='utf-8')
s=s.replace('**Revisione compatta del 2026-09-10**: 150 x 85 mm, piste risbrogliate, segnali 0,40 mm e piani di massa rimossi su richiesta. DRC, ERC, parita schema/PCB e connessioni mancanti a zero.',
 '**Revisione corrente del 2026-09-10**: 140 x 85 mm, PS1 ruotato di 90 gradi, alimentazione avvicinata a ESP32, foro antenna sopra WEEE e passacavo RF da 4 mm. Nessun piano di massa. DRC/connessioni/parita/ ERC a zero, con una sola eccezione meccanica documentata per il passacavo sotto U1.')
start=s.index('## Scheda e sbroglio corrente:');end=s.index('## Verifiche precedenti del posizionamento',start)
s=s[:start]+f'''## Scheda e sbroglio corrente: revisione guidata dall'utente

Contorno **140 x 85 mm**, da (10,10) a (150,95). Alimentazione a sinistra, I/O a destra,
USB ESP32 verso il bordo sinistro. Piani di massa assenti come richiesto.
Backup precedente: `refined-2026-09-10/before/`; la revisione `compact-2026-09-10` e storica.

- **PS1 ruotato a 90 gradi**, origine (60,65): VIN e GNDPWR a sinistra, +5V e GND a destra.
  Il precedente orientamento era elettricamente corretto; questo segue il flusso dell'alimentazione.
- J1 a (16,60), F2 a (30,59), D4 a (42,67), C6 a (44,75), C7 a (47,66),
  C8 a (73,61), C9 a (72,68). Gruppo raccolto sotto l'ESP32; il fusibile dista circa 3 mm
  dall'ingombro inferiore del modulo, senza ostacolare l'USB.
- **H5: foro antenna NPTH 8,5 mm provvisorio**, centro (76,78,5), area libera da rame
  di 14 mm per dado/rondella. **Sopra il bidone WEEE**, ora a (76,90,5).
- **H6: passacavo NPTH 4 mm**, centro (65,13;43,44), sotto la posizione del connettore RF
  dell'ESP32 indicata dal footprint, serigrafia sul retro `RF CABLE 4`.
  Quote riferite al footprint/modello adattato; non sono una misura del pezzo fisico.
- U1 a (69,26), -90 gradi; U2 a (109,21), 180 gradi; U3 a (84,44), 90 gradi.
  J2/J5/J4/J3 a x=141 mm e y=38/53/68/80,5 mm, ruotati 90 gradi verso l'esterno.
- Alimentazione del contatore e ritorno sono instradati in un corridoio centrale affiancato,
  senza il precedente giro lungo sul perimetro. Mantenere separati GND, GNDPWR, PE e comune valvola.
- Segnali logici/RS485/feedback 0,40 mm; 3V3 0,50 mm; alimentazioni/ritorni/potenza 1,00 mm.
  Via 0,8/0,4 mm. Distanze fra domini conservate nelle classi e nel file `.kicad_dru`.
- **{len(tracks)} segmenti, {summary['vias']} via**, lunghezza totale **{length:.2f} mm**
  contro {old_length:.2f} mm della revisione precedente (-{summary['track_reduction_percent']:.2f}%).
  Zero svolte a 90 gradi fuori da piazzole e giunzioni via; nessuna zona di riempimento.
- **199 identita di pad precedenti e reti conservate**, aggiunto solo il pad meccanico di H6.
- `final-drc.json`: 0 errori/avvisi, 0 non connessi, 0 differenze schema/PCB.
  `final-erc.rpt`: 0 violazioni; 35/35 componenti fisici con modelli 3D presenti.

### Eccezione meccanica esplicita H6/U1

H6 ricade volutamente nell'ingombro del modulo ESP32 rimovibile: serve per far passare il cavo,
come richiesto da Mirko. E escluso **solo** il controllo `npth_inside_courtyard` per i due UUID
H6-pad/U1; restano attivi i controlli di distanza rame/foro e tutti gli altri controlli meccanici.
`drc-with-exclusions.json` mostra questa unica eccezione; `mechanical-exception.json` ne riporta
motivazione e identificatori. La regola globale NPTH resta impostata a errore.
Formato delle esclusioni verificato nel [codice KiCad](https://raw.githubusercontent.com/KiCad/kicad-source-mirror/10.0/pcbnew/pcb_marker.cpp).

Render e verifiche in `refined-2026-09-10/`: `top.png`, `bottom.png`, `tracks.png`, `summary.json`.
Script della lavorazione: `tools/refined_layout.py`, `refined_finalize.py`, `refined_report.py`;
lo sbroglio dei segnali e stato eseguito localmente dopo aver tracciato il corridoio di alimentazione.
Non rilanciare preparazione/importazione su una scheda modificata senza nuovo backup: ripristinano
snapshot. I vecchi script `compact_*`, `route_board.py`, `ground_planes.py` e `place_io_edges.py`
descrivono revisioni precedenti e non devono sovrascrivere lo stato corrente.

''' +s[end:]
readme.write_text(s,encoding='utf-8')
path=r.ROOT/'CLAUDE.md';s=path.read_text(encoding='utf-8')
start=s.index('- Stato corrente:');end=s.index('\n## Schemi',start)
s=s[:start]+'''- Stato corrente: revisione 140 x 85 mm, `refined-2026-09-10/summary.json`. Preservare
  questo layout, classi e regole. Le directory/script compact e routing precedenti sono storici.
- PS1 a (60,65), ruotato 90 gradi: ingresso a sinistra, uscita a destra. Alimentazione raccolta
  sotto U1 come richiesto; non ripristinare la vecchia disposizione distante dal modulo.
- H5: foro antenna NPTH 8,5 mm provvisorio a (76,78,5), sopra WEEE a (76,90,5), area libera 14 mm.
- H6: foro passacavo NPTH 4 mm a (65,13;43,44), sotto il connettore RF del footprint ESP32.
  Eccezione DRC intenzionale limitata al controllo NPTH dentro courtyard per la sola coppia H6/U1;
  mantenere attivi i controlli rame/foro. Motivazione in refined-2026-09-10/mechanical-exception.json.
- Nessun piano di massa per il momento: non ricrearli automaticamente. Conservare keepout U1/U2/H5.
- Segnali 0,40 mm e curve libere a 45 gradi. Separare GND, GNDPWR, PE e lato valvola.
- ERC, DRC, parita e non connessi a zero; una sola eccezione meccanica intenzionale H6/U1.
- Conservare un backup prima di ogni rigenerazione; non rieseguire vecchi script di placement
  o sbroglio per sovrascrivere questa revisione.
''' +s[end:]
s=s.replace('centro (84, 86) mm','centro (76, 90,5) mm');path.write_text(s,encoding='utf-8')
print(json.dumps({k:v for k,v in summary.items() if k not in ['placement','ps1_pins','pad_or_via_junctions_90']},indent=2))
