"""Audit and document the final API revision against the saved GUI placement."""
import json, shutil, hashlib
import pcbnew as p
import compact_finish as f
r=f.r;r.OUT=r.ROOT/'api-finish-2026-09-10'
b=p.LoadBoard(str(r.PCB));before=p.LoadBoard(str(r.OUT/'before'/r.PCB.name))
assert r.snapshot(b)==r.snapshot(before)
def placement(board):
    return {x.GetReference():[p.ToMM(x.GetPosition().x),p.ToMM(x.GetPosition().y),x.GetOrientationDegrees()] for x in board.GetFootprints()}
assert placement(b)==placement(before)
fps={x.GetReference():x for x in b.GetFootprints()}
assert fps['PS1'].GetOrientationDegrees()==90
for ref,diam,xy in [('H5',8.5,(76,85.5)),('H6',4,(81,65))]:
    assert next(iter(fps[ref].Pads())).GetDrillSize()==p.VECTOR2I_MM(diam,diam)
    assert fps[ref].GetPosition()==p.VECTOR2I_MM(*xy)
assert all(z.GetIsRuleArea() for z in list(b.Zones())+[z for fp in b.GetFootprints() for z in fp.Zones()])
free=[];junction=[]
for net,layer,pos,ts,ends,lengths in f.corners(b):
    atpad=any(a.GetNetname()==net and a.IsOnLayer(layer) and a.HitTest(pos) for fp in b.GetFootprints() for a in fp.Pads())
    atvia=any(isinstance(t,p.PCB_VIA) and t.GetNetname()==net and t.GetPosition()==pos for t in b.GetTracks())
    (junction if atpad or atvia else free).append([net,p.ToMM(pos.x),p.ToMM(pos.y)])
assert not free
tracks=[t for t in b.GetTracks() if not isinstance(t,p.PCB_VIA)]
for t in tracks:
    assert p.ToMM(t.GetWidth())+1e-6>=r.CLASSES[r.classify(t.GetNetname())][0]
d=json.loads((r.OUT/'pass4-drc.json').read_text())
assert not any(d[k] for k in ['violations','unconnected_items','schematic_parity'])
assert not json.loads(r.PRO.read_text())['board']['design_settings']['drc_exclusions']
shutil.copy2(r.OUT/'pass4-drc.json',r.OUT/'final-drc.json')
summary={'board_mm':[140,85],'pad_identities_and_nets_preserved':len(r.snapshot(b)),
 'placement_preserved_from_saved_GUI':True,'segments':len(tracks),'vias':len(list(b.GetTracks()))-len(tracks),
 'track_length_mm':round(sum(p.ToMM(t.GetLength()) for t in tracks),2),
 'copper_pours':0,'free_90_degree_bends':free,'pad_or_via_90_degree_junctions':junction,
 'drc':{'violations':0,'unconnected':0,'schematic_parity':0,'exclusions':0},
 'erc_violations':0,'physical_components_with_3d':35,'placement':placement(b),
 'pcb_sha256':hashlib.sha256(r.PCB.read_bytes()).hexdigest(),
 'limitations':['H5 8.5 mm provisional, confirm against physical SMA thread and washer.',
 'PS1 3D is dimensional placeholder; U1 model is adapted.']}
