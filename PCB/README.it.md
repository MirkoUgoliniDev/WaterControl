# WaterControl-PCB — progetto KiCad 10

Lettura di un contatore d'acqua via RS485 con ESP32-S3. U1 (devkit ESP32-S3), U2 (modulo RS485), PS1 (Traco TEL 8-2411WI)
e K1/K2 (relè VE-12H-K) vengono dalla libreria di progetto **`KiCadGen`** (`KiCadGen.kicad_sym`, `KiCadGen.pretty`,
`KiCadGen.3dshapes`; sostituiti il 2026-11-29). Le librerie non più usate (Waveshare, `WaterControl_local`, `Relay`,
`Relay_THT`, `Converter_DCDC`, `LED_THT`) sono state tolte dalle tabelle del progetto. U2: pin 1 PE, 2 B-, 3 A+, 4 V (+5V), 5 T (TXD), 6 R (RXD), 7 G (GND);
pad forati sulle mezze vie del modulo; keepout di scheda `RS485_U2_no_copper_under_module` sotto il modulo.

Generato il 2026-09-07, completato il 2026-09-08 (alimentazione, relè, feedback, LED, pulsante).
Schema aggiornato il 2026-09-10 per Waveshare N16R8-U. Firmware già configurato per il WS2812B integrato su GPIO38 (driver RMT).
**Revisione corrente del 2026-09-10**: 140 x 85 mm, PS1 TEL 8-2411WI da 1,6 A a 90 gradi, passacavo RF da 4 mm fuori dall'ESP32, foro antenna abbassato e WEEE sotto U2. Nessun piano di massa. ERC, DRC, connessioni mancanti e parita schema/PCB a zero; nessuna esclusione DRC.
**Revisione del 2026-11-29**: relè K1/K2 VE-12H-K con bobina a 12 V; U3 ULN2003A spostato sul lato 12 V
(`+12V`/`GNDPWR`) e comandato dai GPIO tramite i PC817 U6/U7 (R7/R8 680 Ω), C10 100 nF/50 V su U3; PS1 con
simbolo e impronta KiCadGen (stessi pad). Piste delle reti valvola rifatte con Freerouting rispettando le regole
di isolamento del `.kicad_dru`. ERC, DRC, connessioni mancanti e parità ancora a zero.
**Finitura del 2026-11-29**: piani di massa separati `GND` (lato logica) e `GNDPWR` (ingresso 12 V) su F.Cu e B.Cu,
teardrop su pad passanti e via, angoli della scheda raggiati R 3 mm, serigrafia con sole sigle da 0,9 mm
(valori nascosti, restano su F.Fab). Dettagli nella sezione "Piani di massa e finitura".

## Struttura — fogli gerarchici

```
WaterControl-PCB.kicad_sch   radice: quattro fogli, UART / rele / feedback fra MCU, RS485 e Control
├── Power.kicad_sch          J1 12 V in, F2, D4 TVS, C6/C7, PS1 Traco TEL 8-2411WI (12->5 V isolato, 1,6 A), C8/C9, H1..H4
├── MCU.kicad_sch            U1 Waveshare ESP32-S3-DEV-KIT-N16R8-U, LED RGB onboard (GPIO38) + SW1/R6/C5 pulsante provisioning (IO15)
├── RS485.kicad_sch          U2 Waveshare TTL TO RS485 (C) + J2 Phoenix MC 1,5 5 poli passo 3,5 mm (estraibile) A+/B-/PE/+12V/0V
└── Control.kicad_sch        U6/U7 PC817 + R7/R8, U3 ULN2003A (lato 12 V) + C10, K1/K2 VE-12H-K (12 VDC) + F1, RV1/RV2 (MOV 24 V), J3/J4
                             + feedback posizione: U4/U5 PC817, R1-R4, D1/D2, C3/C4, J5      [aggiunto 2026-09-07]
```

I fori di fissaggio H1..H4 (M3 metallizzati, agli angoli) stanno in `Power.kicad_sch`.

Collegamenti fra fogli tramite **etichette gerarchiche** e pin di foglio:

