---
name: rigenera-schema
description: Come modificare schema e PCB di WaterControl-PCB tramite gli script tools/gen_control.py e tools/update_pcb.py (backup, rigenerazione, trappole pcbnew SWIG). Usare quando si aggiungono o rimuovono componenti o si cambiano footprint, reti, posizioni.
---

# Rigenerare schema e PCB

Lo schema non si modifica a mano: `tools/gen_control.py` riscrive `Control.kicad_sch` e `Power.kicad_sch`
e patcha MCU/RS485/radice partendo da un **backup**; `tools/update_pcb.py` aggiunge i footprint dalla
netlist, assegna le reti e li posiziona (dizionario `PLACE`: mm e rotazione).

## Procedura
1. Backup: copiare `*.kicad_sch *.kicad_pcb tools/*.py` in `$S/_backup_<data>/`.
2. Modificare **gli script** (chiamate `symbol(...)`, footprint, `PLACE`), non solo i file KiCad.
   Per una modifica piccola (es. cambio footprint) va bene un `sed` sui `.kicad_sch` più una patch
   pcbnew sul `.kicad_pcb`, purché lo stesso valore finisca anche negli script.
3. Rilanciare le verifiche con la skill `verifica-kicad`.
4. Aggiornare `README.md` (Reti, sezione del componente, Verifiche, Regole) e, se è una decisione, la memoria.

## pcbnew da script
Interprete: `"C:/Program Files/KiCad/10.0/bin/python.exe"`. Scrivere il codice in un file `.py` nello
scratchpad con Write, mai inline in heredoc bash (i `\n` nelle stringhe diventano newline veri).

```python
import pcbnew
from pcbnew import PCB_IO_KICAD_SEXPR
b = pcbnew.LoadBoard(p)
io = PCB_IO_KICAD_SEXPR()
nf = io.FootprintLoad("C:/Program Files/KiCad/10.0/share/kicad/footprints/Fuse.pretty", "<nome>")
nf.SetFPIDAsString("Fuse:<nome>")
# copiare Reference, Value, posizione, rotazione, layer, Path e le reti pad per pad dal vecchio
b.Remove(old); b.Add(nf); b.Save(p)
```

Trappole:
- Caricare **tutti** i footprint nuovi prima di qualsiasi `board.Remove`, altrimenti i wrapper SWIG
  successivi diventano SwigPyObject senza metodi.
- I campi aggiunti con `SetField` nascono visibili: `SetVisible(False)` su tutto tranne Reference/Value.
- `SetPath` va copiato dal vecchio footprint, altrimenti la parità schema/PCB lo vede come nuovo.
- Contorno scheda: 10..230 x 10..100 mm; tenere gli ingombri dentro 10.5..229.5 x 10.5..99.5.
- Il simbolo del DC/DC e' `KiCadGen:TEL_87-2411WI` in `libraries/KiCadGen.kicad_sym` (`WaterControl_local` cancellata il 2026-11-29).
