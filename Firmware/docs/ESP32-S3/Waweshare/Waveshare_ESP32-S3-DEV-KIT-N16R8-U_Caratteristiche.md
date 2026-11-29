# Waveshare ESP32-S3-DEV-KIT-N16R8-U — Caratteristiche hardware e impiego con ESP-IDF

**Uso in WaterControl, aggiornato il 10 settembre 2026:** assegnazioni GPIO e
cablaggio applicativo sono in [hardware.md](../../hardware.md), con esito nella
[verifica pin](Verifica_pin_WaterControl_2026-09-10.md). GPIO38 pilota il LED
integrato; GPIO7/GPIO8 sono letti e confrontati; GPIO15 resta cablato ma non ancora gestito dal firmware.

**Scheda di riferimento:** Waveshare ESP32-S3-DEV-KIT-N16R8-U, **SKU 34549**.  
**Modulo radio montato:** Espressif ESP32-S3-WROOM-1U-N16R8.  
**Documentazione verificata:** 9 settembre 2026.

Questo documento descrive la development board completa e distingue le sue caratteristiche da quelle del modulo Espressif. Le fonti principali sono la documentazione online Waveshare e lo schematico ufficiale; il datasheet Espressif integra i dati del SoC e del WROOM-1U. Non è una descrizione della N32R16V o del DevKitC-1 originale Espressif.

## 1. Identificazione della variante

| Voce | Valore |
|---|---|
| Produttore della development board | Waveshare |
| Modello | ESP32-S3-DEV-KIT-N16R8-U |
| SKU | 34549 |
| Modulo | ESP32-S3-WROOM-1U-N16R8 |
| Flash installata | 16 MB, Quad SPI; modalità DIO/QIO |
| PSRAM installata | 8 MB, Octal SPI |
| Antenna | Esterna, collegata al connettore RF del WROOM-1U |
| USB sulla board | Una Type-C |
| Circuiti USB | CH334F HUB e CH343P USB-UART, più USB nativa ESP32-S3 |
| Connessioni laterali | Due file da 22 contatti, 44 totali |
| Compatibilità dichiarata | Pinout compatibile con ESP32-S3-DevKitC-1 |
| LED indirizzabile | WS2812B, comando su GPIO38 |
| Pulsanti | FLASH/BOOT e RESET |

La compatibilità di pinout non certifica l'identità della forma del PCB, degli ingombri USB, dei fori o del modello 3D. La foto ufficiale della variante U mostra l'antenna esterna e il pigtail: non ne specifica tutte le quote o le prestazioni.

Fonti: [panoramica e tabella varianti Waveshare][ws], [schematico ufficiale][sch], [datasheet WROOM-1/1U][module].

## 2. Processore, memoria e radio

| Sottosistema | Caratteristiche |
|---|---|
| CPU | Xtensa LX7, dual-core, 32 bit, fino a 240 MHz; FPU singola precisione |
| Memoria interna | 384 KB ROM, 512 KB SRAM, 16 KB SRAM RTC |
| Memoria non volatile | 16 MB Flash Quad SPI |
| RAM aggiuntiva | 8 MB PSRAM Octal SPI |
| Wi-Fi | IEEE 802.11 b/g/n, banda 2,4 GHz; velocità PHY 802.11n fino a 150 Mbit/s |
| Bluetooth | Bluetooth 5 LE; supporto Bluetooth Mesh |
| Wi-Fi/BLE | Condivisione dell'antenna tramite meccanismi di coesistenza |
| USB del SoC | USB 2.0 Full Speed OTG e controller USB Serial/JTAG |
| Clock del modulo | Quarzo 40 MHz |

Il dato PHY Wi-Fi non è un throughput applicativo garantito. La Flash ospita firmware e partizioni; la PSRAM è memoria volatile e non sostituisce la Flash. La quantità di heap effettivamente disponibile dipende da firmware, configurazione ESP-IDF e memoria riservata.

Il supporto Bluetooth è **LE**, non Bluetooth Classic. La board non offre Wi-Fi a 5 GHz. La condivisione dell'antenna va considerata quando Wi-Fi e BLE lavorano contemporaneamente.

Fonte: [datasheet Espressif, sezioni 1.1 e 1.2][module].

## 3. Alimentazione e livelli elettrici

### 3.1 Percorso di alimentazione della board

