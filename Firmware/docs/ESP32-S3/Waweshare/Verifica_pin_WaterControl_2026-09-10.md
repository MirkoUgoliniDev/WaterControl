# Verifica pin WaterControl - 10 settembre 2026

## Evoluzione del firmware dopo la verifica

Su successiva richiesta dell’utente è stata implementata anche la gestione di
GPIO8 insieme a GPIO7, con confronto filtrato e diagnostica. Il firmware attuale
usa quindi sette GPIO applicativi. GPIO15 resta non implementato. Vedere
[feedback valvola](../../valve_feedback.md). Il rapporto sotto documenta la
verifica iniziale, precedente a questa estensione.

## Esito della verifica iniziale

**L'assegnazione attuale dei sei GPIO del firmware è compatibile con la Waveshare ESP32-S3-DEV-KIT-N16R8-U, SKU 34549.** Non risultano conflitti con Flash, PSRAM, USB, UART0, LED integrato o pin di strapping. Anche le reti dello schematico KiCad corrente corrispondono alla mappa firmware.

La scheda richiesta monta il modulo **ESP32-S3-WROOM-1U-N16R8**, con 16 MB Flash Quad SPI e 8 MB PSRAM Octal. L'identificazione è confermata dalla [tabella delle varianti Waveshare](https://docs.waveshare.com/ESP32-S3-DEV-KIT-N8R8).

Il percorso utilizzato è `C:\Lavori\ESP-IDF\WaterControl_IDF\docs\ESP32-S3\Waweshare`; il percorso indicato con `WaterControl\_IDF` non esiste in questo ambiente.

## Corrispondenza dei segnali

P1/P2 indicano gli header nello schematico Waveshare. U1 indica la devkit nel progetto KiCad WaterControl-PCB. La numerazione U1 usa 1-22 per P1 e 23-44 per P2: **numero di pad, numero GPIO e piedino del modulo WROOM sono numerazioni distinte**.

| Funzione | GPIO | Header Waveshare | Pad U1 KiCad | Verifica firmware e rete KiCad |
|---|---:|---|---:|---|
| K1 direzione | 5 | P1.5 | 5 | Uscita; `/RELAY_K1` verso U3.1, ingresso ULN2003A |
| K2 abilitazione | 6 | P1.6 | 6 | Uscita; `/RELAY_K2` verso U3.2, ingresso ULN2003A |
| Feedback APERTA | 7 | P1.7 | 7 | Ingresso attivo basso; `/FB_APERTA` dal collettore U4.4; pull-up a 3,3 V |
| RS485 TX | 17 | P1.10 | 10 | Uscita UART2; `/UART_TX` verso RXD del modulo RS485, U2.5 |
| RS485 RX | 18 | P1.11 | 11 | Ingresso UART2; `/UART_RX` da TXD del modulo RS485, U2.6 |
| LED WS2812B integrato | 38 | P2.10 | 32 | Uscita RMT; collegamento onboard tramite R5 = 0 ohm a RGB_CTRL; nessun carico esterno nel progetto KiCad |
| Feedback CHIUSA / non aperta | 8 | P1.12 | 12 | Disponibile e cablato su `/FB_CHIUSA` da U5.4; **non gestito al momento della verifica iniziale** |
| Pulsante provisioning | 15 | P1.8 | 8 | Disponibile e cablato a SW1.2 con pull-up; **non gestito al momento della verifica iniziale** |