| Rete radice | MCU (foglio) | RS485 (foglio) | Significato |
|---|---|---|---|
| `/UART_TX` | `RS485_TX` (output) ← U1 **IO17** | `RS485_TX` (input) → U2 RXD | UART2 del firmware, verso il modulo |
| `/UART_RX` | `RS485_RX` (input) → U1 **IO18** | `RS485_RX` (output) ← U2 TXD | dal modulo al micro |
| `/RELAY_K1` | `RELAY_K1` (output) ← U1 **IO5** | Control: `RELAY_K1` (input) → R7 → LED U6 | direzione valvola (K1, `dir_gpio`) |
| `/RELAY_K2` | `RELAY_K2` (output) ← U1 **IO6** | Control: `RELAY_K2` (input) → R8 → LED U7 | abilitazione motore (K2, `enable_gpio`) |
| `/FB_APERTA` | `FB_APERTA` (input) → U1 **IO7** | Control: `FB_APERTA` (output) ← U4 collettore | valvola aperta, attivo basso (`aux_gpio`) |
| `/FB_CHIUSA` | `FB_CHIUSA` (input) → U1 **IO8** | Control: `FB_CHIUSA` (output) ← U5 collettore | valvola non aperta, attivo basso (letto e confrontato con IO7) |

Solo nel foglio MCU: **GPIO38** pilota il WS2812B integrato nella devkit, con protocollo dedicato; D3/R5 rimossi e GPIO4 libero. **IO15** ← pulsante SW1 verso GND con
pull-up R6 10 kΩ a +3V3 e C5 100 nF (premuto = basso; da usare nel firmware per forzare il captive portal).
TX/RX UART0 (GPIO43/44) restano senza collegamenti esterni: sono condivisi con CH343P. GPIO19/20 sono condivisi con USB; GPIO35/36/37 non disponibili per la PSRAM Octal.

Alimentazioni con simboli globali: `+12V` / `GNDPWR` (lato ingresso, contatore), `+5V` / `GND` (lato logica, uscita
isolata del DC/DC), `+3V3` (generato dalla devkit, `PWR_FLAG` nel foglio MCU). **`GNDPWR` e `GND` non vanno mai uniti**:
sono i due lati dell'isolamento di PS1.

## Reti (netlist verificata)

| Rete | Nodi |
|---|---|
| `Net-(J1-Pin_1)`, `+12V` | J1.1↔F2.1; F2.2, D4.K, C6.1, C7.1, PS1.16 (+Vin), J2.4, U3.9 (COM), C10.1, K1.2, K2.2, U6.4, U7.4 |
| `GNDPWR` | J1.2, D4.A, C6.2, C7.2, PS1.1 (−Vin), J2.5, U3.8, C10.2 |
| `+5V` | PS1.9 (+Vout), C8.1, C9.1, U1.43, U2.4, C1.1, C2.1 |
| `+3V3` | U1.23, U1.24, R2.1, R4.1, R6.1 |
| `GND` | PS1.10 (−Vout), C8.2, C9.2, U1.1/2/22/44, U2.7, C1.2, C2.2, C3.2, C4.2, C5.2, SW1.1, U4.3, U5.3, U6.2, U7.2 |
| `/UART_TX`, `/UART_RX` | U1.32 (IO17)↔U2.6, U1.33 (IO18)↔U2.5 |
| `Net-(U1-GPIO15)` | U1.30, R6.2, C5.1, SW1.2 |
| `/RS485/A+`, `/RS485/B-`, `/RS485/PE` | U2.3↔J2.1, U2.2↔J2.2, U2.1↔J2.3 |