Nello schematico Waveshare, la tensione della USB Type-C passa dal rail VBUS attraverso il diodo Schottky D1 B5819WS al rail VDDUSB. Il pin laterale **P1.21 / 5V** è collegato a VDDUSB/VCC_5V, a valle del diodo. Il regolatore U2 genera il rail VDD3V3.

Lo schematico riporta U2 come **SGM2212-3.3 / AMS1117**: è una designazione alternativa, non una conferma del componente effettivamente montato su ogni lotto. I pin P1.1 e P1.2 espongono lo stesso rail 3V3; le quattro masse degli header sono comuni.

| Collegamento | Significato |
|---|---|
| USB-C VBUS | Ingresso di alimentazione USB |
| P1.21, 5V | Rail a valle del diodo USB; utilizzabile come punto di alimentazione secondo lo schema |
| P1.1/P1.2, 3V3 | Rail regolato comune della board |
| P1.22/P2.1/P2.21/P2.22 | GND |

Questa topologia implica che il 5V dell'header non vada confuso con il VBUS diretto della presa. L'alimentazione esterna deve essere progettata considerando diodo, regolatore e altre sorgenti eventualmente collegate. Non mettere in parallelo due uscite di alimentazione indipendenti sullo stesso rail senza analizzare il circuito.

### 3.2 Dati del modulo e limiti della board

Il WROOM-1U richiede **3,0–3,6 V**, nominalmente 3,3 V. Questo intervallo riguarda il modulo, non un ingresso USB o un generico pin della scheda. I GPIO vanno interfacciati a logica 3,3 V; non trattarli come ingressi tolleranti a 5 V.

Non è stata individuata una corrente massima ufficiale garantita per carichi esterni sui pin 3V3/5V di questa variante. Non ricavare tale valore dalla sola corrente nominale teorica di un AMS1117: contano il regolatore effettivo, la dissipazione, il PCB, la sorgente e il consumo della scheda.

Fonti: [schematico Waveshare, alimentatore U2 e diodo D1][sch], [datasheet del modulo][module].

## 4. USB, UART e programmazione

La singola USB-C collega il PC a un **CH334F**, che distribuisce la connessione a due percorsi:

```text
PC ── USB-C ── CH334F HUB
                 ├── USB nativa ESP32-S3: GPIO19 D− / GPIO20 D+
                 └── CH343P USB-UART ── UART0 ESP32-S3
```

La FAQ Waveshare descrive due porte COM. La presenza e il comportamento del percorso nativo dipendono anche dalla configurazione USB del firmware; il bridge CH343P costituisce un percorso separato. Identificare la porta dal dispositivo associato nel sistema operativo, non dal numero COM, che può cambiare.

- **GPIO43 / U0TXD:** collegato al ricevitore del CH343P attraverso R8 da 0 Ω.
- **GPIO44 / U0RXD:** collegato al trasmettitore del CH343P attraverso R7 da 0 Ω.
- **GPIO19 / USB D−:** collegato alla porta downstream 1 del CH334F.
- **GPIO20 / USB D+:** collegato alla stessa porta downstream 1 del CH334F.

I quattro segnali sono disponibili anche sugli header, ma non sono elettricamente privi di collegamenti onboard. Un trasmettitore esterno su GPIO44 può entrare in contesa con il CH343P. GPIO19/20 non vanno assegnati a periferiche arbitrarie ignorando il collegamento USB fisico.

La presenza di USB OTG nel SoC non significa che la presa Type-C della board sia un connettore host OTG generico: il suo percorso passa attraverso l'hub. Per un uso USB host servirebbe verificare una topologia e un'alimentazione adatte.

Fonti: [schematico, blocchi HUB e USB to UART][sch], [FAQ Waveshare][faq].

## 5. BOOT, RESET e pin di strapping

| Segnale | Collegamento onboard | Funzione |
|---|---|---|
| GPIO0 | Pulsante FLASH; pull-up; circuito automatico | Selezione del modo di avvio |
| EN / CHIP_PU | Pulsante RESET; rete RC; circuito automatico | Abilitazione/reset del modulo |
| GPIO3 | Esposto su P1.13 | Strapping relativo alla selezione JTAG |
| GPIO45 | Esposto su P2.15 | Strapping relativo a VDD_SPI |
| GPIO46 | Esposto su P1.14 | Strapping relativo ad avvio e messaggi ROM |

DTR e RTS del CH343P comandano il circuito automatico con transistor, che agisce su EN e GPIO0. Normalmente gli strumenti di programmazione possono usare questo percorso per avviare il download.

