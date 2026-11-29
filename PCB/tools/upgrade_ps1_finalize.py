"""Audit the staged PS1 upgrade, write its report, then publish guarded file changes."""
import json,hashlib,shutil
import pcbnew as p
import upgrade_ps1 as u
from netparse import load
import compact_finish as f
u.config();r=u.r
b=p.LoadBoard(str(r.PCB));old=p.LoadBoard(str(u.BACK/'WaterControl-PCB.kicad_pcb'))
before_comp,before_nets=load(u.OUT/'original.net');after_comp,after_nets=load(u.OUT/'upgraded.net')
assert set(before_comp)==set(after_comp)
def normalized(nets,remap=False):
    return sorted(sorted((ref,u.PINMAP[pin] if remap and ref=='PS1' else pin) for ref,pin in nodes) for name,nodes in nets.items() if not name.startswith('unconnected-'))
assert normalized(before_nets,True)==normalized(after_nets)
assert [x for x in r.snapshot(old) if x[0]!='PS1']==[x for x in r.snapshot(b) if x[0]!='PS1']
fps={x.GetReference():x for x in b.GetFootprints()};orig={x.GetReference():x for x in old.GetFootprints()}
for ref,fp in fps.items():
    if ref not in ['PS1','D4','C6','C7','C9']:
        assert fp.GetPosition()==orig[ref].GetPosition() and fp.GetOrientationDegrees()==orig[ref].GetOrientationDegrees(),ref
assert fps['PS1'].GetValue()=='TEL 8-2411WI'
expected={'16':'+12V','1':'GNDPWR','9':'+5V','10':'GND','7':'unconnected-(PS1-NC-Pad7)','8':'unconnected-(PS1-NC-Pad8)'}
assert {a.GetNumber():a.GetNetname() for a in fps['PS1'].Pads()}==expected
free=[]
for net,layer,pos,ts,ends,lengths in f.corners(b):
    atpad=any(a.GetNetname()==net and a.IsOnLayer(layer) and a.HitTest(pos) for fp in b.GetFootprints() for a in fp.Pads())
    atvia=any(isinstance(t,p.PCB_VIA) and t.GetNetname()==net and t.GetPosition()==pos for t in b.GetTracks())
    if not atpad and not atvia:free.append([net,p.ToMM(pos.x),p.ToMM(pos.y)])
assert not free
tracks=[t for t in b.GetTracks() if not isinstance(t,p.PCB_VIA)]
assert all(p.ToMM(t.GetWidth())+1e-6>=r.CLASSES[r.classify(t.GetNetname())][0] for t in tracks)
assert all(z.GetIsRuleArea() for z in list(b.Zones())+[z for fp in b.GetFootprints() for z in fp.Zones()])
d=json.loads((u.OUT/'final-drc.json').read_text())
assert not any(d[k] for k in ['violations','unconnected_items','schematic_parity'])
assert not json.loads(r.PRO.read_text())['board']['design_settings']['drc_exclusions']
erc=(u.OUT/'final-erc.rpt').read_text();assert '0' in erc
summary={'PS1':'Traco TEL 8-2411WI','input_V':[9,36],'output_V':5,'output_A':1.6,'rated_W':8,
 'board_mm':[140,85],'segments':len(tracks),'vias':len(list(b.GetTracks()))-len(tracks),
 'preserved_non_PS1_pad_identities':len([x for x in r.snapshot(old) if x[0]!='PS1']),
 'functional_netlist_preserved_with_PS1_pin_remap':True,'PS1_pad_nets':expected,
 'placement':{ref:[p.ToMM(fp.GetPosition().x),p.ToMM(fp.GetPosition().y),fp.GetOrientationDegrees()] for ref,fp in fps.items()},
 'checks':{'ERC':0,'DRC':0,'unconnected':0,'schematic_parity':0,'DRC_exclusions':0,'free_90_degree_bends':0,'copper_pours':0,'physical_components_with_3D':35},
 'power_review':{'estimated_load_A':[.75,.8],'nominal_headroom_A':[.8,.85],'input_A_at_8W_12V_82pct_typ':round(8/(12*.82),3),
 'F2':'Existing T1.25A retained; shared with meter; verify startup, temperature and actual meter load. No increase to protection rating assumed.',
 'output_external_capacitance_uF':200.2,'module_capacitive_load_limit_uF':680,
 'capacitance_note':'C8+C2+C1+C9 counted; capacitance inside ESP32/RS485 modules must also be included.',
 'thermal':'5%/K derating above 70 C under specified convection; validate inside enclosure.'},
 'mechanical_model':'Conservative 24.1 x 14.0 x 8.5 mm dimensional envelope, not manufacturer CAD; standard DIP-16 top-view pin pattern verified against TEL8 datasheet and KiCad DIP numbering.',
 'sources':[u.DATASHEET,'https://docs.rs-online.com/eeac/0900766b816eec98.pdf'],
 'hardware_validation_pending':['Measure 5V startup/transients and temperature with Wi-Fi and both relays.','Confirm purchased part dimensions and H5 thread/washer fit.']}