| `/RELAY_K1`, `/RELAY_K2` | U1.27 (IO5)↔R7.1, U1.28 (IO6)↔R8.1 |
| `Net-(R7-Pad2)`, `Net-(R8-Pad2)` | R7.2↔U6.1, R8.2↔U7.1 (anodo LED; catodo U6.2/U7.2 a GND) |
| `/Control/K1_DRV`, `/Control/K2_DRV` | U6.3↔U3.1, U7.3↔U3.2 (emettitore PC817 → ingresso ULN; collettore U6.4/U7.4 a +12V) |
| `Net-(U3-O1)`, `Net-(U3-O2)` | U3.16↔K1.3, U3.15↔K2.3 (bobine; pin 2 a +12V) |
| `/Control/L_FUS` | F1.1, K2.5 (COM), RV1.1 |
| `/Control/MOTORE` | K2.4 (NO), K1.5 (COM), RV2.1 |
| `/Control/APRI`, `/Control/CHIUDI` | K1.4 (NO)↔J4.2, K1.1 (NC)↔J4.3; K2.1 (NC) libero |
| `/Control/N` | J3.2, J4.1, RV1.2, RV2.2 |
| `Net-(J3-Pin_1)` | J3.1↔F1.2 |
| `/Control/L_FUS` (segue) | anche J5.1 (comune micro ausiliario) |
| `/Control/FB1_IN`, `/Control/FB2_IN` | J5.2↔R1.1, J5.3↔R3.1 |
| `Net-(D1-K)`, `Net-(D2-K)` | R1.2, D1.K, U4.1 / R3.2, D2.K, U5.1 (anodo LED opto) |
| `/Control/N` (segue) | anche U4.2, U5.2, D1.A, D2.A |
| `/FB_APERTA`, `/FB_CHIUSA` | U4.4, R2.2, C3.1, U1.29 (IO7) / U5.4, R4.2, C4.1, U1.34 (IO8) |
| `+3V3` (segue) | anche R2.1, R4.1 |

`PE` è il riferimento del lato RS485 **isolato**: non va mai unito a `GND`. Il contatore Panda ha
una sola massa (filo nero, su J2.5 `GNDPWR`), comune ad alimentazione e RS485: in installazione si mette
un **ponticello esterno J2.3–J2.5** dentro la spina di J2, senza modifiche alla scheda: filo isolato
0,25–0,5 mm² con puntalini (scavalca J2.4 a +12 V), puntalino doppio su J2.5. Dettagli e conseguenze
se manca: `../Firmware/docs/hardware.md`, sezione Collegamenti RS485. Tutti i GPIO
non collegati esternamente della devkit portano un flag "non connesso". Il pad 13
(GPIO38) raggiunge già il LED integrato; i pad 12/11/10 sono NC per la PSRAM
e non vanno riutilizzati. Per gli altri pin verificare prima i vincoli USB/console/strapping.

## Blocco di controllo valvola (`Control.kicad_sch`)

Segue `../Firmware/docs/Rele/README.md` e `../Firmware/docs/MOV/24V`:

- **K1** Fujitsu/Takamisawa **VE-12H-K** (SPDT, 5 A NO / 3 A NC a 250 V AC, bobina 12 V DC 400 Ω):
  pin 1 NC = CHIUDI, 4 NO = APRI, 5 COM dal K2; bobina sui pin 2 (+12V) e 3.
- **K2** **VE-12H-K** usato come SPST-NO: 5 COM = `L_FUS`, 4 NO = `MOTORE`, 1 NC libero. Abilita l'alimentazione
  del motore. Il firmware deve diseccitare K2, attendere, commutare K1, attendere, rieccitare K2.
  La serie VE è fuori produzione dal 2020: verificare la reperibilità. Datasheet: [`Docs/docLinks`](../Docs/docLinks/README.md) (copia locale non versionata in `../Firmware/docs/Rele/VE12H-K/`).
- **U3** ULN2003A (DIP-16) **sul lato 12 V**: GND a `GNDPWR`, `COM` a +12 V (diodi di ricircolo interni:
  **non servono diodi di flyback esterni**), OUT1/OUT2 alle bobine. IN3..IN7 e OUT3..OUT7 non connessi.
- **U6/U7** PC817 + **R7/R8** 680 Ω: GPIO5/6 → R → LED (circa 3 mA, lato `GND`); il transistor porta il +12 V
  su IN1/IN2 di U3. L'isolamento di PS1 resta intatto e la logica non cambia (GPIO alto = relè eccitato).
- **C10** 100 nF/50 V su U3 (+12V/GNDPWR). **C1** 100 nF e **C2** 100 µF/16 V restano sul 5 V: il +5V
  verso U1/U2 passa dal pad di C1.