Per richiedere manualmente il modo download: tenere premuto **BOOT/FLASH**, premere e rilasciare **RESET**, quindi rilasciare BOOT. Il caricamento corretto richiede anche che circuiti esterni non impongano livelli incompatibili sugli altri strap, in particolare GPIO46.

I livelli di strapping vengono campionati durante l'avvio/reset. Un sensore, un pull-up o un driver esterno può quindi influenzare il boot anche se il GPIO viene riconfigurato successivamente. Non modificare eFuse per aggirare un problema di cablaggio senza una motivazione specifica.

Fonti: [schematico Waveshare][sch], [datasheet Espressif, Boot Configurations][module].

## 6. LED e segnali riservati

### 6.1 LED RGB

Il LED onboard è un **WS2812B**. Il suo ingresso dati è collegato a **GPIO38 tramite R5 = 0 Ω**, con nome **RGB_CTRL**. È un LED indirizzabile: il pilotaggio richiede il relativo protocollo, non il semplice livello fisso di un normale LED.

GPIO38 resta esposto su P2.10, ma un segnale applicato a quel pin raggiunge anche il LED. Sulla variante in esame **GPIO48 non è il comando del LED RGB**. La board ha inoltre un LED di alimentazione associato al rail 3V3.

### 6.2 GPIO35, GPIO36 e GPIO37

La tabella Waveshare della N16R8-U li dichiara **NC**. Il datasheet Espressif spiega che questi segnali sono riservati alla comunicazione interna della PSRAM Octal: **non usarli come GPIO applicativi**.

| Numero pin del modulo WROOM | Segnale originario | Header della board | Numero convenzionale KiCad |
|---:|---|---|---:|
| 28 | GPIO35 | P2.13 | 35 |
| 29 | GPIO36 | P2.12 | 34 |
| 30 | GPIO37 | P2.11 | 33 |

I “pin 28/29/30” citati da Waveshare sono quindi quelli del **modulo**, non una numerazione globale dei 44 contatti della scheda. Il disegno di pinout e lo schematico generico mostrano ancora i nomi IO35/36/37: prevale la restrizione della variante. NC va inteso come non disponibile/non collegare; non prova che il terminale fisico sia galvanicamente isolato dalla pista interna.

### 6.3 GPIO47 e GPIO48

Per la **N16R8-U**, il livello HIGH indicato da Waveshare è **3,3 V**. Il valore **1,8 V** riportato nella documentazione riguarda la **N32R16V** e non deve essere trasferito a questa scheda.

Fonti: [tabella varianti Waveshare][ws], [schematico RGB][sch], [definizione pin Espressif][module].

## 7. Pinout completo degli header

**Convenzione:** vista dall'alto, componenti visibili, USB-C verso il basso. **P1** è a sinistra e **P2** a destra. In ciascuna fila i numeri fisici vanno da 1 in alto a 22 in basso.

Per collegarsi alla libreria KiCad creata per questa board, viene riportata anche la numerazione convenzionale univoca: **P1.1..P1.22 = 1..22**, **P2.1..P2.22 = 23..44**. Questi numeri KiCad non sono i numeri dei GPIO e non sono necessariamente stampati sulla scheda.

Le funzioni ADC/touch sono possibilità del SoC: non implicano che tutte siano utilizzabili contemporaneamente o prive di restrizioni del driver.

### P1 — lato sinistro

| Header fisico | Numero convenzionale KiCad | Segnale / funzione | Note |
|---|---:|---|---|
| P1.1 | 1 | 3V3 | Rail 3,3 V |
| P1.2 | 2 | 3V3 | Stesso rail di P1.1 |
| P1.3 | 3 | EN/RESET | CHIP_PU; RESET; auto-programmazione |
| P1.4 | 4 | GPIO4 | ADC1_CH3; TOUCH4 |
| P1.5 | 5 | GPIO5 | ADC1_CH4; TOUCH5 |
| P1.6 | 6 | GPIO6 | ADC1_CH5; TOUCH6 |
| P1.7 | 7 | GPIO7 | ADC1_CH6; TOUCH7 |
| P1.8 | 8 | GPIO15 | ADC2_CH4 |
| P1.9 | 9 | GPIO16 | ADC2_CH5 |
| P1.10 | 10 | GPIO17 | ADC2_CH6 |
| P1.11 | 11 | GPIO18 | ADC2_CH7 |
| P1.12 | 12 | GPIO8 | ADC1_CH7; TOUCH8 |
| P1.13 | 13 | GPIO3 | Strapping: selezione JTAG |
| P1.14 | 14 | GPIO46 | Strapping: avvio e messaggi ROM |
| P1.15 | 15 | GPIO9 | ADC1_CH8; TOUCH9 |
| P1.16 | 16 | GPIO10 | ADC1_CH9; TOUCH10 |
| P1.17 | 17 | GPIO11 | ADC2_CH0; TOUCH11 |
| P1.18 | 18 | GPIO12 | ADC2_CH1; TOUCH12 |
| P1.19 | 19 | GPIO13 | ADC2_CH2; TOUCH13 |
| P1.20 | 20 | GPIO14 | ADC2_CH3; TOUCH14 |
| P1.21 | 21 | 5V | VCC_5V/VDDUSB, dopo il diodo USB |
| P1.22 | 22 | GND | Massa |