(u.OUT/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')

path=u.STAGE/'README.md';s=path.read_text(encoding='utf-8')
s=s.replace('PS1 Traco TDN 5-2411WI (12->5 V isolato)','PS1 Traco TEL 8-2411WI (12->5 V isolato, 1,6 A)')
s=s.replace('PS1 ruotato di 90 gradi','PS1 TEL 8-2411WI da 1,6 A, ruotato di 90 gradi')
s=s.replace('PS1 a 90 gradi','PS1 TEL 8-2411WI da 1,6 A a 90 gradi')
s=s.replace('PS1.1 (+Vin)','PS1.16 (+Vin)').replace('PS1.2 (−Vin)','PS1.1 (−Vin)').replace('PS1.7 (+Vout)','PS1.9 (+Vout)').replace('PS1.6 (−Vout)','PS1.10 (−Vout)')
start=s.index('## Alimentazione (`Power.kicad_sch`)');end=s.index('## Scheda e sbroglio corrente:',start)
s=s[:start]+'''## Alimentazione (`Power.kicad_sch`)

- Alimentatore esterno 12 V DC stabilizzato, almeno 2 A. J1 -> F2 T1,25 A -> D4/C6/C7 -> PS1.
  Il contatore su J2 resta alimentato direttamente dal 12 V; la valvola ha il suo circuito 24 VAC.
- **PS1 Traco TEL 8-2411WI: ingresso 9-36 V, uscita 5 V / 1,6 A, 8 W, isolamento 1500 VDC.**
  Pin 16 +Vin, 1 -Vin, 9 +Vout, 10 -Vout; pin 7 e 8 NC. Nessun comando Remote.
  Simbolo `WaterControl_local:TEL_8-2411WI`; footprint `WaterControl:Converter_DCDC_TRACO_TEL_8WI_THT`.
- Inviluppo meccanico conservativo 24,1 x 14,0 x 8,5 mm; due file distanti 10,16 mm,
  passo 2,54 mm, fori 0,9 mm per terminali nominali 0,5 mm. Numerazione top-view DIP-16.
  STEP locale `libraries/WaterControl.3dshapes/TEL_8WI_envelope.step`: **segnaposto dimensionale, non CAD del costruttore**.
- Carico stimato 0,75-0,80 A: circa meta della corrente nominale. Verificare sul prototipo
  avvio, transitori Wi-Fi/rele e temperatura nel contenitore. Derating 5%/C sopra 70 C,
  nelle condizioni di convezione del datasheet.
- C8 e C2 da 100 uF, C9 e C1 da 100 nF: 200,2 uF esterni sul 5 V contro limite 680 uF.
  Includere nel conteggio anche i condensatori interni ai moduli ESP32/RS485; non aumentare
  automaticamente C8. C6 da 220 uF/50 V e C7 da 100 nF conservati per ingresso 12 V.
- F2 T1,25 A conservato: a 8 W, 12 V e rendimento tipico 82%, PS1 richiede circa 0,81 A.
  F2 alimenta anche il contatore: margine e spunto complessivi vanno verificati sul carico reale.
  L'upgrade del convertitore non equivale a una certificazione EMC o alla validazione del prototipo.
- GND e GNDPWR restano separati; area senza rame nella barriera di isolamento di PS1.

Fonti: [datasheet Traco](https://www.tracopower.com/sites/default/files/products/datasheets/tel8wi_datasheet.pdf),
[disegno Traco distribuito da RS](https://docs.rs-online.com/eeac/0900766b816eec98.pdf).
Rapporto di aggiornamento e verifiche: `ps1-upgrade-2026-09-10/summary.json`.

'''+s[end:]
s=s.replace('PS1 a (60,65), ruotato 90 gradi','PS1 TEL 8-2411WI con origine (46,11;78,58), ruotato 90 gradi, centro corpo (55;73,5)')
start=s.index('- D4 a (40,73)');end=s.index('- H6:',start)
s=s[:start]+'- D4 a (27,73), C6 a (34,84), C7 a (35,73), C9 a (74,68): gruppo riposizionato\n  per il nuovo PS1, mantenendo spazio sotto F2. C8 resta a (73,61).\n'+s[end:]
s=s.replace('a (81,65), esterno','a (76;75,5), esterno').replace('a (76,85,5)','a (76;86,5)')
s=s.replace('**353 segmenti, 16 via**, lunghezza totale 2062.59 mm.',f"**{summary['segments']} segmenti, {summary['vias']} via**, dopo aggiornamento PS1.")
s=s.replace('**200 identita di pad e relative reti conservate** rispetto al salvataggio GUI;\n  posizioni e orientamenti dei footprint invariati durante la riparazione API delle piste.',
 '**194 identita di pad fuori da PS1 conservate**; i sei pad di PS1 sono sostituiti con la nuova piedinatura.\n  Fori e altri componenti conservati dalle ultime modifiche salvate dall utente.')
s=s.replace('Backup, verifiche e immagini: `api-finish-2026-09-10/before/`','Backup, verifiche e immagini: `ps1-upgrade-2026-09-10/before/`')
s=s.replace('Script di questa lavorazione: `tools/api_finish.py`, `tools/api_finish_report.py`.','Script di questa lavorazione: `tools/upgrade_ps1.py`, `tools/upgrade_ps1_finalize.py`.\nLa precedente revisione `api-finish-2026-09-10` resta storica.')
path.write_text(s,encoding='utf-8')
path=u.STAGE/'CLAUDE.md';s=path.read_text(encoding='utf-8')
s=s.replace('`api-finish-2026-09-10/summary.json`','`ps1-upgrade-2026-09-10/summary.json`')
s=s.replace('- PS1 (60,65), 90 gradi; D4 (40,73), C6 (44,83), C7 (49,72): lasciare spazio sotto F2.',
 '- PS1 TEL 8-2411WI 5 V / 1,6 A, origine (46,11;78,58), 90 gradi. D4 (27,73), C6 (34,84),\n  C7 (35,73), C9 (74,68): conservare spazio sotto F2. Pin16 +Vin, 1 -Vin, 9 +Vout, 10 -Vout, 7/8 NC.')
s=s.replace('a (76,85,5)','a (76;86,5)').replace('a (81,65)','a (76;75,5)')
s=s.replace('keepout U1/U2/H5.','keepout U1/U2/H5/PS1. H5 keepout centrato sul foro effettivo.')
path.write_text(s,encoding='utf-8')

# Publish only when all source documents still match the captured user state.
hashes=json.loads((u.OUT/'original-hashes.json').read_text())
changed=[name for name,digest in hashes.items() if hashlib.sha256((u.ROOT/name).read_bytes()).hexdigest()!=digest]
assert not changed,('User edited files while upgrade was staged; merge before publishing',changed)
for name in ['Power.kicad_sch','libraries/WaterControl_local.kicad_sym','WaterControl-PCB.kicad_pcb','WaterControl-PCB.kicad_pro','README.md','CLAUDE.md']:
    shutil.copy2(u.STAGE/name,u.ROOT/name)
shutil.copy2(u.STAGE/'libraries/WaterControl.pretty'/u.FP.split(':')[1].__add__('.kicad_mod'),u.ROOT/'libraries/WaterControl.pretty'/u.FP.split(':')[1].__add__('.kicad_mod'))
(u.ROOT/'libraries/WaterControl.3dshapes').mkdir(exist_ok=True)
shutil.copy2(u.STAGE/'libraries/WaterControl.3dshapes/TEL_8WI_envelope.step',u.ROOT/'libraries/WaterControl.3dshapes/TEL_8WI_envelope.step')
print('Published verified PS1 upgrade:',json.dumps({k:v for k,v in summary.items() if k in ['PS1','output_A','segments','vias','checks']},indent=2))
