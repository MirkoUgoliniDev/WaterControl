# Test e debug

## Test iniziali sulla Waveshare N16R8-U

1. Verificare modello **ESP32-S3-DEV-KIT-N16R8-U**, SKU 34549, e marcatura
   **ESP32-S3-WROOM-1U-N16R8**; collegare l'antenna esterna.
2. Compilare per `esp32s3` con ESP-IDF 6.1. Verificare Flash 16 MB DIO e
   PSRAM 8 MB Octal a 80 MHz nella configurazione e nel log di avvio.
3. Identificare la porta COM sulla USB-C: CH343P/UART0 è la console principale
   a 115200 baud; USB Serial/JTAG è la secondaria. GPIO43/44 e GPIO19/20
   sono condivisi con questi circuiti e non vanno cablati a periferiche aggiuntive.
4. Verificare il WS2812B integrato su GPIO38 usando i [codici LED](status_led.md).
   Non occorre un LED esterno sul PCB portante.
5. Confrontare i collegamenti con [hardware.md](hardware.md): K1 GPIO5,
   K2 GPIO6, feedback GPIO7 attivo basso, UART2 TX GPIO17 verso RXD del
   modulo RS485, RX GPIO18 da TXD. DE/RE non è assegnato.
6. Misurare livelli e comportamento di GPIO5/6 durante accensione, reset
   e brown-out; il livello imposto dal firmware dopo l'avvio non basta a
   certificare il comportamento precedente all'inizializzazione.
7. Collaudare letture Modbus, manovre, feedback, errori e timeout con il
   circuito reale e verificare telemetria e comandi Home Assistant.

GPIO7/GPIO8 sono entrambi gestiti. Provare le coppie 0/1 e 1/0, poi le anomalie
persistenti 0/0 e 1/1. Verificare che un overlap breve non attivi l’allarme e che
il recupero richieda 400 ms stabili. A GPIO8 attivo non deve corrispondere una
chiusura dichiarata al boot. Verificare anche la chiusura forzata con feedback
incoerente e le diagnostiche Home Assistant: [feedback valvola](valve_feedback.md).
GPIO15 resta cablato ma non gestito: il pulsante provisioning non è operativo.
GPIO35/36/37 sono riservati alla PSRAM. La [verifica pin del 10 settembre](ESP32-S3/Waweshare/Verifica_pin_WaterControl_2026-09-10.md)
è una verifica statica, non un verbale di collaudo al banco.

## Comandi utili

```powershell
. $env:IDF_PATH\export.ps1
idf.py build
idf.py -p COMx flash monitor
```

Sostituire `COMx` con la porta individuata nel sistema.

## Debug

### Regressioni host

Su Windows con Visual Studio C++ disponibile:

```cmd
tests\host\run.cmd
tests\host\run.cmd --asan
```

Il runner compila ed esegue 17 test e verifica le 31 entità MQTT. La modalità
`--asan` abilita AddressSanitizer. Include interleaving tra thread, errori NVS,
ownership RAII, timer simulati a 100 Hz, eco Modbus e 100.000 input mutati per
i parser. Include anche chiusura urgente all'attivazione del relè e teardown
Wi-Fi durante una callback SDK. Il [rapporto](REVIEW_RAII_CONCURRENCY_2026-09-10.md) descrive gli esiti
e distingue le verifiche host da quelle sul dispositivo.

Le regressioni del [25 settembre](REVIEW_COMPLETA_2026-09-25.md) coprono anche
la ripresa della protezione dopo `meter_silent`, l'ultima destinazione valvola
prima e dopo il dispatch, il recupero Wi-Fi con errori AP/timer e disconnessioni
alternate ai tick. Il test `provisioning_handler_test` esegue gli handler HTTP
e ConfigStore di produzione: richieste CSRF e URI non validi non devono avere
effetti NVS/OTA, mentre salvataggio e upload autorizzati devono riuscire.
Il browser e le API HTTP/NVS/OTA sono simulati: resta necessario il collaudo
del portale con browser reale sulla scheda.

Le correzioni della [revisione avversariale](REVIEW_AVVERSARIALE_2026-09-25.md)
aggiungono polling fino a un'ora con timeout coerente e test Wi-Fi con errori
sincroni dall'avvio. `app_command_queue_test` verifica la coda applicativa di
produzione: raffiche OTA non espellono la destinazione valvola, l'ordine
ACK/OPEN resta corretto e il lavoro pendente resta visibile alle guard di riavvio.

Le correzioni del [26 settembre](REVIEW_IDF_RAII_2026-09-26.md) aggiungono perdita
IP senza disassociazione, eventi IP tardivi, primo campione prima del ritorno
della factory, ripristino esplicito del fault valvola e teardown MQTT con LWT.
`mqtt_teardown_test` simula coda piena, riconnessione durante l'arresto e fallimenti
di avvio; la consegna effettiva del Last Will richiede anche una prova col broker.

### Prove sulla scheda ancora necessarie

- Provare un allarme durante apertura, acknowledge, disabilitazione e richiesta
  OTA; l'allarme resta visibile finché viene riconosciuto.
- Interrompere Wi-Fi, broker e upload HTTP durante una manovra, verificando
  continuità della protezione locale, tempi, heap e stack residui.
- Verificare riavvio rinviato durante allarme e salvataggio NVS; interrompere
  un salvataggio e controllare l'accesso all'AP di recupero.
- Eseguire cicli prolungati di connessione, polling e comando su entrambi i core,
  oltre a reset e brownout con misura dei segnali dei relè.
- Dopo `meter_silent`, ripristinare RS485 e superare le soglie senza riconoscere
  prima l'allarme: con autoclose abilitato deve partire la chiusura.
- Verificare salvataggio e upload dal portale con JavaScript, rifiuto del token
  precedente al riavvio e CLI con il nuovo header descritto in [provisioning](provisioning.md).
- Avviare senza router e verificare subito l'acquisizione Modbus; far scadere
  un lease DHCP mantenendo la radio associata e controllare l'AP di recupero.
- Dopo un guasto valvola risolto, provare il pulsante di ripristino: nessun
  movimento automatico e nessun aggiramento di un allarme perdita ancora attivo.
- Verificare sul broker il retained offline durante teardown MQTT e caduta
  della rete, includendo il ritardo di rilevamento dovuto al keepalive.

Il main imposta esplicitamente priorità 6. Il watchdog di 30 s ora attiva il
panic handler; un reset da watchdog non esegue la guard OTA né i distruttori.

### Diagnostica

- usare `ESP_LOGI`, `ESP_LOGW`, `ESP_LOGE`
- monitorare i tempi di risposta del sistema
- verificare eventuali reset o watchdog
- controllare potenza, massa e stabilità di alimentazione
