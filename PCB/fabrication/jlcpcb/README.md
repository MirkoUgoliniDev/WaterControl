# WaterControl PCB v0.1 — file di produzione per JLCPCB (solo PCB)

Generati il 2026-11-30 da `PCB/WaterControl-PCB.kicad_pcb` con `kicad-cli` (KiCad 10.0.8).
Prima dell'esportazione: ERC 0, DRC 0 violazioni, 0 collegamenti mancanti, parità schema/PCB 0.

## Cosa caricare

Caricare **`WaterControl-PCB-v0.1-JLCPCB.zip`** su <https://cart.jlcpcb.com/quote>.

Lo zip contiene 9 Gerber (RS-274X, estensioni Protel, senza attributi X2) e 2 file di foratura Excellon:

| File | Strato |
|---|---|
| `WaterControl-PCB-F_Cu.gtl` / `-B_Cu.gbl` | rame superiore / inferiore, con piani `GND` e `GNDPWR` riempiti e teardrop |
| `WaterControl-PCB-F_Mask.gts` / `-B_Mask.gbs` | solder mask |
| `WaterControl-PCB-F_Silkscreen.gto` / `-B_Silkscreen.gbo` | serigrafia (già ritagliata sulle aperture della mask) |
| `WaterControl-PCB-F_Paste.gtp` / `-B_Paste.gbp` | pasta saldante: serve solo per uno stencil, c'è un solo componente SMD (D4) |
| `WaterControl-PCB-Edge_Cuts.gm1` | contorno 140 x 85 mm, angoli raggiati R 3 mm |
| `WaterControl-PCB-PTH.drl` | 216 fori metallizzati (200 pad + 16 via) |
| `WaterControl-PCB-NPTH.drl` | 4 fori non metallizzati (2 x 2,7 mm portafusibili, 4 mm passacavo del cavo d'antenna accanto a U1, 8,5 mm antenna) |

`drill-maps/` contiene le mappe di foratura in PDF, solo per consultazione: non vanno caricate.

## Parametri da scegliere nell'ordine

| Voce | Valore |
|---|---|
| Base Material | FR-4 |
| Layers | 2 |
| Dimensions | 140 x 85 mm (rilevate dai Gerber) |
| PCB Qty | 5 (minimo) |
| Product Type | Industrial/Consumer electronics |
| Different Design | 1 |
| Delivery Format | Single PCB |
| PCB Thickness | 1,6 mm |
| PCB Color | a scelta (i render del progetto sono verdi) |
| Silkscreen | bianco |
| Surface Finish | HASL lead-free (oppure ENIG, più costoso; HASL con piombo è il più economico) |
| Outer Copper Weight | 1 oz |
| Via Covering | Tented |
| Min via hole / diameter | 0,4 mm / 0,8 mm: dentro lo standard |
| Board Outline Tolerance | standard |
| Castellated Holes / Gold Fingers | No |
| Remove Mark (numero d'ordine) | a scelta: JLCPCB stampa il proprio numero d'ordine sulla serigrafia se non lo si toglie |
| PCB Assembly | **No** |
| Stencil | No (montaggio a mano, componenti quasi tutti passanti) |

## Dati della scheda rispetto ai limiti JLCPCB (2 strati)

| Parametro | Scheda | Minimo JLCPCB |
|---|---|---|
| Pista più stretta | 0,30 mm | 0,127 mm |
| Distanza minima fra rame | 0,25 mm (2 mm fra i domini isolati) | 0,127 mm |
| Via | 0,8 mm con foro 0,4 mm | 0,45 mm con foro 0,2 mm |
| Foro più piccolo | 0,4 mm | 0,2 mm |
| Anello di rame minimo | 0,15 mm (via dei fori di fissaggio) | 0,125 mm |
| Rame - bordo scheda | 0,5 mm | 0,3 mm |
| Testo serigrafia più piccolo | 0,85 mm, tratto 0,15 mm | 0,8 mm, tratto 0,15 mm |

## Controlli da fare nell'anteprima di JLCPCB

1. Dimensioni rilevate: 140 x 85 mm, 2 strati.
2. Nell'anteprima si vedono i due piani di massa separati (in basso a sinistra `GNDPWR`, attorno all'ESP32 `GND`)
   e la scritta "WaterControl v0.1" sotto PS1.
3. Fori di U1 (due file da 22, passo 2,54 mm) da 1,0 mm; fori di fissaggio agli angoli da 3,2 mm.

## Note prima dell'ordine

- **U1**: fori da 1,0 mm e pad da 1,5 mm, per strip a passo 2,54 mm (la devkit si inserisce su strip femmina
  o si salda passante). L'impronta KiCadGen originale aveva fori da 0,5 mm, troppo stretti per le strip.
- **PS1**: fori da 0,75 mm per terminali da 0,5 mm (scelta confermata; il gioco è ridotto).
  Come chiede il datasheet Traco, sul lato componenti sotto il convertitore non c'è rame: solo i sei pad.
- **K1/K2 VE-12H-K**: serie fuori produzione dal 2020, verificare la reperibilità dei relè prima di ordinare le schede.
- **Antenna**: foro da 8,5 mm provvisorio, da confrontare con il connettore reale.
- La scheda è un prototipo non certificato: collaudare al banco prima dell'installazione.

## Rigenerare i file

```powershell
cd C:\Lavori\ESP-IDF\WaterControl\PCB
$k = "C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"
& $k pcb drc --refill-zones --save-board --schematic-parity WaterControl-PCB.kicad_pcb
& $k pcb export gerbers -o fabrication\jlcpcb\gerbers --layers "F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,F.Paste,B.Paste,Edge.Cuts" --no-x2 --no-netlist --subtract-soldermask --check-zones WaterControl-PCB.kicad_pcb
& $k pcb export drill -o fabrication\jlcpcb\gerbers\ --format excellon --drill-origin absolute --excellon-units mm --excellon-zeros-format decimal --excellon-oval-format alternate --excellon-separate-th WaterControl-PCB.kicad_pcb
```

Poi comprimere il contenuto di `gerbers\` (senza sottocartelle) nello zip.