### P2 — lato destro

| Header fisico | Numero convenzionale KiCad | Segnale / funzione | Note |
|---|---:|---|---|
| P2.1 | 23 | GND | Massa |
| P2.2 | 24 | GPIO43/U0TXD | UART0 TX; collegato a RX del CH343P |
| P2.3 | 25 | GPIO44/U0RXD | UART0 RX; collegato a TX del CH343P |
| P2.4 | 26 | GPIO1 | ADC1_CH0; TOUCH1 |
| P2.5 | 27 | GPIO2 | ADC1_CH1; TOUCH2 |
| P2.6 | 28 | GPIO42 | GPIO digitale |
| P2.7 | 29 | GPIO41 | GPIO digitale |
| P2.8 | 30 | GPIO40 | GPIO digitale |
| P2.9 | 31 | GPIO39 | GPIO digitale |
| P2.10 | 32 | GPIO38/RGB_CTRL | RGB_CTRL: WS2812B onboard tramite R5 = 0 Ω |
| P2.11 | 33 | NC | Serigrafia IO37; riservato PSRAM: non collegare |
| P2.12 | 34 | NC | Serigrafia IO36; riservato PSRAM: non collegare |
| P2.13 | 35 | NC | Serigrafia IO35; riservato PSRAM: non collegare |
| P2.14 | 36 | GPIO0/BOOT | FLASH/BOOT, auto-programmazione; strapping |
| P2.15 | 37 | GPIO45 | Strapping: configurazione VDD_SPI |
| P2.16 | 38 | GPIO48 | Livello logico 3,3 V; non è il controllo RGB |
| P2.17 | 39 | GPIO47 | Livello logico 3,3 V |
| P2.18 | 40 | GPIO21 | GPIO digitale |
| P2.19 | 41 | GPIO20/USB_D+ | USB D+ nativa, condiviso con CH334F |
| P2.20 | 42 | GPIO19/USB_D- | USB D− nativa, condiviso con CH334F |
| P2.21 | 43 | GND | Massa |
| P2.22 | 44 | GND | Massa |

Fonti: [pinout illustrato ufficiale][pinout], [schematico P1/P2][sch], [tabella pin Espressif][module].

## 8. Periferiche disponibili e loro uso reale

Il SoC mette a disposizione GPIO, UART, SPI, I²C, I²S, ADC, touch, LED PWM, MCPWM, contatori impulsi, RMT, TWAI, SD/MMC, interfacce LCD/camera, DMA, timer e watchdog. La matrice GPIO permette l'assegnazione di molte funzioni a pin diversi, ma non elimina i vincoli delle memorie o i collegamenti onboard.

Per l'impiego in un controller:

- **Sensori analogici:** controllare canale ADC, intervallo di ingresso, attenuazione e calibrazione; il range di alimentazione della board non è il range ADC.
- **Bus I²C:** scegliere i pin nel firmware e dimensionare i pull-up sul bus; non considerare SDA/SCL fissi senza una definizione di progetto.
- **SPI:** la Flash e la PSRAM interne non sono un bus periferico libero; usare i controller/pin applicativi supportati dall'ESP-IDF selezionato.
- **Uscite PWM o digitali:** pilotare carichi tramite interfacce adeguate; relè, pompe ed elettrovalvole non sono carichi da collegare direttamente a un GPIO.
- **TWAI:** il controller digitale non sostituisce un transceiver CAN fisico.
- **LCD/camera/SD:** verificare il numero di pin realmente liberi e i conflitti con le altre funzioni; la scheda non integra automaticamente i relativi connettori o dispositivi.

Queste sono indicazioni di integrazione, non un'assegnazione di pin già approvata per il progetto WaterControl. Non viene modificato alcun firmware.