- **F1** portafusibile 5×20 (Schurter 0031.8201 orizzontale aperto, footprint KiCad con STEP) sul circuito valvola: **T 500 mA** per la Caleffi 644 a 24 V AC (8 VA = 0,33 A).
- **RV1/RV2** TDK SIOV **S14K30** (30 Vrms / 38 Vdc): RV1 sull'alimentazione valvola (L_FUS–N), RV2 sul
  carico (MOTORE–N). Con valvola a 230 VAC vanno sostituiti (S14K275) e vanno riviste le distanze.
- **J3** 2 poli (L/+ , N/−), **J4** 3 poli (comune, APRI, CHIUDI): basi Phoenix Contact MC 1,5/x-G-3,5 orizzontali, passo 3,5 mm,
  estraibili (footprint `Connector_Phoenix_MC:PhoenixContact_MC_1,5_x-G-3.5_1x0x_P3.50mm_Horizontal`, STEP presente;
  8 A / 160 V con spina MC 1,5/x-ST-3,5).

### Feedback di posizione (optoisolato)

Dal datasheet Caleffi 644 (copia locale non versionata `docs/Valvola/Caleffi/H0013625.pdf`, pag. 3 e 11-14; link in [`Docs/docLinks`](../Docs/docLinks/README.md)): fili 1 Blu = comune,
2 Nero = CHIUDI, 3 Marrone = APRI (con fine corsa interni che tolgono alimentazione al motore);
fili 4 Rosso / 5 Bianco / 6 Verde = **microinterruttore ausiliario in scambio**, 0,8 A a 230 V, che si
chiude a circa l'80 % di apertura. Alimentazione 24 V AC 8 VA (versioni 6442x4/6442x8, 6443x4/6443x8);
tempo di corsa 40 s (10 s per le versioni con asterisco). **Attenzione**: il 644246 del link in
`info.txt` è la versione **230 V**; a 24 V corrispondono 644244 / 644248.

Circuito, due canali identici:

- **J5** 3 poli (Phoenix MC 1,5 estraibile): 1 = comune del micro (riceve `L_FUS`, il 24 V AC a valle del fusibile), 2 = NO → canale
  APERTA, 3 = NC → canale CHIUSA (= non aperta). Verificare con il tester quale filo è il comune.
- Lato valvola: **R1/R3** 4,7 kΩ 0,5 W (If ≈ 4,8 mA) → LED del **PC817** (U4/U5) → `N`;
  **D1/D2** 1N4148 antiparallelo al LED (tensione inversa max 6 V).
- Lato ESP32: emettitore a GND, collettore al GPIO con pull-up **R2/R4** 22 kΩ a +3V3 e **C3/C4** 4,7 µF
  (τ ≈ 100 ms: filtra le semionde a 50 Hz, il GPIO resta basso finché il contatto è chiuso).
  Segnali **attivi bassi**; ritardo alla salita ≈ 300 ms. Entrambi bassi o entrambi alti persistenti = anomalia; il firmware attende 400 ms stabili per non scambiare l’assestamento RC per un guasto.
- Isolamento 5 kV fra i due lati. Con valvola a 230 V AC: R1/R3 = 47 kΩ 2 W e distanze ≥ 8 mm.

K1/K2 usano `KiCadGen:VE12H-K` (simbolo, impronta e STEP generati da KiCadGen). Fori e posizioni dei pin
controllati sul disegno del datasheet (pag. 5, vista dal basso): 3 fori Ø 1,2 mm (1, 4, 5) e 2 fori Ø 1,0 mm
(bobina 2, 3), corpo 20,5 × 10,5 mm. Le piste delle bobine (+12V) e dei contatti (24 V AC) restano a 2 mm,
come richiesto dal `.kicad_dru`.

## Alimentazione (`Power.kicad_sch`)

- Alimentatore esterno 12 V DC stabilizzato, almeno 2 A. J1 -> F2 T1,25 A -> D4/C6/C7 -> PS1.
  Il contatore su J2 resta alimentato direttamente dal 12 V; la valvola ha il suo circuito 24 VAC.
