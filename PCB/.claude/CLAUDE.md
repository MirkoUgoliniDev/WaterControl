# WaterControl-PCB — istruzioni di progetto

Scheda KiCad 10 per il firmware `C:\Lavori\ESP-IDF\WaterControl\Firmware` (ESP32-S3, contatore Panda RS485,
valvola Caleffi 644 a 24 V AC con due relè, feedback opto, MQTT/HA). Leggere `README.md` prima di toccare
schema o PCB: elenca fogli, reti, decisioni e verifiche.

## Regole fisse
- **Bidone barrato WEEE sulla serigrafia del PCB** (preferenza di Mirko, 2026-09-10): mantenere `LOGO1`,
  footprint `Symbol:WEEE-Logo_5.6x8mm_SilkScreen`, su `F.SilkS`, attualmente al centro (164, 91) mm vicino
  alla scritta WaterControl. Tenerlo visibile e leggibile, libero da componenti, pad e testi. E' sola
  grafica senza pad o 3D, solo PCB, esclusa da BOM e file di posizionamento, con riferimento e valore
  nascosti. Conservarlo senza duplicati nelle rigenerazioni tramite `tools/add_weee_logo.py`
  (`ensure_weee_logo`), gia' integrato negli script di aggiornamento PCB. Verificarlo nel render top.
- **Footprint sempre con modello 3D, e se non e' possibile segnalarlo.** Non basta la riga `(model ...)`
  nel `.kicad_mod`: il file STEP puo' non esistere. Verificare con `tools/check_3d.py` (interprete KiCad)
  o con `kicad-cli pcb export step` leggendo le righe "File not found". Se per un componente non esiste
  nessun footprint con 3D, dirlo esplicitamente all'utente nella risposta e annotarlo nel README; in
  ultima istanza generare un segnaposto dimensionale con `tools/make_box_step.py` dalle quote del
  datasheet, dichiarandolo come tale. Stato al 2026-09-08: 37 su 37 con 3D. Connettori estraibili: passo 3,5 mm
  `Connector_Phoenix_MC:PhoenixContact_MC_1,5_N-G-3.5_1x0N_P3.50mm_Horizontal` (J2..J5), passo 5 mm
  `Connector_Phoenix_MSTB:PhoenixContact_MSTB_2,5_N-GF_1x0N_P5.00mm_Horizontal_ThreadedFlange`. Fusibili 5x20:
  `Fuse:Fuseholder_Cylinder-5x20mm_Schurter_0031_8201_Horizontal_Open`. Eccezioni solo se un footprint
  con 3D non esiste (K1/K2 G2RL, PS1 Traco), da scrivere nel README.
- Lo schema è **generato da script** (`tools/gen_control.py`, `tools/update_pcb.py`): ogni modifica va
  riportata anche negli script, altrimenti la rigenerazione la cancella.
- `GND` (logica) e `GNDPWR` (12 V) non si uniscono mai: sono i due lati dell'isolamento di PS1.
- Mappa GPIO = `../Firmware/main/main.cpp` (IO38 LED WS2812B integrato U1.13, IO4 libero, IO5 K1, IO6 K2, IO7 FB_APERTA, IO8 FB_CHIUSA,
  IO15 pulsante, IO17/IO18 UART2 RS485). Non cambiarla senza allineare il firmware.
- Tensioni e parti seguono i datasheet in `../Firmware/docs/{Rele,MOV,Valvola,RS485Module}`:
  non cambiare valori senza chiedere.
- Dopo ogni modifica: ERC, DRC con `--schematic-parity`, render top; riferire i numeri (0/0/0).
  Fare un backup dei `.kicad_sch`/`.kicad_pcb` nello scratchpad prima di scrivere.

## Strumenti
- `kicad-cli`: `C:\Program Files\KiCad\10.0\bin\kicad-cli.exe`
- Python con pcbnew: `C:\Program Files\KiCad\10.0\bin\python.exe`
- Librerie: `C:\Program Files\KiCad\10.0\share\kicad\{footprints,3dmodels,symbols}`
- Librerie custom (U1 devkit, U2 Waveshare): `C:\Lavori\PCB\KiCad-CustomComponents`

## Skill e agenti di progetto
- Skill `verifica-kicad`: ERC/netlist/DRC parità/render, come leggere gli errori.
- Skill `rigenera-schema`: procedura script + trappole pcbnew SWIG.
- Skill `footprint-3d`: scelta e verifica dei footprint con STEP.
- Agente `verificatore-kicad`: revisione di sola lettura.
- Agente `pcbnew-scripter`: modifiche al PCB via API pcbnew.

## Stile
Risposte in italiano, telegrafiche, con i numeri delle verifiche. L'utente non guarda KiCad
mentre lavoro: descrivere cosa è cambiato e dove.