Fonte per le periferiche del chip: [datasheet Espressif][module].

## 9. Configurazione di riferimento ESP-IDF

La configurazione deve descrivere la variante effettiva:

| Impostazione | Valore di riferimento |
|---|---|
| Target | `esp32s3` |
| Capacità Flash | `16 MB` |
| Bus Flash | Quad; scegliere DIO/QIO coerentemente con il progetto |
| Capacità PSRAM | `8 MB` fisici |
| Tipo PSRAM | **Octal** |
| LED RGB | **GPIO38** |
| GPIO esclusi dall'applicazione | **35, 36, 37** |
| Console/programmazione | Percorso CH343/UART0 oppure USB nativa, scelto esplicitamente |

La sigla N16R8-U non significa Flash Octal: **Flash Quad e PSRAM Octal sono impostazioni distinte**. In `menuconfig` controllare la dimensione Flash e la modalità PSRAM. Nomi e collocazione delle opzioni possono variare con la release ESP-IDF: fare riferimento alla documentazione della versione installata.

Come primo collaudo, verificare nei log il riconoscimento di 16 MB di Flash e 8 MB di PSRAM e avviare un esempio minimo prima di aggiungere periferiche. La PSRAM fisica non diventa automaticamente tutta heap applicativo. La tabella partizioni deve rientrare nei 16 MB e prevedere OTA/NVS/filesystem solo secondo le esigenze del progetto.

Non viene prescritto un overclock delle memorie. Il datasheet del modulo indica 80 MHz come limite predefinito della Flash; non trasferire impostazioni per moduli diversi, in particolare quelli con Flash Octal, N32R16V o PSRAM a tensione diversa.

Fonti: [guida Waveshare ESP-IDF][idfws], [configurazione Flash/PSRAM Espressif][memorycfg], [datasheet del modulo][module].

## 10. Antenna esterna e integrazione meccanica

Il suffisso **1U** identifica il modulo con connettore per antenna esterna. Non applicare automaticamente il keepout dell'antenna PCB del WROOM-1: si tratta di un'altra soluzione RF.

Prevedere accesso al connettore, volume del pigtail innestato, percorso del cavo e fissaggio dell'antenna. Il raggio minimo di curvatura, il tipo preciso di connettore accoppiato, il guadagno dell'antenna e le dimensioni dell'accessorio devono essere verificati sui componenti effettivi; non sono dedotti dalla sola fotografia.

| Quota | Valore | Provenienza / limite |
|---|---:|---|
| PCB, ingombro nominale | 63,3 × 25,4 mm | Tavola ufficiale della famiglia N8R8/NXRX |
| Passo header | 2,54 mm | Centri estratti dallo STEP ufficiale |
| Interasse delle due file | 22,86 mm | STEP ufficiale |
| Intervallo primo/ultimo contatto | 53,34 mm | 21 passi da 2,54 mm |
| Fori di fissaggio | 4 × Ø2 mm | PDF e STEP ufficiali |
| Interassi fori | 59,7 × 21,8 mm | PDF ufficiale |
| Vite indicata | M1.4 | Nota dello schematico; non è il diametro del foro |
| Spessore PCB | 1,6 mm | Tavola ufficiale |
| USB, sporgenza dal bordo nominale | Circa 0,30 mm | Calcolo sulla geometria STEP, non quota dedicata nel PDF |
| Solo modulo WROOM-1U | 18,0 × 19,2 × 3,2 mm | Datasheet Espressif |

**Limite della documentazione meccanica:** l'archivio ufficiale collegato dalla pagina comune è denominato N8R8 e contiene il modulo con antenna PCB. Le quote della base sono dati CAD ufficiali di famiglia; non è stato trovato un disegno quotato distinto per SKU 34549. La foto U conferma qualitativamente la disposizione generale, ma non certifica tolleranze o identità di ogni quota. Per accoppiamenti meccanici vincolanti, confermare la variante acquistata sul pezzo reale.

Fonti: [risorse hardware Waveshare][resources], [archivio STEP/DXF/PDF][cad], [foto ufficiale U][photo], [dimensioni WROOM-1U][module].

## 11. Temperatura, consumi e funzionamento continuo

Il datasheet Espressif specifica **−40…+65 °C** come intervallo ambiente del modulo WROOM-1U-N16R8 nella configurazione standard. Questo non certifica l'intera development board allo stesso intervallo: USB hub, bridge UART, regolatore, connettori e dissipazione devono essere considerati separatamente.

