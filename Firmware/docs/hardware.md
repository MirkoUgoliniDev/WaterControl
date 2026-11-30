# Hardware e collegamenti

## Requisiti

- **Waveshare ESP32-S3-DEV-KIT-N16R8-U, SKU 34549**, con modulo
  **ESP32-S3-WROOM-1U-N16R8**, antenna esterna, **16 MB Flash Quad SPI e 8 MB PSRAM Octal**
- modulo isolato **Waveshare TTL TO RS485 (C)**, con direzione automatica
- due relè Fujitsu/Takamisawa VE-12H-K con bobina a 12 V (K1 direzione, K2 abilitazione) pilotati da ULN2003A
  sul lato 12 V, comandato dai GPIO tramite due fotoaccoppiatori PC817 (U6/U7)
- alimentazione stabile per ESP32-S3, modulo RS485 e circuito di comando del relè
- protezioni da sovratensione e cortocircuiti
- rete Wi-Fi locale per l'integrazione MQTT con Home Assistant

## Memoria del modulo

Il componente `U1` dello schematico WaterControl-PCB è la devkit Waveshare completa,
con due header da 22 contatti. Il modulo WROOM-1U-N16R8 è montato sulla devkit:
il suo pinout non va confuso con quello dei 44 contatti della scheda.
Identificazione e fonti ufficiali sono raccolte nella
[scheda tecnica N16R8-U](ESP32-S3/Waweshare/Waveshare_ESP32-S3-DEV-KIT-N16R8-U_Caratteristiche.md).

Il firmware è configurato di conseguenza (`sdkconfig.defaults`):

| Voce | Valore | Nota |
|---|---|---|
| Flash | 16 MB Quad SPI, DIO a 80 MHz | `CONFIG_ESPTOOLPY_FLASHSIZE_16MB`, `CONFIG_ESPTOOLPY_FLASHMODE_DIO` |
| Partizioni | 2 slot OTA da 4 MiB + 7,875 MiB di storage | `partitions.csv` |
| PSRAM | **8 MB, Octal a 80 MHz** | `CONFIG_SPIRAM_MODE_OCT`, `CONFIG_SPIRAM_SPEED_80M` |
| Buffer Wi-Fi/lwIP | preferibilmente in PSRAM | `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` |
| DRAM interna riservata | 32 KB | serve a DMA e mbedTLS, che devono restare interni |

Al primo avvio verificare nei log il riconoscimento di **16 MB Flash e 8 MB PSRAM**.
La PSRAM Octal è una caratteristica della variante scelta. In caso di errore,
controllare marcatura, alimentazione e configurazione; non passare a Quad per
aggirare il problema su una N16R8-U. I GPIO35/36/37 sono riservati alla PSRAM.

## Schema hardware corretto

```text
Home Assistant / MQTT Broker
            |
            v
      ESP32-S3
      |---------------------------|
      |                           |
      |-- UART2 / RS485 module --> Contatore idrico
      |-- GPIO --> Relè --> Valvola idraulica
      |-- GPIO --> LED RGB WS2812 di stato
      `-- 3.3V / GND / alimentazione