- **PS1 Traco TEL 8-2411WI: ingresso 9-36 V, uscita 5 V / 1,6 A, 8 W, isolamento 1500 VDC.**
  Pin 16 +Vin, 1 -Vin, 9 +Vout, 10 -Vout; pin 7 e 8 NC. Nessun comando Remote.
  Simbolo e impronta `KiCadGen:TEL_87-2411WI` (dal 2026-11-29; stessi pad della vecchia impronta, ruotati,
  piste invariate). Nel simbolo +Vin (pin 16) sta a destra insieme alle uscite: è collegato con un simbolo +12V.
  I pin del simbolo sono passivi, quindi `+5V` e `GND` hanno un `PWR_FLAG` (#FLG04/#FLG05).
  Fori dell'impronta KiCadGen 0,75 mm (prima 0,9 mm): stimati dal generatore, da confrontare con il disegno Traco.
- Corpo nominale 23,8 x 13,7 x 8,0 mm (datasheet Traco 2024-08-07, pag. 4); courtyard conservativo; due file distanti 10,16 mm,
  passo 2,54 mm, fori 0,9 mm per terminali nominali 0,5 mm. Numerazione top-view DIP-16.
  Modello 3D: `libraries/KiCadGen.3dshapes/TEL_87-2411WI.step`. Prima: STEP locale dimensionale (`WaterControl.3dshapes`).
- Carico stimato sul 5 V circa 0,6-0,65 A (le bobine dei relè, 2 × 30 mA, ora stanno sul 12 V). Verificare sul prototipo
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
Rapporto di aggiornamento: `ps1-upgrade-2026-09-10/summary.json`.
Correzione successiva delle quote del corpo: `ps1-dimensions-2026-09-10/summary.json`;
pad, fori, piste e courtyard invariati. La vecchia misura 24,1 x 14,0 x 8,5 mm apparteneva al datasheet precedente.

## Scheda e sbroglio corrente: revisione API conclusa

Contorno **140 x 85 mm**, da (10,10) a (150,95). Ingresso a sinistra, I/O a destra,
USB ESP32 accessibile sul bordo sinistro. Dal 2026-11-29 ci sono i piani `GND` e `GNDPWR` (vedi sotto); keepout conservati.

- PS1 TEL 8-2411WI con origine (46,11;78,58), ruotato 90 gradi, centro corpo (55;73,5): ingresso a sinistra, uscita a destra.
- D4 a (27,73), C6 a (34,84), C7 a (35,73), C9 a (74,68): gruppo riposizionato
  per il nuovo PS1, mantenendo spazio sotto F2. C8 resta a (73,61).
- H6: passacavo NPTH **4 mm** per il cavo d'antenna a **(77,6;41)**, subito a destra della devkit U1 e vicino al connettore
  d'antenna del WROOM-1U (spostato il 2026-11-30, prima era a (76;75,5)). Le piste GNDPWR e +12V (B.Cu) e FB_APERTA (F.Cu)
  girano attorno al foro, tracciate a mano con sole curve a 45 gradi (una diagonale dal bus, poi la corsia accanto al foro):
  +12V resta a 2 mm dai pad logici di R7/R8. Etichetta sul retro.
- H5: antenna NPTH **8,5 mm provvisorio** a (76;86,5), con area libera da rame di diametro
  14 mm per dado/rondella, separata dai condensatori. Verificare sul connettore reale prima della fabbricazione.
- WEEE ufficiale a (78,16). U2 a (109,18,5), 180 gradi; U3 a (108,7;40,54), 0 gradi (lato 12 V);
  U6/U7 a (96,2;35,35)/(96,2;41); R7/R8 a (84;35,35)/(84;41); K1/K2 a (127,88;40,5)/(127,88;57,5); C10 a (115,7;61,5).
- Segnali logici/RS485/feedback 0,40 mm; 3V3 0,50 mm; alimentazioni e potenza 1,00 mm.
  Via 0,8/0,4 mm. Classi e distanze fra domini conservate; GND, GNDPWR, PE e valvola separati.
- **354 segmenti, 16 via**, dopo aggiornamento PS1.
  Zero curve libere a 90 gradi; le giunzioni dentro piazzole/via non sono curve libere.
- **194 identita di pad fuori da PS1 conservate**; i sei pad di PS1 sono sostituiti con la nuova piedinatura.
  Fori e altri componenti conservati dalle ultime modifiche salvate dall utente.
- DRC: 0 violazioni, 0 collegamenti mancanti, 0 differenze schema/PCB, **0 esclusioni**.
  Rimossa la precedente eccezione H6/U1: il foro e ora all'esterno del modulo.
- ERC: 0 violazioni. Modelli 3D presenti per 40/40 componenti fisici (2026-11-29).
  U1, U2, PS1, K1 e K2 usano i modelli KiCadGen: non sostituiscono la misura del pezzo.

Backup, verifiche e immagini: `ps1-upgrade-2026-09-10/before/`, `final-drc.json`, `final-erc.rpt`,
`summary.json`, `top.png`, `tracks.png`. Revisioni `refined-*`, `compact-*`, `manual-*` e `routing-*` storiche.
Script di questa lavorazione: `tools/upgrade_ps1.py`, `tools/upgrade_ps1_finalize.py`.
La precedente revisione `api-finish-2026-09-10` resta storica.
Non rilanciare preparazioni/importazioni o vecchi script sul PCB corrente: ripristinano snapshot.

## Verifiche precedenti del posizionamento (2026-09-10)

ERC 0; DRC geometrico 0; parita schema/PCB 0; 86 connessioni da sbrogliare.
Ultimo controllo del posizionamento I/O: `placement-io-2026-09-10/erc.rpt` e `drc.json`.
198 identita di pad e relative reti invariate rispetto al backup; 35 componenti fisici con modelli
3D presenti. Render top in `placement-io-2026-09-10/top.png`; backup in `before/`.
`tools/place_io_edges.py` riproduce questa disposizione dal backup e rifiuta schede con piste o reti modificate.
Reti funzionali confrontate con il PCB precedente: identiche escluso il ramo D3/R5.
Modello U1 adattato, modulo RF semplificato: misure e ingombro antenna/cavo da verificare sul pezzo.

### Verifiche eseguite alla generazione (KiCad 10.0.6, riga di comando)

- ERC sull'intera gerarchia (5 fogli): **0 violazioni**.
- Netlist: 39 componenti, reti come sopra; pad della scheda = netlist (198 pad verificati, inclusi NPTH senza rete), parità schema/PCB 0.
- DRC: **0 violazioni**; 86 collegamenti da sbrogliare (ratsnest), attesi.
- Export STEP: **tutti i modelli risolti** (35 componenti su 35, i fori H1..H4 esclusi). F1/F2 sono passati
  al 2026-09-08 dal clip Littelfuse 100 (senza 3D) al `Fuseholder_Cylinder-5x20mm_Schurter_0031_8201_Horizontal_Open`
  (con STEP); per fare spazio F1 → (177, 82), F2 → (34.5, 91), D4 → (70, 84). DRC/parità rifatti: 0.
- La scheda è stata scritta dall'API `pcbnew` di KiCad, non da un template testuale, quindi i
  footprint coincidono con le librerie (nessun `lib_footprint_mismatch`).

## Regole di progetto

- **Connettori estraibili con 3D** (scelta dell'utente, 2026-09-08): passo 3,5 mm →
  `Connector_Phoenix_MC:PhoenixContact_MC_1,5_N-G-3.5_1x0N_P3.50mm_Horizontal` (N = 2..5, base per spina
  MC 1,5/N-ST-3,5); passo 5 mm se serve più corrente →
  `Connector_Phoenix_MSTB:PhoenixContact_MSTB_2,5_N-GF_1x0N_P5.00mm_Horizontal_ThreadedFlange` (spina MSTB 2,5/N-STF).
  In questa scheda J2, J3, J4, J5 usano gli MC 3,5 mm; J1 (12 V in) resta morsettiera a vite MKDS 1,5 passo 5 mm.
  Posizioni correnti: tabella nella sezione Scheda; mantenere gli innesti J2/J3/J4/J5 sul lato destro.

- **Ogni componente deve avere il modello 3D; se non e' possibile va segnalato.** La riga `(model ...)`
  nel footprint non basta: il file STEP puo' mancare. Verifica con `tools/check_3d.py`
  (`"C:/Program Files/KiCad/10.0/bin/python.exe" tools/check_3d.py`) oppure con
  `kicad-cli pcb export step` leggendo le righe "File not found".
  Situazione al 2026-09-08: **35 componenti su 35 con 3D verificato** (fori H1..H4 esclusi), export STEP
  senza errori. K1/K2 risolti col modello orfano della serie G2RL, PS1 con un segnaposto dimensionale.
- Quando un componente non ha proprio un modello, generare il segnaposto con
  `python tools/make_box_step.py OUT.step NOME X0 Y0 Z0 X1 Y1 Z1` (quote dal datasheet, coordinate del
  modello 3D: Y invertita rispetto al footprint) e **dirlo all'utente**: è un ingombro, non il modello reale.
- Ogni modifica: ERC, DRC con `--schematic-parity`, render `pcb render` per il controllo visivo.

## Piani di massa e finitura (2026-11-29)

- Zone `GND_top`/`GND_bottom` (rete `GND`) sul lato logica e `GNDPWR_top`/`GNDPWR_bottom` (rete `GNDPWR`) sull'ingresso 12 V.
  Distanza zona 0,3 mm, spessore minimo 0,25 mm, collegamento ai pad con scarichi termici (0,4 mm / razze 0,5 mm),
  isole senza pad rimosse. Nessun piano sul lato valvola né sul lato RS485 isolato.
- Le distanze fra domini vengono dal `.kicad_dru`: 2 mm fra `GND` e `GNDPWR` e verso il lato valvola.
  Due regole nuove tengono `GND` e `GNDPWR` a 2 mm dai fori di fissaggio metallizzati H1..H4
  (`Isolation Mechanical / LogicPower` e `/ Primary12V`): con un contenitore metallico le viti non avvicinano i due lati.
- Niente rame sotto i fotoaccoppiatori fra le due file di pin (U4/U5: `GND` fino a y 65; U6/U7: `GND` fino a x 97,8).
- Area regola `Bus12V_no_GND_pour_on_top` su F.Cu: segue il bus `+12V`/`GNDPWR` che corre su B.Cu dentro la zona logica,
  così il piano `GND` superiore non lo copre. Le piste possono attraversarla. Se si sposta il bus va rigenerata.
- Teardrop abilitati su 215 pad passanti e via; KiCad li ricalcola con il riempimento delle zone (tasto B).
- Contorno 140 x 85 mm con angoli raggiati R 3 mm.
- Piste: `RELAY_K1`/`RELAY_K2`, feedback, `+3V3`, `UART_RX` e reti valvola rifatte con Freerouting
  (totale 2052 mm e 15 via, prima 2112 mm e 18 via).
- Dopo ogni modifica alle piste: riempire le zone (B) e rilanciare il DRC.

## File di produzione (2026-11-29)

- `fabrication/jlcpcb/`: zip con Gerber e forature per JLCPCB (solo PCB) e `README.md` con i parametri d'ordine.
  Vanno rigenerati dopo ogni modifica al PCB (comandi nel README della cartella).
- **U1**: fori portati a 1,0 mm e pad a 1,5 mm (impronta di libreria e scheda) per le strip a passo 2,54 mm.
  L'impronta generata da KiCadGen aveva fori da 0,5 mm: se la si rigenera da KiCadGen la modifica va rifatta.
  Pad da 1,5 mm e non 1,7 mm perché `RELAY_K1`/`RELAY_K2` corrono su B.Cu lungo la fila alta di U1.
- **PS1**: fori lasciati a 0,75 mm (scelta di Mirko).
- **PS1, datasheet Traco ("Avoid routing PCB traces under the converter")**, 2026-11-30: sul lato superiore sotto il corpo
  restano solo i sei pad. Le piste `+12V` e `GNDPWR` verso i pin 16 e 1 sono passate su B.Cu, la pista `GND` verso il pin 10
  scende su B.Cu con un via in (64,27;65,50), e l'area regola `PS1_no_copper_on_top_under_converter` (F.Cu) vieta piste e
  riempimento sotto il corpo. Sul lato inferiore i piani restano, separati dalla barriera `PS1_TEL8_isolation_barrier`.
- Verifica firmware ↔ PCB del 2026-11-29: GPIO 5/6/7/8/15/17/18/38 coincidono con `main.cpp`;
  relè attivi alti, feedback attivi bassi, `settle_ms` 20 ms contro 10 ms di attrazione del VE-12H-K.

## Come proseguire

1. Aprire `WaterControl-PCB.kicad_pro`. La libreria di progetto `KiCadGen` compare già nei selettori.
2. Firmware: WS2812B integrato già pilotato su GPIO38 tramite `led_strip`/RMT; GPIO4 libero. `aux_gpio` legge FB_APERTA (IO7) e `aux_complement_gpio` legge FB_CHIUSA (IO8), con confronto filtrato e diagnostica. Il pulsante IO15 resta da gestire.
3. Nel foglio Control: verificare dimensioni MOV (footprint D15,5 / 7,5 mm), confermare il comune del micro ausiliario,
   se 230 VAC: creepage ≥ 8 mm fra lato bobina e contatti, eventuale fresatura, niente rame sotto i relè.
4. Dopo modifiche allo schema, aggiornare con `F8` e verificare le piste e le zone esistenti; ripetere ERC/DRC con parita.
5. Prima di ordinare: i controlli fisici elencati nei README delle due librerie
   (calibro sul land pattern, tensione di isolamento del modulo).

## Riordino alimentazione del 2026-09-10

J1 alzato di 3,5 mm: centro corpo allineato al portafusibile F2 (y59 mm).
D4, C6, C7 ruotati di -90 gradi e allineati con il centro di PS1 a y73,5 mm;
C8 e C9 centrati sulla verticale x74,25 mm. Collegamenti locali rifatti con
piste da 1 mm e svolte a 45 gradi. Fori, USB, PS1 e restante disposizione invariati.
Nessun piano di massa. Pad e reti invariati; ERC/DRC/parita/non connessi a zero.
Stato corrente, backup e immagini in `power-tidy-2026-09-10/`;
le coordinate del precedente aggiornamento PS1 sono storiche per J1/D4/C6/C7/C9.

## Modello TRACO aggiornato (2026-09-11)

Fino al 2026-11-28 PS1 usava `WaterControl.3dshapes/TEL_8-2411WI.wrl`, con STEP omonimo
(ora `libraries/KiCadGen.3dshapes/TEL_87-2411WI.*`; i vecchi file sono stati cancellati).
Corpo metallico 23,8 x 13,7 x 8 mm, base isolante, sei terminali diametro 0,5 mm
e sporgenza 3,8 mm. Raccordi superiori R2 mm ed etichetta TRACO sono dettagli
visivi approssimati, non quotati dal disegno. Ricostruzione parametrica, non CAD ufficiale.
Sostituisce il precedente `TEL_8WI_envelope.step` nel riferimento del footprint.
Copie STEP/WRL/FCStd e anteprima nella cartella CustomComponents/TRACO -TEL 8-2411WI
indicata da Mirko. Backup precedente e controlli in `traco-3d-2026-09-11/`.
Geometria PCB, posizione componenti, pad, reti e piste invariati; ERC/DRC/parita a zero.

## Visualizzazione U2 aggiornata (2026-09-11)

Il modello RS485 nella libreria CustomComponents e ora una ricostruzione da foto ufficiali:
basetta nera, castellature dorate, trasformatore, integrati, LED e minuteria SMD.
Ingombro conservato 42,8 x 15,2 x 4,75 mm; dettagli interni approssimati.
Il progetto usa lo stesso riferimento STEP di prima, senza modifiche a pad o piste.
Backup, anteprima e verifiche: `rs485-3d-2026-09-11/`.

Generatori 3D nelle cartelle dei componenti: `WAWESHARE/TTL-To-RS485/script/`
e `TRACO -TEL 8-2411WI/script/`. Istruzioni in ciascun `script/README.txt`.