Il SoC dispone di modalità a basso consumo, ma i consumi del solo chip non coincidono con quelli della scheda. Regolatore, LED, CH334F e CH343P possono contribuire al consumo anche quando l'ESP32-S3 riduce la propria attività. Non è stato individuato un profilo ufficiale completo dei consumi della SKU 34549 in tutte le modalità operative.

Per un contenitore o un'installazione continua, misurare consumo e temperatura nella configurazione reale, compresi Wi-Fi, carichi esterni ed eventuali cadute di tensione. Non viene attribuito alla board un grado IP o una certificazione industriale non documentati.

Fonte: [datasheet Espressif, tabella della variante][module]; distinzione fra modulo e scheda ricavata dall'architettura dello [schematico Waveshare][sch].

## 12. Controlli pratici prima dell'integrazione

- Leggere la marcatura **WROOM-1U-N16R8** e verificare lo SKU.
- Verificare Flash e PSRAM dai log del firmware.
- Tenere **GPIO35/36/37 fuori dall'assegnazione applicativa**.
- Gestire GPIO38 come segnale condiviso con WS2812B.
- Riservare GPIO19/20 alla USB se quel percorso viene utilizzato.
- Considerare il CH343P quando si collega una UART esterna a GPIO43/44.
- Controllare i livelli sui pin di strapping durante reset e accensione.
- Definire una sorgente di alimentazione e verificarne il percorso sullo schema.
- Controllare quote e fissaggi sull'esemplare per il montaggio definitivo.

## 13. Dati che questo documento non certifica

Corrente massima disponibile per periferiche esterne; consumo completo della board; intervallo termico dell'intera scheda; regolatore esatto di ogni lotto; revisione PCB dell'esemplare; tolleranze meccaniche specifiche della U; altezza con zoccoli/header scelti; caratteristiche complete del pigtail e dell'antenna; disponibilità simultanea di ogni funzione periferica sotto una particolare release ESP-IDF.

Le informazioni mancanti rimangono esplicite: non sono sostituite con valori tipici di altre schede.

## 14. Fonti ufficiali

1. [Waveshare — panoramica, SKU e tabella varianti][ws].
2. [Waveshare — pagina prodotto](https://www.waveshare.com/esp32-s3-dev-kit-n8r8.htm).
3. [Waveshare — Wiki](https://www.waveshare.com/wiki/ESP32-S3-DEV-KIT-N8R8).
4. [Waveshare — Hardware Resources][resources].
5. [Waveshare — schematico ufficiale][sch].
6. [Waveshare — archivio CAD ufficiale del 2026-01-10][cad].
7. [Waveshare — pinout illustrato][pinout].
8. [Waveshare — foto della variante N16R8-U][photo].
9. [Waveshare — FAQ USB e porte COM][faq].
10. [Waveshare — uso con ESP-IDF][idfws].
11. [Espressif — WROOM-1/1U datasheet v1.8][module].
12. [Espressif — configurazione Flash e PSRAM per ESP32-S3][memorycfg].

Le risorse N8R8 sono pubblicate da Waveshare nella pagina condivisa NXRX, che comprende esplicitamente la N16R8-U. I dati specifici della variante prevalgono sui disegni generici quando differiscono.

[ws]: https://docs.waveshare.com/ESP32-S3-DEV-KIT-N8R8
[resources]: https://docs.waveshare.com/ESP32-S3-DEV-KIT-N8R8/Resources-And-Documents
[sch]: https://files.waveshare.com/wiki/ESP32-S3-DEV-KIT-N8R8/ESP32-S3-DEV-KIT-N8R8-schematic.pdf
[cad]: https://files.waveshare.com/wiki/ESP32-S3-DEV-KIT-N8R8/ESP32-S3-DEV-KIT-N8R8_20260110.zip
[pinout]: https://docs.waveshare.com/assets/images/ESP32-S3-DEV-KIT-N8R8-details-13-d6828c78fd0babb4a15b7ebb6b6872ff.webp
[photo]: https://docs.waveshare.com/assets/images/ESP32-S3-DEV-KIT-N16R8-U-1-5da4717f6d5edcc83ed63ab5c5a13d77.webp
[faq]: https://docs.waveshare.com/ESP32-S3-DEV-KIT-N8R8/FAQ
[idfws]: https://docs.waveshare.com/ESP32-S3-DEV-KIT-N8R8/ESP-IDF
[module]: https://documentation.espressif.com/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf
[memorycfg]: https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/flash_psram_config.html