```

## Collegamenti RS485

- GPIO17 (P1.10, TX UART2) verso RXD del modulo RS485; GPIO18 (P1.11, RX UART2) da TXD
- il modulo Waveshare TTL TO RS485 (C) gestisce automaticamente la direzione e non richiede DE / RE
- A/B del bus RS485 collegati al contatore
- terminazione 120 Ω se richiesta dal bus
- cavo Panda a 4 fili sul morsetto estraibile J2 (Phoenix MC 1,5, 5 poli, passo 3,5 mm, bordo destro):

  | Polo | Segnale | Filo |
  |---|---|---|
  | J2.1 | A+ | giallo |
  | J2.2 | B- | verde |
  | J2.3 | PE (massa lato bus del modulo RS485) | ponticello verso J2.5 |
  | J2.4 | +12 V | rosso |
  | J2.5 | 0 V (`GNDPWR`) | nero + ponticello |

- il contatore ha una sola massa (filo nero), comune ad alimentazione e RS485: fare un
  **ponticello J2.3 - J2.5** dentro la spina di J2, cosi' il lato bus del modulo ha lo stesso
  riferimento del contatore. L'ESP32 resta isolato (PS1 verso il 12 V, modulo RS485 verso il bus).
  - Spezzone di filo **isolato** 0,25-0,5 mm² (circa 7 mm fra i poli) con puntalini; scavalca J2.4
    (+12 V): niente parti scoperte e niente jumper a passo 2,54 mm.
  - In J2.5 entrano il nero del contatore e il ponticello: usare un **puntalino doppio** 2 x 0,5 mm².
  - Senza ponticello il lato bus del modulo resta flottante rispetto al contatore: con cavo corto
    di solito funziona, ma il modo comune non e' controllato (errori CRC/timeout con disturbi o cavi
    lunghi, scarica dei transitori attraverso le protezioni del ricetrasmettitore).

`UART_NUM_2` è instradata sui GPIO17/18 tramite `uart_set_pin()` e GPIO matrix:
le etichette U1TXD/U1RXD del pinout indicano funzioni alternative, non un vincolo
a usare UART1. DE/RE è `GPIO_NUM_NC`; GPIO21 non è impegnato da questa interfaccia.

## Collegamenti valvola via relè

- GPIO del microcontrollore pilota il relè
- il relè apre o chiude il circuito di comando della valvola
- la valvola non va collegata direttamente al GPIO, ma tramite relè o driver di potenza
- eventuale feedback di stato da GPIO di ingresso
- diodi di ricircolo: quelli interni dell'ULN2003A (pin COM a +12 V), nessun diodo esterno

### Relè previsti

Il circuito usa due relè elettromeccanici con **bobina a 12 V DC** (VE-12H-K, 400 Ω, circa 30 mA):

- **K1 SPDT/1CO**: seleziona la direzione, con `NC = CHIUDI` e `NO = APRI`;
- **K2 SPST-NO**: abilita o interrompe l'alimentazione del motore.

Le bobine sono alimentate dal **+12 V d'ingresso** (lato `GNDPWR` di PS1) e pilotate
tramite **ULN2003A**, che sta anch'esso sul lato 12 V. I GPIO non toccano il lato 12 V:
GPIO5/GPIO6 → R7/R8 680 Ω → LED dei **PC817 U6/U7** (circa 3 mA, lato `GND`); il transistor
del PC817 porta il +12 V sull'ingresso IN1/IN2 dell'ULN2003A. Così l'isolamento di PS1 resta
intatto e la logica non cambia: GPIO alto = relè eccitato. Il pin `COM` dell'ULN2003A va a +12 V
per usare i diodi interni di protezione; C10 100 nF/50 V disaccoppia U3 sul +12 V.
La tensione della bobina (12 V DC) è indipendente dalla tensione commutata dai
contatti, che può essere 24 V AC/DC oppure 220/230 V AC solo se il relè, il
PCB e le protezioni sono dimensionati per quel caso.

Relè documentati in `docs/Rele/`:

- K1: **Fujitsu/Takamisawa VE-12H-K** (SPDT, contatti 5 A NO / 3 A NC a 250 V AC);
- K2: **Fujitsu/Takamisawa VE-12H-K**, usato solo il contatto NO.

Datasheet: link in [`Docs/docLinks`](../../Docs/docLinks/README.md) (copia locale non versionata in `docs/Rele/VE12H-K/`). La serie VE è fuori produzione dal 2020:
verificare la disponibilità prima dell'ordine.

Verificare sempre il rating del datasheet per carichi induttivi o motori: la
portata dichiarata per carichi resistivi non è automaticamente valida per una
valvola motorizzata.

## Mappa pin di riferimento

Verificata il 10 settembre 2026 contro `main/main.cpp`, schematico Waveshare e
netlist del PCB `PCB/`:
[rapporto di verifica](ESP32-S3/Waweshare/Verifica_pin_WaterControl_2026-09-10.md).
P1/P2 sono gli header Waveshare. Dal 2026-11-29 U1 usa il simbolo `KiCadGen:ESP32-S3-DEVKIT-NXRX`:
pad 23-44 = P1 dall'alto (3V3 … GND), pad 1-22 = P2 dal basso (GND, GND, GPIO19 … U0TXD, GND).

| GPIO | Header | Pad U1 | Funzione | Stato e collegamento |
|---|---|---|---|---|
| 5 | P1.5 | 27 | K1 direzione, out | Implementato; PC817 U6 → ULN2003A IN1; alto = APRI |
| 6 | P1.6 | 28 | K2 abilitazione, out | Implementato; PC817 U7 → ULN2003A IN2; alto = motore alimentato |
| 7 | P1.7 | 29 | Feedback APERTA, in | Implementato; PC817, pull-up 22 kΩ a 3,3 V + 4,7 µF; attivo basso |
| 17 | P1.10 | 32 | RS485 TX, out | Implementato; UART2 verso RXD del modulo |
| 18 | P1.11 | 33 | RS485 RX, in | Implementato; UART2 da TXD del modulo |
| 38 | P2.10 | 13 | LED RGB, out | Implementato; WS2812B integrato nella devkit, pilotato via RMT |
| 8 | P1.12 | 34 | Feedback CHIUSA / non aperta, in | Implementato; secondo PC817, attivo basso; confronto filtrato con GPIO7 |
| 15 | P1.8 | 30 | Pulsante provisioning, in | Cablato, non gestito dal firmware; pull-up 10 kΩ + 100 nF, premuto = basso |
| 4 | P1.4 | 26 | Libero | Nessun LED esterno previsto |

GPIO38 è già collegato al LED tramite R5 = 0 ohm all'interno della devkit.
Il PCB portante non richiede un secondo WS2812B; U1.13 (GPIO38) può restare senza
collegamenti esterni. I codici luminosi sono in [status_led.md](status_led.md).

### Pin non assegnabili o condivisi

- GPIO22-25 non esistono sull'ESP32-S3.
- GPIO26-34 non sono esposti per l'applicazione su questa devkit.
- GPIO35/36/37 sono riservati alla PSRAM Octal: P2.13/P2.12/P2.11, pad U1 10/11/12, sono NC.
- GPIO19/20 (P2.20/P2.19) sono collegati alla USB nativa tramite CH334F.
- GPIO43/44 (P2.2/P2.3) sono collegati al bridge CH343P e riservati alla console UART0.
- GPIO0/3/45/46 sono pin di strapping; la mappa applicativa li evita.
- GPIO38 è assegnato al LED integrato e non è libero per altre funzioni.

I GPIO lavorano a logica 3,3 V. La disponibilità di GPIO5/6 come uscite non
garantisce il livello durante reset: lo stato dei relè all'accensione richiede
verifica del circuito e misure, oltre all'inizializzazione software.

## USB, console e antenna

La singola USB-C alimenta un hub CH334F con due percorsi: CH343P/UART0 e USB
nativa dell'ESP32-S3. Lo `sdkconfig` corrente usa UART0 a 115200 baud come console
principale e USB Serial/JTAG come secondaria. Identificare la porta COM scelta
prima di usare `idf.py -p COMx flash monitor`.

La variante `-U` usa l'antenna esterna del WROOM-1U: prevedere antenna collegata,
accesso al connettore RF e spazio per il pigtail nel contenitore.

## Alimentazione

- Un solo alimentatore **12 V DC, ≥ 2 A**, su J1 della scheda.
- Il 12 V alimenta il contatore Panda (J2 poli 4/5, rosso/nero) e, tramite il DC/DC **isolato**
  Traco TEL 8-2411WI (5 V / 1,6 A, 1500 VDC), l'ESP32-S3 e il modulo RS485 (i relè sono sul 12 V).
- I 5 V alimentano la devkit su P1.21 (U1.43); il regolatore onboard genera
  3,3 V su P1.1/P1.2. I GND della devkit sono P1.22 e P2.1/P2.21/P2.22.
- Il ritorno del 12 V (`GNDPWR`) e la massa logica (`GND`) sono separati: non vanno mai uniti, altrimenti
  si scavalca l'isolamento del modulo RS485.
- La valvola ha il proprio 24 V AC su J3, separato da tutto il resto; MOV S14K30 e fusibile T 500 mA.

## Feedback di posizione

Il micro ausiliario in scambio della Caleffi 644 (fili 4 Rosso / 5 Bianco / 6 Verde, chiude all'80 %
di apertura) è alimentato dal 24 V AC della valvola e letto tramite due optoisolatori PC817 su J5:
1 = comune, 2 = NO → GPIO7 (APERTA), 3 = NC → GPIO8 (`FB_CHIUSA`, più precisamente
"non aperta"). Il micro non certifica la chiusura completa. Il firmware legge
entrambi i GPIO ogni 20 ms e accetta una coppia dopo 400 ms stabili. Il confronto
rileva entrambi attivi o entrambi inattivi, senza scambiare GPIO8 per un finecorsa.
Comportamento, diagnostica e limiti: [feedback valvola](valve_feedback.md).
Il riferimento di progetto Caleffi 644248 usa `travel_ms = 10000` in `main/main.cpp`;
altre varianti possono avere tempi diversi.

## Raccomandazioni

- separare il terreno digitale da quello di potenza
- usare linee RS485 twisted pair con schermatura se necessario
- evitare lunghe distanze senza terminazione corretta
- verificare la compatibilità delle tensioni tra relè, valvola e ESP32-S3
- isolare opportunamente i circuiti se la valvola richiede potenza maggiore
- usare un relè adeguato al carico della valvola e con sicurezza di commutazione