(r.OUT/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')

path=r.ROOT/'README.md';s=path.read_text(encoding='utf-8')
start=s.index('**Revisione corrente');end=s.index('\n',start)
s=s[:start]+"**Revisione corrente del 2026-09-10**: 140 x 85 mm, PS1 a 90 gradi, passacavo RF da 4 mm fuori dall'ESP32, foro antenna abbassato e WEEE sotto U2. Nessun piano di massa. ERC, DRC, connessioni mancanti e parita schema/PCB a zero; nessuna esclusione DRC."+s[end:]
start=s.index('## Scheda e sbroglio corrente:');end=s.index('## Verifiche precedenti del posizionamento',start)
s=s[:start]+f'''## Scheda e sbroglio corrente: revisione API conclusa

Contorno **140 x 85 mm**, da (10,10) a (150,95). Ingresso a sinistra, I/O a destra,
USB ESP32 accessibile sul bordo sinistro. Nessun piano di massa; keepout conservati.

- PS1 a (60,65), ruotato 90 gradi: ingresso a sinistra, uscita a destra.
- D4 a (40,73), C6 a (44,83), C7 a (49,72): circa 6,4 mm fra il courtyard inferiore
  di F2 e il gruppo D4/C7. Elettrolitico C6 piu in basso, senza sovrapposizioni.
- H6: passacavo NPTH **4 mm** a (81,65), esterno all'ingombro di U1; etichetta sul retro.
- H5: antenna NPTH **8,5 mm provvisorio** a (76,85,5), con area libera da rame di diametro
  14 mm per dado/rondella, separata dai condensatori. Verificare sul connettore reale prima della fabbricazione.
- WEEE ufficiale a (95,31), sotto U2. U2 a (109,18,5), 180 gradi; U3 a (84,44), 90 gradi.
- Segnali logici/RS485/feedback 0,40 mm; 3V3 0,50 mm; alimentazioni e potenza 1,00 mm.
  Via 0,8/0,4 mm. Classi e distanze fra domini conservate; GND, GNDPWR, PE e valvola separati.
- **{summary['segments']} segmenti, {summary['vias']} via**, lunghezza totale {summary['track_length_mm']} mm.
  Zero curve libere a 90 gradi; le giunzioni dentro piazzole/via non sono curve libere.
- **{summary['pad_identities_and_nets_preserved']} identita di pad e relative reti conservate** rispetto al salvataggio GUI;
  posizioni e orientamenti dei footprint invariati durante la riparazione API delle piste.
- DRC: 0 violazioni, 0 collegamenti mancanti, 0 differenze schema/PCB, **0 esclusioni**.
  Rimossa la precedente eccezione H6/U1: il foro e ora all'esterno del modulo.
- ERC: 0 violazioni. Modelli 3D presenti per 35/35 componenti fisici.
  PS1 resta un segnaposto dimensionale e U1 un modello adattato: non sostituiscono la misura del pezzo.

Backup, verifiche e immagini: `api-finish-2026-09-10/before/`, `final-drc.json`, `final-erc.rpt`,
`summary.json`, `top.png`, `tracks.png`. Revisioni `refined-*`, `compact-*`, `manual-*` e `routing-*` storiche.
Script di questa lavorazione: `tools/api_finish.py`, `tools/api_finish_report.py`.
Non rilanciare preparazioni/importazioni o vecchi script sul PCB corrente: ripristinano snapshot.

'''+s[end:]
path.write_text(s,encoding='utf-8')
path=r.ROOT/'CLAUDE.md';s=path.read_text(encoding='utf-8')
start=s.index('- Stato corrente:');end=s.index('\n## Schemi',start)
s=s[:start]+'''- Stato corrente: 140 x 85 mm, `api-finish-2026-09-10/summary.json`. Preservare layout e regole.
- PS1 (60,65), 90 gradi; D4 (40,73), C6 (44,83), C7 (49,72): lasciare spazio sotto F2.
- H5 antenna NPTH 8,5 mm provvisorio a (76,85,5), area libera 14 mm, senza sovrapporsi ai condensatori.
- H6 passacavo NPTH 4 mm a (81,65), fuori dall'ingombro ESP32. Nessuna eccezione DRC H6/U1.
- WEEE sotto U2 a (95,31). U2 (109,18,5), 180 gradi; U3 (84,44), 90 gradi.
- Nessun piano di massa per il momento. Conservare keepout U1/U2/H5.
- Segnali 0,40 mm, curve libere a 45 gradi. GND, GNDPWR, PE e lato valvola separati.
- ERC, DRC, parita, non connessi ed esclusioni DRC a zero.
- L'utente autorizza API/script senza mouse per completare rapidamente il lavoro.
- Fare backup prima delle modifiche. Non rieseguire vecchi script di preparazione/importazione:
  sovrascriverebbero questa revisione. PS1 ha un modello dimensionale e U1 un modello adattato.
'''+s[end:]
s=s.replace('centro (76, 90,5) mm, vicino alla scritta WaterControl','centro (95, 31) mm, sotto il convertitore RS485 U2')
path.write_text(s,encoding='utf-8')
print(json.dumps({k:v for k,v in summary.items() if k not in ['placement','pad_or_via_90_degree_junctions']},indent=2))
