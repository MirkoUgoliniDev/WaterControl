# WaterControl — progetto completo (firmware + PCB)

Controllo acqua domestico: ESP32-S3 (Waveshare ESP32-S3-DEV-KIT-N16R8-U), contatore Panda
su RS485, valvola Caleffi 644 a 24 V AC con due relè e feedback optoisolato, protezione
perdite, MQTT/Home Assistant, OTA.

Questa cartella contiene i due sottoprogetti. Ognuno ha le proprie istruzioni Claude,
che restano la fonte autorevole per il suo ambito:

| Cartella | Contenuto | Istruzioni specifiche |
|---|---|---|
| `Firmware/` | ESP-IDF 6.1, target `esp32s3`, C++ RAII | `Firmware/.claude/CLAUDE.md` |
| `PCB/` | KiCad 10, schema gerarchico + PCB 140 x 85 mm | `PCB/.claude/CLAUDE.md`, `PCB/CLAUDE.md` |
| `Docs/` | documentazione di dettaglio (hardware, firmware, Home Assistant, sviluppo) e immagini del README | — |
| `scripts/` | script di repository (GitHub) | — |

Prima di lavorare in un sottoprogetto leggere il suo `CLAUDE.md` e il suo README
(`Firmware/README.md`, `PCB/README.it.md`).

## Contratto firmware ↔ PCB

La mappa GPIO è condivisa. Fonte di verità del firmware: `Firmware/main/main.cpp` e
`Firmware/docs/hardware.md`; lato scheda: foglio `PCB/MCU.kicad_sch` e `PCB/README.it.md`.

| Segnale | GPIO | Note |
|---|---|---|
| K1 direzione valvola | 5 | via PC817 U6 + ULN2003A (U3, lato 12 V) |
| K2 enable valvola | 6 | via PC817 U7 + ULN2003A (U3, lato 12 V) |
| FB_APERTA (aux) | 7 | opto U4, attivo basso |
| FB_CHIUSA (complementare) | 8 | opto U5 |
| Pulsante provisioning SW1 | 15 | cablato, non ancora gestito dal firmware |
| UART2 TX → RS485 RXD | 17 | modulo Waveshare TTL TO RS485 (C), direzione automatica |
| UART2 RX ← RS485 TXD | 18 | DE/RE non usato |
| LED WS2812B integrato | 38 | RMT; GPIO4 libero |
| Riservati | 19/20 USB, 35/36/37 PSRAM, 43/44 UART0 | non usare |

Regole:
- Un cambio di pin, tensione o componente va riportato **su entrambi i lati** nello stesso
  lavoro: `main.cpp` + `docs/hardware.md` + README firmware **e** script di generazione PCB
  (`PCB/tools/gen_control.py`, `PCB/tools/update_pcb.py`) + `PCB/README.it.md`.
  Se non è possibile, dirlo esplicitamente.
- Per controllare l'allineamento usare l'agente `coerenza-fw-pcb` (sola lettura).
- `GND` (logica) e `GNDPWR` (12 V) restano separati: sono i due lati dell'isolamento di PS1.
- Valori dei componenti e tensioni seguono i datasheet in `Firmware/docs/{Rele,MOV,Valvola,RS485Module,DCDC,Contatore}`
  (copie locali NON versionate, ignorate da `.gitignore`; link pubblici in `Docs/docLinks/README.md`):
  non cambiarli senza chiedere.

## Comandi rapidi

Firmware (dalla cartella `Firmware/`, ambiente ESP-IDF 6.1 attivo):
```
idf.py build
idf.py -p COM<X> flash monitor
tests\host\run.cmd
```

PCB (dalla cartella `PCB/`):
```
"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe" sch erc WaterControl-PCB.kicad_sch
"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe" pcb drc --schematic-parity WaterControl-PCB.kicad_pcb
```

## Skill e agenti

- Le skill di `Firmware/.claude/skills/` e `PCB/.claude/skills/` sono scoped alla loro cartella.
- Gli **agenti** dei sottoprogetti (`Firmware/.claude/agents/`, `PCB/.claude/agents/`) non
  vengono caricati quando la sessione parte dalla radice: per usarli, leggere il file `.md`
  dell'agente e passarne il contenuto come istruzioni a un subagent generico, indicando la
  cartella del sottoprogetto come directory di lavoro.
- Agente di radice: `coerenza-fw-pcb` — confronta mappa GPIO, reti e documentazione fra
  firmware e PCB.

## Percorsi

Radice del progetto: `C:\Lavori\ESP-IDF\WaterControl`, repository
`https://github.com/MirkoUgoliniDev/WaterControl` (pubblico dal 2026-11-30).
Percorsi precedenti non più validi: `C:\Lavori\ESP-IDF\WaterControl_IDF` e
`C:\Lavori\PCB\WaterControl-PCB`. Preferire percorsi relativi (`PCB/…`, `Firmware/…`);
i documenti storici in `Firmware/docs/` possono citare ancora quelli vecchi.
Librerie KiCad custom esterne: `C:\Lavori\PCB\KiCad-CustomComponents`.

## Stile

- Risposte in italiano, sintetiche, con i numeri delle verifiche (build, test host, ERC/DRC).
- Backup nello scratchpad prima di modificare `.kicad_sch`/`.kicad_pcb`.
- Non versionare `Firmware/Private/`, `build/`, `managed_components/`, `sdkconfig`, `PCB/.history/`.