La posizione fisica è stata verificata sul [pinout locale](Waveshare_ESP32-S3-DEV-KIT_pinout.webp) e sullo [schematico ufficiale Waveshare](https://files.waveshare.com/wiki/ESP32-S3-DEV-KIT-N8R8/ESP32-S3-DEV-KIT-N8R8-schematic.pdf), consultato anche nella copia PDF locale. Il LED su GPIO38 è già correttamente configurato: GPIO48 non è il comando del LED di questa board.

`GPIO_NUM_NC` per DE/RE non assegna alcun GPIO. Il circuito corrente usa il Waveshare TTL TO RS485 (C), senza linea DE/RE esterna. Il codice disabilita il controllo di flusso e attiva la modalità RS485 half duplex con RTS solo quando un pin DE/RE viene assegnato.

Il pinout indica U1TXD/U1RXD per GPIO17/18, ma questo non obbliga a usare UART1: il firmware usa `UART_NUM_2` e `uart_set_pin()`. Il driver ESP-IDF v6.1 presente in `C:/esp/v6.1/esp-idf/components/esp_driver_uart/src/uart.c` instrada TX/RX tramite GPIO matrix quando necessario.

## Pin riservati e configurazione

- **GPIO35/36/37:** non disponibili per l'applicazione sulla N16R8-U, perché impegnati dalla PSRAM Octal; P2.11/P2.12/P2.13 sono NC nel simbolo KiCad. La presenza delle etichette nel pinout generico non li rende utilizzabili.
- **GPIO26-34:** non esposti per uso applicativo su questa devkit; il bus memorie usa segnali interni del SoC. GPIO26 compare legittimamente come CS della PSRAM nello `sdkconfig`.
- **GPIO22-25:** inesistenti sull'ESP32-S3. La maschera GPIO del target nell'ESP-IDF locale li esclude.
- **GPIO19/20:** condivisi con USB nativa/CH334F. Nessuna connessione applicativa esterna; console USB Serial/JTAG secondaria abilitata.
- **GPIO43/44:** collegati al CH343P; UART0 è la console principale. Nessuna connessione applicativa esterna.
- **GPIO0/3/45/46:** pin di strapping, esclusi dalla mappa applicativa attuale.
- **GPIO38:** disponibile per il LED integrato, già assegnato a questo uso; non libero per una seconda funzione indipendente.

I vincoli del modulo e i pin di strapping sono documentati nel [datasheet Espressif WROOM-1/1U, tabelle 3-1 e 4-1](https://documentation.espressif.com/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf); l'elenco GPIO del SoC è riportato nella [guida GPIO ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/gpio.html).

Controllato lo `sdkconfig` effettivo, oltre ai defaults: target esp32s3, Flash 16 MB DIO a 80 MHz, PSRAM Octal a 80 MHz, console UART0 e USB Serial/JTAG secondaria. Nessuna sovrapposizione con i GPIO applicativi.

## Incongruenze documentali rilevate e risolte

Nella verifica iniziale erano presenti indicazioni obsolete. L'aggiornamento
documentale successivo del 10 settembre 2026 le ha corrette:

1. `docs/handoff-developer.md` e `.env.example`: sostituita la vecchia mappa
   con GPIO5/6/7, UART2 su 17/18, LED integrato su 38 e nessun DE/RE.
2. `docs/hardware.md`: distinti GPIO inesistenti (22-25), non esposti (26-34)
   e riservati alla PSRAM (35-37); aggiunti header e numerazione KiCad.
3. Documenti e commenti di `sdkconfig.defaults`: identificata esplicitamente
   la Waveshare N16R8-U con modulo WROOM-1U-N16R8, senza ipotesi sulla variante.
4. README PCB e guida LED: il WS2812B è già integrato e già pilotato su GPIO38;
   il PCB portante non richiede un secondo LED.
5. Nella prima revisione GPIO8/GPIO15 erano cablati ma non implementati; chiarita
   la distinzione fra verifica dei pin e prove fisiche di accensione/reset.

`docs/hardware.md` è il riferimento operativo; questo rapporto conserva
il perimetro e l'esito della verifica statica iniziale.

## Controlli eseguiti e limiti

- Ricerca completa delle assegnazioni GPIO e delle inizializzazioni hardware in `main/` e `components/`: sei GPIO applicativi distinti, senza assegnazioni aggiuntive nascoste nei componenti esaminati.
- Verifica dei parametri passati ai driver: relè attivi alti, ingresso ausiliario attivo basso con pull-up, UART2 su 17/18, LED con driver WS2812/RMT su 38.
- Esportazione **nuova** della netlist XML con KiCad 10.0.6 dallo schematico `C:/Lavori/PCB/WaterControl-PCB/WaterControl-PCB.kicad_sch`. Verificati modello U1, sette reti applicative, alimentazioni e assenza di connessioni esterne sui pin riservati. Il pad 32 non connesso sulla scheda portante è corretto: il LED è interno alla devkit.
- Controllo automatico concluso con esito PASS per unicità GPIO, esclusione dei pin riservati, corrispondenza delle sette reti e configurazione target/memorie/console.

Questa verifica riguarda disponibilità dei pin, collegamenti nello schematico e configurazione software. Non certifica lo sbroglio del PCB, il montaggio o le misure sull'esemplare fisico. Non sono state eseguite prove al banco, flash o comandi alla valvola. La validità di GPIO5/6 come uscite non garantisce da sola il livello dei relè durante reset e accensione: tale comportamento richiede una verifica del circuito e misure dedicate.

**Nessuna modifica necessaria alla mappa GPIO del firmware.** La verifica iniziale
ha creato soltanto questo rapporto. Su successiva richiesta dell'utente, la
documentazione del firmware, i commenti hardware nei defaults e il README PCB
sono stati allineati alla N16R8-U. Questo aggiornamento non modifica il
comportamento del firmware, i valori Kconfig o gli schemi KiCad.
