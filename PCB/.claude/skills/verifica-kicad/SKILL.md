---
name: verifica-kicad
description: Esegue ERC, netlist, DRC con parità schema/PCB e render top della scheda WaterControl-PCB e riporta i conteggi. Usare dopo ogni modifica a .kicad_sch o .kicad_pcb, o quando l'utente chiede "verifica", "controlla", "ERC", "DRC".
---

# Verifica WaterControl-PCB

Eseguire da `C:\Lavori\ESP-IDF\WaterControl\PCB`, output nello scratchpad della sessione (`$S`).

```bash
K="C:/Program Files/KiCad/10.0/bin/kicad-cli.exe"
"$K" sch erc --severity-all -o "$S/erc.rpt" WaterControl-PCB.kicad_sch
"$K" sch export netlist --format kicadxml -o "$S/net.xml" WaterControl-PCB.kicad_sch
"$K" pcb drc --schematic-parity --severity-all -o "$S/drc.rpt" WaterControl-PCB.kicad_pcb
grep "^\[" "$S/drc.rpt" | sort | uniq -c
"$K" pcb render --side top --zoom 1.0 -w 1800 -h 800 -o "$S/top.png" WaterControl-PCB.kicad_pcb
```

Poi aprire `top.png` con Read e guardarlo davvero.

## Come interpretare
- Atteso finché la scheda non è sbrogliata: solo `unconnected_items` (ratsnest). Tutto il resto va risolto.
- `footprint_symbol_field_mismatch` "Campo Note mancante": il footprint non ha il campo copiato dallo
  schema. Aggiungerlo con `fp.SetField("Note", v)` e **nasconderlo** (`SetVisible(False)`), altrimenti
  il testo finisce sulla serigrafia e genera decine di `silk_overlap`.
- `courtyards_overlap`: spostare con pcbnew e controllare l'ingombro con `GetCourtyard(F_CrtYd).BBox()`
  (alcuni footprint hanno l'origine sul pin 1, non al centro).
- `silk_overlap` fra etichette: spostare il campo Reference (`fp.Reference().SetPosition(...)`).
- Per i 3D: `ls "C:/Program Files/KiCad/10.0/share/kicad/3dmodels/<lib>.3dshapes" | grep <nome>`.

## Riferire
Tabella ERC / DRC / parità / non connessi, più cosa si è visto nel render. Se un numero non è zero
dire perché.

## Controllo dei modelli 3D
Fa parte della verifica standard: `"C:/Program Files/KiCad/10.0/bin/python.exe" tools/check_3d.py`.
Elenca i footprint il cui modello e' dichiarato ma assente sul disco. Riferire sempre il conteggio
e i componenti scoperti; se un componente non puo' avere il 3D dirlo esplicitamente.
